#include "low.h"
#include "cdmem.h"
#include "../jit/jit.h"
#define REG_BOUNDS_CHECKING 0

#define CPUV_RESET 0xFFFE
#define CPUV_NMI 0xFFFC
#define CPUV_TIQ 0xFFFA
#define CPUV_IRQ1 0xFFF8
#define CPUV_IRQ2 0xFFF6
#define CPUV_BRK CPUV_IRQ2

#define PFLG_C 0x01
#define PFLG_Z 0x02
#define PFLG_I 0x04
#define PFLG_D 0x08
#define PFLG_B 0x10
#define PFLG_T 0x20
#define PFLG_V 0x40
#define PFLG_N 0x80

#define ZP_BASE 0x2000

#define CPU_SPAN	32
#define CPU_FRAME_READY	36
#define CPU_FRAME_RESTART	37
#define CPU_VBLANK_LATCHED	38
/* Guest frame: 1365 master clocks x 263 lines / 3 */
#define FRAME_CYCLES	119665
#define CPU_FRAMES	40
#define CPU_RASTER	44
#ifndef DET
#define DET 0
#endif

	/* r29 = PC */
	/* r28 = S */
	/* r27 = P */
	/* r26 = A */
	/* r25 = X */
	/* r24 = Y */
	/* r23 = param */
	/* r22 = adr */
	/* r21 = cycle shift (0 fast, 2 slow) */
	/* r20 = remaining slice budget, published on return */
	/* r5 = g_cpu */

#define ESTK_TMPADR	0
#define ESTK_TMPACC	4
#define ESTK_TSTNN	8

#define ESTK_BLKSRC	12
#define ESTK_BLKDST	16
#define ESTK_BLKLEN	20

#define ESTK_TSAVE_A	24

#define ERG_PC		r29
#define ERG_S		r28
#define ERG_P		r27
#define ERG_A		r26
#define ERG_X		r25
#define ERG_Y		r24
#define ERG_PARAM	r23
#define ERG_ADR		r22
#define ERG_SHIFT	r21
#define ERG_LEFT	r20
#define ERG_CPU		r5

	.section .text
	.balign	16
	.global	_g_cpu
	.set	_g_cpu, LOW_CPU	/* struct CpuState, initialized by cpucore_init */

	.global	_regbounds_failed
_regbounds_failed:
	mov	lp, r1
1:
	jal	_dbgbreak
	jr	1b

	.global	_cpucore_init
	.global	_cpu_run
	.global	_cpu_run_once
	.global	_cpu_push
	.global	_cpu_pop

_cpucore_init:
#if JIT
	add	-4, sp
	st.w	lp, 0[sp]
	jal	_jit_init
	ld.w	0[sp], lp
	add	4, sp
#endif
	mov	1, r10
	st.b	r10, LOW_CPU+CPU_FRAME_READY[r0]
	st.w	r0, LOW_CPU+CPU_FRAMES[r0]
	jmp	[lp]

/* s32 cpu_run(s32 cycles) */
_cpu_run:
	addi	-84, sp, sp
	st.w	r20, 40[sp]
	st.w	lp, 44[sp]
	st.w	r29, 48[sp]
	st.w	r28, 52[sp]
	st.w	r27, 56[sp]
	st.w	r26, 60[sp]
	st.w	r25, 64[sp]
	st.w	r24, 68[sp]
	st.w	r23, 72[sp]
	st.w	r22, 76[sp]
	st.w	r21, 80[sp]

	/* load registers from state */
	movhi	hi(_g_cpu), r0, r1
	movea	lo(_g_cpu), r1, ERG_CPU
	ld.w	0x04[ERG_CPU], ERG_PC
	ld.h	0x08[ERG_CPU], ERG_S
	ld.b	0x0B[ERG_CPU], ERG_P
	ld.b	0x0A[ERG_CPU], ERG_A
	ld.b	0x0C[ERG_CPU], ERG_X
	ld.b	0x0D[ERG_CPU], ERG_Y
	ld.b	14[ERG_CPU], ERG_SHIFT
	xori	1, ERG_SHIFT, ERG_SHIFT
	shl	1, ERG_SHIFT

	andi	0xFF, ERG_P, ERG_P
	andi	0xFF, ERG_A, ERG_A
	andi	0xFF, ERG_X, ERG_X
	andi	0xFF, ERG_Y, ERG_Y

	st.w	r0, ESTK_TSAVE_A[sp]

	/* r6 is the cycles to add to the slice budget. Enter through
	 * the event path with nothing elapsed to schedule the first span. */
	ld.w	0[ERG_CPU], r10
	add	r6, r10
	st.w	r10, 0[ERG_CPU]
	st.w	r0, CPU_SPAN[ERG_CPU]
	mov	0, ERG_LEFT
	mov	1, r10
	st.b	r10, LOW_RUN[r0]
	jr	cpu_event

	.global	_cpu_live, _cpu_live_end, _cpu_live2, _cpu_live2_end
_cpu_live:
opcode_end:
	andi	~PFLG_T, ERG_P, ERG_P
opcode_end_skip_T:
	cmp	0, ERG_LEFT
	ble	cpu_event
#if JIT
	mov	ERG_PC, r10
	sar	11, r10
	mov	ERG_PC, r12
	shl	1, r12
	ld.w	LOW_JTAB[r10], r11
	cmp	2, r11
	bnh	cpu_fetch
	JIT_CHUNK ERG_PC
	add	r12, r11
	ld.h	0[r11], r13
	cmp	0, r13
	bgt	opcode_end_jit
	cmp	-8, r13
	bne	cpu_fetch
	jr	jit_make
opcode_end_jit:
	jr	jit_enter
#endif

#if REG_BOUNDS_CHECKING
	movea	0xFF00, r0, r10
	movhi	0xFFFF, r0, r11
	movea	0xDE00, r0, r14
	mov	0, r13
	mov	ERG_A, r12
	and	r10, r12
	be	1f
	jal	_regbounds_failed
1:	add	1, r13
	mov	ERG_X, r12
	and	r10, r12
	be	1f
	jal	_regbounds_failed
1:	add	1, r13
	mov	ERG_Y, r12
	and	r10, r12
	be	1f
	jal	_regbounds_failed
1:	add	1, r13
	mov	ERG_P, r12
	and	r10, r12
	be	1f
	jal	_regbounds_failed
1:	add	1, r13
	mov	ERG_PC, r12
	and	r11, r12
	be	1f
	jal	_regbounds_failed
1:	add	1, r13
	mov	ERG_S, r12
	and	r14, r12
	be	1f
	jal	_regbounds_failed
1:
#endif
/* Inline the normal mapped fetch. Keep I/O fetches on the bus path. */
cpu_fetch:
	mov	ERG_PC, r6
	andi	0x1FFF, ERG_PC, r8
	shr	11, r6
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
	cmp	0, r6
	be	fetch_io
	add	r8, r6
	ld.b	0[r6], r10
	/* r6 is the operand cursor. Force bus fetches when even the
	 * longest instruction (7 bytes) could reach the next MPR or wrap PC. */
	addi	-8185, r8, r8
	bge	fetch_edge
dispatch_opcode:
	andi	0xFF, r10, r10
	shl	2, r10
	movhi	hi(_cpu_tbl_base), r10, r10
	ld.w	lo(_cpu_tbl_base)[r10], lp
	add	1, ERG_PC
	andi	0xFFFF, ERG_PC, ERG_PC
	mov	lp, r11
	sar	24, r11
	shl	8, lp
	shr	8, lp
	shl	ERG_SHIFT, r11
	add	r11, ERG_LEFT
	jmp	[lp]

/* r11 = negative cost in instruction cycles. Only the countdown
 * register changes, so operand cursors and temporaries survive. */
timer_charge:
	shl	ERG_SHIFT, r11
	add	r11, ERG_LEFT
	jmp	[lp]

/* All guest time flows through one countdown register. CPU_SPAN holds
 * the cycles granted to it, so SPAN - LEFT cycles have elapsed. When it
 * expires, commit elapsed time to the slice, frame and timer counters,
 * service interrupts and grant the time to the nearest deadline.
 * Code that unmasks interrupts forces an event at the next boundary. So
 * does the 7up handler (vdc.S), which edits the countdown if it interrupts
 * code between _cpu_live and _cpu_live_end or the other listed ranges.
 * Elsewhere, as from here to _cpu_live2, it sets LOW_KICK, which has to
 * be tested with interrupts off or before returning to live code. */
