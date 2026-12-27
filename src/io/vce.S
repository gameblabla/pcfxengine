#include "low.h"
#define VCE_BASE 0x300

	.section .text
	.balign	16

/* PC Engine color (GRB, 3 bits each) to PC-FX palette entry: Y in the upper
 * byte, then 4 bits each of U and V with 8 as neutral. The PC-FX shows
 * R = Y + 1.402 V, G = Y - 0.344 U - 0.714 V, B = Y + 1.772 U, so
 * U = (B - Y) / 1.772 and V = (R - Y) / 1.402 in steps of 16. Y is exact, U and
 * V are the neighbors that look closest (CIELAB). */
_rgb2yuv_tbl:
        .short  0x0088,0x0498,0x08A8,0x0CB8,0x11D8,0x15E8,0x19F6,0x1DF7
        .short  0x0B79,0x0F99,0x13A9,0x17B9,0x1CC8,0x20D8,0x24E8,0x28F8
        .short  0x167A,0x1A8A,0x1EAA,0x22BA,0x26CA,0x2BD9,0x2FE9,0x33F9
        .short  0x217C,0x258B,0x299B,0x2DAB,0x31BA,0x35DB,0x3AEB,0x3EFA
        .short  0x2C6D,0x308D,0x349C,0x38AC,0x3CBC,0x40CC,0x44DB,0x49FB
        .short  0x366E,0x3B7D,0x3F8D,0x43AE,0x47BD,0x4BCD,0x4FDD,0x54EC
        .short  0x415F,0x467F,0x4A8E,0x4E9E,0x52AE,0x56BE,0x5ADE,0x5EEE
        .short  0x4C5F,0x506F,0x557F,0x599F,0x5DAF,0x61BF,0x65CF,0x69EF
        .short  0x1577,0x1A87,0x1EA6,0x22B6,0x26C6,0x2AD6,0x2EE6,0x32F6
        .short  0x2078,0x2488,0x2998,0x2DA8,0x31B8,0x35D7,0x39E7,0x3DF7
        .short  0x2B69,0x2F89,0x3399,0x38A9,0x3CB9,0x40C9,0x44D9,0x48F8
        .short  0x366B,0x3A7A,0x3E8A,0x43AA,0x47BA,0x4BC9,0x4FD9,0x53F9
        .short  0x415C,0x457B,0x498B,0x4D9B,0x52AB,0x56BB,0x5ADA,0x5EEA
        .short  0x4C5D,0x506C,0x548D,0x589C,0x5CAC,0x61BC,0x65CC,0x69EB
        .short  0x574E,0x5B6E,0x5F7D,0x638D,0x679D,0x6CBD,0x70CD,0x74DD
        .short  0x624F,0x666F,0x6A7F,0x6E8F,0x729F,0x76AF,0x7BBE,0x7FDE
        .short  0x2B66,0x2F85,0x3395,0x37A5,0x3BB5,0x40C6,0x44D5,0x48F5
        .short  0x3667,0x3A77,0x3E87,0x42A6,0x46B6,0x4AC6,0x4FD6,0x53E6
        .short  0x4168,0x4578,0x4988,0x4D98,0x51A8,0x55B8,0x59D7,0x5EE7
        .short  0x4B5A,0x5079,0x5489,0x5899,0x5CA9,0x60B9,0x64C9,0x69E8
        .short  0x564B,0x5A6A,0x5F7A,0x638A,0x679A,0x6BB9,0x6FC9,0x73D9
        .short  0x614C,0x656C,0x6A7B,0x6E8B,0x729B,0x76AB,0x7ABB,0x7EDA
        .short  0x6C4D,0x705D,0x746D,0x798C,0x7D9C,0x81AC,0x85BC,0x89CC
        .short  0x774E,0x7B5E,0x7F6E,0x837E,0x888E,0x8C9E,0x90BD,0x94CD
        .short  0x4065,0x4475,0x4885,0x4D95,0x51A5,0x55B5,0x59C5,0x5DE4
        .short  0x4B56,0x4F66,0x5385,0x5895,0x5CA5,0x60B5,0x64C5,0x68E5
        .short  0x5657,0x5A67,0x5E77,0x6287,0x67A6,0x6BB6,0x6FC6,0x73D6
        .short  0x6149,0x6568,0x6978,0x6D88,0x7198,0x76A8,0x7AB8,0x7ED7
        .short  0x6C4A,0x705A,0x7479,0x7889,0x7C99,0x80A9,0x85B9,0x89D8
        .short  0x773B,0x7B5B,0x7F6A,0x837A,0x878A,0x8B9A,0x90B9,0x94C9
        .short  0x823C,0x864C,0x8A6C,0x8E7B,0x928B,0x969B,0x9AAB,0x9FCB
        .short  0x8C3D,0x914D,0x955D,0x996D,0x9D8C,0xA19C,0xA5AC,0xA9BC
        .short  0x5654,0x5A64,0x5E74,0x6284,0x66A3,0x6AB3,0x6EC3,0x73D3
        .short  0x6055,0x6565,0x6975,0x6D85,0x7195,0x75A5,0x79B5,0x7DD4
        .short  0x6B56,0x6F56,0x7476,0x7885,0x7C95,0x80A5,0x84B5,0x88D5
        .short  0x7638,0x7A57,0x7F67,0x8377,0x8787,0x8BA6,0x8FB6,0x93C6
        .short  0x8139,0x8549,0x8968,0x8E78,0x9288,0x9698,0x9AA8,0x9EC7
        .short  0x8C3A,0x904A,0x945A,0x9879,0x9D89,0xA199,0xA5A9,0xA9C8
        .short  0x973B,0x9B4B,0x9F5B,0xA36A,0xA77A,0xAC8A,0xB09A,0xB4BA
        .short  0xA22C,0xA63C,0xAA4C,0xAE6C,0xB27B,0xB78B,0xBB9B,0xBFBB
        .short  0x6B43,0x6F53,0x7372,0x7782,0x7C92,0x80A2,0x84B2,0x88C2
        .short  0x7644,0x7A54,0x7E64,0x8274,0x8684,0x8BA3,0x8FB3,0x93C3
        .short  0x8145,0x8555,0x8965,0x8D75,0x9185,0x9595,0x9AA5,0x9EC4
        .short  0x8C37,0x9047,0x9456,0x9876,0x9C85,0xA095,0xA5A5,0xA9C5
        .short  0x9628,0x9B38,0x9F57,0xA367,0xA777,0xAB87,0xAFA6,0xB4B6
        .short  0xA129,0xA639,0xAA58,0xAE68,0xB278,0xB688,0xBA98,0xBEA8
        .short  0xAC2A,0xB03A,0xB54A,0xB95A,0xBD79,0xC189,0xC599,0xC9A9
        .short  0xB72B,0xBB3B,0xBF4B,0xC45B,0xC86B,0xCC7B,0xD08B,0xD4AA
        .short  0x8042,0x8452,0x8961,0x8D71,0x9182,0x9592,0x99A2,0x9DC1
        .short  0x8B33,0x8F43,0x9353,0x9872,0x9C82,0xA092,0xA4A2,0xA8B2
        .short  0x9625,0x9A44,0x9E54,0xA364,0xA774,0xAB84,0xAFA3,0xB3B3
        .short  0xA126,0xA536,0xA955,0xAD65,0xB275,0xB685,0xBA95,0xBEB4
        .short  0xAC17,0xB037,0xB447,0xB856,0xBC76,0xC186,0xC595,0xC9A6
        .short  0xB718,0xBB28,0xBF48,0xC357,0xC767,0xCC77,0xD087,0xD4A7
        .short  0xC219,0xC629,0xCA39,0xCE58,0xD268,0xD678,0xDB88,0xDF98
        .short  0xCD0B,0xD12A,0xD53A,0xD94A,0xDD5A,0xE16A,0xE589,0xEA99
        .short  0x9621,0x9A41,0x9E50,0xA261,0xA671,0xAA81,0xAF91,0xB3B0
        .short  0xA122,0xA532,0xA952,0xAD61,0xB171,0xB581,0xB991,0xBEB1
        .short  0xAB14,0xB033,0xB443,0xB853,0xBC63,0xC082,0xC492,0xC9A2
        .short  0xB615,0xBB34,0xBF44,0xC354,0xC764,0xCB74,0xCF84,0xD3A3
        .short  0xC116,0xC526,0xCA35,0xCE55,0xD265,0xD675,0xDA85,0xDEA4
        .short  0xCC07,0xD027,0xD437,0xD946,0xDD56,0xE166,0xE586,0xE996
        .short  0xD708,0xDB18,0xDF38,0xE347,0xE857,0xEC67,0xF077,0xF497
        .short  0xE209,0xE619,0xEA29,0xEE39,0xF349,0xF768,0xFB78,0xFF88

	.global	_vce_init
	.global	_vce_reset
	.global	_vce_io_r
	.global	_vce_io_w
	.global	_vce_w_ctrl, _vce_w_alo, _vce_w_ahi, _vce_w_dlo, _vce_w_dhi
	.global	_vce_text, _vce_text_end

#define TBLADR	LOW_VCE_ADR
#define PENDING	LOW_VCE_ADR+2

/* Guest colors, 9 bits each. */
	.global	_vce_palcache
_vce_palcache:
	.space	2*512
	
/* void vce_init(void); */
/* Send all guest colors. vce_tia relies on the TETSU showing them. */
	.global	_vce_refresh
_vce_init:
_vce_refresh:
	movhi	hi(_vce_palcache), r0, r13
	movea	lo(_vce_palcache), r13, r13
	mov	1, r11
	mov	2, r12
	movea	512, r0, r15
	mov	0, r14
	out.h	r11, VCE_BASE+0[r0]
	out.h	r14, VCE_BASE+4[r0]
	out.h	r12, VCE_BASE+0[r0]
1:	ld.h	0[r13], r10
	add	2, r13
	shl	1, r10
	movhi	hi(_rgb2yuv_tbl), r10, r10
	ld.h	lo(_rgb2yuv_tbl)[r10], r10
	out.h	r10, VCE_BASE+4[r0]	/* moves on to the next entry */
	add	1, r14
	cmp	r15, r14
	bne	1b
	jmp	[lp]

/* void vce_reset(void); */
_vce_reset:
	st.w	r0, TBLADR[r0]
	jmp	[lp]

/* u8 vce_io_r(u16 adr); */
_vce_text:
_vce_io_r:
	shl	30, r6
	bnc	1f
	shl	1, r6
	bc	1f
	bne	2f
/* lo */
	ld.h	TBLADR[r0], r10
	shl	1, r10
	movhi	hi(_vce_palcache), r10, r10
	ld.b	lo(_vce_palcache)[r10], r10
	andi	0xFF, r10, r10
	jmp	[lp]
/* hi */
2:
	ld.h	TBLADR[r0], r10
	addi	1, r10, r11
	andi	0x1FF, r11, r11
	st.h	r11, TBLADR[r0]
	shl	1, r10
	movhi	hi(_vce_palcache+1), r10, r10
	ld.b	lo(_vce_palcache+1)[r10], r10
	andi	0x01, r10, r10
	ori	0xFE, r10, r10
	jmp	[lp]
1:	movea	0xFF, r0, r10	/* no other port can be read */
	jmp	[lp]

	.balign	16
_vce_io_w_jmptbl:
	.long	_vce_io_w_0
	.long	_vce_io_w_null
	.long	_vce_io_w_2
	.long	_vce_io_w_3
	.long	_vce_io_w_4
	.long	_vce_io_w_5
	.long	_vce_io_w_null
	.long	_vce_io_w_null
/* void vce_io_w(u16 adr, u8 dat); */
_vce_io_w:
	andi	0xFF, r7, r7
	andi	7, r6, r6
	shl	2, r6
	movhi	hi(_vce_io_w_jmptbl), r6, r10
	ld.w	lo(_vce_io_w_jmptbl)[r10], r10
	jmp	[r10]
