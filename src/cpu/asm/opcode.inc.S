#define ADCSBC_TABLES	1

	.section .text
	.align	2

/* opcode functions should end with a jr to opcode_end */
op_BAD:
	jr	opcode_end

GETAB
 target=RdOp(PC);	\
 PC++;	\
 target|=RdOp(PC)<<8;	\
 PC++;	\

.macro	OPADR_AB
	jal	_mem_fetch16
	mov	r10, r6
	jal	_mem_r8
.endm

.macro	OPADR_ABX
	jal	_mem_fetch16
	mov	r10, r6
	jal	_mem_r8_nomask
	add	ERG_X, r10
	andi	0xFF, r10, r10
.endm

.macro	OPADR_ABY
	jal	_mem_fetch16
	mov	r10, r6
	jal	_mem_r8_nomask
	add	ERG_Y, r10
	andi	0xFF, r10, r10
.endm

.macro	OPADR_IM
	jal	_mem_fetch8
.endm

.macro	OPADR_ZP
	jal	_mem_fetch8
	ori	0x2000, r10, r6
	jal	_mem_r8
.endm

.macro	OPADR_ZPX
	jal	_mem_fetch8_nomask
	add	ERG_X, r10
	andi	0xFF, r10, r6
	ori	0x2000, r6, r6
	jal	_mem_r8
.endm

.macro	OPADR_ZPY
	jal	_mem_fetch8_nomask
	add	ERG_Y, r10
	andi	0xFF, r10, r6
	ori	0x2000, r6, r6
	jal	_mem_r8
.endm

.macro	OPADR_IND
	jal	_mem_fetch8
	ori	0x2000, r10, r6
	st.w	r6, 0[sp]
	jal	_mem_r8
	st.w	r10, 4[sp]
	ld.w	0[sp], r6
	addi	1, r6, r6
	andi	#0x20FF, r6,r6
	jal	_mem_r8
	shl	8, r10
	ld.w	4[sp], r11
	or	r11, r10
.endm

.macro	OPADR_INDX
	jal	_mem_fetch8_nomask
	add	ERG_X, r10
	andi	0xFF, r10, r6
	ori	0x2000, r6, r6
	st.w	r6, 0[sp]
	jal	_mem_r8
	st.w	r10, 4[sp]
	ld.w	0[sp], r6
	addi	1, r6, r6
	andi	#0x20FF, r6,r6
	jal	_mem_r8
	shl	8, r10
	ld.w	4[sp], r11
	or	r11, r10
.endm

.macro	OPADR_INDY
	jal	_mem_fetch8
	ori	0x2000, r10, r6
	st.w	r6, 0[sp]
	jal	_mem_r8
	st.w	r10, 4[sp]
	ld.w	0[sp], r6
	addi	1, r6, r6
	andi	#0x20FF, r6,r6
	jal	_mem_r8
	shl	8, r10
	ld.w	4[sp], r11
	or	r11, r10
	add	ERG_Y, r10
.endm



.macro	OPFUN_ADC
	if(decimal mode) {
		uint32 low = (A & 0x0F) + (x & 0x0F) + (P & 1);	\
		uint32 high = (A & 0xF0) + (x & 0xF0);	\
		P &= ~(Z_FLAG | C_FLAG | N_FLAG);	\
		if(low > 0x09) { high += 0x10; low += 0x06; }	\
		if(high > 0x90) { high += 0x60; }	\
		P |= (high >> 8) & C_FLAG;	\
		A = (low & 0x0F) | (high & 0xF0);	\
		X_ZNT(A);	\
		LASTCYCLE;	\
	}else{
#if ADCSBC_TABLES
	mov	ERG_A, r8
	lsl	1, r8
	mov	r10, r7
	lsl	9, r7
	add	r8, r7
	andi	PFLG_C, ERG_P, r6
	add	r6, r7
	add	ERG_A, r6
	add	r10, r6
	/* r6 = carry + A + argument */
	andi	~(PFLG_Z|PFLG_C|PFLG_N|PFLG_V), ERG_P, ERG_P
	movhi	hi(adc_tbl), r7, r7
	ld.b	lo(adc_tbl[r7], r7
	or	r7, ERG_P
	and	0xFF, r6, ERG_A
#else
	andi	PFLG_C, ERG_P, r6
	add	ERG_A, r6
	add	r10, r6
	/* r6 = carry + A + argument (l) */
	andi	~(PFLG_Z|PFLG_C|PFLG_N|PFLG_V), ERG_P, ERG_P
	/* Overflow calculation */
	/* V = ((A^arg^0x80) & (A^res)) >> 1 & PFLG_V
	mov	ERG_A, r7
	xor	r10, r7
	xori	0x80, r7, r7
	mov	ERG_A, r8
	xor	r6, r8
	and	r7, r8
	shr	r8, 1
	andi	PFLG_V, r8, r8
	or	r8, ERG_P
	/* carry */
	shr	8, r6 /* automatically truncates to carry bit */
	or	r6, ERG_P
	and	0xFF, r6, ERG_A
	mov	ERG_A, r6
	add	ERG_TBLS, r6
	ld.b	TBLOFF_ZN[r6], r6
	or	r6, ERG_P
#endif
.endm

/* 0x6D */
op_adc_ab:
	OPADR_AB
	OPFUN_ADC
        jr      opcode_end
/* 0x7D */
op_adc_abx:
	OPADR_ABX
	OPFUN_ADC
        jr      opcode_end
/* 0x79 */
op_adc_aby:
	OPADR_ABY
	OPFUN_ADC
        jr      opcode_end
/* 0x69 */
op_adc_im:
/* TODO */
        jr      opcode_end
/* 0x61 */
op_adc_ix:
/* TODO */
        jr      opcode_end
/* 0x71 */
op_adc_iy:
/* TODO */
        jr      opcode_end
/* 0x65 */
op_adc_zp:
/* TODO */
        jr      opcode_end
/* 0x72 */
op_adc_zpind:
/* TODO */
        jr      opcode_end
/* 0x75 */
op_adc_zpx:
/* TODO */
        jr      opcode_end
/* 0x2D */
op_and_ab:
/* TODO */
        jr      opcode_end
/* 0x3D */
op_and_abx:
/* TODO */
        jr      opcode_end
/* 0x39 */
op_and_aby:
/* TODO */
        jr      opcode_end
/* 0x29 */
op_and_im:
/* TODO */
        jr      opcode_end
/* 0x21 */
op_and_ix:
/* TODO */
        jr      opcode_end
/* 0x31 */
op_and_iy:
/* TODO */
        jr      opcode_end
/* 0x25 */
op_and_zp:
/* TODO */
        jr      opcode_end
/* 0x32 */
op_and_zpind:
/* TODO */
        jr      opcode_end
/* 0x35 */
op_and_zpx:
/* TODO */
        jr      opcode_end
/* 0x0A */
op_asl:
/* TODO */
        jr      opcode_end
/* 0x0E */
op_asl_ab:
/* TODO */
        jr      opcode_end
/* 0x1E */
op_asl_abx:
/* TODO */
        jr      opcode_end
/* 0x06 */
op_asl_zp:
/* TODO */
        jr      opcode_end
/* 0x16 */
op_asl_zpx:
/* TODO */
        jr      opcode_end
/* 0x0F */
op_bbr0_zprel:
/* TODO */
        jr      opcode_end
/* 0x1F */
op_bbr1_zprel:
/* TODO */
        jr      opcode_end
/* 0x2F */
op_bbr2_zprel:
/* TODO */
        jr      opcode_end
/* 0x3F */
op_bbr3_zprel:
/* TODO */
        jr      opcode_end
/* 0x4F */
op_bbr4_zprel:
/* TODO */
        jr      opcode_end
/* 0x5F */
op_bbr5_zprel:
/* TODO */
        jr      opcode_end
/* 0x6F */
op_bbr6_zprel:
/* TODO */
        jr      opcode_end
/* 0x7F */
op_bbr7_zprel:
/* TODO */
        jr      opcode_end
/* 0x8F */
op_bbs0_zprel:
/* TODO */
        jr      opcode_end
/* 0x9F */
op_bbs1_zprel:
/* TODO */
        jr      opcode_end
/* 0xAF */
op_bbs2_zprel:
/* TODO */
        jr      opcode_end
/* 0xBF */
op_bbs3_zprel:
/* TODO */
        jr      opcode_end
/* 0xCF */
op_bbs4_zprel:
/* TODO */
        jr      opcode_end
/* 0xDF */
op_bbs5_zprel:
/* TODO */
        jr      opcode_end
/* 0xEF */
op_bbs6_zprel:
/* TODO */
        jr      opcode_end
/* 0xFF */
op_bbs7_zprel:
/* TODO */
        jr      opcode_end
/* 0x90 */
op_bcc_rel:
/* TODO */
        jr      opcode_end
/* 0xB0 */
op_bcs_rel:
/* TODO */
        jr      opcode_end
/* 0xF0 */
op_beq_rel:
/* TODO */
        jr      opcode_end
/* 0x2C */
op_bit_ab:
/* TODO */
        jr      opcode_end
/* 0x3C */
op_bit_abx:
/* TODO */
        jr      opcode_end
/* 0x89 */
op_bit_im:
/* TODO */
        jr      opcode_end
/* 0x24 */
op_bit_zp:
/* TODO */
        jr      opcode_end
/* 0x34 */
op_bit_zpx:
/* TODO */
        jr      opcode_end
/* 0x30 */
op_bmi_rel:
/* TODO */
        jr      opcode_end
/* 0xD0 */
op_bne_rel:
/* TODO */
        jr      opcode_end
/* 0x10 */
op_bpl_rel:
/* TODO */
        jr      opcode_end
/* 0x80 */
op_bra_rel:
/* TODO */
        jr      opcode_end
/* 0x00 */
op_brk:
/* TODO */
        jr      opcode_end
/* 0x44 */
op_bsr_rel:
/* TODO */
        jr      opcode_end
/* 0x50 */
op_bvc_rel:
/* TODO */
        jr      opcode_end
/* 0x70 */
op_bvs_rel:
/* TODO */
        jr      opcode_end
/* 0x62 */
op_cla:
/* TODO */
        jr      opcode_end
/* 0x18 */
op_clc:
/* TODO */
        jr      opcode_end
/* 0xD8 */
op_cld:
/* TODO */
        jr      opcode_end
/* 0x58 */
op_cli:
/* TODO */
        jr      opcode_end
/* 0xB8 */
op_clv:
/* TODO */
        jr      opcode_end
/* 0x82 */
op_clx:
/* TODO */
        jr      opcode_end
/* 0xC2 */
op_cly:
/* TODO */
        jr      opcode_end
/* 0xCD */
op_cmp_ab:
/* TODO */
        jr      opcode_end
/* 0xDD */
op_cmp_abx:
/* TODO */
        jr      opcode_end
/* 0xD9 */
op_cmp_aby:
/* TODO */
        jr      opcode_end
/* 0xC9 */
op_cmp_im:
/* TODO */
        jr      opcode_end
/* 0xC1 */
op_cmp_ix:
/* TODO */
        jr      opcode_end
/* 0xD1 */
op_cmp_iy:
/* TODO */
        jr      opcode_end
/* 0xC5 */
op_cmp_zp:
/* TODO */
        jr      opcode_end
/* 0xD2 */
op_cmp_zpind:
/* TODO */
        jr      opcode_end
/* 0xD5 */
op_cmp_zpx:
/* TODO */
        jr      opcode_end
/* 0xEC */
op_cpx_ab:
/* TODO */
        jr      opcode_end
/* 0xE0 */
op_cpx_im:
/* TODO */
        jr      opcode_end
/* 0xE4 */
op_cpx_zp:
/* TODO */
        jr      opcode_end
/* 0xCC */
op_cpy_ab:
/* TODO */
        jr      opcode_end
/* 0xC0 */
op_cpy_im:
/* TODO */
        jr      opcode_end
/* 0xC4 */
op_cpy_zp:
/* TODO */
        jr      opcode_end
/* 0xD4 */
op_csh:
/* TODO */
        jr      opcode_end
/* 0x54 */
op_csl:
/* TODO */
        jr      opcode_end
/* 0x3A */
op_dec:
/* TODO */
        jr      opcode_end
/* 0xCE */
op_dec_ab:
/* TODO */
        jr      opcode_end
/* 0xDE */
op_dec_abx:
/* TODO */
        jr      opcode_end
/* 0xC6 */
op_dec_zp:
/* TODO */
        jr      opcode_end
/* 0xD6 */
op_dec_zpx:
/* TODO */
        jr      opcode_end
/* 0xCA */
op_dex:
/* TODO */
        jr      opcode_end
/* 0x88 */
op_dey:
/* TODO */
        jr      opcode_end
/* 0x4D */
op_eor_ab:
/* TODO */
        jr      opcode_end
/* 0x5D */
op_eor_abx:
/* TODO */
        jr      opcode_end
/* 0x59 */
op_eor_aby:
/* TODO */
        jr      opcode_end
/* 0x49 */
op_eor_im:
/* TODO */
        jr      opcode_end
/* 0x41 */
op_eor_ix:
/* TODO */
        jr      opcode_end
/* 0x51 */
op_eor_iy:
/* TODO */
        jr      opcode_end
/* 0x45 */
op_eor_zp:
/* TODO */
        jr      opcode_end
/* 0x52 */
op_eor_zpind:
/* TODO */
        jr      opcode_end
/* 0x55 */
op_eor_zpx:
/* TODO */
        jr      opcode_end
/* 0x1A */
op_inc:
/* TODO */
        jr      opcode_end
/* 0xEE */
op_inc_ab:
/* TODO */
        jr      opcode_end
/* 0xFE */
op_inc_abx:
/* TODO */
        jr      opcode_end
/* 0xE6 */
op_inc_zp:
/* TODO */
        jr      opcode_end
/* 0xF6 */
op_inc_zpx:
/* TODO */
        jr      opcode_end
/* 0xE8 */
op_inx:
/* TODO */
        jr      opcode_end
/* 0xC8 */
op_iny:
/* TODO */
        jr      opcode_end
/* 0x4C */
op_jmp_ab:
/* TODO */
        jr      opcode_end
/* 0x6C */
op_jmp_abind:
/* TODO */
        jr      opcode_end
/* 0x7C */
op_jmp_abindx:
/* TODO */
        jr      opcode_end
/* 0x20 */
op_jsr_ab:
/* TODO */
        jr      opcode_end
/* 0xAD */
op_lda_ab:
/* TODO */
        jr      opcode_end
/* 0xBD */
op_lda_abx:
/* TODO */
        jr      opcode_end
/* 0xB9 */
op_lda_aby:
/* TODO */
        jr      opcode_end
/* 0xA9 */
op_lda_im:
/* TODO */
        jr      opcode_end
/* 0xA1 */
op_lda_ix:
/* TODO */
        jr      opcode_end
/* 0xB1 */
op_lda_iy:
/* TODO */
        jr      opcode_end
/* 0xA5 */
op_lda_zp:
/* TODO */
        jr      opcode_end
/* 0xB2 */
op_lda_zpind:
/* TODO */
        jr      opcode_end
/* 0xB5 */
op_lda_zpx:
/* TODO */
        jr      opcode_end
/* 0xAE */
op_ldx_ab:
/* TODO */
        jr      opcode_end
/* 0xBE */
op_ldx_aby:
/* TODO */
        jr      opcode_end
/* 0xA2 */
op_ldx_im:
/* TODO */
        jr      opcode_end
/* 0xA6 */
op_ldx_zp:
/* TODO */
        jr      opcode_end
/* 0xB6 */
op_ldx_zpy:
/* TODO */
        jr      opcode_end
/* 0xAC */
op_ldy_ab:
/* TODO */
        jr      opcode_end
/* 0xBC */
op_ldy_abx:
/* TODO */
        jr      opcode_end
/* 0xA0 */
op_ldy_im:
/* TODO */
        jr      opcode_end
/* 0xA4 */
op_ldy_zp:
/* TODO */
        jr      opcode_end
/* 0xB4 */
op_ldy_zpx:
/* TODO */
        jr      opcode_end
/* 0x4A */
op_lsr:
/* TODO */
        jr      opcode_end
/* 0x4E */
op_lsr_ab:
/* TODO */
        jr      opcode_end
/* 0x5E */
op_lsr_abx:
/* TODO */
        jr      opcode_end
/* 0x46 */
op_lsr_zp:
/* TODO */
        jr      opcode_end
/* 0x56 */
op_lsr_zpx:
/* TODO */
        jr      opcode_end
/* 0xEA */
op_nop:
/* TODO */
        jr      opcode_end
/* 0x0D */
op_ora_ab:
/* TODO */
        jr      opcode_end
/* 0x1D */
op_ora_abx:
/* TODO */
        jr      opcode_end
/* 0x19 */
op_ora_aby:
/* TODO */
        jr      opcode_end
/* 0x09 */
op_ora_im:
/* TODO */
        jr      opcode_end
/* 0x01 */
op_ora_ix:
/* TODO */
        jr      opcode_end
/* 0x11 */
op_ora_iy:
/* TODO */
        jr      opcode_end
/* 0x05 */
op_ora_zp:
/* TODO */
        jr      opcode_end
/* 0x12 */
op_ora_zpind:
/* TODO */
        jr      opcode_end
/* 0x15 */
op_ora_zpx:
/* TODO */
        jr      opcode_end
/* 0x48 */
op_pha:
/* TODO */
        jr      opcode_end
/* 0x08 */
op_php:
/* TODO */
        jr      opcode_end
/* 0xDA */
op_phx:
/* TODO */
        jr      opcode_end
/* 0x5A */
op_phy:
/* TODO */
        jr      opcode_end
/* 0x68 */
op_pla:
/* TODO */
        jr      opcode_end
/* 0x28 */
op_plp:
/* TODO */
        jr      opcode_end
/* 0xFA */
op_plx:
/* TODO */
        jr      opcode_end
/* 0x7A */
op_ply:
/* TODO */
        jr      opcode_end
/* 0x07 */
op_rmb0_zp:
/* TODO */
        jr      opcode_end
/* 0x17 */
op_rmb1_zp:
/* TODO */
        jr      opcode_end
/* 0x27 */
op_rmb2_zp:
/* TODO */
        jr      opcode_end
/* 0x37 */
op_rmb3_zp:
/* TODO */
        jr      opcode_end
/* 0x47 */
op_rmb4_zp:
/* TODO */
        jr      opcode_end
/* 0x57 */
op_rmb5_zp:
/* TODO */
        jr      opcode_end
/* 0x67 */
op_rmb6_zp:
/* TODO */
        jr      opcode_end
/* 0x77 */
op_rmb7_zp:
/* TODO */
        jr      opcode_end
/* 0x2A */
op_rol:
/* TODO */
        jr      opcode_end
/* 0x2E */
op_rol_ab:
/* TODO */
        jr      opcode_end
/* 0x3E */
op_rol_abx:
/* TODO */
        jr      opcode_end
/* 0x26 */
op_rol_zp:
/* TODO */
        jr      opcode_end
/* 0x36 */
op_rol_zpx:
/* TODO */
        jr      opcode_end
/* 0x6A */
op_ror:
/* TODO */
        jr      opcode_end
/* 0x6E */
op_ror_ab:
/* TODO */
        jr      opcode_end
/* 0x7E */
op_ror_abx:
/* TODO */
        jr      opcode_end
/* 0x66 */
op_ror_zp:
/* TODO */
        jr      opcode_end
/* 0x76 */
op_ror_zpx:
/* TODO */
        jr      opcode_end
/* 0x40 */
op_rti:
/* TODO */
        jr      opcode_end
/* 0x60 */
op_rts:
/* TODO */
        jr      opcode_end
/* 0x22 */
op_sax:
/* TODO */
        jr      opcode_end
/* 0x42 */
op_say:
/* TODO */
        jr      opcode_end
/* 0xED */
op_sbc_ab:
/* TODO */
        jr      opcode_end
/* 0xFD */
op_sbc_abx:
/* TODO */
        jr      opcode_end
/* 0xF9 */
op_sbc_aby:
/* TODO */
        jr      opcode_end
/* 0xE9 */
op_sbc_im:
/* TODO */
        jr      opcode_end
/* 0xE1 */
op_sbc_ix:
/* TODO */
        jr      opcode_end
/* 0xF1 */
op_sbc_iy:
/* TODO */
        jr      opcode_end
/* 0xE5 */
op_sbc_zp:
/* TODO */
        jr      opcode_end
/* 0xF2 */
op_sbc_zpind:
/* TODO */
        jr      opcode_end
/* 0xF5 */
op_sbc_zpx:
/* TODO */
        jr      opcode_end
/* 0x38 */
op_sec:
/* TODO */
        jr      opcode_end
/* 0xF8 */
op_sed:
/* TODO */
        jr      opcode_end
/* 0x78 */
op_sei:
/* TODO */
        jr      opcode_end
/* 0xF4 */
op_set:
/* TODO */
        jr      opcode_end
/* 0x87 */
op_smb0_zp:
/* TODO */
        jr      opcode_end
/* 0x97 */
op_smb1_zp:
/* TODO */
        jr      opcode_end
/* 0xA7 */
op_smb2_zp:
/* TODO */
        jr      opcode_end
/* 0xB7 */
op_smb3_zp:
/* TODO */
        jr      opcode_end
/* 0xC7 */
op_smb4_zp:
/* TODO */
        jr      opcode_end
/* 0xD7 */
op_smb5_zp:
/* TODO */
        jr      opcode_end
/* 0xE7 */
op_smb6_zp:
/* TODO */
        jr      opcode_end
/* 0xF7 */
op_smb7_zp:
/* TODO */
        jr      opcode_end
/* 0x03 */
op_st0_im:
/* TODO */
        jr      opcode_end
/* 0x13 */
op_st1_im:
/* TODO */
        jr      opcode_end
/* 0x23 */
op_st2_im:
/* TODO */
        jr      opcode_end
/* 0x8D */
op_sta_ab:
/* TODO */
        jr      opcode_end
/* 0x9D */
op_sta_abx:
/* TODO */
        jr      opcode_end
/* 0x99 */
op_sta_aby:
/* TODO */
        jr      opcode_end
/* 0x81 */
op_sta_ix:
/* TODO */
        jr      opcode_end
/* 0x91 */
op_sta_iy:
/* TODO */
        jr      opcode_end
/* 0x85 */
op_sta_zp:
/* TODO */
        jr      opcode_end
/* 0x92 */
op_sta_zpind:
/* TODO */
        jr      opcode_end
/* 0x95 */
op_sta_zpx:
/* TODO */
        jr      opcode_end
/* 0x8E */
op_stx_ab:
/* TODO */
        jr      opcode_end
/* 0x86 */
op_stx_zp:
/* TODO */
        jr      opcode_end
/* 0x96 */
op_stx_zpy:
/* TODO */
        jr      opcode_end
/* 0x8C */
op_sty_ab:
/* TODO */
        jr      opcode_end
/* 0x84 */
op_sty_zp:
/* TODO */
        jr      opcode_end
/* 0x94 */
op_sty_zpx:
/* TODO */
        jr      opcode_end
/* 0x9C */
op_stz_ab:
/* TODO */
        jr      opcode_end
/* 0x9E */
op_stz_abx:
/* TODO */
        jr      opcode_end
/* 0x64 */
op_stz_zp:
/* TODO */
        jr      opcode_end
/* 0x74 */
op_stz_zpx:
/* TODO */
        jr      opcode_end
/* 0x02 */
op_sxy:
/* TODO */
        jr      opcode_end
/* 0xF3 */
op_tai_blk:
/* TODO */
        jr      opcode_end
/* 0x53 */
op_tam_im:
/* TODO */
        jr      opcode_end
/* 0xAA */
op_tax:
/* TODO */
        jr      opcode_end
/* 0xA8 */
op_tay:
/* TODO */
        jr      opcode_end
/* 0xC3 */
op_tdd_blk:
/* TODO */
        jr      opcode_end
/* 0xE3 */
op_tia_blk:
/* TODO */
        jr      opcode_end
/* 0x73 */
op_tii_blk:
/* TODO */
        jr      opcode_end
/* 0xD3 */
op_tin_blk:
/* TODO */
        jr      opcode_end
/* 0x43 */
op_tma_im:
/* TODO */
        jr      opcode_end
/* 0x1C */
op_trb_ab:
/* TODO */
        jr      opcode_end
/* 0x14 */
op_trb_zp:
/* TODO */
        jr      opcode_end
/* 0x0C */
op_tsb_ab:
/* TODO */
        jr      opcode_end
/* 0x04 */
op_tsb_zp:
/* TODO */
        jr      opcode_end
/* 0x93 */
op_tst_imab:
/* TODO */
        jr      opcode_end
/* 0xB3 */
op_tst_imabx:
/* TODO */
        jr      opcode_end
/* 0x83 */
op_tst_imzp:
/* TODO */
        jr      opcode_end
/* 0xA3 */
op_tst_imzpx:
/* TODO */
        jr      opcode_end
/* 0xBA */
op_tsx:
/* TODO */
        jr      opcode_end
/* 0x8A */
op_txa:
/* TODO */
        jr      opcode_end
/* 0x9A */
op_txs:
/* TODO */
        jr      opcode_end
/* 0x98 */
op_tya:
/* TODO */
        jr      opcode_end
