	.section .text
	.balign	16

#define SNDBOX_BASE 0x100

	.global	_psg_init
	.global	_psg_reset
	.global	_psg_io_r
	.global	_psg_io_w
	.global	_psg_text, _psg_text_end

/* void psg_init(void); */
_psg_init:
	jmp	[lp]

/* void psg_reset(void); */
_psg_reset:
	/* Silence all voices and reset waveform cursors after BIOS playback. */
	out.h	r0, SNDBOX_BASE+2[r0]
	out.h	r0, SNDBOX_BASE+18[r0]
	mov	5, r10
	movea	0x40, r0, r11
1:	out.h	r10, SNDBOX_BASE[r0]
	out.h	r11, SNDBOX_BASE+8[r0]
	out.h	r0, SNDBOX_BASE+8[r0]
	out.h	r0, SNDBOX_BASE+10[r0]
	out.h	r0, SNDBOX_BASE+14[r0]
	add	-1, r10
	bge	1b
	jmp	[lp]

/* u8 psg_io_r(u16 adr); */
_psg_text:
_psg_io_r:
	movhi	hi(_g_io_buf), r0, r10
	ld.b	lo(_g_io_buf)[r10], r10
	jmp	[lp]

/* void psg_io_w(u16 adr, u8 dat); */
_psg_io_w:
	movhi	hi(_g_io_buf), r0, r10
	shl	1, r6
	andi	0x1E, r6, r6
	out.h	r7, SNDBOX_BASE[r6]
	st.b	r7, lo(_g_io_buf)[r10]
	jmp	[lp]
_psg_text_end:
