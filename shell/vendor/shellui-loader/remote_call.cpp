/* Copyright (C) 2026 porhe911; local PoC hardening 2026.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "remote_call.hpp"
#include <cstring>
#include <sys/mman.h>
extern "C" {
#include "pt.h"
#include "loader_control.h"
}
namespace common_fps::ps5 {
long call_until_breakpoint_on_private_stack(pid_t pid,std::uintptr_t address,
    std::uint64_t a0,std::uint64_t a1,std::uint64_t a2,std::uint64_t a3,std::uint64_t a4,std::uint64_t a5,
    std::uintptr_t expected_trap,bool* registers_restored,bool* target_executed) noexcept {
    if(registers_restored)*registers_restored=!pt_regs_dirty();
    if(target_executed)*target_executed=false;
    if(pid<=0||!address||!expected_trap||pt_regs_dirty())return -1;
    constexpr std::size_t stack_size=128*1024;
    pt_call_result mmap_res{0,-1};
    const int mmap_rc=pt_mmap_ex(pid,0,stack_size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0,&mmap_res);
    const intptr_t stack=mmap_res.completed?static_cast<intptr_t>(mmap_res.value):-1;
    if(pt_regs_dirty()) {
        if(registers_restored)*registers_restored=false;
        return -1;
    }
    if(mmap_rc!=0) {
        if(stack>0) {
            (void)pt_munmap_cleanup(pid,stack,stack_size);
            if(registers_restored&&pt_regs_dirty())*registers_restored=false;
        }
        return -1;
    }
    if(stack<=0)return -1;
    pid_t lwp=0;
    reg saved{},remote{},stopped{};fpreg saved_fp{};
    if(pt_lwpid(pid,&lwp)||lwp<=0||pt_getregs(lwp,&saved)||pt_getfpregs(lwp,&saved_fp)) {
        (void)pt_munmap_cleanup(pid,stack,stack_size);
        if(registers_restored&&pt_regs_dirty())*registers_restored=false;
        return -1;
    }
    // Clear TF, DF, NT, RF and AC so the stager enters with SysV-clean flags.
    constexpr std::uint64_t kClearRflags=0x54500ULL;
    remote=saved;remote.r_rip=address;remote.r_rsp=(std::uintptr_t(stack)+stack_size-8);remote.r_rax=0;
    remote.r_rflags&=~static_cast<decltype(remote.r_rflags)>(kClearRflags);
    remote.r_rdi=a0;remote.r_rsi=a1;remote.r_rdx=a2;remote.r_rcx=a3;remote.r_r8=a4;remote.r_r9=a5;
    bool dirty=false,continued=false,stopped_ok=true,ok=false;
    if(!pt_setregs(lwp,&remote)) {
        dirty=true;
        if(!overlay_cancelled()&&!pt_continue(pid,0)) {
            if(target_executed)*target_executed=true;
            continued=true;
            // 1: the stager crashed on our thread, which is stopped. Signals of other threads went on.
            const int trapped=pt_wait_trap(pid,lwp,PT_CALL_TIMEOUT_MS,0);
            stopped_ok=trapped>=0;
            pid_t stop_lwp=0;
            if(trapped==0&&!pt_lwpid(pid,&stop_lwp)&&stop_lwp==lwp&&
                !pt_getregs(lwp,&stopped)&&
                std::uintptr_t(stopped.r_rip)==expected_trap+1)ok=true;
        }
    }
    if(continued&&!stopped_ok)stopped_ok=pt_confirm_stop(pid,lwp)==0;
    if(!stopped_ok) {
        if(registers_restored)*registers_restored=false;
        return -1; // Never write registers/memory while target runs.
    }
    if(dirty) {
        // Always attempt both restores; short-circuiting would leave stager GPRs live.
        const int fp_rc=pt_setfpregs(lwp,&saved_fp);
        const int reg_rc=pt_setregs(lwp,&saved);
        if(fp_rc!=0||reg_rc!=0) {
            if(registers_restored)*registers_restored=false;
            return -1;
        }
    }
    if(pt_munmap_cleanup(pid,stack,stack_size)||pt_regs_dirty()) {
        if(registers_restored&&pt_regs_dirty())*registers_restored=false;
        return -1;
    }
    return ok?long(stopped.r_rax):-1;
}
}
