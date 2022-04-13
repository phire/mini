
#include "mutex.h"
#include "thread.h"

// Because ARM is missing an atomic compare and exchange instruction, we
// need a workaround.

// We put all functions that need to be atomic in a special .atomic section.
// Then put this .atomic section at the end of memory and the thread scheduler
// can do a simple check to make sure the program counter isn't inside
// the atomic section before preempting


extern thread_t* active_thread;

__attribute__((__section__(".atomic"))) static u32 atomic_try_lock(mutex_t* mutex, u32 val) {
    if (*mutex == 0) {
        *mutex = val;
        return 1;
    }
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