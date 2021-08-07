
#ifndef THREAD_H
#define THREAD_H

#include "types.h"

struct cpu_context
{
    u32 gprs[15];
    u32 pc;
    u32 cpsr;
};

typedef struct thread_info {
    struct cpu_context context;
    u32 active;
    void (*entry_point)(void);
    u32  (*abort_fn)(void);
    void *initial_stack_pointer;
    const char *thread_name;
} thread_t;

#define REGISTER_THREAD(name, thread_main, thread_abort) \
    extern void* __##name##_stack; \
    struct thread_info name \
    __attribute__((__used__, __section__(".threads"))) = { \
        .active = 0, \
        .entry_point = thread_main, \
        .abort_fn = thread_abort, \
        .thread_name = #name \
    }; \
    __attribute__((constructor)) static void name##_ctor() { \
        name.initial_stack_pointer = &__##name##_stack;\
    }

// This thread has extra work, and is only yielding to make sure other
// threads can get work done.
#define YIELD_CONTINUE 0

// This thread is stalled on something, but the blockage might clear
// up on it's own
#define YIELD_STALL    1

// This thread is blocked on something, and another thread must
// explicitly unblock it
#define YIELD_BLOCK    2

void start_thread(thread_t* thread);
void exit_thread();
void yield(u32 mode);
void yield_to(thread_t* thread);

// Should only be called from an exception
// reinitialize the thread from it's initial state and returns
void restart_thread(thread_t* thread, u32 original_exception_stack);

// Switch to thread without persevering state of current thread
__attribute__((noreturn)) void switch_to(thread_t* thread, u32 original_exception_stack);

void atomic_thread_unblock(thread_t* thread);

#endif
