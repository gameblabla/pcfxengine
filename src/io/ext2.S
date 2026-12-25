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

#if PCE_CD_MEMORY == 2
/* Arcade Card for translated code, r6 = address, r7 = data. The usual things are done here, the
 * rest in arcade.c. Struct Port: base, offset (+4), step (+6), control (+8) */
	.macro	ARCADE_ADDRESS slow	/* r11 = port, r12 = control, r14 = host address */
	andi	0x8E, r6, r0
	bne	\slow
	andi	0x30, r6, r11
	shr	2, r11			/* 12 bytes each */
	mov	r11, r10
	shl	1, r10
	add	r10, r11
	movhi	hi(_arcade_ports), r11, r11
	movea	lo(_arcade_ports), r11, r11
	ld.w	0[r11], r10
	ld.b	8[r11], r12
	andi	2, r12, r0
	be	1f
	ld.h	4[r11], r14
	andi	0xFFFF, r14, r14
	add	r14, r10
	andi	8, r12, r0
	be	1f
	movhi	0xFF, r10, r10
1:	mov	r10, r14
	shr	13, r14
	andi	0xFF, r14, r14
	shl	2, r14
	movhi	hi(_arcade_pages), r14, r14
	ld.w	lo(_arcade_pages)[r14], r14
	mov	r14, r1
	shr	29, r1
	bne	\slow			/* not in main RAM */
	andi	0x1FFF, r10, r10
	add	r10, r14
	.endm

	.macro	ARCADE_ADVANCE
	andi	1, r12, r0
	be	2f
	ld.h	6[r11], r14
	andi	0x10, r12, r0
	be	1f
	andi	0xFFFF, r14, r14
	ld.w	0[r11], r1
	add	r14, r1
	shl	8, r1
	shr	8, r1
	st.w	r1, 0[r11]
	br	2f
1:	ld.h	4[r11], r1
	add	r14, r1
	st.h	r1, 4[r11]
2:	jr	_cpu_kick_check
	.endm

	.global	_arcade_io_r, _arcade_io_w
_arcade_io_r:
	ARCADE_ADDRESS 9f
	ld.b	0[r14], r10
	andi	0xFF, r10, r10
	ARCADE_ADVANCE
9:	andi	0xFF, r6, r6
	ori	0x200, r6, r6
	jr	_cd_io_r

_arcade_io_w:
	ARCADE_ADDRESS 3f
	st.b	r7, 0[r14]
	ARCADE_ADVANCE
3:	andi	0x80, r6, r0
	bne	9f
	andi	15, r6, r10
	add	-2, r10
	cmp	8, r10			/* data, or 10 and up */
	bnl	9f
	andi	0x30, r6, r11
	shr	2, r11
	mov	r11, r12
	shl	1, r12
	add	r12, r11
	movhi	hi(_arcade_ports), r11, r11
	movea	lo(_arcade_ports), r11, r11
	cmp	3, r10
	bl	6f			/* base */
	cmp	7, r10
	be	7f
	cmp	5, r10
	bnl	5f			/* step */
	ld.b	8[r11], r12
	andi	0x60, r12, r0
	bne	9f			/* may add the offset */
5:	add	1, r10
6:	add	r10, r11
	st.b	r7, 0[r11]
	jr	_cpu_kick_check
7:	andi	0x7F, r7, r7
	st.b	r7, 8[r11]
	jr	_cpu_kick_check
9:	andi	0xFF, r6, r6
	ori	0x200, r6, r6
	jr	_cd_io_w
#endif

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
#if PCE_CD_MEMORY == 2
	st.b	r25, LOW_CPU+0x0C[r0]	/* X */
#endif
	mov	r29, r7			/* PC of the interpreter */
	mov	r20, r8
	jal	_ext1_io_r
	ld.b	LOW_CPU+0x0D[r0], r24
	andi	0xFF, r24, r24
#if PCE_CD_MEMORY == 2
	ld.b	LOW_CPU+0x0C[r0], r25
	andi	0xFF, r25, r25
#endif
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
