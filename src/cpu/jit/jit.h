#ifndef FXENG_JIT_H_
#define FXENG_JIT_H_

#include "cdmem.h"

/* Bytes of translated code and number of 16 KiB block tables, one for each
 * (bank, logical page) that holds translated code. Running out of either
 * drops all translations. */
#ifndef JIT_CACHE_SIZE
#if PCE_CD_MEMORY == 2	/* The Arcade Card leaves less room. */
#define JIT_CACHE_SIZE 0x40000
#elif PCE_CD_MEMORY && !CD_OR_HUCARD	/* what HuCards leave to CD games */
#define JIT_CACHE_SIZE 0x80000
#else
#define JIT_CACHE_SIZE 0x30000
#endif
#endif
/* So its tables come in pieces of 512 bytes for 256 of the guest, which exist only where
 * there is code. The oldest are used again, see free_table. */
#if PCE_CD_MEMORY == 2
#define JIT_SPARSE 1
#define JIT_CHUNK_BITS 8
#define JIT_SPARSE_SHIFT (13 - JIT_CHUNK_BITS + 2)
#ifndef JIT_TABLES
#define JIT_TABLES 24
#endif
#ifndef JIT_CHUNKS
#if HWTESTS && PCE_CD_MEMORY == 2
#define JIT_CHUNKS 212	/* the stop screen needs room too */
#else
#define JIT_CHUNKS 220
#endif
#endif
/* Jumps from a block to an older one, see unlink_old */
#ifndef JIT_LINKS
#define JIT_LINKS 384
#endif
/* When its cache is full, only the oldest 1 << JIT_PART bytes are dropped, see make_room. */
#ifndef JIT_PART
#define JIT_PART 14
#endif
#else
#define JIT_SPARSE 0
#endif
#ifndef JIT_TABLES
#if PCE_CD_MEMORY && !CD_OR_HUCARD
#define JIT_TABLES 24
#else
#define JIT_TABLES 16
#endif
#endif
/* Blocks start at multiples of 1 << JIT_SHIFT bytes, since their tables have 15 bits for that. */
#if JIT_CACHE_SIZE > 0x80000
#error JIT_CACHE_SIZE is too large
#elif JIT_CACHE_SIZE > 0x40000
#define JIT_SHIFT 4
#else
#define JIT_SHIFT 3
#endif
/* Where the most used routines in rt.S start in the instruction cache, in bytes:
 * so that they end where _vdc_hot in vdc.S begins. That file is aligned too, so
 * code changes elsewhere do not make them evict each other. */
#ifndef RT_PAD
#define RT_PAD 552
#endif
/* Where the routines in rt2.S start: behind _vdc_hot and before those above */
#ifndef RT2_PAD
#define RT2_PAD 256
#endif
/* Blocks in work RAM compare their code only once in a row, see _rt_work. The Arcade build stays
 * as it is: Sapphire hardly has such loops. */
#define WORK_CHAIN (PCE_CD_MEMORY == 1)
/* Loops of Fray in C, see loops.c */
#ifndef FRAY_LOOPS
#define FRAY_LOOPS (PCE_CD_MEMORY == 1)
#endif
#define WORK_BAIL (WORK_CHAIN && !DET && !NO_FAST_EVENT)
/* A block is translated when it is reached this many times. */
#ifndef JIT_VISITS
#define JIT_VISITS 2
#endif

#ifdef __ASSEMBLER__
/* The sparse tables have one more level: r11 = pointers of the page -> those of the entries */
	.macro	JIT_CHUNK pc
#if JIT_SPARSE
	mov	\pc, r10
	shr	JIT_CHUNK_BITS, r10
	shl	2, r10
	add	r10, r11
	ld.w	0[r11], r11
#endif
	.endm

/* Add the flags to the P in \p. */
	.macro	JIT_FOLD_TO p
	or	r22, \p
	andi	0x80, r21, r10
	shr	1, r10
	or	r10, \p
	andi	0xFF, r23, r0
	setf	z, r10
	shl	1, r10
	or	r10, \p
	andi	0x8080, r23, r10
	setf	nz, r10
	shl	7, r10
	or	r10, \p
	.endm
#endif

#endif
