#ifndef FXENG_JIT_H_
#define FXENG_JIT_H_

/* Bytes of translated code and number of 16 KiB block tables, one for each
 * (bank, logical page) that holds translated code. Running out of either
 * drops all translations. */
#if PCE_CD_MEMORY == 2 && !defined(JIT_CACHE_SIZE)
/* The Arcade Card leaves less room. */
#define JIT_CACHE_SIZE 0x20000
#ifndef JIT_TABLES
#define JIT_TABLES 11	/* the oldest is used again, see reuse_table */
#endif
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

#endif
