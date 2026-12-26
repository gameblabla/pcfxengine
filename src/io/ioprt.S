/* TODO:
 * Support Turbo Tap (with second PCFX pad)
 * Support 6btn pad
 */

	.section .text
	.balign	16

#include "low.h"
#include "cdmem.h"

#ifndef PCE_REGION
#define PCE_REGION 1 /* 1=PCE, 0=TG16 (make REGION=us) */
#endif
#ifndef DET
#define DET 0
#endif
#define PCECD_USE 1 /* 1=No, 0=Yes */

#define IOPRT_PAD 0

#define IOPRT_DFLT_STATE (0x30 | (PCE_REGION<<6) | (PCECD_USE<<7))

	.global	_ioprt_init
	.global	_ioprt_reset
	.global	_ioprt_io_r
	.global	_ioprt_io_w

_ioprt_state:
	.long	0
_ioprt_pad:	/* pad bits, active low */
	.long	0
	
/* void ioprt_init(void); */
_ioprt_init:
	mov	IOPRT_PAD, r6
	jr	_contrlr_pad_init

/* void ioprt_reset(void); */
_ioprt_reset:
	movhi	hi(_ioprt_state), r0, r1
	st.b	r0, lo(_ioprt_state)[r1]
	jmp	[lp]

/* u8 ioprt_io_r(u16 adr); */
_ioprt_io_r:
	addi	-4, sp, sp
	st.w	lp, 0[sp]

	/* Games strobe the port many times a frame. Ask the pad once. */
	ld.b	LOW_PAD_VALID[r0], r10
	movhi	hi(_ioprt_pad), r0, r1
	cmp	0, r10
	ld.w	lo(_ioprt_pad)[r1], r12
	bne	3f
#if DET || PAD_SCRIPT
	jal	_pad_script
#else
	jal	_pad_now
#endif
	not	r10, r12
	mov	1, r10
	st.b	r10, LOW_PAD_VALID[r0]
	movhi	hi(_ioprt_pad), r0, r1
	st.w	r12, lo(_ioprt_pad)[r1]
3:
	movhi	hi(_ioprt_state), r0, r1
	ld.b	lo(_ioprt_state)[r1], r11

	movea	IOPRT_DFLT_STATE, r0, r10

#if CD_OR_HUCARD
	movhi hi(_g_cd_mode), r0, r1
	ld.w lo(_g_cd_mode)[r1], r13
	shl 7, r13
	sub r13, r10
#elif CD_GAMES
	addi	-0x80, r10, r10
#endif
	andi	2, r11, r0
	bne	1f
	andi	1, r11, r0
	bne	2f
/* SEL is low, buttons */
	andi	0xC0, r12, r11
	andi	0x03, r12, r12
	shr	4, r11
	or	r11, r12
	or	r12, r10

	movhi	hi(_g_io_buf), r0, r1
	st.b	r10, lo(_g_io_buf)[r1]

	ld.w	0[sp], lp
	addi	4, sp, sp
	jr	_cpu_kick_check
/* SEL is high, dirpad */
2:
	shr	8, r12
	andi	15, r12, r12
	or	r12, r10
/* CLR is high, return all-zero */
1:
	movhi	hi(_g_io_buf), r0, r1
	st.b	r10, lo(_g_io_buf)[r1]

	ld.w	0[sp], lp
	addi	4, sp, sp
	jr	_cpu_kick_check

#if CD_GAMES
/* What the BIOS does for a pad: 1 to the port, read the directions, 0, read the buttons. Returns the directions
 * in the upper half. */
	.global	_ioprt_pads
_ioprt_pads:
	add	-8, sp
	movhi	hi(_ioprt_state), r0, r1
	st.w	lp, 0[sp]
	mov	1, r10
	st.b	r10, lo(_ioprt_state)[r1]
	jal	_ioprt_io_r
	shl	4, r10
	movhi	hi(_ioprt_state), r0, r1
	st.w	r10, 4[sp]
	st.b	r0, lo(_ioprt_state)[r1]
	jal	_ioprt_io_r
	ld.w	4[sp], r11
	ld.w	0[sp], lp
	andi	15, r10, r10
	add	8, sp
	or	r11, r10
	jmp	[lp]
#endif

/* void ioprt_io_w(u16 adr, u8 dat); */
_ioprt_io_w:
	movhi	hi(_ioprt_state), r0, r1
	movhi	hi(_g_io_buf), r0, r10
	st.b	r7, lo(_ioprt_state)[r1]
	st.b	r7, lo(_g_io_buf)[r10]
	jmp	[lp]