_cpu_live_end:
cpu_event:
	/* Interrupts stay off up to event_done, except around C code. Each
	 * LDSR to PSW takes 11 clocks. */
	stsr	psw, r14
	ori	0x1000, r14, r12
	ldsr	r12, psw
	st.b	r0, LOW_KICK[r0]
	st.h	r0, LOW_IDLE_LAST[r0]
	ld.w	CPU_SPAN[ERG_CPU], r10
	sub	ERG_LEFT, r10
	mov	0, ERG_LEFT
	st.w	r0, CPU_SPAN[ERG_CPU]
	ld.w	0[ERG_CPU], r11
	sub	r10, r11
	st.w	r11, 0[ERG_CPU]

	/* Timer, counted in fast clocks. */
	ld.b	18[ERG_CPU], r12
	cmp	0, r12
	be	1f
	ld.w	20[ERG_CPU], r13
	sub	r10, r13
	bgt	3f
	ld.w	24[ERG_CPU], r12
2:	add	r12, r13
	ble	2b
	ld.b	17[ERG_CPU], r12
	ori	4, r12, r12
	st.b	r12, 17[ERG_CPU]
3:	st.w	r13, 20[ERG_CPU]
1:
#if DET
	/* Test mode: derive VBlank and raster interrupts from guest time. */
	st.h	ERG_PC, 0x04[ERG_CPU]
	st.b	ERG_S, 0x08[ERG_CPU]
	st.b	ERG_P, 0x0B[ERG_CPU]
	st.b	ERG_A, 0x0A[ERG_CPU]
	st.b	ERG_X, 0x0C[ERG_CPU]
	st.b	ERG_Y, 0x0D[ERG_CPU]
	mov	r10, r6
	jal	_det_event
#else
	/* Raster interrupt, on guest time (io/vdcline.c). */
	ld.w	CPU_RASTER[ERG_CPU], r13
	sub	r10, r13
	bgt	1f
	ld.b	LOW_VDC[r0], r12
	ori	4, r12, r12
	st.b	r12, LOW_VDC[r0]
	ld.b	17[ERG_CPU], r12
	ori	2, r12, r12
	st.b	r12, 17[ERG_CPU]
	movhi	0x4000, r0, r13		/* once per frame */
1:	st.w	r13, CPU_RASTER[ERG_CPU]
event_frame:	/* r10 = elapsed cycles */
	/* The display gets to the next split before the guest does. Interrupt the guest
	 * now, as a PC Engine would. Its frame goes on where it was. */
	ld.b	LOW_RP_LATE[r0], r12
	cmp	1, r12
	bne	1f
	st.b	r0, LOW_RP_LATE[r0]
	ld.w	CPU_RASTER[ERG_CPU], r13
	movea	RASTER_LEAD*455, r0, r12
	cmp	r12, r13
	ble	1f		/* on time */
	movhi	2, r0, r12
	cmp	r12, r13
	bge	1f		/* none to come */
	/* The split on display need not be the one that the guest waits for. If a VBlank
	 * handler took long once, there is one near the top. Then warn again later. */
	in.h	0x300[r0], r11
	shl	18, r11
	ld.h	LOW_RP_BASE[r0], r12
	shr	23, r11
	sub	r12, r11
	ld.h	LOW_VDC+4+12[r0], r12	/* RCR */
	andi	0x3FF, r12, r12
	sub	r11, r12		/* lines up to it */
	bge	2f
	ld.b	LOW_RP_STARTED[r0], r11
	cmp	0, r11
	bne	2f
	addi	263, r12, r12		/* TETSU still counts the last frame */
2:	addi	-RASTER_LEAD, r12, r12
	cmp	15, r12			/* the timer is up to 8 lines early */
	ble	2f
	shl	3, r12			/* times 88 as in vdc.S */
	mov	r12, r11
	shl	1, r11
	add	r11, r12
	shl	2, r11
	add	r11, r12
	out.h	r12, TIMER_PERIOD[r0]
	mov	3, r12
	out.h	r12, TIMER_CONTROL[r0]
	br	1f
2:	mov	2, r12
	st.b	r12, LOW_RP_LATE[r0]
	ld.b	LOW_VDC[r0], r12
	ori	4, r12, r12
	st.b	r12, LOW_VDC[r0]
	ld.b	17[ERG_CPU], r12
	ori	2, r12, r12
	st.b	r12, 17[ERG_CPU]
1:
	mov	0, r15		/* 1 = a frame starts, -1 = it ends */
	/* Guest frame pacing. The 7up handler restarts the frame when it
	 * delivers a VBlank to a guest that already ran a whole frame. */
	ld.b	CPU_FRAME_RESTART[ERG_CPU], r12
	cmp	0, r12
	be	1f
	st.b	r0, CPU_FRAME_RESTART[ERG_CPU]
	ld.w	CPU_FRAMES[ERG_CPU], r13
	add	1, r13
	st.w	r13, CPU_FRAMES[ERG_CPU]
	movhi	hi(FRAME_CYCLES), r0, r13
	movea	lo(FRAME_CYCLES), r13, r13
	st.w	r13, 28[ERG_CPU]
	mov	1, r15
	br	4f
1:	ld.w	28[ERG_CPU], r13
	cmp	0, r13
	ble	4f
	sub	r10, r13
	bgt	3f
	/* Frame expired. Deliver a VBlank that arrived early, else let
	 * the next one through as soon as it happens. */
	ld.b	CPU_VBLANK_LATCHED[ERG_CPU], r12
	cmp	0, r12
	be	2f
	/* A late frame would change VRAM right above the first split and only
	 * get to the split when it is too late. Let the display pass it first. */
	ld.w	LOW_RP_LIVE[r0], r12
	in.h	0x300[r0], r11
	ld.h	8[r12], r12
	shl	18, r11
	shr	23, r11
	sub	r11, r12
	ld.h	LOW_RP_BASE[r0], r11
	add	r11, r12		/* lines up to it */
	ble	6f
	addi	-(RASTER_LEAD+16), r12, r0
	bge	6f
	movea	4*455, r0, r13
	br	3f
6:
	st.b	r0, CPU_VBLANK_LATCHED[ERG_CPU]
	ld.w	CPU_FRAMES[ERG_CPU], r12
	add	1, r12
	st.w	r12, CPU_FRAMES[ERG_CPU]
	mov	1, r15
	ld.b	LOW_VDC+4+10[r0], r12	/* CR */
	andi	8, r12, r0
	be	5f
	ld.b	17[ERG_CPU], r12
	ori	2, r12, r12
	st.b	r12, 17[ERG_CPU]
	ld.b	LOW_VDC[r0], r11
	ori	0x20, r11, r11
	st.b	r11, LOW_VDC[r0]
5:
	movhi	hi(FRAME_CYCLES), r0, r12
	movea	lo(FRAME_CYCLES), r12, r12
	add	r12, r13
	bgt	3f
	mov	1, r13
	br	3f
2:	mov	1, r12
	st.b	r12, CPU_FRAME_READY[ERG_CPU]
	mov	0, r13
	mov	-1, r15
3:	st.w	r13, 28[ERG_CPU]
4:	cmp	0, r15
	be	2f
	stsr	psw, r14
	xori	0x1000, r14, r14
	ldsr	r14, psw
	cmp	0, r15
	bgt	1f
	jal	_vdc_frame_end
	br	3f
1:	jal	_vdc_frame_start
3:	stsr	psw, r14
	ori	0x1000, r14, r12
	ldsr	r12, psw
2:

#endif

	ld.w	0[ERG_CPU], r11
	cmp	0, r11
	bgt	1f
	jr	cpu_run_done
1:
event_irq:

	/* If I flag is clear, we can do interrupts. After CLI, PLP and a write to $1402
	 * one more instruction runs first, and may even be SEI. */
	ld.b	LOW_IRQ_STEP[r0], r12
	st.b	r0, LOW_IRQ_STEP[r0]
	cmp	1, r12
	be	3f
	andi	PFLG_I, ERG_P, r0
	bne	1f
3:
	/* Mask and pending bits share one aligned little-endian halfword. */
	ld.h	0x10[ERG_CPU], r11
	not	r11, r10
	shr	8, r11
	and	r11, r10
	andi	7, r10, r10
	be	1f
	cmp	2, r12
	be	event_step
	ori	CPUV_TIQ, r0, r6
	andi	0x4, r10, r0
	bne	2f
	ori	CPUV_IRQ2, r0, r6
	andi	0x2, r10, r0
	be	2f
	ori	CPUV_IRQ1, r0, r6
#if !DET
	/* If this one came early for the display, set the raster clock ahead. The guest may
	 * have kept it waiting, so not before. */
	ld.b	LOW_RP_LATE[r0], r12
	cmp	2, r12
	bne	2f
	st.b	r0, LOW_RP_LATE[r0]
	ld.w	CPU_RASTER[ERG_CPU], r13
	movhi	2, r0, r12
	cmp	r12, r13
	bge	2f		/* it was due meanwhile */
	ld.w	LOW_RP_SKEW[r0], r12
	add	r13, r12
	st.w	r12, LOW_RP_SKEW[r0]
	movhi	0x4000, r0, r13
	st.w	r13, CPU_RASTER[ERG_CPU]
#endif
2:	jal	_cpu_irq_int
1:
	/* Grant time up to the nearest deadline. */
	ld.w	0[ERG_CPU], r11
	ld.w	28[ERG_CPU], r12
	cmp	0, r12
	ble	1f
	cmp	r12, r11
	ble	1f
	mov	r12, r11
1:
#if !DET
	ld.w	CPU_RASTER[ERG_CPU], r12
	cmp	r12, r11
	ble	1f
	mov	r12, r11
1:
#endif
	ld.b	18[ERG_CPU], r12
	cmp	0, r12
	be	1f
	ld.w	20[ERG_CPU], r12
	cmp	r12, r11
	ble	1f
	mov	r12, r11
1:	ld.b	LOW_KICK[r0], r12
	cmp	0, r12
	be	1f
	st.b	r0, LOW_KICK[r0]
#if DET
	br	event_irq
#else
	/* It may have been the VBlank that restarts the frame. */
	st.w	r0, CPU_SPAN[ERG_CPU]
	mov	0, r10
	jr	event_frame
#endif
1:	st.w	r11, CPU_SPAN[ERG_CPU]
	add	r11, ERG_LEFT
	br	event_done

/* Make the current instruction the last one before an event. Only
 * valid inside cpu_run (asm I/O handlers reached from the core). Only
 * clobbers r1: reads of the pad and the timer return here with r10 set. */
	.global	_cpu_force_event
_cpu_force_event:
	ld.w	LOW_CPU+CPU_SPAN[r0], r1
	sub	ERG_LEFT, r1
	st.w	r1, LOW_CPU+CPU_SPAN[r0]
	mov	0, ERG_LEFT
	jmp	[lp]

/* The I flag may have been cleared. End the span if an interrupt is due. */
	.global	_cpu_kick_check, _cpu_kick_live, _cpu_kick_live_end
_cpu_kick_live:
/* The same if one more instruction runs before the interrupt */
_cpu_unmasked_step:
	ld.h	LOW_CPU+0x10[r0], r1
	not	r1, r10
	shr	8, r1
	and	r10, r1
	andi	7, r1, r0
	be	_cpu_kick_check
	ld.b	LOW_IRQ_STEP[r0], r1
	cmp	0, r1
	bne	_cpu_force_event	/* this is the one more instruction */
	mov	2, r1
	st.b	r1, LOW_IRQ_STEP[r0]
	br	_cpu_force_event
_cpu_unmasked:
	ld.h	LOW_CPU+0x10[r0], r1
	not	r1, r10
	shr	8, r1
	and	r10, r1
	andi	7, r1, r0
	bne	_cpu_force_event
/* Tail of anything that ran with the countdown out of reach. */
_cpu_kick_check:
	ld.b	LOW_KICK[r0], r1
	cmp	0, r1
	bne	_cpu_force_event
	jmp	[lp]
_cpu_kick_live_end:

/* A short backward branch at r12 was taken twice in a row. Let C decide
 * whether it closes a wait loop and skip as much of it as possible. */
