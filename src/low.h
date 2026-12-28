/* Fixed layout of the PC-FX RAM below the program, which nothing else uses
 * ($7E00 and up belongs to the BIOS, and libgamefx only uses $7C00 for directories). r0-relative loads and stores reach all
 * of it in one instruction. Shared by C and assembly. */
#ifndef FXENG_LOW_H_
#define FXENG_LOW_H_

#define LOW_BASE	0x1000	/* cleared by mem_init up to LOW_END */
#define LOW_END		0x1400

#define LOW_CPU		0x1000	/* struct CpuState */
/* Biased bank pointers: entry[page] + sign-extended guest address is the host
 * address, indexed by the signed page (-4..3). Entry 4 repeats page 4 for
 * indexing past $7FFF. The value 1 marks I/O or a write-protected bank. */
#define LOW_JRD		0x1060
#define LOW_JWR		0x10A0
#define LOW_JTAB	0x10C0	/* per page: block table - page base * 2, or 0 */
#define LOW_MPRMAP	0x10E0	/* g_mprmap */
#define LOW_MPRWRITE	0x1100	/* g_mpr_write */
#define LOW_MPRVAL	0x1120	/* g_mprmap_val */
#define LOW_SAT_WAIT	0x1128	/* the display has yet to take a late sprite table */
#define LOW_PAT_READY	0x1129	/* a new sprite pattern mask is ready for the next VBlank */
#define LOW_PAT_LIVE	0x112A	/* offset (0 or 64) in LOW_PATTERNS of the table on display */
#define LOW_IDLE_LAST	0x1130	/* last short backward branch taken */
#define LOW_KICK	0x1132	/* an IRQ arrived where the countdown was not live */
#define LOW_PAD_VALID	0x1133	/* pad already read this frame */
#define LOW_RUN		0x1134	/* inside cpu_run */
#define LOW_RP_LATE	0x1135	/* 1: the display is about to reach the first split, 2: so the guest was interrupted */
#define LOW_RP_TOP	0x1136	/* lines from the VBlank to that warning, less its RCR */
#define LOW_RP_SKEW	0x1138	/* cycles that raster interrupts are ahead of the guest frame */
#define LOW_IRQ_STEP	0x113C	/* 2: one more instruction before an interrupt, 1: it ran, or an SEI came too late,
				 * 3: a write to $1402 may have */
#define LOW_IDLED	0x113E	/* not 0 if the guest was in a wait loop in this frame, see cpu_frame_end */
#define LOW_VDC		0x1140	/* flags, register, increment, then 32 registers */
#define LOW_RP_LAG	0x118C	/* cycles that the guest took to accept the last raster interrupt */
#define LOW_VCE_ADR	0x1190
#define LOW_FRAME	0x1194	/* cycles in a frame of the guest, which chooses between 262 and 263 lines */
#define LOW_VCE_CR	0x1198	/* the guest's control register of the VCE */
#define LOW_BLANK_WAS	0x1199	/* CR changed with the end of the frame: 8 if the VBlank interrupt is on or off in
				 * spite of it. 1: it was turned on in this frame */
#define LOW_OLD_MASK	0x119A	/* $1402 before the write, if LOW_IRQ_STEP is 3 */
#define LOW_LINES	0x119C	/* lines in a frame of the guest */
#define LOW_PHASE	0x11A0	/* RASTER_PHASE of vdcline.c */
#define LOW_MARR_NEW	0x11A4	/* MARR after a write of its low byte only, see _vdc_marr_low */
#define LOW_VRAM_KIND	0x11A6	/* the last access of the interpreter to VRAM that keeps the VDC busy: 1 MARR, 2 VWR, 3 a read */
#define LOW_VRAM_REQ	0x11A8	/* and the countdown after it. cpu_event forgets it. */
#define LOW_VRAM_MAX	0x11AC	/* cycles that it may take, or -1 in access mode 3, see vram_done in vdcline.c */
#define LOW_DUE		0x11B0	/* not 0: raster_left ends with a transfer of the VDC, see due_next in vdcline.c */
#define LOW_HOLD	0x11B1	/* not 0: the guest can see when its frame ends by what the VDC does then, see hold in vdcline.c */
#define LOW_SYNC	0x11B2	/* not 0: the guest wants to know of sprites that touch, or are too many, see vdc_contact_read in vdcline.c */
#define LOW_WARN	0x11B3	/* what the warning puts in LOW_RP_LATE: 1, or 0 for none */
#define LOW_PAL_DIRTY	0x11B4	/* one bit per bank of 16 TETSU colors */
#define LOW_FETCH	0x11B8	/* 12 bytes: an instruction that is not all in one bank, see fetch_slow */
#define LOW_IDLE_NEG	0x1200	/* 64 branches known not to be wait loops */
/* Replay of raster effects, see io/vdcline.c */
#define LOW_RP_NEXT	0x1280	/* entry for the next 7up raster interrupt */
#define LOW_RP_LIVE	0x1284	/* first entry of the frame on display */
#define LOW_RP_SPARE	0x1288	/* the frame to show next, if READY */
#define LOW_RP_DISP	0x128C	/* display enables now in the 7up's CR */
#define LOW_RP_READY	0x128E
#define LOW_RP_STARTED	0x128F	/* the picture started since the last VBlank */
#define LOW_RP_BASE	0x1292	/* TETSU line of a raster interrupt, less RCR */
#define LOW_BACKDROP	0x1294	/* the border has its own color, see io/backdrop.c */
#define LOW_JIT_LATE	0x1290	/* cycles charged ahead by translated code */
#define LOW_JIT_VOID	0x1296	/* a byte that nobody reads, see rt_diffx */
#define LOW_SAT		0x1297	/* the guest asked for a copy of its sprite table, see show_sprites */
#define LOW_BIOS_LEFT	0x1298	/* countdown while C runs a BIOS call, see bios/trap.S */
#define LOW_PORTS	0x129C	/* pages with ports of the Arcade Card that translated code does not expect, see jit.c */
#define LOW_JIT_EMIT	0x12A0	/* state of the emitter, see jit.c */
#define LOW_JCODE	0x12D0	/* like LOW_JRD: code_map of a protected bank less page base / 8, or 0 */
#if DET
#define LOW_DET		0x1300	/* deterministic test mode state */
#else
#define LOW_PATTERNS	0x1300	/* two 64-byte masks, one bit per 64 words of guest VRAM */
#endif

/* The table of the interpreter, see cpu_tbl_base: in the same page of the DRAM (2 KiB) as the bank pointers above, as
 * going from one page to another takes 3 clocks */
#define LOW_OPS		0x1400	/* 256 words */
#define LOW_PAL_GRB	0x1800	/* 512 colors as seen by the guest */
#define LOW_PAL_YUV	0x1C00	/* 512 halfwords for the next physical VBlank */

/* Bank F8 sits at its usual logical address, so a guest address in
 * $2000-$3FFF is also its host address. */
#define LOW_CPURAM	0x2000

#define LOW_JIT_IDX	0x4000	/* (bank, page) -> block table number */
#define LOW_JIT_IDX_SIZE 0x800
/* Tables of the translator, reached without loading an address first */
#define LOW_JIT_CLASS	0x4800	/* 256 bytes */
#define LOW_JIT_INFO	0x4900	/* 256 * 8 bytes */
#define LOW_JIT_INS	0x5100	/* (MAXINS + 1) * 16 bytes */
#define LOW_JIT_FAR	0x5400	/* 32 * 32 bytes, see depends_far */
#define LOW_JIT_FAR_SIZE 0x400
#define LOW_JIT_CHUNKS	0x5800	/* Arcade build: 3 bytes for each chunk, see jit.c */
#define LOW_JIT_CHUNKS_SIZE 0x300
#define LOW_JIT_MARKS	0x5B00	/* CD builds: 4 KiB, see mark_of */

#define LOW_ENCODE	0x6B00	/* CD builds: 49 * 32 bytes, see io/adpcm.h */
#define LOW_AC_PAGES	0x7120	/* Arcade build: 256 pointers, see io/arcade.c */
#define LOW_OLD_LINKS	0x7520	/* JIT_LINKS pointers, up to 384, see jit.c */
#define LOW_JIT_TWICE	0x7B20	/* CD builds: 33 words, see marked_twice in jit.c */
#define LOW_CHAIN	0x7BA4	/* Super CD build: number of the chain of blocks in work RAM, see _rt_work */
#define LOW_CHAINED	0x7BA8	/* not 0 on the way from one of them to the next */
#define LOW_AC_HALF	0x7BB0	/* Arcade build: 4 words, see io/arcade.c */

/* What the menu set, for both programs of the disc, and after a return to the menu. The startup code clears
 * what is below. It also copies something to $7C00-$7DFF if the first halfword there is 0. */
#define LOW_KEEP	0x7C00	/* so this one is not */
#define LOW_CD_1X	0x7C02	/* 1: sectors arrive as on a PC Engine, see io/cdrom.c */
#define LOW_SAVE_TO	0x7C03	/* see save.h */
#define LOW_AGAIN	0x7C04	/* AGAIN if a program started over to show the menu */
#define AGAIN		0x4D454E55
/* What stop.S and stop.c keep */
#define LOW_STOP	0x7C10	/* kind, r1-r31, ECR, EIPC, EIPSW, FEPC, FEPSW, PSW */
#define LOW_STOP_ASK	0x7CA8	/* show the program that the next VBlank interrupts */
#define LOW_STOP_COMMANDS 0x7CB0	/* 8 * 8 bytes */
#define LOW_NMI		0x7CF0	/* how many there were, the address of the last one, and room for r1, see stop_nmi */
#define LOW_STOP_STACK	0x7B00	/* its stack goes down from here, over LOW_OLD_LINKS */

/* From this period on, translated blocks do not run past its end, see rt_bail. After a start they never do so the
 * first time. timer_enabled is 3 then, else 1. */
#ifndef TIMER_EXACT
#define TIMER_EXACT 2048
#endif

/* A write that starts the timer takes effect this many cycles later. */
#define TIMER_START 2
/* An access sees the request of the timer if it ends this many cycles after the
 * counter ran out. One cycle earlier the CPU takes the interrupt all the same. */
#define TIMER_LATE 1

/* The timer of the PC-FX, which gives that warning */
#define TIMER_CONTROL	0xF00
#define TIMER_PERIOD	0xF80

/* Lines between the warning in LOW_RP_LATE and the split */
#ifndef RASTER_LEAD
#define RASTER_LEAD 32
#endif
/* A late frame of the guest does not start within so many lines before the split, but after it. Its VBlank handler would
 * change VRAM while the display gets there: Valis needs more than 60 lines to start a frame and draw its status bar
 * at another place. Sapphire is late more often and only moves the background, so it does not wait as much. */
#ifndef LATE_START
#if PCE_CD_MEMORY == 1
#define LATE_START (RASTER_LEAD + 64)
#else
#define LATE_START (RASTER_LEAD + 16)
#endif
#endif
/* Lines that a raster interrupt may be kept waiting and still counts as on time */
#define RASTER_LAG 8

/* As RASTER_LEAD if the split is near the top of the picture */
#ifndef RASTER_LEAD_TOP
#define RASTER_LEAD_TOP 16
#endif

#ifndef __ASSEMBLER__
#define LOW8(a) (*(volatile u8*)(a))
#define LOW32(a) (*(volatile u32*)(a))
#endif

#endif
