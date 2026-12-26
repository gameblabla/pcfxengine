#include "low.h"

	.global	_g_cpuram, _g_mprmap, _g_mpr_write, _g_mprmap_val
	.set	_g_cpuram, LOW_CPURAM
	.set	_g_mprmap, LOW_MPRMAP
	.set	_g_mpr_write, LOW_MPRWRITE
	.set	_g_mprmap_val, LOW_MPRVAL

	.section .text
	.balign	1024	/* its place in the instruction cache, see RT_PAD */
#ifndef MEM_PAD
#define MEM_PAD 720
#endif
	.space	MEM_PAD
/* The countdown in r20 is live throughout, see vdc.S. */
	.global	_mem_text, _mem_text_end
_mem_text:
/* If set, makes sure inputs aren't out of bounds. */
#define MEM_ARG_MASKING 0
/* If set, makes sure outputs aren't out of bounds. */
#define MEM_RET_MASKING 0

/* Each access to the VDC or the VCE takes one cycle more. r10 = offset / 256. Translated code goes straight to their
 * handlers if it knows the address, and has this in the cost of the instruction (video_cycles in jit.c). */
	.macro	VIDEO_CYCLE
	cmp	8, r10
	bnl	1f
	ld.b	LOW_CPU+14[r0], r1	/* speed */
	add	-1, r20
	cmp	0, r1
	bne	1f
	add	-3, r20
1:
	.endm

	.global	_mem_fetch8
	.global	_mem_r8
	.global	_mem_r8_hw
	.global	_mem_w8
	.global	_mem_r8_io
	.global	_mem_w8_hw
	.global	_mem_w8_io

	.global	_mem_setmpr
	.global	_mem_getmpr
/* Under these names for C, see mem.h. */
	.global	_mem_fetch8_raw, _mem_r8_raw, _mem_r8_hw_raw, _mem_getmpr_raw

/* u8 mem_fetch8(u16 adr); */
_mem_fetch8:
_mem_fetch8_raw:
_mem_r8:
_mem_r8_raw:
#if MEM_ARG_MASKING
	andi	0xFFFF, r6, r6
#endif
/* The order fills the stalls: a branch waits for flags for 2 clocks, a load for its address for 3. */
	mov	r6, r10
#if PCE_CD_MEMORY == 2
	mov	r6, r1
#endif
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	andi	0x1FFF, r10, r10
	ld.w	LOW_MPRMAP[r6], r6
	add	r10, r6
	cmp	r10, r6 /* If pointer is NULL, it's I/O */
	ld.b	0[r6], r6	/* harmless then */
#if PCE_CD_MEMORY == 2
	be	mem_r8_null
#else
	be	_mem_r8_io
#endif
#if MEM_RET_MASKING
	andi	0xFF, r6, r6
#endif
	mov	r6, r10
	jmp	[lp]

/* u8 mem_r8_hw(u32 adr); */
_mem_r8_hw:
_mem_r8_hw_raw:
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

#if PCE_CD_MEMORY == 2
/* I/O, or banks $40-$43, which are the data ports of the Arcade Card */
mem_r8_null:
	shr	13, r1
	ld.b	LOW_MPRVAL[r1], r1
	addi	-0x40, r1, r1		/* bank FF is negative */
	cmp	4, r1
	bnl	_mem_r8_io
	shl	4, r1
	mov	r1, r6
	jr	_arcade_io_r
mem_w8_null_io:
	mov	r11, r1
	shr	13, r1
	ld.b	LOW_MPRVAL[r1], r1
	addi	-0x40, r1, r1
	cmp	4, r1
	bnl	_mem_w8_io
	shl	4, r1
	mov	r1, r6
	jr	_arcade_io_w
#endif

/* I/O (Segment FF) */
/* Needs r10 to contain the segment offset */
_mem_r8_io:
	andi	0x3FF, r10, r6
	shr	8, r10
	VIDEO_CYCLE
	/* r10 is automatically aligned by the CPU */
	/* r6 is the address, r10 is the I/O device */
	movhi	hi(_g_iormap), r10, r10
	ld.w	lo(_g_iormap)[r10], r10
	/* since we'd just return anyways, jump to the I/O reader instead of calling */
	jmp	[r10]

	
	
	
/* Copy r8 bytes from guest address r6 to r7, ascending, if both sides are
 * mapped memory in one bank each. Otherwise return 0 without copying. */
	.global	_mem_try_tii