_vce_io_w_null:
	jmp	[lp]

_vce_w_ctrl:
_vce_io_w_0:
	st.b	r7, LOW_VCE_CR[r0]
	andi	3, r7, r7
	out.h	r0, VCE_BASE+0[r0]
	/* Use the faster TETSU clock for both higher PCE modes. */
	be	1f
	mov	8, r7
1:
	in.h	VCE_BASE+4[r0], r10
	andi	0x400, r10, r10
	or	r10, r7
	ori	0x300, r7, r7
	out.h	r7, VCE_BASE+4[r0]
	jmp	[lp]

/* void vce_show(u32 entry, u32 color); */
	.global	_vce_show
_vce_show:
	mov	1, r1
	out.h	r1, VCE_BASE+0[r0]
	out.h	r6, VCE_BASE+4[r0]
	mov	2, r1
	mov	r7, r10
	br	show_color

_vce_w_alo:
_vce_io_w_2:
	ld.b	PENDING[r0], r10
	cmp	0, r10
	bne	1f
	st.b	r7, TBLADR[r0]
	jmp	[lp]
1:	/* The last color only got a low byte. Show it after all. */
	ld.h	TBLADR[r0], r10
	mov	1, r1
	st.b	r0, PENDING[r0]
	out.h	r1, VCE_BASE+0[r0]
	out.h	r10, VCE_BASE+4[r0]
	st.b	r7, TBLADR[r0]
	ld.b	LOW_BACKDROP[r0], r7
	cmp	0, r7
	be	1f
	andi	0xEF, r10, r0
	be	9f
1:
	shl	1, r10
	movhi	hi(_vce_palcache), r10, r10
	mov	2, r1
	ld.h	lo(_vce_palcache)[r10], r10
	br	show_color
_vce_w_ahi:
_vce_io_w_3:
	andi	1, r7, r7
	st.b	r7, TBLADR+1[r0]
	jmp	[lp]

/* Games write a color as a low and a high byte. Convert it once, on the
 * high byte. PENDING covers those that only change the low one. */
_vce_w_dlo:
_vce_io_w_4:
	ld.h	TBLADR[r0], r10
	shl	1, r10
	movhi	hi(_vce_palcache), r10, r10
	st.b	r7, lo(_vce_palcache)[r10]
	mov	1, r1
	st.b	r1, PENDING[r0]
	jmp	[lp]

/* Clobbers r1, r7, r10. */
_vce_w_dhi:
_vce_io_w_5:
	andi	1, r7, r7
	ld.h	TBLADR[r0], r10
	mov	1, r1
	out.h	r1, VCE_BASE+0[r0]
	out.h	r10, VCE_BASE+4[r0]
	addi	1, r10, r1
	andi	0x1FF, r1, r1
	st.h	r1, TBLADR[r0]
	shl	1, r10
	movhi	hi(_vce_palcache), r10, r10
	movea	lo(_vce_palcache), r10, r10
	st.b	r7, 1[r10]
	mov	2, r1
	st.b	r0, PENDING[r0]
	ld.b	LOW_BACKDROP[r0], r7
	cmp	0, r7
	ld.h	0[r10], r10
	bne	8f
show_color:
	shl	1, r10
	movhi	hi(_rgb2yuv_tbl), r10, r10
	ld.h	lo(_rgb2yuv_tbl)[r10], r10
	out.h	r1, VCE_BASE+0[r0]
	out.h	r10, VCE_BASE+4[r0]
	jmp	[lp]

8:	/* backdrop.c looks after entries 0 and $110 */
	ld.h	TBLADR[r0], r7
	add	-1, r7
	andi	0xEF, r7, r0
	bne	show_color
9:	jmp	[lp]

/* TIA to the data port: r8 bytes, an even number, from host address r6.
 * Returns 1. */
	.global	_vce_tia
_vce_tia:
	ld.h	TBLADR[r0], r11
	movhi	hi(_vce_palcache), r0, r13
	movea	lo(_vce_palcache), r13, r13
	movhi	hi(_rgb2yuv_tbl), r0, r14
	movea	lo(_rgb2yuv_tbl), r14, r14
	mov	1, r1
	mov	2, r15
	ld.b	LOW_BACKDROP[r0], r17
	shl	1, r11
	ld.b	PENDING[r0], r10
	cmp	0, r10
	be	1f
	mov	r13, r12	/* not shown yet: make it differ */
	add	r11, r12
	mov	-1, r10
	st.h	r10, 0[r12]
1:	movhi	0x01FF, r0, r7
	movea	0x01FF, r7, r7
	/* Fades send the whole palette every frame. Most of it stays, so compare
	 * eight colors at once if the addresses allow it. */
4:	andi	3, r11, r0
	bne	6f
	andi	3, r6, r9
	bne	10f
5:	addi	-16, r8, r0
	blt	6f
	addi	-0x3F0, r11, r0
	bgt	6f
	mov	r13, r19
	add	r11, r19
	ld.w	0[r6], r10
	ld.w	4[r6], r12
	ld.w	8[r6], r16
	ld.w	12[r6], r18
	and	r7, r10
	and	r7, r12
	and	r7, r16
	and	r7, r18
	ld.w	0[r19], r9
	xor	r9, r10
	ld.w	4[r19], r9
	xor	r9, r12
	ld.w	8[r19], r9
	xor	r9, r16
	ld.w	12[r19], r9
	xor	r9, r18
	or	r12, r10
	or	r16, r10
	or	r18, r10
	bne	6f
	addi	16, r11, r11
	andi	0x3FF, r11, r11
	addi	16, r6, r6
	addi	-16, r8, r8
	bne	5b
	br	7f
	/* The same for a source that is not on a word boundary. */
	.balign	4
10:	sub	r9, r6			/* only load from aligned addresses, see EMULATION.md on NMIs */
	shl	3, r9
	mov	r9, r12
	not	r12, r12
	add	1, r12		/* shifts take it modulo 32 */
11:	addi	-16, r8, r0
	blt	12f
	addi	-0x3F0, r11, r0
	bgt	12f
	mov	r13, r19
	add	r11, r19
	ld.w	0[r6], r16
	mov	0, r15
	.irp	n, 0, 4, 8, 12
	ld.w	\n+4[r6], r18
	shr	r9, r16
	mov	r18, r10
	shl	r12, r10
	or	r16, r10
	ld.w	\n[r19], r1
	and	r7, r10
	xor	r1, r10
	or	r10, r15
	mov	r18, r16
	.endr
	cmp	0, r15
	mov	1, r1
	mov	2, r15
	bne	12f
	addi	16, r11, r11
	andi	0x3FF, r11, r11
	addi	16, r6, r6
	addi	-16, r8, r8
	bne	11b
	br	7f
12:	shr	3, r9
	add	r9, r6
6:	mov	8, r9			/* one by one for a while */
1:	ld.b	0[r6], r10
	ld.b	1[r6], r12
	andi	0xFF, r10, r10
	andi	1, r12, r12
	shl	8, r12
	or	r12, r10
	mov	r13, r12
	add	r11, r12
	ld.h	0[r12], r16
	cmp	r10, r16
	be	2f
	st.h	r10, 0[r12]
	shl	1, r10
	add	r14, r10
	ld.h	0[r10], r10
	mov	r11, r12
	shr	1, r12
	cmp	0, r17
	be	3f
	andi	0xEF, r12, r0
	be	2f
3:	out.h	r1, VCE_BASE+0[r0]
	out.h	r12, VCE_BASE+4[r0]
	out.h	r15, VCE_BASE+0[r0]
	out.h	r10, VCE_BASE+4[r0]
2:	add	2, r11
	andi	0x3FF, r11, r11
	add	2, r6
	add	-2, r8
	be	7f
	add	-1, r9
	bne	1b
	br	4b
7:	shr	1, r11
	st.h	r11, TBLADR[r0]
	st.b	r0, PENDING[r0]
	mov	1, r10
	jmp	[lp]
_vce_text_end:
