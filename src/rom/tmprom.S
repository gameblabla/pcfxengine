	.global	_g_tmprom
	.global	_g_tmprom_size

//#define ROMFILE "src/rom/TP01001.hes"
//#define ROMFILE "src/rom/robokid.pce"
//#define ROMFILE "src/rom/shanghai.pce"
//#define ROMFILE "src/rom/6in1.pce"
//#define ROMFILE "src/rom/flame.pce"
#define ROMFILE "src/rom/solblade.pce"

_g_tmprom:
	.incbin	ROMFILE

_g_tmprom_size:
	.long	. - _g_tmprom
