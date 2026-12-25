#include "low.h"
#include "cdmem.h"
	.section .text
	.balign	16

#if CD_GAMES
/* I/O handlers and jit_update may take time off the countdown in r20 or end the
 * span, but C code uses that register for values of its own. */
	.macro	GUEST name, target
	.global	\name
\name:
	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r20, 4[sp]
	ld.w	LOW_BIOS_LEFT[r0], r20
	jal	\target
	st.w	r20, LOW_BIOS_LEFT[r0]
	ld.w	4[sp], r20
	ld.w	0[sp], lp
	andi	0xFF, r10, r10
	add	8, sp
	jmp	[lp]
	.endm

	GUEST	_bios_r8, _mem_r8_hw
	GUEST	_bios_w8, _mem_w8_hw
	GUEST	_bios_store, _mem_w8
	GUEST	_bios_setmpr, _mem_setmpr
#endif
