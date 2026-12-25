#include "low.h"
	.section .text
	.align	4

	.global	_ext2_init
	.global	_ext2_reset
	.global	_ext2_io_r
	.global	_ext2_io_w

/* void ext2_init(void); */
_ext2_init:
	jmp	[lp]

/* void ext2_reset(void); */
_ext2_reset:
	jmp	[lp]

/* u8 ext2_io_r(u16 adr); */
_ext2_io_r:
	ori	0xFF, r0, r10
	jmp	[lp]

/* void ext2_io_w(u16 adr, u8 dat); */
_ext2_io_w:
	jmp	[lp]

/* CD interface handlers are C code, which keeps the countdown out of reach
 * of the 7up handler, and they can raise IRQ2. Poll right after them. */
	.global	_cd_io_r
	.global	_cd_io_w
_cd_io_r:
	add	-4, sp
	st.w	lp, 0[sp]
	mov	r29, r7			/* PC and Y of the interpreter */
	mov	r24, r8
	jal	_ext1_io_r
	movhi	hi(_cd_copy_cycles), r0, r12
	ld.w	lo(_cd_copy_cycles)[r12], r11
	cmp	0, r11
	be	1f
	st.w	r0, lo(_cd_copy_cycles)[r12]
	shl	r21, r11		/* as timer_charge does */
	sub	r11, r20
	br	1f
_cd_io_w:
	add	-4, sp
	st.w	lp, 0[sp]
	jal	_ext1_io_w
1:	ld.w	0[sp], lp
	add	4, sp
	mov	r10, r12
	ld.b	LOW_CPU+0x11[r0], r11
	andi	1, r11, r0
	be	2f
	mov	1, r11
	st.b	r11, LOW_KICK[r0]
2:	mov	lp, r13
	jal	_cpu_kick_check
	mov	r12, r10
	jmp	[r13]