idle_try:
	st.b	ERG_X, 0x0C[ERG_CPU]
	st.b	ERG_Y, 0x0D[ERG_CPU]
	mov	ERG_LEFT, r6
	mov	r12, r7
	mov	ERG_P, r8
	jal	_idle_skip
	mov	r10, ERG_LEFT
	jal	_cpu_kick_check
	jr	jump_end_T

/* Sleep until an unmasked guest interrupt is pending. The 7up handler
 * moves an interrupt that hits just before the halt past it. */
	.global	_cpu_wait_irq, _cpu_wait_test, _cpu_wait_end
_cpu_wait_irq:
_cpu_wait_test:
	ld.h	LOW_CPU+0x10[r0], r11
	not	r11, r10
	shr	8, r11
	andi	7, r11, r11
	and	r11, r10
	bne	1f
	halt
_cpu_wait_end:
	br	_cpu_wait_test
1:	jmp	[lp]

cpu_run_done:
	stsr	psw, r14
	xori	0x1000, r14, r14
	ldsr	r14, psw
	st.b	r0, LOW_RUN[r0]
	ld.w	0[ERG_CPU], r10
	/* store registers to state */
	st.h	ERG_PC, 0x04[ERG_CPU]
	st.b	ERG_S, 0x08[ERG_CPU]
	st.b	ERG_P, 0x0B[ERG_CPU]
	st.b	ERG_A, 0x0A[ERG_CPU]
	st.b	ERG_X, 0x0C[ERG_CPU]
	st.b	ERG_Y, 0x0D[ERG_CPU]

	/* We're done, leave. */
	ld.w	80[sp], r21
	ld.w	76[sp], r22
	ld.w	72[sp], r23
	ld.w	68[sp], r24
	ld.w	64[sp], r25
	ld.w	60[sp], r26
	ld.w	56[sp], r27
	ld.w	52[sp], r28
	ld.w	48[sp], r29
	ld.w	40[sp], r20
	ld.w	44[sp], lp
	addi	84, sp, sp
	jmp	[lp]

event_done:
	stsr	psw, r14
	xori	0x1000, r14, r14
	ldsr	r14, psw	/* the next instruction is live again */
_cpu_live2:
#if JIT
	br	jump_end
#else
	jr	opcode_end_skip_T
#endif

/* Nothing is granted, so the next event follows this instruction. */
event_step:
	mov	1, r12
	st.b	r12, LOW_IRQ_STEP[r0]
	st.w	r0, CPU_SPAN[ERG_CPU]
	mov	0, ERG_LEFT
	stsr	psw, r14
	xori	0x1000, r14, r14
	ldsr	r14, psw
	jr	cpu_fetch

/* A byte for a block transfer. The chips from $0800 to $17FF are only on the bus
 * in time for normal reads, so zeros are copied. */
#if PCE_CD_MEMORY == 2
/* C code, so an interrupt may have left a note, see _cpu_live_end. */
arcade_block_kick:
	add	-8, sp
	st.w	lp, 0[sp]
	jal	_arcade_block
	st.w	r10, 4[sp]
	jal	_cpu_kick_check
	ld.w	4[sp], r10
	ld.w	0[sp], lp
	add	8, sp
	jmp	[lp]
#endif
_blk_r8:
	mov	r6, r10
	shr	13, r10
	shl	2, r10
	ld.w	LOW_MPRMAP[r10], r10
	cmp	0, r10
	be	1f
2:	jr	_mem_r8
1:
#if PCE_CD_MEMORY == 2
	/* The ports of the Arcade Card have no memory mapped either. */
	mov	r6, r10
	shr	13, r10
	ld.b	LOW_MPRVAL[r10], r10
	cmp	-1, r10
	bne	2b
#endif
	andi	0x1FFF, r6, r10
	addi	-0x800, r10, r10
	movea	0x1000, r0, r11
	cmp	r11, r10
	bnl	2b
	add	-4, sp
	st.w	lp, 0[sp]
	jal	_mem_r8
	ld.w	0[sp], lp
	add	4, sp
	mov	0, r10
	jmp	[lp]

