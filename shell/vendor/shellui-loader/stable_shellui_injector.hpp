/*
 * Common FPS for PS5
 * Copyright (C) 2026 porhe911
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <sys/types.h>

namespace common_fps::ps5 {

enum class StableInjectionMode : std::uint8_t {
    StartRendererThread,
    ExerciseStagerWithoutThread,
};

// The first six words retain the elfldr payload ABI; the overlay identity follows.
struct PayloadStartupContext {
    std::uint64_t payload_args[6];
    std::uint64_t expected_epoch;
};
static_assert(offsetof(PayloadStartupContext, expected_epoch) == 0x30);

inline constexpr int kPthreadCreateSkippedRc = -778;

struct StableInjectionResult {
    bool auth_changed = false;
    bool auth_restored = false;
    bool attached = false;
    bool elf_loaded = false;
    bool payload_args_ready = false;
    bool remote_stager_ready = false;
    bool remote_functions_ready = false;
    bool target_stack_preserved = false;
    bool bootstrap_started = false;
    bool thread_start_requested = false;
    bool pthread_create_ok = false;
    bool registers_restored = true;
    bool target_left_stopped = false;
    bool detached = false;
    bool trace_continue_seen = false;
    bool trace_stop_seen = false;
    bool trampoline_pool_ready = false;
    int pthread_create_rc = -1;
    unsigned imports_resolved = 0;
    unsigned imports_unresolved = 0;
    const char* first_unresolved = nullptr;
};

// Hook trampolines for the renderer: one RWX page, protected from here because
// an mprotect inside SceShellUI can be refused on 14.xx.
inline constexpr std::size_t kTrampolinePoolSize = 0x4000;

// Called with the mapped pool before the renderer thread starts. Returning
// false releases the pool; injection then continues without one.
using PublishTrampolinePool =
    bool (*)(void* context, std::uintptr_t pool, std::size_t size);

/*
 * Reconstruct the hardware-proven v0.28b loader contract:
 *
 *   debugger auth -> one PT_ATTACH -> ELF map -> full payload args
 *   -> remote pthread_create -> PT_DETACH(0) -> restore original auth
 *
 * The controller never replaces a live ShellUI thread with the payload entry.
 */
[[nodiscard]] StableInjectionResult inject_shellui_stable(
    pid_t shellui_pid,
    const std::uint8_t* renderer_elf,
    std::size_t renderer_size,
    StableInjectionMode mode =
        StableInjectionMode::StartRendererThread,
    std::uint64_t expected_epoch = 0,
    PublishTrampolinePool publish_pool = nullptr,
    void* publish_context = nullptr) noexcept;

} // namespace common_fps::ps5
