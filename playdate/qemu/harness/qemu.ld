ENTRY(Reset_Handler)
MEMORY
{
	CODE (rx)  : ORIGIN = 0x00000000, LENGTH = 4M
	SRAM (rwx) : ORIGIN = 0x20000000, LENGTH = 4M
	HRAM (rw)  : ORIGIN = 0x60000000, LENGTH = 16M
}
GROUP(libgcc.a libc.a libm.a)
SECTIONS
{
	.text : ALIGN(4)
	{
		KEEP(*(.vectors))
		*/qemu/h_*.o(.text .text.* .rodata*)
		*/qemu/p_*.o(.text .text.* .rodata*)
		. = ALIGN(32);
		__game_text_start = .;
		*(.text)
		*(.text.*)
		KEEP(*(.init))
		KEEP(*(.fini))
		*crtbegin.o(.ctors)
		*crtbegin?.o(.ctors)
		*(EXCLUDE_FILE(*crtend?.o *crtend.o) .ctors)
		*(SORT(.ctors.*))
		*(.ctors)
		*crtbegin.o(.dtors)
		*crtbegin?.o(.dtors)
		*(EXCLUDE_FILE(*crtend?.o *crtend.o) .dtors)
		*(SORT(.dtors.*))
		*(.dtors)
		*(.rodata*)
		KEEP(*(.eh_frame*))
		*(.ARM.extab*)
		. = ALIGN(4);
		__etext = .;
	} > CODE

	.data : ALIGN(4)
	{
		__data_start__ = .;
		*/qemu/h_*.o(.data*)
		*/qemu/p_*.o(.data*)
		. = ALIGN(32);
		__game_data_start = .;
		*(vtable)
		*(.data*)
		. = ALIGN(4);
		PROVIDE_HIDDEN (__preinit_array_start = .);
		KEEP(*(.preinit_array))
		PROVIDE_HIDDEN (__preinit_array_end = .);
		. = ALIGN(4);
		PROVIDE_HIDDEN (__init_array_start = .);
		KEEP(*(SORT(.init_array.*)))
		KEEP(*(.init_array))
		PROVIDE_HIDDEN (__init_array_end = .);
		. = ALIGN(4);
		PROVIDE_HIDDEN (__fini_array_start = .);
		KEEP(*(SORT(.fini_array.*)))
		KEEP(*(.fini_array))
		PROVIDE_HIDDEN (__fini_array_end = .);
		. = ALIGN(4);
		__data_end__ = .;
	} > SRAM

	.bss (NOLOAD) : ALIGN(8)
	{
		__bss_start__ = .;
		*/qemu/h_*.o(.bss* COMMON)
		*/qemu/p_*.o(.bss* COMMON)
		. = ALIGN(32);
		__game_bss_start = .;
		*(.bss*)
		*(COMMON)
		*(COM)
		. = ALIGN(8);
		__bss_end__ = .;
	} > SRAM

	.stackarea (NOLOAD) : ALIGN(8192)
	{
		__guard_start = .;
		. += 8192;
		__stack_bottom = .;
		. += 61800;
		__stack_top = .;
	} > SRAM

	/DISCARD/ : { *(.ARM.exidx*) }

	__heap_base = ORIGIN(HRAM);
	__heap_end = ORIGIN(HRAM) + LENGTH(HRAM);
}
