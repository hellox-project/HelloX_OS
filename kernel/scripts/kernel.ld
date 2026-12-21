/*
 * kernel.ld -- Linker script for HelloX kernel master module (GCC build).
 *
 * The master module is loaded at physical address 0x110000 by the boot
 * chain(bootsect -> realinit -> miniker),and miniker transfers control
 * to the FIRST byte of the master image directly. So the entry stub
 * (section .text.entry,which simply jumps to __OS_Entry) must be
 * placed at the very beginning of the .text section.
 *
 * Section layout follows the default GNU ld layout for a freestanding
 * 32-bit executable,with page alignment between the major sections.
 */

ENTRY(__OS_Entry)
SECTIONS
{
	. = 0x110000;

	.text : ALIGN(16)
	{
		/* Entry stub,must be the first bytes of the master image. */
		KEEP(*(.text.entry))
		*(.text.unlikely .text.*_unlikely .text.unlikely.*)
		*(.text.exit .text.exit.*)
		*(.text.startup .text.startup.*)
		*(.text.hot .text.hot.*)
		*(.text .stub .text.* .gnu.linkonce.t.*)
	}

	. = ALIGN(0x1000);

	.rodata :
	{
		*(.rodata .rodata.*)
		*(.data.rel.ro .data.rel.ro.*)
	}

	. = ALIGN(0x1000);

	.eh_frame :
	{
		*(.eh_frame)
	}

	. = ALIGN(0x1000);

	.data :
	{
		*(.data .data.*)
		*(.got .got.*)
		*(.got.plt)
	}

	PROVIDE(_edata = .);
	PROVIDE(edata = .);

	. = ALIGN(0x1000);

	.bss :
	{
		PROVIDE(__bss_start = .);
		*(.bss .bss.*)
		*(COMMON)
		PROVIDE(_end = .);
		PROVIDE(end = .);
	}
}
