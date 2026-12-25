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
	.align	8
	.global	_jit_cache, _jit_cache_end
_jit_cache:
	.space	JIT_CACHE_SIZE
_jit_cache_end:
	.section .text

/* Block table lookup. r29 = PC. Leaves the entry in r13, its address in
 * r11, and jumps to \none if the page has no table (r11 <= 2). */
	.macro	JIT_LOOKUP none
	mov	r29, r10
	sar	11, r10		/* loads ignore the low address bits */
	mov	r29, r12
	shl	1, r12
	ld.w	LOW_JTAB[r10], r11
	cmp	2, r11
	bnh	\none
	add	r12, r11
	ld.h	0[r11], r13
	.endm

/* Entry -> host address */
	.macro	JIT_ADDR
	shl	3, r13
	movhi	hi(_jit_cache), r13, r13
	movea	lo(_jit_cache), r13, r13
	.endm

/* Leave JIT mode: rebuild P and the clock shift. */
	.macro	JIT_FOLD
	or	r22, ERG_P
	andi	0x80, r21, r10
	shr	1, r10
	or	r10, ERG_P
	andi	0xFF, r23, r0
	setf	z, r10
	shl	1, r10
	or	r10, ERG_P
	andi	0x8080, r23, r10
	setf	nz, r10
	shl	7, r10
	or	r10, ERG_P
	mov	0, ERG_SHIFT
	.endm

/* ---- not live: C may be running ---- */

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
 * loop PC, cost. Only the iteration before the next event is left. */
	.global	_rt_idle_n
_rt_idle_n:
#if !DET
	ld.w	LOW_CPU+28[r0], r10	/* frame_left */
	cmp	0, r10
	ble	_rt_idle
#endif
	ld.h	4[lp], r10
	mov	ERG_LEFT, r11
	add	-1, r11
	cmp	r10, r11
	blt	1f
	div	r10, r11
	addi	1, r30, ERG_LEFT
1:	ld.h	2[lp], r29
	andi	0xFFFF, r29, r29
	jal	_cpu_kick_check
	jr	_rt_dispatch

/* Count or translate the block at r29. r11 = table entry address or <= 2,
 * r13 = entry. Returns its host address in r13, or 0. Preserves the guest
 * registers. */
jit_miss:
	cmp	2, r11
	bnh	1f
	cmp	-9, r13
	be	8f
	cmp	-7, r13
	ble	1f
	add	-1, r13
	st.h	r13, 0[r11]
8:	mov	0, r13
	jr	_cpu_kick_check
1:	cmp	0, r11
	be	8b
	add	-4, sp
	st.w	lp, 0[sp]
	mov	r29, r6
	jal	_jit_translate
	mov	r10, r13
	jal	_cpu_kick_check
	ld.w	0[sp], lp
	add	4, sp
	jmp	[lp]

	.global	_jit_live, _jit_live_end
_jit_live:

/* Continue at guest address r29. */
	.global	_rt_dispatch
_rt_dispatch:
	JIT_LOOKUP 1f
	cmp	0, r13
	ble	1f
	JIT_ADDR
	jmp	[r13]
1:	jal	jit_miss
	cmp	0, r13
	be	jit_leave
	jmp	[r13]

/* Unlinked exit to a block in the same bank: target PC. Once the target
 * exists, replace the JAL by a jump. */
	.global	_rt_exit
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
3:	mov	r13, r10
	sub	r19, r10
	st.h	r10, 2[r19]
	shr	16, r10
	andi	0x03FF, r10, r10
	ori	0xA800, r10, r10
	st.h	r10, 0[r19]
	/* Clear the two cache entries it may touch. */
	mov	r19, r10
	shr	3, r10
	andi	0x7F, r10, r10
	shl	20, r10
	movea	0x203, r10, r10
	ldsr	r10, chcw
	jmp	[r13]

/* An event falls inside the block: PC, cost. Step up to it. */
	.global	_rt_bail
_rt_bail:
	ld.h	2[lp], r10
	add	r10, ERG_LEFT
/* The interpreter handles this one: PC. */
	.global	_rt_interp
_rt_interp:
	ld.h	0[lp], r29
	andi	0xFFFF, r29, r29
jit_leave:
	JIT_FOLD
	cmp	0, ERG_LEFT
	bgt	1f
	jr	cpu_event
1:	jr	cpu_fetch

/* CLI: next PC. The I flag is already clear. */
	.global	_rt_cli
_rt_cli:
	ld.h	0[lp], r29
	andi	0xFFFF, r29, r29
	jal	_cpu_unmasked
	jr	_rt_dispatch

/* TAM: next PC, mask */
	.global	_rt_tam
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

/* Push r10 (16 bits), high byte first. */
	.global	_rt_push16
_rt_push16:
	mov	r10, r11
	shr	8, r11
	st.b	r11, 0[ERG_S]
	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S	/* $20FF wraps to $21FF */
	st.b	r10, 0[ERG_S]
	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S
	jmp	[lp]

	.global	_rt_rts
_rt_rts:
	addi	1, ERG_S, r10
	andi	0x21FF, r10, r10	/* $2200 wraps to $2100 */
	ori	0x100, r10, r10
	addi	1, r10, ERG_S
	andi	0x21FF, ERG_S, ERG_S
	ori	0x100, ERG_S, ERG_S
	ld.b	0[r10], r29
	ld.b	0[ERG_S], r11
	andi	0xFF, r29, r29
	shl	8, r11
	or	r11, r29
	add	1, r29
	andi	0xFFFF, r29, r29
	jr	_rt_dispatch

	.global	_rt_php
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

/* Load the byte at guest address r10, sign-extended to 32 bits (up to 255
 * past $7FFF is fine). Result in r10, sign-extended. Clobbers r11. */
	.global	_rt_ld
_rt_ld:
	mov	r10, r11
	sar	11, r11
	ld.w	LOW_JRD[r11], r11
	add	r11, r10
	cmp	1, r11
	be	_rt_ld_io
	ld.b	0[r10], r10
	jmp	[lp]
	.global	_rt_ld_io
_rt_ld_io:
	add	-1, r10
	andi	0x1FFF, r10, r10
	jr	_mem_r8_io

/* Store r7 at guest address r10, as above. Clobbers r10-r12. */
	.global	_rt_st
_rt_st:
	mov	r10, r11
	sar	11, r11
	ld.w	LOW_JWR[r11], r11
	mov	r10, r12
	add	r11, r10
	cmp	1, r11
	be	1f
	st.b	r7, 0[r10]
	jmp	[lp]
1:	andi	0xFFFF, r12, r6
	jr	_mem_w8

/* The same from a block that is itself in RAM: next PC, cycles to refund.
 * If the store hit translated code in any bank, this block may be stale. */
	.global	_rt_stx
_rt_stx:
	mov	r10, r11
	sar	11, r11
	ld.w	LOW_JWR[r11], r11
	mov	r10, r12
	add	r11, r10
	add	4, lp
	cmp	1, r11
	be	1f
	st.b	r7, 0[r10]
	jmp	[lp]
1:	addi	-8, sp, sp
	st.w	lp, 0[sp]
	movhi	hi(_jit_generation), r0, r1
	ld.w	lo(_jit_generation)[r1], r1
	st.w	r1, 4[sp]
	andi	0xFFFF, r12, r6
	jal	_mem_w8
	ld.w	0[sp], lp
	ld.w	4[sp], r12
	addi	8, sp, sp
	movhi	hi(_jit_generation), r0, r1
	ld.w	lo(_jit_generation)[r1], r1
	cmp	r1, r12
	bne	2f
	jmp	[lp]
2:	ld.h	-2[lp], r10
	add	r10, ERG_LEFT
	add	-4, lp
	jr	_rt_interp

/* JMP (r10), r10 sign-extended */
	.global	_rt_jmpi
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

/* ---- interpreter side ---- */

/* End of an instruction that jumped: also count and translate. */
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
