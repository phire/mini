
#include "rpc.h"
#include <stdarg.h>
#include "types.h"
#include "string.h"
#include "gecko.h"
#include "memory.h"
#include "powerpc.h"
#include "panic.h"
#include "utils.h"
#include "irq.h"
#include "hollywood.h"
#include "thread.h"
#include "channel.h"

#define MINI_VERSION_MAJOR 1
#define MINI_VERSION_MINOR 3

static u16 slow_queue_head;
static vu16 slow_queue_tail;
static volatile ipc_request slow_queue[IPC_SLOW_SIZE];
extern const char git_version[];

static u32 write_ptr = 0;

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
					rpc_post(endpoint, req_get_orig_code(req), req->tag, 0);
					break;
				case IPC_SYS_JUMP:
					gecko_printf("sysjump %x\n", req->args[0]);
					return req->args[0];
				case IPC_SYS_GETVERS:
					rpc_post(endpoint, req_get_orig_code(req), req->tag, 1, MINI_VERSION_MAJOR << 16 | MINI_VERSION_MINOR);
					break;
				case IPC_SYS_GETGITS:
					strlcpy((char *)req->args[0], git_version, 32);
					dc_flushrange((void *)req->args[0], 32);
					rpc_post(endpoint, req_get_orig_code(req), req->tag, 0);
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
						rpc_post(endpoint, req_get_orig_code(req), req->tag, 1, size);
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

void rpc_enqueue_slow(u8 device, u16 req, u32 num_args, ...)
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

void rpc_process_in(enum IPC_ENDPOINT endpoint, volatile ipc_request *req)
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
						rpc_post(endpoint, req->code, req->tag, 0);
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
						rpc_post(endpoint, req_get_orig_code(req), req->tag, 1, read32(req->args[0]));
						break;
					case IPC_SYS_READ16:
						rpc_post(endpoint, req_get_orig_code(req), req->tag, 1, read16(req->args[0]));
						break;
					case IPC_SYS_READ8:
						rpc_post(endpoint, req_get_orig_code(req), req->tag, 1, read8(req->args[0]));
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
						rpc_post(endpoint, req_get_orig_code(req), req->tag, 1, write_ptr);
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

struct rpc_call_info {
    ipc_request* req;
    enum IPC_ENDPOINT endpoint;
    chan_t* responce_channel;
};

REGISTER_CHANNEL(rpc_in_channel);
static chan_t* responce_channel;

void rpc_main() {
    gecko_printf("RPC thread started\n");
    for (;;) {
        struct rpc_call_info* info = (struct rpc_call_info*)chan_recv(&rpc_in_channel);
        responce_channel = info->responce_channel;
        rpc_process_in(info->endpoint, info->req);
        responce_channel = NULL;
        chan_async_send(info->responce_channel, info);
    }
}

bool rpc_thread_abort() {
    if (responce_channel) {
        // We were handling an RPC call, an exception is somewhat expected
        // and we know how to recover.
        chan_async_send(responce_channel, NULL); // Respond to unblock the other thread
        return true;
    }
    return false;
}
REGISTER_THREAD(rpc_thread, rpc_main, rpc_thread_abort);


static void rpc_recv(u32 len, u8* msg) {
	ipc_request *req = (ipc_request*) msg;
    REGISTER_CHANNEL(rpc_done_channel);

    struct rpc_call_info info = {
        .req = req,
        .endpoint = RPC_Gecko,
        .responce_channel = &rpc_done_channel
    };

    // TODO: these pairs of calls will often result in an extra pair of yields
    //       we should make a combined chan_exchange function
    chan_async_send(&rpc_in_channel, &info);
    chan_recv(&rpc_done_channel); // Block until rpc thread has finished
}

static void write_recv(u32 len, u8* msg) {
	//gecko_printf("recv %x bytes to %x\n", len, write_ptr);
	memcpy((void*)write_ptr, msg, len);
	write_ptr += len;
}


__attribute__ ((constructor))
void rpc_init(void)
{
    slow_queue_head = 0;
	slow_queue_tail = 0;

	// register RPC over usbgecko
	register_recv(0xc, rpc_recv);

	// Bulk write endpoint
	register_recv(0x12, write_recv);

    start_thread(&rpc_thread);
}

u32 rpc_process_slow(void)
{
	u32 vector = 0;

	while (!vector) {
		while (!vector && (slow_queue_head != slow_queue_tail)) {
			vector = process_slow(&slow_queue[slow_queue_head]);
			slow_queue_head = (slow_queue_head+1)&(IPC_SLOW_SIZE-1);
		}

		if (!vector)
		{
			// yield between each process_slow
			// stalling if we have no work
			yield(slow_queue_head == slow_queue_tail);
		}
	}
	return vector;
}

void rpc_post(enum IPC_ENDPOINT dst, u32 code, u32 tag, u32 num_args, ...)
{
    int arg = 0;
	va_list ap;
    va_start(ap, num_args);

	if (dst == IPC_PowerPC) {
        vipc_post(code, tag, num_args, ap);
	} else if (dst == RPC_Gecko) {
		ipc_request req;
		req.code = code;
		req.tag = tag;

		memset(req.args, 0, sizeof(req.args));
		if(num_args) {
			while(num_args--) {
				req.args[arg++] = va_arg(ap, u32);
			}
		}
		gecko_sendpacket(0xd, &req, sizeof(req));
	}

	va_end(ap);
}
