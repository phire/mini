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
#include "thread.h"
#include "mutex.h"
#include "channel.h"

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

struct packet_fragment {
	u32 channel;
	u8 *buffer;
	u32 size;
	u32 checksum;
};
REGISTER_CHANNEL(send_packet);

static int gecko_actually_sendpacket_fragment(struct packet_fragment* msg) {

	int ret;
	ret  = _gecko_sendbyte(0x01); // header
	ret &= _gecko_sendbyte(msg->channel); // channel id byte
	ret &= _gecko_sendbyte(msg->size & 255); // size (little endian)
	ret &= _gecko_sendbyte((msg->size >> 8) & 255);
	ret &= gecko_sendbuffer(msg->buffer, msg->size);

	// checksum
	ret &= _gecko_sendbyte(msg->checksum & 255);
	ret &= _gecko_sendbyte((msg->checksum >> 8) & 255);

	ret &= _gecko_sendbyte(0); // end byte

	return ret;
}


void gecko_sendthread_main() {
	while (1) {
		struct packet_fragment* msg = chan_recv(&send_packet);
		gecko_actually_sendpacket_fragment(msg);
	}
}

REGISTER_THREAD(gecko_sendthread, gecko_sendthread_main, NULL);

static void gecko_sendpacket_fragment(u32 channel, const u8 *buffer, u32 size) {
	struct packet_fragment msg = {
		.channel = channel,
		.buffer = (u8*)buffer,
		.size = size,
		.checksum = checksum(buffer, size), // Might as well do the checksum on this thread
	};
	//gecko_actually_sendpacket_fragment(&msg);

	chan_send(&send_packet, &msg);
}

int gecko_sendpacket(u32 channel, const void *buffer, u32 size) {
	u32 offset = 0;

	// break into packets of 4KB
	while (offset < size) {
		u32 remaining = size - offset;
		u32 clamped = remaining > MAX_PACKET_SIZE ? MAX_PACKET_SIZE : remaining;
		gecko_sendpacket_fragment(channel, (u8*)buffer + offset, clamped);
		offset += clamped;
	}

	return 0;
}

void gecko_init(void)
{
	if (gecko_console_enabled)
		return;

	write32(EXI0_CSR, 0);
	write32(EXI1_CSR, 0);
	write32(EXI2_CSR, 0);

	if (!gecko_isalive())
		return;

	gecko_found = 1;

	gecko_flush();
	gecko_console_enabled = 1;

	start_thread(&gecko_thread);
	start_thread(&gecko_sendthread);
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

#define PRINTF_PACKET_SIZE 48
struct gecko_out_arg {
	u32 pos;
	char buffer[PRINTF_PACKET_SIZE];
};

static void gecko_out_do_send(struct gecko_out_arg* arg) {
	gecko_sendpacket(CHAN_MINI_LOG, arg->buffer, arg->pos);
	arg->pos = 0;
}

static void gecko_out_fn(void* _arg, __attribute__((unused)) size_t off, char ch) {
	struct gecko_out_arg* arg = (struct gecko_out_arg*) _arg;

	if (arg->pos == PRINTF_PACKET_SIZE) {
		gecko_out_do_send(arg);
	}

	arg->buffer[arg->pos++] = ch;
}

int gecko_printf(const char *fmt, ...)
{
	if (!gecko_console_enabled)
		return 0;

	va_list args;
	int i;

	// To save on stack usage, we split printfs into packets of max 48 bytes

	struct gecko_out_arg arg = {
		.pos = 0
	};

	va_start(args, fmt);
	i = vfnprintf(&gecko_out_fn, &arg, INT_MAX, fmt, args);
	va_end(args);

	if (arg.pos != 0) {
		gecko_out_do_send(&arg);
	}

	return i;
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

u8 recv() {
	u8 b;
	if (!_gecko_checkrecv() || !_gecko_recvbyte(&b))
		yield(YIELD_STALL);

	return b;
}

static u8 packet_buffer[MAX_PACKET_SIZE];
void gecko_thread_main() {

	// Support gecko hotplug
	while (!gecko_found) {
		gecko_init();
		yield(YIELD_STALL);
	}

	for (;;) {
		u32 _gecko_cmd = 0;
		u32 _gecko_receive_left = 0;
		u8 *_gecko_receive_ptr = NULL;

		u32 packet_channel = 0;
		u32 packet_size = 0;

		while (_gecko_receive_left == 0) {
			_gecko_cmd <<= 8;
			_gecko_cmd |= recv();

			if ((_gecko_cmd & 0xFF000000) == 0x01000000) {
				packet_channel = (_gecko_cmd >> 16) & 0xff;
				packet_size = (_gecko_cmd & 0xff) << 8 | ((_gecko_cmd >> 8) & 0xff);

				if (packet_size > MAX_PACKET_SIZE) {
					gecko_printf("Packet size clamped\n");
					packet_size = MAX_PACKET_SIZE;
				}

				_gecko_receive_left = packet_size;
				_gecko_receive_ptr = packet_buffer;
			}
		}

		while (_gecko_receive_left) {
			*_gecko_receive_ptr = recv();

			_gecko_receive_ptr++;
			_gecko_receive_left--;
		}

		u32 actual_checksum = checksum(packet_buffer, packet_size);

		u32 expected_checksum = recv();
		expected_checksum |= recv() << 8;

		u8 stop_byte = recv();

		// done receiving, process the packet

		if (expected_checksum != actual_checksum || stop_byte != 0) {
			gecko_printf("packet checksum failed\n");
			continue;
		}

		for (u32 i = 0; i < recv_fn_count; i++) {
			if (recv_fns[i].channel == packet_channel) {
				recv_fns[i].fn(packet_size, packet_buffer);
			}
		}

		// Let other threads do work between packets
		yield(YIELD_CONTINUE);
	}
}

REGISTER_THREAD(gecko_thread, gecko_thread_main, NULL);

#endif

