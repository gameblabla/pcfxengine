	/* r25 = cyc_left */
	/* r24 = a */
	/* r23 = x */
	/* r22 = y */
	/* r21 = s (full SP, including the top byte) */
	/* r20 = pc */
	/* r19 = p */
	/* r18 = tables */

#define TBLOFF_CYC	-1024
#define TBLOFF_ZN	1024

#define ERG_CYC_LEFT	r25
#define ERG_A	r24
#define ERG_X	r23
#define ERG_Y	r22
#define ERG_S	r21
#define ERG_PC	r20
#define ERG_P	r19
#define ERG_TBLS	r18

	.section .sdata
	.align	4
	.global	_g_cpu

	.global	cpu_pc
_g_cpu:
/*struct CpuState {*/
/*  s32 cyc_left;*/
cpu_cyc_left:	.long	0

/*  u16 pc;*/
cpu_pc:	.short	0
/*  u16 pad1; */
	.short	0
/*  u8 s;*/
cpu_s:	.byte	0
/*  u8 pad2_fix1;
	.byte	1
/*  u8 a;*/
cpu_a:	.byte	0
/*  u8 p;*/
cpu_p:	.byte	0
/*  u8 x;*/
cpu_x:	.byte	0
/*  u8 y;*/
cpu_y:	.byte	0
/*};*/

/* these tables need to not change length without updating the TBLOFF_ defs */
/* we save a runtime register by using a single pointer to all of them. */

/* using .long instead of .byte so we can just shift once and not deal with logistics */
_cpu_cyc_tbl:
/*		x0,x1,x2,x3,x4,x5,x6,x7,x8,x9,xA,xB,xC,xD,xE,xF */
/*0x*/	.long	- 8,- 7,- 3,- 4,- 6,- 4,- 6,- 7,- 3,- 2,- 2,-ZZ,- 7,- 5,- 7,- 6
/*1x*/	.long	- 2,- 7,- 7,- 4,- 6,- 4,- 6,- 7,- 2,- 5,- 2,-ZZ,- 7,- 5,- 7,- 6
/*2x*/	.long	- 7,- 7,- 3,- 4,- 4,- 4,- 6,- 7,- 4,- 2,- 2,-ZZ,- 5,- 5,- 7,- 6
/*3x*/	.long	- 2,- 7,- 7,-ZZ,- 4,- 4,- 6,- 7,- 2,- 5,- 2,-ZZ,- 5,- 5,- 7,- 6
/*4x*/	.long	- 7,- 7,- 3,- 4,- 8,- 4,- 6,- 7,- 3,- 2,- 2,-ZZ,- 4,- 5,- 7,- 6
/*5x*/	.long	- 2,- 7,- 7,- 5,- 2,- 4,- 6,- 7,- 2,- 5,- 3,-ZZ,-ZZ,- 5,- 7,- 6
/*6x*/	.long	- 7,- 7,- 2,-ZZ,- 4,- 4,- 6,- 7,- 4,- 2,- 2,-ZZ,- 7,- 5,- 7,- 6
/*7x*/	.long	- 2,- 7,- 7,-17,- 4,- 4,- 6,- 7,- 2,- 5,- 4,-ZZ,- 7,- 5,- 7,- 6
/*8x*/	.long	- 2,- 7,- 2,- 7,- 4,- 4,- 4,- 7,- 2,- 2,- 2,-ZZ,- 5,- 5,- 5,- 6
/*9x*/	.long	- 2,- 7,- 7,- 8,- 4,- 4,- 4,- 7,- 2,- 5,- 2,-ZZ,- 5,- 5,- 5,- 6
/*Ax*/	.long	- 2,- 7,- 2,- 7,- 4,- 4,- 4,- 7,- 2,- 2,- 2,-ZZ,- 5,- 5,- 5,- 6
/*Bx*/	.long	- 2,- 7,- 7,- 8,- 4,- 4,- 4,- 7,- 2,- 5,- 2,-ZZ,- 5,- 5,- 5,- 6
/*Cx*/	.long	- 2,- 7,- 2,-17,- 4,- 4,- 6,- 7,- 2,- 2,- 2,-ZZ,- 5,- 5,- 7,- 6
/*Dx*/	.long	- 2,- 7,- 7,-17,- 2,- 4,- 6,- 7,- 2,- 5,- 3,-ZZ,-ZZ,- 5,- 7,- 6
/*Ex*/	.long	- 2,- 7,- 1,-17,- 4,- 4,- 6,- 7,- 2,- 2,- 2,-ZZ,- 5,- 5,- 7,- 6
/*Fx*/	.long	- 2,- 7,- 7,-17,- 2,- 4,- 6,- 7,- 2,- 5,- 4,-ZZ,-ZZ,- 5,- 7,- 6
/*tii_blk = 17+6x*/
/*tdd_blk = 17+6x*/
/*tin_blk = 17+6x*/
/*tia_blk = 17+6x*/
/*tai_blk = 17+6x*/

#define OPENT(opname) jr op_##opname ;
#define OPROW(o0,o1,o2,o3,o4,o5,o6,o7)	OPENT(o0) OPENT(o1) OPENT(o2) OPENT(o3) OPENT(o4) OPENT(o5) OPENT(o6) OPENT(o7)
_cpu_op_tbl:
/*		bbr0_abindx,bbr0_abindx,bbr0_abindx,bbr0_abindx,bbr0_abindx,bbr0_abindx,bbr0_abindx,bbr0_abindx */
/*                       +0,         +1,         +2,         +3,         +4,         +5,         +6,         +7*/
/*00*/  OPROW(          brk,     ora_ix,        sxy,     st0_im,     tsb_zp,     ora_zp,     asl_zp,    rmb0_zp)
/*08*/  OPROW(          php,     ora_im,        asl,        BAD,     tsb_ab,     ora_ab,     asl_ab, bbr0_zprel)
/*10*/  OPROW(      bpl_rel,     ora_iy,  ora_zpind,     st1_im,     trb_zp,    ora_zpx,    asl_zpx,    rmb1_zp)
/*18*/  OPROW(          clc,    ora_aby,        inc,        BAD,     trb_ab,    ora_abx,    asl_abx, bbr1_zprel)
/*20*/  OPROW(       jsr_ab,     and_ix,        sax,     st2_im,     bit_zp,     and_zp,     rol_zp,    rmb2_zp)
/*28*/  OPROW(          plp,     and_im,        rol,        BAD,     bit_ab,     and_ab,     rol_ab, bbr2_zprel)
/*30*/  OPROW(      bmi_rel,     and_iy,  and_zpind,        BAD,    bit_zpx,    and_zpx,    rol_zpx,    rmb3_zp)
/*38*/  OPROW(          sec,    and_aby,        dec,        BAD,    bit_abx,    and_abx,    rol_abx, bbr3_zprel)
/*40*/  OPROW(          rti,     eor_ix,        say,     tma_im,    bsr_rel,     eor_zp,     lsr_zp,    rmb4_zp)
/*48*/  OPROW(          pha,     eor_im,        lsr,        BAD,     jmp_ab,     eor_ab,     lsr_ab, bbr4_zprel)
/*50*/  OPROW(      bvc_rel,     eor_iy,  eor_zpind,     tam_im,        csl,    eor_zpx,    lsr_zpx,    rmb5_zp)
/*58*/  OPROW(          cli,    eor_aby,        phy,        BAD,        BAD,    eor_abx,    lsr_abx, bbr5_zprel)
/*60*/  OPROW(          rts,     adc_ix,        cla,        BAD,     stz_zp,     adc_zp,     ror_zp,    rmb6_zp)
/*68*/  OPROW(          pla,     adc_im,        ror,        BAD,  jmp_abind,     adc_ab,     ror_ab, bbr6_zprel)
/*70*/  OPROW(      bvs_rel,     adc_iy,  adc_zpind,    tii_blk,    stz_zpx,    adc_zpx,    ror_zpx,    rmb7_zp)
/*78*/  OPROW(          sei,    adc_aby,        ply,        BAD, jmp_abindx,    adc_abx,    ror_abx, bbr7_zprel)
/*80*/  OPROW(      bra_rel,     sta_ix,        clx,   tst_imzp,     sty_zp,     sta_zp,     stx_zp,    smb0_zp)
/*88*/  OPROW(          dey,     bit_im,        txa,        BAD,     sty_ab,     sta_ab,     stx_ab, bbs0_zprel)
/*90*/  OPROW(      bcc_rel,     sta_iy,  sta_zpind,   tst_imab,    sty_zpx,    sta_zpx,    stx_zpy,    smb1_zp)
/*98*/  OPROW(          tya,    sta_aby,        txs,        BAD,     stz_ab,    sta_abx,    stz_abx, bbs1_zprel)
/*A0*/  OPROW(       ldy_im,     lda_ix,     ldx_im,  tst_imzpx,     ldy_zp,     lda_zp,     ldx_zp,    smb2_zp)
/*A8*/  OPROW(          tay,     lda_im,        tax,        BAD,     ldy_ab,     lda_ab,     ldx_ab, bbs2_zprel)
/*B0*/  OPROW(      bcs_rel,     lda_iy,  lda_zpind,  tst_imabx,    ldy_zpx,    lda_zpx,    ldx_zpy,    smb3_zp)
/*B8*/  OPROW(          clv,    lda_aby,        tsx,        BAD,    ldy_abx,    lda_abx,    ldx_aby, bbs3_zprel)
/*C0*/  OPROW(       cpy_im,     cmp_ix,        cly,    tdd_blk,     cpy_zp,     cmp_zp,     dec_zp,    smb4_zp)
/*C8*/  OPROW(          iny,     cmp_im,        dex,        BAD,     cpy_ab,     cmp_ab,     dec_ab, bbs4_zprel)
/*D0*/  OPROW(      bne_rel,     cmp_iy,  cmp_zpind,    tin_blk,        csh,    cmp_zpx,    dec_zpx,    smb5_zp)
/*D8*/  OPROW(          cld,    cmp_aby,        phx,        BAD,        BAD,    cmp_abx,    dec_abx, bbs5_zprel)
/*E0*/  OPROW(       cpx_im,     sbc_ix,        BAD,    tia_blk,     cpx_zp,     sbc_zp,     inc_zp,    smb6_zp)
/*E8*/  OPROW(          inx,     sbc_im,        nop,        BAD,     cpx_ab,     sbc_ab,     inc_ab, bbs6_zprel)
/*F0*/  OPROW(      beq_rel,     sbc_iy,  sbc_zpind,    tai_blk,        set,    sbc_zpx,    inc_zpx,    smb7_zp)
/*F8*/  OPROW(          sed,    sbc_aby,        plx,        BAD,        BAD,    sbc_abx,    inc_abx, bbs7_zprel)

_cpu_zn_tbl:
	.byte	PFLG_Z,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N, PFLG_N,PFLG_N,PFLG_N,PFLG_N

	.section .text
	.align	2

	.global	_cpu_run
/* s32 cpu_run(s32 cycles) */
_cpu_run:
	addi	-80, sp, sp
	st.w	lp, 44[sp]
	st.w	r25, 48[sp]
	st.w	r24, 52[sp]
	st.w	r23, 56[sp]
	st.w	r22, 60[sp]
	st.w	r21, 64[sp]
	st.w	r20, 68[sp]
	st.w	r19, 72[sp]
	st.w	r18, 76[sp]


	/* load registers from state */
	ld.w	cpu_cyc_left[gp], ERG_CYC_LEFT
	ld.b	cpu_a[gp], ERG_A
	ld.b	cpu_x[gp], ERG_X
	ld.b	cpu_y[gp], ERG_Y
	ld.h	cpu_s[gp], ERG_S
	ld.w	cpu_pc[gp], ERG_PC
	ld.h	cpu_p[gp], ERG_P
	movea	_cpu_op_tbl, gp, ERG_TBL

	/* r6 is the cycles to add */
	add	r6, r25
cpu_run_loop:
opcode_end:
	cmp	0, r25
/* If we're greater or equal to 0 cycles left, do instruction */
	blt	cpu_run_done	/* use a blt because a taken branch is 2 cycles slower */

/* Run a single instruction */
	jal	_mem_fetch8
/* Calculate cycles for the instruction */
	shl	2, r10
	add	r19, r10
	ld.w	TBLOFF_CYC[r10], r11
	add	r11, r25
/* opcode table is a list of jr opcodes, so just jump into the address */
	jmp	[r10]

cpu_run_done:
	/* store registers to state */
	st.w	ERG_CYC_LEFT, cpu_cyc_left[gp]
	st.b	ERG_A, cpu_a[gp]
	st.b	ERG_X, cpu_x[gp]
	st.b	ERG_Y, cpu_y[gp]
	st.b	ERG_S, cpu_s[gp]
	st.h	ERG_PC, cpu_pc[gp]
	st.b	ERG_P, cpu_p[gp]

	/* We're done, leave. */
	ld.w	76[sp], r18
	ld.w	72[sp], r19
	ld.w	68[sp], r20
	ld.w	64[sp], r21
	ld.w	60[sp], r22
	ld.w	56[sp], r23
	ld.w	52[sp], r24
	ld.w	48[sp], r25
	ld.w	44[sp], lp
	addi	80, sp, sp
	jmp	[lp]

/* opcode functions should end with a jr to opcode_end */
op_BAD:
	jr	opcode_end

	.include	"opcode.inc.S"
	.include	"adcsbctbl.inc.S"
