	.global _g_tmprom, _g_tmprom_size
	.global _g_syscard, _g_syscard_size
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
	.incbin SYSCARD
	.if (. - _g_syscard) != 262144
	.error "Expected a 256 KiB System Card"
	.endif
#endif
#if BIOS_HLE
	/* Two banks for bios/bios.c to fill. RTS, in case of a call to anywhere else */
	.if (. - _g_syscard) == 0
	.fill	16384, 1, 0x60
	.endif
#endif
_g_syscard_size:
	.long . - _g_syscard
