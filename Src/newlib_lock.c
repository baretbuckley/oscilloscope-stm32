/* newlib takes a lock around every printf on stdout, around malloc and in a
   few other places. the toolchain's own lock functions do nothing, which
   is fine with one thread but lets two tasks printing at once tear each
   other's lines and stdout's buffer pointers. these hand every lock to one
   recursive FreeRTOS mutex. nothing holds it for long, so one is enough.

   before the scheduler runs, while it is suspended, and in an interrupt
   they do nothing: there is only one thread then, or no waiting allowed.
   no interrupt may printf or malloc */

#include <stdbool.h>
#include <sys/lock.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

struct __lock {
  char unused;
};

/* newlib's static locks. this file replaces the toolchain's lock.o, which
   defines them along with the functions below */
struct __lock __lock___sinit_recursive_mutex;
struct __lock __lock___sfp_recursive_mutex;
struct __lock __lock___atexit_recursive_mutex;
struct __lock __lock___at_quick_exit_mutex;
struct __lock __lock___malloc_recursive_mutex;
struct __lock __lock___env_recursive_mutex;
struct __lock __lock___tz_mutex;
struct __lock __lock___dd_hash_mutex;
struct __lock __lock___arc4random_mutex;

static SemaphoreHandle_t mutex;
static StaticSemaphore_t mutex_mem;

static bool can_wait(void)
{
  return xTaskGetSchedulerState() == taskSCHEDULER_RUNNING &&
         !xPortIsInsideInterrupt();
}

static void take(void)
{
  if (!can_wait())
    return;
  if (mutex == NULL) {
    taskENTER_CRITICAL();
    if (mutex == NULL)
      mutex = xSemaphoreCreateRecursiveMutexStatic(&mutex_mem);
    taskEXIT_CRITICAL();
  }
  xSemaphoreTakeRecursive(mutex, portMAX_DELAY);
}

static void give(void)
{
  /* take did nothing: nothing to give back */
  if (can_wait() && mutex != NULL &&
      xSemaphoreGetMutexHolder(mutex) == xTaskGetCurrentTaskHandle())
    xSemaphoreGiveRecursive(mutex);
}

/* every lock is the same mutex, so a lock only needs some address */
void __retarget_lock_init(_LOCK_T *lock)
{
  *lock = &__lock___sinit_recursive_mutex;
}

void __retarget_lock_init_recursive(_LOCK_T *lock)
{
  *lock = &__lock___sinit_recursive_mutex;
}

void __retarget_lock_close(_LOCK_T lock)
{
  (void)lock;
}

void __retarget_lock_close_recursive(_LOCK_T lock)
{
  (void)lock;
}

void __retarget_lock_acquire(_LOCK_T lock)
{
  (void)lock;
  take();
}

void __retarget_lock_acquire_recursive(_LOCK_T lock)
{
  (void)lock;
  take();
}

int __retarget_lock_try_acquire(_LOCK_T lock)
{
  (void)lock;
  take();
  return 1;
}

int __retarget_lock_try_acquire_recursive(_LOCK_T lock)
{
  (void)lock;
  take();
  return 1;
}

void __retarget_lock_release(_LOCK_T lock)
{
  (void)lock;
  give();
}

void __retarget_lock_release_recursive(_LOCK_T lock)
{
  (void)lock;
  give();
}
