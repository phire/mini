/*
	mini - a Free Software replacement for the Nintendo/BroadOn IOS.

Copyright (C) 2008, 2009	Haxx Enterprises <bushing@gmail.com>
Copyright (C) 2008, 2009	Sven Peter <svenpeter@gmail.com>
Copyright (C) 2008, 2009	Hector Martin "marcan" <marcan@marcansoft.com>
Copyright (C) 2009			Andre Heider "dhewg" <dhewg@wiibrew.org>
Copyright (C) 2009		John Kelley <wiidev@kelley.ca>

# This code is licensed to you under the terms of the GNU GPL, version 2;
# see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
*/

#include "types.h"
#include "utils.h"
#include "start.h"
#include "hollywood.h"
#include "sdhc.h"
#include "string.h"
#include "memory.h"
#include "gecko.h"
#include "ff.h"
#include "panic.h"
#include "powerpc_elf.h"
#include "irq.h"
#include "ipc.h"
#include "exception.h"
#include "crypto.h"
#include "nand.h"
#include "boot2.h"
#include "git_version.h"
#include "thread.h"
#include "mutex.h"
#include "channel.h"

FATFS fatfs;

REGISTER_CHANNEL(test_channel);
REGISTER_CHANNEL(exit_channel);

void test_main() {
	gecko_printf("test thread started\n");
	while (1) {
		char *msg = (char*) chan_recv(&test_channel);
		gecko_printf("received: %s\n", msg);

		if (chan_check_recv(&exit_channel, NULL)) {
			break;
		}
	}
	gecko_printf("test thread exiting\n");
}

REGISTER_THREAD(test_thread, test_main, NULL);

u32 _main(void *base)
{
	u32 vector;
	(void)base;

	gecko_init();
	gecko_printf("rpc mini %s loading\n", git_version);

	gecko_printf("Initializing exceptions...\n");
	exception_initialize();
	gecko_printf("Configuring caches and MMU...\n");
	mem_initialize();

	gecko_printf("IOSflags: %08x %08x %08x\n",
		read32(0xffffff00), read32(0xffffff04), read32(0xffffff08));
	gecko_printf("          %08x %08x %08x\n",
		read32(0xffffff0c), read32(0xffffff10), read32(0xffffff14));

	irq_initialize();
//	irq_enable(IRQ_GPIO1B);
	irq_enable(IRQ_GPIO1);
	irq_enable(IRQ_RESET);
	irq_enable(IRQ_TIMER);
	irq_enable(IRQ_RESET);

	irq_set_alarm(20, 1);
	gecko_printf("Interrupts initialized\n");

	gecko_printf("Initializing IPC...\n");
	ipc_initialize();

#ifndef DISABLE_UNNEDDED_HARDWARE

	crypto_initialize();
	gecko_printf("crypto support initialized\n");

	nand_initialize();
	gecko_printf("NAND initialized.\n");

	boot2_init();

	gecko_printf("Initializing SDHC...\n");
	sdhc_init();

	gecko_printf("Mounting SD...\n");
	FRESULT fres = f_mount(0, &fatfs);

	if (read32(0x0d800190) & 2) {
		gecko_printf("GameCube compatibility mode detected...\n");
		vector = boot2_run(1, 0x101);
		goto shutdown;
	}

	if(fres != FR_OK) {
		gecko_printf("Error %d while trying to mount SD\n", fres);
		panic2(0, PANIC_MOUNT);
	}

#endif
	gecko_printf("starting gecko thread\n");

	start_thread(&gecko_thread);

	gecko_printf("starting test thread\n");
	start_thread(&test_thread);

	gecko_printf("sending test messages\n");

	chan_send(&test_channel, "test 1");
	chan_send(&test_channel, (void*)"test 2");
	chan_send(&test_channel, (void*)"exit");
	chan_async_send(&test_channel, "async");

	// tell thread to exit
	chan_async_send(&exit_channel, NULL);

	gecko_printf("Going into IPC mainloop...\n");
	gecko_printf("Waiting for RPC\n");

	vector = rpc_process_slow();
	gecko_printf("IPC mainloop done!\n");
	gecko_printf("Shutting down IPC...\n");
	ipc_shutdown();

shutdown:
	gecko_printf("Shutting down interrupts...\n");
	irq_shutdown();
	gecko_printf("Shutting down caches and MMU...\n");
	mem_shutdown();

	gecko_printf("Vectoring to 0x%08x...\n", vector);
	return vector;
}

