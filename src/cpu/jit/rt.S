/* Runtime for translated code, included by core.S. See jit.c.
 *
 * Registers in translated code ("JIT mode"):
 *	r26 A, r25 X, r24 Y (zero-extended), r28 S as $21xx
 *	r27 P without N, V, Z and C. D and T are clear.
 *	r23 N/Z source: Z if the low byte is 0, N if bit 7 or 15 is set
 *	r22 carry, 0 or 1
 *	r21 overflow in bit 7
 *	r20 countdown, as in the interpreter
 * The rest is scratch. r29 only holds the guest PC on the way out.
 *
 * Helpers called with JAL find their arguments in the halfwords after it. */

#include "jit.h"

	.section .bss
	.balign	1024	/* its place in the instruction cache, see RT_PAD */
	.space	384
	.global	_jit_cache, _jit_cache_end
_jit_cache:
	.space	JIT_CACHE_SIZE
_jit_cache_end:
	.section .text

/* Block table lookup. r29 = PC. Leaves the entry in r13, its address in
 * r11, and jumps to \none if the page has no table (r11 <= 2). */
	.macro	JIT_LOOKUP none
	mov	r29, r10
	sar	13, r10
	shl	2, r10
	ld.w	LOW_JTAB[r10], r11
	cmp	2, r11
	bnh	\none
	JIT_CHUNK r29
	add	r29, r11
	add	r29, r11
	ld.h	0[r11], r13
	.endm

/* Entry -> host address */
	.macro	JIT_ADDR
	shl	JIT_SHIFT, r13
	movhi	hi(_jit_cache), r13, r13
	movea	lo(_jit_cache), r13, r13
	.endm

/* Leave JIT mode: rebuild P and the clock shift. */
	.macro	JIT_FOLD
	JIT_FOLD_TO ERG_P
	mov	0, ERG_SHIFT
	.endm

/* ---- not live: C may be running ---- */

/* For _rt_lines: a copy of the countdown is only good where interrupts leave it alone. */
lines_c:
	add	-4, sp
	st.w	lp, 0[sp]
	mov	ERG_LEFT, r6
	jal	_jit_lines
	ld.w	0[sp], lp
	add	4, sp
	movhi	0x8000, r0, r11
	cmp	r11, r10
	be	1f
	mov	r10, ERG_LEFT
1:	jmp	[lp]

#if FRAY_LOOPS
/* The same for _rt_loop */
	.global	loop_c
loop_c:
	add	-4, sp
	st.w	lp, 0[sp]
	st.w	ERG_LEFT, LOW_BIOS_LEFT[r0]
	jal	_jit_loop
	ld.w	0[sp], lp
	add	4, sp
	cmp	0, r10
	be	1f
	ld.w	LOW_BIOS_LEFT[r0], ERG_LEFT
1:	jmp	[lp]
#endif

/* Wait loop taken in translated code: branch PC, loop PC. */
	.global	_rt_idle
_rt_idle:
	ld.h	0[lp], r7
	ld.h	2[lp], r29
	andi	0xFFFF, r7, r7
	andi	0xFFFF, r29, r29
	mov	ERG_LEFT, r6
	mov	ERG_P, r8
	jal	_idle_skip
	mov	r10, ERG_LEFT
	jal	_cpu_kick_check
	jr	_rt_dispatch

/* The same for a loop known to cost a fixed number of cycles: branch PC,
 * loop PC, cost. The test mode (DET) stops one iteration before the next
 * event, to take it at the exact instruction. Otherwise it is taken after
 * the iteration it falls in. */
	.global	_rt_idle_n, _rt_idle_c
_rt_idle_n:
#if !DET
	st.h	lp, LOW_IDLED[r0]	/* anything but 0 */
	ld.w	LOW_CPU+28[r0], r10	/* frame_left */
	cmp	0, r10
	ble	_rt_idle
#endif
	ld.h	4[lp], r10
	mov	ERG_LEFT, r11
	add	-1, r11
	div	r10, r11
	cmp	0, ERG_LEFT
	ble	rt_idle_done
	addi	1, r30, ERG_LEFT
#if !DET
	sub	r10, ERG_LEFT
#endif
rt_idle_done:
	ld.h	2[lp], r29
	andi	0xFFFF, r29, r29
#if !DET
	cmp	0, ERG_LEFT
	ble	jit_leave		/* the event covers what _cpu_kick_check looks for */
	jal	_cpu_kick_check
	jr	jit_leave
#else
	jal	_cpu_kick_check
	jr	_rt_dispatch
#endif

/* A loop with a 16-bit counter: branch PC, loop PC, cost, counter. */
_rt_idle_c:
#if !DET
	st.h	lp, LOW_IDLED[r0]
	ld.w	LOW_CPU+28[r0], r10	/* frame_left */
	cmp	0, r10
	ble	_rt_idle
#endif
	ld.h	4[lp], r10
	mov	ERG_LEFT, r11
	add	-1, r11
	div	r10, r11
	cmp	0, ERG_LEFT
	ble	rt_idle_done
	ld.h	6[lp], r12
	ld.b	0[r12], r13
#if !DET
	add	1, r11
#endif
	andi	0xFF, r13, r13
	add	r11, r13
	addi	-0x100, r13, r0
	bge	2f
	st.b	r13, 0[r12]
	addi	1, r30, ERG_LEFT
#if !DET
	sub	r10, ERG_LEFT
#endif
	br	rt_idle_done
2:	add	-4, sp			/* it carries */
	st.w	lp, 0[sp]
	mov	ERG_LEFT, r6
	mov	r10, r7
	ld.h	6[lp], r8
	mov	1, r9
	jal	_idle_count
	mov	r10, ERG_LEFT
	ld.w	0[sp], lp
	add	4, sp
	br	rt_idle_done

/* Second half of _rt_idle_call: ask jit_idle_call and go on after the data. */
idle_call_try:
	add	-4, sp
	st.w	lp, 0[sp]
	mov	ERG_P, r19
	JIT_FOLD
	mov	ERG_P, r8
	mov	r19, ERG_P
	mov	r8, r21			/* gets the overflow bit back */
	shl	1, r21
	st.b	r8, 0x0B[ERG_CPU]
	st.b	ERG_S, 0x08[ERG_CPU]
	st.b	ERG_A, 0x0A[ERG_CPU]
	st.b	ERG_X, 0x0C[ERG_CPU]
	st.b	ERG_Y, 0x0D[ERG_CPU]
	mov	ERG_LEFT, r6
	mov	lp, r7
	jal	_jit_idle_call
	mov	r10, ERG_LEFT
	jal	_cpu_kick_check
	ld.w	0[sp], lp
	add	4, sp
	add	6, lp
	jmp	[lp]

/* Count or translate the block at r29. r11 = table entry address or <= 2,
 * r13 = entry. Returns its host address in r13, or 0. Preserves the guest
 * registers. */
jit_miss:
#if WORK_CHAIN
	st.h	r0, LOW_CHAINED[r0]
#endif
	cmp	2, r11
	bnh	1f
	cmp	-9, r13
	be	8f
	bgt	3f
	addi	JIT_VISITS+8, r13, r0
	ble	1f
	add	-1, r13
	br	4f
3:	cmp	0, r13
	bne	1f
#if JIT_SPARSE
	movhi	hi(_jit_no_chunk), r0, r10
	movea	lo(_jit_no_chunk), r10, r10
	mov	r11, r12
	sub	r10, r12
	shr	JIT_CHUNK_BITS + 1, r12
	be	1f			/* shared, translate makes one */
#endif
	mov	-10, r13
4:	st.h	r13, 0[r11]
8:	mov	0, r13
	jr	_cpu_kick_check
#if PCE_CD_MEMORY == 2
5:	ld.b	LOW_PORTS[r0], r10
	cmp	0, r10
	be	8b
	add	-4, sp
	st.w	lp, 0[sp]
	mov	r29, r6
	jal	_jit_blocked
	ld.w	0[sp], lp
	add	4, sp
	br	8b
1:	cmp	0, r11
	be	5b
#else
1:	cmp	0, r11
	be	8b
#endif
	add	-4, sp
	st.w	lp, 0[sp]
	mov	r29, r6
	jal	_jit_translate
	mov	r10, r13
	jal	_cpu_kick_check
	ld.w	0[sp], lp
	add	4, sp
	jmp	[lp]

/* Slow path of _rt_tam1 (I/O bank or Arcade Card ports), kept out of _jit_live. */
	.balign	4
rt_tam_slow:
	ld.h	2[lp], r11
	andi	7, r11, r11
	addi	-4, sp, sp
	st.w	lp, 0[sp]
	mov	r11, r6
	mov	ERG_A, r7
	jal	_mem_setmpr
	ld.w	0[sp], lp
	add	4, sp
	ld.h	4[lp], r10
	add	r10, ERG_LEFT
	ld.h	0[lp], r29
	andi	0xFFFF, r29, r29
	jr	_rt_dispatch

/* ---- What nearly every block needs. It is in one piece and right before
 * _vdc_hot in the instruction cache (RT_PAD), so none of it evicts the rest. */
	.balign	1024
	.space	RT_PAD
	.global	_jit_live, _jit_live_end
_jit_live:

/* Store r7 likewise. Clobbers r6 and r9-r12.
 *
 * A byte in a bank that also has translated code is only stored here if it is
 * data, see mem_w8. */
	.global	_rt_stiy, _rt_stind, _rt_st, _rt_sty, _rt_stx
_rt_stind:
	ld.b	1[r12], r10
	ld.b	0[r12], r11
	shl	8, r10
	andi	0xFF, r11, r11
	or	r11, r10
	br	_rt_st
	.balign	4
_rt_stiy:
	ld.b	1[r12], r10
	ld.b	0[r12], r11
	shl	8, r10
	andi	0xFF, r11, r11
	or	r11, r10
_rt_sty:
	add	ERG_Y, r10
_rt_st:
	mov	0, r9
rt_store:
	mov	r10, r6
	sar	13, r6
	shl	2, r6
	mov	r10, r12
	ld.w	LOW_JWR[r6], r11
	add	r11, r10
	cmp	1, r11
	be	1f
	st.b	r7, 0[r10]
	jmp	[lp]
	.balign	4
/* Loads need their address 3 clocks before they start, and conditional branches the flags 2, so the
 * host address is loaded in between. */
	.macro	STORE_PROTECTED slow
	ld.w	LOW_JCODE[r6], r11
	sar	5, r10
	shl	2, r10
	add	r11, r10
	cmp	0, r11
	ld.w	LOW_JRD[r6], r6
	be	\slow			/* I/O */
	ld.w	0[r10], r11
	shr	r12, r11		/* by the lower 5 */
	add	r12, r6
	andi	1, r11, r0
	bne	\slow
	st.b	r7, 0[r6]
	jmp	[lp]
	.endm
1:
#if PCE_CD_MEMORY
	mov	r12, r10
	STORE_PROTECTED 7f
7:
#endif
	jr	rt_store_slow

/* The same from a block that is itself in RAM: next PC, cycles to refund, return
 * address less 1 if this is in a subroutine that became part of the block, or 0.
 * If the store hit translated code in any bank, this block may be stale. */
	.balign	4
_rt_stx:
	mov	r10, r6
	sar	13, r6
	shl	2, r6
	add	6, lp
	mov	r10, r12
	ld.w	LOW_JWR[r6], r11
	cmp	1, r11
	mov	1, r9
	be	1f
	add	r10, r11
	st.b	r7, 0[r11]
	jmp	[lp]
1:
#if PCE_CD_MEMORY
	STORE_PROTECTED 7f
7:
#endif
	jr	rt_store_slow

	.balign	4
rts_wrap:			/* $2200 wraps to $2100 */
	bne	2f
	ld.b	1[ERG_S], r29
	br	3f
2:	ld.b	1-0x100[ERG_S], r29
3:	ld.b	2-0x100[ERG_S], r11
	addi	2-0x100, ERG_S, ERG_S
	br	1f

	.global	_rt_rts
	.balign	4
_rt_rts:
	addi	-0x21FE, ERG_S, r0
	ld.b	1[ERG_S], r29		/* the loads keep the flags */
	ld.b	2[ERG_S], r11
	bge	rts_wrap
	add	2, ERG_S
1:	andi	0xFF, r29, r29
	shl	8, r11
	or	r11, r29
	add	1, r29
/* Continue at guest address r29. The first entry takes it sign-extended. */
	.global	_rt_dispatch, _rt_jmpw
_rt_jmpw:
	andi	0xFFFF, r29, r29
_rt_dispatch:
#if JIT_SPARSE
	JIT_LOOKUP dispatch_miss
	cmp	0, r13
	ble	dispatch_miss
	JIT_ADDR
	jmp	[r13]
#else
	/* JIT_LOOKUP and JIT_ADDR with the stalls filled */
	mov	r29, r10
	sar	13, r10
	shl	2, r10
	mov	r29, r12
	shl	1, r12
	ld.w	LOW_JTAB[r10], r11
	add	r11, r12
	cmp	2, r11
	movhi	hi(_jit_cache), r0, r10
	bnh	dispatch_miss
	ld.h	0[r12], r13
	cmp	0, r13
	mov	r12, r11		/* for jit_miss */
	movea	lo(_jit_cache), r10, r10
	ble	dispatch_miss
	shl	JIT_SHIFT, r13
	add	r10, r13
	jmp	[r13]
#endif
/* Push r10 (16 bits), high byte first. */
	.global	_rt_push16
	.balign	4
_rt_push16:
	mov	r10, r11
	shr	8, r11
	andi	0xFE, ERG_S, r0
	st.b	r11, 0[ERG_S]
	be	1f
	st.b	r10, -1[ERG_S]
	add	-2, ERG_S
	jmp	[lp]
1:	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S	/* $20FF wraps to $21FF */
	st.b	r10, 0[ERG_S]
	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S
	jmp	[lp]

/* Pull a byte into r10, zero-extended, with the host Z flag. */
	.global	_rt_pull
	.balign	4
_rt_pull:
	add	1, ERG_S
	andi	0x21FF, ERG_S, ERG_S
	ori	0x100, ERG_S, ERG_S
	ld.b	0[ERG_S], r10
	andi	0xFF, r10, r10
	jmp	[lp]

/* ---- the rest ---- */

	.balign	4
dispatch_miss:
	jal	jit_miss
	cmp	0, r13
	be	jit_leave
	jmp	[r13]

/* Second half of _rt_st and _rt_stx (r9 = 1) for I/O and translated code */
	.balign	4
rt_store_slow:
	andi	0xFFFF, r12, r6
	andi	0xFF, r7, r7		/* may have junk above */
	cmp	0, r9
	bne	1f
	jr	_mem_w8
1:	addi	-8, sp, sp
	st.w	lp, 0[sp]
	movhi	hi(_jit_generation), r0, r1
	ld.w	lo(_jit_generation)[r1], r1
	st.w	r1, 4[sp]
	jal	_mem_w8
	ld.w	0[sp], lp
	ld.w	4[sp], r12
	addi	8, sp, sp
	movhi	hi(_jit_generation), r0, r1
	ld.w	lo(_jit_generation)[r1], r1
	cmp	r1, r12
	bne	2f
	jmp	[lp]
2:	ld.h	-4[lp], r10
	add	r10, ERG_LEFT
	add	-6, lp
	mov	lp, r19
	ld.h	4[lp], r10
	cmp	0, r10
	be	3f
	jal	_rt_push16	/* the call did not */
	mov	r19, lp
3:	jr	_rt_interp



/* A loop with calls in it is about to repeat. It may still only wait for
 * something. Data: loop PC, iterations until the next try, their number the
 * last time. */
	.global	_rt_idle_call
_rt_idle_call:
	ld.h	2[lp], r10
	add	-1, r10
	st.h	r10, 2[lp]
	ble	1f
	add	6, lp
	jmp	[lp]
1:	jr	idle_call_try

/* Unlinked exit to a block in the same bank or the fixed one: target PC. Once the target
 * exists, replace the JAL by a jump. */
	.global	_rt_exit
	.balign	4
_rt_exit:
	ld.h	0[lp], r29
	addi	-4, lp, r19
	andi	0xFFFF, r29, r29
	JIT_LOOKUP 1f
	cmp	0, r13
	ble	1f
	JIT_ADDR
	br	3f
1:	movhi	hi(_jit_generation), r0, r1
	ld.w	lo(_jit_generation)[r1], r1
	addi	-8, sp, sp
	st.w	r19, 0[sp]
	st.w	r1, 4[sp]
	jal	jit_miss
	ld.w	0[sp], r19
	ld.w	4[sp], r12
	addi	8, sp, sp
	cmp	0, r13
	be	jit_leave
	movhi	hi(_jit_generation), r0, r1
	ld.w	lo(_jit_generation)[r1], r1
	cmp	r1, r12
	be	3f
	jmp	[r13]		/* flushed: the exit is gone */
3:
#if JIT_SPARSE
	/* If the target is dropped before this exit, see make_room, write the jump down. That is
	 * so unless both are in the same part, or the target is further on from cache_pos around
	 * the ring. */
	movhi	hi(_jit_cache), r0, r10
	movea	lo(_jit_cache), r10, r10
	mov	r13, r11
	sub	r10, r11
	mov	r19, r12
	sub	r10, r12
	xor	r11, r12
	shr	JIT_PART, r12
	be	4f
	movhi	hi(_cache_pos), r0, r10
	ld.w	lo(_cache_pos)[r10], r10
	mov	r13, r11
	sub	r10, r11
	mov	r19, r12
	sub	r10, r12
	cmp	r11, r12
	bl	4f
	movhi	hi(_old_link_count), r0, r10
	ld.w	lo(_old_link_count)[r10], r11
	addi	-JIT_LINKS, r11, r0
	bge	5f
	mov	r11, r12
	shl	2, r12
	add	1, r11
	st.w	r11, lo(_old_link_count)[r10]
	st.w	r19, LOW_OLD_LINKS[r12]
	br	4f
5:	jmp	[r13]
4:
#endif
	mov	r13, r10
	sub	r19, r10
	st.h	r10, 2[r19]
	shr	16, r10
	andi	0x03FF, r10, r10
	ori	0xA800, r10, r10
	st.h	r10, 0[r19]
	ori	0x8003, r0, r10		/* see clear_icache */
	ldsr	r10, chcw
	jmp	[r13]
	.space	10		/* what follows keeps its place in the cache */

/* An event falls inside the block: PC, cost. The block follows right after,
 * starting with a 4-byte ADDI and maybe a load before it tests the flags. Let the block finish
 * first, up to MAXCYC cycles late. Raster interrupts have to be on time, so step
 * up to those, and to everything in the test mode. The timer is on time
 * if its period is long: the turbo-tests count cycles with it. With a short one Uwol
 * would lose a fifth of its speed. */
	.global	_rt_bail
	.balign	4
_rt_bail:
	ld.h	2[lp], r10
	add	r10, ERG_LEFT
#if !DET
	cmp	0, ERG_LEFT
	ble	_rt_interp
	ld.w	LOW_CPU+CPU_SPAN[r0], r12
	ld.w	LOW_CPU+CPU_RASTER[r0], r13
	sub	ERG_LEFT, r12		/* elapsed */
	sub	r12, r13		/* left to the raster interrupt */
	cmp	r10, r13
	ble	_rt_interp
	ld.w	LOW_CPU+28[r0], r13
	ld.b	LOW_CPU+18[r0], r11
	sub	r12, r13		/* left to the end of the frame */
	cmp	r10, r13
	ble	bail_frame_far
	.global	bail_timer
bail_timer:
	cmp	1, r11
	ble	1f
	ld.w	LOW_CPU+20[r0], r13
	sub	r12, r13		/* left to the timer */
	cmp	r10, r13
	ble	_rt_interp
1:	sub	r10, ERG_LEFT
	add	8, lp
	cmp	0, r10			/* pass the test this time */
	jmp	[lp]
bail_frame_far:
	jr	_bail_frame
#endif
/* The interpreter handles this one: PC. */
	.global	_rt_interp
_rt_interp:
	ld.h	0[lp], r29
	andi	0xFFFF, r29, r29
jit_leave:
#if !DET && !NO_FAST_EVENT
	cmp	0, ERG_LEFT
	bgt	jit_leave_slow
	jr	jit_event
	.global	jit_leave_slow
jit_leave_slow:
#endif
	andi	0xFF, ERG_A, ERG_A	/* blocks leave junk in there if nobody needs A */
	JIT_FOLD
	cmp	0, ERG_LEFT
	bgt	1f
	jr	_event_jit
1:	jr	cpu_fetch

/* CLI: next PC. The I flag is already clear. */
	.global	_rt_cli
	.balign	4
_rt_cli:
	ld.h	0[lp], r29
	andi	0xFFFF, r29, r29
	jal	_cpu_unmasked_step
	jr	_rt_dispatch

/* TAM of one page from 2 to 7, not the one it is in: next PC, page as in
 * LOW_JRD (-4..3), cycles to refund if it maps I/O and the block ends */
	.global	_rt_tam1
	.balign	4
_rt_tam1:
	ld.h	2[lp], r12
	addi	-0xFF, ERG_A, r0
	mov	ERG_A, r13
	be	rt_tam_slow_j		/* I/O */
	andi	7, r12, r15
	ld.b	LOW_MPRVAL[r15], r10
#if PCE_CD_MEMORY == 2
	ld.b	LOW_PORTS[r0], r11
#endif
	andi	0xFF, r10, r10
	cmp	ERG_A, r10
	mov	r12, r16
	mov	r12, r17
	be	4f
#if PCE_CD_MEMORY == 2
	cmp	0, r11
	bne	rt_tam_slow_j		/* not all tables may be used now */
#endif
	shl	2, r13
	movhi	hi(_g_hwmap), r13, r10
	movhi	hi(_g_hw_write), r13, r11
	movhi	hi(_bank_protected), ERG_A, r14
	ld.w	lo(_g_hwmap)[r10], r10
	ld.w	lo(_g_hw_write)[r11], r11
	ld.b	lo(_bank_protected)[r14], r14
#if PCE_CD_MEMORY == 2
	cmp	0, r10
	be	rt_tam_slow_j		/* ports of the Arcade Card */
#endif
	shl	13, r16			/* page base */
	st.b	ERG_A, LOW_MPRVAL[r15]
	shl	2, r17			/* index for LOW_JRD */
	shl	2, r15			/* and for page 0-7 */
	cmp	0, r14
	st.w	r10, LOW_MPRMAP[r15]
	st.w	r11, LOW_MPRWRITE[r15]
	be	1f
	st.w	r0, LOW_MPRWRITE[r15]
#if PCE_CD_MEMORY
	/* Only CD RAM is ever protected: code_map + (bank - 0x68 - page) * 1 KiB */
	mov	ERG_A, r14
	sub	r12, r14
	shl	10, r14
	movhi	hi(_code_map-0x68*0x400), r14, r14
	movea	lo(_code_map-0x68*0x400), r14, r14
	cmp	-4, r12
	st.w	r14, LOW_JCODE[r17]
	movea	-0x2000, r14, r11
	bne	3f
	st.w	r11, LOW_JCODE+16[r0]
3:
#endif
	mov	1, r11
	br	2f
1:	sub	r16, r11
2:	sub	r16, r10
	cmp	-4, r12
	st.w	r10, LOW_JRD[r17]
	st.w	r11, LOW_JWR[r17]
	bne	2f
	/* Page 4 is also reached by indexing past $7FFF. */
	cmp	1, r11
	movhi	0xFFFF, r10, r10
	st.w	r10, LOW_JRD+16[r0]
	be	1f
	movhi	0xFFFF, r11, r11
1:	st.w	r11, LOW_JWR+16[r0]
2:	/* Block table */
	addi	-0xF7, ERG_A, r0
	mov	0, r17
	mov	r15, r16
	bge	3f
	shr	2, r16
	shl	1, r13
	or	r16, r13
	mov	2, r17
#if JIT_SPARSE
	shl	JIT_SPARSE_SHIFT, r16
#else
	shl	14, r16
#endif
	ld.b	LOW_JIT_IDX[r13], r13
	andi	0xFF, r13, r13
#if JIT_SPARSE
	movhi	hi(_jit_sparse), r0, r14
	movea	lo(_jit_sparse), r14, r14
	be	3f
	add	-1, r13
	shl	JIT_SPARSE_SHIFT, r13
#else
	movhi	hi(_jit_tables), r0, r14
	movea	lo(_jit_tables), r14, r14
	be	3f
	add	-1, r13
	shl	14, r13
#endif
	add	r14, r13
	sub	r16, r13
	mov	r13, r17
3:	st.w	r17, LOW_JTAB[r15]
4:	add	6, lp
	jmp	[lp]
rt_tam_slow_j:
	jr	rt_tam_slow
	.space	32		/* keep _rt_tam.._jit_live_end at their original cache slots */

/* TAM: next PC, mask */
	.global	_rt_tam
	.balign	4
_rt_tam:
	addi	-8, sp, sp
	ld.h	0[lp], r29
	ld.h	2[lp], r10
	andi	0xFFFF, r29, r29
	mov	0, r11
1:	shr	1, r10
	bnc	2f
	st.w	r10, 0[sp]
	st.w	r11, 4[sp]
	mov	r11, r6
	mov	ERG_A, r7
	jal	_mem_setmpr
	ld.w	0[sp], r10
	ld.w	4[sp], r11
2:	add	1, r11
	cmp	0, r10
	bne	1b
	addi	8, sp, sp
	jr	_rt_dispatch

/* RTI and PLP (next PC) continue in interpreter registers. */
	.global	_rt_rti, _rt_plp
	.balign	4
#if NO_FAST_EVENT
_rt_rti:
#endif
rti_slow:
	addi	1, ERG_S, r10
	andi	0x21FF, r10, r10
	ori	0x100, r10, r10
	ld.b	0[r10], ERG_P
	addi	1, r10, r11
	andi	0x21FF, r11, r11
	ori	0x100, r11, r11
	ld.b	0[r11], r29
	addi	1, r11, ERG_S
	andi	0x21FF, ERG_S, ERG_S
	ori	0x100, ERG_S, ERG_S
	ld.b	0[ERG_S], r11
	andi	0xFF, r29, r29
	shl	8, r11
	or	r11, r29
	andi	0xFFFF, r29, r29
	andi	0xFF, ERG_P, ERG_P
	mov	0, ERG_SHIFT
	st.b	ERG_S, 0x08[ERG_CPU]
	jal	_cpu_unmasked
	br	2f
	.balign	4
_rt_plp:
	ld.h	0[lp], r29
	addi	1, ERG_S, ERG_S
	andi	0x21FF, ERG_S, ERG_S
	ori	0x100, ERG_S, ERG_S
	ld.b	0[ERG_S], ERG_P
	andi	0xFFFF, r29, r29
	andi	0xFF, ERG_P, ERG_P
	mov	0, ERG_SHIFT
	st.b	ERG_S, 0x08[ERG_CPU]
	jal	_cpu_unmasked_step
2:	cmp	0, ERG_LEFT
	ble	1f
	jr	jit_jump
1:	jr	cpu_event

	.global	_rt_php
	.balign	4
_rt_php:
	mov	ERG_P, r19
	JIT_FOLD
	ori	PFLG_B, ERG_P, r10
	mov	r19, ERG_P
	/* The overflow bit went with the clock shift. Get it back. */
	mov	r10, r21
	shl	1, r21
	st.b	r10, 0[ERG_S]
	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S
	jmp	[lp]

/* _rt_ldiy, _rt_ldind, _rt_ldy and _rt_ld are in vdc.S. */

/* RTI fills the place that _rt_diff had, so that what follows stays where it is, see rt2.S. */
	.balign	4
rti_place:
#if !NO_FAST_EVENT
	.balign	4
_rt_rti:
	/* Straight back to translated code if the stack does not wrap, D and T are clear and no event is due */
	andi	0xFF, ERG_S, r10
	addi	-0xFC, r10, r0
	ld.b	1[ERG_S], r11
	ld.h	LOW_CPU+0x10[r0], r12
	bgt	9f
	andi	PFLG_D|PFLG_T, r11, r0
	ld.b	LOW_KICK[r0], r15
	ld.b	2[ERG_S], r29
	bne	9f
	not	r12, r13
	shr	8, r12
	and	r13, r12
	andi	7, r12, r12
	or	r15, r12
	ld.b	3[ERG_S], r14
	bne	9f
	cmp	0, ERG_LEFT
	mov	r11, r21
	ble	9f
	andi	PFLG_C, r11, r22
	andi	0xFF, r29, r29
	shl	8, r14
	or	r14, r29
	add	3, ERG_S
	shl	1, r21
	andi	PFLG_Z, r11, r23
	xori	PFLG_Z, r23, r23
	andi	PFLG_N, r11, r10
	shl	8, r10
	or	r10, r23
	andi	PFLG_I|PFLG_B, r11, ERG_P
	jr	_rt_jmpw
9:	jr	rti_slow
#endif
	.space	260 - (. - rti_place)

/* JMP (r10), r10 sign-extended */
	.global	_rt_jmpi
	.balign	4
_rt_jmpi:
	mov	r10, r9
	jal	_rt_ld
	andi	0xFF, r10, r29
	addi	1, r9, r10
	jal	_rt_ld
	andi	0xFF, r10, r10
	shl	8, r10
	or	r10, r29
	jr	_rt_dispatch

#if PCE_CD_MEMORY
/* The decompressor of Valis, see lz_at in jit.c. It calls five subroutines for
 * every byte. This runs whole steps of it as long as they end before the next
 * event, with the cycles they take, and leaves everything else to the
 * translated code: the last byte, stores that hit translated code, and other
 * places to write to than VRAM. Data: guest address of the main loop. The
 * block's own header follows, which is skipped.
 *
 * _rt_lz is for the main loop, _rt_lz_copy for the one that repeats earlier
 * output.
 *	r6 window, less its guest address	r7 its code map or 0, as LOW_JCODE
 *	r8 host address of the byte that waits for its pair, r17 its value
 *	r16 not 0 if there is one		r15 VRAM address
 *	r9 read and r12 write position in the window at $4000-$4FFF
 *	r14 source	r13 bytes left		r18 the byte	r30 it is a literal
 *	r19 bit 0: wrote something, bit 1: entered at _rt_lz_copy */
#define LZ_VRAM		0x2444
#define LZ_COUNT	0x2AD6
#define LZ_BITS		0x2AD7
#define LZ_HALF		0x2AD8
#define LZ_BUSY		0x2272
#define LZ_WRITER	0x20D6
#define LZ_COPY		0x35	/* from the main loop to the other */

	/* May the window be written at r12? */
	.macro	LZ_CHECK no
	cmp	0, r7
	be	99f
	mov	r12, r10
	sar	3, r10
	add	r7, r10
	ld.b	0[r10], r10
	andi	7, r12, r11
	shr	r11, r10
	andi	1, r10, r0
	bne	\no
99:
	.endm
	/* Advance the source. */
	.macro	LZ_NEXT
	add	1, r14
	andi	0xFF, r14, r0
	bne	99f
	add	-4, ERG_LEFT
99:
	.endm

	.global	_rt_lz, _rt_lz_copy
	.balign	4
_rt_lz_copy:
	mov	2, r19
	br	1f
_rt_lz:
	mov	0, r19
1:	andi	PFLG_I, ERG_P, r0	/* the CLI would take effect */
	bne	lz_not
	ld.h	0[lp], r8
	ld.h	LZ_WRITER[r0], r10
	addi	0xB9, r8, r8
	cmp	r8, r10
	bne	lz_not
	ld.w	LOW_JRD+8[r0], r6
	ld.w	LOW_JWR+8[r0], r10
	andi	1, r6, r0
	bne	lz_not
	mov	0, r7
	cmp	r6, r10
	be	1f
	ld.w	LOW_JCODE+8[r0], r7
	cmp	0, r7
	be	lz_not
1:	add	-1, r8
	mov	r8, r10
	sar	13, r10
	shl	2, r10
	ld.w	LOW_JCODE[r10], r1
	cmp	0, r1
	be	lz_not
	mov	r8, r11
	sar	3, r11
	add	r11, r1
	ld.b	0[r1], r1
	andi	7, r8, r11
	shr	r11, r1
	andi	1, r1, r0
	bne	lz_not
	ld.w	LOW_JRD[r10], r10
	add	r10, r8
	movea	0x4000, r0, r11
	ld.h	0x209A[r0], r12
	andi	0xF000, r12, r10
	cmp	r11, r10
	bne	lz_not
	ld.h	0x20D8[r0], r9
	ld.h	0x20D4[r0], r13
	andi	0xFFFF, r13, r13
	ld.h	0x20D0[r0], r14
	ld.h	LZ_VRAM[r0], r15
	ld.b	LZ_HALF[r0], r16
	ld.b	0[r8], r17
	andi	0xFF, r17, r17
	cmp	0, r19
	be	lz_token
	andi	0xF000, r9, r10
	cmp	r11, r10
	be	lz_copy
lz_not:	add	12, lp
	jmp	[lp]

lz_token:
	cmp	1, r13
	bnh	lz_token_end
	addi	-340, ERG_LEFT, r0	/* the most that a literal takes */
	ble	lz_token_end
	LZ_CHECK lz_token_end
	andi	0x1FFF, r14, r10
	addi	-0x1FFD, r10, r0
	bge	lz_token_end
	mov	r14, r10
	sar	13, r10
	shl	2, r10
	ld.w	LOW_JRD[r10], r11
	andi	1, r11, r0
	bne	lz_token_end
	add	r14, r11
	ld.b	LZ_BITS[r0], r1
	ld.b	LZ_COUNT[r0], r10
	add	1, r10
	andi	7, r10, r10
	st.b	r10, LZ_COUNT[r0]
	bne	1f
	ld.b	0[r11], r1
	add	1, r11
	addi	-35, ERG_LEFT, ERG_LEFT
	LZ_NEXT
1:	andi	0xFF, r1, r1
	shr	1, r1
	st.b	r1, LZ_BITS[r0]
	bnc	1f
	ld.b	0[r11], r18
	addi	-151, ERG_LEFT, ERG_LEFT
	LZ_NEXT
	mov	1, r30
	br	lz_put
1:	ld.b	0[r11], r9
	ld.b	1[r11], ERG_X
	andi	0xFF, r9, r9
	andi	0xFF, ERG_X, ERG_X
	addi	-125, ERG_LEFT, ERG_LEFT
	LZ_NEXT
	LZ_NEXT
	andi	0xF0, ERG_X, r10
	shl	4, r10
	or	r10, r9
	movea	0x4000, r9, r9
	andi	0x0F, ERG_X, ERG_Y
	add	3, ERG_Y
	mov	ERG_Y, ERG_A
	andi	8, ERG_X, r22
	shr	3, r22
	andi	2, r19, r19

lz_copy:
	cmp	1, r13
	bnh	lz_copy_end
	addi	-275, ERG_LEFT, r0	/* the most that a byte takes */
	ble	lz_copy_end
	LZ_CHECK lz_copy_end
	mov	r6, r10
	add	r9, r10
	ld.b	0[r10], r18
	addi	-111, ERG_LEFT, ERG_LEFT
	mov	0, r30
	add	1, r9
	andi	0xFF, r9, r0
	bne	lz_put
	add	-16, ERG_LEFT
	andi	0xFFF, r9, r9
	movea	0x4000, r9, r9

lz_put:	/* the byte in r18 */
	andi	0xFF, r18, r18
	mov	1, r10
	st.b	r10, LZ_BUSY[r0]
	cmp	0, r16
	bne	1f
	mov	r18, r17
	st.b	r17, 0[r8]
	mov	-1, r16
	addi	-59, ERG_LEFT, ERG_LEFT
	br	2f
1:	st.b	r0, LOW_VDC+1[r0]	/* first, for the 7up handler */
	out.h	r0, 0x400[r0]
	st.h	r15, LOW_VDC+4[r0]
	out.h	r15, 0x404[r0]
	mov	2, r10
	st.b	r10, LOW_VDC+1[r0]
	out.h	r10, 0x400[r0]
	mov	r18, r10
	shl	8, r10
	or	r17, r10
	st.h	r10, LOW_VDC+8[r0]
	out.h	r10, 0x404[r0]
	ld.h	LOW_VDC+2[r0], r10
	add	r15, r10
	st.h	r10, LOW_VDC+4[r0]
	mov	0, r16
	addi	-125, ERG_LEFT, ERG_LEFT
	add	1, r15
	andi	0xFF, r15, r0
	bne	2f
	add	-5, ERG_LEFT
2:	andi	0xFF, r13, r0
	bne	1f
	add	-4, ERG_LEFT
1:	add	-1, r13
	mov	r6, r10
	add	r12, r10
	st.b	r18, 0[r10]
	mov	r18, ERG_A
	add	1, r12
	andi	0xFF, r12, r0
	bne	1f
	add	-12, ERG_LEFT
	andi	0xFFF, r12, r12
	movea	0x4000, r12, r12
	mov	r12, ERG_A
	shr	8, ERG_A
1:	ori	1, r19, r19
	cmp	0, r30
	bne	1f
	add	-1, ERG_Y
	andi	0xFF, ERG_Y, ERG_Y
	bne	lz_copy
	add	-2, ERG_LEFT
	mov	0, r23
	jr	lz_token
1:	andi	0xFF, r12, r23
	bne	1f
	mov	ERG_A, r23
1:	jr	lz_token

lz_token_end:
	mov	0, r11
	br	1f
lz_copy_end:
	mov	ERG_Y, r23
	mov	2, r11
1:	st.h	r12, 0x209A[r0]
	st.h	r9, 0x20D8[r0]
	st.h	r13, 0x20D4[r0]
	st.h	r14, 0x20D0[r0]
	st.h	r15, LZ_VRAM[r0]
	st.b	r16, LZ_HALF[r0]
	andi	1, r19, r0
	be	1f
	mov	r13, ERG_X
	shr	8, ERG_X
	or	r13, ERG_X
	andi	0xFF, ERG_X, ERG_X
	mov	1, r22
1:	andi	2, r19, r19
	cmp	r11, r19
	be	lz_not
	ld.h	0[lp], r29
	cmp	0, r11
	be	1f
	addi	LZ_COPY, r29, r29
1:	jr	_rt_jmpw

/* Loops that jit.c recognizes by their instructions, see kernel_at. Like _rt_lz,
 * these do whole iterations that end before the next event and leave the rest
 * to the block, whose header follows the data.
 */
	.global	_rt_mask, _rt_words
kernel_not:
	add	12, lp
	jmp	[lp]

/* Two of LDA (p),Y / AND (q),Y / STA (d),Y / INY, then DEX / BNE. Data: p, q,
 * d, cost. */
	.balign	4
_rt_mask:
	ld.b	0[lp], r6
	ld.b	1[lp], r7
	ld.b	2[lp], r8
	andi	0xFF, r6, r6
	andi	0xFF, r7, r7
	andi	0xFF, r8, r8
	ld.h	0x2000[r6], r6
	ld.h	0x2000[r7], r7
	ld.h	0x2000[r8], r8
	mov	r6, r10
	or	r8, r10
	or	ERG_Y, r10
	andi	1, r10, r0
	bne	kernel_not
	andi	0x1FFF, r6, r10
	andi	0x1FFF, r7, r11
	andi	0x1FFF, r8, r12
	movea	0x1F00, r0, r13
	cmp	r13, r10
	bgt	kernel_not
	cmp	r13, r11
	bgt	kernel_not
	cmp	r13, r12
	bgt	kernel_not
	mov	r6, r10
	mov	r7, r11
	mov	r8, r12
	sar	13, r10
	shl	2, r10
	sar	13, r11
	shl	2, r11
	sar	13, r12
	shl	2, r12
	ld.w	LOW_JRD[r10], r10
	ld.w	LOW_JRD[r11], r11
	ld.w	LOW_JWR[r12], r12
	mov	r10, r13
	or	r11, r13
	or	r12, r13
	andi	1, r13, r0		/* I/O or translated code */
	bne	kernel_not
	add	r10, r6
	add	r11, r7
	add	r12, r8
	mov	r8, r10
	shr	13, r10
	cmp	1, r10			/* might change the pointers */
	be	kernel_not
	add	ERG_Y, r6
	add	ERG_Y, r7
	add	ERG_Y, r8
	ld.b	3[lp], r9
	mov	ERG_X, r12
	andi	1, r7, r0
	bne	3f
1:	cmp	1, ERG_X
	be	2f
	cmp	r9, ERG_LEFT
	ble	2f
	ld.h	0[r6], r10
	ld.h	0[r7], r11
	sub	r9, ERG_LEFT
	and	r11, r10
	st.h	r10, 0[r8]
	add	2, r6
	add	2, r7
	add	2, r8
	add	-1, ERG_X
	andi	0xFF, ERG_X, ERG_X
	add	2, ERG_Y
	andi	0xFF, ERG_Y, ERG_Y
	bne	1b
2:	cmp	r12, ERG_X
	be	kernel_not
	mov	r10, ERG_A
	shr	8, ERG_A
	andi	0xFF, ERG_A, ERG_A
	mov	ERG_X, r23
	br	kernel_not
3:	/* The second pointer is odd. */
	addi	1, r7, r10
	cmp	r8, r10			/* reads the byte just stored */
	be	kernel_not
1:	cmp	1, ERG_X
	be	2b
	cmp	r9, ERG_LEFT
	ble	2b
	ld.b	0[r7], r11
	ld.b	1[r7], r13
	ld.h	0[r6], r10
	andi	0xFF, r11, r11
	shl	8, r13
	or	r13, r11
	sub	r9, ERG_LEFT
	and	r11, r10
	st.h	r10, 0[r8]
	add	2, r6
	add	2, r7
	add	2, r8
	add	-1, ERG_X
	andi	0xFF, ERG_X, ERG_X
	add	2, ERG_Y
	andi	0xFF, ERG_Y, ERG_Y
	bne	1b
	br	2b

