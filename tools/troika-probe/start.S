/*
 * Entry of the troika boot probe: an arm64 Linux "Image" (Documentation/arch/arm64/booting.rst), entered with the MMU
 * off and x0 = the device tree. It runs at whatever exception level the boot loader left and changes none of it.
 */
	.section .text.head, "ax"
	.globl	_head
_head:
	b	entry
	.long	0
	.quad	0x80000                 /* text_offset, as the stock kernel's */
	.quad	__image_end - _head     /* image_size */
	.quad	0xa                     /* little endian, 4 KB pages, anywhere */
	.quad	0, 0, 0
	.ascii	"ARM\x64"
	.long	0

	.text
entry:
	msr	daifset, #0xf
	adrp	x9, stack_top
	add	x9, x9, :lo12:stack_top
	mov	sp, x9
	adrp	x10, vectors
	add	x10, x10, :lo12:vectors
	mrs	x9, CurrentEL
	lsr	x9, x9, #2
	cmp	x9, #2
	b.ne	1f
	msr	vbar_el2, x10
	b	2f
1:	msr	vbar_el1, x10
2:	isb
	adr	x1, _head
	bl	probe_main
3:	wfe
	b	3b

/* Any exception: say which, then restart (probe_fault does not return). */
	.balign	2048
vectors:
	.rept	16
	.balign	128
	b	fault
	.endr
fault:
	mrs	x9, CurrentEL
	lsr	x9, x9, #2
	cmp	x9, #2
	b.ne	1f
	mrs	x0, esr_el2
	mrs	x1, elr_el2
	mrs	x2, far_el2
	b	2f
1:	mrs	x0, esr_el1
	mrs	x1, elr_el1
	mrs	x2, far_el1
2:	adrp	x9, stack_top
	add	x9, x9, :lo12:stack_top
	mov	sp, x9
	bl	probe_fault
	b	3b
3:	wfe
	b	3b

	.section .bss
	.balign	16
	.space	0x4000
stack_top:
