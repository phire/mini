#include "thread.h"
#include "gecko.h"
#include "panic.h"
#include "string.h"
#include "irq.h"

extern void* __threads_start;
extern void* __threads_end;


thread_t* active_thread = NULL;

REGISTER_THREAD(main_thread, NULL);

void thread_exited(u32 return_value)  {
    thread_t* thread = active_thread;
    thread->active = 0;
    thread->context.gprs[0] = return_value;

    gecko_printf("thread %s exited with ret=%i\n", thread->thread_name, return_value);

    yield(1);
}

void start_thread(thread_t* thread) {
    gecko_printf("Starting thread %s at %x\n", thread->thread_name, (u32)thread->entry_point);
    gecko_printf("Stack is %x\n", (u32)thread->initial_stack_pointer);

    if (thread->active) {
        gecko_printf("ERROR: thread %s is already running\n", thread->thread_name);
        panic2(0, PANIC_THREAD);
    }

    memset(thread->context.gprs, 0, 13 * 4);
    thread->context.gprs[13] = (u32)thread->initial_stack_pointer;
    thread->context.gprs[14] = (u32)thread_exited;
    thread->context.pc = (u32)thread->entry_point;
    thread->context.cpsr = 0x0000005f;
    thread->active = 1;

    gecko_printf("Active thread is %s\n", active_thread->thread_name);

    yield_to(thread);

    gecko_printf("Yield returned\n");
}

void yield(u32 stalled) {

    u32 num_threads = ((u8*)&__threads_end - (u8*)&__threads_start) / sizeof (thread_t);
    thread_t *all_threads = (thread_t *)&__threads_start;
    u32 active_thread_idx = (active_thread - all_threads) / sizeof (thread_t);

    gecko_printf("%i threads\n", num_threads);


    gecko_printf("%s %i Yielded\n", active_thread->thread_name, active_thread_idx);

    // If all threads are stalled, lets sleep the cpu
    u32 cookie = irq_kill();
    if (stalled) {
        active_thread->active |= THREAD_STALLED_BIT;

        for (u32 i = 0; i < num_threads; i++) {
            if (all_threads[i].active < THREAD_STALLED_BIT) {
                goto dont_sleep; // This thread isn't stalled
            }
        }
        irq_wait();
    }

dont_sleep:
    // Just schedule in a simple round robbin.
    u32 next_thread = active_thread_idx + 1;

    if (next_thread == num_threads) // Avoid slow modulus operation
        next_thread = 0;

    irq_restore(cookie);

    gecko_printf("yielding to %i\n", next_thread);
    gecko_printf("%s\n", all_threads[next_thread].thread_name);
    thread_t *thread = &all_threads[next_thread];

    gecko_printf("  R0-R3: %08x %08x %08x %08x\n", thread->context.gprs[0], thread->context.gprs[1], thread->context.gprs[2], thread->context.gprs[3]);
    gecko_printf("  R4-R7: %08x %08x %08x %08x\n", thread->context.gprs[4], thread->context.gprs[5], thread->context.gprs[6], thread->context.gprs[7]);
    gecko_printf(" R8-R11: %08x %08x %08x %08x\n", thread->context.gprs[8], thread->context.gprs[9], thread->context.gprs[10], thread->context.gprs[11]);
    gecko_printf("R12-R15: %08x %08x %08x %08x\n", thread->context.gprs[12], thread->context.gprs[13], thread->context.gprs[14], thread->context.pc);
    gecko_printf("CPSR: %08x\n", thread->context.cpsr);

    if (next_thread != active_thread_idx) {
        yield_to(&all_threads[next_thread]);
    }
}


void threadding_init() {
    main_thread.active = 1;
    main_thread.initial_stack_pointer = &__main_thread_stack;

    active_thread = &main_thread;
}