#ifndef FXENG_JIT_H_
#define FXENG_JIT_H_

/* Bytes of translated code and number of 16 KiB block tables, one for each
 * (bank, logical page) that holds translated code. Running out of either
 * drops all translations. */
#if PCE_CD_MEMORY == 2 && !defined(JIT_CACHE_SIZE)
/* The Arcade Card leaves less room. */
#define JIT_CACHE_SIZE 0x27000
#endif
/* So its tables come in pieces of 2 KiB for 1 KiB of the guest, which exist only where
 * there is code. The oldest are used again, see free_table. */
#if PCE_CD_MEMORY == 2
#define JIT_SPARSE 1
#ifndef JIT_TABLES
#define JIT_TABLES 24
#endif
#ifndef JIT_CHUNKS
#define JIT_CHUNKS 72
#endif
/* When its cache is full, only the oldest 1 << JIT_PART bytes are dropped, see make_room. */
#ifndef JIT_PART
#define JIT_PART 14
#endif
#else
#define JIT_SPARSE 0
#endif
#ifndef JIT_CACHE_SIZE
#define JIT_CACHE_SIZE 0x30000
#endif
#ifndef JIT_TABLES
#define JIT_TABLES 16
#endif
/* Where the most used routines in rt.S start in the instruction cache, in bytes:
 * so that they end where _vdc_hot in vdc.S begins. That file is aligned too, so
 * code changes elsewhere do not make them evict each other. */
#ifndef RT_PAD
#define RT_PAD 548
#endif
/* A block is translated when it is reached this many times. */
#ifndef JIT_VISITS
#define JIT_VISITS 2
#endif

#ifdef __ASSEMBLER__
/* The sparse tables have one more level: r11 = pointers of the page -> those of the entries */
	.macro	JIT_CHUNK pc
#if JIT_SPARSE
	mov	\pc, r10
	shr	8, r10
	add	r10, r11
	ld.w	0[r11], r11
#endif
	.endm
#endif

#endif
