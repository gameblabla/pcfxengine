#include "low.h"
	.section .text
	.balign	16
	.global	_tmr_init
	.global	_tmr_reset
	.global	_tmr_io_r
	.global	_tmr_io_w

/* Timer state follows the assembly CPU registers. Count in fast CPU
 * clocks, so a slow-mode instruction consumes four times as many. */
_tmr_init:
	jmp	[lp]

_tmr_reset:
	movhi	hi(_g_cpu), r0, r1
	movea	lo(_g_cpu), r1, r1
	st.b	r0, 18[r1]
	movea	1024, r0, r10
	st.w	r10, 20[r1]
	st.w	r10, 24[r1]
	jmp	[lp]

/* The ASM core keeps elapsed time in its countdown register (r20)
 * until the next event: live = timer_left - (span - r20). These
 * handlers are only reached from inside cpu_run. */
_tmr_io_r:
	movhi	hi(_g_cpu), r0, r1
	movea	lo(_g_cpu), r1, r1
	ld.w	20[r1], r11
	ld.b	18[r1], r12
	cmp	0, r12
	be	1f
	ld.w	32[r1], r12
	sub	r20, r12
	sub	r12, r11
	cmp	-TIMER_LATE, r11	/* $7F for one cycle before */
	bgt	1f
	ld.w	24[r1], r12
	add	r12, r11
1:	movhi	hi(_g_io_buf), r0, r1
	ld.b	lo(_g_io_buf)[r1], r10
	addi	1-TIMER_START, r11, r11
	shr	10, r11
	andi	0x7F, r11, r11
	andi	0x80, r10, r10
	or	r11, r10
	st.b	r10, lo(_g_io_buf)[r1]
	jr	_cpu_kick_check

_tmr_io_w:
	movhi	hi(_g_io_buf), r0, r1
	st.b	r7, lo(_g_io_buf)[r1]
	movhi	hi(_g_cpu), r0, r1
	movea	lo(_g_cpu), r1, r1
	andi	1, r6, r0
	bne	1f
	/* Too late for a period that began during this instruction */
	ld.b	18[r1], r10
	cmp	0, r10
	be	5f
	ld.w	32[r1], r12
	sub	r20, r12
	ld.w	20[r1], r10
	sub	r10, r12
	cmp	TIMER_LATE, r12
	blt	5f
	ld.w	24[r1], r12
	add	r12, r10
	st.w	r10, 20[r1]
	stsr	psw, r13
	ori	0x1000, r13, r12
	ldsr	r12, psw
	ld.b	17[r1], r11
	ori	4, r11, r11
	st.b	r11, 17[r1]
	ldsr	r13, psw
5:	andi	0x7F, r7, r7
	add	1, r7
	shl	10, r7
	st.w	r7, 24[r1]
	ld.b	18[r1], r10
	addi	-TIMER_EXACT, r7, r0
	blt	6f
	cmp	0, r10
	be	6f
	mov	3, r10
	st.b	r10, 18[r1]
6:	jr	_cpu_kick_check
1:	/* A rising edge reloads the counter, a falling edge freezes it.
	 * Both fold in the time elapsed since the last event. */
	ld.b	18[r1], r10
	andi	1, r7, r7
	andi	1, r10, r10
	cmp	r10, r7
	be	2f
	mov	r7, r10
	shl	1, r10
	or	r7, r10			/* on time at first, see TIMER_EXACT */
	st.b	r10, 18[r1]
	ld.w	32[r1], r12
	sub	r20, r12
	cmp	0, r7
	be	3f
	ld.w	24[r1], r10
	add	r12, r10
	add	TIMER_START, r10
	st.w	r10, 20[r1]
	jr	_cpu_force_event	/* it may expire before the time granted so far */
3:	ld.w	20[r1], r10
	sub	r12, r10
	/* The unit counts if its second half began, and may be the last one. */
	addi	-512-TIMER_START, r10, r10
	bgt	4f
	ld.w	24[r1], r11
	add	r11, r10
	stsr	psw, r13
	ori	0x1000, r13, r12
	ldsr	r12, psw
	ld.b	17[r1], r11
	ori	4, r11, r11
	st.b	r11, 17[r1]
	ldsr	r13, psw
	st.w	r10, 20[r1]
	mov	2, r10
	st.b	r10, LOW_IRQ_STEP[r0]	/* one more instruction runs (two at high speed on a PC Engine) */
	jr	_cpu_force_event
4:	st.w	r10, 20[r1]
2:	jr	_cpu_kick_check