_mem_try_tii:
	mov	r0, r10
	cmp	0, r8
	be	9f
	andi	0x1FFF, r6, r11
	andi	0x1FFF, r7, r12
	mov	r11, r13
	add	r8, r13
	addi	-0x2000, r13, r0
	bgt	9f
	mov	r12, r13
	add	r8, r13
	addi	-0x2000, r13, r0
	bgt	9f
	shr	11, r6
	shr	11, r7
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
	movhi	hi(_g_mpr_write), r7, r7
	ld.w	lo(_g_mpr_write)[r7], r7
	cmp	0, r6
	be	9f
	cmp	0, r7
	be	9f
	add	r11, r6
	add	r12, r7
	addi	-16, r8, r0
	blt	1f
	jr	_mem_tii_long		/* copy.S */
1:	ld.b	0[r6], r10
	add	1, r6
	st.b	r10, 0[r7]
	add	1, r7
	add	-1, r8
	bne	1b
	mov	1, r10
9:	jmp	[lp]

/* void mem_w8(u16 adr, u8 dat); */
_mem_w8:
#if MEM_ARG_MASKING
	andi	0xFFFF, r6, r6
#endif
	mov	r6, r11
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	andi	0x1FFF, r11, r10
	ld.w	LOW_MPRWRITE[r6], r6
	add	r6, r10		/* still the offset if the pointer is NULL */
	cmp	0, r6 /* If pointer is NULL, it's I/O */
#if JIT
	be	_mem_w8_null
#else
	be	_mem_w8_io
#endif

	st.b	r7, 0[r10]
	jmp	[lp]

#if JIT
/* I/O, or RAM with translated code in it */
_mem_w8_null:
	mov	r11, r6
	shr	11, r6
	movhi	hi(_g_mprmap), r6, r6
	ld.w	lo(_g_mprmap)[r6], r6
	cmp	0, r6
#if PCE_CD_MEMORY == 2
	be	mem_w8_null_io
#else
	be	_mem_w8_io
#endif
#if PCE_CD_MEMORY
	/* Many programs keep variables next to their code. A store that hits
	 * no translated byte is just a store. Only CD RAM is ever protected. */
	mov	r11, r12
	shr	13, r12
	ld.b	LOW_MPRVAL[r12], r12
	add	r10, r6
	andi	0xFF, r12, r12
	addi	-0x68, r12, r12		/* RAM_FIRST */
	shl	10, r12
	mov	r10, r1
	shr	3, r1
	add	r1, r12
	movhi	hi(_code_map), r12, r12
	ld.b	lo(_code_map)[r12], r12
	andi	7, r10, r1
	shr	r1, r12
	andi	1, r12, r0
	bne	1f
	st.b	r7, 0[r6]
	jmp	[lp]
1:
#endif
	mov	r11, r6
	add	-4, sp
	st.w	lp, 0[sp]
	jal	_jit_store
	ld.w	0[sp], lp
	add	4, sp
	jr	_cpu_kick_check
#endif

/* void mem_w8_hw(u32 adr, u8 dat); */
_mem_w8_hw:
	andi	0x1FFF, r6, r10
	shr	11, r6
	/* r6 is automatically aligned by the CPU */
	/* r6 is the segment offset, r10 is the address */
	movhi	hi(_g_hw_write), r6, r6
	ld.w	lo(_g_hw_write)[r6], r6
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
	VIDEO_CYCLE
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
	movhi	hi(_g_hw_write), r7, r10
	ld.w	lo(_g_hw_write)[r10], r10
	movhi	hi(_g_mpr_write), r6, r11
	st.w	r10, lo(_g_mpr_write)[r11]
	movhi	hi(_g_mprmap), r6, r6
	movhi	hi(_g_hwmap), r7, r7
	ld.w	lo(_g_hwmap)[r7], r7 /* r7 = g_hwmap[bank] */
	st.w	r7, lo(_g_mprmap)[r6] /* g_mprmap[mpr] = r7 */
#if JIT
	add	-4, sp
	st.w	lp, 0[sp]
	shr	2, r6
	jal	_jit_update
	ld.w	0[sp], lp
	add	4, sp
	jr	_cpu_kick_check
#else
	movhi	0xFFFF, r0, r2		/* ERG_BASE (regs.h): look the page up again */
	jmp	[lp]
#endif

/* u8 mem_getmpr(int mpr); */
_mem_getmpr:
_mem_getmpr_raw:
#if MEM_ARG_MASKING
	andi	7, r6, r6
#endif
	movhi	hi(_g_mprmap_val), r6, r10
	movea	lo(_g_mprmap_val), r10, r10
	ld.b	0[r10], r10
	jmp	[lp]
_mem_text_end:
