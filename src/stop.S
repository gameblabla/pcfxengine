/* What to do when the program cannot go on: keep all registers and show them, see stop.c. Shared with src/hwtest.
 *
 * The BIOS sends the CPU to places in RAM for a division by zero, an FPU error, an NMI or an exception in a handler, TRAP
 * 16-31, and illegal opcodes. Its own code there never returns, so without this the picture just stays as it is while the
 * drive plays on. */
#include "low.h"
	.section .text
	.balign	4
	.global	_stop_exception, _stop_vblank, _stop_nmi

	/* A console raises an NMI now and then, seen twice right after a load from an address that is not a multiple of its size
	 * (Fray stopped in _rt_stx). We make such loads all the time, as the CPU ignores the lower bits. The load is complete by
	 * then, so count it and go on. An exception in a handler comes here too, with another code. */
_stop_nmi:
	st.w	r1, LOW_NMI+8[r0]
	stsr	ecr, r1
	shr	16, r1
	xori	0xFFD0, r1, r1
	bne	1f
	ld.w	LOW_NMI[r0], r1
	add	1, r1
	st.w	r1, LOW_NMI[r0]
	stsr	fepc, r1
	st.w	r1, LOW_NMI+4[r0]
	ld.w	LOW_NMI+8[r0], r1
	reti
1:	ld.w	LOW_NMI+8[r0], r1

	/* The registers to LOW_STOP, without a stack, as sp may be what is wrong */
_stop_exception:
	st.w	r1, LOW_STOP+4[r0]
	mov	1, r1
stop_all:
	st.w	r1, LOW_STOP[r0]		/* kind, see stop.c */
	.irp	n, 2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
	st.w	r\n, LOW_STOP+4*\n[r0]
	.endr
	stsr	ecr, r10
	st.w	r10, LOW_STOP+128[r0]
	stsr	eipc, r10
	st.w	r10, LOW_STOP+132[r0]
	stsr	eipsw, r10
	st.w	r10, LOW_STOP+136[r0]
	stsr	fepc, r10
	st.w	r10, LOW_STOP+140[r0]
	stsr	fepsw, r10
	st.w	r10, LOW_STOP+144[r0]
	stsr	psw, r10
	st.w	r10, LOW_STOP+148[r0]
	ori	0x1000, r10, r10
	ldsr	r10, psw
	movea	LOW_STOP_STACK, r0, sp
	jal	_stop_show
1:	halt
	br	1b

	/* VBlank of 7up-B. If the field before asked for it, show the program that is interrupted here, with its registers. */
_stop_vblank:
	st.w	r1, LOW_STOP+4[r0]
	ld.b	LOW_STOP_ASK[r0], r1
	cmp	0, r1
	bne	stop_all
	ld.w	LOW_STOP+4[r0], r1
	addi	-76, sp, sp
	st.w	r1, 0[sp]
	st.w	r6, 4[sp]
	st.w	r7, 8[sp]
	st.w	r8, 12[sp]
	st.w	r9, 16[sp]
	st.w	r10, 20[sp]
	st.w	r11, 24[sp]
	st.w	r12, 28[sp]
	st.w	r13, 32[sp]
	st.w	r14, 36[sp]
	st.w	r15, 40[sp]
	st.w	r16, 44[sp]
	st.w	r17, 48[sp]
	st.w	r18, 52[sp]
	st.w	r19, 56[sp]
	st.w	r30, 60[sp]
	st.w	lp, 64[sp]
	jal	_ui_vdc_irq_handler
	ld.w	64[sp], lp
	ld.w	60[sp], r30
	ld.w	56[sp], r19
	ld.w	52[sp], r18
	ld.w	48[sp], r17
	ld.w	44[sp], r16
	ld.w	40[sp], r15
	ld.w	36[sp], r14
	ld.w	32[sp], r13
	ld.w	28[sp], r12
	ld.w	24[sp], r11
	ld.w	20[sp], r10
	ld.w	16[sp], r9
	ld.w	12[sp], r8
	ld.w	8[sp], r7
	ld.w	4[sp], r6
	ld.w	0[sp], r1
	addi	76, sp, sp
	reti
