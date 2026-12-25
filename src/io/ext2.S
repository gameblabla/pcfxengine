#include "low.h"
	.section .text
	.balign	16

	.global	_ext2_init
	.global	_ext2_reset
	.global	_ext2_io_r
	.global	_ext2_io_w

/* void ext2_init(void); */
_ext2_init:
	jmp	[lp]

/* void ext2_reset(void); */
_ext2_reset:
	jmp	[lp]

/* u8 ext2_io_r(u16 adr); */
_ext2_io_r:
	ori	0xFF, r0, r10
	jmp	[lp]

/* void ext2_io_w(u16 adr, u8 dat); */
_ext2_io_w:
	jmp	[lp]

/* CD interface handlers are C code, which keeps the countdown out of reach
 * of the 7up handler, and they can raise IRQ2. Poll right after them.
 * They call routines in the ranges of _kick_ranges (vdc.S) with values of
 * their own in r20, which the handler took for the countdown: Valis got a
 * page of its code loaded to the wrong address. With LOW_RUN clear it only
 * leaves a note in LOW_KICK. */
	.global	_cd_io_r
	.global	_cd_io_w
_cd_io_r:
	add	-8, sp
	ld.b	LOW_RUN[r0], r10
	st.w	lp, 0[sp]
	st.w	r10, 4[sp]
	st.b	r0, LOW_RUN[r0]
	st.b	r24, LOW_CPU+0x0D[r0]	/* Y and S, for the copy loops */
	st.b	r28, LOW_CPU+0x08[r0]
	mov	r29, r7			/* PC of the interpreter */
	mov	r20, r8
	jal	_ext1_io_r
	ld.b	LOW_CPU+0x0D[r0], r24
	andi	0xFF, r24, r24
	br	1f
_cd_io_w:
	add	-8, sp
	ld.b	LOW_RUN[r0], r10
	st.w	lp, 0[sp]
	st.w	r10, 4[sp]
	st.b	r0, LOW_RUN[r0]
	mov	r29, r8
	mov	r20, r9
	jal	_ext1_io_w
1:	/* Charge the time it took. */
	movhi	hi(_cd_cycles), r0, r12
	ld.w	lo(_cd_cycles)[r12], r11
	st.w	r0, lo(_cd_cycles)[r12]
	sub	r11, r20
	ld.w	4[sp], r11
	ld.w	0[sp], lp
	st.b	r11, LOW_RUN[r0]
	add	8, sp
	mov	r10, r12
	ld.b	LOW_CPU+0x11[r0], r11
	andi	1, r11, r0
	be	2f
	mov	1, r11
	st.b	r11, LOW_KICK[r0]
2:	mov	lp, r13
	jal	_cpu_kick_check
	mov	r12, r10
	jmp	[r13]
