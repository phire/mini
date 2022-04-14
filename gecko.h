/*
	mini - a Free Software replacement for the Nintendo/BroadOn IOS.
	USBGecko support code

Copyright (c) 2008		Nuke - <wiinuke@gmail.com>
Copyright (C) 2008, 2009	Hector Martin "marcan" <marcan@marcansoft.com>
Copyright (C) 2008, 2009	Sven Peter <svenpeter@gmail.com>
Copyright (C) 2009		Andre Heider "dhewg" <dhewg@wiibrew.org>

# This code is licensed to you under the terms of the GNU GPL, version 2;
# see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
*/

#ifndef __GECKO_H__
#define __GECKO_H__

#ifdef CAN_HAZ_USBGECKO

#include "types.h"
#include "thread.h"

extern thread_t gecko_thread;
extern thread_t gecko_sendthread;

void gecko_init(void);
u8 gecko_enable_console(const u8 enable);

int gecko_printf(const char *fmt, ...) __attribute__((format (printf, 1, 2)));
void gecko_send(const char *bufffer, u32 size);
int gecko_sendpacket(u32 channel, const void* bufffer, u32 size);


int gecko_process(void); // Returns true when process stalled due to lack of work

typedef void (*recv_fn_t)(u32, u8*);

void register_recv(u32 channel, recv_fn_t fn);

#else
#define gecko_init(...) do { } while(0)
#define gecko_enable_console(...) do { } while(0)
#define gecko_printf(...) do { } while(0)
#define gecko_process(...) do { } while(0)
#define gecko_timer(...) do { } while(0)
#endif

#define MAX_PACKET_SIZE 0x400 // 1KB

enum Channel {
	CHAN_MINI_LOG = 0x4,
	CHAN_POWERPC_LOG = 0x85,
};

#endif

