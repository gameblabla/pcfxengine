/* Copies for the BIOS, the disc, ADPCM RAM and block transfers. Outside the Arcade build this is linked last, so it moves nothing else
 * in the instruction cache. It is not in _kick_ranges (vdc.S), so C code can use it, and code with a live
 * countdown has to call _cpu_kick_check after it.
 *
 * Going from one page of the DRAM (2 KiB) to another takes 3 clocks, and so did each load and each store of a loop
 * that takes turns. So load eight words, then store them. */
	.section .text
	.balign	32

/* void copy_up(u8 *to, const u8 *from, u32 n); */
/* Ascending, also if both overlap: what was stored may be read again, as with TII. Clobbers r6-r17. */
	.global	_copy_up
_copy_up:
	addi	-16, r8, r0
	blt	copy_bytes
	mov	r6, r9
	sub	r7, r9
	addi	-32, r9, r0
	bnc	copy_near		/* the target is less than 32 bytes further on */
	br	2f
1:	ld.b	0[r7], r10
	add	-1, r8
	add	1, r7
	st.b	r10, 0[r6]
	add	1, r6
2:	andi	3, r6, r0
	bne	1b
	andi	3, r7, r9
	bne	copy_shifted
	addi	-32, r8, r8
	blt	4f
3:	ld.w	0[r7], r10
	ld.w	4[r7], r11
	ld.w	8[r7], r12
	ld.w	12[r7], r13
	ld.w	16[r7], r14
	ld.w	20[r7], r15
	ld.w	24[r7], r16
	ld.w	28[r7], r17
	addi	32, r7, r7
	st.w	r10, 0[r6]
	st.w	r11, 4[r6]
	st.w	r12, 8[r6]
	st.w	r13, 12[r6]
	st.w	r14, 16[r6]
	st.w	r15, 20[r6]
	st.w	r16, 24[r6]
	st.w	r17, 28[r6]
	addi	32, r6, r6
	addi	-32, r8, r8
	bge	3b
4:	addi	28, r8, r8
	blt	6f
5:	ld.w	0[r7], r10
	add	4, r7
	st.w	r10, 0[r6]
	add	4, r6
	add	-4, r8
	bge	5b
6:	add	4, r8
copy_bytes:
	cmp	0, r8
	be	9f
8:	ld.b	0[r7], r10
	add	1, r7
	add	-1, r8
	st.b	r10, 0[r6]
	add	1, r6
	cmp	0, r8
	bne	8b
9:	jmp	[lp]

/* One or two bytes further on: that fills memory with them. */
copy_near:
	cmp	1, r9
	ld.b	0[r7], r10
	be	1f
	cmp	2, r9
	bne	copy_bytes
	ld.b	1[r7], r11
	br	2f
1:	mov	r10, r11
2:	andi	0xFF, r10, r10
	shl	8, r11
	andi	0xFFFF, r11, r11
	or	r11, r10
	mov	r10, r11
	shl	16, r11
	or	r11, r10
	br	4f
3:	st.b	r10, 0[r6]
	add	1, r6
	mov	r10, r11
	shr	8, r10
	shl	24, r11
	or	r11, r10
	add	-1, r8
4:	andi	3, r6, r0
	bne	3b
	addi	-16, r8, r8
	blt	6f
5:	st.w	r10, 0[r6]
	st.w	r10, 4[r6]
	st.w	r10, 8[r6]
	st.w	r10, 12[r6]
	addi	16, r6, r6
	addi	-16, r8, r8
	bge	5b
6:	addi	16, r8, r8
	be	9f
7:	st.b	r10, 0[r6]
	add	1, r6
	mov	r10, r11
	shr	8, r10
	shl	24, r11
	or	r11, r10
	add	-1, r8
	bne	7b
9:	jmp	[lp]

/* The source is not at the same place in its words. Shifts take the count modulo 32. */
	.balign	4
copy_shifted:
	sub	r9, r7			/* only load from aligned addresses, see EMULATION.md on NMIs */
	shl	3, r9
	mov	0, r12
	sub	r9, r12
	ld.w	0[r7], r10
	addi	-16, r8, r8
	blt	2f
1:	ld.w	4[r7], r11
	ld.w	8[r7], r13
	ld.w	12[r7], r15
	ld.w	16[r7], r17
	shr	r9, r10
	mov	r11, r14
	shl	r12, r14
	or	r14, r10
	shr	r9, r11
	mov	r13, r14
	shl	r12, r14
	or	r14, r11
	shr	r9, r13
	mov	r15, r14
	shl	r12, r14
	or	r14, r13
	shr	r9, r15
	mov	r17, r14
	shl	r12, r14
	or	r14, r15
	st.w	r10, 0[r6]
	st.w	r11, 4[r6]
	st.w	r13, 8[r6]
	st.w	r15, 12[r6]
	mov	r17, r10
	addi	16, r7, r7
	addi	16, r6, r6
	addi	-16, r8, r8
	bge	1b
2:	addi	16, r8, r8
	shr	3, r9
	add	r9, r7
	br	copy_bytes

/* The end of mem_try_tii for more than a few bytes: r6 = from, r7 = to */
	.global	_mem_tii_long
_mem_tii_long:
	add	-4, sp
	st.w	lp, 0[sp]
	mov	r6, r10
	mov	r7, r6
	mov	r10, r7
	jal	_copy_up
	jal	_cpu_kick_check
	mov	1, r10
	ld.w	0[sp], lp
	add	4, sp
	jmp	[lp]

/* void fill32(void *to, u32 value, u32 bytes): memset32 of the library needs 9 clocks for
 * each word. This one needs 2 to 3. */
	.global	_fill32
	.balign	8
_fill32:
	shr	2, r8			/* words */
	be	3f
1:	andi	7, r8, r0
	be	2f
	st.w	r7, 0[r6]
	add	4, r6
	add	-1, r8
	br	1b
2:	cmp	0, r8
	be	3f
	.balign	8
4:	st.w	r7, 0[r6]
	st.w	r7, 4[r6]
	st.w	r7, 8[r6]
	add	-8, r8
	st.w	r7, 12[r6]
	st.w	r7, 16[r6]
	st.w	r7, 20[r6]
	st.w	r7, 24[r6]
	st.w	r7, 28[r6]
	movea	32, r6, r6
	bne	4b
3:	jmp	[lp]
