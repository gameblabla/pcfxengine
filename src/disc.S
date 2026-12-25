/* The start of a disc with two programs: the emulator for games without the Arcade Card, and the same
 * with it. Either needs almost all of the RAM for itself, and constants in place of tests to be fast. So
 * they stay apart: this copies the second to the end of the RAM, out of the way of the first, which
 * starts, has the menu and runs the game. If the game looks for the card, the second takes its place
 * (card_start in main.c) and boots the game again. That comes before a game shows anything.
 *
 * The code from _kept on is copied too, so it must not depend on where it is. */
#include "cdmem.h"

	.section .text
	.global	_start, _kept, _kept_end
	.macro	ADDRESS a, r
	movhi	hi(\a), r0, \r
	movea	lo(\a), \r, \r
	.endm

_start:
	ADDRESS	_kept, r6
	ADDRESS	_kept_end, r8
	ADDRESS	KEPT, r7
1:	ld.w	0[r6], r10
	add	4, r6
	st.w	r10, 0[r7]
	add	4, r7
	cmp	r8, r6
	bl	1b
	ADDRESS	KEPT + 4, r10
	jmp	[r10]

	.balign	4
_kept:
	jr	second
	/* The first program. Its startup code clears the RAM up to its stack, which the Makefile puts
	 * below KEPT. */
	ADDRESS	first, r6
	ADDRESS	first_end, r8
	br	start

second:	stsr	psw, r10
	ori	0x1000, r10, r10	/* no interrupts */
	ldsr	r10, psw
	ADDRESS	KEPT + (program - _kept), r6
	ADDRESS	KEPT + (_kept_end - _kept), r8

	/* Copy the program at r6 up to r8 to where it runs. The first moves down a little, over _start. */
start:	ori	0x8000, r0, r7
	mov	r7, r1
1:	ld.w	0[r6], r10
	add	4, r6
	st.w	r10, 0[r7]
	add	4, r7
	cmp	r8, r6
	bl	1b
	ldsr	r0, chcw		/* the instruction cache still has the old code */
	ori	0x8001, r0, r10
	ldsr	r10, chcw
	jmp	[r1]

	.balign	4
program:
	.incbin	SECOND
	.balign	4
_kept_end:
first:	.incbin	FIRST
	.balign	4
first_end:
