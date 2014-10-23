	.section .text
	.align	4

#define LVL_7UPEMU 12
#define VDC_BASE 0x400

	.global	_vdc_init
	.global	_vdc_reset
	.global	_vdc_io_r
	.global	_vdc_io_w

_vdc_flags:
	.byte	0
_vdc_reg:
	.byte	0
_vdc_rdbuf:
	.short	0
_vdc_regbuf:
	.short	0,0,0,0,0,0,0,0
	.short	0,0,0,0,0,0,0,0
	.short	0,0,0,0,0,0,0,0
	.short	0,0,0,0,0,0,0,0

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
	movhi	hi(_g_cpu+0x11), r0, r11 /* g_cpu.irq_pend */
	in.h	VDC_BASE[r0], r10
	ld.b	lo(_g_cpu+0x11)[r11], r12
	movhi	hi(_vdc_flags), r0, r13
	andi	0x3F, r10, r10
	ori	2, r12, r12 /* IRQ_IRQ1 */
	st.b	r12, lo(_g_cpu+0x11)[r11]
	st.b	r10, lo(_vdc_flags)[r13]

	ld.w	12[sp], r13
	ld.w	8[sp], r12
	ld.w	4[sp], r11
	ld.w	0[sp], r10
	addi	16, sp, sp
	reti

/* void vdc_init(void); */
_vdc_init:
	addi	-4, sp, sp
	st.w	lp, 0[sp]

	/* Setup the timer IRQ handler */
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
	not	r0, r11
	st.h	r11, 2[r10]
	st.w	r0, 4[r10]
	jmp	[lp]

/* u8 vdc_io_r(u16 adr); */
_vdc_io_r:
	shl	31, r6
	bnc	1f
	bne	2f
/* Low */
	movhi	hi(_vdc_reg), r0, r10
	ld.b	lo(_vdc_reg)[r10], r10
	cmp	2, r10
	be	3f

	in.h	VDC_BASE+4[r0], r10
	andi	0xFF, r10, r10
	jmp	[lp]
/* Reading VRR, need to reload cached MARR */
3:
	in.h	VDC_BASE+4[r0], r10
	andi	0xFF, r10, r10
	mov	1, r11
	out.h	r11, VDC_BASE[r0]
	movhi	hi(_vdc_regbuf+2), r0, r11
	ld.h	lo(_vdc_regbuf+2)[r11], r11
	out.h	r11, VDC_BASE+4[r0]
	andi	0xFF, r10, r10
	jmp	[lp]
/* High */
2:
	movhi	hi(_vdc_reg), r0, r10
	ld.b	lo(_vdc_reg)[r10], r10
	cmp	2, r10
	be	3f

	in.h	VDC_BASE+4[r0], r10
	shr	8, r10
	andi	0xFF, r10, r10
	jmp	[lp]
/* Reading VRR, need to update cached MARR */
3:
	movhi	hi(_vdc_regbuf+2), r0, r1
	ld.h	lo(_vdc_regbuf+2)[r1], r11
	add	1, r11
	st.h	r11, lo(_vdc_regbuf+2)[r1]
	in.h	VDC_BASE+4[r0], r10
	shr	8, r10
	andi	0xFF, r10, r10
	jmp	[lp]

/* Status/zero */
1:
	bne	1f
/* Status */
	movhi	hi(_vdc_flags), r0, r1
	in.h	VDC_BASE[r0], r11
	andi	0xC0, r11, r10
	ld.b	lo(_vdc_flags)[r1], r12
	andi	0x3F, r12, r12
	andi	0x3F, r11, r11
	st.b	r11, lo(_vdc_flags)[r1]
	or	r12, r10

	movhi	hi(_g_cpu+0x11), r0, r11 /* g_cpu.irq_pend */
	ld.b	lo(_g_cpu+0x11)[r11], r12
	andi	~2, r12, r12 /* IRQ_IRQ1 */
	st.b	r12, lo(_g_cpu+0x11)[r11]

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
/* Lo */
	st.b	r7, 0[r1]
	cmp	4, r10
	be	3f
	ld.h	0[r1], r10
	out.h	r10, VDC_BASE+4[r0]
	jmp	[lp]
/* Hi */
2:
	st.b	r7, 1[r1]
	ld.h	0[r1], r12
	out.h	r12, VDC_BASE+4[r0]
	cmp	4, r10
	bne	3f
/* Writing VWR, need to update cached MAWR */
	ld.h	-4[r1], r11
	add	1, r11
	st.h	r11, -4[r1]
	br	3f
/* Select/Nop */
1:
	bne	3f
/* Select */
	andi	0xFF, r7, r7
	out.h	r7, VDC_BASE[r0]
	st.b	r7, lo(_vdc_reg)[r1]
/* Nop */
3:
	jmp	[lp]
