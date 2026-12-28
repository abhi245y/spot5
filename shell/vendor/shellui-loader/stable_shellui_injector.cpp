/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The control flow is reconstructed from the hardware-proven v0.28b
 * injector.  Ptrace and payload-args primitives come from the pinned GPL
 * ps5-payload-dev/shsrv v0.20 source dependency.
 */

#include "stable_shellui_injector.hpp"
#include "remote_call.hpp"

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <sys/mman.h>
#include <unistd.h>
#include <pthread.h>

extern "C" {
#include <ps5/kernel.h>
#include <ps5/nid.h>
#include "pt.h"
#include "payload_resources.h"

intptr_t commonfps_stable_elfldr_load(pid_t pid, const std::uint8_t* elf, std::size_t elf_size, intptr_t* base, std::size_t* size);
intptr_t commonfps_stable_elfldr_payload_args(pid_t pid, elfldr_payload_resources* owned);
int commonfps_stable_trace_continue_seen(void);
int commonfps_stable_trace_stop_seen(void);
unsigned commonfps_stable_import_resolved_count(void);
unsigned commonfps_stable_import_unresolved_count(void);
const char* commonfps_stable_first_unresolved(void);
}

namespace common_fps::ps5 {
namespace {

constexpr std::uint64_t kPtraceAuthId = 0x4800000000010003ULL;

using RemotePthreadCreate = int (*)(
    std::uintptr_t*,
    const void*,
    void* (*)(void*),
    void*);

struct RemoteBootstrapFunctions {
    void* debug_out = nullptr;
    void* elf_main = nullptr;
    void* payload_args = nullptr;
    RemotePthreadCreate pthread_create_fn = nullptr;
    int pthread_create_rc = -777;
    std::uint32_t start_thread = 1;
    int (*attr_init)(pthread_attr_t*) = nullptr;
    int (*attr_setstacksize)(pthread_attr_t*, std::size_t) = nullptr;
    int (*attr_destroy)(pthread_attr_t*) = nullptr;
};

static_assert(offsetof(RemoteBootstrapFunctions, elf_main) == 0x08);
static_assert(offsetof(RemoteBootstrapFunctions, payload_args) == 0x10);
static_assert(offsetof(RemoteBootstrapFunctions, pthread_create_fn) == 0x18);
static_assert(offsetof(RemoteBootstrapFunctions, pthread_create_rc) == 0x20);
static_assert(offsetof(RemoteBootstrapFunctions, start_thread) == 0x24);
static_assert(sizeof(RemoteBootstrapFunctions) == 0x40);

extern "C" const std::uint8_t commonfps_stable_stager_trap[];

// The stager's bytes are copied into SceShellUI and run there: it must not reference
// anything outside its own span (no stack protector GOT loads, 2026-12-02 thread=0).
extern "C" __attribute__((used, noinline, no_stack_protector, section(".commonfps_stager.1")))
int commonfps_stable_stager(RemoteBootstrapFunctions* functions) {
    if (functions->start_thread != 0) {
        std::uintptr_t thread = 0;
        pthread_attr_t attr;
        int rc = functions->attr_init(&attr);
        if(rc == 0) {
            rc = functions->attr_setstacksize(&attr, 2u * 1024u * 1024u);
            if(rc == 0) rc = functions->pthread_create_fn(
                &thread, &attr,
                reinterpret_cast<void* (*)(void*)>(functions->elf_main),
                functions->payload_args);
            (void)functions->attr_destroy(&attr);
        }
        functions->pthread_create_rc = rc;
    } else {
        /*
         * PARITY TEST25 still exercises the exact target-stack stager call and
         * INT3/register-restore cycle, but this branch performs no remote
         * pthread_create and never enters the mapped renderer.
         */
        functions->pthread_create_rc = kPthreadCreateSkippedRc;
    }

    asm volatile(".global commonfps_stable_stager_trap\n"
                 "commonfps_stable_stager_trap:\n"
                 "int3");
    return 0;
}

extern "C" __attribute__((used, noinline, section(".commonfps_stager.2")))
int commonfps_stable_stager_end() {
    return 0;
}

std::size_t stager_size() noexcept {
    const auto begin =
        reinterpret_cast<std::uintptr_t>(&commonfps_stable_stager);
    const auto end =
        reinterpret_cast<std::uintptr_t>(&commonfps_stable_stager_end);
    return end > begin ? static_cast<std::size_t>(end - begin) : 0;
}

std::uintptr_t resolve_remote(pid_t pid, const char* symbol) noexcept {
    char nid[12]{};
    if (!nid_encode(symbol, nid))
        return 0;
    return static_cast<std::uintptr_t>(pt_resolve(pid, nid));
}

} // namespace

StableInjectionResult inject_shellui_stable(
    pid_t shellui_pid,
    const std::uint8_t* renderer_elf,
    std::size_t renderer_size,
    StableInjectionMode mode,
    std::uint64_t expected_epoch,
    PublishTrampolinePool publish_pool,
    void* publish_context) noexcept {

    StableInjectionResult result{};
    result.thread_start_requested =
        mode == StableInjectionMode::StartRendererThread;
    if (shellui_pid <= 0 || !renderer_elf || renderer_size < 64)
        return result;

    const pid_t self = getpid();
    const std::uint64_t original_auth = kernel_get_ucred_authid(self);
    if (original_auth == 0)
        return result;

    if (kernel_set_ucred_authid(self, kPtraceAuthId) != 0)
        return result;
    result.auth_changed = true;

    if (pt_attach(shellui_pid) == 0) {
        result.attached = true;
        pt_clear_regs_dirty();

        intptr_t elf_base = 0, remote_stager = 0, remote_functions = 0, remote_pool = 0;
        std::size_t elf_size = 0, code_size = 0;
        elfldr_payload_resources payload{0, -1, -1, -1, -1, 0};
        bool bootstrap_attempted = false, bootstrap_completed = false;
        do {
            const std::uintptr_t pthread_create =
                resolve_remote(shellui_pid, "pthread_create");
            if (pthread_create == 0)
                break;

            const intptr_t entry = commonfps_stable_elfldr_load(
                shellui_pid,
                renderer_elf, renderer_size, &elf_base, &elf_size);

            result.trace_continue_seen =
                commonfps_stable_trace_continue_seen() != 0;
            result.trace_stop_seen =
                commonfps_stable_trace_stop_seen() != 0;
            result.imports_resolved =
                commonfps_stable_import_resolved_count();
            result.imports_unresolved =
                commonfps_stable_import_unresolved_count();
            result.first_unresolved =
                commonfps_stable_first_unresolved();

            if (entry <= 0)
                break;
            result.elf_loaded = true;

            const intptr_t payload_args =
                commonfps_stable_elfldr_payload_args(shellui_pid, &payload);
            if (payload_args <= 0)
                break;
            if (pt_copyin(shellui_pid, &expected_epoch,
                    payload_args + offsetof(PayloadStartupContext, expected_epoch),
                    sizeof expected_epoch) != 0)
                break;
            result.payload_args_ready = true;

            // Optional: without a pool the renderer maps its own trampolines.
            if (publish_pool) {
                pt_call_result pool_res{0, -1};
                const int pool_rc = pt_mmap_ex(
                    shellui_pid,
                    0,
                    kTrampolinePoolSize,
                    PROT_READ | PROT_WRITE,
                    MAP_ANONYMOUS | MAP_PRIVATE,
                    -1,
                    0,
                    &pool_res);
                if (pool_res.completed && pool_res.value > 0)
                    remote_pool = static_cast<intptr_t>(pool_res.value);
                // Cancelled, or registers in doubt: stop, as for every remote call.
                if (pool_rc != 0)
                    break;
                if (remote_pool > 0) {
                    result.trampoline_pool_ready =
                        kernel_mprotect(
                            shellui_pid,
                            remote_pool,
                            kTrampolinePoolSize,
                            PROT_READ | PROT_WRITE | PROT_EXEC) == 0 &&
                        publish_pool(
                            publish_context,
                            static_cast<std::uintptr_t>(remote_pool),
                            kTrampolinePoolSize);
                    if (!result.trampoline_pool_ready &&
                        pt_munmap_cleanup(shellui_pid, remote_pool, kTrampolinePoolSize) == 0)
                        remote_pool = 0;
                }
            }

            code_size = stager_size();
            if (code_size == 0)
                break;

            pt_call_result stager_res{0, -1};
            const int stager_rc = pt_mmap_ex(
                shellui_pid,
                0,
                code_size,
                PROT_READ | PROT_WRITE,
                MAP_ANONYMOUS | MAP_PRIVATE,
                -1,
                0,
                &stager_res);
            if (stager_res.completed && stager_res.value > 0)
                remote_stager = static_cast<intptr_t>(stager_res.value);
            if (stager_rc != 0 || remote_stager <= 0)
                break;

            if (kernel_mprotect(
                    shellui_pid,
                    remote_stager,
                    code_size,
                    PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
                break;
            }

            if (pt_copyin(
                    shellui_pid,
                    reinterpret_cast<const void*>(&commonfps_stable_stager),
                    remote_stager,
                    code_size) != 0) {
                break;
            }
            result.remote_stager_ready = true;

            RemoteBootstrapFunctions functions{};
            functions.elf_main = reinterpret_cast<void*>(entry);
            functions.payload_args = reinterpret_cast<void*>(payload_args);
            functions.pthread_create_fn =
                reinterpret_cast<RemotePthreadCreate>(pthread_create);
            functions.start_thread = result.thread_start_requested ? 1U : 0U;
            functions.attr_init = reinterpret_cast<decltype(functions.attr_init)>(resolve_remote(shellui_pid,"pthread_attr_init"));
            functions.attr_setstacksize = reinterpret_cast<decltype(functions.attr_setstacksize)>(resolve_remote(shellui_pid,"pthread_attr_setstacksize"));
            functions.attr_destroy = reinterpret_cast<decltype(functions.attr_destroy)>(resolve_remote(shellui_pid,"pthread_attr_destroy"));
            if(!functions.attr_init || !functions.attr_setstacksize || !functions.attr_destroy) break;

            pt_call_result func_res{0, -1};
            const int func_rc = pt_mmap_ex(
                shellui_pid,
                0,
                sizeof(functions),
                PROT_READ | PROT_WRITE,
                MAP_ANONYMOUS | MAP_PRIVATE,
                -1,
                0,
                &func_res);
            if (func_res.completed && func_res.value > 0)
                remote_functions = static_cast<intptr_t>(func_res.value);
            if (func_rc != 0 || remote_functions <= 0)
                break;

            if (pt_copyin(
                    shellui_pid,
                    &functions,
                    remote_functions,
                    sizeof(functions)) != 0) {
                break;
            }
            result.remote_functions_ready = true;

            /*
             * Local PoC: validate the bootstrap trap before using a
             * separate remote stack. Original upstream contract follows:
             * Exact v1.0.0 pt_call2 parity: change RIP/arguments while
             * preserving the stopped ShellUI thread's original RSP/RBP.
             * The stager reaches INT3 before it can return.
             */
            // Identify the instruction, not every 0xcc byte in operands,
            // sanitizer instrumentation, or padding between functions.
            const auto stager_begin = reinterpret_cast<std::uintptr_t>(&commonfps_stable_stager);
            const auto local_trap = reinterpret_cast<std::uintptr_t>(commonfps_stable_stager_trap);
            if (local_trap < stager_begin || local_trap - stager_begin >= code_size ||
                *commonfps_stable_stager_trap != 0xcc) break;
            const std::uintptr_t trap = static_cast<std::uintptr_t>(remote_stager) +
                (local_trap - stager_begin);
            result.target_stack_preserved = true;
            // bootstrap_attempted means target code really began; a helper
            // failure before pt_continue leaves the mappings safe to release.
            const long bootstrap_rc = call_until_breakpoint_on_private_stack(
                shellui_pid,static_cast<std::uintptr_t>(remote_stager),
                static_cast<std::uint64_t>(remote_functions),0,0,0,0,0,trap,
                &result.registers_restored, &bootstrap_attempted);
            if(bootstrap_rc==-1) break;
            bootstrap_completed = true;

            RemoteBootstrapFunctions readback{};
            readback.pthread_create_rc = -777;
            if (pt_copyout(
                    shellui_pid,
                    remote_functions,
                    &readback,
                    sizeof(readback)) == 0 &&
                readback.pthread_create_rc != -777) {
                result.bootstrap_started = true;
                result.pthread_create_rc = readback.pthread_create_rc;
                result.pthread_create_ok =
                    result.thread_start_requested &&
                    readback.pthread_create_rc == 0;
            }
        } while (false);

        // A completed bootstrap no longer executes stager/functions. Renderer
        // ownership transfers only after a confirmed successful thread start.
        // Failed/unknown call or readback can mean pthread_create already ran.
        const bool stopped_safe = result.registers_restored && !pt_regs_dirty() &&
            (!result.trace_continue_seen || result.trace_stop_seen);
        const bool temporary_safe = !bootstrap_attempted || bootstrap_completed;
        const bool payload_safe = !bootstrap_attempted ||
            (bootstrap_completed && result.bootstrap_started && !result.pthread_create_ok);
        if (stopped_safe && temporary_safe) {
            if(remote_functions > 0 && pt_munmap_cleanup(shellui_pid, remote_functions, sizeof(RemoteBootstrapFunctions)))
                std::puts("injector: functions unmap failed");
            if(remote_stager > 0 && pt_munmap_cleanup(shellui_pid, remote_stager, code_size))
                std::puts("injector: stager unmap failed");
        } else if(remote_stager > 0 || remote_functions > 0) {
            std::puts("injector: uncertain bootstrap; retaining temporary mappings");
        }
        if(stopped_safe && payload_safe) {
            elfldr_payload_release(shellui_pid, &payload);
            if(remote_pool > 0 && !pt_regs_dirty() && pt_munmap_cleanup(shellui_pid, remote_pool, kTrampolinePoolSize))
                std::puts("injector: trampoline pool unmap failed");
            if(elf_base > 0 && !pt_regs_dirty() && pt_munmap_cleanup(shellui_pid, elf_base, elf_size))
                std::puts("injector: ELF unmap failed");
        } else if(!result.pthread_create_ok && (elf_base > 0 || payload.page > 0)) {
            std::puts("injector: uncertain/live renderer; retaining payload resources");
        }
        if (pt_regs_dirty())
            result.registers_restored = false;
        const bool safe_to_resume =
            result.registers_restored &&
            (!result.trace_continue_seen || result.trace_stop_seen);
        if (safe_to_resume) {
            result.detached = pt_detach(shellui_pid, 0) == 0;
            (void)kill(shellui_pid, SIGCONT);
        } else {
            // Keep SceShellUI stopped rather than resuming unrestored stager registers.
            if (result.trace_continue_seen && !result.trace_stop_seen) {
                (void)kill(shellui_pid, SIGSTOP);
                (void)pt_wait_stop(shellui_pid, 0, 1000);
            }
            result.target_left_stopped = pt_detach(shellui_pid, SIGSTOP) == 0;
            result.detached = false;
        }
    }

    if (kernel_set_ucred_authid(self, original_auth) == 0) {
        result.auth_restored =
            kernel_get_ucred_authid(self) == original_auth;
    }

    return result;
}

} // namespace common_fps::ps5
