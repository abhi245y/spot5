#include "WrappedSemaphore.h"

#include <errno.h>  // for ETIMEDOUT

#include <algorithm>     // for max
#include <atomic>        // for atomic_flag
#include <cstdio>        // for printf
#include <system_error>  // for system_error

using namespace bell;

static void require(int error, const char* what) {
  if (error != 0) {
    throw std::system_error(error, std::generic_category(), what);
  }
}

// A wait that fails comes back at once, and whoever waits in a loop would
// spin. Look at the count again a little later instead.
static void failedWait(pthread_mutex_t* mutex, int error) {
  static std::atomic_flag said = ATOMIC_FLAG_INIT;
  if (!said.test_and_set()) {
    printf("WrappedSemaphore: cannot wait (error %d), polling\n", error);
  }
  const struct timespec nap = {0, 10 * 1000000};
  pthread_mutex_unlock(mutex);
  nanosleep(&nap, nullptr);
  pthread_mutex_lock(mutex);
}

WrappedSemaphore::WrappedSemaphore(int) {
  require(pthread_mutex_init(&mutex, nullptr), "pthread_mutex_init");
  // A deadline on another clock than the condition's is always over already:
  // every wait would return at once and its thread would spin.
  pthread_condattr_t attr;
  if (pthread_condattr_init(&attr) == 0) {
    if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0 &&
        pthread_cond_init(&given, &attr) == 0) {
      clock = CLOCK_MONOTONIC;
    }
    pthread_condattr_destroy(&attr);
  }
  if (clock != CLOCK_MONOTONIC) {
    const int error = pthread_cond_init(&given, nullptr);
    if (error != 0) {
      pthread_mutex_destroy(&mutex);
    }
    require(error, "pthread_cond_init");
  }
}

WrappedSemaphore::~WrappedSemaphore() {
  pthread_cond_destroy(&given);
  pthread_mutex_destroy(&mutex);
}

int WrappedSemaphore::wait() {
  pthread_mutex_lock(&mutex);
  while (count == 0) {
    const int error = pthread_cond_wait(&given, &mutex);
    if (error != 0) {
      failedWait(&mutex, error);
    }
  }
  --count;
  pthread_mutex_unlock(&mutex);
  return 0;
}

int WrappedSemaphore::twait(long milliseconds) {
  milliseconds = std::max(milliseconds, 0L);
  struct timespec until;
  clock_gettime(clock, &until);
  until.tv_sec += milliseconds / 1000;
  until.tv_nsec += (milliseconds % 1000) * 1000000;
  if (until.tv_nsec >= 1000000000) {
    until.tv_sec += 1;
    until.tv_nsec -= 1000000000;
  }

  pthread_mutex_lock(&mutex);
  int error = 0;
  while (count == 0 && error != ETIMEDOUT) {
    error = pthread_cond_timedwait(&given, &mutex, &until);
    if (error != 0 && error != ETIMEDOUT) {
      failedWait(&mutex, error);
      struct timespec now;
      clock_gettime(clock, &now);
      if (now.tv_sec > until.tv_sec ||
          (now.tv_sec == until.tv_sec && now.tv_nsec >= until.tv_nsec)) {
        error = ETIMEDOUT;
      }
    }
  }
  const bool taken = count > 0;
  if (taken) {
    --count;
  }
  pthread_mutex_unlock(&mutex);
  return taken ? 0 : -1;
}

void WrappedSemaphore::give() {
  pthread_mutex_lock(&mutex);
  ++count;
  pthread_cond_signal(&given);
  pthread_mutex_unlock(&mutex);
}