/* End of an instruction that may have jumped */
jump_end_T:
	andi	~PFLG_T, ERG_P, ERG_P
jump_end:
#if JIT
	cmp	0, ERG_LEFT
	ble	1f
	jr	jit_jump
1:
#endif
	jr	opcode_end_skip_T

fetch_io:
	mov	ERG_PC, r6
	jal	_mem_r8
fetch_edge:
	mov	0, r6
	br	dispatch_opcode

_cpu_run_once:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
	movhi	hi(_g_cpu), r0, r1
	ld.w	lo(_g_cpu)[r1], r6
	not	r6, r6
	add	2, r6
	jal	_cpu_run
	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

/* Index updates leave the mapped opcode cursor intact. Handle a
 * following BNE/BEQ without another dispatch, but only when no event
 * is due before it. r6 != 0 guarantees both bytes are
 * in this bank. Read them live (including code executing from RAM). */
index_end:
	cmp	0, ERG_LEFT
	ble	1f
	cmp	0, r6
	be	1f
	ld.b	1[r6], r10
	andi	0xDF, r10, r11
	xori	0xD0, r11, r0
	bne	1f
	/* Bit 5 selects branch on Z set. */
	shr	4, r10
	xor	ERG_P, r10
	addi	2, ERG_PC, ERG_PC
	mov	-2, r11
	andi	PFLG_Z, r10, r0
	bne	2f
	ld.b	2[r6], r10
	mov	-4, r11
	add	r10, ERG_PC
	andi	0xFFFF, ERG_PC, ERG_PC
2:	shl	ERG_SHIFT, r11
	add	r11, ERG_LEFT
1:	jr	opcode_end

/* Slow operands can wrap at $ffff or touch I/O. Leave r6 zero so
 * subsequent operands (TST and block transfers) stay on this path. */
fetch_operand:
	mov	lp, ERG_PARAM
	mov	ERG_PC, r6
	add	1, ERG_PC
	andi	0xFFFF, ERG_PC, ERG_PC
	jal	_mem_fetch8
	mov	0, r6
	jmp	[ERG_PARAM]

_cpu_push_int:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
	mov	r6, r7
	mov	ERG_S, r6
	jal	_mem_w8
	add	-1, ERG_S
	st.b	ERG_S, 0x08[ERG_CPU]
	ld.h	0x08[ERG_CPU], ERG_S
	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

_cpu_pop_int:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
	add	1, ERG_S
	st.b	ERG_S, 0x08[ERG_CPU]
	ld.h	0x08[ERG_CPU], ERG_S
	mov	ERG_S, r6
	jal	_mem_r8
	andi	0xFF, r10, r10
	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

_cpu_irq_int:
	/* Direct pushes if the stack is where it always is. */
	ld.b	LOW_MPRVAL+1[r0], r10
	cmp	-8, r10
	bne	1f
	ld.w	LOW_MPRMAP+28[r0], r12
	cmp	0, r12
	be	1f
	andi	0x1FFF, r6, r6
	add	r6, r12
	mov	-8, r11
	shl	ERG_SHIFT, r11
	add	r11, ERG_LEFT
	mov	ERG_PC, r11
	shr	8, r11
	st.b	r11, 0[ERG_S]
	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S	/* $20FF wraps to $21FF */
	st.b	ERG_PC, 0[ERG_S]
	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S
	andi	~PFLG_B, ERG_P, r11
	st.b	r11, 0[ERG_S]
	add	-1, ERG_S
	ori	0x100, ERG_S, ERG_S
	st.b	ERG_S, 0x08[ERG_CPU]
	ld.b	0[r12], ERG_PC
	ld.b	1[r12], r11
	andi	0xFF, ERG_PC, ERG_PC
	andi	0xFF, r11, r11
	shl	8, r11
	or	r11, ERG_PC
	andi	~(PFLG_D|PFLG_T), ERG_P, ERG_P
	ori	PFLG_I, ERG_P, ERG_P
	jmp	[lp]
1:
	addi	-8, sp, sp
	st.w	lp, 0[sp]
	st.h	r6, 4[sp]
	st.h	r0, 6[sp]
	mov	-8, r11
	jal	timer_charge
	mov	ERG_PC, r6
	shr	8, r6
	jal	_cpu_push_int
	andi	0xFF, ERG_PC, r6
	jal	_cpu_push_int
	andi	~PFLG_B, ERG_P, r6
	jal	_cpu_push_int
	ld.w	4[sp], r6
	addi	1, r6, r7
	st.h	r7, 4[sp]
	jal	_mem_r8
	andi	0xFF, r10, ERG_PC
	ld.w	4[sp], r6
	jal	_mem_r8
	shl	8, r10
	or	r10, ERG_PC
	andi	~(PFLG_D|PFLG_T), ERG_P, ERG_P
	ori	PFLG_I, ERG_P, ERG_P
	andi	0xFFFF, ERG_PC, ERG_PC
	ld.w	0[sp], lp
	addi	8, sp, sp
	jmp	[lp]

_cpu_makecall_int:
	addi	-8, sp, sp
	st.w	lp, 0[sp]
	st.h	r6, 4[sp]
	st.h	r0, 6[sp]
	add	-1, ERG_PC
	mov	ERG_PC, r6
	shr	8, r6
	jal	_cpu_push_int
	andi	0xFF, ERG_PC, r6
	jal	_cpu_push_int
	ld.w	4[sp], ERG_PC
	ld.w	0[sp], lp
	addi	8, sp, sp
	jmp	[lp]

_cpu_push:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
	mov	r6, r7
	movhi	hi(_g_cpu+8), r0, r1
	ld.h	lo(_g_cpu+8)[r1], r6
	jal	_mem_w8
	movhi	hi(_g_cpu+8), r0, r1
	ld.b	lo(_g_cpu+8)[r1], r6
	add	-1, r6
	st.b	r6, lo(_g_cpu+8)[r1]
	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

_cpu_pop:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
	movhi	hi(_g_cpu+8), r0, r1
	ld.h	lo(_g_cpu+8)[r1], r6
	add	1, r6
	st.b	r6, lo(_g_cpu+8)[r1]
	ld.h	lo(_g_cpu+8)[r1], r6
	jal	_mem_r8
	andi	0xFF, r10, r10
	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]
	
/* opcode functions should end with a jr to opcode_end */
cpuop_BAD:
	jr	opcode_end

#if CD_GAMES
/* A call to the CD BIOS, see bios/bios.c. All registers of the guest are in
 * g_cpu meanwhile and the countdown is in LOW_BIOS_LEFT. */
cpuop_bios:
	st.h	ERG_PC, 0x04[ERG_CPU]
	st.b	ERG_S, 0x08[ERG_CPU]
	st.b	ERG_P, 0x0B[ERG_CPU]
	st.b	ERG_A, 0x0A[ERG_CPU]
	st.b	ERG_X, 0x0C[ERG_CPU]
	st.b	ERG_Y, 0x0D[ERG_CPU]
	st.w	ERG_LEFT, LOW_BIOS_LEFT[r0]
	st.b	r0, LOW_RUN[r0]
	jal	_bios_trap
	movea	LOW_CPU, r0, ERG_CPU
	ld.h	0x04[ERG_CPU], ERG_PC
	ld.h	0x08[ERG_CPU], ERG_S
	ld.b	0x0B[ERG_CPU], ERG_P
	ld.b	0x0A[ERG_CPU], ERG_A
	ld.b	0x0C[ERG_CPU], ERG_X
	ld.b	0x0D[ERG_CPU], ERG_Y
	andi	0xFFFF, ERG_PC, ERG_PC
	andi	0xFF, ERG_P, ERG_P
	andi	0xFF, ERG_A, ERG_A
	andi	0xFF, ERG_X, ERG_X
	andi	0xFF, ERG_Y, ERG_Y
	ld.w	LOW_BIOS_LEFT[r0], ERG_LEFT
	mov	1, r10
	st.b	r10, LOW_RUN[r0]
	andi	PFLG_I, ERG_P, r0
	bne	1f
	jal	_cpu_unmasked
	jr	jump_end_T
1:	jal	_cpu_kick_check
	jr	jump_end_T
#endif

#if JIT
#include "../jit/rt.S"
#endif
#include "prims.inc.S"
#include "ops.inc.S"
