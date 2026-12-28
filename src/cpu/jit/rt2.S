/* More of the runtime for translated code, see rt.S. This is linked last, so that it does not move
 * anything else: the places of the other routines in the instruction cache matter. Among those in
 * rt.S, it made Sapphire take 3% more cycles per frame. Both parts here start at RT2_PAD in
 * the cache, where they evict none of what nearly every block needs. */
#include "low.h"
#include "../asm/regs.h"
#include "jit.h"

	.section .text
	.global	_jit_live2, _jit_live2_end
	.balign	1024
_jit_live2:
	.space	RT2_PAD
#if !DET && !NO_FAST_EVENT
/* cpu_event for most cases, without a detour through the interpreter: the timer ran out, or only
 * the time that was granted. Uwol does this 117 times per frame. Nothing is written before it is
 * clear that no other deadline has passed. The rest is up to cpu_event, which starts over.
 *	r10 elapsed	r11 slice	r12 frame	r13 raster	r16 timer
 *	r7 pending	r9 time to grant	r14 PSW */
	.global	jit_event
jit_event:
	stsr	psw, r14
	ori	0x1000, r14, r10
	ldsr	r10, psw
	ld.w	LOW_CPU+CPU_SPAN[r0], r10
	ld.w	LOW_CPU[r0], r11
	sub	ERG_LEFT, r10
	ld.w	LOW_CPU+CPU_RASTER[r0], r13
	sub	r10, r11
	ld.w	LOW_CPU+28[r0], r12
	ble	jit_event_slow
	sub	r10, r13
	ld.b	LOW_RP_LATE[r0], r6
	ble	jit_event_slow
	mov	r11, r9
	cmp	r13, r9
	ble	1f
	mov	r13, r9
1:	cmp	0, r12
	ble	1f			/* over, and waits for the display */
	sub	r10, r12
	ble	jit_event_slow
	cmp	r12, r9
	ble	1f
	mov	r12, r9
1:	ld.b	LOW_CPU+CPU_FRAME_RESTART[r0], r8
	ld.b	LOW_IRQ_STEP[r0], r15
	or	r8, r6
	ld.b	LOW_CPU+17[r0], r7
	or	r15, r6
	ld.w	LOW_CPU+20[r0], r16
	ld.b	LOW_CPU+18[r0], r8
	bne	jit_event_slow
	cmp	0, r8
	be	2f
	sub	r10, r16
	bgt	1f
	ld.w	LOW_CPU+24[r0], r6
	ori	4, r7, r7
	add	r6, r16
	ble	jit_event_slow
1:	cmp	r16, r9
	ble	2f
	mov	r16, r9
2:	andi	PFLG_I, ERG_P, r0
	ld.b	LOW_CPU+16[r0], r8
	bne	3f
	not	r8, r8
	and	r7, r8
	andi	7, r8, r8
	be	3f
	/* The timer goes first. The stack must not wrap. */
	andi	4, r8, r0
	be	jit_event_slow
#if QUIET_TIMER
	cmp	4, r8
	be	jit_event_quiet
5:
#endif
	andi	0xFF, ERG_S, r6
	ld.w	LOW_MPRMAP+28[r0], r15
	cmp	3, r6
	blt	jit_event_slow
	cmp	0, r15
	mov	ERG_P, r17
	mov	r29, r6
	be	jit_event_slow
#if WORK_CHAIN
	st.h	r0, LOW_CHAINED[r0]
#endif
	JIT_FOLD_TO r17
	shr	8, r6
	andi	~PFLG_B, r17, r17
	st.b	r6, 0[ERG_S]
	st.b	r29, -1[ERG_S]
	st.b	r17, -2[ERG_S]
	add	-3, ERG_S
	ori	PFLG_I, ERG_P, ERG_P
	ld.h	CPUV_TIQ-0xE000[r15], r29
	mov	-8, ERG_LEFT
	br	4f
3:	mov	0, ERG_LEFT
4:	add	r9, ERG_LEFT
	st.b	r0, LOW_KICK[r0]
	st.h	r0, LOW_IDLE_LAST[r0]
	st.w	r11, LOW_CPU[r0]
	st.w	r13, LOW_CPU+CPU_RASTER[r0]
	st.w	r12, LOW_CPU+28[r0]
	st.w	r16, LOW_CPU+20[r0]
	st.b	r7, LOW_CPU+17[r0]
	st.w	r9, LOW_CPU+CPU_SPAN[r0]
	ldsr	r14, psw
	jr	_rt_jmpw
jit_event_slow:
#if WORK_CHAIN
	st.h	r0, LOW_CHAINED[r0]
#endif
	ldsr	r14, psw
	jr	jit_leave_slow
#if QUIET_TIMER
jit_event_quiet:
	QUIET	5b, r15, r6
	andi	~4 & 0xFF, r7, r7
	movea	-QUIET_CYCLES, r0, ERG_LEFT
	br	4b
#endif
#endif


#if FRAY_LOOPS
/* A loop that jit_loop does, see loops.c. Data: its start, number. */
	.global	_rt_loop
	.balign	4
_rt_loop:
	add	-4, sp
	st.w	lp, 0[sp]
	st.b	ERG_S, 0x08[ERG_CPU]
	st.b	ERG_A, 0x0A[ERG_CPU]
	st.b	ERG_X, 0x0C[ERG_CPU]
	st.b	ERG_Y, 0x0D[ERG_CPU]
	ld.h	0[lp], r6
	ld.h	2[lp], r7
	andi	0xFFFF, r6, r6
	jal	loop_c
	cmp	0, r10
	be	1f
	ld.h	0x04[ERG_CPU], r29
	ld.b	0x08[ERG_CPU], r11
	ld.b	0x0A[ERG_CPU], ERG_A
	ld.b	0x0C[ERG_CPU], ERG_X
	ld.b	0x0D[ERG_CPU], ERG_Y
	andi	0xFFFF, r29, r29
	andi	0xFF, r11, r11
	addi	0x2100, r11, ERG_S
	andi	0xFF, ERG_A, ERG_A
	andi	0xFF, ERG_X, ERG_X
	andi	0xFF, ERG_Y, ERG_Y
	andi	0xFF, r10, r23		/* N and Z */
	shr	8, r10
	andi	1, r10, r22		/* C */
	mov	0, r21			/* V */
	jal	_cpu_kick_check
	add	4, sp
	jr	_rt_dispatch
1:	jal	_cpu_kick_check
	ld.w	0[sp], lp
	add	12, lp
	add	4, sp
	jmp	[lp]
#endif

#if WORK_CHAIN
/* A block of code in work RAM starts here, see emit_same. Stores there are not checked, so it
 * has to compare its code. But if the last block was one of these as well, came straight here and stored nothing
 * where such code is (LOW_CHAINED), this one can only have changed if it did before that one compared
 * its own, and so on. So each block remembers the chain in which it compared its code last. Everything else
 * that runs in between, like an interrupt, the interpreter or code elsewhere, starts a new chain,
 * as it does not set LOW_CHAINED.
 * Data: PC, 0, that chain, distance to the block, then as for rt_same. _rt_work_new always compares. */
	.global	_rt_work, _rt_work_new, _rt_rts_work
	.balign	4
_rt_work:
	ld.h	LOW_CHAINED[r0], r11
	ld.w	LOW_CHAIN[r0], r10
	ld.w	4[lp], r12
	cmp	0, r11
	be	1f
	st.h	r0, LOW_CHAINED[r0]
	cmp	r10, r12
	bne	2f
	ld.w	8[lp], r11
	add	r11, lp
	jmp	[lp]
_rt_work_new:
	ld.w	LOW_CHAIN[r0], r10
	st.h	r0, LOW_CHAINED[r0]
1:	add	1, r10
	st.w	r10, LOW_CHAIN[r0]
2:	st.w	r10, 4[lp]
	addi	-4, lp, r7
	addi	12, lp, lp
	jr	rt_same_runs

/* RTS of a block that may go on with the chain, if it returns to work RAM */
	.balign	4
_rt_rts_work:
	addi	-0x21FE, ERG_S, r0
	bge	1f
	ld.b	2[ERG_S], r11
	addi	-0x22, r11, r11
	addi	-0x1D, r11, r0
	bnc	2f
	bne	1f
	ld.b	1[ERG_S], r11
	cmp	-1, r11			/* $3FFF + 1 is not */
	be	1f
2:	st.h	ERG_S, LOW_CHAINED[r0]	/* never 0 */
1:	jr	_rt_rts

#if WORK_BAIL
/* _rt_bail for a block in work RAM. If the event is not an interrupt, the block goes on right after it with nothing
 * done in between, so that is no new chain. jit_event clears LOW_CHAINED otherwise. */
	.global	_rt_bail_work
	.balign	4
_rt_bail_work:
	ld.h	2[lp], r10
	add	r10, ERG_LEFT
	ble	1f
	sub	r10, ERG_LEFT
	jr	_rt_bail
1:	mov	1, r10
	st.h	r10, LOW_CHAINED[r0]
	jr	_rt_interp
#endif

/* _rt_sty and _rt_st for a block of such a chain, where nobody knows the address before. */
	.global	_rt_work_st, _rt_work_sty
	.balign	4
_rt_work_sty:
	add	ERG_Y, r10
_rt_work_st:
	mov	r10, r6
	sar	13, r6
	shl	2, r6
	ld.w	LOW_JWR[r6], r11
	mov	r10, r12
	add	r11, r10
	cmp	1, r11
	be	1f
	st.b	r7, 0[r10]
	shr	13, r10
	cmp	LOW_CPURAM >> 13, r10
	be	2f
	jmp	[lp]
1:	mov	r12, r10		/* I/O or translated code, not work RAM */
	jr	_rt_st
2:	ld.w	LOW_CHAIN[r0], r10
	add	1, r10
	st.w	r10, LOW_CHAIN[r0]
	jmp	[lp]
#endif

/* A difference of two 16-bit table entries with split bytes, as in a multiply
 * with tables of squares: SEC / LDA (p),Y / SBC (p+4),Y / STA d / LDA (p+2),Y /
 * SBC (p+6),Y. r12 = host address of p, which is 3 past a multiple of 4, and
 * r7 = that of d. _rt_diffx is for TAX in place of the STA. Returns the low
 * byte in r10, zero-extended, and the high one in r6 with junk above it.
 * Clobbers what _rt_ld does.
 *
 * The bytes may be compared sign-extended: that keeps their order. */
	.global	_rt_diff, _rt_diffx
	.balign	1024
	.space	RT2_PAD
_rt_diffx:
	movea	LOW_JIT_VOID, r0, r7
_rt_diff:
	ld.b	0[r12], r14
	ld.w	1[r12], r6
	ld.w	5[r12], r8
	andi	0xFF, r14, r14
	mov	r6, r10
	mov	r6, r11
	mov	r8, r15
	shl	24, r10
	shr	24, r11
	shl	24, r15
	sar	16, r10
	sar	16, r15
	or	r14, r10	/* p */
	or	r11, r15	/* p+4 */
	shl	8, r6
	shl	8, r8
	sar	16, r6		/* p+2 */
	sar	16, r8		/* p+6 */
	add	ERG_Y, r10
	add	ERG_Y, r15
	add	ERG_Y, r6
	add	ERG_Y, r8
	/* All in one page? Then one lookup does. */
	mov	r10, r9
	mov	r10, r11
	xor	r15, r9
	xor	r6, r11
	mov	r10, r16
	or	r11, r9
	xor	r8, r16
	or	r16, r9
	shr	13, r9
	bne	2f
	mov	r10, r9
	sar	13, r9
	shl	2, r9
	ld.w	LOW_JRD[r9], r9
	add	r9, r10
	add	r9, r15
	add	r9, r6
	add	r9, r8
	andi	1, r9, r0	/* only I/O is odd */
	bne	3f
	ld.b	0[r10], r10
	ld.b	0[r15], r15
	sub	r15, r10
	setf	c, r11
	st.b	r10, 0[r7]	/* before the other loads, they may read it */
	ld.b	0[r6], r6
	ld.b	0[r8], r8
	andi	0xFF, r10, r10
	sub	r8, r6
	sub	r11, r6
	jmp	[lp]
3:	sub	r9, r10
	sub	r9, r15
	sub	r9, r6
	sub	r9, r8
	.balign	4
2:
	mov	r10, r9
	mov	r15, r11
	mov	r6, r16
	mov	r8, r17
	sar	13, r9
	shl	2, r9
	sar	13, r11
	shl	2, r11
	sar	13, r16
	shl	2, r16
	sar	13, r17
	shl	2, r17
	ld.w	LOW_JRD[r9], r9
	ld.w	LOW_JRD[r11], r11
	ld.w	LOW_JRD[r16], r16
	ld.w	LOW_JRD[r17], r17
	mov	r9, r18
	or	r11, r18
	or	r16, r18
	or	r17, r18
	andi	1, r18, r0	/* only I/O is odd */
	bne	1f
	add	r9, r10
	add	r11, r15
	ld.b	0[r10], r10
	ld.b	0[r15], r15
	add	r16, r6
	add	r17, r8
	sub	r15, r10
	setf	c, r11
	st.b	r10, 0[r7]	/* before the other loads, they may read it */
	ld.b	0[r6], r6
	ld.b	0[r8], r8
	andi	0xFF, r10, r10
	sub	r8, r6
	sub	r11, r6
	jmp	[lp]
1:	addi	-24, sp, sp
	st.w	lp, 0[sp]
	st.w	r6, 4[sp]
	st.w	r15, 8[sp]
	st.w	r8, 12[sp]
	st.w	r7, 16[sp]
	jal	_rt_ld
	st.w	r10, 20[sp]
	ld.w	8[sp], r10
	jal	_rt_ld
	ld.w	20[sp], r11
	sub	r10, r11
	setf	c, r12
	ld.w	16[sp], r7
	st.b	r11, 0[r7]
	st.w	r11, 8[sp]
	st.w	r12, 20[sp]
	ld.w	4[sp], r10
	jal	_rt_ld
	st.w	r10, 4[sp]
	ld.w	12[sp], r10
	jal	_rt_ld
	ld.w	4[sp], r6
	sub	r10, r6
	ld.w	20[sp], r11
	sub	r11, r6
	ld.w	8[sp], r10
	andi	0xFF, r10, r10
	ld.w	0[sp], lp
	addi	24, sp, sp
	jmp	[lp]

#if PCE_CD_MEMORY == 2
/* All of a subroutine that looks up a product in a table on the Arcade Card, if that is in 7up-B. See mul_at.
 * Data: upper byte of the address, cycles. The block does it if anything is unusual. */
	.global	_rt_card_mul
	.balign	4
_rt_card_mul:
	ld.w	LOW_AC_HALF[r0], r10
	movhi	hi(_arcade_ports), r0, r11
	movea	lo(_arcade_ports), r11, r11
	cmp	-1, r10
	bne	9f			/* half a word waits to be written */
	ld.h	36+8[r11], r10		/* control of port 3: count up the base, by the step */
	ld.h	36+6[r11], r12
	andi	0x7F, r10, r10
	addi	-0x11, r10, r0
	bne	9f
	cmp	1, r12
	bne	9f
	ld.h	2[lp], r9
	cmp	r9, ERG_LEFT
	ble	9f
	ld.h	0x2000[r0], r12
	ld.h	0[lp], r13
	andi	0xFFFF, r12, r12
	shl	16, r13
	shl	1, r12
	add	r13, r12
	mov	r12, r14
	shl	11, r14
	shr	24, r14
	shl	2, r14
	ld.w	LOW_AC_PAGES[r14], r14
	mov	r14, r10
	shr	29, r10
	cmp	1, r10
	bne	9f
	mov	r12, r10
	shl	19, r10
	shr	20, r10
	add	r10, r14
	mov	1, r10
	out.h	r10, 0x500[r0]
	out.h	r14, 0x504[r0]
	mov	2, r10
	out.h	r10, 0x500[r0]
	sub	r9, ERG_LEFT
	add	2, r12
	in.h	0x504[r0], r13
	st.w	r12, 36[r11]
	st.h	r13, 0x2002[r0]
	shr	8, r13
	andi	0xFF, r13, ERG_A
	mov	ERG_A, r23
	mov	0, r22
	mov	0, r21
	jr	_rt_rts
9:	add	12, lp
	jmp	[lp]
#endif
_jit_live2_end:
