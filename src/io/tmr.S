	.section .text
	.align	4
	.global	_tmr_init
	.global	_tmr_reset
	.global	_tmr_io_r
	.global	_tmr_io_w

/* Timer state follows the assembly CPU registers. Count in fast CPU
 * clocks, so a slow-mode instruction consumes four times as many. */
_tmr_init:
	jmp	[lp]

_tmr_reset:
	movhi	hi(_g_cpu), r0, r1
	movea	lo(_g_cpu), r1, r1
	st.b	r0, 18[r1]
	movea	1024, r0, r10
	st.w	r10, 20[r1]
	st.w	r10, 24[r1]
	jmp	[lp]

_tmr_io_r:
	movhi	hi(_g_cpu+20), r0, r1
	ld.w	lo(_g_cpu+20)[r1], r11
	movhi	hi(_g_io_buf), r0, r1
	ld.b	lo(_g_io_buf)[r1], r10
	add	-1, r11
	shr	10, r11
	andi	0x80, r10, r10
	or	r11, r10
	st.b	r10, lo(_g_io_buf)[r1]
	jmp	[lp]

_tmr_io_w:
	movhi	hi(_g_io_buf), r0, r1
	st.b	r7, lo(_g_io_buf)[r1]
	movhi	hi(_g_cpu), r0, r1
	movea	lo(_g_cpu), r1, r1
	andi	1, r6, r0
	bne	1f
	andi	0x7F, r7, r7
	add	1, r7
	shl	10, r7
	st.w	r7, 24[r1]
	jmp	[lp]
1:	/* Only a rising enable edge reloads the counter. */
	ld.b	18[r1], r10
	andi	1, r7, r7
	st.b	r7, 18[r1]
	cmp	r10, r7
	ble	2f
	ld.w	24[r1], r10
	st.w	r10, 20[r1]
2:	jmp	[lp]
