#include "thread.h"
#include "gecko.h"
#include "panic.h"
#include "string.h"
#include "irq.h"

#define THREAD_STALLED_BIT 0x80000000
#define THREAD_RUNNING_BIT 0x00000001
#define THREAD_BLOCKED_BIT 0x40000000

extern thread_t __threads_start;
extern thread_t __threads_end;

thread_t* active_thread = NULL;
static u32 num_threads;
static thread_t *all_threads;


void __attribute__((noreturn)) thread_exited(u32 return_value)  {
    thread_t* thread = active_thread;
    thread->active = 0;
    thread->context.gprs[0] = return_value;

    while(1)
        yield(YIELD_CONTINUE);
}

void list_threads() {
    for (u32 i = 0; i < num_threads; i++) {
        gecko_printf("Thread %i:\n", i);
        gecko_printf("\tName: %s:\n", all_threads[i].thread_name);
        gecko_printf("\tStatus: %08x:\n", all_threads[i].active);
        gecko_printf("\n");
    }
}

void dump_thread(thread_t* thread) {
    gecko_printf("  R0-R3: %08x %08x %08x %08x\n", thread->context.gprs[0], thread->context.gprs[1], thread->context.gprs[2], thread->context.gprs[3]);
    gecko_printf("  R4-R7: %08x %08x %08x %08x\n", thread->context.gprs[4], thread->context.gprs[5], thread->context.gprs[6], thread->context.gprs[7]);
    gecko_printf(" R8-R11: %08x %08x %08x %08x\n", thread->context.gprs[8], thread->context.gprs[9], thread->context.gprs[10], thread->context.gprs[11]);
    gecko_printf("R12-R15: %08x %08x %08x %08x\n", thread->context.gprs[12], thread->context.gprs[13], thread->context.gprs[14], thread->context.pc);
    gecko_printf("CPSR: %08x\n", thread->context.cpsr);
}

// reinitialize the thread from it's initial state and returns
void reset_thread(thread_t* thread) {
    memset(thread->context.gprs, 0, 13 * 4);
    thread->context.gprs[13] = (u32)thread->initial_stack_pointer;
    thread->context.gprs[14] = (u32)thread_exited;
    thread->context.pc = (u32)thread->entry_point;
    thread->context.cpsr = 0x0000005f;
    thread->active = THREAD_RUNNING_BIT;
}

void start_thread(thread_t* thread) {
    thread_start_background(thread);
    yield_to(thread);
}

void thread_start_background(thread_t* thread) {
    if (thread->active) {
        panic2(0, PANIC_THREAD);
    }

    reset_thread(thread);
}

void yield(u32 mode) {

    //gecko_printf("%s Yielded\n", active_thread->thread_name);

    // If all threads are stalled, lets sleep the cpu
    if (mode != YIELD_CONTINUE) {
        u32 cookie = irq_kill(); // Disable interrupts while we check sleep logic
        active_thread->active |= mode == YIELD_STALL ? THREAD_STALLED_BIT : THREAD_BLOCKED_BIT;

        for (u32 i = 0; i < num_threads; i++) {
            if (all_threads[i].active < THREAD_BLOCKED_BIT) {
                goto dont_sleep; // This thread isn't blocked or stalled
            }
        }
        irq_wait();

dont_sleep:
        irq_restore(cookie);
    }

    // Just schedule in a simple round robbin.
    thread_t* next_thread = active_thread;
    do {
        next_thread = next_thread + 1;

        // Clamp, avoiding slow modulus operation
        if (next_thread == &__threads_end)
            next_thread = &__threads_start;

        // Ignore threads which are stopped or blocked
    } while (   (next_thread->active & THREAD_RUNNING_BIT) == 0
             || (next_thread->active & THREAD_BLOCKED_BIT) != 0);

    next_thread->active = THREAD_RUNNING_BIT;

    if (next_thread != active_thread) {
        //gecko_printf("yielding to %s\n", next_thread->thread_name);
        yield_to(next_thread);
    }
}

void thread_exception_exit_to(thread_t* thread) {
    // mark exception thread as stopped
    active_thread->active = 0;

    register thread_t* new_thread __asm__("r0") = thread;
    register thread_t** active_thread_ptr __asm__("r3") = &active_thread;

    __asm__ __volatile__ (
        "mov sp, %[initial_sp]  \n" // Reset exception stack to initial position
        "msr cpsr_c, #0xdf     \n" // Switch to system mode
        "b yield_to_load       \n"
        :
        : [initial_sp] "r" (active_thread->initial_stack_pointer),
        "r" (new_thread), // r0
        "r" (active_thread_ptr) // r3
    );
    __builtin_unreachable();
}

// stashes the current active thread
// needs to be called from an exception mode with banked registers
// Expects:
//   * previous LR (aka Thread PC) to be passed on the stack
//   * remaining thread state in user/system bank registers
// returns r0 = thread_t* active_thread
__attribute__((__naked__)) thread_t* stash_thread() {
    __asm__ __volatile__(
        // temporally free up a few registers
	    "push    {r0-r1}\n"

        "ldr     r1, =active_thread\n"
        "ldr     r0, [r1]\n"         // r0 = active_thread (return value)

        // store r2 though r14
        "add     r1, r0, %[r2_offset]\n" // r1 = &active_thread->context.gprs[2]
        "stm     r1, {r2-lr}^\n" // the ^ means store from user/system banks

        // copy the r0, r1 that we pushed onto the stack before
        "pop     {r4, r5}\n"
        "stm     r0, {r4, r5}\n"

        // store thread's PC, which is sitting on the stack"
        "pop     {r3}\n"
        "str     r3, [r0, %[pc_offset]]\n"

        // store thread's CPSR, which can be found in SPSR
        "mrs	 r2, spsr\n"
        "str     r2, [r0, %[cpsr_offset]]\n"

        "bx      lr\n"
    :
    : [r2_offset]   "I" (__builtin_offsetof(thread_t, context.gprs[2])),
      [pc_offset]   "I" (__builtin_offsetof(thread_t, context.pc)),
      [cpsr_offset] "I" (__builtin_offsetof(thread_t, context.cpsr))
    );
    _Static_assert(__builtin_offsetof(thread_t, context.gprs[0]) == 0, "asm expects context.gprs[0] at offset 0");
}

__attribute__ ((__section__(".atomic")))
void atomic_thread_unblock(thread_t* thread) {
    thread->active &= ~THREAD_BLOCKED_BIT;
}

// Main thread is kind of a dummy thread to represent the initial
// thread that runs _start and main.
REGISTER_THREAD(main_thread, NULL, NULL);

__attribute__ ((constructor)) void threadding_init() {
    num_threads = &__threads_end - &__threads_start;
    all_threads = &__threads_start;

    // Activate main thread
    main_thread.active = 1;
    active_thread = &main_thread;
}