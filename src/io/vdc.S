#include "low.h"

#ifndef DET
#define DET 0
#endif

	.section .text
	.balign	16
	.balign	1024	/* see RT_PAD */

vdc_start:

#define LVL_7UPEMU 12
#define VDC_BASE 0x400
#define LVL_TIMER 9
#define RCR_FIRST (0x40 + 259)	/* FIRST in vdcline.c */

	.global	_vdc_init
	.global	_vdc_io_r
	.global	_vdc_io_w
	.global	_vdc_io_w_now
	.global	_vdc_w_sel, _vdc_w_lo, _vdc_w_hi, _vdc_w_pair, _vdc_w_both
	.global	_vdc_text, _vdc_text_end
	.global	_vdc_flags, _vdc_regbuf

#define FLAGS	LOW_VDC
#define REG	LOW_VDC+1
#define STEP	LOW_VDC+2
#define REGBUF	LOW_VDC+4
	.set	_vdc_flags, FLAGS
	.set	_vdc_regbuf, REGBUF

_vdc_steps:
	.short	1,32,64,128

/* Code ranges where r20 holds the guest countdown (start, end). */
	.balign	16
_kick_ranges:
	.long	_cpu_live, _cpu_live_end
	.long	_cpu_live2, _cpu_live2_end
	.long	_cpu_kick_live, _cpu_kick_live_end
	.long	_mem_text, _mem_text_end
#if DET
	.long	_vdc_text, _vdc_text_end
#else
	.long	_vdc_text, vdc_w_line
#endif
	.long	_vce_text, _vce_text_end
	.long	_psg_text, _psg_text_end
#if JIT
	.long	_jit_live, _jit_live_end
	.long	_jit_cache, _jit_cache_end
	.long	_jit_live2, _jit_live2_end
#endif
#if !DET
	.long	vdc_w_line_end, _vdc_text_end
	.long	_vdc_wait_live, _vdc_wait_live_end
#endif
	.long	0

/* The PC-FX timer: the display is RASTER_LEAD lines before the first split. */
_vdc_late_handler:
	addi	-16, sp, sp
	st.w	r10, 0[sp]
	st.w	r11, 4[sp]
	st.w	r12, 8[sp]
	st.w	r13, 12[sp]
	out.h	r0, TIMER_CONTROL[r0]
	ld.b	LOW_WARN[r0], r10
	st.b	r10, LOW_RP_LATE[r0]
	jr	irq_kick

_vdc_irq_handler:
	addi	-16, sp, sp
	st.w	r10, 0[sp]
	st.w	r11, 4[sp]
	st.w	r12, 8[sp]
	st.w	r13, 12[sp]

	in.h	VDC_BASE[r0], r10	/* acknowledges */
	andi	4, r10, r0
	be	1f

	/* Raster: replay the next split of the guest (vdcline.c). The 7up
	 * latches BYR and BXR some 270 clocks after the interrupt, which we
	 * may or may not beat. So this is the interrupt of the line before:
	 * let its latch pass, then there is a whole line to write in. */
	ld.w	LOW_RP_NEXT[r0], r11
	mov	6, r13
	st.b	r13, LOW_RP_STARTED[r0]
3:	add	8, r11
	st.w	r11, LOW_RP_NEXT[r0]
	ld.h	0[r11], r12
	mov	6, r13
	out.h	r13, VDC_BASE[r0]
	out.h	r12, VDC_BASE+4[r0]
	ld.h	-2[r11], r12
	cmp	0, r12
	bge	5f
	/* Only BXR changes. Some effects do this on every line, so skip the
	 * rest. The code replaces part of the wait. */
	ld.h	-6[r11], r12
	ld.h	LOW_RP_DISP[r0], r13
	cmp	r12, r13
	bne	5f
	movea	32, r0, r12
2:	add	-1, r12
	bne	2b
	ld.h	-4[r11], r12
	mov	7, r13
	out.h	r13, VDC_BASE[r0]
	out.h	r12, VDC_BASE+4[r0]
	br	6f
5:	movea	40, r0, r12
2:	add	-1, r12
	bne	2b
	/* r13 = lines missed if we are very late. The line counter has to
	 * make up for them. */
	in.h	0x300[r0], r13
	shl	18, r13
	ld.h	LOW_RP_BASE[r0], r12
	shr	23, r13
	sub	r12, r13
	ld.h	-8[r11], r12
	addi	-RCR_FIRST, r12, r0
	be	7f
	sub	r12, r13
8:	cmp	0, r13
	blt	9f
	addi	-240, r13, r0
	blt	2f
9:	mov	0, r13		/* on time or VSR has changed */
2:	ld.h	-2[r11], r12
	cmp	0, r12
	blt	2f
	add	r13, r12
	mov	8, r13
	out.h	r13, VDC_BASE[r0]
	out.h	r12, VDC_BASE+4[r0]
2:	ld.h	-4[r11], r12
	mov	7, r13
	out.h	r13, VDC_BASE[r0]
	out.h	r12, VDC_BASE+4[r0]
	ld.h	-6[r11], r12
	st.h	r12, LOW_RP_DISP[r0]
	ld.h	REGBUF+10[r0], r13
	andi	0xFF30, r13, r13
	or	r13, r12
	ori	0x0C, r12, r12
	mov	5, r13
	out.h	r13, VDC_BASE[r0]
	out.h	r12, VDC_BASE+4[r0]
6:	/* Did the display pass the next one already? */
	in.h	0x300[r0], r13
	shl	18, r13
	ld.h	LOW_RP_BASE[r0], r12
	shr	23, r13
	sub	r12, r13
	addi	-RCR_FIRST, r13, r0
	bge	2f		/* the picture has yet to start */
	ld.h	0[r11], r12
	cmp	r12, r13
	blt	2f
	in.h	VDC_BASE[r0], r12	/* its interrupt may be pending */
	or	r12, r10
	br	3b
	/* The first entry is for line 0 of the picture. If interrupts were off for long, as for a command to
	 * the drive, the picture is well under way and must not start over. */
7:	addi	-0x3F, r13, r13
	br	8b
2:	ld.b	REG[r0], r12
	out.h	r12, VDC_BASE[r0]
1:	andi	0x3B, r10, r10
	be	4f

	andi	0x20, r10, r0
	be	1f
	/* VBlank: rewind the replay, to the latest frame if there is one. */
	ld.w	LOW_RP_LIVE[r0], r11
	ld.b	LOW_RP_READY[r0], r12
	cmp	0, r12
	be	2f
	ld.w	LOW_RP_SPARE[r0], r12
	st.w	r11, LOW_RP_SPARE[r0]
	mov	r12, r11
	st.w	r11, LOW_RP_LIVE[r0]
	st.b	r0, LOW_RP_READY[r0]
2:	st.w	r11, LOW_RP_NEXT[r0]
	st.b	r0, LOW_RP_STARTED[r0]
	/* Have the timer warn a guest that is late for the first split. Its
	 * ticks are 15 clocks, 91 to a line, so it comes a little early. */
	/* But if the guest was interrupted (2) and has yet to notice, it still has to set
	 * its raster clock ahead, or the scroll of the status bar gets recorded for the top. */
	ld.b	LOW_RP_LATE[r0], r12
	cmp	1, r12
	bne	3f
	st.b	r0, LOW_RP_LATE[r0]
3:	out.h	r0, TIMER_CONTROL[r0]
	ld.h	8[r11], r12
	ld.h	LOW_RP_TOP[r0], r13
	addi	-0x3FF, r12, r0
	be	2f
	add	r13, r12
	ble	2f
	shl	3, r12		/* times 88. MUL would change r30. */
	mov	r12, r13
	shl	1, r13
	add	r13, r12
	shl	2, r13
	add	r13, r12
	out.h	r12, TIMER_PERIOD[r0]
	mov	3, r12
	out.h	r12, TIMER_CONTROL[r0]
2:	ld.h	2[r11], r12
	st.h	r12, LOW_RP_DISP[r0]
	ld.h	REGBUF+10[r0], r13
	andi	0xFF30, r13, r13
	or	r13, r12
	ori	0x0C, r12, r12
	mov	5, r13
	out.h	r13, VDC_BASE[r0]
	out.h	r12, VDC_BASE+4[r0]
	ld.h	0[r11], r12
	mov	6, r13
	out.h	r13, VDC_BASE[r0]
	out.h	r12, VDC_BASE+4[r0]
	ld.b	REG[r0], r12
	out.h	r12, VDC_BASE[r0]

	/* 7up runs in real time. Limit VBlank to one per guest frame
	 * (1365 master clocks x 263 lines / 3), without delaying other
	 * sources. A slow interpreter can span many physical refreshes.
	 * If the guest is still inside its frame, latch the VBlank for
	 * cpu_event to deliver at the frame deadline. */
	mov	1, r12
	st.b	r0, LOW_PAD_VALID[r0]
#if !DET
	jr	vdc_sat_vblank
vdc_sat_vblank_done:
#endif
	ld.b	LOW_CPU+36[r0], r13 /* frame_ready */
	cmp	0, r13
	bne	5f
	st.b	r12, LOW_CPU+38[r0] /* vblank_latched */
	andi	0x1F, r10, r10
	be	4f
	br	1f
5:	st.b	r0, LOW_CPU+36[r0]
	st.b	r12, LOW_CPU+37[r0] /* frame_restart */
	/* The guest may not want to know. */
	ld.b	REGBUF+10[r0], r13
	ld.b	LOW_BLANK_WAS[r0], r12
	xor	r12, r13
	andi	8, r13, r0
	bne	1f
	andi	0x1F, r10, r10
	be	5f
1:	ld.b	LOW_CPU+0x11[r0], r12
	ori	2, r12, r12 /* IRQ_IRQ1 */
	st.b	r12, LOW_CPU+0x11[r0]
	ld.b	FLAGS[r0], r12
	or	r12, r10
	st.b	r10, FLAGS[r0]
irq_kick:
5:
	/* Make the guest notice at its next instruction or block. If the
	 * countdown is live in r20, end the span here: SPAN - r20, the time
	 * elapsed, must not change. Otherwise leave a note. */
	stsr	eipc, r11
	movhi	hi(_cpu_wait_test), r0, r12
	movea	lo(_cpu_wait_test), r12, r12
	cmp	r12, r11
	bl	1f
	movhi	hi(_cpu_wait_end), r0, r13
	movea	lo(_cpu_wait_end), r13, r13
	cmp	r13, r11
	bnl	1f
	ldsr	r12, eipc
	br	3f
1:	ld.b	LOW_RUN[r0], r10
	cmp	0, r10
	be	3f
	movhi	hi(_kick_ranges), r0, r10
	movea	lo(_kick_ranges), r10, r10
1:	ld.w	0[r10], r12
	cmp	0, r12
	be	3f
	ld.w	4[r10], r13
	add	8, r10
	cmp	r12, r11
	bl	1b
	cmp	r13, r11
	bnl	1b
	ld.w	LOW_CPU+32[r0], r12
	sub	r20, r12
	st.w	r12, LOW_CPU+32[r0]
	mov	0, r20
	br	4f
3:	mov	1, r12
	st.b	r12, LOW_KICK[r0]
4:
	ld.w	12[sp], r13
	ld.w	8[sp], r12
	ld.w	4[sp], r11
	ld.w	0[sp], r10
	addi	16, sp, sp
	reti

/* Reading the word port only advances VRR when register 2 is
 * selected. Peek under selector 0 for low bytes, then restore it. */
	.org	vdc_start + 0x306	/* ends where _vdc_hot starts */
_vdc_text:
_vdc_io_r:
	shl	31, r6
	bnc	1f
	bne	2f
	stsr	psw, r13	/* the 7up handler selects REG when it returns */
	ori	0x1000, r13, r12
	ldsr	r12, psw
	out.h	r0, VDC_BASE[r0]
	in.h	VDC_BASE+4[r0], r10
	ld.b	REG[r0], r11
	out.h	r11, VDC_BASE[r0]
	ldsr	r13, psw
	andi	0xFF, r10, r10
	jmp	[lp]
2:
	in.h	VDC_BASE+4[r0], r10
	shr	8, r10
	ld.b	REG[r0], r11
	cmp	2, r11
	bne	3f
	ld.h	REGBUF+2[r0], r11
	ld.h	STEP[r0], r12
	add	r12, r11
	st.h	r11, REGBUF+2[r0]
	bn	vdc_marr_far		/* bit 15: see _vdc_marr_low */
3:	jmp	[lp]

/* Status/zero */
1:
	bne	1f
/* Status */
#if DET
	ld.b	FLAGS[r0], r10
	st.b	r0, FLAGS[r0]
	ld.b	LOW_CPU+0x11[r0], r12
	andi	~2, r12, r12 /* IRQ_IRQ1 */
	st.b	r12, LOW_CPU+0x11[r0]
	jmp	[lp]
#else
	/* The 7up's own status belongs to the handler, which passes on what
	 * the guest should see. */
	ld.b	FLAGS[r0], r10
	cmp	0, r20
	blt	vdc_status_late
	cmp	0, r10
	bne	vdc_some_far
	jmp	[lp]
#endif
/* Zero */
1:
	mov	r0, r10
	jmp	[lp]

/* void vdc_io_w(u16 adr, u8 dat); */
_vdc_io_w:
	shl	31, r6
	bnc	1f
#if DET
	be	_vdc_w_lo
	br	_vdc_w_hi
#else
	jr	_vdc_w_wait
#endif
1:	be	_vdc_w_sel
	jmp	[lp]

/* The same without a wait, for the BIOS */
_vdc_io_w_now:
	shl	31, r6
	bnc	1f
	be	_vdc_w_lo
	br	_vdc_w_hi
1:	be	_vdc_w_sel
	jmp	[lp]

/* Rare cases, in late.S */
vdc_marr_far:
	jr	_vdc_marr_new
#if !DET
vdc_some_far:
	jr	_status_some
#endif
vdc_marr_low_far:
	jr	_vdc_marr_low

#if !DET
/* VWR selected while the 7up still has the preceding table. */
vdc_pattern_check:
	cmp	2, r7
	bne	1f
	ld.b	LOW_SAT_WAIT[r0], r1
	cmp	0, r1
	be	1f
	jr	vdc_pattern
1:	jmp	[lp]
#endif

/* Loops that copy to VRAM run through all of this up to _vdc_hot_end. It has to
 * stay together: jit.c keeps such loops out of the same cache lines. */
	.global	_vdc_hot, _vdc_hot_end
	.org	vdc_start + 0x3B2	/* its place in the instruction cache */
_vdc_hot:
#if JIT
/* Load through the zero page pointer at host address r12: (zp),Y and (zp).
 * Kept out of line because fetching code costs more than the calls: the
 * 1 KiB instruction cache rarely holds a whole block for its next run.
 * _rt_ldy adds Y to a pointer in r10, and
 * _rt_ld takes the guest address in r10, sign-extended to 32 bits (up to 255
 * past $7FFF is fine). All return the byte in r10, zero-extended, with the
 * host Z flag, and clobber r11 (I/O: r1, r6-r12, r14-r19). */
	.global	_rt_ldiy, _rt_ldind, _rt_ld, _rt_ldy, _rt_ldwy
/* (zp),Y with the pointer in the middle of the word in r10 */
	.balign	4
_rt_ldwy:
	shl	8, r10
	sar	16, r10
	br	_rt_ldy
	.balign	4
_rt_ldind:
	ld.b	1[r12], r10
	ld.b	0[r12], r11
	shl	8, r10
	andi	0xFF, r11, r11
	or	r11, r10
	br	_rt_ld
	.balign	4
_rt_ldiy:
	ld.b	1[r12], r10
	ld.b	0[r12], r11
	shl	8, r10
	andi	0xFF, r11, r11
	or	r11, r10
_rt_ldy:
	add	r24, r10
_rt_ld:
	mov	r10, r11
	sar	13, r11
	shl	2, r11
	ld.w	LOW_JRD[r11], r11
	add	r11, r10
	cmp	1, r11
	be	1f
	ld.b	0[r10], r10
	andi	0xFF, r10, r10
	jmp	[lp]
	.global	_rt_ld_io	/* I/O, r10 = address + 1 */
_rt_ld_io:
1:	add	-8, sp
	st.w	lp, 0[sp]
	st.w	r13, 4[sp]	/* see vdc_w_both */
	add	-1, r10
#if PCE_CD_MEMORY == 2
	andi	0xFFFF, r10, r6
	jal	_mem_r8			/* may be the Arcade Card */
#else
	andi	0x1FFF, r10, r10
	jal	_mem_r8_io
#endif
	ld.w	4[sp], r13
	ld.w	0[sp], lp
	add	8, sp
	andi	0xFF, r10, r10
	jmp	[lp]

#endif

/* The entries below take the data in r7 and clobber r1, r7, r10. */
	.balign	4
_vdc_w_sel:
	andi	0x1F, r7, r7
	st.b	r7, REG[r0]	/* first, for the 7up handler */
	out.h	r7, VDC_BASE[r0]
#if !DET
	br	vdc_pattern_check
#else
	jmp	[lp]
#endif

/* MARR, VWR and LENR have high-byte side effects. */
	.balign	4
_vdc_w_lo:
	ld.b	REG[r0], r10
	cmp	2, r10
	be	1f
	shl	1, r10
	st.b	r7, REGBUF[r10]
	be	3f		/* MAWR */
	cmp	2, r10
	be	vdc_marr_low_far
#if DET
	xori	36, r10, r0
	be	2f
#endif
#if !DET
	addi	-10, r10, r1
	cmp	6, r1
	bnh	vdc_w_line
	addi	-30, r10, r1
	cmp	8, r1
	bnh	vdc_w_dma_lo
#endif
3:	ld.h	REGBUF[r10], r1
	out.h	r1, VDC_BASE+4[r0]
2:	jmp	[lp]
1:	st.b	r7, REGBUF+4[r0]
	jmp	[lp]

/* The low byte is in r13, the high byte in r7. */
	.balign	4
_vdc_w_both:
	andi	0xFF, r13, r13
	shl	8, r7
	or	r13, r7
/* Both bytes at once, r7 = 16-bit value. */
_vdc_w_pair:
	ld.b	REG[r0], r10
	cmp	2, r10
	bne	5f
	/* A load waits for all writes before it, and the port is slow. So load first. */
4:	ld.h	REGBUF[r0], r10
	ld.h	STEP[r0], r1
	st.h	r7, REGBUF+4[r0]
	out.h	r7, VDC_BASE+4[r0]
	/* VWR advances MAWR by the CR step, */
	add	r1, r10
	st.h	r10, REGBUF[r0]
	jmp	[lp]
	.balign	4
_vdc_w_hi:
	ld.b	REG[r0], r10
	cmp	2, r10
	bne	6f
	st.b	r7, REGBUF+5[r0]
	ld.h	REGBUF+4[r0], r7
	br	4b
6:	shl	1, r10
	st.b	r7, REGBUF+1[r10]
	ld.h	REGBUF[r10], r7
	br	1f
5:	shl	1, r10
	st.h	r7, REGBUF[r10]
1:	be	7f		/* MAWR, the flags are still those of SHL */
#if !DET
	addi	-10, r10, r1
	cmp	6, r1
	bnh	vdc_w_line
	addi	-30, r10, r1
	cmp	8, r1
	bnh	vdc_w_dma_hi
#endif
	out.h	r7, VDC_BASE+4[r0]
	cmp	2, r10
	be	2f
	cmp	10, r10
	bne	3f
	/* CR bits 11-12 control both address counters. */
	shr	10, r7
	andi	6, r7, r7
	movhi	hi(_vdc_steps), r7, r7
	ld.h	lo(_vdc_steps)[r7], r7
	st.h	r7, STEP[r0]
3:	jmp	[lp]
2:	/* and the prefetch after setting MARR advances MARR. */
	ld.h	STEP[r0], r1
	add	r1, r7
	st.h	r7, REGBUF+2[r0]
	jmp	[lp]
	.balign	4
7:	out.h	r7, VDC_BASE+4[r0]
	jmp	[lp]
_vdc_hot_end:

/* _vdc_w_pair after reading both bytes of the data port, which is a word of VRAM if VWR is
 * selected. Clobbers r11 too. */
	.global	_vdc_copy
_vdc_copy:
	in.h	VDC_BASE+4[r0], r7
	ld.b	REG[r0], r11
	cmp	2, r11
	bne	1f
	ld.h	REGBUF+2[r0], r11
	ld.h	STEP[r0], r10
	add	r10, r11
	st.h	r11, REGBUF+2[r0]
	bn	vdc_copy_marr_far
1:	jr	_vdc_w_pair

#if !DET
/* DCR, SOUR, DESR, LENR or DVSSR: the 7up does none of these transfers on its own, see dma_write in vdcline.c. Which byte it
 * was goes along with the register. */
vdc_w_dma_lo:
	ori	0x200, r10, r10
	br	vdc_w_line
vdc_w_dma_hi:
	ori	0x400, r10, r10
/* CR, RCR, BXR or BYR, r10 = register * 2. Nothing that callers need lives
 * in r6-r19: stores to the CD ports go through C as well.
 * This passes on the countdown, so it is left out of _kick_ranges. There the 7up handler or the timer would end
 * the span between the copy to r7 and the call, and the write came out at a line far too early. In Valis that gave
 * a frame one split too many. The next one looked different from it then, and its status bar moved a frame late. */
vdc_w_line:
	add	-4, sp
	st.w	lp, 0[sp]
	mov	r10, r6
	shr	1, r6
	mov	r20, r7
	ld.h	LOW_JIT_LATE[r0], r8
	st.h	r0, LOW_JIT_LATE[r0]
	mov	lp, r9			/* for jit_late_at */
	jal	_vdc_line_write
	ld.w	0[sp], lp
	add	4, sp
	cmp	0, r10
	blt	1f
	sub	r10, r20
	jr	_cpu_kick_check
1:	jr	_cpu_force_event
vdc_w_line_end:
#endif

#if !DET
/* If the transfer touches a sprite pattern that the 7up is drawing now,
 * let the 7up take the new table first. Otherwise a pose can change size,
 * position or palette in mid-picture.
 * Only r1, r7 and r10 are scratch here. */
vdc_pattern:
	ld.h	REGBUF[r0], r7
	andi	0x7FFF, r7, r7
	shr	6, r7
	mov	r7, r1
	shr	3, r1
	ld.b	LOW_PAT_LIVE[r0], r10
	add	r10, r1
	ld.b	LOW_PATTERNS[r1], r10
	andi	7, r7, r7
	shr	r7, r10
	andi	1, r10, r0
	be	2f
1:	ld.b	LOW_SAT_WAIT[r0], r10
	cmp	0, r10
	bne	1b
	st.b	r0, LOW_CPU+38[r0]	/* this VBlank belongs to the current guest frame */
2:	jmp	[lp]

vdc_sat_vblank:
	st.b	r0, LOW_SAT_WAIT[r0]
	ld.b	LOW_PAT_READY[r0], r12
	cmp	0, r12
	be	2f
	st.b	r0, LOW_PAT_READY[r0]
	ld.b	LOW_PAT_LIVE[r0], r12
	xori	64, r12, r12
	st.b	r12, LOW_PAT_LIVE[r0]
2:	mov	1, r12
	jr	vdc_sat_vblank_done

/* Same check for a TIA stream into VWR, in case it starts before a live
 * sprite cell and runs into it. Preserves r6, r8 and restores r12 = LOW_VDC. */
vdc_tia_wait:
	ld.h	4[r12], r10		/* MAWR */
	ld.h	2[r12], r11		/* STEP */
	mov	r8, r13
	shr	1, r13			/* words */
	ld.b	LOW_PAT_LIVE[r0], r1
	cmp	1, r11
	bne	4f
	mov	r10, r14
	andi	63, r10, r10
	add	r10, r13
	addi	63, r13, r13
	shr	6, r13			/* cell count */
	andi	0x7FFF, r14, r14
	shr	6, r14			/* first cell */
3:	mov	r14, r12
	shr	3, r12
	add	r1, r12
	ld.b	LOW_PATTERNS[r12], r12
	andi	7, r14, r11
	shr	r11, r12
	andi	1, r12, r0
	bne	6f
	add	1, r14
	andi	511, r14, r14
	add	-1, r13
	bne	3b
	movea	LOW_VDC, r0, r12
	jr	vdc_tia_go
4:	andi	0x7FFF, r10, r14
	shr	6, r14
	mov	r14, r12
	shr	3, r12
	add	r1, r12
	ld.b	LOW_PATTERNS[r12], r12
	andi	7, r14, r14
	shr	r14, r12
	andi	1, r12, r0
	bne	6f
	add	r11, r10
	add	-1, r13
	bne	4b
	movea	LOW_VDC, r0, r12
	jr	vdc_tia_go
6:	ld.b	LOW_SAT_WAIT[r0], r10
	cmp	0, r10
	bne	6b
	st.b	r0, LOW_CPU+38[r0]
	movea	LOW_VDC, r0, r12
	jr	vdc_tia_go
#endif

/* TIA alternates low/high ports. Stream complete VWR pairs only if
 * the entire source is direct mapped in one bank. Return 0 to fall
 * back to byte accesses for odd lengths, I/O or bank crossings. */
	.global	_vdc_try_tia
_vdc_try_tia:
	mov	r0, r10
	andi	0x1FFF, r7, r14
	shr	13, r7
	shl	2, r7
	movhi	hi(_g_mprmap), r7, r7
	ld.w	lo(_g_mprmap)[r7], r7
	cmp	0, r7
	bne	9f
	addi	-0x404, r14, r14
	be	2f		/* VCE data */
	addi	0x402, r14, r0
	bne	9f
	movea	LOW_VDC, r0, r12
	ld.b	1[r12], r11
	cmp	2, r11
	bne	9f
2:
	cmp	0, r8
	be	9f
	andi	1, r8, r0
	bne	9f
	andi	0x1FFF, r6, r11
	mov	r11, r13
	add	r8, r13
	addi	-8192, r13, r13
	bgt	9f
	shr	13, r6
	shl	2, r6
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
	cmp	0, r6
	be	9f
	add	r11, r6
	cmp	0, r14
	bne	2f
	jr	_vce_tia
2:
#if !DET
	ld.b	LOW_SAT_WAIT[r0], r10
	cmp	0, r10
	be	vdc_tia_go
	jr	vdc_tia_wait
vdc_tia_go:
#endif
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

vdc_copy_marr_far:
	jr	_vdc_copy_marr

#if !DET
/* A read of the status with an event due in the same instruction. If it is a raster interrupt, the read takes the
 * flag. At high speed the CPU has already decided to take the interrupt by then, and the handler finds
 * no flag. So the request stays, with a bit that no read shows. At low speed the decision is after the read. */
vdc_status_late:
	stsr	psw, r13
	ori	0x1000, r13, r12
	ldsr	r12, psw
	ld.b	LOW_DUE[r0], r11
	cmp	0, r11
	bne	vdc_status_due		/* the end of a transfer comes after the read */
	ld.w	LOW_CPU+32[r0], r11	/* span */
	sub	r20, r11
	ld.w	LOW_CPU+44[r0], r12	/* raster_left */
	sub	r12, r11		/* cycles since it was due */
	ld.b	LOW_CPU+14[r0], r1	/* speed */
	ld.b	FLAGS[r0], r10
	cmp	0, r1
	mov	1, r1
	bne	1f
	mov	7, r1
1:	cmp	r1, r11
	blt	vdc_status
	ori	4, r10, r10
	movhi	0x4000, r12, r12	/* as cpu_event does */
	st.w	r12, LOW_CPU+44[r0]
	cmp	1, r1
	bne	vdc_status
	andi	4, r27, r0		/* I */
	bne	vdc_status
	ld.b	LOW_CPU+0x10[r0], r12
	andi	2, r12, r0
	bne	vdc_status
	movea	0x80, r0, r12
	st.b	r12, FLAGS[r0]
	ld.b	LOW_CPU+0x11[r0], r12
	ori	2, r12, r12
	st.b	r12, LOW_CPU+0x11[r0]
	andi	0x3F, r10, r10
	ldsr	r13, psw
	jmp	[lp]
vdc_status_due:
	ld.b	FLAGS[r0], r10
vdc_status:
	jr	_status_take
#endif
_vdc_text_end:

/* void vdc_init(void); */
_vdc_init:
	add	-4, sp
	st.w	lp, 0[sp]

#if !DET
	jal	_vdc_line_reset
	/* Setup the 7up-A IRQ handler */
	movhi	hi(_vdc_irq_handler), r0, r7
	mov	LVL_7UPEMU, r6
	movea	lo(_vdc_irq_handler), r7, r7
	jal	_irq_set_raw_handler
	mov	LVL_7UPEMU, r6
	jal	_irq_level_enable
	movhi	hi(_vdc_late_handler), r0, r7
	mov	LVL_TIMER, r6
	movea	lo(_vdc_late_handler), r7, r7
	jal	_irq_set_raw_handler
	mov	LVL_TIMER, r6
	jal	_irq_level_enable
#endif

	ld.w	0[sp], lp
	add	4, sp
	jmp	[lp]
