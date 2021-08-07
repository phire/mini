

.globl yield_to
.globl switch_to
.extern active_thread

.arm
.text


yield_to:
    # r0 = thread to yield to

    # disable interrupts
    mrs		r1, cpsr
	#orr		r3, r1, #(CPSR_IRQDIS|CPSR_FIQDIS)
	#msr		cpsr_c, r3

    # this is made easy because we can discard callee saved regsiters r0-r3

    # Get current thread object
    ldr r3, =active_thread
    ldr r2, [r3] /* r1 = active_thread->context */

    # store context of current thread.
    str r4,  [r2, #4 * 4]
    str r5,  [r2, #4 * 5]
    str r6,  [r2, #4 * 6]
    str r7,  [r2, #4 * 7]
    str r8,  [r2, #4 * 8]
    str r9,  [r2, #4 * 9]
    str r10, [r2, #4 * 10]
    str r11, [r2, #4 * 11]
    str r12, [r2, #4 * 12]
    str sp,  [r2, #4 * 13]
    str lr,  [r2, #4 * 14]
    str lr,  [r2, #4 * 15] @ Restore to caller
    str r1,  [r2, #4 * 16] @ CPSR

    # clear r0-r3 for sanity
    mov r4, #0
    str r4,  [r2, #4 * 0]
    str r4,  [r2, #4 * 1]
    str r4,  [r2, #4 * 2]
    str r4,  [r2, #4 * 3]

yield_to_load:

    # set new thread as active thread
    str r0, [r3]

    # Clear Block and Stalled bits
    mov r1, #1
    str r1, [r0, #4 * 17]

    # Restore all registers
    ldr r1,  [r0, #4 * 1]
    ldr r2,  [r0, #4 * 2]
    ldr r3,  [r0, #4 * 3]
    ldr r4,  [r0, #4 * 4]
    ldr r5,  [r0, #4 * 5]
    ldr r6,  [r0, #4 * 6]
    ldr r7,  [r0, #4 * 7]
    ldr r8,  [r0, #4 * 8]
    ldr r9,  [r0, #4 * 9]
    ldr r10, [r0, #4 * 10]
    ldr r11, [r0, #4 * 11]
    ldr r12, [r0, #4 * 12]
    ldr sp,  [r0, #4 * 13]
    ldr lr,  [r0, #4 * 14]

    # all registers are now loaded, except r0, PC (r15), and CSPR
    # switch to supervisor mode
    msr cpsr_c, #0xd3

    # restore CPSR (to SPSR, it will be moved to CPSR on return)
    ldr r14, [r0, #4 * 16] @ load new thread's CPSR
    msr spsr_c, r14 @ and move into SPSR. It will be moved to CSPR on return from supervisor mode

    ldr r14, [r0, #4 * 15] @ PC to return to
    ldr r0, [r0, #4 * 0] @ finally restore r0

    # return from supervisor mode, directly to the function which yeilded
    subs pc, r14, #0

switch_to:
    # r0 = thread to switch to
    # r1 = original_stack

    # reset the stack of whatever expcetion mode we are already in
    mov sp, r1

    # switch to system mode
    msr cpsr_c, #0xdf

    # load pointer of active thread
    ldr r3, =active_thread

    b yield_to_load

