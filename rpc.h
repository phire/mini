#pragma once

#include "types.h"

#define IPC_FAST	 0x01
#define IPC_SLOW	 0x00

#define IPC_DEV_SYS	0x00
#define IPC_DEV_NAND	0x01
#define IPC_DEV_SDHC	0x02
#define IPC_DEV_KEYS	0x03
#define IPC_DEV_AES	0x04
#define IPC_DEV_BOOT2	0x05
#define IPC_DEV_PPC	0x06
#define IPC_DEV_SDMMC	0x07

//#define IPC_DEV_USER0 0x80
//#define IPC_DEV_USER1 0x81

#define IPC_SYS_PING	0x0000
#define IPC_SYS_JUMP	0x0001
#define IPC_SYS_GETVERS 0x0002
#define IPC_SYS_GETGITS 0x0003
#define IPC_SYS_WRITE32	0x0100
#define IPC_SYS_WRITE16	0x0101
#define IPC_SYS_WRITE8	0x0102
#define IPC_SYS_READ32	0x0103
#define IPC_SYS_READ16	0x0104
#define IPC_SYS_READ8	0x0105
#define IPC_SYS_SET32	0x0106
#define IPC_SYS_SET16	0x0107
#define IPC_SYS_SET8	0x0108
#define IPC_SYS_CLEAR32	0x0109
#define IPC_SYS_CLEAR16	0x010a
#define IPC_SYS_CLEAR8	0x010b
#define IPC_SYS_MASK32	0x010c
#define IPC_SYS_MASK16	0x010d
#define IPC_SYS_MASK8	0x010e
#define IPC_SYS_SENDBUF 0x010f
#define IPC_SYS_SETPTR  0x0120
#define IPC_SYS_GETPTR  0x0121
#define IPC_SYS_FLUSH   0x0122
#define IPC_SYS_INVALIDATE 0x0123


#define IPC_NAND_RESET	0x0000
#define IPC_NAND_GETID	0x0001
#define IPC_NAND_READ	0x0002
#define IPC_NAND_WRITE	0x0003
#define IPC_NAND_ERASE	0x0004
#define IPC_NAND_STATUS	0x0005
#define IPC_NAND_SETMINPAGE 0x0006
#define IPC_NAND_GETMINPAGE 0x0007
//#define IPC_NAND_USER0 0x8000
//#define IPC_NAND_USER1 0x8001
// etc.

#define IPC_SDHC_DISCOVER 0x0000
#define IPC_SDHC_EXIT	0x0001

#define IPC_SDMMC_ACK	0x0000
#define IPC_SDMMC_READ	0x0001
#define IPC_SDMMC_WRITE	0x0002
#define IPC_SDMMC_STATE 0x0003
#define IPC_SDMMC_SIZE	0x0004

#define IPC_KEYS_GETOTP	0x0000
#define IPC_KEYS_GETEEP	0x0001

#define IPC_AES_RESET	0x0000
#define IPC_AES_SETIV	0x0001
#define IPC_AES_SETKEY	0x0002
#define IPC_AES_DECRYPT	0x0003

#define IPC_BOOT2_RUN	0x0000
#define IPC_BOOT2_TMD	0x0001

#define IPC_PPC_BOOT	0x0000
#define IPC_PPC_BOOT_FILE 0x0001

#define IPC_CODE (f,d,r) (((f)<<24)|((d)<<16)|(r))

typedef struct ipc_request {
	union {
		struct {
			u8 flags;
			u8 device;
			u16 req;
		};
		u32 code;
	};
	u32 tag;
	u32 args[6];
} ipc_request;

u32  rpc_process_slow(void);

// Enqueues a request in the slow in_queue, use this in IRQ context only.
void rpc_enqueue_slow(u8 device, u16 req, u32 num_args, ...);

void rpc_post(u32 code, u32 tag, u32 num_args, ...);
