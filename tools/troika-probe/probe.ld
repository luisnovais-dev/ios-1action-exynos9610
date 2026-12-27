ENTRY(_head)
SECTIONS
{
	. = 0;
	.text : { *(.text.head) *(.text .text.*) }
	.rodata : ALIGN(16) { *(.rodata .rodata.*) }
	.data : ALIGN(16) { *(.data .data.*) }
	.bss : ALIGN(16) { *(.bss .bss.*) *(COMMON) . = ALIGN(4096); __image_end = .; }
	/DISCARD/ : { *(.comment) *(.note .note.*) *(.eh_frame .eh_frame_hdr) }
}
