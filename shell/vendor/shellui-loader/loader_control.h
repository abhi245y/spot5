/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdlib.h>
/* The same lock-free atomic is used by C, C++, and the signal handler. */
#if __GCC_ATOMIC_INT_LOCK_FREE != 2
#error "Loader cancellation requires always-lock-free int atomics"
#endif
#ifdef __cplusplus
extern "C" {
#endif
extern int overlay_abort_requested;
static inline int overlay_cancelled(void) {
    return __atomic_load_n(&overlay_abort_requested, __ATOMIC_RELAXED);
}
static inline void overlay_cancel(void) {
    __atomic_store_n(&overlay_abort_requested, 1, __ATOMIC_RELAXED);
}
/* No logging, locks, allocation or stdio on the final watchdog path. */
static inline void overlay_watchdog_cutoff(void) { _Exit(1); }
#ifdef __cplusplus
}
#endif
