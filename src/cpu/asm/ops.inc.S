
/**** adc ****/
cpuop_adc_abx: /* 0x7D */
	ARD_ABX(OP_ADC)
	jr	opcode_end
cpuop_adc_zpind: /* 0x72 */
	ARD_ZPIND(OP_ADC)
	jr	opcode_end
cpuop_adc_im: /* 0x69 */
	ARD_IM(OP_ADC)
	jr	opcode_end
cpuop_adc_zp: /* 0x65 */
	ARD_ZP(OP_ADC)
	jr	opcode_end
cpuop_adc_iy: /* 0x71 */
	ARD_IY(OP_ADC)
	jr	opcode_end
cpuop_adc_ix: /* 0x61 */
	ARD_IX(OP_ADC)
	jr	opcode_end
cpuop_adc_aby: /* 0x79 */
	ARD_ABY(OP_ADC)
	jr	opcode_end
cpuop_adc_zpx: /* 0x75 */
	ARD_ZPX(OP_ADC)
	jr	opcode_end
cpuop_adc_ab: /* 0x6D */
	ARD_AB(OP_ADC)
	jr	opcode_end

/**** and ****/
cpuop_and_zpind: /* 0x32 */
	ARD_ZPIND(OP_AND)
	jr	opcode_end
cpuop_and_aby: /* 0x39 */
	ARD_ABY(OP_AND)
	jr	opcode_end
cpuop_and_ix: /* 0x21 */
	ARD_IX(OP_AND)
	jr	opcode_end
cpuop_and_ab: /* 0x2D */
	ARD_AB(OP_AND)
	jr	opcode_end
cpuop_and_abx: /* 0x3D */
	ARD_ABX(OP_AND)
	jr	opcode_end
cpuop_and_im: /* 0x29 */
	ARD_IM(OP_AND)
	jr	opcode_end
cpuop_and_zpx: /* 0x35 */
	ARD_ZPX(OP_AND)
	jr	opcode_end
cpuop_and_iy: /* 0x31 */
	ARD_IY(OP_AND)
	jr	opcode_end
cpuop_and_zp: /* 0x25 */
	ARD_ZP(OP_AND)
	jr	opcode_end

/**** asl ****/
cpuop_asl_a: /* 0x0A */
	ARW_A(OP_ASL)
	jr	opcode_end
cpuop_asl_zp: /* 0x06 */
	ARW_ZP(OP_ASL)
	jr	opcode_end
cpuop_asl_abx: /* 0x1E */
	ARW_ABX(OP_ASL)
	jr	opcode_end
cpuop_asl_ab: /* 0x0E */
	ARW_AB(OP_ASL)
	jr	opcode_end
cpuop_asl_zpx: /* 0x16 */
	ARW_ZPX(OP_ASL)
	jr	opcode_end

/**** bbr0 ****/
cpuop_bbr0_zp: /* 0x0F */
	ARD_ZP(OP_BBR0)
	jr	opcode_end

/**** bbr1 ****/
cpuop_bbr1_zp: /* 0x1F */
	ARD_ZP(OP_BBR1)
	jr	opcode_end

/**** bbr2 ****/
cpuop_bbr2_zp: /* 0x2F */
	ARD_ZP(OP_BBR2)
	jr	opcode_end

/**** bbr3 ****/
cpuop_bbr3_zp: /* 0x3F */
	ARD_ZP(OP_BBR3)
	jr	opcode_end

/**** bbr4 ****/
cpuop_bbr4_zp: /* 0x4F */
	ARD_ZP(OP_BBR4)
	jr	opcode_end

/**** bbr5 ****/
cpuop_bbr5_zp: /* 0x5F */
	ARD_ZP(OP_BBR5)
	jr	opcode_end

/**** bbr6 ****/
cpuop_bbr6_zp: /* 0x6F */
	ARD_ZP(OP_BBR6)
	jr	opcode_end

/**** bbr7 ****/
cpuop_bbr7_zp: /* 0x7F */
	ARD_ZP(OP_BBR7)
	jr	opcode_end

/**** bbs0 ****/
cpuop_bbs0_zp: /* 0x8F */
	ARD_ZP(OP_BBS0)
	jr	opcode_end

/**** bbs1 ****/
cpuop_bbs1_zp: /* 0x9F */
	ARD_ZP(OP_BBS1)
	jr	opcode_end

/**** bbs2 ****/
cpuop_bbs2_zp: /* 0xAF */
	ARD_ZP(OP_BBS2)
	jr	opcode_end

/**** bbs3 ****/
cpuop_bbs3_zp: /* 0xBF */
	ARD_ZP(OP_BBS3)
	jr	opcode_end

/**** bbs4 ****/
cpuop_bbs4_zp: /* 0xCF */
	ARD_ZP(OP_BBS4)
	jr	opcode_end

/**** bbs5 ****/
cpuop_bbs5_zp: /* 0xDF */
	ARD_ZP(OP_BBS5)
	jr	opcode_end

/**** bbs6 ****/
cpuop_bbs6_zp: /* 0xEF */
	ARD_ZP(OP_BBS6)
	jr	opcode_end

/**** bbs7 ****/
cpuop_bbs7_zp: /* 0xFF */
	ARD_ZP(OP_BBS7)
	jr	opcode_end

/**** bcc ****/
cpuop_bcc_rel: /* 0x90 */
	ARD_REL(OP_BCC)
	jr	opcode_end

/**** bcs ****/
cpuop_bcs_rel: /* 0xB0 */
	ARD_REL(OP_BCS)
	jr	opcode_end

/**** beq ****/
cpuop_beq_rel: /* 0xF0 */
	ARD_REL(OP_BEQ)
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
	ARD_REL(OP_BMI)
	jr	opcode_end

/**** bne ****/
cpuop_bne_rel: /* 0xD0 */
	ARD_REL(OP_BNE)
	jr	opcode_end

/**** bpl ****/
cpuop_bpl_rel: /* 0x10 */
	ARD_REL(OP_BPL)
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
	jr	opcode_end

/**** bvc ****/
cpuop_bvc_rel: /* 0x50 */
	ARD_REL(OP_BVC)
	jr	opcode_end

/**** bvs ****/
cpuop_bvs_rel: /* 0x70 */
	ARD_REL(OP_BVS)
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
	jr	opcode_end
cpuop_cmp_zpind: /* 0xD2 */
	ARD_ZPIND(OP_CMP)
	jr	opcode_end
cpuop_cmp_abx: /* 0xDD */
	ARD_ABX(OP_CMP)
	jr	opcode_end
cpuop_cmp_iy: /* 0xD1 */
	ARD_IY(OP_CMP)
	jr	opcode_end
cpuop_cmp_im: /* 0xC9 */
	ARD_IM(OP_CMP)
	jr	opcode_end
cpuop_cmp_zpx: /* 0xD5 */
	ARD_ZPX(OP_CMP)
	jr	opcode_end
cpuop_cmp_ab: /* 0xCD */
	ARD_AB(OP_CMP)
	jr	opcode_end
cpuop_cmp_aby: /* 0xD9 */
	ARD_ABY(OP_CMP)
	jr	opcode_end
cpuop_cmp_zp: /* 0xC5 */
	ARD_ZP(OP_CMP)
	jr	opcode_end

/**** cpx ****/
cpuop_cpx_im: /* 0xE0 */
	ARD_IM(OP_CPX)
	jr	opcode_end
cpuop_cpx_zp: /* 0xE4 */
	ARD_ZP(OP_CPX)
	jr	opcode_end
cpuop_cpx_ab: /* 0xEC */
	ARD_AB(OP_CPX)
	jr	opcode_end

