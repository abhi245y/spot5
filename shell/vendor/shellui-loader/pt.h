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

#pragma once

#include <stdint.h>
#include <sys/types.h>
#include <machine/reg.h>

// How long pt_attach waits for another tracer to let go of the target.
#define PT_ATTACH_BUSY_MS 5000U
int pt_attach(pid_t pid);
unsigned pt_attach_retry_ms(int err, unsigned waited_ms);
int pt_detach(pid_t pid, int sig);
// Steps lwp, the thread whose registers are borrowed: 0 done, 1 lwp crashed in our call and is
// stopped, -1 unknown.
int pt_step_timeout(pid_t pid, pid_t lwp, unsigned timeout_ms);
int pt_cleanup_step_timeout(pid_t pid, pid_t lwp, unsigned timeout_ms);
typedef struct pt_call_result {
  int completed; /* non-zero when the remote call returned before abort or restore error */
  long value;    /* r_rax from the completed call */
} pt_call_result;

int pt_call_ex(pid_t pid, intptr_t addr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, pt_call_result* out);
long pt_call(pid_t pid, intptr_t addr, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);
int pt_continue(pid_t pid, int sig);

int pt_follow_fork(pid_t pid);
int pt_follow_exec(pid_t pid);

pid_t pt_await_child(pid_t pid);
int pt_await_exec(pid_t pid);

int pt_getregs(pid_t pid, struct reg *r);
int pt_setregs(pid_t pid, const struct reg *r);


int pt_copyin(pid_t pid, const void* buf, intptr_t addr, size_t len);
int pt_copyout(pid_t pid, intptr_t addr, void* buf, size_t len);

int pt_setchar(pid_t pid, intptr_t addr, char val);
int pt_setshort(pid_t pid, intptr_t addr, short val);
int pt_setint(pid_t pid, intptr_t addr, int val);
int pt_setlong(pid_t pid, intptr_t addr, long val);

char  pt_getchar(pid_t pid, intptr_t addr);
short pt_getshort(pid_t pid, intptr_t addr);
int   pt_getint(pid_t pid, intptr_t addr);
long  pt_getlong(pid_t pid, intptr_t addr);

int pt_syscall_ex(pid_t pid, int sysno, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, pt_call_result* out);
long pt_syscall(pid_t pid, int sysno, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);
long pt_cleanup_syscall(pid_t pid, int sysno, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5);
intptr_t pt_resolve(pid_t pid, const char* nid);
int pt_backtrace(pid_t pid, char* addr2line, size_t size);

int pt_mmap_ex(pid_t pid, intptr_t addr, size_t len, int prot, int flags,
	       int fd, off_t off, pt_call_result* out);
intptr_t pt_mmap(pid_t pid, intptr_t addr, size_t len, int prot, int flags,
		 int fd, off_t off);
int pt_msync(pid_t, intptr_t addr, size_t len, int flags);
int pt_munmap(pid_t pid, intptr_t addr, size_t len);
int pt_munmap_cleanup(pid_t pid, intptr_t addr, size_t len);
int pt_mprotect(pid_t pid, intptr_t addr, size_t len, int prot);

int pt_socket_ex(pid_t pid, int domain, int type, int protocol, pt_call_result* out);
int pt_socket(pid_t pid, int domain, int type, int protocol);
int pt_setsockopt(pid_t pid, int fd, int level, int optname, intptr_t optval,
		  uint32_t optlen);

int pt_bind(pid_t pid, int sockfd, intptr_t addr, uint32_t addrlen);
ssize_t pt_recvmsg(pid_t pid, int fd, intptr_t msg, int flags);

int pt_close(pid_t pid, int fd);
int pt_close_cleanup(pid_t pid, int fd);

int pt_dup2(pid_t pid, int oldfd, int newfd);
int pt_rdup(pid_t pid, pid_t other_pid, int fd);
int pt_pipe_ex(pid_t pid, intptr_t pipefd, pt_call_result* out);
int pt_pipe(pid_t pid, intptr_t pipefd);
int pt_signal(pid_t pid, int signum, intptr_t handler);
void pt_perror(pid_t pid, const char *s);

intptr_t pt_sceKernelGetProcParam(pid_t pid);
intptr_t pt_getargv(pid_t pid);

// Remote execution budget; cancellation polling leaves the watchdog cleanup window.
#define PT_CALL_TIMEOUT_MS 20000U
#define PT_CALL_POLL_MS 50U
// Cleanup-only budget: one short deadline per call, ignores the abort flag.
#define PT_CLEANUP_TIMEOUT_MS 2000U
// All cleanup after the abort shares this window (abort 80 s, kill 90 s).
#define PT_CLEANUP_WINDOW_MS 5000U
int pt_wait_stop(pid_t pid, int* status, unsigned timeout_ms);
int pt_wait_call_stop(pid_t pid, int* status, unsigned timeout_ms);
// The target's other threads run while one is borrowed, and a signal for any of them stops it
// too. These two wait for the stop they were started for: signals for other threads are passed
// on at once, one for the borrowed thread is kept until its registers are back.
#define PT_WAIT_CLEANUP 1  // ignore the abort flag
#define PT_WAIT_STEPPING 2 // lwp is being single-stepped
int pt_wait_trap(pid_t pid, pid_t lwp, unsigned timeout_ms, int flags);
int pt_wait_attached(pid_t pid, unsigned timeout_ms);
// After a failed wait: 0 once the target is known to be stopped, whichever way.
int pt_confirm_stop(pid_t pid, pid_t lwp);
// Hands the kept signals back; the result belongs in the next pt_continue or pt_detach (0: none).
int pt_take_kept(pid_t pid);
int pt_setstep(pid_t lwp);
int pt_step_process(pid_t pid); // the thread that stopped last
int pt_thr_kill(pid_t pid, pid_t lwp, int sig);
// For the loader's log: how many signals came in between, the last one, and why a call failed.
const char* pt_trouble(void);
int pt_lwpid(pid_t pid, pid_t* out);
int pt_getfpregs(pid_t pid, struct fpreg* r);
int pt_setfpregs(pid_t pid, const struct fpreg* r);
int pt_regs_dirty(void);
void pt_clear_regs_dirty(void);
