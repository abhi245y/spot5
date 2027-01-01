#pragma once

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#elif __APPLE__
#include <dispatch/dispatch.h>  // for dispatch_semaphore_t
#elif _WIN32
#include <winsock2.h>
#else
#include <pthread.h>
#include <time.h>  // for clockid_t
#endif

namespace bell {

class WrappedSemaphore {
 private:
#ifdef ESP_PLATFORM
  SemaphoreHandle_t semaphoreHandle;
#elif __APPLE__
  dispatch_semaphore_t semaphoreHandle;
#elif _WIN32
  HANDLE semaphoreHandle;
#else
  // spot5: sem_timedwait only knows the wall clock, and a wait went on for
  // as long as that was set back. The console has no sem_clockwait.
  pthread_mutex_t mutex;
  pthread_cond_t given;
  clockid_t clock = CLOCK_REALTIME;  // the one `given` really waits by
  int count = 0;
#endif

 public:
  WrappedSemaphore(int maxVal = 200);
  ~WrappedSemaphore();

  int wait();
  int twait(long milliseconds = 10);
  void give();
};

}  // namespace bell
