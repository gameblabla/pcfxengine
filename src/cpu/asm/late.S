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
	be	2f
1:	jr	_rt_interp
2:	jr	bail_timer
#endif
#endif

#if !DET
/* ST1 and ST2 while the VDC makes the CPU wait, see vdc_wait. r6 is the operand cursor. */
	.global	_cpuop_st1_wait, _cpuop_st2_wait
	.balign	4
_cpuop_st1_wait:
	ld.b	1[r6], r7
	mov	2, r6
	br	1f
	.balign	4
_cpuop_st2_wait:
	ld.b	1[r6], r7
	mov	3, r6
1:	add	1, ERG_PC
	add	-4, sp
	st.w	r6, 0[sp]
	jal	_vdc_io_w
	mov	ERG_LEFT, r6
	ld.w	0[sp], r7
	jal	_vdc_wait
	add	4, sp
	cmp	0, r10
	be	2f
	/* The CPU decided before it waited. */
	mov	ERG_LEFT, r11
	sub	r10, ERG_LEFT
	bgt	2f
	cmp	0, r11
	blt	2f
	ld.b	LOW_IRQ_STEP[r0], r10
	cmp	0, r10
	bne	2f
	mov	2, r10
	st.b	r10, LOW_IRQ_STEP[r0]
2:	jal	_cpu_kick_check
	jr	opcode_end
#endif
