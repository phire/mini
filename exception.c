/*
	mini - a Free Software replacement for the Nintendo/BroadOn IOS.
	exception handling

Copyright (C) 2008, 2009	Hector Martin "marcan" <marcan@marcansoft.com>
Copyright (C) 2008, 2009	Haxx Enterprises <bushing@gmail.com>

# This code is licensed to you under the terms of the GNU GPL, version 2;
# see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
*/

#include "irq.h"
#include "hollywood.h"
#include "gecko.h"
#include "utils.h"
#include "ipc.h"
#include "memory.h"
#include "panic.h"
#include "thread.h"

const char *exceptions[] = {
	"RESET", "UNDEFINED INSTR", "SWI", "INSTR ABORT", "DATA ABORT",
	"RESERVED", "IRQ", "FIQ", "(unknown exception type)"
};

const char *aborts[] = {
	"UNDEFINED",
	"Alignment",
	"UNDEFINED",
	"Alignment",
	"UNDEFINED",
	"Translation",
	"UNDEFINED",
	"Translation",
	"External abort",
	"Domain",
	"External abort",
	"Domain",
	"External abort on translation (first level)",
	"Permission",
	"External abort on translation (second level)",
	"Permission"
};

u8 domvalid[] = {0,0,0,0,0,0,0,1,0,1,0,1,0,1,1,1};

void exc_setup_stack(void);

void exception_initialize(void)
{
	exc_setup_stack();
	u32 cr = get_cr();
	cr |= 0x2; // Data alignment fault checking enable
	set_cr(cr);
}

void exc_handler(u32 type, u32 spsr, thread_t *thread)
{
	thread->active = 0; // Mark the thread as not running, so any scheduling won't try to run it

	if (type > 8) type = 8;
	gecko_emergency_flush();
	gecko_printf("\nException %d (%s):\n", type, exceptions[type]);

	u32 pc, fsr;

	switch(type) {
		case 1: // UND
		case 2: // SWI
		case 3: // INSTR ABORT
		case 7: // FIQ
			thread->context.pc = thread->context.pc - 4;
			break;
		case 4: // DATA ABORT
			thread->context.pc = thread->context.pc - 8;
			break;
	}
	pc = thread->context.pc;

	gecko_printf("Registers (%p):\n", thread);
	gecko_printf("  R0-R3: %08x %08x %08x %08x\n", thread->context.gprs[0], thread->context.gprs[1], thread->context.gprs[2], thread->context.gprs[3]);
	gecko_printf("  R4-R7: %08x %08x %08x %08x\n", thread->context.gprs[4], thread->context.gprs[5], thread->context.gprs[6], thread->context.gprs[7]);
	gecko_printf(" R8-R11: %08x %08x %08x %08x\n", thread->context.gprs[8], thread->context.gprs[9], thread->context.gprs[10], thread->context.gprs[11]);
	gecko_printf("R12-R15: %08x %08x %08x %08x\n", thread->context.gprs[12], thread->context.gprs[13], thread->context.gprs[14], pc);

	gecko_printf("SPSR: %08x\n", thread->context.cpsr);
	gecko_printf("CPSR: %08x\n", get_cpsr());
	gecko_printf("CR:   %08x\n", get_cr());
	gecko_printf("TTBR: %08x\n", get_ttbr());
	gecko_printf("DACR: %08x\n", get_dacr());

	switch (type) {
		case 3: // INSTR ABORT
		case 4: // DATA ABORT
			if(type == 3)
				fsr = get_ifsr();
			else
				fsr = get_dfsr();
			gecko_printf("Abort type: %s\n", aborts[fsr&0xf]);
			if(domvalid[fsr&0xf])
				gecko_printf("Domain: %d\n", (fsr>>4)&0xf);
			if(type == 4)
				gecko_printf("Address: 0x%08x\n", get_far());
		break;
		default: break;
	}

	if(type != 3) {
		gecko_printf("Code dump:\n");
		gecko_printf("%08x:  %08x %08x %08x %08x\n", pc-16, read32(pc-16), read32(pc-12), read32(pc-8), read32(pc-4));
		gecko_printf("%08x: *%08x %08x %08x %08x\n", pc, read32(pc), read32(pc+4), read32(pc+8), read32(pc+12));
		gecko_printf("%08x:  %08x %08x %08x %08x\n", pc+16, read32(pc+16), read32(pc+20), read32(pc+24), read32(pc+28));
	}

	gecko_printf("Current Thread: %s\n", thread->thread_name);

	if (thread->abort_fn && type != 2) {
		gecko_printf("Thread is abortable\n");

		// abort_fn should clean up, then return true if it's ok with
		// being restarted
		if (thread->abort_fn()) {
			gecko_printf("abort successful... reinitializing thread\n");

			reset_thread(thread);
			thread_exception_exit_to(thread);
		} else {
			gecko_printf("abort failed");
		}
	} else {
		gecko_printf("Thread isn't abortable");
	}

	gecko_printf("... resetting console\n");

	clear32(HW_RESETS, 1); // Reset whole system
}

// Dummy thread object for exception vectors
REGISTER_THREAD(exc_thread, NULL, NULL);