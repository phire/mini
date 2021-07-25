/*
	mini - a Free Software replacement for the Nintendo/BroadOn IOS.
	inter-processor communications

Copyright (C) 2008, 2009	Hector Martin "marcan" <marcan@marcansoft.com>
Copyright (C) 2008, 2009	Haxx Enterprises <bushing@gmail.com>
Copyright (C) 2008, 2009	Sven Peter <svenpeter@gmail.com>
Copyright (C) 2009			Andre Heider "dhewg" <dhewg@wiibrew.org>
Copyright (C) 2009		John Kelley <wiidev@kelley.ca>

# This code is licensed to you under the terms of the GNU GPL, version 2;
# see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
*/

#include <stdarg.h>
#include "string.h"
#include "types.h"
#include "irq.h"
#include "memory.h"
#include "utils.h"
#include "hollywood.h"
#include "gecko.h"
#include "ipc.h"
#include "nand.h"
#include "sdhc.h"
#include "sdmmc.h"
#include "crypto.h"
#include "boot2.h"
#include "powerpc.h"
#include "panic.h"

#define MINI_VERSION_MAJOR 1
#define MINI_VERSION_MINOR 3

static volatile ipc_request in_queue[IPC_IN_SIZE] ALIGNED(32) MEM2_BSS;
static volatile ipc_request out_queue[IPC_OUT_SIZE] ALIGNED(32) MEM2_BSS;
static volatile ipc_request slow_queue[IPC_SLOW_SIZE];

extern char __mem2_area_start[];
extern const char git_version[];

// These defines are for the ARMCTRL regs
// See http://wiibrew.org/wiki/Hardware/IPC

#define		IPC_CTRL_Y1	0x01
#define		IPC_CTRL_X2	0x02
#define		IPC_CTRL_X1	0x04
#define		IPC_CTRL_Y2	0x08

#define		IPC_CTRL_IX1	0x10
#define		IPC_CTRL_IX2	0x20

// Our definitions for this IPC interface
#define		IPC_CTRL_OUT	IPC_CTRL_Y1
#define		IPC_CTRL_IN	IPC_CTRL_X1
#define		IPC_CTRL_IRQ_IN	IPC_CTRL_IX1

// reset both flags (X* for ARM and Y* for PPC)
#define		IPC_CTRL_RESET	0x06

const ipc_infohdr __ipc_info ALIGNED(32) MEM2_RODATA = {
	.magic = "IPC",
	.version = 1,
	.mem2_boundary = __mem2_area_start,
	.ipc_in = in_queue,
	.ipc_in_size = IPC_IN_SIZE,
	.ipc_out = out_queue,
	.ipc_out_size = IPC_OUT_SIZE,
};

static u16 slow_queue_head;
static vu16 slow_queue_tail;

static u16 in_head;
static u16 out_tail;

static u32 write_ptr = 0;

static inline void poke_outtail(u16 num)
{
	mask32(HW_IPC_ARMMSG, 0xFFFF, num);
}

static inline void poke_inhead(u16 num)
{
	mask32(HW_IPC_ARMMSG, 0xFFFF0000, num<<16);
}

static inline u16 peek_intail(void)
{
	return read32(HW_IPC_PPCMSG) & 0xFFFF;
}

static inline u16 peek_outhead(void)
{
	return read32(HW_IPC_PPCMSG) >> 16;
}

void ipc_post(enum IPC_ENDPOINT dst, u32 code, u32 tag, u32 num_args, ...)
{
	int arg = 0;
	va_list ap;

	if (dst == IPC_PowerPC) {
		u32 cookie = irq_kill();

		if(peek_outhead() == ((out_tail + 1)&(IPC_OUT_SIZE-1))) {
			gecko_printf("IPC: out queue full, PPC slow/dead/flooded\n");
			while(peek_outhead() == ((out_tail + 1)&(IPC_OUT_SIZE-1)));
		}
		out_queue[out_tail].code = code;
		out_queue[out_tail].tag = tag;
		if(num_args) {
			va_start(ap, num_args);
			while(num_args--) {
				out_queue[out_tail].args[arg++] = va_arg(ap, u32);
			}
			va_end(ap);
		}
		dc_flush_block_fast((void*)&out_queue[out_tail]);
		out_tail = (out_tail+1)&(IPC_OUT_SIZE-1);
		poke_outtail(out_tail);
		write32(HW_IPC_ARMCTRL, IPC_CTRL_IRQ_IN | IPC_CTRL_OUT);

		irq_restore(cookie);
	} else if (dst == RPC_Gecko) {
		ipc_request req;
		req.code = code;
		req.tag = tag;

		memset(req.args, 0, sizeof(req.args));
		if(num_args) {
			va_start(ap, num_args);
			while(num_args--) {
				req.args[arg++] = va_arg(ap, u32);
			}
			va_end(ap);
		}
		gecko_sendpacket(0xd, &req, sizeof(req));
	}
}

void ipc_flush(void)
{
	while(peek_outhead() != out_tail);
}

static u32 process_slow(volatile ipc_request *req)
{
	//gecko_printf("IPC: process slow_queue @ %p\n",req);

	gecko_printf("IPC: req %08x %08x [%08x %08x %08x %08x %08x %08x]\n", req->code, req->tag,
		req->args[0], req->args[1], req->args[2], req->args[3], req->args[4], req->args[5]);

	enum IPC_ENDPOINT endpoint = req_endpoint(req);

	// Sandboxing for PowerPC's IPC
	//  - ban all devices other than sys
	//    - ban sys jump
	if (endpoint == IPC_PowerPC && (req->device != IPC_DEV_SYS || req->req == IPC_SYS_JUMP)) {
		gecko_printf("PowerPC did illegal IPC %x\n", req->code);
		return 0;
	}

	switch(req->device) {
		case IPC_DEV_SYS:
			switch(req->req) {
				case IPC_SYS_PING: //PING can be both slow and fast for testing purposes
					ipc_post(endpoint, req_get_orig_code(req), req->tag, 0);
					break;
				case IPC_SYS_JUMP:
					gecko_printf("sysjump %x\n", req->args[0]);
					return req->args[0];
				case IPC_SYS_GETVERS:
					ipc_post(endpoint, req_get_orig_code(req), req->tag, 1, MINI_VERSION_MAJOR << 16 | MINI_VERSION_MINOR);
					break;
				case IPC_SYS_GETGITS:
					strlcpy((char *)req->args[0], git_version, 32);
					dc_flushrange((void *)req->args[0], 32);
					ipc_post(endpoint, req_get_orig_code(req), req->tag, 0);
					break;
				case IPC_SYS_SENDBUF: {
					u32 address = req->args[0];
					u32 size = req->args[1];
					if (endpoint == RPC_Gecko
					   || (address < 0x017fffff && (address + size) < 0x017fffff)
					   || (address > 0x10000000 && (address + size) < 0x14000000))
			        {
						u32 chan = req->args[2];
						if (endpoint == IPC_PowerPC) {
							dc_invalidaterange((void *)req->args[0], size);
							chan = CHAN_POWERPC_LOG;
						}
						gecko_sendpacket(chan, (void *)req->args[0], req->args[1]);
						ipc_post(endpoint, req_get_orig_code(req), req->tag, 1, size);
					} else {
						gecko_printf("IPC: invalid SENDBUF %08x %08x\n", address, size);
					}
					break;
				}
				default:
					gecko_printf("IPC: unknown SLOW SYS request %04x\n", req->req);
			}
			break;
#ifndef DISABLE_UNNEDDED_HARDWARE
		case IPC_DEV_NAND:
			nand_ipc(req);
			break;
		case IPC_DEV_SDHC:
			sdhc_ipc(req);
			break;
		case IPC_DEV_SDMMC:
			sdmmc_ipc(req);
			break;
		case IPC_DEV_KEYS:
			crypto_ipc(req);
			break;
		case IPC_DEV_AES:
			aes_ipc(req);
			break;
		case IPC_DEV_BOOT2:
			return boot2_ipc(req);
			break;
#endif
		case IPC_DEV_PPC:
			powerpc_ipc(req);
			break;
		default:
			gecko_printf("IPC: unknown SLOW request %02x-%04x\n", req->device, req->req);
	}

	return 0;
}

void ipc_enqueue_slow(u8 device, u16 req, u32 num_args, ...)
{
	int arg = 0;
	va_list ap;

	if(slow_queue_head == ((slow_queue_tail + 1)&(IPC_SLOW_SIZE-1))) {
		gecko_printf("IPC: Slowqueue overrun\n");
		panic2(0, PANIC_IPCOVF);
	}

	slow_queue[slow_queue_tail].flags = IPC_SLOW | IPC_SRC_INTERNAL;
	slow_queue[slow_queue_tail].device = device;
	slow_queue[slow_queue_tail].req = req;
	slow_queue[slow_queue_tail].tag = 0;

	if(num_args) {
		va_start(ap, num_args);
		while(num_args--)
			slow_queue[slow_queue_tail].args[arg++] = va_arg(ap, u32);
		va_end(ap);
	}

	slow_queue_tail = (slow_queue_tail+1)&(IPC_SLOW_SIZE-1);
}

static void process_in(enum IPC_ENDPOINT endpoint, volatile ipc_request *req)
{


	//gecko_printf("IPC: process in %d @ %p\n",in_head,req);

	//gecko_printf("IPC: req %08x %08x [%08x %08x %08x %08x %08x %08x]\n", req->code, req->tag,
	//	req->args[0], req->args[1], req->args[2], req->args[3], req->args[4], req->args[5]);

	if(req->flags & IPC_FAST) {
		switch(req->device) {
			case IPC_DEV_SYS:
				// Sandboxing for PowerPC's IPC
				//  - ban all memory access
				if (endpoint == IPC_PowerPC && req->req != IPC_SYS_PING) {
					gecko_printf("PowerPC did illegal IPC sys:%x\n", req->req);
					return;
				}

				// handle fast SYS requests here
				switch(req->req) {
					case IPC_SYS_PING:
						ipc_post(endpoint, req->code, req->tag, 0);
						break;
					case IPC_SYS_WRITE32:
						write32(req->args[0], req->args[1]);
						break;
					case IPC_SYS_WRITE16:
						write16(req->args[0], req->args[1]);
						break;
					case IPC_SYS_WRITE8:
						write8(req->args[0], req->args[1]);
						break;
					case IPC_SYS_READ32:
						ipc_post(endpoint, req_get_orig_code(req), req->tag, 1, read32(req->args[0]));
						break;
					case IPC_SYS_READ16:
						ipc_post(endpoint, req_get_orig_code(req), req->tag, 1, read16(req->args[0]));
						break;
					case IPC_SYS_READ8:
						ipc_post(endpoint, req_get_orig_code(req), req->tag, 1, read8(req->args[0]));
						break;
					case IPC_SYS_SET32:
						set32(req->args[0], req->args[1]);
						break;
					case IPC_SYS_SET16:
						set16(req->args[0], req->args[1]);
						break;
					case IPC_SYS_SET8:
						set8(req->args[0], req->args[1]);
						break;
					case IPC_SYS_CLEAR32:
						clear32(req->args[0], req->args[1]);
						break;
					case IPC_SYS_CLEAR16:
						clear16(req->args[0], req->args[1]);
						break;
					case IPC_SYS_CLEAR8:
						clear8(req->args[0], req->args[1]);
						break;
					case IPC_SYS_MASK32:
						mask32(req->args[0], req->args[1], req->args[2]);
						break;
					case IPC_SYS_MASK16:
						mask16(req->args[0], req->args[1], req->args[2]);
						break;
					case IPC_SYS_MASK8:
						mask8(req->args[0], req->args[1], req->args[2]);
						break;
					case IPC_SYS_SETPTR:
						write_ptr = req->args[0];
						break;
					case IPC_SYS_GETPTR:
						ipc_post(endpoint, req_get_orig_code(req), req->tag, 1, write_ptr);
						break;
					case IPC_SYS_FLUSH:
						dc_flushrange((void*)req->args[0], req->args[1]);
						break;
					case IPC_SYS_INVALIDATE:
						dc_invalidaterange((void*)req->args[0], req->args[1]);
						break;
					default:
						gecko_printf("IPC: unknown FAST SYS request %04x\n", req->req);
						break;
				}
				break;
			default:
				gecko_printf("IPC: unknown FAST request %02x-%04x\n", req->device, req->req);
				break;
		}
	} else {
		if(slow_queue_head == ((slow_queue_tail + 1)&(IPC_SLOW_SIZE-1))) {
			gecko_printf("IPC: Slowqueue overrun\n");
			panic2(0, PANIC_IPCOVF);
		}

		slow_queue[slow_queue_tail] = *req;
		slow_queue[slow_queue_tail].flags &= ~IPC_SRC_MASK;
		if (endpoint == IPC_PowerPC)
			slow_queue[slow_queue_tail].flags |= IPC_SRC_PPC;
		else if (endpoint == RPC_Gecko)
			slow_queue[slow_queue_tail].flags |= IPC_SRC_GECKO;
		slow_queue_tail = (slow_queue_tail+1)&(IPC_SLOW_SIZE-1);
	}
}

void ipc_irq(void)
{
	int donebell = 0;
	while(read32(HW_IPC_ARMCTRL) & IPC_CTRL_IN) {
		write32(HW_IPC_ARMCTRL, IPC_CTRL_IRQ_IN | IPC_CTRL_IN);
		while(peek_intail() != in_head) {
			volatile ipc_request *req = &in_queue[in_head];
			dc_inval_block_fast((void*)req);
			process_in(IPC_PowerPC, req);
			in_head = (in_head+1)&(IPC_IN_SIZE-1);
			poke_inhead(in_head);
		}
		donebell++;
	}
	if(!donebell)
		gecko_printf("IPC: IRQ but no bell!\n");
}

void rpc_recv(u32 len, u8* msg) {
	ipc_request *req = (ipc_request*) msg;
	//gecko_printf("IPC: received ipc %x from gecko\n", req->tag);
	process_in(RPC_Gecko, req);
}

void write_recv(u32 len, u8* msg) {
	//gecko_printf("recv %x bytes to %x\n", len, write_ptr);
	memcpy((void*)write_ptr, msg, len);
	write_ptr += len;
}

void ipc_initialize(void)
{
	write32(HW_IPC_ARMMSG, 0);
	write32(HW_IPC_PPCMSG, 0);
	write32(HW_IPC_PPCCTRL, IPC_CTRL_RESET);
	write32(HW_IPC_ARMCTRL, IPC_CTRL_RESET);
	slow_queue_head = 0;
	slow_queue_tail = 0;
	in_head = 0;
	out_tail = 0;
	irq_enable(IRQ_IPC);
	write32(HW_IPC_ARMCTRL, IPC_CTRL_IRQ_IN);

	// register RPC over usbgecko
	register_recv(0xc, rpc_recv);

	// Bulk write endpoint
	register_recv(0x12, write_recv);
}

void ipc_shutdown(void)
{
	// Don't kill message registers so our PPC side doesn't get confused
	//write32(HW_IPC_ARMMSG, 0);
	//write32(HW_IPC_PPCMSG, 0);
	// Do kill flags so Nintendo's SDK doesn't get confused
	write32(HW_IPC_PPCCTRL, IPC_CTRL_RESET);
	write32(HW_IPC_ARMCTRL, IPC_CTRL_RESET);
	irq_disable(IRQ_IPC);
}

u32 ipc_process_slow(void)
{
	u32 vector = 0;

	while (!vector) {
		while (!vector && (slow_queue_head != slow_queue_tail)) {
			vector = process_slow(&slow_queue[slow_queue_head]);
			slow_queue_head = (slow_queue_head+1)&(IPC_SLOW_SIZE-1);
		}

		if (!vector)
		{
			int stalled = gecko_process();

			u32 cookie = irq_kill();
			if(slow_queue_head == slow_queue_tail && stalled) {
				irq_wait();
			}
			irq_restore(cookie);
		}
	}
	return vector;
}

