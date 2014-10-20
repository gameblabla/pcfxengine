	.section .text
	.align	4

#define SNDBOX_BASE 0x100

	.global	_psg_init
	.global	_psg_reset
	.global	_psg_io_r
	.global	_psg_io_w

/* void psg_init(void); */
_psg_init:
	jmp	[lp]

/* void psg_reset(void); */
_psg_reset:
	jmp	[lp]

/* u8 psg_io_r(u16 adr); */
_psg_io_r:
	movhi	hi(_g_io_buf), r0, r10
	ld.b	lo(_g_io_buf)[r10], r10
	jmp	[lp]

/* void psg_io_w(u16 adr, u8 dat); */
_psg_io_w:
	movhi	hi(_g_io_buf), r0, r10
	shl	1, r6
	andi	0x1E, r6, r6
	out.b	r7, SNDBOX_BASE[r6]
	st.b	r7, lo(_g_io_buf)[r10]
	jmp	[lp]
