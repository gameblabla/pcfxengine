/* Registers and constants of the assembly core, for core.S and jit/rt2.S */
#ifndef FXENG_REGS_H_
#define FXENG_REGS_H_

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

#define CPU_SPAN	32
#define CPU_FRAME_READY	36
#define CPU_FRAME_RESTART	37
#define CPU_VBLANK_LATCHED	38
/* Guest frame: 1365 master clocks x 263 lines / 3 */
#define FRAME_CYCLES	119665
#define CPU_FRAMES	40
#define CPU_RASTER	44
#ifndef DET
#define DET 0
#endif

/* The handler of the CD BIOS for the timer has nothing to do while its sound driver is off. Fray leaves the timer on
 * at 7 kHz while it loads a stage, and interrupts that did nothing took a third of the time. So those are over at once. */
#define QUIET_TIMER (CD_GAMES && !HUCARD_GAMES && !DET)
#define QUIET_CYCLES 40
/* Go to \not unless that is so. Clobbers \t and \u. */
	.macro	QUIET not, t, u
	ld.b	LOW_MPRVAL+7[r0], \t		/* the vectors are those of the BIOS */
	cmp	0, \t
	bne	\not
	ld.b	ZP_BASE+0xF5[r0], \u		/* bit 2: the game has a handler of its own */
	ld.h	ZP_BASE+0xE6[r0], \t		/* PSG_BUSY and PSG_MODE */
	andi	4, \u, r0
	bne	\not
	cmp	0, \t
	be	\not
	.endm

	/* r29 = PC */
	/* r28 = S */
	/* r27 = P */
	/* r26 = A */
	/* r25 = X */
	/* r24 = Y */
	/* r23 = param */
	/* r22 = adr */
	/* r21 = cycle shift (0 fast, 2 slow) */
	/* r20 = remaining slice budget, published on return */
	/* r5 = g_cpu */

#define ESTK_TMPADR	0
#define ESTK_TMPACC	4
#define ESTK_TSTNN	8

#define ESTK_BLKSRC	12
#define ESTK_BLKDST	16
#define ESTK_BLKLEN	20

#define ESTK_TSAVE_A	24

#define ERG_PC		r29
#define ERG_S		r28
#define ERG_P		r27
#define ERG_A		r26
#define ERG_X		r25
#define ERG_Y		r24
#define ERG_PARAM	r23
#define ERG_ADR		r22
#define ERG_SHIFT	r21
#define ERG_LEFT	r20
#define ERG_CPU		r5
/* Without the translator, for the fetch: start of the page of the last instruction, and what to add to a guest address
 * there to get the one in host memory. _mem_setmpr sets the first to NO_PAGE << 16. C code uses neither: r4 is the global
 * pointer, which only the BIOS of the PC-FX needs (bios/fsys.S). */
#define ERG_BASE	r2
#define ERG_DELTA	r4
#define NO_PAGE		0xFFFF

#endif
