/* Opcode primitives */

/*********************************************/
/**************** MISC. PRIMS ****************/
/*********************************************/
#define FETCH8_PP \
	cmp	0, r6 ;\
	be	8f ;\
	ld.b	1[r6], r10 ;\
	add	1, r6 ;\
	add	1, ERG_PC ;\
	br	9f ;\
8:	jal	fetch_operand ;\
9:

#define FETCH16_PP(tgtreg) \
	cmp	0, r6 ;\
	be	8f ;\
	ld.b	1[r6], tgtreg ;\
	ld.b	2[r6], r10 ;\
	add	2, r6 ;\
	add	2, ERG_PC ;\
	br	9f ;\
8:	jal	fetch_operand ;\
	mov	r10, tgtreg ;\
	jal	fetch_operand ;\
9:	andi	0xFF, tgtreg, tgtreg ;\
	shl	8, r10 ;\
	or	r10, tgtreg

#define PRIM_ZN(REG) \
	andi	0xFF, REG, r11 ;\
	setf	z, r10 ;\
	shl	1, r10 ;\
	andi	PFLG_N, r11, r11 ;\
	or	r11, ERG_P ;\
	or	r10, ERG_P

#define PRIM_ZN_MASK(REG) \
	andi	~(PFLG_Z|PFLG_N), ERG_P, ERG_P ;\
	PRIM_ZN(REG)

#define PFX_T \
	andi	PFLG_T, ERG_P, r0 ;\
	be	1f ;\
	mov	-3, r11 ;\
	shl	ERG_SHIFT, r11 ;\
	add	r11, ERG_LEFT ;\
	st.b	ERG_A, ESTK_TSAVE_A[sp] ;\
	ori	ZP_BASE, ERG_X, r6 ;\
	jal	_mem_r8 ;\
	andi	0xFF, r10, ERG_A ;\
1:

#define SFX_T \
	andi	PFLG_T, ERG_P, r0 ;\
	be	1f ;\
	ori	ZP_BASE, ERG_X, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_w8 ;\
	ld.h	ESTK_TSAVE_A[sp], ERG_A ;\
1:

/********************************************************/
/**************** ADDRESS MODE RAW PRIMS ****************/
/********************************************************/
#define ADDR_REL \
	FETCH8_PP ;\
	mov	r10, ERG_ADR ;\
	shl	24, ERG_ADR ;\
	sar	24, ERG_ADR ;\
	add	ERG_PC, ERG_ADR ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

#define ADDR_ZP \
	FETCH8_PP ;\
	andi	0xFF, r10, ERG_ADR ;\
	ori	ZP_BASE, ERG_ADR, ERG_ADR

#define ADDR_ZPX \
	FETCH8_PP ;\
	add	ERG_X, r10 ;\
	andi	0xFF, r10, ERG_ADR ;\
	ori	ZP_BASE, ERG_ADR, ERG_ADR

#define ADDR_ZPY \
	FETCH8_PP ;\
	add	ERG_Y, r10 ;\
	andi	0xFF, r10, ERG_ADR ;\
	ori	ZP_BASE, ERG_ADR, ERG_ADR

#define ADDR_ZPIND \
	FETCH8_PP ;\
	addi	1, r10, ERG_PARAM ;\
	andi	0xFF, r10, r10 ;\
	andi	0xFF, ERG_PARAM, ERG_PARAM ;\
	ori	ZP_BASE, r10, r6 ;\
	jal	_mem_r8 ;\
	ori	ZP_BASE, ERG_PARAM, r6 ;\
	andi	0xFF, r10, ERG_ADR ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	or	r10, ERG_ADR ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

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
	addi	1, r10, ERG_PARAM ;\
	andi	0xFF, r10, r10 ;\
	andi	0xFF, ERG_PARAM, ERG_PARAM ;\
	ori	ZP_BASE, r10, r6 ;\
	jal	_mem_r8 ;\
	ori	ZP_BASE, ERG_PARAM, r6 ;\
	andi	0xFF, r10, ERG_ADR ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	or	r10, ERG_ADR ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

#define ADDR_IY \
	FETCH8_PP ;\
	addi	1, r10, ERG_PARAM ;\
	andi	0xFF, r10, r10 ;\
	andi	0xFF, ERG_PARAM, ERG_PARAM ;\
	ori	ZP_BASE, r10, r6 ;\
	jal	_mem_r8 ;\
	ori	ZP_BASE, ERG_PARAM, r6 ;\
	andi	0xFF, r10, ERG_ADR ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	or	r10, ERG_ADR ;\
	add	ERG_Y, ERG_ADR ;\
	andi	0xFFFF, ERG_ADR, ERG_ADR

#define PRD_IM \
	FETCH8_PP ;\
	andi	0xFF, r10, ERG_PARAM

#define PRD_A \
	mov	ERG_A, ERG_PARAM

#define PWR_A \
	andi	0xFF, ERG_PARAM, ERG_A

#define PRD_TST_NN \
	FETCH8_PP ;\
	st.b	r10, ESTK_TSTNN[sp] ;\
	st.b	r0, ESTK_TSTNN+1[sp]

#define PRD_ABADR \
	ADDR_AB ;\
	mov	ERG_ADR, ERG_PARAM

#define PRD_REL \
	ADDR_REL ;\
	mov	ERG_ADR, ERG_PARAM

/****************************************************/
/**************** ADDRESS MODE PRIMS ****************/
/****************************************************/
#define ARD_PFX \
	mov	ERG_ADR, r6 ;\
	jal	_mem_r8 ;\
	andi	0xFF, r10, ERG_PARAM
#define ARD_SFX

#define AWR_PFX
#define AWR_SFX \
	mov	ERG_ADR, r6 ;\
	mov	ERG_PARAM, r7 ;\
	jal	_mem_w8

#define ARW_PFX \
	mov	ERG_ADR, r6 ;\
	jal	_mem_r8 ;\
	andi	0xFF, r10, ERG_PARAM
#define ARW_SFX \
	mov	ERG_ADR, r6 ;\
	mov	ERG_PARAM, r7 ;\
	jal	_mem_w8

#define ARD16_PFX \
	mov	ERG_ADR, r6 ;\
	jal	_mem_r8 ;\
	addi	1, ERG_ADR, r6 ;\
	andi	0xFF, r10, ERG_PARAM ;\
	andi	0xFFFF, r6, r6 ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	or	r10, ERG_PARAM ;\
	andi	0xFFFF, ERG_PARAM, ERG_PARAM
#define ARD16_SFX

/* IM PRIMS */
#define ARD_IM(OP) PRD_IM ; OP
/* A PRIMS */
#define ARD_A(OP) PRD_A ; OP
#define AWR_A(OP) OP ; PWR_A
#define ARW_A(OP) PRD_A ; OP ; PWR_A
/* REL PRIMS */
#define ARD_REL(OP) PRD_REL ; OP
/* ZP PRIMS */
#define ARD_ZP(OP) ADDR_ZP ; ARD_PFX ; OP ; ARD_SFX
#define AWR_ZP(OP) ADDR_ZP ; AWR_PFX ; OP ; AWR_SFX
#define ARW_ZP(OP) ADDR_ZP ; ARW_PFX ; OP ; ARW_SFX
/* ZPX PRIMS */
#define ARD_ZPX(OP) ADDR_ZPX ; ARD_PFX ; OP ; ARD_SFX
#define AWR_ZPX(OP) ADDR_ZPX ; AWR_PFX ; OP ; AWR_SFX
#define ARW_ZPX(OP) ADDR_ZPX ; ARW_PFX ; OP ; ARW_SFX
/* ZPY PRIMS */
#define ARD_ZPY(OP) ADDR_ZPY ; ARD_PFX ; OP ; ARD_SFX
#define AWR_ZPY(OP) ADDR_ZPY ; AWR_PFX ; OP ; AWR_SFX
#define ARW_ZPY(OP) ADDR_ZPY ; ARW_PFX ; OP ; ARW_SFX
/* ZPIND PRIMS */
#define ARD_ZPIND(OP) ADDR_ZPIND ; ARD_PFX ; OP ; ARD_SFX
#define AWR_ZPIND(OP) ADDR_ZPIND ; AWR_PFX ; OP ; AWR_SFX
#define ARW_ZPIND(OP) ADDR_ZPIND ; ARW_PFX ; OP ; ARW_SFX
/* AB PRIMS */
#define ARD_AB(OP) ADDR_AB ; ARD_PFX ; OP ; ARD_SFX
#define AWR_AB(OP) ADDR_AB ; AWR_PFX ; OP ; AWR_SFX
#define ARW_AB(OP) ADDR_AB ; ARW_PFX ; OP ; ARW_SFX
/* ABX PRIMS */
#define ARD_ABX(OP) ADDR_ABX ; ARD_PFX ; OP ; ARD_SFX
#define AWR_ABX(OP) ADDR_ABX ; AWR_PFX ; OP ; AWR_SFX
#define ARW_ABX(OP) ADDR_ABX ; ARW_PFX ; OP ; ARW_SFX
/* ABY PRIMS */
#define ARD_ABY(OP) ADDR_ABY ; ARD_PFX ; OP ; ARD_SFX
#define AWR_ABY(OP) ADDR_ABY ; AWR_PFX ; OP ; AWR_SFX
#define ARW_ABY(OP) ADDR_ABY ; ARW_PFX ; OP ; ARW_SFX
/* IX PRIMS */
#define ARD_IX(OP) ADDR_IX ; ARD_PFX ; OP ; ARD_SFX
#define AWR_IX(OP) ADDR_IX ; AWR_PFX ; OP ; AWR_SFX
#define ARW_IX(OP) ADDR_IX ; ARW_PFX ; OP ; ARW_SFX
/* IY PRIMS */
#define ARD_IY(OP) ADDR_IY ; ARD_PFX ; OP ; ARD_SFX
#define AWR_IY(OP) ADDR_IY ; AWR_PFX ; OP ; AWR_SFX
#define ARW_IY(OP) ADDR_IY ; ARW_PFX ; OP ; ARW_SFX
/* IMZP PRIMS */
#define ARD_IMZP(OP)  PRD_TST_NN ; ADDR_ZP ; ARD_PFX ; OP ; ARD_SFX
/* IMZPX PRIMS */
#define ARD_IMZPX(OP) PRD_TST_NN ; ADDR_ZPX ; ARD_PFX ; OP ; ARD_SFX
/* IMAB PRIMS */
#define ARD_IMAB(OP)  PRD_TST_NN ; ADDR_AB ; ARD_PFX ; OP ; ARD_SFX
/* IMABX PRIMS */
#define ARD_IMABX(OP) PRD_TST_NN ; ADDR_ABX ; ARD_PFX ; OP ; ARD_SFX
/* ABADR PRIMS */
#define ARD_ABADR(OP) PRD_ABADR ; OP
/* ABIND PRIMS */
#define ARD_ABIND(OP) ADDR_AB ; ARD16_PFX ; OP ; ARD16_SFX
/* ABINDX PRIMS */
#define ARD_ABINDX(OP) ADDR_ABX ; ARD16_PFX ; OP ; ARD16_SFX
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
	cmp	0, ERG_ADR ;\
	bne	7f ;\
	movhi	1, r0, ERG_ADR ;\
7:	mov	r0, r11 ;\
	sub	ERG_ADR, r11 ;\
	shl	1, r11 ;\
	sub	ERG_ADR, r11 ;\
	shl	1, r11 ;\
	shl	ERG_SHIFT, r11 ;\
	add	r11, ERG_LEFT ;\
	OP

/**********************************************/
/**************** OPCODE PRIMS ****************/
/**********************************************/
#define OP_ADC PFX_T ;\
	andi	PFLG_D, ERG_P, r0 ;\
	bne	1f ;\
	andi	PFLG_C, ERG_P, r10 ;\
	add	ERG_A, r10 ;\
	add	ERG_PARAM, r10 ;\
	andi	~(PFLG_N|PFLG_V|PFLG_Z|PFLG_C), ERG_P, ERG_P ;\
	xori	0x80, ERG_PARAM, r11 ;\
	xor	ERG_A, r11 ;\
	mov	r10, r12 ;\
	xor	ERG_A, r12 ;\
	and	r12, r11 ;\
	shr	1, r11 ;\
	andi	PFLG_V, r11, r11 ;\
	or	r11, ERG_P ;\
	andi	0xFF, r10, ERG_A ;\
	shr	8, r10 ;\
	andi	PFLG_C, r10, r10 ;\
	or	r10, ERG_P ;\
	br	2f ;\
1: /* Decimal mode */ ;\
	mov	-1, r11 ;\
	shl	ERG_SHIFT, r11 ;\
	add	r11, ERG_LEFT ;\
	andi	PFLG_C, ERG_P, r10 ;\
	andi	0xF, ERG_A, r11 ;\
	andi	0xF, ERG_PARAM, r12 ;\
	andi	0xF0, ERG_A, r13 ;\
	andi	0xF0, ERG_PARAM, r14 ;\
	add	r11, r10 ;\
	add	r14, r13 ;\
	add	r12, r10 ;\
	andi	~(PFLG_N|PFLG_Z|PFLG_C), ERG_P, ERG_P ;\
	cmp	10, r10 ;\
	blt	1f ;\
	add	6, r10 ;\
	addi	0x10, r13, r13 ;\
1: ;\
	movea	0xA0, r0, r11 ;\
	cmp	r11, r13 ;\
	blt	1f ;\
	addi	0x60, r13, r13 ;\
1: ;\
	andi	0xF0, r13, r11 ;\
	andi	0xF, r10, ERG_A ;\
	or	r11, ERG_A ;\
	shr	8, r13 ;\
	andi	PFLG_C, r13, r13 ;\
	or	r13, ERG_P ;\
2: /* Common ending */ ;\
	PRIM_ZN(ERG_A) ;\
	SFX_T

#define OP_SBC \
	andi	PFLG_D, ERG_P, r0 ;\
	bne	1f ;\
	andi	PFLG_C, ERG_P, r11 ;\
	xori	PFLG_C, r11, r11 ;\
	mov	ERG_A, r10 ;\
	sub	r11, r10 ;\
	sub	ERG_PARAM, r10 ;\
	andi	~(PFLG_N|PFLG_V|PFLG_Z|PFLG_C), ERG_P, ERG_P ;\
	mov	ERG_PARAM, r11 ;\
	xor	ERG_A, r11 ;\
	mov	r10, r12 ;\
	xor	ERG_A, r12 ;\
	and	r12, r11 ;\
	shr	1, r11 ;\
	andi	PFLG_V, r11, r11 ;\
	or	r11, ERG_P ;\
	andi	0xFF, r10, ERG_A ;\
	shr	8, r10 ;\
	andi	PFLG_C, r10, r10 ;\
	xori	PFLG_C, r10, r10 ;\
	or	r10, ERG_P ;\
	br	2f ;\
1: /* Decimal mode */ ;\
	mov	-1, r11 ;\
	shl	ERG_SHIFT, r11 ;\
	add	r11, ERG_LEFT ;\
	andi	PFLG_C, ERG_P, r11 ;\
	xori	PFLG_C, r11, r11 ;\
	mov	ERG_A, r10 ;\
	sub	r11, r10 ;\
	sub	ERG_PARAM, r10 ;\
	/* r10 = res */ ;\
	andi	0xF, ERG_A, r12 ;\
	andi	0xF, ERG_PARAM, r13 ;\
	sub	r13, r12 ;\
	sub	r11, r12 ;\
	/* r12 = low */ ;\
	andi	0xF0, ERG_A, r13 ;\
	andi	0xF0, ERG_PARAM, r14 ;\
	sub	r14, r13 ;\
	/* r13 = high */ ;\
	andi	~(PFLG_N|PFLG_Z|PFLG_C), ERG_P, ERG_P ;\
	andi	0xF0, r12, r0 ;\
	be	1f ;\
	add	-6, r12 ;\
1: ;\
	andi	0x80, r12, r0 ;\
	be	1f ;\
	addi	-0x10, r13, r13 ;\
1: ;\
	andi	0xF00, r13, r0 ;\
	be	1f ;\
	addi	-0x60, r13, r13 ;\
1: ;\
	shr	8, r10 ;\
	andi	PFLG_C, r10, r10 ;\
	xori	PFLG_C, r10, r10 ;\
	or	r10, ERG_P ;\
	andi	0xF0, r13, ERG_A ;\
	andi	0xF, r12, r12 ;\
	or	r12, ERG_A ;\
2: /* Common ending */ ;\
	PRIM_ZN(ERG_A)

#define OP_CMP_BASE(REG) \
	mov	REG, r10 ;\
	sub	ERG_PARAM, r10 ;\
	andi	~(PFLG_N|PFLG_Z|PFLG_C), ERG_P, ERG_P ;\
	mov	r10, r11 ;\
	shr	8, r11 ;\
	andi	PFLG_C, r11, r11 ;\
	xori	PFLG_C, r11, r11 ;\
	or	r11, ERG_P ;\
	PRIM_ZN(r10)

#define OP_CMP OP_CMP_BASE(ERG_A)
#define OP_CPX OP_CMP_BASE(ERG_X)
#define OP_CPY OP_CMP_BASE(ERG_Y)

#define OP_AND PFX_T ;\
	and	ERG_PARAM, ERG_A ;\
	PRIM_ZN_MASK(ERG_A) ;\
	SFX_T
#define OP_EOR PFX_T ;\
	xor	ERG_PARAM, ERG_A ;\
	PRIM_ZN_MASK(ERG_A) ;\
	SFX_T
#define OP_ORA PFX_T ;\
	or	ERG_PARAM, ERG_A ;\
	PRIM_ZN_MASK(ERG_A) ;\
	SFX_T

#define OP_BIT \
	andi	PFLG_N|PFLG_V, ERG_PARAM, r10 ;\
	andi	~(PFLG_Z|PFLG_N|PFLG_V), ERG_P, ERG_P ;\
	or	r10, ERG_P ;\
	and	ERG_A, ERG_PARAM ;\
	bne	1f ;\
	ori	PFLG_Z, ERG_P, ERG_P ;\
1:
#define OP_ASL \
	mov	ERG_PARAM, r10 ;\
	andi	~(PFLG_Z|PFLG_N|PFLG_C), ERG_P, ERG_P ;\
	shr	7, r10 ;\
	andi	PFLG_C, r10, r10 ;\
	or	r10, ERG_P ;\
	shl	1, ERG_PARAM ;\
	andi	0xFF, ERG_PARAM, ERG_PARAM ;\
	PRIM_ZN(ERG_PARAM)
#define OP_LSR \
	andi	PFLG_C, ERG_PARAM, r10 ;\
	andi	~(PFLG_Z|PFLG_N|PFLG_C), ERG_P, ERG_P ;\
	or	r10, ERG_P ;\
	shr	1, ERG_PARAM ;\
	PRIM_ZN(ERG_PARAM)
#define OP_ROL \
	mov	ERG_PARAM, r10 ;\
	andi	PFLG_C, ERG_P, r11 ;\
	shr	7, r10 ;\
	shl	1, ERG_PARAM ;\
	or	r11, ERG_PARAM ;\
	andi	PFLG_C, r10, r10 ;\
	andi	0xFF, ERG_PARAM, ERG_PARAM ;\
	andi	~(PFLG_Z|PFLG_N|PFLG_C), ERG_P, ERG_P ;\
	or	r10, ERG_P ;\
	PRIM_ZN(ERG_PARAM)
#define OP_ROR \
	andi	PFLG_C, ERG_PARAM, r10 ;\
	andi	PFLG_C, ERG_P, r11 ;\
	shr	1, ERG_PARAM ;\
	shl	7, r11 ;\
	or	r11, ERG_PARAM ;\
	andi	~(PFLG_Z|PFLG_N|PFLG_C), ERG_P, ERG_P ;\
	or	r10, ERG_P ;\
	PRIM_ZN(ERG_PARAM)

#define OP_BBR(I) \
	mov	ERG_PC, r6 ;\
	add	1, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC ;\
	andi	1 << I, ERG_PARAM, r0 ;\
	bne	1f ;\
	jal	_mem_fetch8 ;\
	shl	24, r10 ;\
	sar	24, r10 ;\
	add	r10, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC ;\
	mov	-2, r11 ;\
	shl	ERG_SHIFT, r11 ;\
	add	r11, ERG_LEFT ;\
1:
#define OP_BBR0 OP_BBR(0)
#define OP_BBR1 OP_BBR(1)
#define OP_BBR2 OP_BBR(2)
#define OP_BBR3 OP_BBR(3)
#define OP_BBR4 OP_BBR(4)
#define OP_BBR5 OP_BBR(5)
#define OP_BBR6 OP_BBR(6)
#define OP_BBR7 OP_BBR(7)

#define OP_BBS(I) \
	mov	ERG_PC, r6 ;\
	add	1, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC ;\
	andi	1 << I, ERG_PARAM, r0 ;\
	be	1f ;\
	jal	_mem_fetch8 ;\
	shl	24, r10 ;\
	sar	24, r10 ;\
	add	r10, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC ;\
	mov	-2, r11 ;\
	shl	ERG_SHIFT, r11 ;\
	add	r11, ERG_LEFT ;\
1:
#define OP_BBS0 OP_BBS(0)
#define OP_BBS1 OP_BBS(1)
#define OP_BBS2 OP_BBS(2)
#define OP_BBS3 OP_BBS(3)
#define OP_BBS4 OP_BBS(4)
#define OP_BBS5 OP_BBS(5)
#define OP_BBS6 OP_BBS(6)
#define OP_BBS7 OP_BBS(7)

#define OP_BVC \
	andi	PFLG_V, ERG_P, r0 ;\
	bne	1f ;\
	jr	branch_taken ;\
1:
#define OP_BVS \
	andi	PFLG_V, ERG_P, r0 ;\
	be	1f ;\
	jr	branch_taken ;\
1:
#define OP_BCC \
	andi	PFLG_C, ERG_P, r0 ;\
	bne	1f ;\
	jr	branch_taken ;\
1:
#define OP_BCS \
	andi	PFLG_C, ERG_P, r0 ;\
	be	1f ;\
	jr	branch_taken ;\
1:
#define OP_BNE \
	andi	PFLG_Z, ERG_P, r0 ;\
	bne	1f ;\
	jr	branch_taken ;\
1:
#define OP_BEQ \
	andi	PFLG_Z, ERG_P, r0 ;\
	be	1f ;\
	jr	branch_taken ;\
1:
#define OP_BPL \
	andi	PFLG_N, ERG_P, r0 ;\
	bne	1f ;\
	jr	branch_taken ;\
1:
#define OP_BMI \
	andi	PFLG_N, ERG_P, r0 ;\
	be	1f ;\
	jr	branch_taken ;\
1:

#define OP_BRA \
	mov	0, r11 ;\
	jr	branch_to

#define OP_TAX \
	mov	ERG_A, ERG_X ;\
	PRIM_ZN_MASK(ERG_A)
#define OP_TXA \
	mov	ERG_X, ERG_A ;\
	PRIM_ZN_MASK(ERG_A)
#define OP_TAY \
	mov	ERG_A, ERG_Y ;\
	PRIM_ZN_MASK(ERG_A)
#define OP_TYA \
	mov	ERG_Y, ERG_A ;\
	PRIM_ZN_MASK(ERG_A)
#define OP_TSX \
	andi	0xFF, ERG_S, ERG_X ;\
	PRIM_ZN_MASK(ERG_X)
#define OP_TXS \
	ori	0x2100, ERG_X, ERG_S

#define OP_SAX \
	mov	ERG_X, r10 ;\
	mov	ERG_A, ERG_X ;\
	mov	r10, ERG_A
#define OP_SAY \
	mov	ERG_Y, r10 ;\
	mov	ERG_A, ERG_Y ;\
	mov	r10, ERG_A
#define OP_SXY \
	mov	ERG_Y, r10 ;\
	mov	ERG_X, ERG_Y ;\
	mov	r10, ERG_X

#define OP_DEC \
	add	-1, ERG_PARAM ;\
	PRIM_ZN_MASK(ERG_PARAM)
#define OP_INC \
	add	1, ERG_PARAM ;\
	PRIM_ZN_MASK(ERG_PARAM)
#define OP_DEX \
	add	-1, ERG_X ;\
	andi	0xFF, ERG_X, ERG_X ;\
	PRIM_ZN_MASK(ERG_X)
#define OP_INX \
	add	1, ERG_X ;\
	andi	0xFF, ERG_X, ERG_X ;\
	PRIM_ZN_MASK(ERG_X)
#define OP_DEY \
	add	-1, ERG_Y ;\
	andi	0xFF, ERG_Y, ERG_Y ;\
	PRIM_ZN_MASK(ERG_Y)
#define OP_INY \
	add	1, ERG_Y ;\
	andi	0xFF, ERG_Y, ERG_Y ;\
	PRIM_ZN_MASK(ERG_Y)

#define OP_TST \
	andi	~(PFLG_Z|PFLG_V|PFLG_N), ERG_P, ERG_P ;\
	andi	PFLG_V|PFLG_N, ERG_PARAM, r10 ;\
	or	r10, ERG_P ;\
	ld.w	ESTK_TSTNN[sp], r10 ;\
	and	ERG_PARAM, r10 ;\
	bne	1f ;\
	ori	PFLG_Z, ERG_P, ERG_P ;\
1:

#define OP_TMA \
	andi	0x80, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	7, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
	br	2f ;\
1:	andi	0x40, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	6, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
	br	2f ;\
1:	andi	0x20, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	5, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
	br	2f ;\
1:	andi	0x10, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	4, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
	br	2f ;\
1:	andi	0x08, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	3, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
	br	2f ;\
1:	andi	0x04, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	2, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
	br	2f ;\
1:	andi	0x02, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	1, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
	br	2f ;\
1:	andi	0x01, ERG_PARAM, r0 ;\
	be	2f ;\
	mov	0, r6 ;\
	jal	_mem_getmpr ;\
	andi	0xFF, r10, ERG_A ;\
2:

#define OP_TAM \
	andi	0x80, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	7, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:	andi	0x40, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	6, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:	andi	0x20, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	5, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:	andi	0x10, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	4, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:	andi	0x08, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	3, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:	andi	0x04, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	2, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:	andi	0x02, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	1, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:	andi	0x01, ERG_PARAM, r0 ;\
	be	1f ;\
	mov	0, r6 ;\
	mov	ERG_A, r7 ;\
	jal	_mem_setmpr ;\
1:

#define OP_CLA \
	mov	r0, ERG_A
#define OP_CLX \
	mov	r0, ERG_X
#define OP_CLY \
	mov	r0, ERG_Y
#define OP_CLC \
	andi	~PFLG_C, ERG_P, ERG_P
#define OP_CLD \
	andi	~PFLG_D, ERG_P, ERG_P
#define OP_CLI \
	andi	~PFLG_I, ERG_P, ERG_P
#define OP_CLV \
	andi	~PFLG_V, ERG_P, ERG_P

#define OP_SEC \
	ori	PFLG_C, ERG_P, ERG_P
#define OP_SED \
	ori	PFLG_D, ERG_P, ERG_P
#define OP_SEI \
	ori	PFLG_I, ERG_P, ERG_P
#define OP_SET \
	ori	PFLG_T, ERG_P, ERG_P

#if JIT
#define SPEED_CHANGED \
	mov	-1, r6 ;\
	jal	_jit_update ;\
	jal	_cpu_kick_check
#else
#define SPEED_CHANGED
#endif
#define OP_CSH \
	mov	0, ERG_SHIFT ;\
	mov	1, r10 ;\
	st.b	r10, 0x0E[ERG_CPU] /* g_cpu.speed */ ;\
	SPEED_CHANGED
#define OP_CSL \
	mov	2, ERG_SHIFT ;\
	st.b	r0, 0x0E[ERG_CPU] /* g_cpu.speed */ ;\
	SPEED_CHANGED

#define OP_TRB \
	andi	~(PFLG_Z|PFLG_V|PFLG_N), ERG_P, ERG_P ;\
	andi	PFLG_V|PFLG_N, ERG_PARAM, r10 ;\
	or	r10, ERG_P ;\
	xori	0xFF, ERG_A, r10 ;\
	and	r10, ERG_PARAM ;\
	bne	1f ;\
	ori	PFLG_Z, ERG_P, ERG_P ;\
1:

#define OP_TSB \
	andi	~(PFLG_Z|PFLG_V|PFLG_N), ERG_P, ERG_P ;\
	andi	PFLG_V|PFLG_N, ERG_PARAM, r10 ;\
	or	r10, ERG_P ;\
	or	ERG_A, ERG_PARAM ;\
	bne	1f ;\
	ori	PFLG_Z, ERG_P, ERG_P ;\
1:

#define OP_SMB(I) \
	ori	1 << I, ERG_PARAM, ERG_PARAM
#define OP_SMB0 OP_SMB(0)
#define OP_SMB1 OP_SMB(1)
#define OP_SMB2 OP_SMB(2)
#define OP_SMB3 OP_SMB(3)
#define OP_SMB4 OP_SMB(4)
#define OP_SMB5 OP_SMB(5)
#define OP_SMB6 OP_SMB(6)
#define OP_SMB7 OP_SMB(7)

#define OP_RMB(I) \
	andi	~(1 << I), ERG_PARAM, ERG_PARAM
#define OP_RMB0 OP_RMB(0)
#define OP_RMB1 OP_RMB(1)
#define OP_RMB2 OP_RMB(2)
#define OP_RMB3 OP_RMB(3)
#define OP_RMB4 OP_RMB(4)
#define OP_RMB5 OP_RMB(5)
#define OP_RMB6 OP_RMB(6)
#define OP_RMB7 OP_RMB(7)

#define OP_LDA \
	andi	0xFF, ERG_PARAM, ERG_A ;\
	PRIM_ZN_MASK(ERG_A)
#define OP_LDX \
	andi	0xFF, ERG_PARAM, ERG_X ;\
	PRIM_ZN_MASK(ERG_X)
#define OP_LDY \
	andi	0xFF, ERG_PARAM, ERG_Y ;\
	PRIM_ZN_MASK(ERG_Y)

#define OP_STA \
	mov	ERG_A, ERG_PARAM
#define OP_STX \
	mov	ERG_X, ERG_PARAM
#define OP_STY \
	mov	ERG_Y, ERG_PARAM
#define OP_STZ \
	mov	r0, ERG_PARAM

#define OP_RTI \
	jal	_cpu_pop_int ;\
	andi	0xFF, r10, ERG_P ;\
	jal	_cpu_pop_int ;\
	andi	0xFF, r10, ERG_PC ;\
	jal	_cpu_pop_int ;\
	shl	8, r10 ;\
	or	r10, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC

#define OP_RTS \
	jal	_cpu_pop_int ;\
	andi	0xFF, r10, ERG_PC ;\
	jal	_cpu_pop_int ;\
	shl	8, r10 ;\
	or	r10, ERG_PC ;\
	add	1, ERG_PC ;\
	andi	0xFFFF, ERG_PC, ERG_PC

#define OP_PHA \
	mov	ERG_A, r6 ;\
	jal	_cpu_push_int
#define OP_PHP \
	andi	~PFLG_T, ERG_P, ERG_P ;\
	ori	PFLG_B, ERG_P, r6 ;\
	jal	_cpu_push_int
#define OP_PHX \
	mov	ERG_X, r6 ;\
	jal	_cpu_push_int
#define OP_PHY \
	mov	ERG_Y, r6 ;\
	jal	_cpu_push_int
#define OP_PLA \
	jal	_cpu_pop_int ;\
	andi	0xFF, r10, ERG_A ;\
	PRIM_ZN_MASK(ERG_A)
#define OP_PLP \
	jal	_cpu_pop_int ;\
	andi	0xFF, r10, ERG_P
#define OP_PLX \
	jal	_cpu_pop_int ;\
	andi	0xFF, r10, ERG_X ;\
	PRIM_ZN_MASK(ERG_X)
#define OP_PLY \
	jal	_cpu_pop_int ;\
	andi	0xFF, r10, ERG_Y ;\
	PRIM_ZN_MASK(ERG_Y)

#define OP_JMP \
	mov	ERG_PARAM, ERG_PC
#define OP_JSR \
	mov	ERG_PARAM, r6 ;\
	jal	_cpu_makecall_int
#define OP_BSR OP_JSR

#define OP_ST0 \
	mov	0, r6 ;\
	mov	ERG_PARAM, r7 ;\
	jal	_vdc_io_w

#define OP_ST1 \
	mov	2, r6 ;\
	mov	ERG_PARAM, r7 ;\
	jal	_vdc_io_w

#define OP_ST2 \
	mov	3, r6 ;\
	mov	ERG_PARAM, r7 ;\
	jal	_vdc_io_w

/* The Arcade Card does whole transfers (io/arcade.c). */
#if PCE_CD_MEMORY == 2
#define ARCADE_BLOCK(KIND) \
	ld.w	ESTK_BLKSRC[sp], r6 ;\
	ld.w	ESTK_BLKDST[sp], r7 ;\
	ld.w	ESTK_BLKLEN[sp], r8 ;\
	mov	KIND, r9 ;\
	jal	arcade_block_kick ;\
	cmp	0, r10 ;\
	bne	9f ;
#else
#define ARCADE_BLOCK(KIND)
#endif

#define OP_TAI \
	ARCADE_BLOCK(3) \
	mov	r0, ERG_PARAM ;\
1:	ld.w	ESTK_BLKSRC[sp], r6 ;\
	add	ERG_PARAM, r6 ;\
	andi	0xFFFF, r6, r6 ;\
	jal	_blk_r8 ;\
	andi	0xFF, r10, r7 ;\
	ld.w	ESTK_BLKDST[sp], r6 ;\
	addi	1, r6, r10 ;\
	andi	0xFFFF, r10, r10 ;\
	st.h	r10, ESTK_BLKDST[sp] ;\
	jal	_mem_w8 ;\
	xori	1, ERG_PARAM, ERG_PARAM ;\
	ld.w	ESTK_BLKLEN[sp], r6 ;\
	add	-1, r6 ;\
	st.h	r6, ESTK_BLKLEN[sp] ;\
	bne	1b ;\
9:
#define OP_TDD \
1:	ld.w	ESTK_BLKSRC[sp], r6 ;\
	addi	-1, r6, r10 ;\
	andi	0xFFFF, r10, r10 ;\
	st.h	r10, ESTK_BLKSRC[sp] ;\
	jal	_blk_r8 ;\
	andi	0xFF, r10, r7 ;\
	ld.w	ESTK_BLKDST[sp], r6 ;\
	addi	-1, r6, r10 ;\
	andi	0xFFFF, r10, r10 ;\
	st.h	r10, ESTK_BLKDST[sp] ;\
	jal	_mem_w8 ;\
	ld.w	ESTK_BLKLEN[sp], r6 ;\
	add	-1, r6 ;\
	st.h	r6, ESTK_BLKLEN[sp] ;\
	bne	1b
#define OP_TIA \
	ld.w	ESTK_BLKSRC[sp], r6 ;\
	ld.w	ESTK_BLKDST[sp], r7 ;\
	ld.w	ESTK_BLKLEN[sp], r8 ;\
	jal	_vdc_try_tia ;\
	cmp	0, r10 ;\
	bne	9f ;\
	ARCADE_BLOCK(0) \
	mov	r0, ERG_PARAM ;\
1:	ld.w	ESTK_BLKSRC[sp], r6 ;\
	addi	1, r6, r10 ;\
	andi	0xFFFF, r10, r10 ;\
	st.h	r10, ESTK_BLKSRC[sp] ;\
	jal	_blk_r8 ;\
	andi	0xFF, r10, r7 ;\
	ld.w	ESTK_BLKDST[sp], r6 ;\
	add	ERG_PARAM, r6 ;\
	andi	0xFFFF, r6, r6 ;\
	jal	_mem_w8 ;\
	xori	1, ERG_PARAM, ERG_PARAM ;\
	ld.w	ESTK_BLKLEN[sp], r6 ;\
	add	-1, r6 ;\
	st.h	r6, ESTK_BLKLEN[sp] ;\
	bne	1b ;\
9:
#define OP_TII \
	ld.w	ESTK_BLKSRC[sp], r6 ;\
	ld.w	ESTK_BLKDST[sp], r7 ;\
	ld.w	ESTK_BLKLEN[sp], r8 ;\
	jal	_mem_try_tii ;\
	cmp	0, r10 ;\
	bne	9f ;\
	ARCADE_BLOCK(1) \
1:	ld.w	ESTK_BLKSRC[sp], r6 ;\
	addi	1, r6, r10 ;\
	andi	0xFFFF, r10, r10 ;\
	st.h	r10, ESTK_BLKSRC[sp] ;\
	jal	_blk_r8 ;\
	andi	0xFF, r10, r7 ;\
	ld.w	ESTK_BLKDST[sp], r6 ;\
	addi	1, r6, r10 ;\
	andi	0xFFFF, r10, r10 ;\
	st.h	r10, ESTK_BLKDST[sp] ;\
	jal	_mem_w8 ;\
	ld.w	ESTK_BLKLEN[sp], r6 ;\
	add	-1, r6 ;\
	st.h	r6, ESTK_BLKLEN[sp] ;\
	bne	1b ;\
9:
#define OP_TIN \
	ARCADE_BLOCK(2) \
1:	ld.w	ESTK_BLKSRC[sp], r6 ;\
	addi	1, r6, r10 ;\
	andi	0xFFFF, r10, r10 ;\
	st.h	r10, ESTK_BLKSRC[sp] ;\
	jal	_blk_r8 ;\
	andi	0xFF, r10, r7 ;\
	ld.w	ESTK_BLKDST[sp], r6 ;\
	jal	_mem_w8 ;\
	ld.w	ESTK_BLKLEN[sp], r6 ;\
	add	-1, r6 ;\
	st.h	r6, ESTK_BLKLEN[sp] ;\
	bne	1b ;\
9:

#define OP_BRK \
	st.b	r0, LOW_IRQ_STEP[r0]	/* it sets I at once */ ;\
	andi	~PFLG_T, ERG_P, ERG_P ;\
	addi	1, ERG_PC, ERG_PC ;\
	mov	ERG_PC, r6 ;\
	shr	8, r6 ;\
	jal	_cpu_push_int ;\
	andi	0xFF, ERG_PC, r6 ;\
	jal	_cpu_push_int ;\
	ori	PFLG_B, ERG_P, r6 ;\
	jal	_cpu_push_int ;\
	ori	CPUV_BRK, r0, r6 ;\
	jal	_mem_r8 ;\
	andi	0xFF, r10, ERG_PC ;\
	ori	CPUV_BRK+1, r0, r6 ;\
	jal	_mem_r8 ;\
	shl	8, r10 ;\
	or	r10, ERG_PC ;\
	ori	PFLG_I, ERG_P, ERG_P ;\
	andi	~PFLG_D, ERG_P, ERG_P ;\
	andi	0xFFFF, ERG_PC, ERG_PC

#define OP_NOP
