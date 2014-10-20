/*
PCE timer tick rate: /4/1024
PCFX timer tick rate: /15
ratio: 4096 / 15
implemented as << 12, /15

116 for PCE = 31675.733333 for PCFX
*/

	.section .text
	.align	4

	.global	_tmr_init
	.global	_tmr_reset
	.global	_tmr_io_r
	.global	_tmr_io_w

_tmr_irq_handler:
	addi	-12, sp, sp
	st.w	r10, 0[sp]
	st.w	r11, 4[sp]
	st.w	r12, 8[sp]
	/* Basically boils down to:
	 * g_cpu.irq_pend |= IRQ_TIMER;
	 * acknowledge HW timer interrupt
	 */
	movhi	hi(_g_cpu+0x11), r0, r11 /* g_cpu.irq_pend */
	in.h	0xF00[r0], r10
	ld.b	lo(_g_cpu+0x11)[r11], r12
	andi	~4, r10, r10
	out.h	r10, 0xF00[r0]
	ori	4, r12, r12 /* IRQ_TIMER */
	st.b	r12, lo(_g_cpu+0x11)[r11]

	ld.w	8[sp], r12
	ld.w	4[sp], r11
	ld.w	0[sp], r10
	addi	12, sp, sp
	reti

/* void tmr_init(void); */
_tmr_init:
	addi	-4, sp, sp
	st.w	lp, 0[sp]

	/* Setup the timer IRQ handler */
	movhi	hi(_tmr_irq_handler), r0, r7
	mov	9, r6 /* LVL_TIMER */
	movea	lo(_tmr_irq_handler), r7, r7
	jal	_irq_set_raw_handler
	mov	9, r6 /* LVL_TIMER */
	jal	_irq_level_enable

	/* Initialize the PC-FX timer HW */
	mov	1, r10 /* Interrupt enabled */
	out.h	r10, 0xF00[r0]
	out.h	r0, 0xF80[r0]

	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

/* void tmr_reset(void); */
_tmr_reset:
	jmp	[lp]

/* u8 tmr_io_r(u16 adr); */
_tmr_io_r:
	movhi	hi(_g_io_buf), r0, r1
	in.h	0xFC0[r0], r11 /* Get HW timer counter */
	ld.b	lo(_g_io_buf)[r1], r10
	mov	r11, r12
	shl	4, r11
	andi	0x80, r10, r10
	sub	r12, r11 /* R11 = timer * 15 */
	shr	12, r11
	or	r11, r10
	st.b	r10, lo(_g_io_buf)[r1]
	jmp	[lp]

/* void tmr_io_w(u16 adr, u8 dat); */
_tmr_io_w:
	shl	1, r7
	shr	1, r6
	bnc	1f
/* adr = 1 */
	andi	2, r7, r7
	in.h	0xF00[r0], r10
	andi	5, r10, r10
	or	r7, r10
	out.h	r10, 0xF00[r0]
	jmp	[lp]
/* adr = 0 */
1:
	mov	15, r10
	shl	11, r7
	divu	r10, r7 /* TODO: Could probably avoid a div here... */
	out.h	r7, 0xF80[r0]
	jmp	[lp]
