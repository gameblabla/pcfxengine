	.section .text
	.align	4

#define LVL_7UPEMU 12
#define VDC_BASE 0x400

	.global	_vdc_init
	.global	_vdc_reset
	.global	_vdc_io_r
	.global	_vdc_io_w
	.global	_vdc_flags

_vdc_flags:
	.byte	0
_vdc_reg:
	.byte	0
_vdc_increment:
	.short	1
_vdc_regbuf:
	.short	0,0,0,0,0,0,0,0
	.short	0,0,0,0,0,0,0,0
	.short	0,0,0,0,0,0,0,0
	.short	0,0,0,0,0,0,0,0

_vdc_steps:
	.short	1,32,64,128

_vdc_irq_handler:
	addi	-16, sp, sp
	st.w	r10, 0[sp]
	st.w	r11, 4[sp]
	st.w	r12, 8[sp]
	st.w	r13, 12[sp]

	/* Basically boils down to:
	 * g_cpu.irq_pend |= IRQ_IRQ1;
	 * acknowledge HW interrupt and buffer flags
	 */
	in.h	VDC_BASE[r0], r10
	movhi	hi(_vdc_flags), r0, r13
	andi	0x3F, r10, r10
	/* 7up runs in real time. Limit VBlank to one per guest frame
	 * (1365 master clocks x 263 lines / 3), without delaying other
	 * sources. A slow interpreter can span many physical refreshes.
	 * If the guest is still inside its frame, latch the VBlank for
	 * cpu_event to deliver at the frame deadline. */
	andi	0x20, r10, r0
	be	1f
	movhi	hi(_g_cpu), r0, r11
	movea	lo(_g_cpu), r11, r11
	mov	1, r12
	ld.b	36[r11], r13 /* g_cpu.frame_ready */
	cmp	0, r13
	movhi	hi(_vdc_flags), r0, r13
	bne	3f
	st.b	r12, 38[r11] /* g_cpu.vblank_latched */
	andi	0x1F, r10, r10
	be	2f
	br	1f
3:	st.b	r0, 36[r11]
	st.b	r12, 37[r11] /* g_cpu.frame_restart */
1:	movhi	hi(_g_cpu+0x11), r0, r11
	ld.b	lo(_g_cpu+0x11)[r11], r12
	ori	2, r12, r12 /* IRQ_IRQ1 */
	st.b	r12, lo(_g_cpu+0x11)[r11]
	ld.b	lo(_vdc_flags)[r13], r12
	or	r12, r10
	st.b	r10, lo(_vdc_flags)[r13]

2:	ld.w	12[sp], r13
	ld.w	8[sp], r12
	ld.w	4[sp], r11
	ld.w	0[sp], r10
	addi	16, sp, sp
	reti

/* void vdc_init(void); */
_vdc_init:
	addi	-4, sp, sp
	st.w	lp, 0[sp]

	/* Setup the 7up-A IRQ handler */
	movhi	hi(_vdc_irq_handler), r0, r7
	mov	LVL_7UPEMU, r6
	movea	lo(_vdc_irq_handler), r7, r7
	jal	_irq_set_raw_handler
	mov	LVL_7UPEMU, r6
	jal	_irq_level_enable

	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

/* void vdc_reset(void); */
_vdc_reset:
	movhi	hi(_vdc_flags), r0, r10
	movea	lo(_vdc_flags), r10, r10
	st.h	r0, 0[r10]
	mov	1, r11
	st.h	r11, 2[r10]
	mov	-16, r11
1:	st.w	r0, 4[r10]
	add	4, r10
	add	1, r11
	bne	1b
	out.h	r0, VDC_BASE[r0]
	jmp	[lp]

/* Reading the word port only advances VRR when register 2 is
 * selected. Peek under selector 0 for low bytes, then restore it. */
_vdc_io_r:
	shl	31, r6
	bnc	1f
	bne	2f
	out.h	r0, VDC_BASE[r0]
	in.h	VDC_BASE+4[r0], r10
	movhi	hi(_vdc_reg), r0, r11
	ld.b	lo(_vdc_reg)[r11], r11
	out.h	r11, VDC_BASE[r0]
	andi	0xFF, r10, r10
	jmp	[lp]
2:
	in.h	VDC_BASE+4[r0], r10
	shr	8, r10
	movhi	hi(_vdc_reg), r0, r11
	ld.b	lo(_vdc_reg)[r11], r11
	cmp	2, r11
	bne	3f
	movhi	hi(_vdc_regbuf), r0, r1
	movea	lo(_vdc_regbuf), r1, r1
	ld.h	2[r1], r11
	ld.h	-2[r1], r12
	add	r12, r11
	st.h	r11, 2[r1]
3:	jmp	[lp]

/* Status/zero */
1:
	bne	1f
/* Status */
	movhi	hi(_vdc_flags), r0, r1
	/* Consume live and latched status together without losing an IRQ. */
	stsr	psw, r13
	ori	0x1000, r13, r12
	ldsr	r12, psw
	in.h	VDC_BASE[r0], r10
	ld.b	lo(_vdc_flags)[r1], r12
	andi	0x3F, r12, r12
	st.b	r0, lo(_vdc_flags)[r1]
	or	r12, r10

	movhi	hi(_g_cpu+0x11), r0, r11 /* g_cpu.irq_pend */
	ld.b	lo(_g_cpu+0x11)[r11], r12
	andi	~2, r12, r12 /* IRQ_IRQ1 */
	st.b	r12, lo(_g_cpu+0x11)[r11]

	ldsr	r13, psw
	jmp	[lp]
/* Zero */
1:
	mov	r0, r10
	jmp	[lp]

/* void vdc_io_w(u16 adr, u8 dat); */
_vdc_io_w:
	movhi	hi(_vdc_reg), r0, r1
	ld.b	lo(_vdc_reg)[r1], r10
	shl	31, r6
	bnc	1f
/* Hi/Lo */
	shl	1, r10
	movhi	hi(_vdc_regbuf), r10, r1
	movea	lo(_vdc_regbuf), r1, r1
	cmp	0, r6
	bne	2f
/* MARR, VWR and LENR have high-byte side effects. */
	st.b	r7, 0[r1]
	cmp	2, r10
	be	3f
	cmp	4, r10
	be	3f
	xori	36, r10, r0
	be	3f
	ld.h	0[r1], r12
	out.h	r12, VDC_BASE+4[r0]
	jmp	[lp]
2:
	st.b	r7, 1[r1]
	ld.h	0[r1], r12
	out.h	r12, VDC_BASE+4[r0]
	cmp	4, r10
	be	4f
	cmp	2, r10
	be	6f
	cmp	10, r10
	bne	3f
	/* CR bits 11-12 control both address counters. */
	shr	10, r12
	andi	6, r12, r12
	movhi	hi(_vdc_steps), r12, r12
	ld.h	lo(_vdc_steps)[r12], r12
	st.h	r12, -12[r1]
	jmp	[lp]
4:	/* VWR advances MAWR */
	add	-4, r1
	/* MARR prefetch and VWR both use the CR step. */
6:	movhi	hi(_vdc_increment), r0, r12
	ld.h	lo(_vdc_increment)[r12], r12
	ld.h	0[r1], r11
	add	r12, r11
	st.h	r11, 0[r1]
	jmp	[lp]
/* Select/Nop */
1:
	bne	3f
/* Select */
	andi	0x1F, r7, r7
	out.h	r7, VDC_BASE[r0]
	st.b	r7, lo(_vdc_reg)[r1]
/* Nop */
3:
	jmp	[lp]

/* TIA alternates low/high ports. Stream complete VWR pairs only if
 * the entire source is direct mapped in one bank. Return 0 to fall
 * back to byte accesses for odd lengths, I/O or bank crossings. */
	.global	_vdc_try_tia
_vdc_try_tia:
	mov	r0, r10
	andi	0x1FFF, r7, r11
	cmp	2, r11
	bne	9f
	shr	11, r7
	movhi	hi(_g_mprmap), r7, r7
	ld.w	lo(_g_mprmap)[r7], r7
	cmp	0, r7
	bne	9f
	movhi	hi(_vdc_flags), r0, r12
	movea	lo(_vdc_flags), r12, r12
	ld.b	1[r12], r11
	cmp	2, r11
	bne	9f
	cmp	0, r8
	be	9f
	andi	1, r8, r0
	bne	9f
	andi	0x1FFF, r6, r11
	mov	r11, r13
	add	r8, r13
	addi	-8192, r13, r13
	bgt	9f
	shr	11, r6
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
	cmp	0, r6
	be	9f
	add	r11, r6
	ld.h	2[r12], r13
	ld.h	4[r12], r14
1:	ld.b	0[r6], r10
	ld.b	1[r6], r11
	andi	0xFF, r10, r10
	shl	8, r11
	or	r11, r10
	out.h	r10, VDC_BASE+4[r0]
	add	r13, r14
	add	2, r6
	add	-2, r8
	bne	1b
	st.h	r14, 4[r12]
	st.h	r10, 8[r12]
	mov	1, r10
9:	jmp	[lp]
