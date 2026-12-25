/*
 *	entry_jmp.S -- Master's entry stub.
 *
 *	The mini-kernel transfers control to the master's start
 *	address(0x110000) directly,so this stub is placed at the
 *	very beginning of the master's text section by the linker
 *	script(kernel.ld,via KEEP(*(.text.entry))). It simply jumps
 *	to the real OS entry routine __OS_Entry.
 */

	.code32
	.section .text.entry,"ax",@progbits
	.globl __hx_master_entry
__hx_master_entry:
	jmp __OS_Entry

	.section .note.GNU-stack,"",@progbits
