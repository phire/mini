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

static u8 recv_buf[255];
static u32 recv_buff_offset = 0;

static u8 was_recv = 0;
static u8 was_send = 0;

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

static u32 _gecko_recvbyte_unbuffered(u8 *recvbyte)
{
	if (was_send) {
		was_send = 0;
	}
	was_recv = 1;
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

static u32 _gecko_recvbyte(u8 *recvbyte)
{
	// Handle any buffered bytes
	if (recv_buff_offset > 0) {
		(*recvbyte) = recv_buf[0];

		// Move down
		for (u32 i = 0; i < recv_buff_offset; i++) {
			recv_buf[i] = recv_buf[i+1];
		}

		--recv_buff_offset;
		return 1;
	}

	return _gecko_recvbyte_unbuffered(recvbyte);
}

static u32 _gecko_bufferbyte() {
	if (recv_buff_offset > sizeof(recv_buf)) {
		return 255; // error, buffer full
	}

	u32 ret = _gecko_recvbyte_unbuffered(&recv_buf[recv_buff_offset]);

	if (ret) {
		recv_buff_offset++;
	}
	return ret;
}

static u32 _gecko_fill_buffer() {
	u32 ret = _gecko_bufferbyte();
	while (ret == 1)
		ret = _gecko_bufferbyte();

	return ret == 0;
}

#if 0
static u32 _gecko_checksend(void)
{
	u32 i = 0;
	i = _gecko_command(0xC0000000);
	if (i&0x04000000)
		return 1; // Return 1 if safe to send
	return 0;
}
#endif

static u32 _gecko_checkrecv_unbuffered(void)
{
	u32 i = 0;
	i = _gecko_command(0xD0000000);
	if (i&0x04000000)
		return 1; // Return 1 if safe to recv
	return 0;
}

static u32 _gecko_checkrecv(void)
{
	if (recv_buff_offset)
		return 1;
	return _gecko_checkrecv_unbuffered();
}

static u32 _gecko_sendbyte_inner(u8 sendbyte)
{
	if (was_recv) {
		was_recv = 0;
	}

	was_send = 1;

	u32 i = 0;
	i = _gecko_command(0xB0000000 | (sendbyte<<20));
	if (i&0x04000000) {
		return 1; // Return 1 if byte was sent
	}
	return 0;
}

static u32 _gecko_sendbyte(u8 sendbyte)
{
	// Major design flaw with the usbgecko, or at least the usbgecko clone I have:
	// Any attempt to tx while an rx byte is waiting appears to drop bytes

	// The required workaround here is not cheap :(

	// if (!was_recv)
	// 	return _gecko_sendbyte_inner(sendbyte);

	int retries = 10;
	while (retries--) {
		// Are we blocked by an rx byte?
		if (_gecko_checkrecv_unbuffered()) {
			// yes, try to buffer them
			if (!_gecko_fill_buffer()) {
				return 0; // buffer overflowed
			}
		} else {
			// It's safe to send
			if(_gecko_sendbyte_inner(sendbyte)) {
				return 1;
			}

			// tx buffer full? sleep and retry
			udelay(1000);
		}
	}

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

	int ret;
	ret  = _gecko_sendbyte(0x01); // header
	ret &= _gecko_sendbyte(channel); // channel id byte
	ret &= _gecko_sendbyte(size & 255); // size (little endian)
	ret &= _gecko_sendbyte((size >> 8) & 255);
	ret &= gecko_sendbuffer(buffer, size);

	// checksum
	ret &= _gecko_sendbyte(sum & 255);
	ret &= _gecko_sendbyte((sum >> 8) & 255);

	ret &= _gecko_sendbyte(0); // end byte

	return ret;
}

int gecko_sendpacket(u32 channel, const void *buffer, u32 size) {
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

	return gecko_sendpacket(CHAN_MINI_LOG, buffer, i);
}

void gecko_send(const char *bufffer, u32 size) {
	if (!gecko_console_enabled)
		return;

	gecko_sendpacket(CHAN_POWERPC_LOG, bufffer, size);
}

#define NUM_RECV_FNS 10

static struct recv_fn_entry {
	u32 channel;
	recv_fn_t fn;
} recv_fns[NUM_RECV_FNS];
static u32 recv_fn_count = 0;

void register_recv(u32 channel, recv_fn_t fn) {
	if (recv_fn_count < NUM_RECV_FNS) {
		u32 n = recv_fn_count++;
		recv_fns[n].channel = channel;
		recv_fns[n].fn = fn;
	}
}

u32 packet_channel = 0;
u32 packet_size = 0;
static u8 packet_buffer[MAX_PACKET_SIZE + 3];

void gecko_handlepacket() {
	u32 expected = packet_buffer[packet_size] | (packet_buffer[packet_size+1] << 8);
	u32 actual = checksum(packet_buffer, packet_size);
	//gecko_printf("Revc Packet: chan(%x), size(%i), checksum(%04x, %04x)\n",
	// 	packet_channel, packet_size, expected, actual);
	// gecko_printf("Data:");

	// for (u32 i = 0; i < (packet_size ); i++)
	//  	gecko_printf("%02x ", packet_buffer[i]);
	// gecko_printf("\n");

	if (expected != actual) {
		gecko_printf("packet checksum failed\n");
		return;
	}

	for (u32 i = 0; i < recv_fn_count; i++) {
		if (recv_fns[i].channel == packet_channel) {
			recv_fns[i].fn(packet_size, packet_buffer);
		}
	}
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
					gecko_printf("Packet size clamped\n");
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

		if (!_gecko_receive_left) {
			break;
		}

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