/**** cpy ****/
cpuop_cpy_ab: /* 0xCC */
	ARD_AB(OP_CPY)
	jr	opcode_end
cpuop_cpy_zp: /* 0xC4 */
	ARD_ZP(OP_CPY)
	jr	opcode_end
cpuop_cpy_im: /* 0xC0 */
	ARD_IM(OP_CPY)
	jr	opcode_end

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
	jr	opcode_end
cpuop_dec_zpx: /* 0xD6 */
	ARW_ZPX(OP_DEC)
	jr	opcode_end
cpuop_dec_a: /* 0x3A */
	ARW_A(OP_DEC)
	jr	opcode_end
cpuop_dec_abx: /* 0xDE */
	ARW_ABX(OP_DEC)
	jr	opcode_end
cpuop_dec_ab: /* 0xCE */
	ARW_AB(OP_DEC)
	jr	opcode_end

/**** dex ****/
cpuop_dex: /* 0xCA */
	OP_DEX
	jr	opcode_end

/**** dey ****/
cpuop_dey: /* 0x88 */
	OP_DEY
	jr	opcode_end

/**** eor ****/
cpuop_eor_abx: /* 0x5D */
	ARD_ABX(OP_EOR)
	jr	opcode_end
cpuop_eor_iy: /* 0x51 */
	ARD_IY(OP_EOR)
	jr	opcode_end
cpuop_eor_ab: /* 0x4D */
	ARD_AB(OP_EOR)
	jr	opcode_end
cpuop_eor_zpind: /* 0x52 */
	ARD_ZPIND(OP_EOR)
	jr	opcode_end
cpuop_eor_zpx: /* 0x55 */
	ARD_ZPX(OP_EOR)
	jr	opcode_end
cpuop_eor_aby: /* 0x59 */
	ARD_ABY(OP_EOR)
	jr	opcode_end
cpuop_eor_im: /* 0x49 */
	ARD_IM(OP_EOR)
	jr	opcode_end
cpuop_eor_zp: /* 0x45 */
	ARD_ZP(OP_EOR)
	jr	opcode_end
cpuop_eor_ix: /* 0x41 */
	ARD_IX(OP_EOR)
	jr	opcode_end

/**** inc ****/
cpuop_inc_zpx: /* 0xF6 */
	ARW_ZPX(OP_INC)
	jr	opcode_end
cpuop_inc_abx: /* 0xFE */
	ARW_ABX(OP_INC)
	jr	opcode_end
cpuop_inc_zp: /* 0xE6 */
	ARW_ZP(OP_INC)
	jr	opcode_end
cpuop_inc_a: /* 0x1A */
	ARW_A(OP_INC)
	jr	opcode_end
cpuop_inc_ab: /* 0xEE */
	ARW_AB(OP_INC)
	jr	opcode_end

/**** inx ****/
cpuop_inx: /* 0xE8 */
	OP_INX
	jr	opcode_end

/**** iny ****/
cpuop_iny: /* 0xC8 */
	OP_INY
	jr	opcode_end

/**** jmp ****/
cpuop_jmp_abindx: /* 0x7C */
	ARD_ABINDX(OP_JMP)
	jr	opcode_end
cpuop_jmp_abind: /* 0x6C */
	ARD_ABIND(OP_JMP)
	jr	opcode_end
cpuop_jmp_abadr: /* 0x4C */
	ARD_ABADR(OP_JMP)
	jr	opcode_end

/**** jsr ****/
cpuop_jsr_abadr: /* 0x20 */
	ARD_ABADR(OP_JSR)
	jr	opcode_end

/**** lda ****/
cpuop_lda_iy: /* 0xB1 */
	ARD_IY(OP_LDA)
	jr	opcode_end
cpuop_lda_ab: /* 0xAD */
	ARD_AB(OP_LDA)
	jr	opcode_end
cpuop_lda_zpx: /* 0xB5 */
	ARD_ZPX(OP_LDA)
	jr	opcode_end
cpuop_lda_im: /* 0xA9 */
	ARD_IM(OP_LDA)
	jr	opcode_end
cpuop_lda_aby: /* 0xB9 */
	ARD_ABY(OP_LDA)
	jr	opcode_end
cpuop_lda_ix: /* 0xA1 */
	ARD_IX(OP_LDA)
	jr	opcode_end
cpuop_lda_abx: /* 0xBD */
	ARD_ABX(OP_LDA)
	jr	opcode_end
cpuop_lda_zpind: /* 0xB2 */
	ARD_ZPIND(OP_LDA)
	jr	opcode_end
cpuop_lda_zp: /* 0xA5 */
	ARD_ZP(OP_LDA)
	jr	opcode_end

/**** ldx ****/
cpuop_ldx_im: /* 0xA2 */
	ARD_IM(OP_LDX)
	jr	opcode_end
cpuop_ldx_zpy: /* 0xB6 */
	ARD_ZPY(OP_LDX)
	jr	opcode_end
cpuop_ldx_zp: /* 0xA6 */
	ARD_ZP(OP_LDX)
	jr	opcode_end
cpuop_ldx_aby: /* 0xBE */
	ARD_ABY(OP_LDX)
	jr	opcode_end
cpuop_ldx_ab: /* 0xAE */
	ARD_AB(OP_LDX)
	jr	opcode_end

/**** ldy ****/
cpuop_ldy_ab: /* 0xAC */
	ARD_AB(OP_LDY)
	jr	opcode_end
cpuop_ldy_zpx: /* 0xB4 */
	ARD_ZPX(OP_LDY)
	jr	opcode_end
cpuop_ldy_zp: /* 0xA4 */
	ARD_ZP(OP_LDY)
	jr	opcode_end
cpuop_ldy_im: /* 0xA0 */
	ARD_IM(OP_LDY)
	jr	opcode_end
cpuop_ldy_abx: /* 0xBC */
	ARD_ABX(OP_LDY)
	jr	opcode_end

/**** lsr ****/
cpuop_lsr_a: /* 0x4A */
	ARW_A(OP_LSR)
	jr	opcode_end
cpuop_lsr_ab: /* 0x4E */
	ARW_AB(OP_LSR)
	jr	opcode_end
cpuop_lsr_abx: /* 0x5E */
	ARW_ABX(OP_LSR)
	jr	opcode_end
cpuop_lsr_zp: /* 0x46 */
	ARW_ZP(OP_LSR)
	jr	opcode_end
cpuop_lsr_zpx: /* 0x56 */
	ARW_ZPX(OP_LSR)
	jr	opcode_end

/**** nop ****/
cpuop_nop: /* 0xEA */
	OP_NOP
	jr	opcode_end

/**** ora ****/
cpuop_ora_im: /* 0x09 */
	ARD_IM(OP_ORA)
	jr	opcode_end
cpuop_ora_ix: /* 0x01 */
	ARD_IX(OP_ORA)
	jr	opcode_end
cpuop_ora_zpx: /* 0x15 */
	ARD_ZPX(OP_ORA)
	jr	opcode_end
cpuop_ora_iy: /* 0x11 */
	ARD_IY(OP_ORA)
	jr	opcode_end
cpuop_ora_zp: /* 0x05 */
	ARD_ZP(OP_ORA)
	jr	opcode_end
cpuop_ora_abx: /* 0x1D */
	ARD_ABX(OP_ORA)
	jr	opcode_end
cpuop_ora_ab: /* 0x0D */
	ARD_AB(OP_ORA)
	jr	opcode_end
cpuop_ora_aby: /* 0x19 */
	ARD_ABY(OP_ORA)
	jr	opcode_end
cpuop_ora_zpind: /* 0x12 */
	ARD_ZPIND(OP_ORA)
	jr	opcode_end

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
	jr	opcode_end

/**** plp ****/
cpuop_plp: /* 0x28 */
	OP_PLP
	jr	opcode_end_skip_T

/**** plx ****/
cpuop_plx: /* 0xFA */
	OP_PLX
	jr	opcode_end

/**** ply ****/
cpuop_ply: /* 0x7A */
	OP_PLY
	jr	opcode_end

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
	jr	opcode_end
cpuop_rol_a: /* 0x2A */
	ARW_A(OP_ROL)
	jr	opcode_end
cpuop_rol_zpx: /* 0x36 */
	ARW_ZPX(OP_ROL)
	jr	opcode_end
cpuop_rol_abx: /* 0x3E */
	ARW_ABX(OP_ROL)
	jr	opcode_end
cpuop_rol_zp: /* 0x26 */
	ARW_ZP(OP_ROL)
	jr	opcode_end

/**** ror ****/
cpuop_ror_zp: /* 0x66 */
	ARW_ZP(OP_ROR)
	jr	opcode_end
cpuop_ror_abx: /* 0x7E */
	ARW_ABX(OP_ROR)
	jr	opcode_end
cpuop_ror_ab: /* 0x6E */
	ARW_AB(OP_ROR)
	jr	opcode_end
cpuop_ror_a: /* 0x6A */
	ARW_A(OP_ROR)
	jr	opcode_end
cpuop_ror_zpx: /* 0x76 */
	ARW_ZPX(OP_ROR)
	jr	opcode_end

/**** rti ****/
cpuop_rti: /* 0x40 */
	OP_RTI
	jr	opcode_end_skip_T

/**** rts ****/
cpuop_rts: /* 0x60 */
	OP_RTS
	jr	opcode_end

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
	jr	opcode_end
cpuop_sbc_zp: /* 0xE5 */
	ARD_ZP(OP_SBC)
	jr	opcode_end
cpuop_sbc_ix: /* 0xE1 */
	ARD_IX(OP_SBC)
	jr	opcode_end
cpuop_sbc_im: /* 0xE9 */
	ARD_IM(OP_SBC)
	jr	opcode_end
cpuop_sbc_aby: /* 0xF9 */
	ARD_ABY(OP_SBC)
	jr	opcode_end
cpuop_sbc_zpx: /* 0xF5 */
	ARD_ZPX(OP_SBC)
	jr	opcode_end
cpuop_sbc_zpind: /* 0xF2 */
	ARD_ZPIND(OP_SBC)
	jr	opcode_end
cpuop_sbc_iy: /* 0xF1 */
	ARD_IY(OP_SBC)
	jr	opcode_end
cpuop_sbc_ab: /* 0xED */
	ARD_AB(OP_SBC)
	jr	opcode_end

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
	jr	opcode_end

/**** tay ****/
cpuop_tay: /* 0xA8 */
	OP_TAY
	jr	opcode_end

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
	jr	opcode_end

/**** txa ****/
cpuop_txa: /* 0x8A */
	OP_TXA
	jr	opcode_end

/**** txs ****/
cpuop_txs: /* 0x9A */
	OP_TXS
	jr	opcode_end

/**** tya ****/
cpuop_tya: /* 0x98 */
	OP_TYA
	jr	opcode_end
_cpu_tbl_base:

_cpu_opfunc_list:
	jr	cpuop_brk
	jr	cpuop_ora_ix
	jr	cpuop_sxy
	jr	cpuop_st0_im
	jr	cpuop_tsb_zp
	jr	cpuop_ora_zp
	jr	cpuop_asl_zp
	jr	cpuop_rmb0_zp
	jr	cpuop_php
	jr	cpuop_ora_im
	jr	cpuop_asl_a
	jr	cpuop_BAD
	jr	cpuop_tsb_ab
	jr	cpuop_ora_ab
	jr	cpuop_asl_ab
	jr	cpuop_bbr0_zp
	jr	cpuop_bpl_rel
	jr	cpuop_ora_iy
	jr	cpuop_ora_zpind
	jr	cpuop_st1_im
	jr	cpuop_trb_zp
	jr	cpuop_ora_zpx
	jr	cpuop_asl_zpx
	jr	cpuop_rmb1_zp
	jr	cpuop_clc
	jr	cpuop_ora_aby
	jr	cpuop_inc_a
	jr	cpuop_BAD
	jr	cpuop_trb_ab
	jr	cpuop_ora_abx
	jr	cpuop_asl_abx
	jr	cpuop_bbr1_zp
	jr	cpuop_jsr_abadr
	jr	cpuop_and_ix
	jr	cpuop_sax
	jr	cpuop_st2_im
	jr	cpuop_bit_zp
	jr	cpuop_and_zp
	jr	cpuop_rol_zp
	jr	cpuop_rmb2_zp
	jr	cpuop_plp
	jr	cpuop_and_im
	jr	cpuop_rol_a
	jr	cpuop_BAD
	jr	cpuop_bit_ab
	jr	cpuop_and_ab
	jr	cpuop_rol_ab
	jr	cpuop_bbr2_zp
	jr	cpuop_bmi_rel
	jr	cpuop_and_iy
	jr	cpuop_and_zpind
	jr	cpuop_BAD
	jr	cpuop_bit_zpx
	jr	cpuop_and_zpx
	jr	cpuop_rol_zpx
	jr	cpuop_rmb3_zp
	jr	cpuop_sec
	jr	cpuop_and_aby
	jr	cpuop_dec_a
	jr	cpuop_BAD
	jr	cpuop_bit_abx
	jr	cpuop_and_abx
	jr	cpuop_rol_abx
	jr	cpuop_bbr3_zp
	jr	cpuop_rti
	jr	cpuop_eor_ix
	jr	cpuop_say
	jr	cpuop_tma_im
	jr	cpuop_bsr_rel
	jr	cpuop_eor_zp
	jr	cpuop_lsr_zp
	jr	cpuop_rmb4_zp
	jr	cpuop_pha
	jr	cpuop_eor_im
	jr	cpuop_lsr_a
	jr	cpuop_BAD
	jr	cpuop_jmp_abadr
	jr	cpuop_eor_ab
	jr	cpuop_lsr_ab
	jr	cpuop_bbr4_zp
	jr	cpuop_bvc_rel
	jr	cpuop_eor_iy
	jr	cpuop_eor_zpind
	jr	cpuop_tam_im
	jr	cpuop_csl
	jr	cpuop_eor_zpx
	jr	cpuop_lsr_zpx
	jr	cpuop_rmb5_zp
	jr	cpuop_cli
	jr	cpuop_eor_aby
	jr	cpuop_phy
	jr	cpuop_BAD
	jr	cpuop_BAD
	jr	cpuop_eor_abx
	jr	cpuop_lsr_abx
	jr	cpuop_bbr5_zp
	jr	cpuop_rts
	jr	cpuop_adc_ix
	jr	cpuop_cla
	jr	cpuop_BAD
	jr	cpuop_stz_zp
	jr	cpuop_adc_zp
	jr	cpuop_ror_zp
	jr	cpuop_rmb6_zp
	jr	cpuop_pla
	jr	cpuop_adc_im
	jr	cpuop_ror_a
	jr	cpuop_BAD
	jr	cpuop_jmp_abind
	jr	cpuop_adc_ab
	jr	cpuop_ror_ab
	jr	cpuop_bbr6_zp
	jr	cpuop_bvs_rel
	jr	cpuop_adc_iy
	jr	cpuop_adc_zpind
	jr	cpuop_tii_blk
	jr	cpuop_stz_zpx
	jr	cpuop_adc_zpx
	jr	cpuop_ror_zpx
	jr	cpuop_rmb7_zp
	jr	cpuop_sei
	jr	cpuop_adc_aby
	jr	cpuop_ply
	jr	cpuop_BAD
	jr	cpuop_jmp_abindx
	jr	cpuop_adc_abx
	jr	cpuop_ror_abx
	jr	cpuop_bbr7_zp
	jr	cpuop_bra_rel
	jr	cpuop_sta_ix
	jr	cpuop_clx
	jr	cpuop_tst_imzp
	jr	cpuop_sty_zp
	jr	cpuop_sta_zp
	jr	cpuop_stx_zp
	jr	cpuop_smb0_zp
	jr	cpuop_dey
	jr	cpuop_bit_im
	jr	cpuop_txa
	jr	cpuop_BAD
	jr	cpuop_sty_ab
	jr	cpuop_sta_ab
	jr	cpuop_stx_ab
	jr	cpuop_bbs0_zp
	jr	cpuop_bcc_rel
	jr	cpuop_sta_iy
	jr	cpuop_sta_zpind
	jr	cpuop_tst_imab
	jr	cpuop_sty_zpx
	jr	cpuop_sta_zpx
	jr	cpuop_stx_zpy
	jr	cpuop_smb1_zp
	jr	cpuop_tya
	jr	cpuop_sta_aby
	jr	cpuop_txs
	jr	cpuop_BAD
	jr	cpuop_stz_ab
	jr	cpuop_sta_abx
	jr	cpuop_stz_abx
	jr	cpuop_bbs1_zp
	jr	cpuop_ldy_im
	jr	cpuop_lda_ix
	jr	cpuop_ldx_im
	jr	cpuop_tst_imzpx
	jr	cpuop_ldy_zp
	jr	cpuop_lda_zp
	jr	cpuop_ldx_zp
	jr	cpuop_smb2_zp
	jr	cpuop_tay
	jr	cpuop_lda_im
	jr	cpuop_tax
	jr	cpuop_BAD
	jr	cpuop_ldy_ab
	jr	cpuop_lda_ab
	jr	cpuop_ldx_ab
	jr	cpuop_bbs2_zp
	jr	cpuop_bcs_rel
	jr	cpuop_lda_iy
	jr	cpuop_lda_zpind
	jr	cpuop_tst_imabx
	jr	cpuop_ldy_zpx
	jr	cpuop_lda_zpx
	jr	cpuop_ldx_zpy
	jr	cpuop_smb3_zp
	jr	cpuop_clv
	jr	cpuop_lda_aby
	jr	cpuop_tsx
	jr	cpuop_BAD
	jr	cpuop_ldy_abx
	jr	cpuop_lda_abx
	jr	cpuop_ldx_aby
	jr	cpuop_bbs3_zp
	jr	cpuop_cpy_im
	jr	cpuop_cmp_ix
	jr	cpuop_cly
	jr	cpuop_tdd_blk
	jr	cpuop_cpy_zp
	jr	cpuop_cmp_zp
	jr	cpuop_dec_zp
	jr	cpuop_smb4_zp
	jr	cpuop_iny
	jr	cpuop_cmp_im
	jr	cpuop_dex
	jr	cpuop_BAD
	jr	cpuop_cpy_ab
	jr	cpuop_cmp_ab
	jr	cpuop_dec_ab
	jr	cpuop_bbs4_zp
	jr	cpuop_bne_rel
	jr	cpuop_cmp_iy
	jr	cpuop_cmp_zpind
	jr	cpuop_tin_blk
	jr	cpuop_csh
	jr	cpuop_cmp_zpx
	jr	cpuop_dec_zpx
	jr	cpuop_smb5_zp
	jr	cpuop_cld
	jr	cpuop_cmp_aby
	jr	cpuop_phx
	jr	cpuop_BAD
	jr	cpuop_BAD
	jr	cpuop_cmp_abx
	jr	cpuop_dec_abx
	jr	cpuop_bbs5_zp
	jr	cpuop_cpx_im
	jr	cpuop_sbc_ix
	jr	cpuop_BAD
	jr	cpuop_tia_blk
	jr	cpuop_cpx_zp
	jr	cpuop_sbc_zp
	jr	cpuop_inc_zp
	jr	cpuop_smb6_zp
	jr	cpuop_inx
	jr	cpuop_sbc_im
	jr	cpuop_nop
	jr	cpuop_BAD
	jr	cpuop_cpx_ab
	jr	cpuop_sbc_ab
	jr	cpuop_inc_ab
	jr	cpuop_bbs6_zp
	jr	cpuop_beq_rel
	jr	cpuop_sbc_iy
	jr	cpuop_sbc_zpind
	jr	cpuop_tai_blk
	jr	cpuop_set
	jr	cpuop_sbc_zpx
	jr	cpuop_inc_zpx
	jr	cpuop_smb7_zp
	jr	cpuop_sed
	jr	cpuop_sbc_aby
	jr	cpuop_plx
	jr	cpuop_BAD
	jr	cpuop_BAD
	jr	cpuop_sbc_abx
	jr	cpuop_inc_abx
	jr	cpuop_bbs7_zp
_cpu_opcyc_list:
	.byte	 -8, -7, -3, -5, -6, -4, -6, -7
	.byte	 -3, -2, -2, -2, -7, -5, -7, -6
	.byte	 -2, -7, -7, -5, -6, -4, -6, -7
	.byte	 -2, -5, -2, -2, -7, -5, -7, -6
	.byte	 -7, -7, -3, -5, -4, -4, -6, -7
	.byte	 -4, -2, -2, -2, -5, -5, -7, -6
	.byte	 -2, -7, -7, -2, -4, -4, -6, -7
	.byte	 -2, -5, -2, -2, -5, -5, -7, -6
	.byte	 -7, -7, -3, -4, -8, -4, -6, -7
	.byte	 -3, -2, -2, -2, -4, -5, -7, -6
	.byte	 -2, -7, -7, -5, -3, -4, -6, -7
	.byte	 -2, -5, -3, -2, -2, -5, -7, -6
	.byte	 -7, -7, -2, -2, -4, -4, -6, -7
	.byte	 -4, -2, -2, -2, -7, -5, -7, -6
	.byte	 -2, -7, -7,-17, -4, -4, -6, -7
	.byte	 -2, -5, -4, -2, -7, -5, -7, -6
	.byte	 -4, -7, -2, -7, -4, -4, -4, -7
	.byte	 -2, -2, -2, -2, -5, -5, -5, -6
	.byte	 -2, -7, -7, -8, -4, -4, -4, -7
	.byte	 -2, -5, -2, -2, -5, -5, -5, -6
	.byte	 -2, -7, -2, -7, -4, -4, -4, -7
	.byte	 -2, -2, -2, -2, -5, -5, -5, -6
	.byte	 -2, -7, -7, -8, -4, -4, -4, -7
	.byte	 -2, -5, -2, -2, -5, -5, -5, -6
	.byte	 -2, -7, -2,-17, -4, -4, -6, -7
	.byte	 -2, -2, -2, -2, -5, -5, -7, -6
	.byte	 -2, -7, -7,-17, -3, -4, -6, -7
	.byte	 -2, -5, -3, -2, -2, -5, -7, -6
	.byte	 -2, -7, -2,-17, -4, -4, -6, -7
	.byte	 -2, -2, -2, -2, -5, -5, -7, -6
	.byte	 -2, -7, -7,-17, -2, -4, -6, -7
	.byte	 -2, -5, -4, -2, -2, -5, -7, -6
_cpu_zn_tbl:
	.byte	PFLG_Z,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	     0,     0,     0,     0,     0,     0,     0,     0
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
	.byte	PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N,PFLG_N
