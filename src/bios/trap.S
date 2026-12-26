#include "low.h"
#include "cdmem.h"
	.section .text
	.balign	16

#if CD_GAMES
/* I/O handlers and jit_update may take time off the countdown in r20 or end the
 * span, but C code uses that register for values of its own. */
	.macro	GUEST name, target
	.global	\name
\name:
	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r20, 4[sp]
	ld.w	LOW_BIOS_LEFT[r0], r20
	jal	\target
	st.w	r20, LOW_BIOS_LEFT[r0]
	ld.w	4[sp], r20
	ld.w	0[sp], lp
	andi	0xFF, r10, r10
	add	8, sp
	jmp	[lp]
	.endm

	GUEST	_bios_r8, _mem_r8_hw
/* The same for an address in the I/O bank, without looking that up, and what each interrupt needs */
	GUEST	_bios_io_r, io_r
	GUEST	_bios_io_w, io_w
	GUEST	_bios_status, _vdc_io_r
	GUEST	_bios_pads, _ioprt_pads
/* The VDC at once, without the look at whether an access has to wait (_vdc_w_wait in late.S): the countdown stands still
 * here. VIDEO_CYCLE as in memintf.S. */
	.macro	TO_VDC target
	andi	0x1C00, r6, r0
	mov	r6, r10
	bne	2f
	ld.b	LOW_CPU+14[r0], r1	/* speed */
	add	-1, r20
	cmp	0, r1
	bne	1f
	add	-3, r20
1:	jr	\target
2:
	.endm
io_r:	TO_VDC	_vdc_io_r
	jr	_mem_r8_io
io_w:	TO_VDC	_vdc_io_w_now
	jr	_mem_w8_io
	GUEST	_bios_w8, _mem_w8_hw
	GUEST	_bios_store, _mem_w8
	GUEST	_bios_setmpr, _mem_setmpr

/* A register of the VDC at once instead of four calls of bios_w8, which would also record a
 * half new scroll position in vdcline.c. */
	.global	_bios_vdc_w
_bios_vdc_w:
	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r20, 4[sp]
	ld.w	LOW_BIOS_LEFT[r0], r20
	st.b	r6, LOW_VDC+1[r0]	/* first, for the 7up handler */
	out.h	r6, 0x400[r0]
	jal	_vdc_w_pair
	st.w	r20, LOW_BIOS_LEFT[r0]
	ld.w	4[sp], r20
	ld.w	0[sp], lp
	add	8, sp
	jmp	[lp]
#endif
