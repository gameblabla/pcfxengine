/* Opcode primitives */

#define CPUV_RESET 0xFFFE
#define CPUV_NMI 0xFFFC
#define CPUV_TIQ 0xFFFA
#define CPUV_IRQ1 0xFFF8
#define CPUV_IRQ2 0xFFF6
#define CPUV_BRK CPUV_IRQ2

#define PFLG_C 0x01
#define PFLG_Z 0x02
#define PFLG_I 0x04
#define PFLG_D 0x08
#define PFLG_B 0x10
#define PFLG_T 0x20
#define PFLG_V 0x40
#define PFLG_N 0x80

#define ZP_BASE 0x2000

/*********************************************/
/**************** MISC. PRIMS ****************/
/*********************************************/
#define FETCH8_PP \
	mov	ERG_PC, r6 ;\
	add	1, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC ;\
	jal	_mem_fetch8

#define FETCH16_PP(tgtreg) \
	mov	ERG_PC, r6 ;\
	add	1, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC ;\
	jal	_mem_fetch8 ;\
	andi	0xFF, r10, tgtreg ;\
	mov	ERG_PC, r6 ;\
	add	1, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC ;\
	jal	_mem_fetch8 ;\
	shl	8, r10 ;\
	or	r10, tgtreg

#define PRIM_ZN(V) \

#define PRIM_ZN_MASK(V) \

/********************************************************/
/**************** ADDRESS MODE RAW PRIMS ****************/
/********************************************************/
#define ADDR_REL \
	FETCH8_PP ;\
	andi	0xFF, r10, ERG_ADR ;\
	add	ERG_PC, ERG_ADR ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

#define ADDR_ZP \
	FETCH8_PP ;\
	andi	0xFF, r10, ERG_ADR ;\
	ori	ZP_BASE, ERG_ADR, ERG_ADR

#define ADDR_ZPX \
	FETCH8_PP ;\
	add	ERG_X, r10
	andi	0xFF, r10, ERG_ADR ;\
	ori	ZP_BASE, ERG_ADR, ERG_ADR

#define ADDR_ZPY \
	FETCH8_PP ;\
	add	ERG_Y, r10
	andi	0xFF, r10, ERG_ADR ;\
	ori	ZP_BASE, ERG_ADR, ERG_ADR

#define ADDR_ZPIND \
	FETCH8_PP ;\
	addi	1, r10, r20 ;\
	andi	0xFF, r10, r10 ;\
	andi	0xFF, r20, r20 ;\
	ori	ZP_BASE, r10, r6 ;\
	jal	_mem_r8 ;\
	ori	ZP_BASE, r20, r6 ;\
	st.b	r10, ESTK_TMPADR+0[sp] ;\
	st.b	r0, ESTK_TMPADR+1[sp] ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	ld.h	ESTK_TMPADR+0[sp], r11 ;\
	or	r11, r10 ;\
	andi	0xFFFF, r10, ERG_ADR

#define ADDR_AB \
	FETCH16_PP(ERG_ADR) ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

#define ADDR_ABX \
	FETCH16_PP(ERG_ADR) ;\
	add	ERG_X, ERG_ADR ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

#define ADDR_ABY \
	FETCH16_PP(ERG_ADR) ;\
	add	ERG_Y, ERG_ADR ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

#define ADDR_IX \
	FETCH8_PP ;\
	add	ERG_X, r10 ;\
	addi	1, r10, r20 ;\
	andi	0xFF, r10, r10 ;\
	andi	0xFF, r20, r20 ;\
	ori	ZP_BASE, r10, r6 ;\
	jal	_mem_r8 ;\
	ori	ZP_BASE, r20, r6 ;\
	st.b	r10, ESTK_TMPADR+0[sp] ;\
	st.b	r0, ESTK_TMPADR+1[sp] ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	ld.h	ESTK_TMPADR+0[sp], r11 ;\
	or	r11, r10 ;\
	andi	0xFFFF, r10, ERG_ADR

#define ADDR_IY \
	FETCH8_PP ;\
	addi	1, r10, r20 ;\
	andi	0xFF, r10, r10 ;\
	andi	0xFF, r20, r20 ;\
	ori	ZP_BASE, r10, r6 ;\
	jal	_mem_r8 ;\
	ori	ZP_BASE, r20, r6 ;\
	st.b	r10, ESTK_TMPADR+0[sp] ;\
	st.b	r0, ESTK_TMPADR+1[sp] ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	ld.h	ESTK_TMPADR+0[sp], r11 ;\
	or	r11, r10 ;\
	add	ERG_Y, r11 ;\
	andi	0xFFFF, r10, ERG_ADR

#define PRD_IM \
	FETCH8_PP ;\
	andi	0xFF, r10, ERG_PARAM

#define PRD_A \
	mov	ERG_A, ERG_PARAM

#define PWR_A \
	mov	ERG_PARAM, ERG_A

#define PRD_TST_NN \
	FETCH8_PP ;\
	st.b	r10, ESTK_TSTNN[sp]

#define PRD_ABADR \
	ADDR_AB ;\
	mov	ERG_ADR, ERG_PARAM

#define PRD_REL
	ADDR_REL ;\
	mov	ERG_ADR, ERG_PARAM

/****************************************************/
/**************** ADDRESS MODE PRIMS ****************/
/****************************************************/
#define ARD_BASE(OP) \
	mov	ERG_ADR, r6 ;\
	jal	_mem_r8 ;\
	andi	0xFF, r10, ERG_PARAM ;\
	OP

#define AWR_BASE(OP) \
	OP ;\
	mov	ERG_ADR, r6 ;\
	mov	ERG_PARAM, r7 ;\
	jal	_mem_w8

#define ARW_BASE(OP) \
	mov	ERG_ADR, r6 ;\
	jal	_mem_r8 ;\
	andi	0xFF, r10, ERG_PARAM ;\
	OP ;\
	mov	ERG_ADR, r6 ;\
	mov	ERG_PARAM, r7 ;\
	jal	_mem_w8

#define ARD16_BASE(OP) \
	mov	ERG_ADR, r6 ;\
	jal	_mem_r8 ;\
	addi	1, ERG_ADR, r6 ;\
	st.b	r10, ESTK_TMPACC+0[sp] ;\
	andi	0xFFFF, r6, r6 ;\
	jal	_mem_r8 ;\
	st.b	r10, ESTK_TMPACC+1[sp] ;\
	ld.h	ESTK_TMPACC+0[sp], ERG_PARAM ;\
	OP

/* IM PRIMS */
#define ARD_IM(OP) PRD_IM ; OP
/* A PRIMS */
#define ARD_A(OP) PRD_A ; OP
#define AWR_A(OP) OP ; PWR_A
#define ARW_A(OP) PRD_A ; OP ; PWR_A
/* REL PRIMS */
#define ARD_REL(OP) PRD_REL OP
/* ZP PRIMS */
#define ARD_ZP(OP) ADDR_ZP ; ARD_BASE(OP)
#define AWR_ZP(OP) ADDR_ZP ; AWR_BASE(OP)
#define ARW_ZP(OP) ADDR_ZP ; ARW_BASE(OP)
/* ZPX PRIMS */
#define ARD_ZPX(OP) ADDR_ZPX ; ARD_BASE(OP)
#define AWR_ZPX(OP) ADDR_ZPX ; AWR_BASE(OP)
#define ARW_ZPX(OP) ADDR_ZPX ; ARW_BASE(OP)
/* ZPY PRIMS */
#define ARD_ZPY(OP) ADDR_ZPY ; ARD_BASE(OP)
#define AWR_ZPY(OP) ADDR_ZPY ; AWR_BASE(OP)
#define ARW_ZPY(OP) ADDR_ZPY ; ARW_BASE(OP)
/* ZPIND PRIMS */
#define ARD_ZPIND(OP) ADDR_ZPIND ; ARD_BASE(OP)
#define AWR_ZPIND(OP) ADDR_ZPIND ; AWR_BASE(OP)
#define ARW_ZPIND(OP) ADDR_ZPIND ; ARW_BASE(OP)
/* AB PRIMS */
#define ARD_AB(OP) ADDR_AB ; ARD_BASE(OP)
#define AWR_AB(OP) ADDR_AB ; AWR_BASE(OP)
#define ARW_AB(OP) ADDR_AB ; ARW_BASE(OP)
/* ABX PRIMS */
#define ARD_ABX(OP) ADDR_ABX ; ARD_BASE(OP)
#define AWR_ABX(OP) ADDR_ABX ; AWR_BASE(OP)
#define ARW_ABX(OP) ADDR_ABX ; ARW_BASE(OP)
/* ABY PRIMS */
#define ARD_ABY(OP) ADDR_ABY ; ARD_BASE(OP)
#define AWR_ABY(OP) ADDR_ABY ; AWR_BASE(OP)
#define ARW_ABY(OP) ADDR_ABY ; ARW_BASE(OP)
/* IX PRIMS */
#define ARD_IX(OP) ADDR_IX ; ARD_BASE(OP)
#define AWR_IX(OP) ADDR_IX ; AWR_BASE(OP)
#define ARW_IX(OP) ADDR_IX ; ARW_BASE(OP)
/* IY PRIMS */
#define ARD_IY(OP) ADDR_IY ; ARD_BASE(OP)
#define AWR_IY(OP) ADDR_IY ; AWR_BASE(OP)
#define ARW_IY(OP) ADDR_IY ; ARW_BASE(OP)
/* IMZP PRIMS */
#define ARD_IMZP(OP)  PRD_TST_NN ; ADDR_ZP ; ARD_BASE(OP)
/* IMZPX PRIMS */
#define ARD_IMZPX(OP) PRD_TST_NN ; ADDR_ZPX ; ARD_BASE(OP)
/* IMAB PRIMS */
#define ARD_IMAB(OP)  PRD_TST_NN ; ADDR_AB ; ARD_BASE(OP)
/* IMABX PRIMS */
#define ARD_IMABX(OP) PRD_TST_NN ; ADDR_ABX ; ARD_BASE(OP)
/* ABADR PRIMS */
#define ARD_ABADR(OP) PRD_ABADR ; OP
/* ABIND PRIMS */
#define ARD_ABIND(OP) ADDR_AB ; ARD16_BASE(OP)
/* ABINDX PRIMS */
#define ARD_ABINDX(OP) ADDR_ABX ; ARD16_BASE(OP)
/* BLK PRIMS */
#define ARD_BLK(OP) \
	ADDR_AB ;\
	st.h	ERG_ADR, ESTK_BLKSRC+0[sp] ;\
	st.h	r0, ESTK_BLKSRC+2[sp] ;\
	ADDR_AB ;\
	st.h	ERG_ADR, ESTK_BLKDST+0[sp] ;\
	st.h	r0, ESTK_BLKDST+2[sp] ;\
	ADDR_AB ;\
	st.h	ERG_ADR, ESTK_BLKLEN+0[sp] ;\
	st.h	r0, ESTK_BLKLEN+2[sp] ;\
	OP

/**********************************************/
/**************** OPCODE PRIMS ****************/
/**********************************************/
#define OP_ADC \

#define OP_SBC \

#define OP_CMP_BASE(reg) \

#define OP_CMP OP_CMP_BASE(g_cpu.a)
#define OP_CPX OP_CMP_BASE(g_cpu.x)
#define OP_CPY OP_CMP_BASE(g_cpu.y)

/* TODO: These need T flag support */
#define OP_AND
#define OP_EOR
#define OP_ORA

#define OP_BIT \

#define OP_ASL \

#define OP_LSR \

#define OP_ROL \

#define OP_ROR \

#define OP_BBR(I) \

#define OP_BBR0 OP_BBR(0)
#define OP_BBR1 OP_BBR(1)
#define OP_BBR2 OP_BBR(2)
#define OP_BBR3 OP_BBR(3)
#define OP_BBR4 OP_BBR(4)
#define OP_BBR5 OP_BBR(5)
#define OP_BBR6 OP_BBR(6)
#define OP_BBR7 OP_BBR(7)

#define OP_BBS(I) \

#define OP_BBS0 OP_BBS(0)
#define OP_BBS1 OP_BBS(1)
#define OP_BBS2 OP_BBS(2)
#define OP_BBS3 OP_BBS(3)
#define OP_BBS4 OP_BBS(4)
#define OP_BBS5 OP_BBS(5)
#define OP_BBS6 OP_BBS(6)
#define OP_BBS7 OP_BBS(7)

#define OP_Bcond(COND) \


#define OP_BVC OP_Bcond(!(g_cpu.p & PFLG_V))
#define OP_BVS OP_Bcond( (g_cpu.p & PFLG_V))
#define OP_BCC OP_Bcond(!(g_cpu.p & PFLG_C))
#define OP_BCS OP_Bcond( (g_cpu.p & PFLG_C))
#define OP_BNE OP_Bcond(!(g_cpu.p & PFLG_Z))
#define OP_BEQ OP_Bcond( (g_cpu.p & PFLG_Z))
#define OP_BPL OP_Bcond(!(g_cpu.p & PFLG_N))
#define OP_BMI OP_Bcond( (g_cpu.p & PFLG_N))

#define OP_BRA OP_Bcond(1)

#define OP_TAX
#define OP_TXA
#define OP_TAY
#define OP_TYA
#define OP_TSX
#define OP_TXS

#define OP_SAX
#define OP_SAY
#define OP_SXY

#define OP_DEC
#define OP_INC
#define OP_DEX
#define OP_INX
#define OP_DEY
#define OP_INY

#define OP_TST \


#define OP_TMA \


#define OP_TAM \


#define OP_BSR

#define OP_CLA
#define OP_CLX
#define OP_CLY
#define OP_CLC
#define OP_CLD
#define OP_CLI
#define OP_CLV

#define OP_SEC
#define OP_SED
#define OP_SEI
#define OP_SET

#define OP_CSH
#define OP_CSL

#define OP_TRB \

#define OP_TSB \

#define OP_SMB(I)
#define OP_SMB0 OP_SMB(0)
#define OP_SMB1 OP_SMB(1)
#define OP_SMB2 OP_SMB(2)
#define OP_SMB3 OP_SMB(3)
#define OP_SMB4 OP_SMB(4)
#define OP_SMB5 OP_SMB(5)
#define OP_SMB6 OP_SMB(6)
#define OP_SMB7 OP_SMB(7)

#define OP_RMB(I)
#define OP_RMB0 OP_RMB(0)
#define OP_RMB1 OP_RMB(1)
#define OP_RMB2 OP_RMB(2)
#define OP_RMB3 OP_RMB(3)
#define OP_RMB4 OP_RMB(4)
#define OP_RMB5 OP_RMB(5)
#define OP_RMB6 OP_RMB(6)
#define OP_RMB7 OP_RMB(7)

#define OP_LDA
#define OP_LDX
#define OP_LDY

#define OP_STA
#define OP_STX
#define OP_STY
#define OP_STZ

#define OP_RTI \

#define OP_RTS \


#define OP_PHA
#define OP_PHP
#define OP_PHX
#define OP_PHY
#define OP_PLA
#define OP_PLP
#define OP_PLX
#define OP_PLY

#define OP_JMP
#define OP_JSR

#define OP_ST0
#define OP_ST1
#define OP_ST2

#define OP_TAI \

#define OP_TDD \

#define OP_TIA \

#define OP_TII \

#define OP_TIN \


#define OP_BRK
#define OP_NOP
