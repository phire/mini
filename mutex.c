
#include "mutex.h"
#include "thread.h"
#include "irq.h"


extern thread_t* active_thread;

static u32 atomic_try_lock(mutex_t* mutex, u32 val) {
    disable_interrupts();
    if (*mutex == 0) {
        *mutex = val;
        enable_interrupts();
        return 1;
    }
    enable_interrupts();
    return 0;
}

void mutex_lock(mutex_t* mutex) {
    u32 val = (u32)active_thread; // we put our thread id in the mutex.

    while (!atomic_try_lock(mutex, val)) {
        yield(YIELD_CONTINUE);
    }
}

void mutex_release(mutex_t* mutex) {
    *mutex = 0;
}

int mutex_islocked(mutex_t* mutex) {
    return *mutex != 0;
}