/* Raster interrupt handler, see jit_lines. Data: its number, 0. */
	.global	_rt_lines
	.balign	4
_rt_lines:
	add	-4, sp
	st.w	lp, 0[sp]
	st.b	ERG_S, 0x08[ERG_CPU]
	st.b	ERG_A, 0x0A[ERG_CPU]
	st.b	ERG_X, 0x0C[ERG_CPU]
	st.b	ERG_Y, 0x0D[ERG_CPU]
	ld.h	0[lp], r7
	jal	lines_c
	movhi	0x8000, r0, r11
	cmp	r11, r10
	be	1f
	add	4, sp
	jr	_rt_rti			/* the handler restores all registers */
1:	jal	_cpu_kick_check
	ld.w	0[sp], lp
	add	4, sp
	jr	kernel_not

#if PCE_CD_MEMORY
/* A block of code in work RAM starts here. Is the code still the same? See emit_same. */
	.global	_rt_same
	.balign	4
_rt_same:
	addi	-4, lp, r7
	add	4, lp
	.global	rt_same_runs
rt_same_runs:
1:	ld.h	0[lp], r9
	ld.h	2[lp], r12
	add	4, lp
	cmp	0, r9
	be	9f
	cmp	0, r12
	blt	3f
	/* Two words at a time, and both from one side first: these are in different pages of
	 * the DRAM, and going from one to the other takes extra clocks. */
	add	-2, r12
	blt	4f
2:	ld.w	0[r9], r10
	ld.w	4[r9], r13
	ld.w	0[lp], r11
	ld.w	4[lp], r14
	cmp	r10, r11
	bne	8f
	cmp	r13, r14
	bne	8f
	add	8, r9
	add	8, lp
	add	-2, r12
	bge	2b
4:	cmp	-2, r12			/* one left? */
	be	1b
	ld.w	0[r9], r10
	ld.w	0[lp], r11
	add	4, lp
	cmp	r10, r11
	be	1b
	br	8f
3:	ld.w	0[r9], r10
	ld.w	4[lp], r12
	ld.w	0[lp], r11
	and	r12, r10
	add	8, lp
	cmp	r10, r11
	be	1b
8:	ld.h	4[r7], r29
	andi	0xFFFF, r29, r29
	mov	r29, r6
	jal	_jit_changed
	jal	_cpu_kick_check
	jr	jit_leave
9:	add	8, lp			/* skip the call to rt_bail */
	jmp	[lp]
#endif

/* Copy words to VRAM, setting the address each time. See words_at. Data: p, d,
 * cost. The last word before Y wraps is left to the block. */
	.balign	4
words_not:
	jr	kernel_not
_rt_words:
	andi	PFLG_I, ERG_P, r0	/* the CLI would take effect */
	bne	words_not
	ld.b	0[lp], r6
	ld.b	1[lp], r7
	andi	0xFF, r6, r6
	andi	0xFF, r7, r7
	ld.h	0x2000[r6], r6
	andi	1, ERG_Y, r0
	bne	words_not
	andi	0x1FFF, r6, r10
	addi	-0x1F00, r10, r0
	bgt	words_not
	mov	r6, r10
	sar	13, r10
	shl	2, r10
	ld.w	LOW_JRD[r10], r11
	andi	1, r11, r0
	bne	words_not
	add	r11, r6
	add	ERG_Y, r6
	ld.h	0x2000[r7], r15
	ld.h	2[lp], r9
	mov	0, r12
	mov	2, r14
1:	addi	-0xFE, ERG_Y, r0
	be	2f
	cmp	r9, ERG_LEFT
	ble	2f
	ld.b	0[r6], r10
	ld.b	1[r6], r11
	sub	r9, ERG_LEFT
	andi	0xFF, r10, r10
	shl	8, r11
	or	r10, r11
	st.b	r0, LOW_VDC+1[r0]	/* first, for the 7up handler */
	out.h	r0, 0x400[r0]
	out.h	r15, 0x404[r0]
	st.b	r14, LOW_VDC+1[r0]
	out.h	r14, 0x400[r0]
	out.h	r11, 0x404[r0]
	add	2, r6
	add	2, ERG_Y
	mov	1, r12
	add	1, r15
	andi	0xFF, r15, r0
	bne	1b
	add	-4, ERG_LEFT
	br	1b
2:	cmp	0, r12
	be	words_not
	st.h	r15, 0x2000[r7]
	st.h	r11, LOW_VDC+8[r0]
	ld.h	LOW_VDC+2[r0], r10
	add	r15, r10
	add	-1, r10			/* the last address plus the step */
	st.h	r10, LOW_VDC+4[r0]
	shr	8, r11
	andi	0xFF, r11, ERG_A
	mov	ERG_Y, r23
	mov	1, r22
	jr	kernel_not
#endif

/* ---- interpreter side ---- */

/* End of an instruction that jumped: also count and translate. */
	.balign	4
jit_jump:
	JIT_LOOKUP 3f
	cmp	0, r13
	bgt	jit_enter
	br	1f
3:	cmp	0, r11
	be	2f		/* nothing may be translated here */
1:	andi	PFLG_D|PFLG_T, ERG_P, r0
	bne	2f
	jal	jit_miss
	cmp	0, r13
	bne	jit_enter_at
2:	jr	cpu_fetch
jit_make:
	mov	0, r13
	add	-8, r13
	br	1b
	.balign	4
jit_enter:
	JIT_ADDR
jit_enter_at:
	andi	PFLG_D|PFLG_T, ERG_P, r0
	bne	2b
	andi	PFLG_C, ERG_P, r22
	mov	ERG_P, r21
	shl	1, r21
	andi	PFLG_Z, ERG_P, r23
	xori	PFLG_Z, r23, r23
	andi	PFLG_N, ERG_P, r10
	shl	8, r10
	or	r10, r23
	andi	PFLG_I|PFLG_B, ERG_P, ERG_P
	jmp	[r13]
_jit_live_end:
