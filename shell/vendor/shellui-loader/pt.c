/* Copyright (C) 2024 John Törnblom

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.  */

#ifndef PT_HOST_TEST
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <sys/mman.h>

#include <ps5/kernel.h>
#else
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#endif

#include "pt.h"
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "loader_control.h"

static uint64_t
pt_now_ms(void) {
  struct timespec ts;
  if(clock_gettime(CLOCK_MONOTONIC, &ts))
    return UINT64_MAX;
  return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

/* Poll without resuming between slices. Recovery uses non-cancellable
 * pt_wait_stop instead, so an abort still permits a confirmed stop. */
int
pt_wait_call_stop(pid_t pid, int* status, unsigned timeout_ms) {
  const uint64_t deadline = pt_now_ms() + timeout_ms;
  for(;;) {
    const uint64_t now = pt_now_ms();
    if(overlay_cancelled()) { errno = ECANCELED; return -1; }
    if(now >= deadline) { errno = ETIMEDOUT; return -1; }
    unsigned remaining = (unsigned)(deadline - now);
    if(remaining > PT_CALL_POLL_MS) remaining = PT_CALL_POLL_MS;
    if(!pt_wait_stop(pid, status, remaining)) return 0;
    if(errno != ETIMEDOUT && errno != EINTR) return -1;
  }
}

/* Local hardening: sticky flag set whenever pt_call/pt_syscall fails to
 * restore the saved GPR state after modifying target registers. */
static int g_pt_regs_dirty = 0;

int
pt_regs_dirty(void) {
  return g_pt_regs_dirty;
}

void
pt_clear_regs_dirty(void) {
  g_pt_regs_dirty = 0;
}

/* Signals that reached the target while it was traced. */
static struct { pid_t lwp; int sig; } g_kept[8];
static unsigned g_kept_count, g_signals, g_old_steps;
static int g_last_signal, g_fail_errno, g_fail_signal;
static pid_t g_last_lwp;
static const char* g_fail_step = "none";

static void
pt_forget_signals(void) {
  g_kept_count = g_signals = g_old_steps = 0;
  g_last_signal = g_fail_errno = g_fail_signal = 0;
  g_last_lwp = 0;
  g_fail_step = "none";
}

static int
pt_failed(const char* step, int sig) {
  g_fail_errno = sig ? 0 : errno;
  g_fail_signal = sig;
  g_fail_step = step;
  return sig ? 1 : -1;
}

const char*
pt_trouble(void) {
  static char text[128];
  snprintf(text, sizeof(text), "signals=%u last=%d lwp=%d failed=%s errno=%d signal=%d%s",
           g_signals, g_last_signal, (int)g_last_lwp, g_fail_step, g_fail_errno, g_fail_signal,
           g_old_steps ? " step=old" : "");
  return text;
}

static int
pt_keep(pid_t lwp, int sig) {
  for(unsigned i = 0; i < g_kept_count; i++)
    if(g_kept[i].lwp == lwp && g_kept[i].sig == sig) return 0; /* one waits already, as in the kernel */
  if(g_kept_count == sizeof(g_kept) / sizeof(g_kept[0])) { errno = ENOSPC; return -1; }
  g_kept[g_kept_count].lwp = lwp;
  g_kept[g_kept_count++].sig = sig;
  return 0;
}

int
pt_take_kept(pid_t pid) {
  pid_t at = 0;
  int first = 0;
  if(g_kept_count && pt_lwpid(pid, &at)) at = 0;
  for(unsigned i = 0; i < g_kept_count; i++) {
    if(!first && g_kept[i].lwp == at) first = g_kept[i].sig; /* the stopped thread gets it as it goes on */
    else if(pt_thr_kill(pid, g_kept[i].lwp, g_kept[i].sig)) kill(pid, g_kept[i].sig);
  }
  g_kept_count = 0;
  return first;
}

static int
pt_is_crash(int sig) {
  return sig == SIGILL || sig == SIGBUS || sig == SIGSEGV || sig == SIGFPE || sig == SIGSYS;
}

/* One instruction of the borrowed thread, while all others run. Should a firmware refuse to arm one
 * thread, nothing ran yet: step the way it was done before 28 December 2026, which reaches the
 * thread that stopped last, so only when that is ours. */
static int
pt_start_step(pid_t pid, pid_t lwp) {
  pid_t at = 0;
  if(!pt_setstep(lwp)) return pt_continue(pid, 0);
  if(pt_lwpid(pid, &at) || at != lwp) return -1;
  g_old_steps++;
  return pt_step_process(pid);
}

int
pt_wait_trap(pid_t pid, pid_t lwp, unsigned timeout_ms, int flags) {
  const uint64_t deadline = pt_now_ms() + timeout_ms;
  for(;;) {
    const uint64_t now = pt_now_ms();
    int status = 0, pass;
    pid_t at = 0;
    if(now >= deadline) { errno = ETIMEDOUT; return pt_failed("wait", 0); }
    const unsigned left = (unsigned)(deadline - now);
    if((flags & PT_WAIT_CLEANUP) ? pt_wait_stop(pid, &status, left) :
       pt_wait_call_stop(pid, &status, left)) return pt_failed("wait", 0);
    pass = WSTOPSIG(status);
    if(pt_lwpid(pid, &at)) return pt_failed("lwpid", 0);
    if(pass == SIGTRAP && at == lwp) return 0;
    g_signals++;
    g_last_signal = pass;
    g_last_lwp = at;
    if(pass == SIGSTOP || pass == SIGCONT || pass == SIGTRAP) {
      pass = 0; /* left over from attaching, from an own stop or from an earlier call's step */
    } else if(at == lwp) {
      if(pt_is_crash(pass)) return pt_failed("call", pass); /* our call's doing: not the target's to handle */
      if(pt_keep(at, pass)) return pt_failed("keep", 0);
      pass = 0;
    }
    /* Everything runs again, lwp too: it must still stop after its one instruction. */
    const char* const failed = (flags & PT_WAIT_STEPPING) && pt_setstep(lwp) ? "setstep" :
                               pt_continue(pid, pass) ? "continue" : NULL;
    if(failed) {
      const int rc = pt_failed(failed, 0);
      if(pass) (void)pt_keep(at, pass); /* not handed on: later */
      return rc;
    }
  }
}

/* Only a stopped target answers pt_lwpid. One that is stopped already gives no new stop to wait
 * for: waiting for one froze the home screen (13.00, 28 December 2026). */
int
pt_confirm_stop(pid_t pid, pid_t lwp) {
  int status = 0;
  pid_t at = 0;
  if(!pt_lwpid(pid, &at)) return 0;
  if(kill(pid, SIGSTOP) || pt_wait_stop(pid, &status, 1000) || pt_lwpid(pid, &at)) return -1;
  const int sig = WSTOPSIG(status);
  if(sig == SIGSTOP || sig == SIGTRAP || sig == SIGCONT || (at == lwp && pt_is_crash(sig))) return 0;
  return pt_keep(at, sig);
}

int
pt_wait_attached(pid_t pid, unsigned timeout_ms) {
  const uint64_t deadline = pt_now_ms() + timeout_ms;
  for(;;) {
    const uint64_t now = pt_now_ms();
    int status = 0;
    if(now >= deadline) { errno = ETIMEDOUT; return -1; }
    if(pt_wait_stop(pid, &status, (unsigned)(deadline - now))) return -1;
    if(WSTOPSIG(status) == SIGSTOP) return 0;
    g_signals++;
    g_last_signal = WSTOPSIG(status);
    if(pt_continue(pid, g_last_signal == SIGCONT ? 0 : g_last_signal)) return -1;
  }
}

/* Another payload may be tracing the target: PT_ATTACH then fails with EBUSY.
 * Returns how long to wait before the next try, 0 to give up. */
unsigned
pt_attach_retry_ms(int err, unsigned waited_ms) {
  if(err != EBUSY || overlay_cancelled() || waited_ms >= PT_ATTACH_BUSY_MS)
    return 0;
  if(waited_ms < 50) return 50;
  return waited_ms < 500 ? waited_ms : 500;
}

#ifndef PT_HOST_TEST


static int
sys_ptrace(int request, pid_t pid, caddr_t addr, int data) {
  uint8_t privcaps[16] = {0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
                          0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff};
  pid_t mypid = getpid();
  uint8_t caps[16];
  uint64_t authid;
  int ret;

  if(!(authid=kernel_get_ucred_authid(mypid))) {
    return -1;
  }
  if(kernel_get_ucred_caps(mypid, caps)) {
    return -1;
  }

  if(kernel_set_ucred_authid(mypid, 0x4800000000010003l)) {
    return -1;
  }
  if(kernel_set_ucred_caps(mypid, privcaps)) {
    (void)kernel_set_ucred_authid(mypid, authid);
    (void)kernel_set_ucred_caps(mypid, caps);
    return -1;
  }

  ret = (int)syscall(SYS_ptrace, request, pid, addr, data);

  /* Local change: attempt both restorations even when the first fails. */
  int saved_errno = errno;
  int auth_rc = kernel_set_ucred_authid(mypid, authid);
  int caps_rc = kernel_set_ucred_caps(mypid, caps);
  uint8_t restored_caps[16];
  if(auth_rc || caps_rc || kernel_get_ucred_authid(mypid) != authid ||
     kernel_get_ucred_caps(mypid, restored_caps) ||
     memcmp(restored_caps, caps, sizeof(caps))) {
    return -1;
  }
  errno = saved_errno;
  return ret;
}


intptr_t
pt_resolve(pid_t pid, const char* nid) {
  intptr_t addr;

  if((addr=kernel_dynlib_resolve(pid, 0x1, nid))) {
    return addr;
  }

  return kernel_dynlib_resolve(pid, 0x2001, nid);
}


int
pt_trace_me(void) {
  return sys_ptrace(PT_TRACE_ME, 0, 0, 0);
}


int pt_wait_stop(pid_t pid, int* out, unsigned timeout_ms) {
  struct timespec began, now;
  if(clock_gettime(CLOCK_MONOTONIC, &began)) return -1;
  for(;;) {
    int status = 0;
    pid_t rc = waitpid(pid, &status, WNOHANG | WUNTRACED);
    if(rc == pid) { if(out) *out=status; if(WIFSTOPPED(status)) return 0; errno=ECHILD; return -1; }
    if(rc < 0 && errno != EINTR) return -1;
    if(clock_gettime(CLOCK_MONOTONIC, &now)) return -1;
    int64_t elapsed=(int64_t)(now.tv_sec-began.tv_sec)*1000+(now.tv_nsec-began.tv_nsec)/1000000;
    if(elapsed >= timeout_ms) { errno=ETIMEDOUT; return -1; }
    usleep(5000);
  }
}
int pt_lwpid(pid_t pid, pid_t* out) {
  struct ptrace_lwpinfo lwpinfo;
  memset(&lwpinfo, 0, sizeof(lwpinfo));
  if(sys_ptrace(PT_LWPINFO, pid, (caddr_t)&lwpinfo, sizeof(lwpinfo)) == -1) {
    return -1;
  }
  if(lwpinfo.pl_lwpid <= 0) {
    errno = ESRCH;
    return -1;
  }
  if(out) *out = (pid_t)lwpinfo.pl_lwpid;
  return 0;
}
int pt_getfpregs(pid_t pid, struct fpreg* r) { return sys_ptrace(PT_GETFPREGS,pid,(caddr_t)r,0); }
int pt_setfpregs(pid_t pid, const struct fpreg* r) { return sys_ptrace(PT_SETFPREGS,pid,(caddr_t)r,0); }

int
pt_attach(pid_t pid) {
  g_pt_regs_dirty = 0;
  pt_forget_signals();
  for(unsigned waited = 0; sys_ptrace(PT_ATTACH, pid, 0, 0) == -1;) {
    const unsigned delay = pt_attach_retry_ms(errno, waited);
    if(!delay) return -1;
    usleep(delay * 1000);
    waited += delay;
  }

  if(pt_wait_attached(pid, 3000) < 0) {
    pt_failed("attach", 0);
    kill(pid,SIGSTOP);
    (void)pt_wait_stop(pid,0,1000);
    (void)sys_ptrace(PT_DETACH,pid,0,0);
    kill(pid,SIGCONT); /* Nothing was changed yet: let it go on, and drop a SIGSTOP still waiting. */
    return -1;
  }

  return 0;
}


int
pt_detach(pid_t pid, int sig) {
  if(sys_ptrace(PT_DETACH, pid, 0, sig) == -1) {
    return -1;
  }

  return 0;
}


int
pt_follow_fork(pid_t pid) {
  if(sys_ptrace(PT_FOLLOW_FORK, pid, NULL, 1) == -1) {
    return -1;
  }

  if(sys_ptrace(PT_LWP_EVENTS, pid, NULL, 1) == -1) {
    return -1;
  }

  return 0;
}


int
pt_follow_exec(pid_t pid) {
  if(sys_ptrace(PT_LWP_EVENTS, pid, NULL, 1) == -1) {
    return -1;
  }

  return 0;
}



pid_t
pt_await_child(pid_t pid) {
  struct ptrace_lwpinfo lwpinfo;

  memset(&lwpinfo, 0, sizeof(lwpinfo));
  while(!(lwpinfo.pl_flags & PL_FLAG_FORKED)) {
    if(pt_wait_stop(pid, NULL, 3000) == -1) {
      return -1;
    }

    if(sys_ptrace(PT_LWPINFO, pid, (caddr_t)&lwpinfo, sizeof(lwpinfo)) == -1) {
      return -1;
    }
  }

  if(pt_wait_stop(lwpinfo.pl_child_pid, NULL, 3000) == -1) {
    return -1;
  }

  return lwpinfo.pl_child_pid;
}



int
pt_await_exec(pid_t pid) {
  struct ptrace_lwpinfo lwpinfo;

  memset(&lwpinfo, 0, sizeof(lwpinfo));
  while(!(lwpinfo.pl_flags & PL_FLAG_EXEC)) {
    if(pt_wait_stop(pid, NULL, 3000) == -1) {
      return -1;
    }

    if(sys_ptrace(PT_LWPINFO, pid, (caddr_t)&lwpinfo, sizeof(lwpinfo)) == -1) {
      return -1;
    }
  }

  return 0;
}

int
pt_step_timeout(pid_t pid, pid_t lwp, unsigned timeout_ms) {
  if(overlay_cancelled()) return -1;
  if(pt_start_step(pid, lwp)) {
    return pt_failed("step", 0);
  }

  return pt_wait_trap(pid, lwp, timeout_ms, PT_WAIT_STEPPING);
}


int
pt_setstep(pid_t lwp) {
  return sys_ptrace(PT_SETSTEP, lwp, 0, 0);
}


int
pt_step_process(pid_t pid) {
  return sys_ptrace(PT_STEP, pid, (caddr_t)1, 0);
}


int
pt_thr_kill(pid_t pid, pid_t lwp, int sig) {
  return (int)syscall(SYS_thr_kill2, pid, lwp, sig);
}


/* Cleanup-only step: ignores the watchdog flag so resources can still be
 * released, but stops on the call's own short deadline instead. */
int
pt_cleanup_step_timeout(pid_t pid, pid_t lwp, unsigned timeout_ms) {
  if(pt_start_step(pid, lwp)) {
    return pt_failed("step", 0);
  }

  return pt_wait_trap(pid, lwp, timeout_ms, PT_WAIT_STEPPING | PT_WAIT_CLEANUP);
}


int
pt_continue(pid_t pid, int sig) {
  if(sys_ptrace(PT_CONTINUE, pid, (caddr_t)1, sig) == -1) {
    return -1;
  }

  return 0;
}


int
pt_getint(pid_t pid, intptr_t addr) {
  return sys_ptrace(PT_READ_D, pid, (caddr_t)addr, 0);
}


int
pt_setint(pid_t pid, intptr_t addr, int val) {
  return sys_ptrace(PT_WRITE_D, pid, (caddr_t)addr, val);
}


int
pt_getregs(pid_t pid, struct reg *r) {
  return sys_ptrace(PT_GETREGS, pid, (caddr_t)r, 0);
}


int
pt_setregs(pid_t pid, const struct reg *r) {
  return sys_ptrace(PT_SETREGS, pid, (caddr_t)r, 0);
}



int
pt_copyin(pid_t pid, const void* buf, intptr_t addr, size_t len) {
  struct ptrace_io_desc iod = {
    .piod_op = PIOD_WRITE_D,
    .piod_offs = (void*)addr,
    .piod_addr = (void*)buf,
    .piod_len = len};
  int rc=sys_ptrace(PT_IO, pid, (caddr_t)&iod, 0);
  if(!rc && iod.piod_len != len) { errno=EIO; return -1; }
  return rc;
}


int
pt_setchar(pid_t pid, intptr_t addr, char val) {
  return pt_copyin(pid, &val, addr, sizeof(val));
}


int
pt_setshort(pid_t pid, intptr_t addr, short val) {
  return pt_copyin(pid, &val, addr, sizeof(val));
}


int
pt_setlong(pid_t pid, intptr_t addr, long val) {
  return pt_copyin(pid, &val, addr, sizeof(val));
}


int
pt_copyout(pid_t pid, intptr_t addr, void* buf, size_t len) {
  struct ptrace_io_desc iod = {
    .piod_op = PIOD_READ_D,
    .piod_offs = (void*)addr,
    .piod_addr = buf,
    .piod_len = len};
  int rc=sys_ptrace(PT_IO, pid, (caddr_t)&iod, 0);
  if(!rc && iod.piod_len != len) { errno=EIO; return -1; }
  return rc;
}


char
pt_getchar(pid_t pid, intptr_t addr) {
  char val = 0;

  pt_copyout(pid, addr, &val, sizeof(val));

  return val;
}


short
pt_getshort(pid_t pid, intptr_t addr) {
  short val = 0;

  pt_copyout(pid, addr, &val, sizeof(val));

  return val;
}


long
pt_getlong(pid_t pid, intptr_t addr) {
  long val = 0;

  pt_copyout(pid, addr, &val, sizeof(val));

  return val;
}

#endif

/* A request to the pid acts on the thread that stopped last, and that may change between two
 * requests: one thread's registers ended up in another (13.00, 28 December 2026). Ask once. */
static int
pt_borrow(pid_t pid, pid_t* lwp, struct reg* saved) {
  return pt_lwpid(pid, lwp) || pt_getregs(*lwp, saved) ? pt_failed("borrow", 0) : 0;
}

/* A thread that ran freely a moment ago may go on with its own registers although writing ours
 * succeeded. A system call leaves rbx alone: without this mark after the first step, ours did not take. */
#define PT_MARK 0x44434f52444dL
#define PT_NOT_TAKEN 1

/* One budget for the whole call, not one budget per instruction. A failed
 * step may still be running: never restore until a stop is confirmed.
 * cleanup mode ignores the abort flag: it only releases resources that are
 * already allocated in the confirmed-stopped target.
 * out records completed-call r_rax separately from cancellation or restore failure
 * so callers retain ownership of allocated remote mappings/descriptors. */
static int
pt_run_call(pid_t pid, pid_t lwp, struct reg* jmp_reg, const struct reg* bak_reg,
            uint64_t deadline, int cleanup, long mark, pt_call_result* out) {
  unsigned steps = 0;
  int failed = 0;
  int regs_fresh = 1;
  if(out) {
    out->completed = 0;
    out->value = -1;
  }
  while(jmp_reg->r_rsp <= bak_reg->r_rsp) {
    const uint64_t now = pt_now_ms();
    if((!cleanup && overlay_cancelled()) || now >= deadline ||
       ++steps > 256) {
      failed = 1;
      break; // Last successful step left the target stopped.
    }
    unsigned remaining = (unsigned)(deadline - now);
    if(cleanup ? pt_cleanup_step_timeout(pid, lwp, remaining) :
       pt_step_timeout(pid, lwp, remaining)) {
      if(pt_confirm_stop(pid, lwp)) {
        g_pt_regs_dirty = 1;
        return -1;
      }
      // The final remote step may have already completed before timeout/cancellation fired.
      if(pt_getregs(lwp, jmp_reg))
        regs_fresh = 0;
      failed = 1;
      break;
    }
    if(pt_getregs(lwp, jmp_reg)) {
      regs_fresh = 0;
      failed = 1;
      break;
    }
    if(steps == 1 && mark && jmp_reg->r_rbx != mark)
      return PT_NOT_TAKEN; /* one instruction of its own ran: nothing to put back */
  }
  if(regs_fresh && jmp_reg->r_rsp > bak_reg->r_rsp && out) {
    out->completed = 1;
    out->value = jmp_reg->r_rax;
  }
  if((!cleanup && overlay_cancelled()) || pt_now_ms() >= deadline)
    failed = 1;
  if(pt_setregs(lwp, bak_reg)) {
    g_pt_regs_dirty = 1;
    return -1;
  }
  return failed ? -1 : 0;
}


int
pt_call_ex(pid_t pid, intptr_t addr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, pt_call_result* out) {
  const uint64_t deadline = pt_now_ms() + PT_CALL_TIMEOUT_MS;
  struct reg jmp_reg;
  struct reg bak_reg;
  pid_t lwp = 0;

  if(out) {
    out->completed = 0;
    out->value = -1;
  }
  if(overlay_cancelled() || g_pt_regs_dirty) return -1;

  if(pt_borrow(pid, &lwp, &bak_reg)) {
    return -1;
  }

  memcpy(&jmp_reg, &bak_reg, sizeof(jmp_reg));
  jmp_reg.r_rip = addr;

  jmp_reg.r_rflags &= ~(1ULL << 10); /* Clear DF for the called function. */
  jmp_reg.r_rdi = a0;
  jmp_reg.r_rsi = a1;
  jmp_reg.r_rdx = a2;
  jmp_reg.r_rcx = a3;
  jmp_reg.r_r8  = a4;
  jmp_reg.r_r9  = a5;

  if(pt_setregs(lwp, &jmp_reg)) {
    return -1;
  }

  return pt_run_call(pid, lwp, &jmp_reg, &bak_reg, deadline, 0, 0, out);
}

long
pt_call(pid_t pid, intptr_t addr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
  pt_call_result res = {0, -1};
  if(pt_call_ex(pid, addr, a0, a1, a2, a3, a4, a5, &res) != 0)
    return -1;
  return res.value;
}

// Last getpid-stub result, logged by the parent: offset of 0f 05,
// -1 = stub unreadable (used +0xa), -3 = no syscall found, -2 = not run.
int pt_stub_syscall_at = -2;

static int
pt_syscall_run(pid_t pid, int sysno, uint64_t deadline, int cleanup,
               const uint64_t args[6], pt_call_result* out) {
  intptr_t addr = pt_resolve(pid, "HoLVWNanBBc");
  struct reg jmp_reg;
  struct reg bak_reg;
  pid_t lwp = 0;

  if(out) {
    out->completed = 0;
    out->value = -1;
  }
  if(!addr) {
    return -1;
  }
  // libkernel changes on every 13.xx firmware: find the syscall
  // instruction (0f 05) in the getpid stub instead of trusting +0xa.
  // Code pages may be execute-only: if the read fails, keep the proven
  // +0xa. Refuse only when the bytes were read and hold no syscall.
  uint8_t stub[0x20];
  size_t at = 0xa;
  if(pt_copyout(pid, addr, stub, sizeof(stub))) {
    pt_stub_syscall_at = -1;
  } else {
    if(stub[at] != 0x0f || stub[at + 1] != 0x05) {
      for(at = 0; at + 1 < sizeof(stub); at++) {
        if(stub[at] == 0x0f && stub[at + 1] == 0x05) break;
      }
      if(at + 1 >= sizeof(stub)) {
        pt_stub_syscall_at = -3;
        return -1;
      }
    }
    pt_stub_syscall_at = (int)at;
  }
  addr += at;

  for(int tries = 0; tries < 4; tries++) {
    if(pt_borrow(pid, &lwp, &bak_reg)) {
      return -1;
    }

    memcpy(&jmp_reg, &bak_reg, sizeof(jmp_reg));
    jmp_reg.r_rip = addr;
    jmp_reg.r_rax = sysno;
    jmp_reg.r_rbx = PT_MARK;

    jmp_reg.r_rdi = args[0];
    jmp_reg.r_rsi = args[1];
    jmp_reg.r_rdx = args[2];
    jmp_reg.r_r10 = args[3];
    jmp_reg.r_r8  = args[4];
    jmp_reg.r_r9  = args[5];

    if(pt_setregs(lwp, &jmp_reg)) {
      return -1;
    }

    const int rc = pt_run_call(pid, lwp, &jmp_reg, &bak_reg, deadline, cleanup, PT_MARK, out);
    if(rc != PT_NOT_TAKEN) return rc;
    pt_failed("registers", 0);
  }
  return -1;
}

int
pt_syscall_ex(pid_t pid, int sysno, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, pt_call_result* out) {
  if(out) {
    out->completed = 0;
    out->value = -1;
  }
  if(overlay_cancelled() || g_pt_regs_dirty) return -1;

  const uint64_t args[6] = {a0, a1, a2, a3, a4, a5};
  return pt_syscall_run(pid, sysno, pt_now_ms() + PT_CALL_TIMEOUT_MS, 0, args, out);
}

long
pt_syscall(pid_t pid, int sysno, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
  pt_call_result res = {0, -1};
  if(pt_syscall_ex(pid, sysno, a0, a1, a2, a3, a4, a5, &res) != 0)
    return -1;
  return res.value;
}

/* Cleanup-only syscall: the watchdog abort refuses all new work, but the
 * target is stopped and known descriptors/mappings must still be released. */
long
pt_cleanup_syscall(pid_t pid, int sysno, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
  pt_call_result res = {0, -1};

  /* After the abort (80 s) every cleanup call shares one window, so the
   * loader detaches before the watchdog's 90 s kill. */
  static uint64_t window_end;
  const uint64_t now = pt_now_ms();
  uint64_t deadline = now + PT_CLEANUP_TIMEOUT_MS;
  if(!overlay_cancelled()) {
    window_end = 0;
  } else {
    if(!window_end) window_end = now + PT_CLEANUP_WINDOW_MS;
    if(now >= window_end) return -1;
    if(deadline > window_end) deadline = window_end;
  }
  if(g_pt_regs_dirty) return -1;

  const uint64_t args[6] = {a0, a1, a2, a3, a4, a5};
  if(pt_syscall_run(pid, sysno, deadline, 1, args, &res) != 0)
    return -1;

  return res.value;
}

int
pt_mmap_ex(pid_t pid, intptr_t addr, size_t len, int prot, int flags,
	   int fd, off_t off, pt_call_result* out) {
  return pt_syscall_ex(pid, SYS_mmap, (uint64_t)addr, (uint64_t)len,
                       (uint64_t)prot, (uint64_t)flags,
                       (uint64_t)(int64_t)fd, (uint64_t)off, out);
}

intptr_t
pt_mmap(pid_t pid, intptr_t addr, size_t len, int prot, int flags,
	int fd, off_t off) {
  pt_call_result res = {0, -1};
  if(pt_mmap_ex(pid, addr, len, prot, flags, fd, off, &res) != 0)
    return -1;
  return (intptr_t)res.value;
}

int
pt_msync(pid_t pid, intptr_t addr, size_t len, int flags) {
  return (int)pt_syscall(pid, SYS_msync, (uint64_t)addr, (uint64_t)len,
                         (uint64_t)flags, (uint64_t)0, (uint64_t)0, (uint64_t)0);
}

int
pt_munmap(pid_t pid, intptr_t addr, size_t len) {
  return (int)pt_syscall(pid, SYS_munmap, (uint64_t)addr, (uint64_t)len,
                         (uint64_t)0, (uint64_t)0, (uint64_t)0, (uint64_t)0);
}

int
pt_munmap_cleanup(pid_t pid, intptr_t addr, size_t len) {
  return (int)pt_cleanup_syscall(pid, SYS_munmap, (uint64_t)addr, (uint64_t)len,
                                 (uint64_t)0, (uint64_t)0, (uint64_t)0,
                                 (uint64_t)0);
}

int
pt_mprotect(pid_t pid, intptr_t addr, size_t len, int prot) {
  return (int)pt_syscall(pid, SYS_mprotect, (uint64_t)addr, (uint64_t)len,
                         (uint64_t)prot, (uint64_t)0, (uint64_t)0, (uint64_t)0);
}

#ifndef PT_HOST_TEST

int
pt_socket_ex(pid_t pid, int domain, int type, int protocol, pt_call_result* out) {
  return pt_syscall_ex(pid, SYS_socket, (uint64_t)domain, (uint64_t)type,
                       (uint64_t)protocol, 0, 0, 0, out);
}

int
pt_socket(pid_t pid, int domain, int type, int protocol) {
  pt_call_result res = {0, -1};
  if(pt_socket_ex(pid, domain, type, protocol, &res) != 0)
    return -1;
  return (int)res.value;
}

int
pt_setsockopt(pid_t pid, int fd, int level, int optname, intptr_t optval,
	      socklen_t optlen) {
  return (int)pt_syscall(pid, SYS_setsockopt, fd, level, optname, optval,
			 optlen, 0);
}

int
pt_bind(pid_t pid, int sockfd, intptr_t addr, socklen_t addrlen) {
  return (int)pt_syscall(pid, SYS_bind, sockfd, addr, addrlen, 0, 0, 0);
}

ssize_t
pt_recvmsg(pid_t pid, int fd, intptr_t msg, int flags) {
  return (int)pt_syscall(pid, SYS_recvmsg, fd, msg, flags, 0, 0, 0);
}

int
pt_close(pid_t pid, int fd) {
  return (int)pt_syscall(pid, SYS_close, fd, 0, 0, 0, 0, 0);
}

int
pt_close_cleanup(pid_t pid, int fd) {
  return (int)pt_cleanup_syscall(pid, SYS_close, fd, 0, 0, 0, 0, 0);
}

int
pt_dup2(pid_t pid, int oldfd, int newfd) {
  return (int)pt_syscall(pid, SYS_dup2, oldfd, newfd, 0, 0, 0, 0);
}

int
pt_rdup(pid_t pid, pid_t other_pid, int fd) {
  return (int)pt_syscall(pid, 0x25b, other_pid, fd, 0, 0, 0, 0);
}

int
pt_pipe_ex(pid_t pid, intptr_t pipefd, pt_call_result* out) {
  intptr_t faddr = pt_resolve(pid, "-Jp7F+pXxNg");
  if(out) {
    out->completed = 0;
    out->value = -1;
  }
  if(!faddr) return -1;
  return pt_call_ex(pid, faddr, (uint64_t)pipefd, 0, 0, 0, 0, 0, out);
}

int
pt_pipe(pid_t pid, intptr_t pipefd) {
  pt_call_result res = {0, -1};
  if(pt_pipe_ex(pid, pipefd, &res) != 0)
    return -1;
  return (int)res.value;
}

int
pt_signal(pid_t pid, int signum, intptr_t handler) {
  intptr_t faddr = pt_resolve(pid, "VADc3MNQ3cM");
  return (int)pt_call(pid, faddr, signum, handler, 0, 0, 0, 0);
}

void
pt_perror(pid_t pid, const char *s) {
  intptr_t faddr = pt_resolve(pid, "9BcDykPmo1I");
  intptr_t addr = pt_call(pid, faddr, 0, 0, 0, 0, 0, 0);
  int err = pt_getint(pid, addr);
  char buf[255];

  strcpy(buf, s);
  strcat(buf, ": ");
  strcat(buf, strerror(err));
  puts(buf);
}

intptr_t
pt_sceKernelGetProcParam(pid_t pid) {
  intptr_t faddr = pt_resolve(pid, "959qrazPIrg");

  return pt_call(pid, faddr, 0, 0, 0, 0, 0, 0);
}

intptr_t
pt_getargv(pid_t pid) {
  intptr_t faddr = pt_resolve(pid, "FJmglmTMdr4");

  return pt_call(pid, faddr, 0, 0, 0, 0, 0, 0);
}
#endif
