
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
    void *initial_stack_pointer;
    const char *thread_name;
} thread_t;

#define REGISTER_THREAD(name, thread_main) \
    extern void* __##name##_stack; \
    struct thread_info name \
    __attribute__((__used__, __section__(".threads"))) = { \
        .active = 0, \
        .entry_point = thread_main, \
        .thread_name = #name \
    }; \
    __attribute__((constructor)) static void name##_ctor() { \
        name.initial_stack_pointer = &__##name##_stack;\
    }

void start_thread(thread_t* thread);
void exit_thread();
void yield(u32 stalled);
void yield_to(thread_t* thread);

void threadding_init();

#define THREAD_STALLED_BIT 0x80000000
#define THREAD_RUNNING_BIT 0x00000001


#endif
