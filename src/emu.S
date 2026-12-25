	.section .text
	.balign	16

/* Set this to play an HES file instead of a full game */
#define USING_HES 0
#include "cdmem.h"

	.global	_emu_init
	.global	_emu_reset
	.global	_emu_run

_emu_init:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
/* Load the ROM */
#if USING_HES
	jal	_hes_load
#else
	jal	_rom_load
#endif
/* Init the basics */
	jal	_mem_init
	jal	_cpu_init
/* Init the I/O devices */
	jal	_vdc_init
	jal	_vce_init
	jal	_psg_init
	jal	_tmr_init
	jal	_ioprt_init
	jal	_intctrl_init
	jal	_ext1_init
	jal	_ext2_init
/* End with a reset */
	jal	_emu_reset

	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

_emu_reset:
	addi	-4, sp, sp
	st.w	lp, 0[sp]
/* Reset the basics */
	jal	_mem_reset
	jal	_cpu_reset
/* Reset the I/O devices */
	jal	_vdc_reset
	jal	_vce_reset
	jal	_psg_reset
	jal	_tmr_reset
	jal	_ioprt_reset
	jal	_intctrl_reset
	jal	_ext1_reset
	jal	_ext2_reset

/* If doing an HES, we need to do the setup */
#if USING_HES
	jal	_hes_set
#endif

	ld.w	0[sp], lp
	addi	4, sp, sp
	jmp	[lp]

_emu_run:
	movhi	hi(_emu_loop), r0, lp
	movea	lo(_emu_loop), lp, lp
_emu_loop:
	movhi	hi(_g_running), r0, r10
	ld.w	lo(_g_running)[r10], r11
	cmp	0, r11
	bne	1f
#if CD_GAMES
	movhi	hi(_g_menu), r0, r10
	ld.b	lo(_g_menu)[r10], r11
	cmp	0, r11
	be	_emu_loop
	jr	_menu_return		/* does not come back */
#else
	br	_emu_loop
#endif
1:
	ori	50000, r0, r6
	jal	_cpu_run
#if JIT
	jal	_jit_poll
#endif
	jal	_cd_poll
	jr	_emu_loop
