	.global _g_tmprom, _g_tmprom_size
	.global _g_syscard, _g_syscard_size
#include "cdmem.h"
	.balign 16
_g_tmprom:
#ifdef HUCARD
	.incbin HUCARD
	.if (. - _g_tmprom) == 0 || ((. - _g_tmprom) & 8191)
	.error "Expected a headerless HuCard in 8 KiB banks"
	.endif
#endif
_g_tmprom_size:
	.long . - _g_tmprom
_g_syscard:
#ifdef SYSCARD
#if PCE_CD_MEMORY == 2
	/* No room for all of it. bios.c needs the PSG and graphics drivers in banks 2 and 3. */
	.incbin SYSCARD, 0, 0x8000
#else
	.incbin SYSCARD
	.if (. - _g_syscard) != 262144
	.error "Expected a 256 KiB System Card"
	.endif
#endif
#endif
#if BIOS_HLE
	/* Two banks for bios/bios.c to fill. RTS, in case of a call to anywhere else */
	.if (. - _g_syscard) == 0
	.fill	16384, 1, 0x60
	.endif
#endif
_g_syscard_size:
	.long . - _g_syscard

#if PCE_CD_MEMORY == 2
/* Main RAM of the Arcade Card beyond what fits in place of the HuCard, see io/arcade.c */
	.global	_arcade_main, _arcade_main_end
	.set	HUCARD_SIZE, _g_tmprom_size - _g_tmprom
	.section .bss
	.balign	4
_arcade_main:
	.if HUCARD_SIZE < ARCADE_MAIN
	.space	ARCADE_MAIN - HUCARD_SIZE
	.endif
_arcade_main_end:
#endif
