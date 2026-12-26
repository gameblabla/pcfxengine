/* For late.S and vdc_wait */
	.global	cpuops, cpuops_end, cpuop_sei, cpuop_tai_blk, cpuop_tam_im, cpuop_tdd_blk, cpuop_tma_im, cpuop_tst_imzp, cpuop_tsx
	.global	_cpuop_st1_im, _cpuop_st2_im
	.set	_cpuop_st1_im, cpuop_st1_im
	.set	_cpuop_st2_im, cpuop_st2_im
cpuops:

/**** adc ****/
cpuop_adc_abx: /* 0x7D */
	ARD_ABX(OP_ADC)
	jr	op_adc
cpuop_adc_zpind: /* 0x72 */
	ARD_ZPIND(OP_ADC)
	jr	op_adc
cpuop_adc_im: /* 0x69 */
	ARD_IM(OP_ADC)
	jr	op_adc
cpuop_adc_zp: /* 0x65 */
	ARD_ZP(OP_ADC)
	jr	op_adc
cpuop_adc_iy: /* 0x71 */
	ARD_IY(OP_ADC)
	jr	op_adc
cpuop_adc_ix: /* 0x61 */
	ARD_IX(OP_ADC)
	jr	op_adc
cpuop_adc_aby: /* 0x79 */
	ARD_ABY(OP_ADC)
	jr	op_adc
cpuop_adc_zpx: /* 0x75 */
	ARD_ZPX(OP_ADC)
	jr	op_adc
cpuop_adc_ab: /* 0x6D */
	ARD_AB(OP_ADC)
	jr	op_adc

/**** and ****/
cpuop_and_zpind: /* 0x32 */
	ARD_ZPIND(OP_AND)
	jr	end_znt
cpuop_and_aby: /* 0x39 */
	ARD_ABY(OP_AND)
	jr	end_znt
cpuop_and_ix: /* 0x21 */
	ARD_IX(OP_AND)
	jr	end_znt
cpuop_and_ab: /* 0x2D */
	ARD_AB(OP_AND)
	jr	end_znt
cpuop_and_abx: /* 0x3D */
	ARD_ABX(OP_AND)
	jr	end_znt
cpuop_and_im: /* 0x29 */
	ARD_IM(OP_AND)
	jr	end_znt
cpuop_and_zpx: /* 0x35 */
	ARD_ZPX(OP_AND)
	jr	end_znt
cpuop_and_iy: /* 0x31 */
	ARD_IY(OP_AND)
	jr	end_znt
cpuop_and_zp: /* 0x25 */
	ARD_ZP(OP_AND)
	jr	end_znt

/**** asl ****/
cpuop_asl_a: /* 0x0A */
	ARW_A(OP_ASL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_asl_zp: /* 0x06 */
	ARW_ZP(OP_ASL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_asl_abx: /* 0x1E */
	ARW_ABX(OP_ASL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_asl_ab: /* 0x0E */
	ARW_AB(OP_ASL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_asl_zpx: /* 0x16 */
	ARW_ZPX(OP_ASL)
	mov	ERG_PARAM, r10
	jr	end_zn

/**** bbr0 ****/
cpuop_bbr0_zp: /* 0x0F */
	ARD_ZPREL(OP_BBR0)
	jr	opcode_end

/**** bbr1 ****/
cpuop_bbr1_zp: /* 0x1F */
	ARD_ZPREL(OP_BBR1)
	jr	opcode_end

/**** bbr2 ****/
cpuop_bbr2_zp: /* 0x2F */
	ARD_ZPREL(OP_BBR2)
	jr	opcode_end

/**** bbr3 ****/
cpuop_bbr3_zp: /* 0x3F */
	ARD_ZPREL(OP_BBR3)
	jr	opcode_end

/**** bbr4 ****/
cpuop_bbr4_zp: /* 0x4F */
	ARD_ZPREL(OP_BBR4)
	jr	opcode_end

/**** bbr5 ****/
cpuop_bbr5_zp: /* 0x5F */
	ARD_ZPREL(OP_BBR5)
	jr	opcode_end

/**** bbr6 ****/
cpuop_bbr6_zp: /* 0x6F */
	ARD_ZPREL(OP_BBR6)
	jr	opcode_end

/**** bbr7 ****/
cpuop_bbr7_zp: /* 0x7F */
	ARD_ZPREL(OP_BBR7)
	jr	opcode_end

/**** bbs0 ****/
cpuop_bbs0_zp: /* 0x8F */
	ARD_ZPREL(OP_BBS0)
	jr	opcode_end

/**** bbs1 ****/
cpuop_bbs1_zp: /* 0x9F */
	ARD_ZPREL(OP_BBS1)
	jr	opcode_end

/**** bbs2 ****/
cpuop_bbs2_zp: /* 0xAF */
	ARD_ZPREL(OP_BBS2)
	jr	opcode_end

/**** bbs3 ****/
cpuop_bbs3_zp: /* 0xBF */
	ARD_ZPREL(OP_BBS3)
	jr	opcode_end

/**** bbs4 ****/
cpuop_bbs4_zp: /* 0xCF */
	ARD_ZPREL(OP_BBS4)
	jr	opcode_end

/**** bbs5 ****/
cpuop_bbs5_zp: /* 0xDF */
	ARD_ZPREL(OP_BBS5)
	jr	opcode_end

/**** bbs6 ****/
cpuop_bbs6_zp: /* 0xEF */
	ARD_ZPREL(OP_BBS6)
	jr	opcode_end

/**** bbs7 ****/
cpuop_bbs7_zp: /* 0xFF */
	ARD_ZPREL(OP_BBS7)
	jr	opcode_end

/**** bcc ****/
cpuop_bcc_rel: /* 0x90 */
	OP_BCC
	jr	opcode_end

/**** bcs ****/
cpuop_bcs_rel: /* 0xB0 */
	OP_BCS
	jr	opcode_end

/**** beq ****/
cpuop_beq_rel: /* 0xF0 */
	OP_BEQ
	jr	opcode_end

/**** bit ****/
cpuop_bit_zp: /* 0x24 */
	ARD_ZP(OP_BIT)
	jr	opcode_end
cpuop_bit_im: /* 0x89 */
	ARD_IM(OP_BIT)
	jr	opcode_end
cpuop_bit_abx: /* 0x3C */
	ARD_ABX(OP_BIT)
	jr	opcode_end
cpuop_bit_zpx: /* 0x34 */
	ARD_ZPX(OP_BIT)
	jr	opcode_end
cpuop_bit_ab: /* 0x2C */
	ARD_AB(OP_BIT)
	jr	opcode_end

/**** bmi ****/
cpuop_bmi_rel: /* 0x30 */
	OP_BMI
	jr	opcode_end

/**** bne ****/
cpuop_bne_rel: /* 0xD0 */
	OP_BNE
	jr	opcode_end

/**** bpl ****/
cpuop_bpl_rel: /* 0x10 */
	OP_BPL
	jr	opcode_end

/**** bra ****/
cpuop_bra_rel: /* 0x80 */
	ARD_REL(OP_BRA)
	jr	opcode_end

/**** brk ****/
cpuop_brk: /* 0x00 */
	OP_BRK
	jr	opcode_end

/**** bsr ****/
cpuop_bsr_rel: /* 0x44 */
	ARD_REL(OP_BSR)
	jr	jump_end_T

/**** bvc ****/
cpuop_bvc_rel: /* 0x50 */
	OP_BVC
	jr	opcode_end

/**** bvs ****/
cpuop_bvs_rel: /* 0x70 */
	OP_BVS
	jr	opcode_end

/**** cla ****/
cpuop_cla: /* 0x62 */
	OP_CLA
	jr	opcode_end

/**** clc ****/
cpuop_clc: /* 0x18 */
	OP_CLC
	jr	opcode_end

/**** cld ****/
cpuop_cld: /* 0xD8 */
	OP_CLD
	jr	opcode_end

/**** cli ****/
cpuop_cli: /* 0x58 */
	OP_CLI
	jal	_cpu_unmasked_step
	jr	opcode_end

/**** clv ****/
cpuop_clv: /* 0xB8 */
	OP_CLV
	jr	opcode_end

/**** clx ****/
cpuop_clx: /* 0x82 */
	OP_CLX
	jr	opcode_end

/**** cly ****/
cpuop_cly: /* 0xC2 */
	OP_CLY
	jr	opcode_end

/**** cmp ****/
cpuop_cmp_ix: /* 0xC1 */
	ARD_IX(OP_CMP)
	jr	op_cmp
cpuop_cmp_zpind: /* 0xD2 */
	ARD_ZPIND(OP_CMP)
	jr	op_cmp
cpuop_cmp_abx: /* 0xDD */
	ARD_ABX(OP_CMP)
	jr	op_cmp
cpuop_cmp_iy: /* 0xD1 */
	ARD_IY(OP_CMP)
	jr	op_cmp
cpuop_cmp_im: /* 0xC9 */
	ARD_IM(OP_CMP)
	jr	op_cmp
cpuop_cmp_zpx: /* 0xD5 */
	ARD_ZPX(OP_CMP)
	jr	op_cmp
cpuop_cmp_ab: /* 0xCD */
	ARD_AB(OP_CMP)
	jr	op_cmp
cpuop_cmp_aby: /* 0xD9 */
	ARD_ABY(OP_CMP)
	jr	op_cmp
cpuop_cmp_zp: /* 0xC5 */
	ARD_ZP(OP_CMP)
	jr	op_cmp

/**** cpx ****/
cpuop_cpx_im: /* 0xE0 */
	ARD_IM(OP_CPX)
	jr	op_cmp
cpuop_cpx_zp: /* 0xE4 */
	ARD_ZP(OP_CPX)
	jr	op_cmp
cpuop_cpx_ab: /* 0xEC */
	ARD_AB(OP_CPX)
	jr	op_cmp

/**** cpy ****/
cpuop_cpy_ab: /* 0xCC */
	ARD_AB(OP_CPY)
	jr	op_cmp
cpuop_cpy_zp: /* 0xC4 */
	ARD_ZP(OP_CPY)
	jr	op_cmp
cpuop_cpy_im: /* 0xC0 */
	ARD_IM(OP_CPY)
	jr	op_cmp

/**** csh ****/
cpuop_csh: /* 0xD4 */
	OP_CSH
	jr	opcode_end

/**** csl ****/
cpuop_csl: /* 0x54 */
	OP_CSL
	jr	opcode_end

/**** dec ****/
cpuop_dec_zp: /* 0xC6 */
	ARW_ZP(OP_DEC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_dec_zpx: /* 0xD6 */
	ARW_ZPX(OP_DEC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_dec_a: /* 0x3A */
	ARW_A(OP_DEC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_dec_abx: /* 0xDE */
	ARW_ABX(OP_DEC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_dec_ab: /* 0xCE */
	ARW_AB(OP_DEC)
	mov	ERG_PARAM, r10
	jr	end_zn

/**** dex ****/
cpuop_dex: /* 0xCA */
	OP_DEX
	jr	index_end

/**** dey ****/
cpuop_dey: /* 0x88 */
	OP_DEY
	jr	index_end

/**** eor ****/
cpuop_eor_abx: /* 0x5D */
	ARD_ABX(OP_EOR)
	jr	end_znt
cpuop_eor_iy: /* 0x51 */
	ARD_IY(OP_EOR)
	jr	end_znt
cpuop_eor_ab: /* 0x4D */
	ARD_AB(OP_EOR)
	jr	end_znt
cpuop_eor_zpind: /* 0x52 */
	ARD_ZPIND(OP_EOR)
	jr	end_znt
cpuop_eor_zpx: /* 0x55 */
	ARD_ZPX(OP_EOR)
	jr	end_znt
cpuop_eor_aby: /* 0x59 */
	ARD_ABY(OP_EOR)
	jr	end_znt
cpuop_eor_im: /* 0x49 */
	ARD_IM(OP_EOR)
	jr	end_znt
cpuop_eor_zp: /* 0x45 */
	ARD_ZP(OP_EOR)
	jr	end_znt
cpuop_eor_ix: /* 0x41 */
	ARD_IX(OP_EOR)
	jr	end_znt

/**** inc ****/
cpuop_inc_zpx: /* 0xF6 */
	ARW_ZPX(OP_INC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_inc_abx: /* 0xFE */
	ARW_ABX(OP_INC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_inc_zp: /* 0xE6 */
	ARW_ZP(OP_INC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_inc_a: /* 0x1A */
	ARW_A(OP_INC)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_inc_ab: /* 0xEE */
	ARW_AB(OP_INC)
	mov	ERG_PARAM, r10
	jr	end_zn

/**** inx ****/
cpuop_inx: /* 0xE8 */
	OP_INX
	jr	index_end

/**** iny ****/
cpuop_iny: /* 0xC8 */
	OP_INY
	jr	index_end

/**** jmp ****/
cpuop_jmp_abindx: /* 0x7C */
	ARD_ABINDX(OP_JMP)
	jr	jump_end_T
cpuop_jmp_abind: /* 0x6C */
	ARD_ABIND(OP_JMP)
	jr	jump_end_T
cpuop_jmp_abadr: /* 0x4C */
	ADDR_AB
	mov	ERG_PC, r12
	sub	ERG_ADR, r12
	addi	-3, ERG_PC, r11		/* address of the jump */
	mov	ERG_ADR, ERG_PC
	add	-1, r12			/* as if it had two bytes */
	jr	jump_back

/**** jsr ****/
cpuop_jsr_abadr: /* 0x20 */
	ARD_ABADR(OP_JSR)
	jr	jump_end_T

/**** lda ****/
cpuop_lda_iy: /* 0xB1 */
	ARD_IY(OP_LDA)
	jr	end_zn
cpuop_lda_ab: /* 0xAD */
	ARD_AB(OP_LDA)
	jr	end_zn
cpuop_lda_zpx: /* 0xB5 */
	ARD_ZPX(OP_LDA)
	jr	end_zn
cpuop_lda_im: /* 0xA9 */
	ARD_IM(OP_LDA)
	jr	end_zn
cpuop_lda_aby: /* 0xB9 */
	ARD_ABY(OP_LDA)
	jr	end_zn
cpuop_lda_ix: /* 0xA1 */
	ARD_IX(OP_LDA)
	jr	end_zn
cpuop_lda_abx: /* 0xBD */
	ARD_ABX(OP_LDA)
	jr	end_zn
cpuop_lda_zpind: /* 0xB2 */
	ARD_ZPIND(OP_LDA)
	jr	end_zn
cpuop_lda_zp: /* 0xA5 */
	ARD_ZP(OP_LDA)
	jr	end_zn

/**** ldx ****/
cpuop_ldx_im: /* 0xA2 */
	ARD_IM(OP_LDX)
	jr	end_zn
cpuop_ldx_zpy: /* 0xB6 */
	ARD_ZPY(OP_LDX)
	jr	end_zn
cpuop_ldx_zp: /* 0xA6 */
	ARD_ZP(OP_LDX)
	jr	end_zn
cpuop_ldx_aby: /* 0xBE */
	ARD_ABY(OP_LDX)
	jr	end_zn
cpuop_ldx_ab: /* 0xAE */
	ARD_AB(OP_LDX)
	jr	end_zn

/**** ldy ****/
cpuop_ldy_ab: /* 0xAC */
	ARD_AB(OP_LDY)
	jr	end_zn
cpuop_ldy_zpx: /* 0xB4 */
	ARD_ZPX(OP_LDY)
	jr	end_zn
cpuop_ldy_zp: /* 0xA4 */
	ARD_ZP(OP_LDY)
	jr	end_zn
cpuop_ldy_im: /* 0xA0 */
	ARD_IM(OP_LDY)
	jr	end_zn
cpuop_ldy_abx: /* 0xBC */
	ARD_ABX(OP_LDY)
	jr	end_zn

/**** lsr ****/
cpuop_lsr_a: /* 0x4A */
	ARW_A(OP_LSR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_lsr_ab: /* 0x4E */
	ARW_AB(OP_LSR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_lsr_abx: /* 0x5E */
	ARW_ABX(OP_LSR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_lsr_zp: /* 0x46 */
	ARW_ZP(OP_LSR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_lsr_zpx: /* 0x56 */
	ARW_ZPX(OP_LSR)
	mov	ERG_PARAM, r10
	jr	end_zn

/**** nop ****/
cpuop_nop: /* 0xEA */
	OP_NOP
	jr	opcode_end

/**** ora ****/
cpuop_ora_im: /* 0x09 */
	ARD_IM(OP_ORA)
	jr	end_znt
cpuop_ora_ix: /* 0x01 */
	ARD_IX(OP_ORA)
	jr	end_znt
cpuop_ora_zpx: /* 0x15 */
	ARD_ZPX(OP_ORA)
	jr	end_znt
cpuop_ora_iy: /* 0x11 */
	ARD_IY(OP_ORA)
	jr	end_znt
cpuop_ora_zp: /* 0x05 */
	ARD_ZP(OP_ORA)
	jr	end_znt
cpuop_ora_abx: /* 0x1D */
	ARD_ABX(OP_ORA)
	jr	end_znt
cpuop_ora_ab: /* 0x0D */
	ARD_AB(OP_ORA)
	jr	end_znt
cpuop_ora_aby: /* 0x19 */
	ARD_ABY(OP_ORA)
	jr	end_znt
cpuop_ora_zpind: /* 0x12 */
	ARD_ZPIND(OP_ORA)
	jr	end_znt

/**** pha ****/
cpuop_pha: /* 0x48 */
	OP_PHA
	jr	opcode_end

/**** php ****/
cpuop_php: /* 0x08 */
	OP_PHP
	jr	opcode_end

/**** phx ****/
cpuop_phx: /* 0xDA */
	OP_PHX
	jr	opcode_end

/**** phy ****/
cpuop_phy: /* 0x5A */
	OP_PHY
	jr	opcode_end

/**** pla ****/
cpuop_pla: /* 0x68 */
	OP_PLA
	jr	end_zn

/**** plp ****/
cpuop_plp: /* 0x28 */
	OP_PLP
	jal	_cpu_unmasked_step
	jr	opcode_end_skip_T

/**** plx ****/
cpuop_plx: /* 0xFA */
	OP_PLX
	jr	end_zn

/**** ply ****/
cpuop_ply: /* 0x7A */
	OP_PLY
	jr	end_zn

/**** rmb0 ****/
cpuop_rmb0_zp: /* 0x07 */
	ARW_ZP(OP_RMB0)
	jr	opcode_end

/**** rmb1 ****/
cpuop_rmb1_zp: /* 0x17 */
	ARW_ZP(OP_RMB1)
	jr	opcode_end

/**** rmb2 ****/
cpuop_rmb2_zp: /* 0x27 */
	ARW_ZP(OP_RMB2)
	jr	opcode_end

/**** rmb3 ****/
cpuop_rmb3_zp: /* 0x37 */
	ARW_ZP(OP_RMB3)
	jr	opcode_end

/**** rmb4 ****/
cpuop_rmb4_zp: /* 0x47 */
	ARW_ZP(OP_RMB4)
	jr	opcode_end

/**** rmb5 ****/
cpuop_rmb5_zp: /* 0x57 */
	ARW_ZP(OP_RMB5)
	jr	opcode_end

/**** rmb6 ****/
cpuop_rmb6_zp: /* 0x67 */
	ARW_ZP(OP_RMB6)
	jr	opcode_end

/**** rmb7 ****/
cpuop_rmb7_zp: /* 0x77 */
	ARW_ZP(OP_RMB7)
	jr	opcode_end

/**** rol ****/
cpuop_rol_ab: /* 0x2E */
	ARW_AB(OP_ROL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_rol_a: /* 0x2A */
	ARW_A(OP_ROL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_rol_zpx: /* 0x36 */
	ARW_ZPX(OP_ROL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_rol_abx: /* 0x3E */
	ARW_ABX(OP_ROL)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_rol_zp: /* 0x26 */
	ARW_ZP(OP_ROL)
	mov	ERG_PARAM, r10
	jr	end_zn

/**** ror ****/
cpuop_ror_zp: /* 0x66 */
	ARW_ZP(OP_ROR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_ror_abx: /* 0x7E */
	ARW_ABX(OP_ROR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_ror_ab: /* 0x6E */
	ARW_AB(OP_ROR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_ror_a: /* 0x6A */
	ARW_A(OP_ROR)
	mov	ERG_PARAM, r10
	jr	end_zn
cpuop_ror_zpx: /* 0x76 */
	ARW_ZPX(OP_ROR)
	mov	ERG_PARAM, r10
	jr	end_zn

/**** rti ****/
cpuop_rti: /* 0x40 */
	OP_RTI
	jal	_cpu_unmasked
	jr	jump_end

/**** rts ****/
cpuop_rts: /* 0x60 */
	OP_RTS
	jr	jump_end_T

/**** sax ****/
cpuop_sax: /* 0x22 */
	OP_SAX
	jr	opcode_end

/**** say ****/
cpuop_say: /* 0x42 */
	OP_SAY
	jr	opcode_end

/**** sbc ****/
cpuop_sbc_abx: /* 0xFD */
	ARD_ABX(OP_SBC)
	jr	op_sbc
cpuop_sbc_zp: /* 0xE5 */
	ARD_ZP(OP_SBC)
	jr	op_sbc
cpuop_sbc_ix: /* 0xE1 */
	ARD_IX(OP_SBC)
	jr	op_sbc
cpuop_sbc_im: /* 0xE9 */
	ARD_IM(OP_SBC)
	jr	op_sbc
cpuop_sbc_aby: /* 0xF9 */
	ARD_ABY(OP_SBC)
	jr	op_sbc
cpuop_sbc_zpx: /* 0xF5 */
	ARD_ZPX(OP_SBC)
	jr	op_sbc
cpuop_sbc_zpind: /* 0xF2 */
	ARD_ZPIND(OP_SBC)
	jr	op_sbc
cpuop_sbc_iy: /* 0xF1 */
	ARD_IY(OP_SBC)
	jr	op_sbc
cpuop_sbc_ab: /* 0xED */
	ARD_AB(OP_SBC)
	jr	op_sbc

/**** sec ****/
cpuop_sec: /* 0x38 */
	OP_SEC
	jr	opcode_end

/**** sed ****/
cpuop_sed: /* 0xF8 */
	OP_SED
	jr	opcode_end

/**** sei ****/
cpuop_sei: /* 0x78 */
	OP_SEI
	jr	opcode_end

/**** set ****/
cpuop_set: /* 0xF4 */
	OP_SET
	jr	opcode_end_skip_T

/**** smb0 ****/
cpuop_smb0_zp: /* 0x87 */
	ARW_ZP(OP_SMB0)
	jr	opcode_end

/**** smb1 ****/
cpuop_smb1_zp: /* 0x97 */
	ARW_ZP(OP_SMB1)
	jr	opcode_end

/**** smb2 ****/
cpuop_smb2_zp: /* 0xA7 */
	ARW_ZP(OP_SMB2)
	jr	opcode_end

/**** smb3 ****/
cpuop_smb3_zp: /* 0xB7 */
	ARW_ZP(OP_SMB3)
	jr	opcode_end

/**** smb4 ****/
cpuop_smb4_zp: /* 0xC7 */
	ARW_ZP(OP_SMB4)
	jr	opcode_end

/**** smb5 ****/
cpuop_smb5_zp: /* 0xD7 */
	ARW_ZP(OP_SMB5)
	jr	opcode_end

/**** smb6 ****/
cpuop_smb6_zp: /* 0xE7 */
	ARW_ZP(OP_SMB6)
	jr	opcode_end

/**** smb7 ****/
cpuop_smb7_zp: /* 0xF7 */
	ARW_ZP(OP_SMB7)
	jr	opcode_end

/**** st0 ****/
cpuop_st0_im: /* 0x03 */
	ARD_IM(OP_ST0)
	jr	opcode_end

/**** st1 ****/
cpuop_st1_im: /* 0x13 */
	ARD_IM(OP_ST1)
	jr	opcode_end

/**** st2 ****/
cpuop_st2_im: /* 0x23 */
	ARD_IM(OP_ST2)
	jr	opcode_end

/**** sta ****/
cpuop_sta_ix: /* 0x81 */
	AWR_IX(OP_STA)
	jr	opcode_end
cpuop_sta_zpx: /* 0x95 */
	AWR_ZPX(OP_STA)
	jr	opcode_end
cpuop_sta_abx: /* 0x9D */
	AWR_ABX(OP_STA)
	jr	opcode_end
cpuop_sta_zp: /* 0x85 */
	AWR_ZP(OP_STA)
	jr	opcode_end
cpuop_sta_aby: /* 0x99 */
	AWR_ABY(OP_STA)
	jr	opcode_end
cpuop_sta_ab: /* 0x8D */
	AWR_AB(OP_STA)
	jr	opcode_end
cpuop_sta_zpind: /* 0x92 */
	AWR_ZPIND(OP_STA)
	jr	opcode_end
cpuop_sta_iy: /* 0x91 */
	AWR_IY(OP_STA)
	jr	opcode_end

/**** stx ****/
cpuop_stx_zpy: /* 0x96 */
	AWR_ZPY(OP_STX)
	jr	opcode_end
cpuop_stx_ab: /* 0x8E */
	AWR_AB(OP_STX)
	jr	opcode_end
cpuop_stx_zp: /* 0x86 */
	AWR_ZP(OP_STX)
	jr	opcode_end

/**** sty ****/
cpuop_sty_zp: /* 0x84 */
	AWR_ZP(OP_STY)
	jr	opcode_end
cpuop_sty_zpx: /* 0x94 */
	AWR_ZPX(OP_STY)
	jr	opcode_end
cpuop_sty_ab: /* 0x8C */
	AWR_AB(OP_STY)
	jr	opcode_end

/**** stz ****/
cpuop_stz_zp: /* 0x64 */
	AWR_ZP(OP_STZ)
	jr	opcode_end
cpuop_stz_zpx: /* 0x74 */
	AWR_ZPX(OP_STZ)
	jr	opcode_end
cpuop_stz_ab: /* 0x9C */
	AWR_AB(OP_STZ)
	jr	opcode_end
cpuop_stz_abx: /* 0x9E */
	AWR_ABX(OP_STZ)
	jr	opcode_end

/**** sxy ****/
cpuop_sxy: /* 0x02 */
	OP_SXY
	jr	opcode_end

/**** tai ****/
cpuop_tai_blk: /* 0xF3 */
	ARD_BLK(OP_TAI)
	jr	opcode_end

/**** tam ****/
cpuop_tam_im: /* 0x53 */
	ARD_IM(OP_TAM)
	jr	opcode_end

/**** tax ****/
cpuop_tax: /* 0xAA */
	OP_TAX
	jr	end_zn

/**** tay ****/
cpuop_tay: /* 0xA8 */
	OP_TAY
	jr	end_zn

/**** tdd ****/
cpuop_tdd_blk: /* 0xC3 */
	ARD_BLK(OP_TDD)
	jr	opcode_end

/**** tia ****/
cpuop_tia_blk: /* 0xE3 */
	ARD_BLK(OP_TIA)
	jr	opcode_end

/**** tii ****/
cpuop_tii_blk: /* 0x73 */
	ARD_BLK(OP_TII)
	jr	opcode_end

/**** tin ****/
cpuop_tin_blk: /* 0xD3 */
	ARD_BLK(OP_TIN)
	jr	opcode_end

/**** tma ****/
cpuop_tma_im: /* 0x43 */
	ARD_IM(OP_TMA)
	jr	opcode_end

/**** trb ****/
cpuop_trb_zp: /* 0x14 */
	ARW_ZP(OP_TRB)
	jr	opcode_end
cpuop_trb_ab: /* 0x1C */
	ARW_AB(OP_TRB)
	jr	opcode_end

/**** tsb ****/
cpuop_tsb_zp: /* 0x04 */
	ARW_ZP(OP_TSB)
	jr	opcode_end
cpuop_tsb_ab: /* 0x0C */
	ARW_AB(OP_TSB)
	jr	opcode_end

/**** tst ****/
cpuop_tst_imzp: /* 0x83 */
	ARD_IMZP(OP_TST)
	jr	opcode_end
cpuop_tst_imabx: /* 0xB3 */
	ARD_IMABX(OP_TST)
	jr	opcode_end
cpuop_tst_imab: /* 0x93 */
	ARD_IMAB(OP_TST)
	jr	opcode_end
cpuop_tst_imzpx: /* 0xA3 */
	ARD_IMZPX(OP_TST)
	jr	opcode_end

/**** tsx ****/
cpuop_tsx: /* 0xBA */
	OP_TSX
	jr	end_zn

/**** txa ****/
cpuop_txa: /* 0x8A */
	OP_TXA
	jr	end_zn

/**** txs ****/
cpuop_txs: /* 0x9A */
	OP_TXS
	jr	opcode_end

/**** tya ****/
cpuop_tya: /* 0x98 */
	OP_TYA
	jr	end_zn

cpuops_end:
/* Conditional branches cost two more cycles when taken. */
branch_taken:			/* r10 = offset */
	add	1, ERG_PC
	mov	r10, ERG_PARAM
	mov	-2, r11
	add	ERG_PC, ERG_PARAM
	shl	ERG_SHIFT, r11
branch_to:
	add	r11, ERG_LEFT
	andi	0xFFFF, ERG_PARAM, ERG_PARAM
	mov	ERG_PC, r12
	sub	ERG_PARAM, r12
	addi	-2, ERG_PC, r11		/* address of the branch */
	mov	ERG_PARAM, ERG_PC
jump_back:
	/* Short backward branches may close a wait loop. */
	cmp	2, r12
	blt	9f
	addi	-24, r12, r0
	bgt	9f
	cmp	0, ERG_LEFT
	ble	9f
	mov	r11, r12
	ld.h	LOW_IDLE_LAST[r0], r11
	shl	16, r12
	sar	16, r12
	cmp	r11, r12
	bne	1f
	andi	0x3F, r12, r11
	shl	1, r11
	ld.h	LOW_IDLE_NEG[r11], r11
	cmp	r11, r12
	be	9f
	jr	idle_try
1:	st.h	r12, LOW_IDLE_LAST[r0]
9:	jr	jump_end_T
_cpu_live2_end:

/* One aligned load gives the signed cost and the handler address.
 * All executable code lives in the PC-FX's 2 MiB main RAM. */
	.balign 16
	.global	_cpu_tbl_base
_cpu_tbl_base:
	.long	cpuop_brk + (-8 << 24) /* 00 */
	.long	cpuop_ora_ix + (-7 << 24) /* 01 */
	.long	cpuop_sxy + (-3 << 24) /* 02 */
	.long	cpuop_st0_im + (-5 << 24) /* 03 */
	.long	cpuop_tsb_zp + (-6 << 24) /* 04 */
	.long	cpuop_ora_zp + (-4 << 24) /* 05 */
	.long	cpuop_asl_zp + (-6 << 24) /* 06 */
	.long	cpuop_rmb0_zp + (-7 << 24) /* 07 */
	.long	cpuop_php + (-3 << 24) /* 08 */
	.long	cpuop_ora_im + (-2 << 24) /* 09 */
	.long	cpuop_asl_a + (-2 << 24) /* 0A */
	.long	cpuop_BAD + (-2 << 24) /* 0B */
	.long	cpuop_tsb_ab + (-7 << 24) /* 0C */
	.long	cpuop_ora_ab + (-5 << 24) /* 0D */
	.long	cpuop_asl_ab + (-7 << 24) /* 0E */
	.long	cpuop_bbr0_zp + (-6 << 24) /* 0F */
	.long	cpuop_bpl_rel + (-2 << 24) /* 10 */
	.long	cpuop_ora_iy + (-7 << 24) /* 11 */
	.long	cpuop_ora_zpind + (-7 << 24) /* 12 */
	.long	cpuop_st1_im + (-5 << 24) /* 13 */
	.long	cpuop_trb_zp + (-6 << 24) /* 14 */
	.long	cpuop_ora_zpx + (-4 << 24) /* 15 */
	.long	cpuop_asl_zpx + (-6 << 24) /* 16 */
	.long	cpuop_rmb1_zp + (-7 << 24) /* 17 */
	.long	cpuop_clc + (-2 << 24) /* 18 */
	.long	cpuop_ora_aby + (-5 << 24) /* 19 */
	.long	cpuop_inc_a + (-2 << 24) /* 1A */
	.long	cpuop_BAD + (-2 << 24) /* 1B */
	.long	cpuop_trb_ab + (-7 << 24) /* 1C */
	.long	cpuop_ora_abx + (-5 << 24) /* 1D */
	.long	cpuop_asl_abx + (-7 << 24) /* 1E */
	.long	cpuop_bbr1_zp + (-6 << 24) /* 1F */
	.long	cpuop_jsr_abadr + (-7 << 24) /* 20 */
	.long	cpuop_and_ix + (-7 << 24) /* 21 */
	.long	cpuop_sax + (-3 << 24) /* 22 */
	.long	cpuop_st2_im + (-5 << 24) /* 23 */
	.long	cpuop_bit_zp + (-4 << 24) /* 24 */
	.long	cpuop_and_zp + (-4 << 24) /* 25 */
	.long	cpuop_rol_zp + (-6 << 24) /* 26 */
	.long	cpuop_rmb2_zp + (-7 << 24) /* 27 */
	.long	cpuop_plp + (-4 << 24) /* 28 */
	.long	cpuop_and_im + (-2 << 24) /* 29 */
	.long	cpuop_rol_a + (-2 << 24) /* 2A */
	.long	cpuop_BAD + (-2 << 24) /* 2B */
	.long	cpuop_bit_ab + (-5 << 24) /* 2C */
	.long	cpuop_and_ab + (-5 << 24) /* 2D */
	.long	cpuop_rol_ab + (-7 << 24) /* 2E */
	.long	cpuop_bbr2_zp + (-6 << 24) /* 2F */
	.long	cpuop_bmi_rel + (-2 << 24) /* 30 */
	.long	cpuop_and_iy + (-7 << 24) /* 31 */
	.long	cpuop_and_zpind + (-7 << 24) /* 32 */
	.long	cpuop_BAD + (-2 << 24) /* 33 */
	.long	cpuop_bit_zpx + (-4 << 24) /* 34 */
	.long	cpuop_and_zpx + (-4 << 24) /* 35 */
	.long	cpuop_rol_zpx + (-6 << 24) /* 36 */
	.long	cpuop_rmb3_zp + (-7 << 24) /* 37 */
	.long	cpuop_sec + (-2 << 24) /* 38 */
	.long	cpuop_and_aby + (-5 << 24) /* 39 */
	.long	cpuop_dec_a + (-2 << 24) /* 3A */
	.long	cpuop_BAD + (-2 << 24) /* 3B */
	.long	cpuop_bit_abx + (-5 << 24) /* 3C */
	.long	cpuop_and_abx + (-5 << 24) /* 3D */
	.long	cpuop_rol_abx + (-7 << 24) /* 3E */
	.long	cpuop_bbr3_zp + (-6 << 24) /* 3F */
	.long	cpuop_rti + (-7 << 24) /* 40 */
	.long	cpuop_eor_ix + (-7 << 24) /* 41 */
	.long	cpuop_say + (-3 << 24) /* 42 */
	.long	cpuop_tma_im + (-4 << 24) /* 43 */
	.long	cpuop_bsr_rel + (-8 << 24) /* 44 */
	.long	cpuop_eor_zp + (-4 << 24) /* 45 */
	.long	cpuop_lsr_zp + (-6 << 24) /* 46 */
	.long	cpuop_rmb4_zp + (-7 << 24) /* 47 */
	.long	cpuop_pha + (-3 << 24) /* 48 */
	.long	cpuop_eor_im + (-2 << 24) /* 49 */
	.long	cpuop_lsr_a + (-2 << 24) /* 4A */
	.long	cpuop_BAD + (-2 << 24) /* 4B */
	.long	cpuop_jmp_abadr + (-4 << 24) /* 4C */
	.long	cpuop_eor_ab + (-5 << 24) /* 4D */
	.long	cpuop_lsr_ab + (-7 << 24) /* 4E */
	.long	cpuop_bbr4_zp + (-6 << 24) /* 4F */
	.long	cpuop_bvc_rel + (-2 << 24) /* 50 */
	.long	cpuop_eor_iy + (-7 << 24) /* 51 */
	.long	cpuop_eor_zpind + (-7 << 24) /* 52 */
	.long	cpuop_tam_im + (-5 << 24) /* 53 */
	.long	cpuop_csl + (-3 << 24) /* 54 */
	.long	cpuop_eor_zpx + (-4 << 24) /* 55 */
	.long	cpuop_lsr_zpx + (-6 << 24) /* 56 */
	.long	cpuop_rmb5_zp + (-7 << 24) /* 57 */
	.long	cpuop_cli + (-2 << 24) /* 58 */
	.long	cpuop_eor_aby + (-5 << 24) /* 59 */
	.long	cpuop_phy + (-3 << 24) /* 5A */
	.long	cpuop_BAD + (-2 << 24) /* 5B */
	.long	cpuop_BAD + (-2 << 24) /* 5C */
	.long	cpuop_eor_abx + (-5 << 24) /* 5D */
	.long	cpuop_lsr_abx + (-7 << 24) /* 5E */
	.long	cpuop_bbr5_zp + (-6 << 24) /* 5F */
	.long	cpuop_rts + (-7 << 24) /* 60 */
	.long	cpuop_adc_ix + (-7 << 24) /* 61 */
	.long	cpuop_cla + (-2 << 24) /* 62 */
	.long	cpuop_BAD + (-2 << 24) /* 63 */
	.long	cpuop_stz_zp + (-4 << 24) /* 64 */
	.long	cpuop_adc_zp + (-4 << 24) /* 65 */
	.long	cpuop_ror_zp + (-6 << 24) /* 66 */
	.long	cpuop_rmb6_zp + (-7 << 24) /* 67 */
	.long	cpuop_pla + (-4 << 24) /* 68 */
	.long	cpuop_adc_im + (-2 << 24) /* 69 */
	.long	cpuop_ror_a + (-2 << 24) /* 6A */
	.long	cpuop_BAD + (-2 << 24) /* 6B */
	.long	cpuop_jmp_abind + (-7 << 24) /* 6C */
	.long	cpuop_adc_ab + (-5 << 24) /* 6D */
	.long	cpuop_ror_ab + (-7 << 24) /* 6E */
	.long	cpuop_bbr6_zp + (-6 << 24) /* 6F */
	.long	cpuop_bvs_rel + (-2 << 24) /* 70 */
	.long	cpuop_adc_iy + (-7 << 24) /* 71 */
	.long	cpuop_adc_zpind + (-7 << 24) /* 72 */
	.long	cpuop_tii_blk + (-17 << 24) /* 73 */
	.long	cpuop_stz_zpx + (-4 << 24) /* 74 */
	.long	cpuop_adc_zpx + (-4 << 24) /* 75 */
	.long	cpuop_ror_zpx + (-6 << 24) /* 76 */
	.long	cpuop_rmb7_zp + (-7 << 24) /* 77 */
	.long	cpuop_sei + (-2 << 24) /* 78 */
	.long	cpuop_adc_aby + (-5 << 24) /* 79 */
	.long	cpuop_ply + (-4 << 24) /* 7A */
	.long	cpuop_BAD + (-2 << 24) /* 7B */
	.long	cpuop_jmp_abindx + (-7 << 24) /* 7C */
	.long	cpuop_adc_abx + (-5 << 24) /* 7D */
	.long	cpuop_ror_abx + (-7 << 24) /* 7E */
	.long	cpuop_bbr7_zp + (-6 << 24) /* 7F */
	.long	cpuop_bra_rel + (-4 << 24) /* 80 */
	.long	cpuop_sta_ix + (-7 << 24) /* 81 */
	.long	cpuop_clx + (-2 << 24) /* 82 */
	.long	cpuop_tst_imzp + (-7 << 24) /* 83 */
	.long	cpuop_sty_zp + (-4 << 24) /* 84 */
	.long	cpuop_sta_zp + (-4 << 24) /* 85 */
	.long	cpuop_stx_zp + (-4 << 24) /* 86 */
	.long	cpuop_smb0_zp + (-7 << 24) /* 87 */
	.long	cpuop_dey + (-2 << 24) /* 88 */
	.long	cpuop_bit_im + (-2 << 24) /* 89 */
	.long	cpuop_txa + (-2 << 24) /* 8A */
	.long	cpuop_BAD + (-2 << 24) /* 8B */
	.long	cpuop_sty_ab + (-5 << 24) /* 8C */
	.long	cpuop_sta_ab + (-5 << 24) /* 8D */
	.long	cpuop_stx_ab + (-5 << 24) /* 8E */
	.long	cpuop_bbs0_zp + (-6 << 24) /* 8F */
	.long	cpuop_bcc_rel + (-2 << 24) /* 90 */
	.long	cpuop_sta_iy + (-7 << 24) /* 91 */
	.long	cpuop_sta_zpind + (-7 << 24) /* 92 */
	.long	cpuop_tst_imab + (-8 << 24) /* 93 */
	.long	cpuop_sty_zpx + (-4 << 24) /* 94 */
	.long	cpuop_sta_zpx + (-4 << 24) /* 95 */
	.long	cpuop_stx_zpy + (-4 << 24) /* 96 */
	.long	cpuop_smb1_zp + (-7 << 24) /* 97 */
	.long	cpuop_tya + (-2 << 24) /* 98 */
	.long	cpuop_sta_aby + (-5 << 24) /* 99 */
	.long	cpuop_txs + (-2 << 24) /* 9A */
	.long	cpuop_BAD + (-2 << 24) /* 9B */
	.long	cpuop_stz_ab + (-5 << 24) /* 9C */
	.long	cpuop_sta_abx + (-5 << 24) /* 9D */
	.long	cpuop_stz_abx + (-5 << 24) /* 9E */
	.long	cpuop_bbs1_zp + (-6 << 24) /* 9F */
	.long	cpuop_ldy_im + (-2 << 24) /* A0 */
	.long	cpuop_lda_ix + (-7 << 24) /* A1 */
	.long	cpuop_ldx_im + (-2 << 24) /* A2 */
	.long	cpuop_tst_imzpx + (-7 << 24) /* A3 */
	.long	cpuop_ldy_zp + (-4 << 24) /* A4 */
	.long	cpuop_lda_zp + (-4 << 24) /* A5 */
	.long	cpuop_ldx_zp + (-4 << 24) /* A6 */
	.long	cpuop_smb2_zp + (-7 << 24) /* A7 */
	.long	cpuop_tay + (-2 << 24) /* A8 */
	.long	cpuop_lda_im + (-2 << 24) /* A9 */
	.long	cpuop_tax + (-2 << 24) /* AA */
	.long	cpuop_BAD + (-2 << 24) /* AB */
	.long	cpuop_ldy_ab + (-5 << 24) /* AC */
	.long	cpuop_lda_ab + (-5 << 24) /* AD */
	.long	cpuop_ldx_ab + (-5 << 24) /* AE */
	.long	cpuop_bbs2_zp + (-6 << 24) /* AF */
	.long	cpuop_bcs_rel + (-2 << 24) /* B0 */
	.long	cpuop_lda_iy + (-7 << 24) /* B1 */
	.long	cpuop_lda_zpind + (-7 << 24) /* B2 */
	.long	cpuop_tst_imabx + (-8 << 24) /* B3 */
	.long	cpuop_ldy_zpx + (-4 << 24) /* B4 */
	.long	cpuop_lda_zpx + (-4 << 24) /* B5 */
	.long	cpuop_ldx_zpy + (-4 << 24) /* B6 */
	.long	cpuop_smb3_zp + (-7 << 24) /* B7 */
	.long	cpuop_clv + (-2 << 24) /* B8 */
	.long	cpuop_lda_aby + (-5 << 24) /* B9 */
	.long	cpuop_tsx + (-2 << 24) /* BA */
	.long	cpuop_BAD + (-2 << 24) /* BB */
	.long	cpuop_ldy_abx + (-5 << 24) /* BC */
	.long	cpuop_lda_abx + (-5 << 24) /* BD */
	.long	cpuop_ldx_aby + (-5 << 24) /* BE */
	.long	cpuop_bbs3_zp + (-6 << 24) /* BF */
	.long	cpuop_cpy_im + (-2 << 24) /* C0 */
	.long	cpuop_cmp_ix + (-7 << 24) /* C1 */
	.long	cpuop_cly + (-2 << 24) /* C2 */
	.long	cpuop_tdd_blk + (-17 << 24) /* C3 */
	.long	cpuop_cpy_zp + (-4 << 24) /* C4 */
	.long	cpuop_cmp_zp + (-4 << 24) /* C5 */
	.long	cpuop_dec_zp + (-6 << 24) /* C6 */
	.long	cpuop_smb4_zp + (-7 << 24) /* C7 */
	.long	cpuop_iny + (-2 << 24) /* C8 */
	.long	cpuop_cmp_im + (-2 << 24) /* C9 */
	.long	cpuop_dex + (-2 << 24) /* CA */
	.long	cpuop_BAD + (-2 << 24) /* CB */
	.long	cpuop_cpy_ab + (-5 << 24) /* CC */
	.long	cpuop_cmp_ab + (-5 << 24) /* CD */
	.long	cpuop_dec_ab + (-7 << 24) /* CE */
	.long	cpuop_bbs4_zp + (-6 << 24) /* CF */
	.long	cpuop_bne_rel + (-2 << 24) /* D0 */
	.long	cpuop_cmp_iy + (-7 << 24) /* D1 */
	.long	cpuop_cmp_zpind + (-7 << 24) /* D2 */
	.long	cpuop_tin_blk + (-17 << 24) /* D3 */
	.long	cpuop_csh + (-3 << 24) /* D4 */
	.long	cpuop_cmp_zpx + (-4 << 24) /* D5 */
	.long	cpuop_dec_zpx + (-6 << 24) /* D6 */
	.long	cpuop_smb5_zp + (-7 << 24) /* D7 */
	.long	cpuop_cld + (-2 << 24) /* D8 */
	.long	cpuop_cmp_aby + (-5 << 24) /* D9 */
	.long	cpuop_phx + (-3 << 24) /* DA */
	.long	cpuop_BAD + (-2 << 24) /* DB */
	.long	cpuop_BAD + (-2 << 24) /* DC */
	.long	cpuop_cmp_abx + (-5 << 24) /* DD */
	.long	cpuop_dec_abx + (-7 << 24) /* DE */
	.long	cpuop_bbs5_zp + (-6 << 24) /* DF */
	.long	cpuop_cpx_im + (-2 << 24) /* E0 */
	.long	cpuop_sbc_ix + (-7 << 24) /* E1 */
	.long	cpuop_BAD + (-2 << 24) /* E2 */
	.long	cpuop_tia_blk + (-17 << 24) /* E3 */
	.long	cpuop_cpx_zp + (-4 << 24) /* E4 */
	.long	cpuop_sbc_zp + (-4 << 24) /* E5 */
	.long	cpuop_inc_zp + (-6 << 24) /* E6 */
	.long	cpuop_smb6_zp + (-7 << 24) /* E7 */
	.long	cpuop_inx + (-2 << 24) /* E8 */
	.long	cpuop_sbc_im + (-2 << 24) /* E9 */
	.long	cpuop_nop + (-2 << 24) /* EA */
	.long	cpuop_BAD + (-2 << 24) /* EB */
	.long	cpuop_cpx_ab + (-5 << 24) /* EC */
	.long	cpuop_sbc_ab + (-5 << 24) /* ED */
	.long	cpuop_inc_ab + (-7 << 24) /* EE */
	.long	cpuop_bbs6_zp + (-6 << 24) /* EF */
	.long	cpuop_beq_rel + (-2 << 24) /* F0 */
	.long	cpuop_sbc_iy + (-7 << 24) /* F1 */
	.long	cpuop_sbc_zpind + (-7 << 24) /* F2 */
	.long	cpuop_tai_blk + (-17 << 24) /* F3 */
	.long	cpuop_set + (-2 << 24) /* F4 */
	.long	cpuop_sbc_zpx + (-4 << 24) /* F5 */
	.long	cpuop_inc_zpx + (-6 << 24) /* F6 */
	.long	cpuop_smb7_zp + (-7 << 24) /* F7 */
	.long	cpuop_sed + (-2 << 24) /* F8 */
	.long	cpuop_sbc_aby + (-5 << 24) /* F9 */
	.long	cpuop_plx + (-4 << 24) /* FA */
	.long	cpuop_BAD + (-2 << 24) /* FB */
#if CD_GAMES
	.long	cpuop_bios + (-2 << 24) /* FC */
#else
	.long	cpuop_BAD + (-2 << 24) /* FC */
#endif
	.long	cpuop_sbc_abx + (-5 << 24) /* FD */
	.long	cpuop_inc_abx + (-7 << 24) /* FE */
	.long	cpuop_bbs7_zp + (-6 << 24) /* FF */

/* Bytes of each instruction */
op_length:
	.byte	1, 2, 1, 2, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* 00 */
	.byte	2, 2, 2, 2, 2, 2, 2, 2, 1, 3, 1, 1, 3, 3, 3, 3	/* 10 */
	.byte	3, 2, 1, 2, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* 20 */
	.byte	2, 2, 2, 1, 2, 2, 2, 2, 1, 3, 1, 1, 3, 3, 3, 3	/* 30 */
	.byte	1, 2, 1, 2, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* 40 */
	.byte	2, 2, 2, 2, 1, 2, 2, 2, 1, 3, 1, 1, 1, 3, 3, 3	/* 50 */
	.byte	1, 2, 1, 1, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* 60 */
	.byte	2, 2, 2, 7, 2, 2, 2, 2, 1, 3, 1, 1, 3, 3, 3, 3	/* 70 */
	.byte	2, 2, 1, 3, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* 80 */
	.byte	2, 2, 2, 4, 2, 2, 2, 2, 1, 3, 1, 1, 3, 3, 3, 3	/* 90 */
	.byte	2, 2, 2, 3, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* A0 */
	.byte	2, 2, 2, 4, 2, 2, 2, 2, 1, 3, 1, 1, 3, 3, 3, 3	/* B0 */
	.byte	2, 2, 1, 7, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* C0 */
	.byte	2, 2, 2, 7, 1, 2, 2, 2, 1, 3, 1, 1, 1, 3, 3, 3	/* D0 */
	.byte	2, 2, 1, 7, 2, 2, 2, 2, 1, 2, 1, 1, 3, 3, 3, 3	/* E0 */
	.byte	2, 2, 2, 7, 1, 2, 2, 2, 1, 3, 1, 1, 1, 3, 3, 3	/* F0 */
