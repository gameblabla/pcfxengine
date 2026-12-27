/* Rare cases of the assembly core, out of the way of the rest: when exactly the CPU decides about an interrupt. */
#include "low.h"
#include "regs.h"

	.section .text
	.balign	4
/* From cpu_event, interrupts still on, with an event due in the last 8 cycles. lp is still what the last instruction left there: the
 * start of its routine in ops.inc.S, or where its last call returned to. It is 0 after translated code. The CPU decides
 * about interrupts with the flags from before the instruction. If that ends with an access to the VDC or the VCE,
 * it does so before the cycle that this adds. */
	.global	_event_late
_event_late:
	/* Most events come from translated code or with interrupts off, so rule those out first. */
	movhi	hi(cpuops), r0, r10
	movea	lo(cpuops), r10, r10
	movhi	hi(cpuops_end), r0, r11
	movea	lo(cpuops_end), r11, r11
	cmp	r10, lp
	bl	9f
	cmp	r11, lp
	bnl	9f
	movhi	hi(cpuop_sei), r0, r10
	movea	lo(cpuop_sei), r10, r10
	ld.b	LOW_IRQ_STEP[r0], r11
	cmp	r10, lp
	bne	1f
	/* SEI: the flags from before it are in r15. */
	cmp	0, r11
	bne	9f
	andi	PFLG_I, r15, r0
	bne	9f
	mov	1, r10
	br	8f
1:	andi	PFLG_I, ERG_P, r0	/* no interrupt to put off */
	bne	9f
	cmp	0, r11
	bne	9f
	ld.b	14[ERG_CPU], r11	/* speed */
	mov	0, r12
	cmp	0, r11
	bne	1f
	mov	-5, r12
1:	cmp	r12, ERG_LEFT
	blt	9f
	/* Is it one of the routines, but not a block transfer or TST, which has one more cycle after its read? */
	.macro	LATE_RANGE from, to, target
	movhi	hi(\from), r0, r10
	movea	lo(\from), r10, r10
	movhi	hi(\to), r0, r11
	movea	lo(\to), r11, r11
	cmp	r10, lp
	bl	1f
	cmp	r11, lp
	bl	\target
1:
	.endm
	LATE_RANGE cpuop_tai_blk, cpuop_tam_im, 9f
	LATE_RANGE cpuop_tdd_blk, cpuop_tma_im, 9f
	LATE_RANGE cpuop_tst_imzp, cpuop_tsx, 9f
	/* Is there a JAL before lp, and where to? */
	ld.h	-4[lp], r10
	ld.h	-2[lp], r11
	andi	0xFC00, r10, r12
	ori	0xAC00, r0, r13
	cmp	r13, r12
	bne	9f
	shl	22, r10
	andi	0xFFFF, r11, r11
	sar	6, r10
	or	r11, r10
	add	lp, r10
	add	-4, r10
	movhi	hi(_vdc_io_w), r0, r11
	movea	lo(_vdc_io_w), r11, r11
	cmp	r11, r10
	be	7f			/* ST0 to ST2 */
	movhi	hi(_mem_w8), r0, r11
	movea	lo(_mem_w8), r11, r11
	cmp	r11, r10
	be	3f
	movhi	hi(_mem_r8), r0, r11
	movea	lo(_mem_r8), r11, r11
	cmp	r11, r10
	bne	9f
3:	mov	ERG_ADR, r10
	shr	13, r10
	ld.b	LOW_MPRVAL[r10], r10
	cmp	-1, r10
	bne	9f
	andi	0x1800, ERG_ADR, r0
	bne	9f
7:	mov	2, r10
8:	st.b	r10, LOW_IRQ_STEP[r0]
9:	jr	event_go

/* From event_irq: LOW_IRQ_STEP is r12 = 1 to 3. */
	.global	_event_stepped
_event_stepped:
	cmp	1, r12
	bne	3f
	jr	event_mask		/* it ran */
3:	andi	PFLG_I, ERG_P, r0
	bne	1f
	ld.h	0x10[ERG_CPU], r11
	not	r11, r10
	shr	8, r11
	cmp	2, r12
	be	2f
	/* The write to $1402 had not taken effect when a request came. */
	ld.b	LOW_OLD_MASK[r0], r12
	not	r12, r12
	and	r11, r12
	andi	7, r12, r12
	be	2f
	mov	r12, r10
	jr	event_take
2:	and	r11, r10
	andi	7, r10, r0
	be	1f
	jr	event_step
1:	jr	event_grant

/* From cpu_event: the timer ran out. Returns its period in r12, clobbers r11. Only the first time after a start is
 * always exact, see TIMER_EXACT. */
	.global	_event_timer
_event_timer:
	ld.w	24[ERG_CPU], r12
	addi	-TIMER_EXACT, r12, r0
	bge	1f
	mov	1, r11
	st.b	r11, 18[ERG_CPU]
1:	jr	event_timer_go

#if !DET
/* From cpu_event, interrupts off: what is due is a transfer of the VDC, not a raster interrupt. r10 = elapsed cycles */
	.global	_event_due, _event_near
_event_due:
	add	-4, sp
	st.w	r10, 0[sp]
	mov	r10, r6
	jal	_vdc_dma_event
	ld.w	0[sp], r10
	add	4, sp
	movhi	hi(_g_cpu), r0, ERG_CPU
	movea	lo(_g_cpu), ERG_CPU, ERG_CPU
	jr	event_frame
/* The display warned the guest of the next split, but all that is near is a transfer. Look again after it. */
_event_near:
	ld.b	LOW_DUE[r0], r12
	cmp	0, r12
	be	1f
	mov	1, r12
	st.b	r12, LOW_RP_LATE[r0]
1:	jr	event_pace
#endif

#if JIT
/* From translated code: there is no last instruction for _event_late to look at. */
	.global	_event_jit
_event_jit:
	mov	r0, lp
	jr	cpu_event

#if !DET
/* From _rt_bail: the frame of the guest ends inside the block. The VBlank comes on time as well if the guest is, which has
 * to wait for the display then and loses nothing, or if it has only now asked for the interrupt. r11 = timer_enabled */
	.global	_bail_frame
_bail_frame:
	ld.w	LOW_CPU+28[r0], r13
	ld.b	LOW_CPU+CPU_VBLANK_LATCHED[r0], r15
	cmp	0, r13
	ble	2f
	cmp	0, r15
	be	1f
	ld.b	LOW_BLANK_WAS[r0], r15
	andi	1, r15, r0
	bne	1f
	ld.b	LOW_HOLD[r0], r15
	cmp	0, r15
	be	2f
1:	jr	_rt_interp
2:	jr	bail_timer
#endif
#endif

#if !DET
/* The CPU waits for the VRAM: accesses of the interpreter to the data port of the VDC. Each may have to wait until the VDC has done the
 * one before (vdc_wait in vdcline.c). Usually that was long ago, which the countdown tells. Translated code goes to vdc.S directly
 * and never waits, nor do block transfers. r20 is the countdown, and _kick_ranges has this part. */
	.global	_vdc_wait_live, _vdc_wait_live_end, _vdc_w_wait, _vdc_io_r_wait
	.balign	4
_vdc_wait_live:
/* A read of the status that finds something, r10 = flags. _status_take: with interrupts off, r13 = PSW from before */
	.global	_status_some, _status_take
_status_some:
	stsr	psw, r13
	ori	0x1000, r13, r12
	ldsr	r12, psw
	ld.b	LOW_VDC[r0], r10
_status_take:
	st.b	r0, LOW_VDC[r0]
	ld.b	LOW_CPU+0x11[r0], r12
	andi	0x7F, r10, r10		/* bit 7 is for vdc_status_late */
	andi	~2, r12, r12		/* IRQ_IRQ1 */
	st.b	r12, LOW_CPU+0x11[r0]
	ldsr	r13, psw
	ld.b	LOW_SYNC[r0], r11
	cmp	0, r11
	bne	1f
2:	jmp	[lp]
1:	andi	3, r10, r0
	be	2b
	/* From now on the VDC can say so again. */
	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r10, 4[sp]
	mov	r20, r6
	mov	lp, r7			/* for jit_late_sites */
	jal	_vdc_contact_read
	cmp	0, r10
	blt	1f
	sub	r10, r20
	jal	_cpu_kick_check
	br	2f
1:	jal	_cpu_force_event
2:	ld.w	4[sp], r10
	ld.w	0[sp], lp
	add	8, sp
	jmp	[lp]
	.balign	4
/* From _vdc_io_w: r7 = byte, Z for the low one */
_vdc_w_wait:
	ld.b	LOW_VDC+1[r0], r10	/* register */
	be	5f
	cmp	2, r10
	bh	4f
	ld.w	LOW_VRAM_REQ[r0], r11
	ld.w	LOW_VRAM_MAX[r0], r12
	sub	r20, r11
	cmp	r12, r11
	bnh	3f
1:	cmp	0, r10
	be	4f
	st.b	r10, LOW_VRAM_KIND[r0]
	st.w	r20, LOW_VRAM_REQ[r0]
	cmp	0, r12
	blt	2f
4:	jr	_vdc_w_hi
2:	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r7, 4[sp]
	jal	vram_request
	ld.w	4[sp], r7
	ld.w	0[sp], lp
	add	8, sp
	br	4b
3:	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r7, 4[sp]
	jal	vram_wait
	ld.w	4[sp], r7
	ld.w	0[sp], lp
	add	8, sp
	ld.b	LOW_VDC+1[r0], r10
	ld.w	LOW_VRAM_MAX[r0], r12
	br	1b
/* The low byte */
5:	cmp	2, r10
	bh	7f
	ld.w	LOW_VRAM_REQ[r0], r11
	ld.w	LOW_VRAM_MAX[r0], r12
	sub	r20, r11
	cmp	r12, r11
	bnh	8f
6:	jr	_vdc_w_lo
7:	addi	-9, r10, r0
	bne	6b
	/* MWR: the next frame takes it, unless that has begun. */
	ld.w	LOW_CPU+32[r0], r11	/* span */
	ld.w	LOW_CPU+28[r0], r12	/* frame_left */
	sub	r20, r11
	cmp	r12, r11
	ble	6b
	ld.b	LOW_VDC+4+18[r0], r11
	ori	0x100, r11, r11
	andi	0x1FF, r11, r11
	movhi	hi(_mwr_late), r0, r12
	st.h	r11, lo(_mwr_late)[r12]
	br	6b
8:	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r7, 4[sp]
	jal	vram_wait
	ld.w	4[sp], r7
	ld.w	0[sp], lp
	add	8, sp
	br	6b

/* Reads through g_iormap */
	.balign	4
_vdc_io_r_wait:
	andi	3, r6, r12
	cmp	2, r12
	bl	3f
	ld.b	LOW_VDC+1[r0], r10
	cmp	2, r10
	bne	2f
	ld.w	LOW_VRAM_REQ[r0], r11
	ld.w	LOW_VRAM_MAX[r0], r12
	sub	r20, r11
	cmp	r12, r11
	bnh	4f
1:	andi	1, r6, r0
	be	2f
	mov	3, r10			/* it asks for the next word */
	st.b	r10, LOW_VRAM_KIND[r0]
	st.w	r20, LOW_VRAM_REQ[r0]
	cmp	0, r12
	blt	5f
2:	jr	_vdc_io_r
3:	cmp	0, r12
	bne	2b
	/* The status: bit 6 while the VDC is still at it */
	ld.w	LOW_VRAM_REQ[r0], r11
	ld.w	LOW_VRAM_MAX[r0], r12
	sub	r20, r11
	cmp	r12, r11
	bh	2b
	add	-8, sp
	st.w	lp, 0[sp]
	jal	_vdc_io_r
	st.w	r10, 4[sp]
	mov	r20, r6
	mov	ERG_PC, r7
	jal	_vdc_busy
	ld.w	4[sp], r6
	or	r6, r10
	jal	_cpu_kick_check
	br	6f
4:	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r6, 4[sp]
	jal	vram_wait
	ld.w	4[sp], r6
	ld.w	0[sp], lp
	add	8, sp
	ld.w	LOW_VRAM_MAX[r0], r12
	br	1b
5:	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r6, 4[sp]
	jal	vram_request
	ld.w	4[sp], r6
	ld.w	0[sp], lp
	add	8, sp
	br	2b
6:	ld.w	0[sp], lp
	add	8, sp
	jmp	[lp]
_vdc_wait_live_end:

/* With the return address of the access at 0[sp]: only for routines of the interpreter that are no block transfers */
vram_wait:
	add	-4, sp
	st.w	lp, 0[sp]
	ld.w	4[sp], lp
	movhi	hi(cpuops), r0, r10
	movea	lo(cpuops), r10, r10
	movhi	hi(cpuops_end), r0, r11
	movea	lo(cpuops_end), r11, r11
	cmp	r10, lp
	bl	9f
	cmp	r11, lp
	bnl	9f
	LATE_RANGE cpuop_tai_blk, cpuop_tam_im, 9f
	LATE_RANGE cpuop_tdd_blk, cpuop_tma_im, 9f
	mov	r20, r6
	mov	ERG_PC, r7
	jal	_vdc_wait
	mov	r20, r11
	cmp	0, r10
	be	8f
	/* The CPU decides about an interrupt before it waits. */
	sub	r10, r20
	bgt	8f
	cmp	0, r11
	blt	8f
	andi	PFLG_I, ERG_P, r0
	bne	8f
	ld.b	LOW_IRQ_STEP[r0], r10
	cmp	0, r10
	bne	8f
	mov	2, r10
	st.b	r10, LOW_IRQ_STEP[r0]
8:	jal	_cpu_kick_check
9:	ld.w	0[sp], lp
	add	4, sp
	jmp	[lp]

vram_request:
	add	-4, sp
	st.w	lp, 0[sp]
	mov	r20, r6
	mov	ERG_PC, r7
	jal	_vdc_request
	jal	_cpu_kick_check
	ld.w	0[sp], lp
	add	4, sp
	jmp	[lp]
#endif

/* The low byte of MARR alone changes the address of the next word, but the VDC keeps the one that it has read already. The 7up only
 * takes both bytes, and reads at once. So this waits until the guest has taken that word: bit 15 of
 * MARR, which a PC Engine has no memory for, sends the read to _vdc_marr_new. The high byte usually
 * follows and clears it. Block transfers from the port do not look at it. */
	.global	_vdc_marr_low
_vdc_marr_low:	/* from _vdc_w_lo: clobbers r1, r7, r10 */
	ld.h	LOW_VDC+4+2[r0], r7
	ld.h	LOW_VDC+2[r0], r1	/* step */
	shl	17, r7
	shr	17, r7
	movhi	1, r0, r10
	add	r7, r1
	addi	-0x8000, r10, r10
	cmp	r10, r1
	bge	1f			/* the step would clear the bit */
	or	r10, r7
	st.h	r7, LOW_MARR_NEW[r0]
1:	st.h	r7, LOW_VDC+4+2[r0]
	jmp	[lp]

/* After a read of the high byte: r11 = MARR, with the step added. Clobbers r1 and r11. */
	.global	_vdc_marr_new
_vdc_marr_new:
	ld.h	LOW_VDC+2[r0], r1
	sub	r1, r11
	ld.h	LOW_MARR_NEW[r0], r1
	cmp	r1, r11
	bne	1f			/* the guest set bit 15 */
	st.h	r0, LOW_MARR_NEW[r0]
	shl	17, r11
	shr	17, r11
	mov	1, r1
	st.b	r1, LOW_VDC+1[r0]	/* first, for the 7up handler */
	out.h	r1, 0x400[r0]
	out.h	r11, 0x404[r0]
	mov	2, r1
	st.b	r1, LOW_VDC+1[r0]
	out.h	r1, 0x400[r0]
	ld.h	LOW_VDC+2[r0], r1
	add	r1, r11
	st.h	r11, LOW_VDC+4+2[r0]
1:	jmp	[lp]

/* The same from _vdc_copy, which goes on with the write */
	.global	_vdc_copy_marr
_vdc_copy_marr:
	mov	lp, r10
	jal	_vdc_marr_new
	mov	r10, lp
	jr	_vdc_w_pair

/* void vdc_reset(void); */
	.global	_vdc_reset
_vdc_reset:
	movea	LOW_VDC, r0, r10
	st.h	r0, 0[r10]
	mov	1, r11
	st.h	r11, 2[r10]
	mov	-16, r11
1:	st.w	r0, 4[r10]
	add	4, r10
	add	1, r11
	bne	1b
	out.h	r0, 0x400[r0]
#if DET
	jmp	[lp]
#else
	jr	_vdc_line_reset
#endif
