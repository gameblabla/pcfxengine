/* The hardware tests as they are on the disc. The menu reads this to KEPT (ui.c) and jumps there. It moves the program to where it runs. */
#include "cdmem.h"
	.section .text
	.global	_start
_start:	jr	1f
	.long	HWTEST_MAGIC
1:	stsr	psw, r10
	ori	0x1000, r10, r10
	ldsr	r10, psw
	movhi	hi(KEPT + (program - _start)), r0, r6
	movea	lo(KEPT + (program - _start)), r6, r6
	movhi	hi(KEPT + (program_end - _start)), r0, r8
	movea	lo(KEPT + (program_end - _start)), r8, r8
	ori	0x8000, r0, r7
	mov	r7, r1
2:	ld.w	0[r6], r10
	add	4, r6
	st.w	r10, 0[r7]
	add	4, r7
	cmp	r8, r6
	bl	2b
	ldsr	r0, chcw
	ori	0x8001, r0, r10
	ldsr	r10, chcw
	jmp	[r1]
	.balign	4
program:
	.incbin	PROGRAM
	.balign	4
program_end:
