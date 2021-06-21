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
#ifdef CAN_HAZ_USBGECKO

#include "types.h"
#include "irq.h"
#include "start.h"
#include "vsprintf.h"
#include "string.h"
#include "utils.h"
#include "hollywood.h"
#include "elf.h"
#include "powerpc.h"
#include "powerpc_elf.h"
#include "gecko.h"

static u8 gecko_found = 0;
static u8 gecko_console_enabled = 0;

static u32 _gecko_command(u32 command)
{
	u32 i;
	// Memory Card Port B (Channel 1, Device 0, Frequency 3 (32Mhz Clock))
	write32(EXI1_CSR, 0xd0);
	write32(EXI1_DATA, command);
	write32(EXI1_CR, 0x19);
	while (read32(EXI1_CR) & 1);
	i = read32(EXI1_DATA);
	write32(EXI1_CSR, 0);
	return i;
}

static u32 _gecko_getid(void)
{
	u32 i;
	// Memory Card Port B (Channel 1, Device 0, Frequency 3 (32Mhz Clock))
	write32(EXI1_CSR, 0xd0);
	write32(EXI1_DATA, 0);
	write32(EXI1_CR, 0x19);
	while (read32(EXI1_CR) & 1);
	write32(EXI1_CR, 0x39);
	while (read32(EXI1_CR) & 1);
	i = read32(EXI1_DATA);
	write32(EXI1_CSR, 0);
	return i;
}

#ifndef NDEBUG
static u32 _gecko_sendbyte(u8 sendbyte)
{
	u32 i = 0;
	i = _gecko_command(0xB0000000 | (sendbyte<<20));
	if (i&0x04000000)
		return 1; // Return 1 if byte was sent
	return 0;
}
#endif

static u32 _gecko_recvbyte(u8 *recvbyte)
{
	u32 i = 0;
	*recvbyte = 0;
	i = _gecko_command(0xA0000000);
	if (i&0x08000000) {
		// Return 1 if byte was received
		*recvbyte = (i>>16)&0xff;
		return 1;
	}
	return 0;
}

#if !defined(NDEBUG) && defined(GECKO_SAFE)
static u32 _gecko_checksend(void)
{
	u32 i = 0;
	i = _gecko_command(0xC0000000);
	if (i&0x04000000)
		return 1; // Return 1 if safe to send
	return 0;
}
#endif

static u32 _gecko_checkrecv(void)
{
	u32 i = 0;
	i = _gecko_command(0xD0000000);
	if (i&0x04000000)
		return 1; // Return 1 if safe to recv
	return 0;
}

static int gecko_isalive(void)
{
	u32 i;

	i = _gecko_getid();
	if (i != 0x00000000)
		return 0;

	i = _gecko_command(0x90000000);
	if ((i & 0xFFFF0000) != 0x04700000)
		return 0;

	return 1;
}

static void gecko_flush(void)
{
	u8 tmp;
	while(_gecko_recvbyte(&tmp));
}

#if 0
static int gecko_recvbuffer(void *buffer, u32 size)
{
	u32 left = size;
	char *ptr = (char*)buffer;

	while(left>0) {
		if(!_gecko_recvbyte(ptr))
			break;
		ptr++;
		left--;
	}
	return (size - left);
}
#endif

#if !defined(NDEBUG) && !defined(GECKO_SAFE)
static int gecko_sendbuffer(const void *buffer, u32 size)
{
	u32 left = size;
	char *ptr = (char*)buffer;

	while(left>0) {
		if(!_gecko_sendbyte(*ptr))
			break;
		ptr++;
		left--;
	}
	return (size - left);
}
#endif

// Random checksum I pulled out of my ass
u16 checksum(const void* buffer, u32 size) {
	u32 sum = 0xaa55aa55;
    u8 *d = (u8 *)buffer;

    while (size--) {
        sum *= 31337;
        sum += (*d++) ^ (sum >> 24);
    }
    return (sum & 0xffff) ^ (sum >> 16);
}

static int gecko_sendpacket_fragment(u32 channel, const u8 *buffer, u32 size) {
	u16 sum = checksum(buffer, size);
	_gecko_sendbyte(0x01); // header
	_gecko_sendbyte(channel); // channel id byte
	_gecko_sendbyte(size & 255); // size (little endian)
	_gecko_sendbyte((size >> 8) & 255);
	int ret = gecko_sendbuffer(buffer, size);

	// checksum
	_gecko_sendbyte(sum & 255);
	_gecko_sendbyte((sum >> 8) & 255);

	_gecko_sendbyte(0); // end byte

	return ret;
}

static int gecko_sendpacket(u32 channel, const void *buffer, u32 size) {
	u32 offset = 0;

	// break into packets of 4KB
	while (offset < size) {
		u32 remaining = size - offset;
		u32 clamped = remaining > MAX_PACKET_SIZE ? MAX_PACKET_SIZE : remaining;
		int ret = gecko_sendpacket_fragment(channel, (u8*)buffer + offset, clamped);
		if (ret != 0) {
			return offset + ret;
		}
		offset += clamped;
	}

	return 0;
}

#if 0
static int gecko_recvbuffer_safe(void *buffer, u32 size)
{
	u32 left = size;
	char *ptr = (char*)buffer;

	while(left>0) {
		if(_gecko_checkrecv()) {
			if(!_gecko_recvbyte(ptr))
				break;
			ptr++;
			left--;
		}
	}
	return (size - left);
}
#endif

#if !defined(NDEBUG) && defined(GECKO_SAFE)
static int gecko_sendbuffer_safe(const void *buffer, u32 size)
{
	u32 left = size;
	char *ptr = (char*)buffer;

	if((read32(HW_EXICTRL) & EXICTRL_ENABLE_EXI) == 0)
		return left;

	while(left>0) {
		if(_gecko_checksend()) {
			if(!_gecko_sendbyte(*ptr))
				break;
			if(*ptr == '\n') {
#ifdef GECKO_LFCR
				_gecko_sendbyte('\r');
#endif
				break;
			}
			ptr++;
			left--;
		}
	}
	return (size - left);
}
#endif

void gecko_init(void)
{
	write32(EXI0_CSR, 0);
	write32(EXI1_CSR, 0);
	write32(EXI2_CSR, 0);

	if (!gecko_isalive())
		return;

	gecko_found = 1;

	gecko_flush();
	gecko_console_enabled = 1;

	gecko_printf("gecko id: %08x\n", _gecko_getid());
}

u8 gecko_enable_console(const u8 enable)
{
	if (enable) {
		if (gecko_isalive())
			gecko_console_enabled = 1;
	} else
		gecko_console_enabled = 0;

	return gecko_console_enabled;
}

#ifndef NDEBUG
int gecko_printf(const char *fmt, ...)
{
	if (!gecko_console_enabled)
		return 0;

	va_list args;
	char buffer[256];
	int i;

	va_start(args, fmt);
	i = vsprintf(buffer, fmt, args);
	va_end(args);

#ifdef GECKO_SAFE
	return gecko_sendbuffer_safe(buffer, i);
#else
	return gecko_sendpacket(CHAN_MINI_LOG, buffer, i);
#endif
}
#endif

void gecko_send(const char *bufffer, u32 size) {
	if (!gecko_console_enabled)
		return;

	gecko_sendpacket(CHAN_POWERPC_LOG, bufffer, size);
}

u32 packet_channel = 0;
u32 packet_size = 0;
static u8 packet_buffer[MAX_PACKET_SIZE + 3];

void gecko_handlepacket() {
	u32 expected = packet_buffer[packet_size] | (packet_buffer[packet_size+1] << 8);
	u32 actual = checksum(packet_buffer, packet_size);
	gecko_printf("Revc Packet: chan(%x), size(%i), checksum(%04x, %04x)\n",
		packet_channel, packet_size, expected, actual);
	gecko_printf("Data:");

	for (u32 i = 0; i < packet_size; i++)
		gecko_printf("%02x ", *(packet_buffer + i));
	gecko_printf("\n");

	// Memory Card Port A (Channel 0, Device 0, Frequency 3 (1Mhz Clock))
	write32(EXI0_CSR, 0x80 | (4 << 4));
	write32(EXI0_DATA, 0x00000000);
	write32(EXI0_CR, 0x19); // two byte immediate read/write
	while (read32(EXI0_CR) & 1);
	write32(EXI0_DATA, 0x00000000);
	write32(EXI0_CR, 0x39); // four byte immediate read/write
	while (read32(EXI0_CR) & 1);
	u32 i = read32(EXI0_DATA);


	gecko_printf("exiA 88 id = %08x\n", i);

	// for (int i=0; i < strlen("Hello World!\n");) {
	// 	char c = "Hello World!\n"[i];
	// 	write32(EXI0_DATA, 0xB0000000 | c << 20);
	// 	write32(EXI0_CR, 0x39); // four byte immediate read/write
	// 	while (read32(EXI0_CR) & 1);
	// 	//gecko_printf("sent %c, got %08x\n", c, read32(EXI0_DATA));
	// 	if (read32(EXI0_DATA) & 0x04000000)
	// 		i++;
	// }

	write32(EXI0_CSR, 0);
	gecko_printf("sent\n");
}

// irq context

#define GECKO_STATE_NONE 0
#define GECKO_STATE_RECEIVE_BUFFER_SIZE 1
#define GECKO_STATE_RECEIVE_BUFFER 2
#define GECKO_STATE_RECEIVE_PACKET 3

#define GECKO_BUFFER_MAX (20 * 1024 * 1024)

#define GECKO_CMD_BIN_ARM 0x4241524d
#define GECKO_CMD_BIN_PPC 0x42505043

static u32 _gecko_cmd = 0;
static u32 _gecko_cmd_start_time = 0;
static u32 _gecko_state = GECKO_STATE_NONE;
static u32 _gecko_receive_left = 0;
static u32 _gecko_receive_len = 0;
static u8 *_gecko_receive_buffer = NULL;



void gecko_process(void) {
	u8 b;

	if (!gecko_found)
		return;

	if (_gecko_cmd_start_time && read32(HW_TIMER) >
			(_gecko_cmd_start_time + IRQ_ALARM_MS2REG(5000)))
		goto cleanup;

	switch (_gecko_state) {
	case GECKO_STATE_NONE:
		if (!_gecko_checkrecv() || !_gecko_recvbyte(&b))
			return;

		_gecko_cmd <<= 8;
		_gecko_cmd |= b;

		switch (_gecko_cmd) {
		case GECKO_CMD_BIN_ARM:
			_gecko_state = GECKO_STATE_RECEIVE_BUFFER_SIZE;
			_gecko_receive_len = 0;
			_gecko_receive_left = 4;
			_gecko_receive_buffer = (u8 *) 0x10100000;

			_gecko_cmd_start_time = read32(HW_TIMER);

			// sorry pal, that memory is mine now
			powerpc_hang();

			break;

		case GECKO_CMD_BIN_PPC:
			_gecko_state = GECKO_STATE_RECEIVE_BUFFER_SIZE;
			_gecko_receive_len = 0;
			_gecko_receive_left = 4;
			_gecko_receive_buffer = (u8 *) 0x10100000;

			_gecko_cmd_start_time = read32(HW_TIMER);

			// sorry pal, that memory is mine now
			powerpc_hang();

			break;
		default:
			if ((_gecko_cmd & 0xFF000000) == 0x01000000) {
				packet_channel = (_gecko_cmd >> 16) & 0xff;
				packet_size = (_gecko_cmd & 0xff) << 8 | ((_gecko_cmd >> 8) & 0xff);

				if (packet_size > MAX_PACKET_SIZE) {
					packet_size = MAX_PACKET_SIZE;
				}

				_gecko_state = GECKO_STATE_RECEIVE_PACKET;
				_gecko_receive_len = 0;
				_gecko_receive_left = packet_size + 3;
				_gecko_receive_buffer = packet_buffer;

				_gecko_cmd_start_time = read32(HW_TIMER);
			}
			break;
		}

		return;

	case GECKO_STATE_RECEIVE_BUFFER_SIZE:
		if (!_gecko_checkrecv() || !_gecko_recvbyte(&b))
			return;

		_gecko_receive_len <<= 8;
		_gecko_receive_len |= b;
		_gecko_receive_left--;

		if (!_gecko_receive_left) {
			if (_gecko_receive_len > GECKO_BUFFER_MAX)
				goto cleanup;

			_gecko_state = GECKO_STATE_RECEIVE_BUFFER;
			_gecko_receive_left = _gecko_receive_len;
		}

		return;

	case GECKO_STATE_RECEIVE_BUFFER:
		while (_gecko_receive_left) {
			if (!_gecko_checkrecv() || !_gecko_recvbyte(_gecko_receive_buffer))
				return;

			_gecko_receive_buffer++;
			_gecko_receive_left--;
		}

		if (!_gecko_receive_left)
			break;

		return;

	case GECKO_STATE_RECEIVE_PACKET: {
		while (_gecko_receive_left) {
			if (!_gecko_checkrecv() || !_gecko_recvbyte(_gecko_receive_buffer))
				return;

			_gecko_receive_buffer++;
			_gecko_receive_left--;
		}

		if (!_gecko_receive_left)
			break;

		return;
	}


	default:
		gecko_printf("MINI/GECKO: internal error\n");
		return;
	}

	ioshdr *h;

	// done receiving, handle the command
	switch (_gecko_cmd) {
	case GECKO_CMD_BIN_ARM:
		gecko_printf("arm bin upload complete\n");
		h = (ioshdr *) (u32 *) 0x10100000;

		gecko_printf("size: %i\n", h->hdrsize);

		if (h->hdrsize != sizeof (ioshdr))
			goto cleanup;

		gecko_printf("elf header: %08x %08x\n", *(u32 *) (h->hdrsize + h->loadersize), *(u32 *) (h->hdrsize + h->loadersize + 4));

		if (memcmp("\x7F" "ELF\x01\x02\x01",
					(void *) (h->hdrsize + h->loadersize), 7))
			goto cleanup;

		ipc_enqueue_slow(IPC_DEV_SYS, IPC_SYS_JUMP, 1, h->hdrsize + 0x10100000);
		break;

	case GECKO_CMD_BIN_PPC:
		ipc_enqueue_slow(IPC_DEV_PPC, IPC_PPC_BOOT, 3,
							1, (u32) 0x10100000, _gecko_receive_len);
		break;
	default:
		gecko_handlepacket();
		break;
	}

cleanup:
	gecko_flush();

	_gecko_cmd = 0;
	_gecko_cmd_start_time = 0;
	_gecko_state = GECKO_STATE_NONE;
}

#endif

