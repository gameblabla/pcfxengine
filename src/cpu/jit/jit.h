#ifndef FXENG_JIT_H_
#define FXENG_JIT_H_

/* Bytes of translated code and number of 16 KiB block tables, one for each
 * (bank, logical page) that holds translated code. Running out of either
 * drops all translations. */
#if PCE_CD_MEMORY == 2 && !defined(JIT_CACHE_SIZE)
/* The Arcade Card probe leaves little room. */
#define JIT_CACHE_SIZE 0x10000
#define JIT_TABLES 4
#endif
#ifndef JIT_CACHE_SIZE
#define JIT_CACHE_SIZE 0x30000
#endif
#ifndef JIT_TABLES
#define JIT_TABLES 16
#endif
/* A block is translated when it is reached this many times. */
/* Where the routines in rt.S start in the instruction cache, in bytes. vdc.S is
 * aligned too, so that code changes elsewhere do not make them evict each other.
 * Changes speed by about a percent, 640 was the best of all multiples of 128. */
#ifndef RT_PAD
#define RT_PAD 640
#endif
#ifndef JIT_VISITS
#define JIT_VISITS 2
#endif

#endif
