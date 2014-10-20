	.section .text
	.align	4

	.global	_ext1_init
	.global	_ext1_reset
	.global	_ext1_io_r
	.global	_ext1_io_w

/* void ext1_init(void); */
_ext1_init:
	jmp	[lp]

/* void ext1_reset(void); */
_ext1_reset:
	jmp	[lp]

/* u8 ext1_io_r(u16 adr); */
_ext1_io_r:
	ori	0xFF, r0, r10
	jmp	[lp]

/* void ext1_io_w(u16 adr, u8 dat); */
_ext1_io_w:
	jmp	[lp]
