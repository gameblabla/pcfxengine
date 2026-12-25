	.global _g_tmprom, _g_tmprom_size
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
