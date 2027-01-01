// spot5 - Host test of bell::WrappedSemaphore as the console uses it, on a
// system that has a monotonic clock for conditions and on one that has not.
// SPDX-License-Identifier: GPL-3.0-or-later

#undef NDEBUG
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <time.h>

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <system_error>
#include <thread>

#include "WrappedSemaphore.h"

// These stand in front of the C library's.
static bool gRefuseClock = false, gRefuseAttr = false, gRefuseAll = false;
static std::atomic<bool> gRefuseWait{false};
static std::atomic<int> gWaits{0};
extern "C" int pthread_condattr_setclock(pthread_condattr_t* attr,
                                         clockid_t clock) noexcept {
  using Call = int (*)(pthread_condattr_t*, clockid_t);
  static const auto real =
      reinterpret_cast<Call>(dlsym(RTLD_NEXT, "pthread_condattr_setclock"));
  return gRefuseClock ? EINVAL : real(attr, clock);
}
extern "C" int pthread_cond_init(pthread_cond_t* cond,
                                 const pthread_condattr_t* attr) noexcept {
  using Call = int (*)(pthread_cond_t*, const pthread_condattr_t*);
  static const auto real =
      reinterpret_cast<Call>(dlsym(RTLD_NEXT, "pthread_cond_init"));
  return gRefuseAll || (gRefuseAttr && attr != nullptr) ? ENOMEM
                                                        : real(cond, attr);
}
// The version matters: an unversioned lookup may find the one of 1999.
template <class Call>
static Call versioned(const char* name) {
  void* found = dlvsym(RTLD_NEXT, name, "GLIBC_2.3.2");
  return reinterpret_cast<Call>(found ? found : dlsym(RTLD_NEXT, name));
}
extern "C" int pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex) {
  using Call = int (*)(pthread_cond_t*, pthread_mutex_t*);
  static const auto real = versioned<Call>("pthread_cond_wait");
  ++gWaits;
  return gRefuseWait ? EINVAL : real(cond, mutex);
}
extern "C" int pthread_cond_timedwait(pthread_cond_t* cond,
                                      pthread_mutex_t* mutex,
                                      const struct timespec* until) {
  using Call = int (*)(pthread_cond_t*, pthread_mutex_t*, const struct timespec*);
  static const auto real = versioned<Call>("pthread_cond_timedwait");
  ++gWaits;
  return gRefuseWait ? EINVAL : real(cond, mutex, until);
}

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

static Clock::duration timed(bell::WrappedSemaphore& semaphore, long ms,
                             int expected) {
  const auto before = Clock::now();
  assert(semaphore.twait(ms) == expected);
  return Clock::now() - before;
}

static void check() {
  bell::WrappedSemaphore semaphore;

  // Nothing given: it really waits, and not much longer. On the wrong clock
  // it comes back at once, or never.
  const auto waited = timed(semaphore, 300, -1);
  assert(waited >= 290ms && waited < 1500ms);
  assert(timed(semaphore, 1100, -1) >= 1090ms);  // over a full second too
  assert(timed(semaphore, 0, -1) < 200ms);
  assert(timed(semaphore, -5000, -1) < 200ms);

  // Given before: counted, and taken without a wait.
  semaphore.give();
  semaphore.give();
  semaphore.give();
  assert(semaphore.wait() == 0);
  assert(timed(semaphore, 5000, 0) < 1s);
  assert(timed(semaphore, -1, 0) < 200ms);
  assert(semaphore.twait(0) == -1);

  // Given during the wait: it ends early.
  for (const bool limited : {true, false}) {
    std::thread giver([&] {
      std::this_thread::sleep_for(100ms);
      semaphore.give();
    });
    const auto before = Clock::now();
    assert((limited ? semaphore.twait(10000) : semaphore.wait()) == 0);
    assert(Clock::now() - before < 5s);
    giver.join();
  }
}

int main() {
  check();
  gRefuseClock = true;
  check();
  gRefuseClock = false;
  gRefuseAttr = true;
  check();
  gRefuseAttr = false;

  // No condition at all: nobody gets to wait on it.
  gRefuseAll = true;
  bool refused = false;
  try {
    bell::WrappedSemaphore semaphore;
  } catch (const std::system_error& e) {
    refused = e.code().value() == ENOMEM;
  }
  assert(refused);
  gRefuseAll = false;

  // Waiting fails: the same answers at the same time, and no spinning.
  gRefuseWait = true;
  gWaits = 0;
  check();
  assert(gWaits > 0 && gWaits < 1000);
  std::puts("semaphore: ok");
}
