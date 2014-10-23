	.section .text
	.align	4
/* If set, makes sure inputs aren't out of bounds. */
#define MEM_ARG_MASKING 1
/* If set, makes sure outputs aren't out of bounds. */
#define MEM_RET_MASKING 1

/* If set, allows mem_fetch to handle I/O fetches */
/* Otherwise we kind of read from non-emulated memory when that happens. */
/* Theoretically, this will never happen, so it's ok, but leaving this
   here just in case */
#define FETCH_IO_ALLOWED 0

/* If set, allows mem_fetch16 to handle straddling banks */
/* Otherwise we read past the bank's memory -- could be correct, but it
   probably isn't -- when it happens. */
/* This is probably unlikely to happen often, but it's a complete possibility,
   so leaving it around just in case. */
/* TODO: This is broken if FETCH_IO_ALLOWED */
#define MEM16_BANKSTRADDLE_ALLOWED 0

	.global	_mem_fetch8
	.global	_mem_fetch16
	.global	_mem_r8
	.global	_mem_r8_hw
	.global	_mem_w8
	.global	_mem_w8_hw

	.global	_mem_setmpr
	.global	_mem_getmpr

/* u8 mem_fetch8(u16 adr); */
_mem_fetch8:
#if MEM_ARG_MASKING
	andi	0xFFFF, r6, r6
#endif
	/* Rest of this is basically mem_r8 */
	andi	0x1FFF, r6, r10
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
#if FETCH_IO_ALLOWED
	cmp	0, r6 /* If pointer is NULL, it's I/O */
	be	_mem_r8_io
#endif

	add	r10, r6
	ld.b	0[r6], r10
#if MEM_RET_MASKING
	andi	0xFF, r10, r10
#endif
	jmp	[lp]

/* u16 mem_fetch16(void); */
_mem_fetch16:
#if MEM_ARG_MASKING
	andi	0xFFFF, r6, r6
#endif
	/* Rest of this is basically mem_r8 */
	andi	0x1FFF, r6, r10
#if MEM16_BANKSTRADDLE_ALLOWED
	cmp	0x1FFF, r10 /* If straddling banks, we need to do slow stuff... */
	be	_mem_fetch16_straddle
#endif

	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
#if FETCH_IO_ALLOWED
	cmp	0, r6 /* If pointer is NULL, it's I/O */
	be	_mem_r8_io
#endif

	add	r10, r6
	ld.h	0[r6], r10
#if MEM_RET_MASKING
	andi	0xFFFF, r10, r10
#endif
	jmp	[lp]

#if MEM16_BANKSTRADDLE_ALLOWED
_mem_fetch16_straddle:
#if MEM_ARG_MASKING
	andi	0xFFFF, r6, r6
#endif
	/* Rest of this is basically mem_r8 */
	andi	0x1FFF, r6, r12
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r11
#if FETCH_IO_ALLOWED
#error shit's fucked yo
	cmp	0, r11 /* If pointer is NULL, it's I/O */
	be	_mem_r8_io
#endif
	add	r12, r11
	ld.b	0[r11], r10
	andi	0xFF, r10, r10

	ld.w	lo(_g_mprmap+4)[r6], r6
#if FETCH_IO_ALLOWED
#error shit's fucked yo
	cmp	0, r6 /* If pointer is NULL, it's I/O */
	be	_mem_r8_io
#endif
	add	r12, r6
	ld.b	0[r6], r11
	shl	8, r11
	or	r11, r10
#if MEM_RET_MASKING
	andi	0xFFFF, r10, r10
#endif
	jmp	[lp]
#endif

/* u8 mem_r8(u16 adr); */
_mem_r8:
#if MEM_ARG_MASKING
	andi	0xFFFF, r6, r6
#endif
	andi	0x1FFF, r6, r10
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
	cmp	0, r6 /* If pointer is NULL, it's I/O */
	be	_mem_r8_io

	add	r10, r6
	ld.b	0[r6], r10
#if MEM_RET_MASKING
	andi	0xFF, r10, r10
#endif
	jmp	[lp]

/* u8 mem_r8_hw(u32 adr); */
_mem_r8_hw:
	andi	0x1FFF, r6, r10
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_hwmap), r6, r6
	ld.w	lo(_g_hwmap)[r6], r6
	cmp	0, r6 /* If pointer is NULL, it's I/O */
	be	_mem_r8_io

	add	r10, r6
	ld.b	0[r6], r10
#if MEM_RET_MASKING
	andi	0xFF, r10, r10
#endif
	jmp	[lp]

/* I/O (Segment FF) */
/* Needs r10 to contain the segment offset */
_mem_r8_io:
	andi	0x3FF, r10, r6
	shr	8, r10
	/* r10 is automatically aligned by the CPU */
	/* r6 is the address, r10 is the I/O device */
	movhi	hi(_g_iormap), r10, r10
	ld.w	lo(_g_iormap)[r10], r10
	/* since we'd just return anyways, jump to the I/O reader instead of calling */
	jmp	[r10]

	
	
	
/* void mem_w8(u16 adr, u8 dat); */
_mem_w8:
#if MEM_ARG_MASKING
	andi	0xFFFF, r6, r6
#endif
	andi	0x1FFF, r6, r10
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
	cmp	0, r6 /* If pointer is NULL, it's I/O */
	be	_mem_w8_io

	add	r10, r6
	st.b	r7, 0[r6]
	jmp	[lp]

/* void mem_w8_hw(u32 adr, u8 dat); */
_mem_w8_hw:
	andi	0x1FFF, r6, r10
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_hwmap), r6, r6
	ld.w	lo(_g_hwmap)[r6], r6
	cmp	0, r6 /* If pointer is NULL, it's I/O */
	be	_mem_w8_io

	add	r10, r6
	st.b	r7, 0[r6]
	jmp	[lp]

/* I/O (Segment FF) */
/* Needs r10 to contain the segment offset */
_mem_w8_io:
	andi	0x3FF, r10, r6
	shr	8, r10
	/* r10 is automatically aligned by the CPU */
	/* r6 is the address, r10 is the I/O device */
	movhi	hi(_g_iowmap), r10, r10
	ld.w	lo(_g_iowmap)[r10], r10
	/* since we'd just return anyways, jump to the I/O writer instead of calling */
	jmp	[r10]

/* void mem_setmpr(int mpr, int bank); */
_mem_setmpr:
#if MEM_ARG_MASKING
	andi	7, r6, r6
	andi	0xFF, r7, r7
#endif
	movhi	hi(_g_mprmap_val), r6, r10
	movea	lo(_g_mprmap_val), r10, r10
	st.b	r7, 0[r10] /* g_mprmap_val[mpr] = bank */
	shl	2, r6
	shl	2, r7
	movhi	hi(_g_mprmap), r6, r6
	movhi	hi(_g_hwmap), r7, r7
	ld.w	lo(_g_hwmap)[r7], r7 /* r7 = g_hwmap[bank] */
	st.w	r7, lo(_g_mprmap)[r6] /* g_mprmap[mpr] = r7 */
	jmp	[lp]

/* u8 mem_getmpr(int mpr); */
_mem_getmpr:
#if MEM_ARG_MASKING
	andi	7, r6, r6
#endif
	movhi	hi(_g_mprmap_val), r6, r10
	movea	lo(_g_mprmap_val), r10, r10
	ld.b	0[r10], r10
	jmp	[lp]
