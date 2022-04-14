/*
	mini - a Free Software replacement for the Nintendo/BroadOn IOS.
	linker script

Copyright (C) 2008, 2009	Hector Martin "marcan" <marcan@marcansoft.com>

# This code is licensed to you under the terms of the GNU GPL, version 2;
# see file COPYING or http://www.gnu.org/licenses/old-licenses/gpl-2.0.txt
*/

OUTPUT_FORMAT("elf32-bigarm")
OUTPUT_ARCH(arm)
EXTERN(_start)
EXTERN(__ipc_info)
ENTRY(_start)

__stack_size = 0x400;
__irqstack_size = 0x250;
__excstack_size = 0x200;

MEMORY {
	sram		: ORIGIN = 0xffff0000, LENGTH = 64K - 256
	sram2		: ORIGIN = 0xfffe0000, LENGTH = 16K
	atomic      : ORIGIN = 0xffffff00, LENGTH = 256
	pagetable	: ORIGIN = 0xfffe4000, LENGTH = 16K
	mem2		: ORIGIN = 0x13f00000, LENGTH = 1M
}

__mem2_area_start = ORIGIN(mem2);
__mem2_area_size = LENGTH(mem2);
__mem2_area_end = ORIGIN(mem2) + LENGTH(mem2);

__page_table = ORIGIN(pagetable);

SECTIONS
{
	.rodata.mem2 :
	{
		*(.rodata.mem2)
		. = ALIGN(4);
	} >mem2

	.data.mem2 :
	{
		*(.data.mem2)
		. = ALIGN(4);
	} >mem2

	.bss.mem2 :
	{
		__bss2_start = . ;
		*(.bss.mem2)
		. = ALIGN(4);
		__bss2_end = . ;
	} >mem2

	.ipcinfo __mem2_area_end - 4 :
	{
		LONG(__ipc_info);
	} >mem2

	.init :
	{
		*(.init)
		. = ALIGN(4);
	} >sram

	.text :
	{
		*(.text*)
		*(.text.*)
		*(.gnu.warning)
		*(.gnu.linkonce.t*)
		*(.glue_7)
		*(.glue_7t)
		. = ALIGN(4);
	} >sram

	.rodata :
	{
		*(.rodata)
		*all.rodata*(*)
		*(.roda)
		*(.rodata.*)
		*(.gnu.linkonce.r*)
		. = ALIGN(4);
		__init_array_start = .;
		KEEP(*(.init_array*))
		__init_array_end = .;
		. = ALIGN(4);
	} >sram2

	.data :
	{
		*(.data)
		*(.data.*)
		*(.gnu.linkonce.d*)
		__threads_start = .;
		*(.threads)
		__threads_end = .;
		. = ALIGN(4);
	} >sram2

	.bss :
	{
		__bss_start = . ;
		*(.dynbss)
		*(.gnu.linkonce.b*)
		*(.bss*)
		*(COMMON)
		. = ALIGN(4);
		__bss_end = . ;
	} >sram2

	.stack :
	{
		. = ALIGN(16);
		__stack_end = .;
		. = . +__stack_size;
		. = ALIGN(16);
		__main_thread_stack = .;
		__irqstack_end = .;
		. = . +__irqstack_size;
		. = ALIGN(16);
		__irqstack_addr = .;
		__excstack_end = .;
		. = . +__excstack_size;
		. = ALIGN(16);
		__exc_thread_stack = .;

		__test_thread_stack_end = .;
		. = . +__stack_size;
		. = ALIGN(16);
		__test_thread_stack = .;
		__gecko_thread_stack_end = .;
		. = . +__stack_size;
		. = ALIGN(16);
		__gecko_thread_stack = .;
		__gecko_sendthread_stack_end = .;
		. = . +128;
		. = ALIGN(16);
		__gecko_sendthread_stack = .;
		__rpc_thread_stack_end = .;
		. = . +__stack_size;
		. = ALIGN(16);
		__rpc_thread_stack = .;
	} >sram2

	.atomic :
	{
		__atomic_start = .;
		*(.atomic)
	} > atomic

	/DISCARD/ :
	{
		*(.ARM.exidx*)
		*(.ARM.extab*)
	}

}


