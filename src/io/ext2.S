	.section .text
	.align	4

	.global	_ext2_init
	.global	_ext2_reset
	.global	_ext2_io_r
	.global	_ext2_io_w

/* void ext2_init(void); */
_ext2_init:
	jmp	[lp]

/* void ext2_reset(void); */
_ext2_reset:
	jmp	[lp]

/* u8 ext2_io_r(u16 adr); */
_ext2_io_r:
	ori	0xFF, r0, r10
	jmp	[lp]

/* void ext2_io_w(u16 adr, u8 dat); */
_ext2_io_w:
	jmp	[lp]
