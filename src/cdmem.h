#ifndef FXENG_CDMEM_H
#define FXENG_CDMEM_H

/* 0 = HuCards only, 1 = Super CD-ROM2, 2 = that and the Arcade Card */
#ifndef PCE_CD_MEMORY
#define PCE_CD_MEMORY 0
#endif
/* BOOT_HUCARD is for tests: it starts the HuCard, with the CD RAM mapped but nothing else of CD games. */
#ifndef BOOT_HUCARD
#define BOOT_HUCARD 0
#endif
#define CD_GAMES (PCE_CD_MEMORY && !BOOT_HUCARD)
/* 1 if there is a HuCard in the build */
#ifndef HUCARD_GAMES
#define HUCARD_GAMES 1
#endif
/* Is this a CD game? Only a build for both has to look. */
#define CD_OR_HUCARD (CD_GAMES && HUCARD_GAMES)
#if !CD_OR_HUCARD
#define g_cd_mode CD_GAMES
#elif !defined(__ASSEMBLER__)
extern int g_cd_mode;
#endif
/* The disc holds two programs, see disc.S: 1 = the one that starts, for games without the Arcade Card,
 * 2 = the one for games with it, 0 = this is the only one. */
#ifndef DISC_PART
#define DISC_PART 0
#endif
/* The first one keeps the second at KEPT (in the Makefile), above its stack. A call to there starts it. */
#if PCE_CD_MEMORY < 0 || PCE_CD_MEMORY > 2
#error Invalid PCE_CD_MEMORY
#endif

/* KRAM in words: the disc is read by way of the scratch area, which has to start here,
 * and ADPCM playback has the end of the first page. */
#define ARCADE_SCRATCH 0x8000
#if PCE_CD_MEMORY == 2
#define DISC_SECTORS 16
#define ARCADE_SCRATCH_END (ARCADE_SCRATCH + DISC_SECTORS * 1024)
#define ARCADE_ADPCM 0x34000	/* 64 KiB of samples take 0x8000 words at the usual rates, 0xF000 at the worst */
/* The text of the menu is only needed before a game starts. */
#if defined(DEBUGGER) && DEBUGGER
#define ARCADE_TEXT 0
#else
#define ARCADE_TEXT 0x2000
#endif
/* Main RAM for the Arcade Card in bytes, what KRAM and 7up-B do not hold of 2 MiB */
#define ARCADE_MAIN (0x200000 - 0x80000 - (ARCADE_TEXT + 0x8000 - 0x4000 + ARCADE_ADPCM - ARCADE_SCRATCH_END) * 2 - 0x20000)
#else
#define DISC_SECTORS (PCE_CD_MEMORY ? 64 : 8)
#define ARCADE_ADPCM 0x20000
#endif

/* The hardware tests (src/hwtest) are on the boot disc behind the program, which the BIOS does not load. See "cd" in the Makefile. */
#define HWTEST_LBA 200
#define HWTEST_SECTORS 32
#define HWTEST_MAGIC 0x31545748

#if DISC_PART == 1 && !defined(__ASSEMBLER__)
extern u8 g_card;	/* what the menu said */
enum { CARD_ASK, CARD_NONE, CARD_USE };	/* CARD_ASK: use it if the game looks for it */
void card_start(int running);
#endif
#if PCE_CD_MEMORY == 2 && !defined(__ASSEMBLER__)
void arcade_init(void);
void arcade_reset(void);
/* Byte offsets into the Arcade Card's 21-bit address space */
u8 arcade_ram_read(u32 offset);
void arcade_ram_write(u32 offset, u8 value);
u8 arcade_r(u32 adr);
void arcade_w(u32 adr, u8 v);
void arcade_put(int port, const u8 *from, u32 n);
int arcade_block(u32 from, u32 to, u32 n, int kind);
#endif
#endif
