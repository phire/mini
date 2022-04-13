/*
	mini - a Free Software replacement for the Nintendo/BroadOn IOS.
	exception handling

Copyright (C) 2008, 2009	Hector Martin "marcan" <marcan@marcansoft.com>

# This code is licensed to you under the terms of the GNU GPL, version 2;
# see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
*/

.globl v_undf
.globl v_swi
.globl v_instr_abrt
.globl v_data_abrt
.globl v_reserved
.globl v_fiq

.globl exc_setup_stack
.extern __exc_thread_stack
.extern exc_handler
.extern thread_exception_exit_to
.extern stash_thread
.extern exc_thread
.extern active_thread

exc_setup_stack:
	mrs	r0, cpsr

	@ Switch to FIQ mode
	msr cpsr_c, #0xd1
	@ Setup exception stack
	ldr	sp, =__exc_thread_stack

	@ Switch to SVC mode
	msr cpsr_c, #0xd3
	@ Setup exception stack
	ldr	sp, =__exc_thread_stack

	@ Switch to ABORT mode
	msr cpsr_c, #0xd7
	@ Setup exception stack
	ldr	sp, =__exc_thread_stack

	@ Switch to UNDF mode
	msr cpsr_c, #0xdb
	@ Setup exception stack
	ldr	sp, =__exc_thread_stack

	@ Restore mode
	msr cpsr_c, r0
	bx	lr

.pool

v_undf:
	push 	{lr}
	blx 	stash_thread

	mov		r2, r0
	mov		r0, #1

	b 		v_common

v_swi:
	push 	{lr}
	blx 	stash_thread

	mov		r2, r0
	mov		r0, #2

	b 		v_common

v_instr_abrt:
	push 	{lr}
	blx 	stash_thread

	mov		r2, r0
	mov		r0, #3

	b 		v_common

v_data_abrt:
	push 	{lr}
	blx 	stash_thread

	mov		r2, r0
	mov		r0, #4

	b 		v_common

v_reserved:
	push 	{lr}
	blx 	stash_thread

	mov		r2, r0
	mov		r0, #5

	b 		v_common

v_fiq:
	push 	{lr}
	blx 	stash_thread

	mov		r2, r0
	mov		r0, #7

	b 		v_common

v_common:
	# mark exc thread as running
	ldr 	r3, =exc_thread
	mov     r1, #1                @ running bit
	str     r1, [r3, #4 * 17]     @ thread active field

	# Set exc thread as active thread
	ldr 	r4, =active_thread
	str		r3, [r4]

	# copy our stack and switch to exception mode
	mov		r4, sp
	msr cpsr_c, #0xdf
	mov		sp, r4

	mov 	r5, r2 @ keep a copy
	mrs		r1, spsr
	mov		r0, #2

	blx		exc_handler

	mov 	r0, r5
	b     thread_exception_exit_to
