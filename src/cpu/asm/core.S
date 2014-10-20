	/* r29 = PC */
	/* r28 = S */
	/* r27 = P */
	/* r26 = A */
	/* r25 = X */
	/* r24 = Y */
	/* r23 = param */
	/* r22 = adr */
	/* r21 = tables */
	/* r5 = g_cpu */

#define OPFUNTBL_OFFS	(0)
#define OPCYCTBL_OFFS	(OPFUNTBL_OFFS + 256*4)
#define ZNTBL_OFFS	(OPCYCTBL_OFFS + 256)

#define ESTK_TMPADR	0x00
#define ESTK_TMPACC	0x10
#define ESTK_TSTNN	0x20

#define ESTK_BLKSRC	0x30
#define ESTK_BLKDST	0x34
#define ESTK_BLKLEN	0x38

#define ERG_PC		r29
#define ERG_S		r28
#define ERG_P		r27
#define ERG_A		r26
#define ERG_X		r25
#define ERG_Y		r24
#define ERG_PARAM	r23
#define ERG_ADR		r22
#define ERG_TBL		r21
#define ERG_CPU		r5

	.section .text
	.align	4
	.global	_g_cpu

_g_cpu:
/*struct CpuState {*/
/*  s32 cyc_left;*/
cpu_cyc_left:	.long	0

/*  u16 pc;*/
cpu_pc:	.short	0
/*  u16 pad1; */
	.short	0
/*  u8 s;*/
cpu_s:	.byte	0
/*  u8 pad2_fix1;
	.byte	1
/*  u8 a;*/
cpu_a:	.byte	0
/*  u8 p;*/
cpu_p:	.byte	0
/*  u8 x;*/
cpu_x:	.byte	0
/*  u8 y;*/
cpu_y:	.byte	0
/*  u8 speed;*/
cpu_speed:	.byte	0
/*  u8 pad3;*/
	.byte	0
/*  u8 irq_mask;*/
cpu_irq_mask:	.byte	0
/*  u8 irq_pend;*/
cpu_irq_pend:	.byte	0
/*};*/

	.align	4

	.global	_cpucore_init
	.global	_cpu_run
	.global	_cpu_run_once
	.global	_cpu_push
	.global	_cpu_pop

_cpucore_init:
	jmp	[lp]

/* s32 cpu_run(s32 cycles) */
_cpu_run:
	addi	-84, sp, sp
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
	ld.h	0x0B[ERG_CPU], ERG_P
	ld.b	0x0A[ERG_CPU], ERG_A
	ld.b	0x0C[ERG_CPU], ERG_X
	ld.b	0x0D[ERG_CPU], ERG_Y
	movhi	hi(_cpu_tbl_base), r0, r1
	movea	lo(_cpu_tbl_base), r1, ERG_TBL

	/* r6 is the cycles to add */
	ld.w	0x00[ERG_CPU], r10
	add	r6, r10
	st.w	r10, 0x00[ERG_CPU]
cpu_run_loop:
opcode_end:
	ld.w	0x00[ERG_CPU], r10
	cmp	0, r10
/* If we're greater or equal to 0 cycles left, do instruction */
	blt	cpu_run_done	/* use a blt because a taken branch is 2 cycles slower */

/* Run a single instruction */
	mov	ERG_PC, r6
	jal	_mem_fetch8
	add	1, ERG_PC
	andi	0xFF, r10, r10
	andi	0xFFFF, ERG_PC, ERG_PC
	jal	_dbgbreak
/* Calculate cycles for the instruction */
	mov	r10, r11
	shl	2, r10
	add	ERG_TBL, r11
	add	ERG_TBL, r10
	ld.w	0x00[ERG_CPU], r12
	ld.b	OPCYCTBL_OFFS[r11], r11
	add	r11, r12
	st.w	r12, 0x00[ERG_CPU]
/* opcode table is a list of jr opcodes, so just jump into the address */
	jmp	[r10]

cpu_run_done:
	/* store registers to state */
	st.w	ERG_PC, 0x04[ERG_CPU]
	st.h	ERG_S, 0x08[ERG_CPU]
	st.h	ERG_P, 0x0B[ERG_CPU]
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
	ld.w	44[sp], lp
	addi	84, sp, sp
	jmp	[lp]

_cpu_run_once:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
	mov	4, r6
	jal	_cpu_run
	ld.w	0[sp], lp
	addi	4, sp, sp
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
	jal	_mem_r8
	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]
	
/* opcode functions should end with a jr to opcode_end */
cpuop_BAD:
	jr	opcode_end

#include "prims.inc.S"
#include "ops.inc.S"
