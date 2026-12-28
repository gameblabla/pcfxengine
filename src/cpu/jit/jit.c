/* HuC6280 to V810 translator.
 *
 * A block starts at a guest address that was reached often enough and runs
 * to the next jump, backward branch or instruction left to the interpreter.
 * Forward branches leave through side exits, or are patched back in when
 * their target lies inside the block. The runtime is in rt.S, which also
 * documents the registers.
 *
 * Timing is exact. The first instructions of a block subtract its longest
 * path from the countdown and leave to the interpreter if an event would fall
 * inside. Side exits refund what they did not run. So interrupts and timer
 * expiry hit the same guest instruction in both cores.
 *
 * Translated code is specialized for the pages that hold I/O (io_pages) and
 * for work RAM in page 1, plus page 0 if that is not I/O. It only runs in fast
 * mode with that layout. Otherwise the page tables are hidden from the lookup
 * (jit_update). If the guest settles on another layout, jit_poll starts over
 * with that one.
 *
 * CD builds also translate code in work RAM. Stores there are
 * not checked, so each of these blocks compares its code first (rt_same, rt_work).
 */
#include "top.h"
#include "low.h"
#include "io/vdc.h"
#include "jit.h"
#include "cdmem.h"

#define JRD ((u32*)LOW_JRD)
#define JWR ((u32*)LOW_JWR)
#define JTAB ((u32*)LOW_JTAB)
#define JCODE ((u32*)LOW_JCODE)
#define JIDX ((u8*)LOW_JIT_IDX)

extern s32 cpu_tbl_base[256];
extern u8 *g_hw_write[256];

extern u16 jit_cache[]; /* in rt.S */
#define UNIT (1 << (JIT_SHIFT - 1))	/* of block addresses, in halfwords */
#define BLOCK(e) (jit_cache + (e) * UNIT)

/* Entries: > 0 block at BLOCK(n), 0 not seen, -9 - n seen n times, -8
 * translate when reached in any way, -9 leave to the interpreter. */
#if JIT_SPARSE
#define CHUNK (1 << JIT_CHUNK_BITS)
#define PARTS (0x2000 / CHUNK)	/* of a table */
static s16 chunks[JIT_CHUNKS][CHUNK] __attribute__((aligned(4)));
s16 jit_no_chunk[CHUNK] __attribute__((aligned(4)));	/* always 0, where there is no code */
#define chunk_of ((u8*)LOW_JIT_CHUNKS)	/* number of its table, + 1, or 0 */
u32 jit_sparse[JIT_TABLES][PARTS];	/* where the entries of each chunk of the guest would start if they began at address 0 */
#define SPARSE jit_sparse
#define TABLE_BASE(t, page) ((u32)SPARSE[t] - (page) * PARTS * 4)
/* tab: as in JTAB */
static inline s16 *entry_at(u32 tab, u16 pc) { return (s16*)(((u32*)tab)[pc >> JIT_CHUNK_BITS] + pc * 2); }
#define NO_CHUNK(e) ((u32)(e) - (u32)jit_no_chunk < sizeof(jit_no_chunk))
#else
s16 jit_tables[JIT_TABLES][0x2000] __attribute__((aligned(4)));
#define TABLE_BASE(t, page) ((u32)jit_tables[t] - (page) * 0x4000)
static inline s16 *entry_at(u32 tab, u16 pc) { return (s16*)(tab + pc * 2); }
#define NO_CHUNK(e) 0
#endif
static u16 table_key[JIT_TABLES]; /* bank * 8 + page */
static int tables_used;
u16 *cache_pos;	/* rt.S reads it too */
#if JIT_SPARSE
static u32 cache_free;	/* the room for new blocks ends here, see make_room */
/* Each block has a word before it: the place of its entry in chunks, and how many halfwords it is to the
 * next of these words, from bit 17 on. 0 after the last one. */
static u32 *cache_oldest;
#define chunk_blocks ((u16*)(LOW_JIT_CHUNKS + JIT_CHUNKS))	/* entries of blocks in each */
_Static_assert(!(JIT_CHUNKS & 3) && JIT_CHUNKS * 3 <= LOW_JIT_CHUNKS_SIZE, "no room for chunk_blocks");
#define NEXT_ROOM 4	/* halfwords, as blocks start at multiples of 8 bytes. The word is in the last two. */
#define CACHE_START (jit_cache + JIT_PAD / 2 + NEXT_ROOM)
static int cache_wrapped;
extern int old_link_count;
#else
#define NEXT_ROOM 0
#define CACHE_START (jit_cache + JIT_PAD / 2)
#define cache_free ((u32)jit_cache + JIT_CACHE_SIZE)
#define cache_wrapped 0
#endif
static int cache_old;	/* the instruction cache may hold code from before a flush */
#ifndef JIT_PAD
#define JIT_PAD (PCE_CD_MEMORY ? 0 : 128)	/* bytes, a multiple of 8. Benchmarks vary it, since it decides what shares cache lines. */
#endif
u32 jit_generation; /* counts flushes and invalidations */
static s32 budget;
static int line_handlers;	/* found since the last flush, see lines_at */
static u32 budget_frame;

/* May flags that nobody reads be wrong, and the stack below its pointer? The
 * test mode compares them. */
#ifndef DET_LOOSE
#define DET_LOOSE 0
#endif
#ifndef JIT_EXIT_FLAGS
#define JIT_EXIT_FLAGS (!DET || DET_LOOSE)
#endif

#ifndef JIT_BLOCKS_PER_FRAME
#if PCE_CD_MEMORY == 1	/* The frame is lost anyway if there is so much new code. Interpreting the rest of it takes even longer. */
#define JIT_BLOCKS_PER_FRAME 250
#else
#define JIT_BLOCKS_PER_FRAME 60
#endif
#endif

#if PCE_CD_MEMORY
/* One bit per byte of CD RAM that was translated. mem_w8 reads it too. */
#define RAM_FIRST 0x68
#define RAM_BANKS 32
u8 code_map[RAM_BANKS][0x400] __attribute__((aligned(4)));	/* rt.S loads words */
#if WORK_CHAIN
/* The same for work RAM: compared by a block, and stored to by one that is chained, see chain */
static u8 work_map[0x400] __attribute__((aligned(4))), work_stores[0x400] __attribute__((aligned(4)));
#endif
/* Bytes that the guest changed once and more often after they had been
 * translated. The latter are operands of self-modifying code: blocks read
 * them when they run, or leave the instruction to the interpreter. Otherwise
 * each store would drop the bank. Few bytes need this: a hash table of
 * address * 2 + 2, + 1 if changed again */
#define MARKS 1024
#define marks ((u32*)LOW_JIT_MARKS)
static int marks_used;
/* Most code has none that count, so look here first: one bit per 256 bytes of a bank, the last one is work RAM. */
#define marked_twice ((u32*)LOW_JIT_TWICE)

/* After a load or if there are many. Otherwise they outlast a flush, or the guest
 * would have to change each byte twice again, and that drops its bank. */
static void clear_marks(void)
{
  fill32(marks, 0, MARKS * 4);
  marks_used = 0;
  fill32(marked_twice, 0, (RAM_BANKS + 1) * 4);
}

static u32 *mark_of(int bank, int ofs)
{
  u32 key = ((bank - RAM_FIRST) << 13 | ofs) * 2 + 2, i = (ofs ^ bank << 5) % MARKS;
  while(marks[i] && (marks[i] & ~1) != key) i = (i + 1) % MARKS;
  return &marks[i];
}

static void set_mark(int bank, int ofs)
{
  u32 *mark = mark_of(bank, ofs);
  if(*mark) {
    *mark |= 1;
    marked_twice[bank == 0xF8 ? RAM_BANKS : bank - RAM_FIRST] |= 1u << (ofs >> 8);
  }
  else if(marks_used < MARKS * 3 / 4) {
    *mark = ((bank - RAM_FIRST) << 13 | ofs) * 2 + 2;
    ++marks_used;
  }
}
#define IS_RAM(bank) ((u32)((bank) - RAM_FIRST) < RAM_BANKS && g_hw_write[bank] == g_hwmap[bank])
#else
#define IS_RAM(bank) 0
#endif
u8 bank_protected[256];
#define WORK_CODE (PCE_CD_MEMORY != 0)	/* see jit_changed */
#ifndef NO_WORK
#define NO_WORK 0	/* for tests: leave it to the interpreter */
#endif

#if PCE_CD_MEMORY
/* Blocks that depend on code elsewhere in CD RAM, in units of 32 bytes: their PC, then the bank from bit 16 and the unit
 * from bit 21 on. Some may be gone. If there are too many, there is only a bit for each unit that tells of such blocks, and a
 * change drops the bank, see drop_blocks. */
#define FAR_MAP ((u8*)LOW_JIT_FAR)
#ifndef FAR_NOTES
#if PCE_CD_MEMORY == 2
#define FAR_NOTES 1024
#else	/* A fight of Asuka 120% has more than 1000. */
#define FAR_NOTES 4096
#endif
#endif
static u32 far_notes[FAR_NOTES];
static int far_count, far_first;	/* first of the current block */
static void make_far_room(void);
static void depends_far(int bank, int from, int to)
{
  extern u16 far_block;
  for(int i = from >> 5; i <= to >> 5 && i < 0x100; ++i) {
    u32 note = far_block | (bank - RAM_FIRST) << 16 | i << 21;
    int k = far_first;
    while(k < far_count && far_notes[k] != note) ++k;
    if(k < far_count) continue;
    if(far_count == FAR_NOTES) make_far_room();
    far_notes[far_count++] = note;
  }
}
#endif

/* Banks whose code was replaced as a whole, with their tables and what the code was. Valis loads its game over program
 * over a stage, and then the same stage again. As soon as a bank runs with the same code as before, its blocks are used again. */
#ifndef PARKS
#define PARKS (PCE_CD_MEMORY == 1 && !CD_OR_HUCARD ? 8 : 0)
#endif
#if PARKS
static struct {
  u8 code[0x2000], map[0x400], far[32];
  u8 table[8];	/* as in JIDX */
  int bank;	/* or 0 */
  u32 age;
} parks[PARKS];
static u32 park_age;
static int stale;	/* A load found the cache half full: start over with the first new code, unless it was parked */
static u32 load_frame;	/* of the last read from the disc */
static u32 unpark_frame[RAM_BANKS];
#ifndef PARK_FRAMES
#define PARK_FRAMES 60	/* after a read from the disc */
#endif
#ifndef PARK_AGAIN
#define PARK_AGAIN 60	/* after the bank came back */
#endif
static void park(int bank);
static int unpark(int bank);
static int new_table(void);
#endif

/* All of it. Changed code on a console was still the old code in 130 of 429 cases when only its own entries were cleared, and in
 * 3 with all entries (C01 and C02 of the hardware tests). It takes 309 clocks, and 43 for one entry. */
static void clear_icache(void)
{
  __asm__ volatile("ldsr %0, chcw" : : "r"(0x8003));
}

/* An entry of the tables has no block any more. */
static inline void forgotten(s16 *e)
{
#if JIT_SPARSE
  --chunk_blocks[((u32)e - (u32)chunks) / sizeof(chunks[0])];
#endif
}

/* The block at this entry must not run any more: make it an exit to the same address, for those that jump there. */
static void drop_block(s16 *entry, u16 pc);

/* ---- memory map ---- */

static void update_page(int page)
{
  int bank = g_mprmap_val[page], sp = page < 4 ? page : page - 8;
  u32 host = (u32)g_mprmap[page];
  if(bank_protected[bank]) g_mpr_write[page] = NULL;
  u32 wr = (u32)g_mpr_write[page];
  u32 base = sp * 0x2000;
  JRD[sp] = host ? host - base : 1;
  JWR[sp] = wr ? wr - base : 1;
#if PCE_CD_MEMORY
  u32 map = bank_protected[bank] ? (u32)code_map[bank - RAM_FIRST] - sp * 0x400 : 0;
  JCODE[sp] = map;
  if(page == 4) JCODE[4] = map ? map - 0x2000 : 0;
#endif
  if(page == 4) {
    JRD[4] = host ? host - 0x8000 : 1;
    JWR[4] = wr ? wr - 0x8000 : 1;
  }
}

/* Nearly all cards leave the bank with the vectors in page 7. While that is
 * so, other banks link to it directly. -1 = not known, -2 = it changes. */
static int fixed_bank = -1;

static u8 mode_ok;
static u8 io_pages = 1;	/* one bit per page, as assumed by translated code */

#if PCE_CD_MEMORY == 2
static u8 port_pages;	/* one bit per page in which translated code expects the Arcade Card's ports, see ports */
#define IS_PORT(bank) (((bank) & 0xFC) == 0x40)
#endif

/* The I/O pages now, or -1 if translated code cannot run at all. */
static int layout(void)
{
  if(!g_cpu.speed || g_mprmap_val[1] != 0xF8) return -1;
  if(g_mprmap_val[0] != 0xFF && g_mprmap_val[0] != 0xF8) return -1;
  int io = 0;
  for(int i = 0; i < 8; ++i) io |= (g_mprmap_val[i] == 0xFF) << i;
  return io;
}

/* The pages that hold ports although most code takes it for granted that they do not. Sapphire maps
 * them now and then, for a long transfer. Until it is done, only the tables without such code are used. */
#if PCE_CD_MEMORY == 2
#define PORTS (*(volatile u8*)LOW_PORTS)	/* rt.S reads it too */
static u8 assumes[JIT_TABLES], block_assumes;	/* pages that loads in this table or block take for memory */
static u8 wary[JIT_TABLES], block_wary;	/* pages where they check, see jit_blocked */
static void find_ports(void)
{
  int n = 0;
  for(int i = 2; i < 8; ++i) n |= IS_PORT(g_mprmap_val[i]) << i;
  PORTS = n & ~port_pages;
}
#else
#define PORTS 0
#endif

static void update_table(int i)
{
  int bank = g_mprmap_val[i], n = JIDX[bank*8 + i];
  if(!mode_ok || (bank >= 0xF7 && !(WORK_CODE && !NO_WORK && i == 1))) JTAB[i] = 0;	/* page 1 is F8 then */
#if PCE_CD_MEMORY == 2
  else if(n && assumes[n - 1] & PORTS) JTAB[i] = 0;
#endif
  else JTAB[i] = n ? TABLE_BASE(n - 1, i) : 2;
}

/* Point the lookup at the tables of the mapped banks, if code may run. */
static void update_tables(void)
{
  mode_ok = layout() == io_pages;
#if PCE_CD_MEMORY == 2
  find_ports();
  /* Others jump straight to code in page 7. */
  int n = JIDX[g_mprmap_val[7]*8 + 7];
  if(n && assumes[n - 1] & PORTS) mode_ok = 0;
#endif
  for(int i = 0; i < 8; ++i) update_table(i);
}

static void jit_flush(void);
#if !DET
u8 jit_retry;	/* VRAM access mode 3 was turned on or off */
/* See before_close */
static struct Close {
  u16 pc, asked;	/* the access that waits, the one before it */
  u8 bank;
  u16 runs;
} closes[128 + 4] __attribute__((aligned(4)));
#endif

/* Calls that write to a VDC register that was not known when they were translated, and the cycles charged for what comes
 * after them, see vdc_late. vdc_line_write asks jit_late_at. */
#if !DET
#define LATE_RECENT (PCE_CD_MEMORY == 1 ? 256 : 64)
static struct LateSite { u32 at; s32 late; } late_recent[LATE_RECENT];
static int late_known;
/* There are several hundred, so many share an entry of late_recent. This has all that are not 0, in the order of the
 * cache, for a binary search: halfwords from its start << 8 | cycles. Sapphire hung in stage 2 without: a write to RCR that was in time
 * looked 39 cycles later than it was. */
#define LATE_SITES (JIT_CACHE_SIZE > 0x40000 ? 1024 : 512)
static u32 late_sites[LATE_SITES];
static u32 late_in, late_out;	/* newest + 1 and oldest, both count on */
static u32 late_done;		/* late_in without the block that is being translated */
#define LATE_SITE(i) late_sites[(i) % LATE_SITES]
#define LATE_OFFSET(at) (((u32)(at) - (u32)jit_cache) >> 1)

s32 jit_late_at(u32 from)
{
  struct LateSite *s = &late_recent[(from >> 1) & (LATE_RECENT - 1)];
  if(s->at == from) return s->late;
  if(from - (u32)jit_cache >= JIT_CACHE_SIZE) return 0;	/* the interpreter */
  u32 lo = late_out, hi = late_in, late = 0;
  if(lo != hi) {
    /* The cache is a ring: count from the oldest */
    const u32 first = LATE_SITE(lo) >> 8;
    u32 at = LATE_OFFSET(from);
    if(at < first) at += JIT_CACHE_SIZE / 2;
    while(lo != hi) {
      u32 mid = lo + (hi - lo) / 2, e = LATE_SITE(mid), a = e >> 8;
      if(a < first) a += JIT_CACHE_SIZE / 2;
      if(a == at) {
        late = e & 0xFF;
        break;
      }
      if(a < at) lo = mid + 1;
      else hi = mid;
    }
  }
  s->at = from;
  s->late = late;
  return late;
}

#if JIT_SPARSE
/* This part of the cache is about to be used again. */
static void late_drop(u32 from, u32 to)
{
  from = LATE_OFFSET(from);
  to = LATE_OFFSET(to);
  while(late_out != late_in && LATE_SITE(late_out) >> 8 >= from && LATE_SITE(late_out) >> 8 < to) ++late_out;
}
#endif
#endif

/* Forget all entries of table t, which belongs to this page. */
static void clear_table(int t, int page)
{
#if JIT_SPARSE
  assumes[t] = 0;
  for(int i = 0; i < JIT_CHUNKS; ++i) if(chunk_of[i] == t + 1) chunk_of[i] = 0;
  for(int i = 0; i < PARTS; ++i) SPARSE[t][i] = (u32)jit_no_chunk - (page * PARTS + i) * CHUNK * 2;
#else
  fill32(jit_tables[t], 0, 0x4000);
#endif
}

/* After an MPR or the CPU speed changed (page < 0). */
void jit_update(int page)
{
  if(page == 7 && fixed_bank >= 0 && g_mprmap_val[7] != fixed_bank) {
    fixed_bank = -2;
    jit_flush();
  }
  if(page >= 0) update_page(page);
  if(page >= 2 && mode_ok && (g_mprmap_val[page] == 0xFF) == (io_pages >> page & 1)
#if PCE_CD_MEMORY == 2
     && !PORTS && !IS_PORT(g_mprmap_val[page])
#endif
    ) update_table(page);
  else update_tables();
}

static void jit_flush(void)
{
  fill32((void*)LOW_JIT_IDX, 0, LOW_JIT_IDX_SIZE);
  tables_used = 0;
#if JIT_SPARSE
  fill32(chunk_of, 0, JIT_CHUNKS);
#endif
  line_handlers = 0;
#if !DET
  fill32(late_recent, 0, sizeof(late_recent));
  late_in = late_out = late_done = 0;
#endif
#if WORK_CHAIN
  fill32(work_map, 0, sizeof(work_map));
  fill32(work_stores, 0, sizeof(work_stores));
#endif
  cache_pos = CACHE_START;
#if JIT_SPARSE
  cache_free = (u32)jit_cache + JIT_CACHE_SIZE;
  cache_wrapped = 0;
  old_link_count = 0;
#endif
  cache_old = 1;
#if PARKS
  for(int i = 0; i < PARKS; ++i) parks[i].bank = 0;
  stale = 0;
#endif
  ++jit_generation;
  for(int b = 0; b < 256; ++b) if(bank_protected[b]) {
    bank_protected[b] = 0;
    for(int i = 0; i < 8; ++i) if(g_mprmap_val[i] == b) {
      g_mpr_write[i] = g_hw_write[b];
      update_page(i);
    }
  }
#if PCE_CD_MEMORY
  fill32(code_map, 0, sizeof(code_map));
  fill32(FAR_MAP, 0, LOW_JIT_FAR_SIZE);
  far_count = far_first = 0;
  if(marks_used > MARKS / 2) clear_marks();
#endif
  update_tables();
}

static void init_tables(void);

void jit_init(void)
{
  init_tables();
  jit_flush();
}

/* Set when the guest read from the disc. */
u8 jit_loaded;

/* Called between runs of the core, about twice per frame. Interrupt handlers
 * may map I/O for a moment, so wait until a new layout has lasted. */
void jit_poll(void)
{
  static int last;
  static int seen;
#if !DET
  if(jit_retry) {	/* see before_close */
    jit_retry = 0;
    fill32(closes, 0, sizeof(closes));
    jit_flush();
  }
#endif
#if JIT_SPARSE
  /* The ring drops what is stale on its own. Sapphire reads from the disc often, and goes on with much of the same code. */
  if(jit_loaded) {
    jit_loaded = 0;
    if(marks_used > MARKS / 2) clear_marks();
  }
#else
  /* A full cache starts over, and everything has to be translated once more. Do it
   * after a load, when much of it is stale and the picture stands still anyway, so that
   * it does not happen later in the game. */
  if(jit_loaded) {
    jit_loaded = 0;
#if PARKS
    load_frame = g_cpu.frames;
#endif
    u32 used = (u32)cache_pos - (u32)jit_cache;
    if(used > JIT_CACHE_SIZE / 2) {
#if PCE_CD_MEMORY
      clear_marks();
#endif
#if PARKS
      /* It may be the same code as before, see parks. */
      stale = 1;
      if(used > JIT_CACHE_SIZE / 4 * 3)
#endif
      jit_flush();
    }
  }
#endif
#if PCE_CD_MEMORY == 2
  static int port_polls;
  int more = PORTS;
  if(!more) port_polls = 0;
  else if(++port_polls >= 8) {
    port_polls = 0;
    port_pages |= more;
    jit_flush();
  }
#endif
  int now = layout();
  if(now < 0 || now == io_pages || now != last) seen = 0;
  last = now;
  if(now < 0 || now == io_pages || ++seen < 8) return;
  io_pages = now;
  jit_flush();
}

void jit_reset(void)
{
#if PCE_CD_MEMORY == 2
  clear_marks();
#endif
  io_pages = 1;
  fixed_bank = -1;
#if PCE_CD_MEMORY == 2
  port_pages = 0;
#endif
  jit_flush();
  for(int i = 0; i < 8; ++i) update_page(i);
  update_tables();
}

#if PCE_CD_MEMORY
static int drop_blocks(int bank, int ofs);
#endif

#if PARKS
static int parked(int t)
{
  for(int i = 0; i < PARKS; ++i) if(parks[i].bank)
    for(int k = 0; k < 8; ++k) if(parks[i].table[k] == t + 1) return 1;
  return 0;
}

static int oldest_park(void)
{
  int o = 0;
  for(int i = 1; i < PARKS; ++i) if(!parks[i].bank || (parks[o].bank && (s32)(parks[i].age - parks[o].age) < 0)) o = i;
  return o;
}

static int new_table(void)
{
  if(tables_used < JIT_TABLES) return tables_used++;
  for(;;) {
    for(int t = 0; t < JIT_TABLES; ++t) if(JIDX[table_key[t]] != t + 1 && !parked(t)) return t;
    int o = 0;
    for(int i = 0; i < PARKS; ++i) if(parks[i].bank && (!parks[o].bank || (s32)(parks[i].age - parks[o].age) < 0)) o = i;
    if(!parks[o].bank) break;
    parks[o].bank = 0;
  }
  jit_flush();
  return tables_used++;
}

static void protect(int bank, int on)
{
  bank_protected[bank] = on;
  for(int i = 0; i < 8; ++i) if(g_mprmap_val[i] == bank) {
    if(!on) g_mpr_write[i] = g_hw_write[bank];
    update_page(i);
  }
}

/* Take the blocks of a bank out of use, before its code changes. No lookup or link outside the bank leads there. */
static void park(int bank)
{
  int b = bank - RAM_FIRST, o = oldest_park();
  u32 *map = (u32*)code_map[b], *far = (u32*)(FAR_MAP + b * 32);
  const u32 *code = (u32*)g_hwmap[bank];
  for(int i = 0; i < 0x800; ++i) ((u32*)parks[o].code)[i] = code[i];
  for(int i = 0; i < 0x100; ++i) ((u32*)parks[o].map)[i] = map[i];
  for(int i = 0; i < 8; ++i) ((u32*)parks[o].far)[i] = far[i];
  /* The notes may be gone when it comes back, so the bits have to do. */
  for(int i = 0; i < far_count; ++i) if((far_notes[i] >> 16 & 31) == (u32)b) {
    u32 unit = far_notes[i] >> 21;
    parks[o].far[unit >> 3] |= 1 << (unit & 7);
  }
  for(int i = 0; i < 8; ++i) {
    parks[o].table[i] = JIDX[bank * 8 + i];
    JIDX[bank * 8 + i] = 0;
  }
  parks[o].bank = bank;
  parks[o].age = ++park_age;
  fill32(map, 0, 0x400);
  fill32(far, 0, 32);
  protect(bank, 0);
  update_tables();
}

/* Code in a bank without tables is about to run. If all bytes that the blocks of a parked one depend on
 * are there again, take that back. */
static int unpark(int bank)
{
  static const u32 bytes[16] = {
    0, 0xFF, 0xFF00, 0xFFFF, 0xFF0000, 0xFF00FF, 0xFFFF00, 0xFFFFFF,
    0xFF000000, 0xFF0000FF, 0xFF00FF00, 0xFF00FFFF, 0xFFFF0000, 0xFFFF00FF, 0xFFFFFF00, 0xFFFFFFFF };
  const u32 *code = (u32*)g_hwmap[bank];
  for(int i = 0; i < 8; ++i) if(JIDX[bank * 8 + i]) return 0;
  for(int p = 0; p < PARKS; ++p) if(parks[p].bank == bank) {
    const u32 *old = (u32*)parks[p].code;
    int i = 0;
    for(; i < 0x800; ++i) {
      u32 differ = code[i] ^ old[i];
      if(differ && differ & bytes[parks[p].map[i >> 1] >> (i & 1) * 4 & 15]) break;
    }
    if(i < 0x800) continue;
    u32 *map = (u32*)code_map[bank - RAM_FIRST], *far = (u32*)(FAR_MAP + (bank - RAM_FIRST) * 32);
    for(i = 0; i < 0x100; ++i) map[i] = ((u32*)parks[p].map)[i];
    for(i = 0; i < 8; ++i) far[i] = ((u32*)parks[p].far)[i];
    for(i = 0; i < 8; ++i) JIDX[bank * 8 + i] = parks[p].table[i];
    parks[p].bank = 0;
    unpark_frame[bank - RAM_FIRST] = g_cpu.frames;
    protect(bank, 1);
    update_tables();
    return 1;
  }
  return 0;
}
#endif

/* Store to a bank with translated code in it. */
void jit_store(u16 adr, u8 val)
{
  int bank = g_mprmap_val[adr >> 13], ofs = adr & 0x1FFF;
  /* Nothing changes. Sapphire mostly sets up its code with the values that it has already. */
  u8 old = g_hwmap[bank][ofs];
  if(old == val) return;
#if PCE_CD_MEMORY
  u8 *map = code_map[bank - RAM_FIRST];
  if(!(map[ofs >> 3] & (1 << (ofs & 7)))) {
    g_hwmap[bank][ofs] = val;
    return;
  }
  set_mark(bank, ofs);
  ++jit_generation;
  int few = drop_blocks(bank, ofs);	/* looks at the old code */
#if PARKS
  /* Not if the guest patches its own code: that only settles with a new translation, see marks. */
  if(!few && g_cpu.frames - load_frame < PARK_FRAMES && g_cpu.frames - unpark_frame[bank - RAM_FIRST] >= PARK_AGAIN) {
    park(bank);	/* with the old code */
    g_hwmap[bank][ofs] = val;
    return;
  }
#endif
  g_hwmap[bank][ofs] = val;
  if(few) {
    map[ofs >> 3] &= ~(1 << (ofs & 7));
    return;
  }
  /* Forget the whole bank. Its code stays in the cache until the next
   * flush, but no lookup or link outside the bank leads there. */
  fill32(map, 0, 0x400);
  fill32(FAR_MAP + (bank - RAM_FIRST) * 32, 0, 32);
  bank_protected[bank] = 0;
  for(int i = 0; i < 8; ++i) {
    int n = JIDX[bank*8 + i];
    if(n) clear_table(n - 1, i);
    if(g_mprmap_val[i] == bank) {
      g_mpr_write[i] = g_hw_write[bank];
      update_page(i);
    }
  }
#else
  g_hwmap[bank][ofs] = val;
#endif
}

/* ---- decoder ---- */

enum {
  BAD, ORA, AND, EOR, ADC, STA, LDA, CMP, SBC, ASL, ROL, LSR, ROR, DEC, INC, BIT,
  LDX, LDY, STX, STY, STZ, CPX, CPY, TSB, TRB, TST, RMB, SMB, BBR, BBS,
  BPL, BMI, BVC, BVS, BCC, BCS, BNE, BEQ, BRA, BSR, JSR, JMP, JMI, RTS, RTI, PLP,
  PHP, PHA, PHX, PHY, PLA, PLX, PLY, CLC, SEC, CLV, CLI, SEI, CLA, CLX, CLY,
  SAX, SAY, SXY, INX, INY, DEX, DEY, TXA, TYA, TXS, TAY, TAX, TSX, NOP,
  ST0, ST1, ST2, TMA, TAM, TII, TIA,
  CALL, RET	/* JSR or BSR and RTS of a subroutine inside the block, see leaf */
};
enum { IMP, IM, ZP, ZPX, ZPY, IND, IX, IY, REL, AB, ABX, ABY, ZPREL, IMZP, IMZPX, IMAB, IMABX, BLK,
  LAB, LABX, LABY /* like AB, ABX and ABY, but the guest keeps changing the address, see live_operand */ };

#define O(k,m) {k, m}
static const u8 optab[256][2] = {
  O(BAD,IMP), O(ORA,IX), O(SXY,IMP), O(ST0,IM), /* 00 */
  O(TSB,ZP), O(ORA,ZP), O(ASL,ZP), O(RMB,ZP), /* 04 */
  O(PHP,IMP), O(ORA,IM), O(ASL,IMP), O(NOP,IMP), /* 08 */
  O(TSB,AB), O(ORA,AB), O(ASL,AB), O(BBR,ZPREL), /* 0C */
  O(BPL,REL), O(ORA,IY), O(ORA,IND), O(ST1,IM), /* 10 */
  O(TRB,ZP), O(ORA,ZPX), O(ASL,ZPX), O(RMB,ZP), /* 14 */
  O(CLC,IMP), O(ORA,ABY), O(INC,IMP), O(NOP,IMP), /* 18 */
  O(TRB,AB), O(ORA,ABX), O(ASL,ABX), O(BBR,ZPREL), /* 1C */
  O(JSR,AB), O(AND,IX), O(SAX,IMP), O(ST2,IM), /* 20 */
  O(BIT,ZP), O(AND,ZP), O(ROL,ZP), O(RMB,ZP), /* 24 */
  O(PLP,IMP), O(AND,IM), O(ROL,IMP), O(NOP,IMP), /* 28 */
  O(BIT,AB), O(AND,AB), O(ROL,AB), O(BBR,ZPREL), /* 2C */
  O(BMI,REL), O(AND,IY), O(AND,IND), O(NOP,IMP), /* 30 */
  O(BIT,ZPX), O(AND,ZPX), O(ROL,ZPX), O(RMB,ZP), /* 34 */
  O(SEC,IMP), O(AND,ABY), O(DEC,IMP), O(NOP,IMP), /* 38 */
  O(BIT,ABX), O(AND,ABX), O(ROL,ABX), O(BBR,ZPREL), /* 3C */
  O(RTI,IMP), O(EOR,IX), O(SAY,IMP), O(TMA,IM), /* 40 */
  O(BSR,REL), O(EOR,ZP), O(LSR,ZP), O(RMB,ZP), /* 44 */
  O(PHA,IMP), O(EOR,IM), O(LSR,IMP), O(NOP,IMP), /* 48 */
  O(JMP,AB), O(EOR,AB), O(LSR,AB), O(BBR,ZPREL), /* 4C */
  O(BVC,REL), O(EOR,IY), O(EOR,IND), O(TAM,IM), /* 50 */
  O(BAD,IMP), O(EOR,ZPX), O(LSR,ZPX), O(RMB,ZP), /* 54 */
  O(CLI,IMP), O(EOR,ABY), O(PHY,IMP), O(NOP,IMP), /* 58 */
  O(NOP,IMP), O(EOR,ABX), O(LSR,ABX), O(BBR,ZPREL), /* 5C */
  O(RTS,IMP), O(ADC,IX), O(CLA,IMP), O(NOP,IMP), /* 60 */
  O(STZ,ZP), O(ADC,ZP), O(ROR,ZP), O(RMB,ZP), /* 64 */
  O(PLA,IMP), O(ADC,IM), O(ROR,IMP), O(NOP,IMP), /* 68 */
  O(JMI,AB), O(ADC,AB), O(ROR,AB), O(BBR,ZPREL), /* 6C */
  O(BVS,REL), O(ADC,IY), O(ADC,IND), O(TII,BLK), /* 70 */
  O(STZ,ZPX), O(ADC,ZPX), O(ROR,ZPX), O(RMB,ZP), /* 74 */
  O(SEI,IMP), O(ADC,ABY), O(PLY,IMP), O(NOP,IMP), /* 78 */
  O(JMI,ABX), O(ADC,ABX), O(ROR,ABX), O(BBR,ZPREL), /* 7C */
  O(BRA,REL), O(STA,IX), O(CLX,IMP), O(TST,IMZP), /* 80 */
  O(STY,ZP), O(STA,ZP), O(STX,ZP), O(SMB,ZP), /* 84 */
  O(DEY,IMP), O(BIT,IM), O(TXA,IMP), O(NOP,IMP), /* 88 */
  O(STY,AB), O(STA,AB), O(STX,AB), O(BBS,ZPREL), /* 8C */
  O(BCC,REL), O(STA,IY), O(STA,IND), O(TST,IMAB), /* 90 */
  O(STY,ZPX), O(STA,ZPX), O(STX,ZPY), O(SMB,ZP), /* 94 */
  O(TYA,IMP), O(STA,ABY), O(TXS,IMP), O(NOP,IMP), /* 98 */
  O(STZ,AB), O(STA,ABX), O(STZ,ABX), O(BBS,ZPREL), /* 9C */
  O(LDY,IM), O(LDA,IX), O(LDX,IM), O(TST,IMZPX), /* A0 */
  O(LDY,ZP), O(LDA,ZP), O(LDX,ZP), O(SMB,ZP), /* A4 */
  O(TAY,IMP), O(LDA,IM), O(TAX,IMP), O(NOP,IMP), /* A8 */
  O(LDY,AB), O(LDA,AB), O(LDX,AB), O(BBS,ZPREL), /* AC */
  O(BCS,REL), O(LDA,IY), O(LDA,IND), O(TST,IMABX), /* B0 */
  O(LDY,ZPX), O(LDA,ZPX), O(LDX,ZPY), O(SMB,ZP), /* B4 */
  O(CLV,IMP), O(LDA,ABY), O(TSX,IMP), O(NOP,IMP), /* B8 */
  O(LDY,ABX), O(LDA,ABX), O(LDX,ABY), O(BBS,ZPREL), /* BC */
  O(CPY,IM), O(CMP,IX), O(CLY,IMP), O(BAD,IMP), /* C0 */
  O(CPY,ZP), O(CMP,ZP), O(DEC,ZP), O(SMB,ZP), /* C4 */
  O(INY,IMP), O(CMP,IM), O(DEX,IMP), O(NOP,IMP), /* C8 */
  O(CPY,AB), O(CMP,AB), O(DEC,AB), O(BBS,ZPREL), /* CC */
  O(BNE,REL), O(CMP,IY), O(CMP,IND), O(BAD,IMP), /* D0 */
  O(NOP,IMP), O(CMP,ZPX), O(DEC,ZPX), O(SMB,ZP), /* D4 */
  O(NOP,IMP), O(CMP,ABY), O(PHX,IMP), O(NOP,IMP), /* D8 */
  O(NOP,IMP), O(CMP,ABX), O(DEC,ABX), O(BBS,ZPREL), /* DC */
  O(CPX,IM), O(SBC,IX), O(NOP,IMP), O(TIA,BLK), /* E0 */
  O(CPX,ZP), O(SBC,ZP), O(INC,ZP), O(SMB,ZP), /* E4 */
  O(INX,IMP), O(SBC,IM), O(NOP,IMP), O(NOP,IMP), /* E8 */
  O(CPX,AB), O(SBC,AB), O(INC,AB), O(BBS,ZPREL), /* EC */
  O(BEQ,REL), O(SBC,IY), O(SBC,IND), O(BAD,IMP), /* F0 */
  O(BAD,IMP), O(SBC,ZPX), O(INC,ZPX), O(SMB,ZP), /* F4 */
  O(BAD,IMP), O(SBC,ABY), O(PLX,IMP), O(NOP,IMP), /* F8 */
#if CD_GAMES
  O(BAD,IMP), O(SBC,ABX), O(INC,ABX), O(BBS,ZPREL), /* FC, calls the BIOS */
#else
  O(NOP,IMP), O(SBC,ABX), O(INC,ABX), O(BBS,ZPREL), /* FC */
#endif
};
#undef O

#define F_NZ 1
#define F_C 2
#define F_V 4
#define F_ALL 7
#define F_A 8	/* the accumulator */
#define F_LIVE 15

/* Flags read, flags written. The accumulator counts as one. */
static const u8 opflags[][2] = {
  [ORA] = {F_A, F_NZ}, [AND] = {F_A, F_NZ}, [EOR] = {F_A, F_NZ},
  [ADC] = {F_C|F_A, F_ALL}, [SBC] = {F_C|F_A, F_ALL},
  [LDA] = {0, F_NZ|F_A}, [LDX] = {0, F_NZ}, [LDY] = {0, F_NZ},
  [CMP] = {F_A, F_NZ|F_C}, [CPX] = {0, F_NZ|F_C}, [CPY] = {0, F_NZ|F_C},
  [ASL] = {0, F_NZ|F_C}, [LSR] = {0, F_NZ|F_C},
  [ROL] = {F_C, F_NZ|F_C}, [ROR] = {F_C, F_NZ|F_C},
  [DEC] = {0, F_NZ}, [INC] = {0, F_NZ},
  [BIT] = {F_A, F_NZ|F_V}, [TST] = {0, F_NZ|F_V}, [TSB] = {F_A, F_NZ|F_V}, [TRB] = {F_A, F_NZ|F_V},
  [BPL] = {F_NZ, 0}, [BMI] = {F_NZ, 0}, [BNE] = {F_NZ, 0}, [BEQ] = {F_NZ, 0},
  [BVC] = {F_V, 0}, [BVS] = {F_V, 0}, [BCC] = {F_C, 0}, [BCS] = {F_C, 0},
  [PHP] = {F_ALL, 0}, [PLA] = {0, F_NZ|F_A}, [PLX] = {0, F_NZ}, [PLY] = {0, F_NZ},
  [CLC] = {0, F_C}, [SEC] = {0, F_C}, [CLV] = {0, F_V},
  [INX] = {0, F_NZ}, [INY] = {0, F_NZ}, [DEX] = {0, F_NZ}, [DEY] = {0, F_NZ},
  [TXA] = {0, F_NZ|F_A}, [TYA] = {0, F_NZ|F_A}, [TAX] = {F_A, F_NZ}, [TAY] = {F_A, F_NZ}, [TSX] = {0, F_NZ},
  [CLA] = {0, F_A}, [STA] = {F_A, 0}, [PHA] = {F_A, 0}, [SAX] = {F_A, 0}, [SAY] = {F_A, 0},
  [TAM] = {F_A, 0}
};

static const u8 modelen[] = {1, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 7, 3, 3, 3};

/* The first two words come from a table, see init_tables. */
typedef struct {
  union {
    u32 info[2];
    struct {
      u8 kind, mode, op, cyc;
      u8 flags;			/* read, and written << 4 */
      u8 live;			/* flags needed after this instruction */
      u8 label;			/* some branch in the block jumps here */
      s8 local;			/* branch target inside the block, or -1 */
    };
  };
  u16 pc, arg;			/* arg: address, zero page address or immediate */
  u16 target;			/* branches, block transfer destination */
  u8 before;			/* cycles of all earlier instructions */
  u8 imm;			/* first operand byte, or block length */
} Ins;

/* Per opcode: length, and what decode has to look at */
#define OP_LEN 7
#define OP_CHECK 8		/* maybe not translatable */
#define OP_ODD 16		/* more than an address as operand */
#define OP_ENDS 32		/* maybe the last of the block */
#define op_class ((u8*)LOW_JIT_CLASS)
#define op_info ((u32 (*)[2])LOW_JIT_INFO)

#ifndef MAXINS
#define MAXINS 32
#define MAXCYC 120
#endif
#define ins ((Ins*)LOW_JIT_INS)

static int is_branch(int k) { return (k >= BPL && k <= BEQ) || k == BBR || k == BBS; }

static int is_io(u16 a) { return io_pages >> (a >> 13) & 1; }

/* Host address of a guest address in work RAM, or 0 if it is elsewhere */
static int work_ram(u16 a)
{
  return a >> 13 == 1 || (a < 0x2000 && !is_io(a)) ? 0x2000 | a : 0;
}

/* Can the translator reach this absolute I/O address? The rest depends on
 * the exact time, may change what an event would do, or is C code. */
static int io_ok(const Ins *i)
{
  u16 a = i->arg & 0x1FFF;
  if(i->kind == TSB || i->kind == TRB || (i->kind >= ASL && i->kind <= INC)) return 0;
  if(a < 0xC00) return 1;
#if PCE_CD_MEMORY == 2
  if((a & 0x1F00) == 0x1A00) return g_cd_mode;	/* the Arcade Card does not depend on time */
#endif
  if(a >= 0x1000 && a < 0x1400) return 1;
  if(a >= 0x1400 && a < 0x1800) return i->kind != STA && i->kind != STX && i->kind != STY && i->kind != STZ ?
    1 : (a & 3) == 3;
  return 0;
}

/* TII $0002, $0002, 2: a word from VRAM to VRAM. Asuka 120% unpacks its pictures there. */
static int vram_word(const Ins *i)
{
  return i->kind == TII && i->imm == 2 && is_io(i->arg) && is_io(i->target) &&
         (i->arg & 0x1C03) == 2 && (i->target & 0x1C03) == 2;
}

/* Each access to the VDC or the VCE takes the CPU one more cycle than the table says, which has it only for ST0 to ST2.
 * Accesses through a pointer or an index get there by memintf.S, which adds it. */
static int video_cycles(int mode, int arg)
{
  return mode == AB && is_io(arg) && (arg & 0x1FFF) < 0x800;
}

/* A few bytes within work RAM, or a pair for the data port of the VDC. Raster
 * interrupts of many games pass their values on like this. */
static int short_block(const Ins *i)
{
  int len = i->imm;
  if(vram_word(i)) return 1;
  if(!len || len > 4 || !work_ram(i->arg) || (i->arg & 0x1FFF) + len > 0x2000) return 0;
  if(i->kind == TIA || is_io(i->target)) return len == 2 && is_io(i->target) && (i->target & 0x1C03) == 2;
  return work_ram(i->target) && (i->target & 0x1FFF) + len <= 0x2000;
}

/* Read-modify-write needs one pointer for the whole operation. */
static int translatable(const Ins *i)
{
  if(i->kind == BAD) return 0;
  if(i->mode == BLK) return short_block(i);
  if(i->mode == AB && is_io(i->arg) && i->kind != JSR && i->kind != JMP && i->kind != JMI)
    return io_ok(i);
  if(i->mode == IMAB && is_io(i->arg)) return 0;
  if(i->kind == JMI && i->mode == AB && is_io(i->arg)) return 0;
  if(i->mode == ABX && i->kind >= ASL && i->kind <= INC)
    return !is_io(i->arg) && (i->arg & 0x1FFF) <= 0x1F00;
  return 1;
}

/* ---- emitter ---- */

enum { MOV, ADD, SUB, CMPR, SHLR, SHRR, JMPR, SARR, ORR = 12, ANDR, XORR, NOTR,
  MOVI, ADDI5, SETF, CMPI, SHLI, SHRI, SARI = 23,
  MOVEA = 40, ADDI, JR, JAL, ORI, ANDI, XORI, MOVHI, LDB, LDH, LDW = 51, STB, STH };
enum { CC_C = 1, CC_Z = 2, CC_ALWAYS = 5, CC_LE = 7, CC_NC = 9, CC_NZ = 10 };

#define A_REG 26
#define X_REG 25
#define A (fl.a)	/* SAX just renames them */
#define X (fl.x)
#define Y 24
#define NZ 23
#define CY 22
#define OV 21
#define LEFT 20
#define S 28

/* Where the guest flags currently are. Blocks and exits use CLEAN or MIXED
 * in r23 and the carry in r22. */
enum { MIXED, CLEAN, DIRTY };	/* see rt.S; 8 bits; needs masking */
enum { C_REG, C_0, C_1 };
/* junk: A has more than 8 bits. Most values are stored and then replaced, so
 * they are only masked when something needs it. */
typedef struct { u8 nz, form, c, junk, a, x, pad[2]; } __attribute__((aligned(4))) Flags;

/* In low RAM, where one instruction reaches it: nearly every line below uses it. */
static struct {
  u16 *out, *z_at, *c_at;
  Flags fl;
  int c_cc;
} *const em = (void*)LOW_JIT_EMIT;
#define fl em->fl
#define out em->out
#define z_at em->z_at	/* host Z = guest Z, host CY = guest C (or inverse) here */
#define c_at em->c_at
#define c_cc em->c_cc	/* the host condition at c_at that means guest C is set */

typedef struct {
  u16 *site;
  Flags flags;
  u8 kind, need;
  u16 pc;
  s16 n;
  u16 *back;
} Stub;
enum { ST_EXIT, ST_LOCAL, ST_IDLE, ST_CALLS, ST_IO };
static Stub stubs[2*MAXINS + 2];
static int nstubs;
static struct { u16 *at; int label; } fixes[MAXINS];
static int nfixes;

static u16 block_pc;
static u16 *block_host;
static int block_page, block_bank, block_ram, block_cost, ram_exists;
static u8 *block_code;	/* host address of the bank being translated */
#if WORK_CODE
static int block_work;	/* it is work RAM */
#else
#define block_work 0
#endif
#if WORK_CHAIN
static int chained;	/* what the block stores cannot change code in work RAM, see chain */
#else
#define chained 0
#endif

/* Do the host flags still hold what they did at from? Only looks at the code
 * emitted since when somebody asks. */
static int flags_kept(const u16 *from, int carry)
{
  const u16 *to = out;
  if(from == to) return 1;
  if((u32)to - (u32)from > 16) return 0;
  /* MOV, NOP, SETF, MOVEA, MOVHI, loads, stores and branches keep all. */
  static const u32 keep[2] = {1u << MOV | 1u << MOVI | 1u << SETF, 0xFF | 1u << (MOVEA - 32) | 1u << (MOVHI - 32) | 0xFF0000};
  /* Logic operations keep the carry. */
  static const u32 logic[2] = {1u << ORR | 1u << ANDR | 1u << XORR | 1u << NOTR,
    1u << (ORI - 32) | 1u << (ANDI - 32) | 1u << (XORI - 32)};
  while(from < to) {
    int op = *from >> 10, w = op >> 5;
    u32 ok = keep[w];
    if(carry && c_cc != CC_NZ) ok |= logic[w];
    if(!(ok >> (op & 31) & 1)) return 0;
    from += op >= 40 ? 2 : 1;
  }
  return 1;
}

static void put16(u16 w)
{
  u16 *o = out;
  *o = w;
  out = o + 1;
}
static void r2(int op, int src, int dst) { put16((op << 10) | (dst << 5) | (src & 31)); }
/* Immediate, memory or displacement form */
static void r3(int op, int imm, int src, int dst)
{
  u16 *o = out;
  o[0] = (op << 10) | (dst << 5) | src;
  o[1] = imm;
  out = o + 2;
}
static void mov(int src, int dst) { if(src != dst) r2(MOV, src, dst); }
static void li(int v, int dst)
{
  v = (s16)v;
  if(v >= -16 && v < 16) r2(MOVI, v, dst);
  else r3(MOVEA, v, 0, dst);
}
static void addi(int v, int reg)
{
  if(!v) return;
  if(v >= -16 && v < 16) r2(ADDI5, v, reg);
  else r3(ADDI, v, reg, reg);
}
static void andi(int m, int src, int dst) { r3(ANDI, m, src, dst); }

static void jump(int op, const void *to)
{
  u32 d = (u32)to - (u32)out;
  put16((op << 10) | ((d >> 16) & 0x3FF));
  put16(d);
}
static void bcc_to(u16 *site, int cc, u16 *to)
{
  *site = 0x8000 | (cc << 9) | ((u32)((to - site) * 2) & 0x1FE);
}

extern void rt_same(void), rt_card_words(void), rt_work(void), rt_work_new(void), rt_rts_work(void), rt_work_st(void), rt_work_sty(void), rt_bail_work(void);
extern void rt_dispatch(void), rt_exit(void), rt_bail(void), rt_interp(void), rt_cli(void),
  rt_tam(void), rt_push16(void), rt_rts(void), rt_php(void), rt_ld(void), rt_st(void),
  rt_stx(void), rt_jmpi(void), rt_idle(void), rt_idle_n(void), rt_idle_c(void), rt_idle_call(void),
  rt_rti(void), rt_plp(void), rt_ldiy(void),
  rt_ldind(void), rt_stiy(void), rt_stind(void), rt_tam1(void),
  rt_pull(void), rt_ld_io(void), rt_ldy(void), rt_ldwy(void), rt_sty(void), rt_jmpw(void),
  rt_diff(void), rt_diffx(void), rt_lz(void), rt_lz_copy(void),
  rt_mask(void), rt_words(void), rt_lines(void), rt_card_mul(void), rt_loop(void);
extern void vdc_w_sel(void), vdc_w_lo(void), vdc_w_hi(void), vdc_w_pair(void), vdc_w_both(void), vdc_copy(void);
extern void vce_w_ctrl(void), vce_w_alo(void), vce_w_ahi(void), vce_w_dlo(void), vce_w_dhi(void);

static void clean_a(void)
{
  if(!fl.junk) return;
  andi(0xFF, A, A);
  fl.junk = 0;
  if(fl.nz == A) {
    fl.form = CLEAN;
    z_at = out;
  }
}

/* Undo the renaming by SAX. */
static void unswap(void)
{
  if(A == A_REG) return;
  if(fl.nz == A) fl.nz = X;
  else if(fl.nz == X) fl.nz = A;
  mov(A_REG, 10);
  mov(X_REG, A_REG);
  mov(10, X_REG);
  A = A_REG;
  X = X_REG;
}

/* Bring A, X and the flags in need into their registers. */
static void canon(int need)
{
  if(need & F_A || (fl.nz == A && need & F_NZ)) clean_a();
  fl.junk = 0;
  if(need & F_NZ) {
    mov(fl.nz, NZ);
    if(fl.form == DIRTY) {
      andi(0xFF, NZ, NZ);
      z_at = out;
      fl.form = CLEAN;
    }
  } else if(fl.nz != NZ || fl.form == DIRTY) fl.form = MIXED;
  fl.nz = NZ;
  if(fl.c != C_REG && (need & F_C)) li(fl.c == C_1, CY);
  fl.c = C_REG;
  unswap();
}

/* The same before branch i to a label, but let the branch still test flags
 * that nobody needs later where they are. */
static void canon_branch(const Ins *i, int reads)
{
  Flags old;
  int dead;
  if(i->live & F_A) clean_a();
  unswap();
  old = fl;
  dead = reads & ~i->live;
  canon(i->live);
  if(dead & F_NZ) {
    fl.nz = old.nz;
    fl.form = old.form;
  }
  if(dead & F_C) fl.c = old.c;
}

/* N/Z now come from the 8-bit value in reg. */
static void set_nz(int reg)
{
  fl.nz = reg;
  fl.form = CLEAN;
  z_at = NULL;
}
static void set_nz_flags(int reg) { set_nz(reg); z_at = out; }

/* A was computed and N/Z follow it. */
static void set_a(int junk)
{
  fl.junk = junk;
  set_nz_flags(A);
  if(junk) {
    fl.form = DIRTY;
    z_at = NULL;
  }
}

/* About to overwrite reg while the old N/Z may still be needed. */
static void spill(int reg, int live)
{
  if(fl.nz == reg && (live & F_NZ) && reg != NZ) {
    mov(reg, NZ);
    fl.nz = NZ;
  }
}

/* May blocks jump straight to this page? */
static int linkable(int page)
{
  return page == block_page || (page == 7 && fixed_bank >= 0 && fixed_bank == g_mprmap_val[7]);
}

static int entry_of(u16 pc)
{
  int page = pc >> 13;
  return linkable(page) && JTAB[page] > 2 ? *entry_at(JTAB[page], pc) : 0;
}

/* New code comes in bursts, for example the first time a game shows an enemy, and a
 * block takes about 16 lines of the display to translate. So note where blocks
 * lead that do not exist yet, for jit_ahead. That is often a page whose bank the guest
 * changes several times per frame, so note the banks as well. */
#ifndef JIT_AHEAD
#define JIT_AHEAD (DET || PCE_CD_MEMORY == 2 ? 0 : 2048)	/* a power of 2. The Arcade build needs the room for its cache. */
#endif
#define NO_BANK 0xFF	/* not known. I/O has no code either. */
#if JIT_AHEAD
typedef struct { u16 pc; u8 bank[6]; } Coming;	/* of pages 2 to 7 */
static Coming coming[JIT_AHEAD];
static u32 coming_in, coming_out;
static u8 banks[8];	/* at this place in the block */

static void comes(u16 pc)
{
  int page = pc >> 13, bank = banks[page];
  if(page < 2 || bank >= 0xF7) return;
  int n = JIDX[bank * 8 + page], e = n ? *entry_at(TABLE_BASE(n - 1, page), pc) : 0;
  if(e > 0 || e == -9) return;
  Coming *c = &coming[coming_in % JIT_AHEAD];
  c->pc = pc;
  for(int i = 0; i < 6; ++i) c->bank[i] = banks[i + 2];
  if(++coming_in - coming_out > JIT_AHEAD) ++coming_out;	/* forget the oldest */
}

/* The code after this TAM sees other banks. Most load a constant first. */
static void banks_after(const Ins *i)
{
  int bank = i > ins && i[-1].kind == LDA && i[-1].mode == IM ? i[-1].imm : NO_BANK;
  for(int p = 0; p < 8; ++p) if(i->arg >> p & 1) banks[p] = bank;
}
#else
#define comes(pc)
#define banks_after(i)
#endif

/* May the code being emitted jump straight to entry e? Not if that is dropped earlier. */
static int lasts(int e)
{
#if JIT_SPARSE
  return e > 0 && !(((u32)e << JIT_SHIFT ^ ((u32)out - (u32)jit_cache)) >> JIT_PART);
#else
  return e > 0;
#endif
}

/* Leave to guest address pc with canonical flags. */
static void leave(u16 pc, int refund)
{
  addi(refund, LEFT);
  if(chained && pc >> 13 == 1) r3(STH, LOW_CHAINED, 0, S);	/* never 0 */
  if(!linkable(pc >> 13)) {
    r3(ORI, pc, 0, 29);
    jump(JR, rt_dispatch);
    comes(pc);
    return;
  }
  int e = entry_of(pc);
  if(lasts(e)) jump(JR, BLOCK(e));
  else {
    jump(JAL, rt_exit);
    put16(pc);
    comes(pc);
  }
}

static u16 idle_counter;
static int idle_cost;	/* cycles per iteration, 0 if it has to be worked out */
static void emit_idle(u16 pc, u16 target)
{
  jump(JAL, !idle_cost ? rt_idle : idle_counter ? rt_idle_c : rt_idle_n);
  put16(pc);
  put16(target);
  put16(idle_cost);
  put16(idle_counter);
}

/* Repeat a loop that may be waiting, see jit_idle_call. */
static void emit_idle_call(u16 target)
{
  jump(JAL, rt_idle_call);
  put16(target);
  put16(2);
  put16(1);
  leave(target, 0);
}

static void branch_stub(int cc, int kind, u16 pc, int n, int need)
{
  Stub *s = &stubs[nstubs++];
  s->site = out;
  s->flags = fl;
  s->kind = kind;
  s->need = need;
  s->pc = pc;
  s->n = n;
  put16(0x8000 | (cc << 9));
}

static void emit_stubs(void)
{
  Flags keep = fl;
  for(int i = 0; i < nstubs; ++i) {
    Stub *s = &stubs[i];
    bcc_to(s->site, (*s->site >> 9) & 15, out);
    fl = s->flags;
    switch(s->kind) {
    case ST_EXIT:
      canon(s->need);
      leave(s->pc, s->n);
      break;
    case ST_LOCAL:
      addi(s->n, LEFT);
      fixes[nfixes].at = out;
      fixes[nfixes++].label = s->pc;
      out += 2;
      break;
    case ST_IDLE:
      emit_idle(s->pc, s->n);
      break;
    case ST_CALLS:
      emit_idle_call(s->pc);
      break;
    case ST_IO:
      jump(JAL, rt_ld_io);
      mov(10, s->n);
      jump(JR, s->back);
      break;
    }
  }
  nstubs = 0;
  z_at = c_at = NULL;
  fl = keep;
}

/* Conditional branches reach 256 bytes. Emit waiting stubs in the middle of
 * the block before the first one gets too far away. more = bytes that follow
 * in one piece, beyond what an instruction usually takes. */
static void check_range(int more)
{
  if(!nstubs || (out - stubs[0].site) * 2 + nstubs * (WORK_CHAIN && block_work ? 28 : 24) + more < 170) return;
  u16 *over = out++;
  emit_stubs();
  bcc_to(over, CC_ALWAYS, out);
}

/* ---- memory ---- */

#define PAGE_OK(a) (((a) & 0x1FFF) <= 0x1F00)
static int jslot(u32 *table, u16 a) { return (u32)&table[(s16)a >> 13]; }

/* Address of a pointer in zero page -> r10, sign-extended */
static void zp_pointer(int z)
{
  if(!(z & 1)) r3(LDH, 0x2000 + z, 0, 10);
  else if((z & 3) == 1) {
    r3(LDW, 0x2000 + z - 1, 0, 10);
    r2(SHLI, 8, 10);
    r2(SARI, 16, 10);
  } else {
    r3(LDB, 0x2000 + ((z + 1) & 0xFF), 0, 10);
    r3(LDB, 0x2000 + z, 0, 11);
    r2(SHLI, 8, 10);
    andi(0xFF, 11, 11);
    r2(ORR, 11, 10);
  }
}

static void zp_index(int z, int idx, int dst)
{
  r3(MOVEA, z, idx, dst);
  andi(0xFF, dst, dst);
}

/* Effective address of the indirect modes, or indexed ones -> r10 */
static void address(const Ins *i)
{
  switch(i->mode) {
  case IND: zp_pointer(i->arg); break;
  case IY: zp_pointer(i->arg); r2(ADD, Y, 10); break;
  case IX:
    zp_index(i->arg, X, 12);
    r3(LDB, 0x2000, 12, 11);
    zp_index(i->arg + 1, X, 12);
    r3(LDB, 0x2000, 12, 10);
    andi(0xFF, 11, 11);
    r2(SHLI, 8, 10);
    r2(ORR, 11, 10);
    break;
  case ABX: case IMABX: r3(MOVEA, i->arg, X, 10); break;
  case ABY: r3(MOVEA, i->arg, Y, 10); break;
  case LAB: case LABX: case LABY: {	/* sign-extended, as the others */
    u32 h = (u32)block_code + ((i->pc + 1) & 0x1FFF);
    r3(MOVHI, (h + 0x8000) >> 16, 0, 11);
    if(h & 1) {
      r3(LDB, h + 1, 11, 10);
      r3(LDB, h, 11, 11);
      r2(SHLI, 8, 10);
      andi(0xFF, 11, 11);
      r2(ORR, 11, 10);
    } else r3(LDH, h, 11, 10);
    if(i->mode != LAB) r2(ADD, i->mode == LABX ? X : Y, 10);
    break;
  }
  default: li(i->arg, 10); break;
  }
}

#if PCE_CD_MEMORY == 2
extern u8 arcade_io_r(u16);	/* in io/ext2.S */
extern void arcade_io_w(u16, u8);
#endif

static void io_read(u16 a)
{
  static u8 (*const handler[])(u16) = {vdc_io_r, vce_io_r, psg_io_r, tmr_io_r, ioprt_io_r, intctrl_io_r_jit};
  li(a & 0x3FF, 6);
#if PCE_CD_MEMORY == 2
  if((a & 0x1F00) == 0x1A00) {
    jump(JAL, arcade_io_r);
    return;
  }
#endif
  jump(JAL, handler[(a & 0x1FFF) >> 10]);
}

/* Operand -> r10 with junk above bit 7: the sign for memory. If ext8 is set
 * it is zero-extended already, and the host Z flag is that of r10. load_to
 * uses reg instead if that costs nothing, and returns where the value is. */
#if !DET
static void vdc_late_note(void);
#endif
static int hoisted, ext8, load_reg = 10;
static const Ins *both;	/* write to VDC port 3 that goes with an earlier one to port 2, see hold_low */
static int tight;	/* the block is a loop, which probably stays in the instruction cache */

/* rt_ld without the call: r10 = guest address, sign-extended. The byte goes to
 * load_reg, with junk above it. */
static void load_inline(void)
{
  mov(10, 11);
  r2(SARI, 13, 11);
  r2(SHLI, 2, 11);
  r3(LDW, LOW_JRD, 11, 11);
  r2(ADD, 11, 10);
  r2(CMPI, 1, 11);
  branch_stub(CC_Z, ST_IO, 0, load_reg, 0);
  r3(LDB, 0, 10, load_reg);
  stubs[nstubs - 1].back = out;
}

static int hoistable(const Ins *i)
{
  if(i->kind == STA || i->kind == STX || i->kind == STY || i->kind == STZ
     || i->kind == JSR || i->kind == JMP || i->kind == JMI || i->kind == CALL) return 0;
  return i->mode == ZP || i->mode == ZPREL || i->mode == IMZP || (i->mode == AB && work_ram(i->arg));
}

/* Can a bank of the Arcade Card be there? Then it takes a check, as in _rt_ld. Games only
 * map one for a moment, so only expect it in pages where one stayed, see ports. */
#if PCE_CD_MEMORY == 2
#define MAY_BE_PORT(a) ((port_pages | block_wary | PORTS) >> ((a) >> 13) & 1 && !work_ram(a) && (a) >> 13 != block_page)
#else
#define MAY_BE_PORT(a) 0
#endif
static void assume_memory(u16 a)
{
#if PCE_CD_MEMORY == 2
  block_assumes |= 1 << (a >> 13);
#endif
}

static void load(const Ins *i)
{
  u16 a = i->arg;
  int idx = X;
  ext8 = 0;
  if(hoisted) {
    hoisted = 0;
    return;
  }
  switch(i->mode) {
  case ZP: case ZPREL: case IMZP: r3(LDB, 0x2000 + a, 0, load_reg); return;
  case ZPY: idx = Y;
  case ZPX: case IMZPX:
    if(a) {
      zp_index(a, idx, 11);
      idx = 11;
    }
    r3(LDB, 0x2000, idx, load_reg);
    return;
  case AB: case IMAB:
    if(is_io(a)) {
      io_read(a);
#if !DET
      if((a & 0x1C03) == 0) {	/* the status: see vdc_contact_read */
        late_known = block_cost - i->before - i->cyc;
        if(late_known < 0) late_known = 0;
        vdc_late_note();
      }
#endif
    } else if(MAY_BE_PORT(a)) break;
    else if(work_ram(a)) r3(LDB, work_ram(a), 0, load_reg);
    else if(a >> 13 == block_page) {
      u32 h = (u32)block_code + (a & 0x1FFF);
      r3(MOVHI, (h + 0x8000) >> 16, 0, 11);
      r3(LDB, h, 11, load_reg);
    } else {
      assume_memory(a);
      r3(LDW, jslot(JRD, a), 0, 11);
      r3(LDB, a, 11, load_reg);
    }
    return;
  case ABY: idx = Y;
  case ABX: case IMABX:
    if(is_io(a) || !PAGE_OK(a) || MAY_BE_PORT(a)) break;
    if(work_ram(a)) r3(LDB, work_ram(a), idx, load_reg);
    else if(a >> 13 == block_page) {
      u32 h = (u32)block_code + (a & 0x1FFF);
      r3(MOVHI, (h + 0x8000) >> 16, idx, 11);
      r3(LDB, h, 11, load_reg);
    } else {
      assume_memory(a);
      r3(LDW, jslot(JRD, a), 0, 11);
      r2(ADD, idx, 11);
      r3(LDB, a, 11, load_reg);
    }
    return;
  }
  if(tight && (i->mode == IY || i->mode == IND) && i->arg < 0xFF) {
    zp_pointer(i->arg);
    if(i->mode == IY) r2(ADD, Y, 10);
    load_inline();
    return;
  }
  if((i->mode == IY || i->mode == IND) && !(i->arg & 1)) {
    zp_pointer(i->arg);
    jump(JAL, i->mode == IY ? rt_ldy : rt_ld);
  } else if(i->mode == IY && (i->arg & 3) == 1) {
    r3(LDW, 0x2000 + i->arg - 1, 0, 10);
    jump(JAL, rt_ldwy);
  } else if((i->mode == IY || i->mode == IND) && i->arg < 0xFF) {
    li(0x2000 + i->arg, 12);
    jump(JAL, i->mode == IY ? rt_ldiy : rt_ldind);
  } else {
    address(i);
    jump(JAL, rt_ld);
  }
  ext8 = 1;
  z_at = out;
}

/* A block charges its cycles at the start. Tell writes to VDC registers 5 to
 * 8, whose effect depends on the line, how many are for later instructions. */
static void vdc_late(const Ins *i)
{
#if !DET
  int late = block_cost - i->before - i->cyc;
  if(late < 0) late = 0;
  late_known = 0;
  for(const Ins *j = i; j-- > ins;)
    if(j->kind == ST0) {
      if(!late || j->arg < 5 || (j->arg > 8 && j->arg < 15)) return;
      li(late, 10);
      r3(STH, LOW_JIT_LATE, 0, 10);
      return;
    }
  /* The register was selected elsewhere. Most such loops write to VRAM, so this costs them nothing:
   * vdc_line_write finds the call in a table, if it is one of those registers. */
  late_known = late;
#endif
}

#if !DET
/* The call that vdc_late was for has just been emitted and returns to out. */
static void vdc_late_note(void)
{
  u32 at = (u32)out;
  struct LateSite *s = &late_recent[(at >> 1) & (LATE_RECENT - 1)];
  s->at = at;
  s->late = late_known;
  if(!late_known) return;
  if(late_in - late_out == LATE_SITES) ++late_out;
  LATE_SITE(late_in++) = LATE_OFFSET(at) << 8 | (late_known < 255 ? late_known : 255);
}
#else
#define vdc_late_note()
#endif

/* Return address less 1 if i is in a subroutine that became part of the block
 * without pushing it, else 0 */
static int leaf_return(const Ins *i)
{
#if JIT_EXIT_FLAGS
  for(const Ins *c = i; c-- > ins && c->kind != RET;)
    if(c->kind == CALL) return c->pc + modelen[c->mode] - 1;
#endif
  return 0;
}

/* Store reg. Everything needed later must survive calls: see rt.S. */
static void store(const Ins *i, int reg)
{
  u16 a = i->arg;
  int idx = X;
  switch(i->mode) {
  case ZP: r3(STB, 0x2000 + a, 0, reg); return;
  case ZPY: idx = Y;
  case ZPX:
    if(a) {
      zp_index(a, idx, 11);
      idx = 11;
    }
    r3(STB, 0x2000, idx, reg);
    return;
  case AB:
    if(is_io(a)) {
      a &= 0x1FFF;
      if(a < 0x400) {
        static void (*const vdc[])(void) = {vdc_w_sel, NULL, vdc_w_lo, vdc_w_hi};
        if(!vdc[a & 3]) return;
        mov(reg, 7);
        if(a & 2) vdc_late(i);
        jump(JAL, i == both ? vdc_w_both : vdc[a & 3]);
        if(a & 2) vdc_late_note();
      } else if(a < 0x800) {
        static void (*const vce[])(void) = {vce_w_ctrl, NULL, vce_w_alo, vce_w_ahi, vce_w_dlo, vce_w_dhi, NULL, NULL};
        if(!vce[a & 7]) return;
        mov(reg, 7);
        jump(JAL, vce[a & 7]);
      } else {
        mov(reg, 7);
        li(a & 0x3FF, 6);
#if PCE_CD_MEMORY == 2
        if(a >= 0x1A00) {
          jump(JAL, arcade_io_w);
          return;
        }
#endif
        jump(JAL, a < 0xC00 ? psg_io_w : a < 0x1400 ? ioprt_io_w : intctrl_io_w_jit);
      }
      return;
    }
    if(work_ram(a)) r3(STB, work_ram(a), 0, reg);
    else if(!ram_exists) {
      r3(LDW, jslot(JWR, a), 0, 11);
      r3(STB, a, 11, reg);
    } else break;
    return;
  case ABY: idx = Y;
  case ABX:
    if(is_io(a) || !PAGE_OK(a)) break;
    if(work_ram(a)) r3(STB, work_ram(a), idx, reg);
    else if(!ram_exists) {
      r3(LDW, jslot(JWR, a), 0, 11);
      r2(ADD, idx, 11);
      r3(STB, a, 11, reg);
    } else break;
    return;
  }
#if WORK_CHAIN
  if(chained) {	/* see chain */
    mov(reg, 7);
    if(i->mode == IX) address(i);
    else zp_pointer(i->arg);
    jump(JAL, i->mode == IY ? rt_work_sty : rt_work_st);
    return;
  }
#endif
  if(!block_ram) {
    mov(reg, 7);
    if((i->mode == IY || i->mode == IND) && !(i->arg & 1)) {
      zp_pointer(i->arg);
      jump(JAL, i->mode == IY ? rt_sty : rt_st);
      return;
    }
    if((i->mode == IY || i->mode == IND) && i->arg < 0xFF) {
      li(0x2000 + i->arg, 12);
      jump(JAL, i->mode == IY ? rt_stiy : rt_stind);
      return;
    }
    address(i);
    jump(JAL, rt_st);
  } else {
    /* The block may overwrite itself and stop here. */
    mov(reg, 7);	/* first: canon may move A and X */
    canon(F_LIVE);
    address(i);
    jump(JAL, rt_stx);
    put16(i->pc + modelen[i->mode]);
    put16(block_cost - i->before - i->cyc);
    put16(leaf_return(i));
  }
}

static int load_to(const Ins *i, int reg)
{
  if(hoisted || (i->mode == AB && is_io(i->arg))) reg = 10;
  load_reg = reg;
  load(i);
  load_reg = 10;
  return ext8 ? 10 : reg;
}

static void load8(const Ins *i, int reg)
{
  load(i);
  if(!ext8) andi(0xFF, 10, reg);
  else mov(10, reg);
}

static void load_signed(const Ins *i)
{
  load(i);
  if(ext8) {
    r2(SHLI, 24, 10);
    r2(SARI, 24, 10);
  }
}

/* A store whose target is only known at run time, or is banked */
static int far_store(const Ins *i)
{
  switch(i->mode) {
  case ZP: case ZPX: case ZPY: return 0;
  case AB: return !is_io(i->arg) && !work_ram(i->arg);
  case ABX: case ABY: return !(work_ram(i->arg) && PAGE_OK(i->arg));
  }
  return 1;
}

/* Can this instruction overwrite the block it is in, and leave it? See store. */
static int may_hit_block(const Ins *i)
{
  int k = i->kind;
  return block_ram && far_store(i) && (k == STA || k == STX || k == STY || k == STZ || k == TSB || k == TRB
    || (k >= ASL && k <= INC && i->mode != IMP));
}

/* Does store() ignore the upper bits? */
static int direct_store(const Ins *i)
{
  switch(i->mode) {
  case ZP: case ZPX: case ZPY: return 1;
  case AB:
    if(is_io(i->arg)) return (i->arg & 0x1FFF) < 0x800;	/* vdc.S and vce.S mask it */
    return work_ram(i->arg) || !block_ram;
  case ABX: case ABY: return work_ram(i->arg) && PAGE_OK(i->arg) ? 1 : !block_ram;
  case IND: case IY: case IX: return !block_ram;	/* rt_st */
  }
  return 0;
}

/* ---- instructions ---- */

static void carry_to_reg(void)
{
  if(fl.c != C_REG) li(fl.c == C_1, CY);
  fl.c = C_REG;
}

static void do_adc(const Ins *i)
{
  int live = i->live, sbc = i->kind == SBC, c = fl.c;
  int v = live & F_V;
  if(live & F_C) clean_a();
  if(i->mode == IM) {
    int m = i->arg ^ (sbc ? 0xFF : 0);
    if(v) mov(A, OV);
    if(c == C_REG) {
      addi(m, A);
      r2(ADD, CY, A);
    } else addi(m + (c == C_1), A);
    if(v) {
      /* (old ^ new) & (m ^ new), with the sign of m known */
      if(m & 0x80) {
        r2(NOTR, A, 11);
        r2(ANDR, 11, OV);
      } else {
        r2(XORR, A, OV);
        r2(ANDR, A, OV);
      }
    }
  } else {
    if(sbc && !v && (c != C_REG || !(live & F_C))) {
      /* A plain subtraction. The host borrow is the inverted carry. */
      if(live & F_C) load8(i, 10);
      else load(i);
      if(c == C_1 || !(live & F_C)) {
        r2(SUB, 10, A);
        if(live & F_C) r2(SETF, CC_NC, CY);
        else if(c != C_1) {
          r2(ADDI5, -1, A);
          if(c == C_REG) r2(ADD, CY, A);
        }
        fl.c = C_REG;
        set_a(1);
        return;
      }
    } else if(live & F_C) load8(i, 10);
    else load(i);
    if(sbc) r3(XORI, 0xFF, 10, 10);
    if(v) mov(A, OV);
    r2(ADD, 10, A);
    if(c == C_REG) r2(ADD, CY, A);
    else if(c == C_1) addi(1, A);
    if(v) {
      r2(XORR, A, OV);
      r2(XORR, A, 10);
      r2(ANDR, 10, OV);
    }
  }
  if(live & F_C) {
    int branch = i[1].kind == BCC || i[1].kind == BCS;
    mov(A, CY);
    if(branch) andi(0xFF, A, A);	/* it is about to be masked anyway */
    r2(SHRI, 8, CY);
    fl.c = C_REG;
    set_a(!branch);
    z_at = NULL;
    c_at = out;
    c_cc = CC_NZ;
    return;
  }
  fl.c = C_REG;
  set_a(1);
}

/* CLA or LDA #0, then ADC: the operand is the sum, but for the carry. */
static void do_adc_zero(const Ins *i)
{
  int c = fl.c, carry = (i->live & F_C) && c != C_0;
  if(carry) load8(i, A);
  else mov(load_to(i, A), A);
  if(i->live & F_V) mov(A, OV);
  if(c == C_REG) r2(ADD, CY, A);
  else if(c == C_1) addi(1, A);
  if(i->live & F_V) {
    r2(NOTR, OV, OV);
    r2(ANDR, A, OV);
  }
  c_at = NULL;
  if(carry) {
    mov(A, CY);
    r2(SHRI, 8, CY);
    c_at = out;
    c_cc = CC_NZ;
  }
  fl.c = c == C_0 ? C_0 : C_REG;
  set_a(1);
}

static void do_compare(const Ins *i, int reg)
{
  int live = i->live & F_ALL;
  if(reg == A && live) clean_a();
  if(i->mode == IM) {
    if(!i->arg) {
      set_nz(reg);
      fl.c = C_1;
      return;
    }
    if(live) r3(ADDI, -i->arg, reg, NZ);
    c_cc = CC_C;
  } else {
    if(live) load8(i, 10);
    else load(i);
    if(!live) return;
    mov(reg, NZ);
    r2(SUB, 10, NZ);
    c_cc = CC_NC;
  }
  z_at = c_at = out;
  if(live & F_C) r2(SETF, c_cc, CY);
  fl.c = C_REG;
  fl.nz = NZ;
  fl.form = DIRTY;
}

/* Shift or step the byte in reg (junk above bit 7 allowed). Returns 1 if the
 * result has junk too, else the host Z flag matches it. */
static int do_shift(const Ins *i, int reg)
{
  int live = i->live, right = i->kind == LSR || i->kind == ROR;
  int c = live & F_C;
  if(reg == A && right) clean_a();
  switch(i->kind) {
  case ASL: case ROL:
    if(i->kind == ROL) carry_to_reg();
    if(c && reg == A && !fl.junk) {
      r2(SHLI, 1, reg);
      if(i->kind == ROL) r2(ORR, CY, reg);
      mov(reg, CY);
      r2(SHRI, 8, CY);
    } else if(c && reg == A) {
      r2(SHLI, 1, reg);
      if(i->kind == ROL) r2(ORR, CY, reg);
      mov(reg, CY);
      r2(SHLI, 23, CY);
      r2(SHRI, 31, CY);
    } else {
      /* Memory bytes are sign-extended: bit 7 comes out at the top. */
      r2(SHLI, 1, reg);
      c_cc = CC_C;
      if(reg != A) c_at = out;
      if(i->kind == ROL) r2(ORR, CY, reg);
      if(c) r2(SETF, CC_C, CY);
    }
    fl.c = C_REG;
    break;
  case LSR: case ROR:
    if(i->kind == ROR) {
      carry_to_reg();
      mov(CY, 11);
      r2(SHLI, 7, 11);
    }
    if(reg != A) andi(0xFF, reg, reg);
    r2(SHRI, 1, reg);
    c_cc = CC_C;
    c_at = out;		/* bit 0 */
    if(c) r2(SETF, CC_C, CY);
    if(i->kind == ROR) r2(ORR, 11, reg);
    fl.c = C_REG;
    break;
  case INC: r2(ADDI5, 1, reg); break;
  case DEC: r2(ADDI5, -1, reg); break;
  }
  return !right;
}

/* N and V from the memory byte in r10, Z from r23 (its low byte). */
static void bit_flags(int live)
{
  if(live & F_V) {
    mov(10, OV);
    r2(SHLI, 1, OV);
  }
  fl.nz = NZ;
  fl.form = MIXED;
  z_at = NULL;
}

static void do_rmw(const Ins *i)
{
  int v = NZ, junk = 0;
  if(i->kind == RMB || i->kind == SMB) {
    load(i);
    if(i->kind == RMB) andi(0xFF & ~(1 << (i->op >> 4)), 10, 10);
    else r3(ORI, 1 << ((i->op >> 4) & 7), 10, 10);
    store(i, 10);
    return;
  }
#if PCE_CD_MEMORY == 2
  if(i->kind == TSB || i->kind == TRB) load_signed(i);	/* MAY_BE_PORT: rt_ld does not extend the sign */
#else
  if(i->kind == TSB || i->kind == TRB) load(i);
#endif
  if(i->kind == TSB) {
    /* Z covers the whole result, N only the old byte. */
    mov(10, NZ);
    r2(ORR, A, NZ);
    mov(NZ, 7);
    andi(0xFF, NZ, NZ);
    r2(SETF, CC_NZ, NZ);
    andi(0x8000, 10, 11);
    r2(ORR, 11, NZ);
    v = 7;
  } else if(i->kind == TRB) {
    r2(NOTR, A, 7);
    r2(ANDR, 10, 7);
    andi(0xFF, 7, NZ);
    andi(0x8000, 10, 11);
    r2(ORR, 11, NZ);
    v = 7;
  } else {
    mov(load_to(i, NZ), NZ);
#if PCE_CD_MEMORY == 2
    if(ext8 && (i->kind == ASL || i->kind == ROL)) {	/* do_shift needs the sign, see above */
      r2(SHLI, 24, NZ);
      r2(SARI, 24, NZ);
    }
#endif
    fl.nz = NZ;
    junk = do_shift(i, NZ);
  }
  int c = fl.c;
  if(i->kind == TSB || i->kind == TRB) bit_flags(i->live);
  else {
    set_nz_flags(NZ);
    if(junk) {
      fl.form = DIRTY;
      z_at = NULL;
    }
  }
  if(far_store(i) && ram_exists) {
    if(junk) andi(0xFF, v, 7);
    else mov(v, 7);
    v = 7;
  }
  store(i, v);
  if(!(far_store(i) && ram_exists)) fl.c = c;
}

/* Test the condition of a branch. Returns the host condition for taken. */
static int condition(const Ins *i)
{
  int set = 0;
  switch(i->kind) {
  case BBR: case BBS:
    load(i);
    andi(1 << ((i->op >> 4) & 7), 10, 0);
    return i->kind == BBS ? CC_NZ : CC_Z;
  case BEQ: set = 1;
  case BNE:
    if(fl.nz == A) clean_a();
    if(!flags_kept(z_at, 0)) {
      if(fl.form == CLEAN) r2(CMPI, 0, fl.nz);
      else andi(0xFF, fl.nz, 0);
    }
    return set ? CC_Z : CC_NZ;
  case BMI: set = 1;
  case BPL:
    andi(fl.form == MIXED ? 0x8080 : 0x80, fl.nz, 0);
    return set ? CC_NZ : CC_Z;
  case BCS: set = 1;
  case BCC:
    if(flags_kept(c_at, 1)) return set ? c_cc : c_cc ^ 8;
    if(fl.c != C_REG) return (fl.c == C_1) == set ? CC_ALWAYS : 13;
    r2(CMPI, 0, CY);
    return set ? CC_NZ : CC_Z;
  case BVS: set = 1;
  default:
    andi(0x80, OV, 0);
    return set ? CC_NZ : CC_Z;
  }
}

static void step_reg(int d, int reg)
{
  r2(ADDI5, d, reg);
  andi(0xFF, reg, reg);
  set_nz_flags(reg);
}

static void transfer(const Ins *i, int from, int to)
{
  mov(from, to);
  if(i->live & F_NZ) set_nz(from);
}

static void push(int reg)
{
  r3(STB, 0, S, reg);
  r2(ADDI5, -1, S);
  r3(ORI, 0x100, S, S);
}

static void pull(int reg)
{
  jump(JAL, rt_pull);
  mov(10, reg);
  set_nz_flags(reg);
}

static void swap(int a, int b)
{
  mov(a, 10);
  mov(b, a);
  mov(10, b);
}

/* May A have junk above bit 7 before this instruction? It does not read A,
 * only its low byte matters, or the code below takes care of it. */
static int junk_ok(const Ins *i)
{
  switch(i->kind) {
  case STA: return direct_store(i);
  case TSB: case TRB: case BIT: case PHP: case SAX: case SAY: case TAX: case TAY: case TAM: return 0;
  }
  return 1;
}

/* ---- pairs of bytes ---- */

/* Programs work on 16-bit values a byte at a time. Where both bytes are next
 * to each other in work RAM, one 16-bit operation does it. */

static int ram_operand(const Ins *i)
{
  return i->mode == ZP ? 0x2000 + i->arg : i->mode == AB ? work_ram(i->arg) : 0;
}

/* Are i[1] to i[n-1] in the block and only reached through i? */
static int unbroken(const Ins *i, int n)
{
  while(--n > 0) if((++i)->label) return 0;
  return 1;
}

/* Load two bytes at host address h: zero-extended if zext, else with a sign */
static void load16(int h, int zext, int reg)
{
  if(!(h & 1)) {
    r3(LDH, h, 0, reg);
    if(zext) andi(0xFFFF, reg, reg);
  } else if((h & 3) == 1) {
    r3(LDW, h - 1, 0, reg);
    r2(SHLI, 8, reg);
    r2(zext ? SHRI : SARI, 16, reg);
  } else {
    r3(LDB, h + 1, 0, reg);
    r3(LDB, h, 0, 12);
    if(zext) andi(0xFF, reg, reg);
    r2(SHLI, 8, reg);
    andi(0xFF, 12, 12);
    r2(ORR, 12, reg);
  }
}

/* Store the low 16 bits of reg and move it down by 8, if somebody wants that. */
static void store16(int h, int reg, int rest)
{
  if(!(h & 1)) {
    r3(STH, h, 0, reg);
    if(rest) r2(SHRI, 8, reg);
  } else {
    r3(STB, h, 0, reg);
    r2(SHRI, 8, reg);
    r3(STB, h + 1, 0, reg);
  }
}

/* LDA a / ADC b / STA d / LDA a+1 / ADC b+1 / STA d+1, also with SBC and
 * constants, and with CLC or SEC before the first ADC */
static int pair_add(const Ins *i, int n)
{
  int c = fl.c, len = 6, a = ram_operand(i);
  const Ins *p = i + 1;
  if(n >= 6 && (p->kind == CLC || p->kind == SEC)) {
    c = p->kind == SEC ? C_1 : C_0;
    ++p;
    ++len;
  }
  if(n < len - 1 || !a || (p->kind != ADC && p->kind != SBC)) return 0;
  const Ins *q = p + 3;
  int sbc = p->kind == SBC, d = ram_operand(p + 1), live = q->live;
  if(p[1].kind != STA || p[2].kind != LDA || q->kind != p->kind || q[1].kind != STA || !d
     || ram_operand(p + 2) != a + 1 || ram_operand(q + 1) != d + 1 || d == a + 1 || q->mode != p->mode
     || !unbroken(i, len)) return 0;
  if(p->mode == IM) {
    int k = p->arg | q->arg << 8;
    if(sbc) k ^= 0xFFFF;
    if(c != C_REG) k += c == C_1;
    else if(k >= 0x8000) return 0;
    if(k > 0xFFFF) return 0;
    load16(a, live & F_C, A);
    if(live & F_V) mov(A, OV);
    addi((s16)k, A);
    if(c == C_REG) r2(ADD, CY, A);
    if(live & F_C) {
      /* A negative constant leaves the carry in the host's. */
      if(k >= 0x8000) r2(SETF, CC_C, CY);
      else {
        mov(A, CY);
        r2(SHRI, 16, CY);
      }
    }
    if(live & F_V) {
      if(k - (c == C_1) >= 0x8000) {
        r2(NOTR, A, 11);
        r2(ANDR, 11, OV);
      } else {
        r2(XORR, A, OV);
        r2(ANDR, A, OV);
      }
      r2(SHRI, 8, OV);
    }
  } else {
    int b = ram_operand(p);
    if(!b || ram_operand(q) != b + 1 || d == b + 1 || (live & F_V)) return 0;
    load16(a, live & F_C, A);
    load16(b, live & F_C, 10);
    if(sbc && c == C_REG) {
      r2(SUB, 10, A);
      r2(ADDI5, -1, A);
      r2(ADD, CY, A);
      if(live & F_C) {	/* it is negative if it borrows */
        r2(NOTR, A, CY);
        r2(SHRI, 31, CY);
      }
    } else if(sbc) {
      if(c == C_0) r2(ADDI5, 1, 10);
      r2(SUB, 10, A);
      if(live & F_C) r2(SETF, CC_NC, CY);
    } else {
      r2(ADD, 10, A);
      if(c == C_REG) r2(ADD, CY, A);
      else if(c == C_1) addi(1, A);
      if(live & F_C) {
        mov(A, CY);
        r2(SHRI, 16, CY);
      }
    }
  }
  fl.c = C_REG;
  store16(d, A, live & (F_A | F_NZ));
  set_a(1);
  z_at = c_at = NULL;
  return len - 1;
}

/* LDA (p),Y / SBC (p+4),Y / STA d or TAX / LDA (p+2),Y / SBC (p+6),Y after SEC, see
 * rt_diff in rt.S. This is how fast multiplications with tables of squares look. */
#define DIFF_LEN 5
static int is_diff(const Ins *i)
{
  int p = i->arg, d = ram_operand(i + 2);
  return i->kind == LDA && i->mode == IY && (p & 3) == 3 && p <= 0xF8
    && i[1].kind == SBC && i[1].mode == IY && i[1].arg == p + 4
    && (i[2].kind == TAX || (i[2].kind == STA && d && (u32)(d - 0x2000 - p) >= 8))
    && i[3].kind == LDA && i[3].mode == IY && i[3].arg == p + 2
    && i[4].kind == SBC && i[4].mode == IY && i[4].arg == p + 6;
}

static int table_diff(const Ins *i, int n)
{
  if(n < DIFF_LEN - 1 || fl.c != C_1 || !is_diff(i) || i[4].live & (F_C | F_V) || !unbroken(i, DIFF_LEN)) return 0;
  int tax = i[2].kind == TAX;
  if(!tax) li(ram_operand(i + 2), 7);
  li(0x2000 + i->arg, 12);
  jump(JAL, tax ? rt_diffx : rt_diff);
  if(tax) mov(10, X);
  mov(6, A);
  fl.c = C_REG;
  c_at = NULL;
  set_a(1);
  return DIFF_LEN - 1;
}

/* LDA a / STA d / LDA a+1 / STA d+1, or with constants */
static int pair_move(const Ins *i, int n)
{
  int d = ram_operand(i + 1);
  if(n < 3 || i[1].kind != STA || i[2].kind != LDA || i[3].kind != STA || !d || (d & 1)
     || ram_operand(i + 3) != d + 1 || i[2].mode != i->mode || !unbroken(i, 4)) return 0;
  if(i->mode == IM) {
    li(i->arg | i[2].arg << 8, 10);
    r3(STH, d, 0, 10);
    if(i[3].live & (F_A | F_NZ)) li(i[2].arg, A);
    set_nz(A);
    fl.junk = 0;
  } else {
    int a = ram_operand(i);
    if(!a || (a & 1) || ram_operand(i + 2) != a + 1) return 0;
    r3(LDH, a, 0, A);
    store16(d, A, i[3].live & (F_A | F_NZ));
    set_a(1);
  }
  return 3;
}

/* ASL lo / ROL hi or LSR hi / ROR lo, starting with any carry, repeated */
static int pair_shift(const Ins *i, int n)
{
  int left = i->kind == ASL || i->kind == ROL, in = i->kind == ROL || i->kind == ROR;
  int a = ram_operand(i), b = ram_operand(i + 1), lo = left ? a : b, times = 1;
  if(n < 1 || !a || !b || i[1].kind != (left ? ROL : ROR) || (lo & 1) || (left ? b : a) != lo + 1
     || !unbroken(i, 2)) return 0;
  if(!in)
    while(times < 7 && n >= 2*times + 1 && i[2*times].kind == i->kind && i[2*times+1].kind == i[1].kind
          && ram_operand(&i[2*times]) == a && ram_operand(&i[2*times+1]) == b
          && unbroken(i, 2*times + 2)) ++times;
  int c = i[2*times-1].live & F_C;
  if(in) carry_to_reg();
  r3(LDH, lo, 0, NZ);
  if(left) {
    r2(SHLI, times, NZ);
    if(in) r2(ORR, CY, NZ);
    if(c && times == 1) r2(SETF, CC_C, CY);
    else if(c) {
      mov(NZ, CY);
      r2(SHLI, 15, CY);
      r2(SHRI, 31, CY);
    }
    store16(lo, NZ, i[2*times-1].live & F_NZ);
  } else {
    if(in) {
      mov(CY, 11);
      r2(SHLI, 15, 11);
    }
    andi(0xFFFF, NZ, NZ);
    r2(SHRI, times, NZ);
    if(c) r2(SETF, CC_C, CY);
    if(in) r2(ORR, 11, NZ);
    r3(STH, lo, 0, NZ);
  }
  fl.c = C_REG;
  fl.nz = NZ;
  fl.form = DIRTY;
  z_at = c_at = NULL;
  return 2*times - 1;
}

/* Is this LDA #0 / ADC m / STA m, or LDA m / ADC #0 / STA m? 1 for both, 2 for
 * LDA m / SBC #0 / STA m, else 0. Such groups pass a carry on. */
static int carry_link(const Ins *i, int *m)
{
  const Ins *p = i + 1;
  if((p->kind != ADC && p->kind != SBC) || i[2].kind != STA || p->label || i[2].label) return 0;
  int zero = i->kind == CLA || (i->kind == LDA && i->mode == IM && !i->arg);
  *m = ram_operand(i + 2);
  if(!*m) return 0;
  if(zero) return p->kind == ADC && ram_operand(p) == *m;
  if(i->kind != LDA || ram_operand(i) != *m || p->mode != IM || p->arg) return 0;
  return p->kind == ADC ? 1 : 2;
}

/* The upper bytes of a sum rarely change. If nobody needs A and the flags
 * after the last of these groups, except for the carry, skip them without a
 * carry. So if all is needed at the end, only the last group remains. */
static int carry_chain(const Ins *i, int n)
{
  int m[MAXINS / 3 + 1], links = 0, type = 0;
  if(fl.c != C_REG) return 0;
  while(links*3 + 2 <= n && (!links || !i[links*3].label)) {
    int t = carry_link(i + links*3, &m[links]);
    if(!t || (links && t != type)) break;
    type = t;
    ++links;
  }
  while(links && i[links*3 - 1].live & (F_LIVE & ~F_C)) --links;
  if(!links) return 0;
  int carry = i[links*3 - 1].live & F_C;
  if(links > 2) check_range((links - 2) * 24);
  u16 *site[MAXINS / 3 + 1];
  int cc;
  if(flags_kept(c_at, 1)) cc = c_cc;
  else {
    r2(CMPI, 0, CY);
    cc = CC_NZ;
  }
  if(type == 1) cc ^= 8;
  for(int k = 0; k < links; ++k) {
    site[k] = out;
    put16(0x8000 | cc << 9);
    r3(LDB, m[k], 0, 10);
    r2(ADDI5, type == 1 ? 1 : -1, 10);
    r3(STB, m[k], 0, 10);
    if(k == links - 1 && !carry) break;
    if(type == 1) andi(0xFF, 10, 0);
    else {
      r3(XORI, 0xFF, 10, 10);
      andi(0xFF, 10, 0);
    }
    if(carry) r2(SETF, type == 1 ? CC_Z : CC_NZ, CY);
    cc = CC_NZ;
  }
  for(int k = 0; k < links; ++k) bcc_to(site[k], *site[k] >> 9 & 15, out);
  fl.nz = NZ;
  fl.form = MIXED;
  z_at = c_at = NULL;
  return links*3 - 1;
}

/* A write to VDC port 2. If one to port 3 follows and nothing in between can
 * notice, keep the byte in r13 until then. Returns 1 if so. */
static int hold_low(const Ins *i, int n)
{
  if(i->mode != AB || !is_io(i->arg) || (i->arg & 0x1C03) != 2) return 0;
  for(const Ins *j = i + 1; j <= i + n && !j->label; ++j) switch(j->kind) {
  case STA: case STX: case STY: case STZ:
    if(j->mode == AB && is_io(j->arg)) {
      if((j->arg & 0x1C03) != 3) return 0;
      both = j;
      return 1;
    }
    if(!ram_operand(j)) return 0;
    break;
  case LDA: case LDX: case LDY: case ORA: case AND: case EOR: case ADC: case SBC: case CMP: case CPX: case CPY:
    if(j->mode == AB && is_io(j->arg)) return 0;
    break;
  case ASL: case ROL: case LSR: case ROR: case INC: case DEC:
    if(j->mode != IMP && !ram_operand(j)) return 0;
    break;
  case INX: case INY: case DEX: case DEY: case TXA: case TYA: case TAX: case TAY:
  case SAX: case SAY: case SXY: case CLA: case CLX: case CLY: case CLC: case SEC: case NOP:
    break;
  default: return 0;
  }
  return 0;
}

/* LDA $1A00 / STA $0002 / LDA $1A00 / STA $0003, once or more. Sapphire copies the patterns
 * of its large sprites like that. */
static int card_words(const Ins *i, int n)
{
#if PCE_CD_MEMORY == 2
  int k = 0;
  if(i->mode != AB || !is_io(i->arg) || (i->arg & 0x1F8E) != 0x1A00) return 0;
  for(const Ins *j = i; j-- > ins;) if(j->kind == ST0) {
    if(j->arg != 2) return 0;	/* see vdc_late */
    break;
  }
  for(; k + 3 <= n; k += 4) {
    const Ins *w = i + k;
    if(w[0].kind != LDA || w[0].mode != AB || w[0].arg != i->arg || w[1].kind != STA || w[2].kind != LDA || w[2].mode != AB
       || w[2].arg != i->arg || w[3].kind != STA || w[1].mode != AB || w[3].mode != AB || !is_io(w[1].arg) || !is_io(w[3].arg)
       || (w[1].arg & 0x1C03) != 2 || (w[3].arg & 0x1C03) != 3 || (k && w->label) || !unbroken(w, 4)) break;
  }
  if(!k) return 0;
  jump(JAL, rt_card_words);
  put16(i->arg & 0x3FF);
  put16(k / 4);
  mov(10, A);
  set_a(0);
  return k - 1;
#else
  return 0;
#endif
}

/* Emit a pair that starts here. Returns how many more instructions it took. */
static int emit_pair(const Ins *i, int n)
{
  int k;
#if NO_PAIRS
  return 0;
#endif
  if(hoisted) return 0;
  switch(i->kind) {
  case LDA:
    if((k = pair_add(i, n)) || (k = table_diff(i, n)) || (k = card_words(i, n))) return k;
    return pair_move(i, n);
  case ASL: case ROL: case LSR: case ROR: return pair_shift(i, n);
  case STZ: {
    int a = ram_operand(i), b = ram_operand(i + 1);
    if(n < 1 || i[1].kind != STZ || i[1].label || !a || !b || (a ^ b) != 1) return 0;
    r3(STH, a & ~1, 0, 0);
    return 1;
  }
  }
  return 0;
}

static inline int may_pair(const Ins *i)
{
  int k = i[1].kind;
  switch(i->kind) {
  case LDA: return k == STA || k == ADC || k == SBC || k == CLC || k == SEC;
  case ASL: case ROL: return k == ROL;
  case LSR: case ROR: return k == ROR;
  case STZ: return k == STZ;
  }
  return 0;
}

/* Does the block start with a pair? Then its first load has to wait. */
static int pair_ahead(int n)
{
  if(!may_pair(ins)) return 0;
  Flags keep = fl;
  u16 *at = out;
  int k = emit_pair(ins, n - 2);
  fl = keep;
  out = at;
  z_at = c_at = NULL;
  return k;
}

/* One instruction that does not end the block. n is how many follow. */
static int emit(const Ins *i, int n)
{
  int live = i->live;
  if((i->kind == CLA || i->kind == LDA) && n >= 2 && !hoisted) {
    int links = carry_chain(i, n);
    if(links) return links;
  }
  if(may_pair(i)) {
    int pair = emit_pair(i, n);
    if(pair) return pair;
  }
  if(!junk_ok(i)) clean_a();
  if((i->kind == STA || i->kind == STX || i->kind == STY || i->kind == STZ) && n && hold_low(i, n)) {
    r2(MOV, i->kind == STA ? A : i->kind == STX ? X : i->kind == STY ? Y : 0, 13);
    return 0;
  }
  if((i->kind == CLA || (i->kind == LDA && i->mode == IM && !i->arg)) && n
     && i[1].kind == ADC && !i[1].label && i[1].mode != IM) {
    do_adc_zero(i + 1);
    return 1;
  }
  if((i->kind == CLA || (i->kind == LDA && i->mode == IM && !i->arg)) && n
     && (i[1].kind == ROL || i[1].kind == ROR) && i[1].mode == IMP && !i[1].label) {
    if(fl.c == C_REG) {
      mov(CY, A);
      if(i[1].kind == ROR) r2(SHLI, 7, A);
    } else li(fl.c == C_0 ? 0 : i[1].kind == ROL ? 1 : 0x80, A);
    fl.c = C_0;
    c_at = NULL;
    fl.junk = 0;
    set_nz(A);
    return 1;
  }
  switch(i->kind) {
  case LDA: case LDX: case LDY: {
    int r = i->kind == LDA ? A : i->kind == LDX ? X : Y;
    if(i->mode == IM) {
      li(i->arg, r);
      set_nz(r);
      if(r == A) fl.junk = 0;
    } else if(r == A) {
      mov(load_to(i, A), A);
      set_a(!ext8);
    } else {
      load8(i, r);
      set_nz_flags(r);
    }
    break;
  }
  case STA:
    /* Clean A before a direct store so the following BEQ/BNE reuses its Z flag without stalling. */
    if(fl.junk && fl.nz == A && n && !i[1].label && (i[1].kind == BEQ || i[1].kind == BNE)
       && (i->mode == ZP || (i->mode == AB && work_ram(i->arg))
           || ((i->mode == ABX || i->mode == ABY) && work_ram(i->arg) && PAGE_OK(i->arg))))
      clean_a();
    store(i, A);
    break;
  case STX: store(i, X); break;
  case STY: store(i, Y); break;
  case STZ: store(i, 0); break;
  case AND:
    if(i->mode == IM) {
      andi(i->arg, A, A);
      set_a(0);
    } else {
      load(i);
      r2(ANDR, 10, A);
      set_a(fl.junk && !ext8);
    }
    break;
  case ORA: case EOR: {
    int k = i->kind == ORA;
    if(i->mode == IM) {
      r3(k ? ORI : XORI, i->arg, A, A);
      set_a(fl.junk);
    } else {
      load(i);
      r2(k ? ORR : XORR, 10, A);
      set_a(fl.junk || !ext8);
    }
    break;
  }
  case ADC: case SBC: do_adc(i); break;
  case CMP: do_compare(i, A); break;
  case CPX: do_compare(i, X); break;
  case CPY: do_compare(i, Y); break;
  case BIT:
    if(i->mode == IM) li((s8)i->arg, 10);
    else load_signed(i);
    if(live & F_NZ) {
      mov(10, NZ);
      r2(ANDR, A, NZ);
      andi(0x8000, 10, 11);
      r2(ORR, 11, NZ);
    }
    bit_flags(live);
    break;
  case TST:
    load_signed(i);
    if(live & F_NZ) {
      andi(i->imm, 10, NZ);
      andi(0x8000, 10, 11);
      r2(ORR, 11, NZ);
    }
    bit_flags(live);
    break;
  case ASL: case ROL: case LSR: case ROR: case INC: case DEC:
    if(i->mode == IMP) {
      if((i->kind == ASL || i->kind == LSR) && n >= 1
         && i[1].kind == i->kind && i[1].mode == IMP && !i[1].label) {
        int k = 2;
        while(k < 8 && k <= n && i[k].kind == i->kind && i[k].mode == IMP && !i[k].label) ++k;
        int c = i[k - 1].live & F_C;
        if(i->kind == LSR) {
          clean_a();
          if(c) {
            r2(SHRI, k - 1, A);
            r2(SHRI, 1, A);
            c_cc = CC_C;
            c_at = out;
            r2(SETF, CC_C, CY);
          } else {
            r2(SHRI, k, A);
            c_at = NULL;
          }
          fl.c = C_REG;
          set_a(0);
        } else {
          r2(SHLI, k, A);
          c_at = NULL;
          if(c) {
            mov(A, CY);
            r2(SHLI, 23, CY);
            r2(SHRI, 31, CY);
          }
          fl.c = C_REG;
          set_a(1);
        }
        return k - 1;
      }
      set_a(do_shift(i, A));
      break;
    }
  case TSB: case TRB: case RMB: case SMB: do_rmw(i); break;
  case PHA: push(A); break;
  case PHX: push(X); break;
  case PHY: push(Y); break;
  case PHP: canon(F_LIVE); jump(JAL, rt_php); break;
  case PLA: pull(A); fl.junk = 0; break;
  case PLX: pull(X); break;
  case PLY: pull(Y); break;
  case CLC: fl.c = C_0; c_at = NULL; break;
  case SEC: fl.c = C_1; c_at = NULL; break;
  case CLV: li(0, OV); break;
  case SEI: r3(ORI, PFLG_I, 27, 27); break;
  case CLA: spill(A, live); li(0, A); fl.junk = 0; break;
  case CLX: spill(X, live); li(0, X); break;
  case CLY: spill(Y, live); li(0, Y); break;
  case SAX: {
    int a = A;
    A = X;
    X = a;
    break;
  }
  case SAY: unswap(); spill(A, live); spill(Y, live); swap(A, Y); break;
  case SXY: unswap(); spill(X, live); spill(Y, live); swap(X, Y); break;
  case INX: step_reg(1, X); break;
  case INY: step_reg(1, Y); break;
  case DEX: step_reg(-1, X); break;
  case DEY: step_reg(-1, Y); break;
  case TXA: fl.junk = 0; transfer(i, X, A); break;
  case TYA: fl.junk = 0; transfer(i, Y, A); break;
  case TAX: transfer(i, A, X); break;
  case TAY: transfer(i, A, Y); break;
  case TSX: andi(0xFF, S, X); set_nz_flags(X); break;
  case TXS: r3(ORI, 0x2100, X, S); break;
  case NOP: break;
  case CALL:
#if !JIT_EXIT_FLAGS
    li(i->pc + modelen[i->mode] - 1, 10);
    jump(JAL, rt_push16);
#endif
    break;
  case RET:
#if !JIT_EXIT_FLAGS
    r2(ADDI5, 2, S);
    andi(0x21FF, S, S);
    r3(ORI, 0x100, S, S);
#endif
    break;
  case ST0: li(i->arg, 7); jump(JAL, vdc_w_sel); break;
#if PCE_CD_MEMORY
  case ST1: case ST2: {
    /* Yuna rewrites the next raster line in the operands. */
    int pair = i->kind == ST1 && n && i[1].kind == ST2 && !i[1].label;
    if(pair && i->mode == IM && i[1].mode == IM)
      r3(ORI, i->arg | (i[1].arg << 8), 0, 7);
    else {
      if(i->mode == IM) li(i->arg, 7);
      else load8(i, 7);
      if(!pair) {
        vdc_late(i);
        jump(JAL, i->kind == ST1 ? vdc_w_lo : vdc_w_hi);
        vdc_late_note();
        break;
      }
      if(i[1].mode == IM) r3(ORI, i[1].arg << 8, 7, 7);
      else {
        load8(i + 1, 10);
        r2(SHLI, 8, 10);
        r2(ORR, 10, 7);
      }
    }
    vdc_late(i + 1);
    jump(JAL, vdc_w_pair);
    vdc_late_note();
    return 1;
  }
#else
  /* HuCard code is read-only. Keep the smaller emitter and its cache layout. */
  case ST1:
    if(n && i[1].kind == ST2 && !i[1].label) {
      r3(ORI, i->arg | (i[1].arg << 8), 0, 7);
      vdc_late(i + 1);
      jump(JAL, vdc_w_pair);
      vdc_late_note();
      return 1;
    }
    li(i->arg, 7);
    vdc_late(i);
    jump(JAL, vdc_w_lo);
    vdc_late_note();
    break;
  case ST2: li(i->arg, 7); vdc_late(i); jump(JAL, vdc_w_hi); vdc_late_note(); break;
#endif
  case TII: if(vram_word(i)) {
    vdc_late(i);
    jump(JAL, vdc_copy);
    vdc_late_note();
    break;
  }
  if(!is_io(i->target)) {
    int from = work_ram(i->arg), to = work_ram(i->target);
    int step = (from | to | i->imm) & 1 ? 1 : 2;
    for(int k = 0; k < i->imm; k += step) {
      r3(step == 2 ? LDH : LDB, from + k, 0, 10);
      r3(step == 2 ? STH : STB, to + k, 0, 10);
    }
    break;
  }
  /* To the VDC, two bytes: the same as TIA. */
  case TIA: {
    int from = work_ram(i->arg);
    if(from & 1) {
      r3(LDB, from, 0, 11);
      r3(LDB, from + 1, 0, 7);
      andi(0xFF, 11, 11);
      r2(SHLI, 8, 7);
      r2(ORR, 11, 7);
    } else r3(LDH, from, 0, 7);
    vdc_late(i);
    jump(JAL, vdc_w_pair);
    vdc_late_note();
    break;
  }
  case TMA:
    spill(A, live);
    fl.junk = 0;
    for(int b = 7; b >= 0; --b) if(i->arg & (1 << b)) {
      r3(LDB, LOW_MPRVAL + b, 0, A);
      andi(0xFF, A, A);
      break;
    }
    break;
  case TAM: {	/* see tam_inside */
    int page = 2;
    while(!(i->arg >> page & 1)) ++page;
    canon(F_LIVE);
    jump(JAL, rt_tam1);
    put16(i->pc + 2);
    put16(page < 4 ? page : page - 8);
    put16(block_cost - i->before - i->cyc);
    banks_after(i);
    break;
  }
  }
  return 0;
}

/* ---- blocks ---- */

/* Does the guest keep changing this byte of the page being translated? */
#if PCE_CD_MEMORY
static u32 block_marks;	/* its part of marked_twice */
u16 far_block;	/* the one that depends_far is about */
static int __attribute__((noinline)) is_patched(int ofs) { return *mark_of(block_bank, ofs) & 1; }
static inline int patched(int ofs) { return block_marks >> (ofs >> 8 & 31) & 1 && is_patched(ofs); }
/* In one of so many bytes? */
static inline int may_be_patched(int ofs, int len)
{
  return (block_marks >> (ofs >> 8 & 31) | block_marks >> ((ofs + len - 1) >> 8 & 31)) & 1;
}

/* A store to one of these bytes of a bank in RAM has to be noticed. No more than 256 */
static void cover(int from, int to)
{
  u8 *map = code_map[block_bank - RAM_FIRST];
  if(may_be_patched(from, to - from)) {
    for(int i = from; i < to; ++i) if(!patched(i)) map[i >> 3] |= 1 << (i & 7);
    return;
  }
  int first = from >> 3, last = to >> 3, start = 0xFF << (from & 7), end = ~(0xFF << (to & 7));
  if(first == last) {
    map[first] |= start & end;
    return;
  }
  map[first] |= start;
  while(++first < last) map[first] = 0xFF;
  if(end) map[last] |= end;	/* not behind the bank */
}
#else
#define block_marks 0
static int patched(int ofs) { return 0; }
static int may_be_patched(int ofs, int len) { return 0; }
#endif

/* Handle an instruction with bytes that change. Returns 0 if it cannot be
 * translated. */
static int live_operand(Ins *i, int ofs, int len)
{
  int n = 0;
  for(int k = 0; k < len; ++k) n += patched(ofs + k);
  if(!n) return 1;
  if(patched(ofs)) return 0;
  if(i->mode == AB || i->mode == ABX || i->mode == ABY) switch(i->kind) {
  case JMP:	/* through its own operand */
    i->kind = JMI;
    i->arg = i->pc + 1;
    return 1;
  case ORA: case AND: case EOR: case ADC: case SBC: case LDA: case CMP: case BIT:
  case LDX: case LDY: case CPX: case CPY:
  case STA: case STX: case STY: case STZ:
    i->mode += LAB - AB;
    return 1;
  }
  if(i->mode != IM) return 0;
  switch(i->kind) {
  case ORA: case AND: case EOR: case ADC: case SBC: case LDA: case CMP:
  case LDX: case LDY: case CPX: case CPY: case ST1: case ST2:
    i->mode = AB;
    i->arg = i->pc + 1;
    return 1;
  }
  return 0;
}

/* Translating a block costs as much as running it many times, so prepare all
 * that depends on the opcode alone. */
static void init_tables(void)
{
  for(int op = 0; op < 256; ++op) {
    static Ins i;
    i.flags = 0;
    int kind = optab[op][0], mode = optab[op][1], cls = modelen[mode];
    i.kind = kind;
    i.mode = mode;
    i.op = op;
    i.cyc = -(cpu_tbl_base[op] >> 24);
    i.local = -1;
    if(kind < sizeof(opflags) / 2) i.flags = opflags[kind][0] | opflags[kind][1] << 4;
    if(kind >= ASL && kind <= INC && mode == IMP) i.flags |= F_A;
    if(kind == BAD || mode == BLK || mode == AB || mode == IMAB
       || (mode == ABX && kind >= ASL && kind <= INC)) cls |= OP_CHECK;
    if(mode == REL || mode == ZPREL || (mode >= IMZP && mode <= BLK) || kind == JMP) cls |= OP_ODD;
    if(is_branch(kind) || (kind >= BRA && kind <= PLP) || kind == CLI || kind == TAM) cls |= OP_ENDS;
    op_class[op] = cls;
    op_info[op][0] = i.info[0];
    op_info[op][1] = i.info[1];
  }
}

enum { END_FALL, END_INTERP, END_JUMP, END_LOOP };

/* Does the block go on after this TAM? It must map one page, neither that of
 * the block nor one that the code makes assumptions about. */
static int tam_inside(const Ins *i)
{
  int m = i->arg;
  return m && !(m & (m - 1)) && !(m & (3 | io_pages | 1 << block_page));
}

/* Overflow is rarely read, but only additions and few others overwrite it, so it
 * takes a while to tell. */
#ifndef LOOK_AHEAD
#define LOOK_AHEAD 12
#endif

/* Which flags may the code at pc need, and does it need A? It is reached from
 * the block being translated. Interrupts save and restore all of them, so what
 * gets overwritten first can be wrong. */
static u16 block_end;	/* guest address after the block */
static int needed_at(u16 pc)
{
#if JIT_EXIT_FLAGS
  const int page = pc >> 13, in_ram = page == block_page && block_ram;
  if(!linkable(page) || (block_work && page == block_page)) return F_LIVE;
  const u8 *code = page == block_page ? block_code : g_hwmap[fixed_bank];
  int need = 0, open = F_LIVE, ofs = pc & 0x1FFF, jumped = 0;
#if PCE_CD_MEMORY
  int far = pc < block_pc || pc > block_end;
#endif
  /* In RAM, everything looked at has to stay as it is. */
  for(int count = in_ram ? 6 : LOOK_AHEAD; count > 0; --count) {
    if(ofs >= 0x1FF8) break;
    int op = code[ofs], cls = op_class[op], flags = ((Ins*)op_info[op])->flags;
    int kind = optab[op][0];
    if(kind == BAD || (in_ram && patched(ofs))) break;
    if(cls & OP_ENDS && !is_branch(kind) && kind != TAM && kind != BRA && kind != JMP) break;
#if PCE_CD_MEMORY
    /* A change to this instruction has to drop the block. */
    if(in_ram) {
      code_map[block_bank - RAM_FIRST][ofs >> 3] |= 1 << (ofs & 7);
      if(far) depends_far(block_bank, ofs, ofs);
    }
#endif
    need |= flags & open;
    open &= ~(flags >> 4) & ~flags;
    if(!open) return need;
    if(kind == BRA || (kind == JMP && optab[op][1] == AB)) {
      if(jumped) break;
      u16 to = kind == BRA ? (u16)((pc & 0xE000) + ofs + 2 + (s8)code[ofs + 1])
                           : (u16)(code[ofs + 1] | code[ofs + 2] << 8);
      if((to >> 13) != page) break;
      jumped = 1;
      ofs = to & 0x1FFF;
#if PCE_CD_MEMORY
      far = to < block_pc || to > block_end;
#endif
      continue;
    }
    if(kind == JMP || is_branch(kind) || kind == TAM) break;
    ofs += cls & OP_LEN;
  }
  return need | open;
#else
  return F_LIVE;
#endif
}

/* Is the backward branch before pc only the way out of a loop that starts with
 * this block? Then the block can go on up to the end of the loop. */
static int leaves_loop(u16 pc, u16 target)
{
  if((u16)(block_pc - target) >= 0x8000 || target == block_pc) return 0;
  int ofs = pc & 0x1FFF;
  for(int count = 0; count < 12 && ofs < 0x1FF8; ++count) {
    const u8 *b = block_code + ofs;
    int cls = op_class[*b];
    if(*b == 0x80 || *b == 0x4C)
      return (*b == 0x80 ? (u16)((pc & 0xE000) + ofs + 2 + (s8)b[1]) : b[1] | b[2] << 8) == block_pc;
    if(cls & (OP_ENDS | OP_CHECK) && optab[*b][1] != AB) return 0;
    ofs += cls & OP_LEN;
  }
  return 0;
}

#if JIT_EXIT_FLAGS
/* A short branchless leaf subroutine that another leaf may inline without
 * nesting CALL/RET markers or needing a second return address for rt_stx. */
static int tiny_leaf(u16 pc, int *count)
{
  int ofs = pc & 0x1FFF, cyc = 0;
  for(int n = 1; n <= 6 && ofs < 0x1FF8; ++n) {
    const u8 *b = block_code + ofs;
    int cls = op_class[*b], kind = optab[*b][0], mode = optab[*b][1], len = cls & OP_LEN;
    cyc += ((Ins*)op_info[*b])->cyc;
    if(cls & OP_CHECK) cyc += video_cycles(mode, b[1] | b[2] << 8);
    if(cyc > MAXCYC) return 0;
    if(kind == RTS) {
      *count = n;
      return cyc;
    }
    if(kind == BAD || (cls & OP_ENDS) || kind == TII || kind == TIA || kind == TSX || kind == TXS
       || (kind >= PHP && kind <= PLY)) return 0;
    if(block_ram) {
      if(may_be_patched(ofs, len)) return 0;
      if(kind == STA || kind == STX || kind == STY || kind == STZ || kind == TSB || kind == TRB
         || kind == RMB || kind == SMB || (kind >= ASL && kind <= INC && mode != IMP)) {
        u16 a = len == 3 ? (u16)(b[1] | b[2] << 8) : b[1];
        int direct = mode == ZP || mode == ZPX || mode == ZPY
          || (mode == AB && (is_io(a) || work_ram(a)))
          || ((mode == ABX || mode == ABY) && !is_io(a) && PAGE_OK(a) && work_ram(a));
        if(!direct) return 0;
      }
    }
    ofs += len;
  }
  return 0;
}
#endif

/* Calling and returning costs more than many short subroutines do themselves.
 * If the one at pc in this bank is straight code up to its RTS, but for
 * branches forward, and leaves the stack alone, it can become part of the block.
 * Returns its cycles with the RTS, and the number of instructions, or 0. */
static int leaf(u16 pc, int *count)
{
  int ofs = pc & 0x1FFF, far = 0, cyc = 0, extra = 0;
#if JIT_EXIT_FLAGS
  int nested = 0;
#endif
#if NO_LEAF
  return 0;
#endif
  if(block_work) return 0;
  for(int n = 1; n + extra < MAXINS - 1 && ofs < 0x1FF8; ++n) {
    const u8 *b = block_code + ofs;
    int cls = op_class[*b], kind = optab[*b][0], len = cls & OP_LEN;
    cyc += ((Ins*)op_info[*b])->cyc;
    if(cls & OP_CHECK) cyc += video_cycles(optab[*b][1], b[1] | b[2] << 8);
    if(cyc > MAXCYC) return 0;
    if(kind == RTS) {
      *count = n + extra;
      return ofs >= far ? cyc : 0;
    }
#if JIT_EXIT_FLAGS
    if((kind == JSR || kind == BSR) && !nested) {
      u16 to = kind == JSR ? (u16)(b[1] | b[2] << 8) : (u16)((pc & 0xE000) + ofs + 2 + (s8)b[1]);
      int sub_n = 0, sub_c = to >> 13 == block_page ? tiny_leaf(to, &sub_n) : 0;
      if(!sub_c || cyc + sub_c > MAXCYC || n + extra + sub_n >= MAXINS - 1) return 0;
      cyc += sub_c;
      extra += sub_n;
      nested = 1;
      ofs += len;
      continue;
    }
#endif
    if(kind == BAD || kind == TII || kind == TIA || kind == TSX || kind == TXS || (kind >= PHP && kind <= PLY)) return 0;
    if(cls & OP_ENDS) {
      if(!is_branch(kind) || (s8)b[len - 1] < 0) return 0;
      int to = ofs + len + b[len - 1];
      if(to > far) far = to;
    }
    ofs += len;
  }
  return 0;
}

/* The block got too long at i. If that is in the middle of what table_diff
 * takes in one go, leave all of it to the next block. */
static Ins *before_diff(Ins *i)
{
#if NO_PAIRS
  return i;
#endif
  for(Ins *s = i - 1; s > ins && s >= i - DIFF_LEN; --s) if(s->kind == SEC) {
    const u8 *b = block_code + (s->pc & 0x1FFF) + 1;
    int len = b[4] == 0xAA ? 1 : 2, p = b[1];
    if((s->pc & 0x1FFF) < 0x1FF0 && b[0] == 0xB1 && (p & 3) == 3 && b[2] == 0xF1 && b[3] == p + 4
       && (len == 1 || b[4] == 0x85) && b[4 + len] == 0xB1 && b[5 + len] == p + 2 && b[6 + len] == 0xF1) return s;
    break;
  }
  return i;
}

/* May this instruction change work RAM in the 256 bytes from offset ofs on, the code after
 * it? Then the block ends here and the next one compares its code. This does not cover
 * a second page with work RAM. */
static int hits_next(const Ins *i, int ofs)
{
  int k = i->kind, a = i->arg, len = 1;
  if(i->mode == BLK) {
    a = i->target;
    len = i->imm;
  } else if(!(k == STA || k == STX || k == STY || k == STZ || k == TSB || k == TRB || (k >= ASL && k <= INC && i->mode != IMP)))
    return 0;
  switch(i->mode) {
  case ZP: case ZPX: case ZPY: return 0;
  case ABX: case ABY: len = 256;
  case AB: case BLK:
    if(is_io(a) || !work_ram(a)) return 0;
    a &= 0x1FFF;
    return a + len > ofs && a < ofs + 256;
  }
  return 1;
}

#if !DET
/* Accesses to VRAM in a row have to wait, which translated code does not do (_vdc_w_wait in late.S). So the interpreter gets those that come
 * within CLOSE cycles of another, and in access mode 3 all of them, also reads of the status, which
 * has a flag for it. That is only for code that runs through once. Loops that fill VRAM are translated and do not
 * wait, and neither does what the interpreter did CLOSE_RUNS times. */
#define CLOSE_RUNS 500
#define CLOSE 9
extern int vram_mode;	/* vdcline.c */

/* The place of the access at pc, a free one, or 0 */
static struct Close *close_at(u16 pc)
{
  struct Close *c = &closes[(pc ^ pc >> 7) & 127];
  int bank = g_mprmap_val[pc >> 13];
  for(int i = 0; i < 4; ++i, ++c) if(!c->pc || (c->pc == pc && c->bank == bank)) return c;
  return 0;
}

/* The interpreter had an access to VRAM wait or looked whether it has to. pc is that of the next instruction. */
void jit_close(u16 pc)
{
  struct Close *c = 0;
  for(int len = 2; len < 4; ++len) {
    struct Close *k = close_at(pc - len);
    if(k && k->pc && k->runs < CLOSE_RUNS) c = k;
  }
  if(!c || ++c->runs < CLOSE_RUNS) return;
  for(int i = 0; i < 2; ++i) {
    u16 at = i ? c->asked : c->pc;
    u32 tab = JTAB[at >> 13];
    if(tab <= 2) continue;
    s16 *e = entry_at(tab, at);
    if(!NO_CHUNK(e) && *e == -9) *e = -8;
  }
}

/* Bits: 1 = an access to VRAM or MAWR and MARR, 2 = the VDC is busy after it, 4 = a read of the status */
static int vram_access(const Ins *i, int reg)
{
  int port, write = 1;
  if(i->kind == ST1) port = 2;
  else if(i->kind == ST2) port = 3;
  else if(i->mode == AB && is_io(i->arg) && (i->arg & 0x1FFF) < 0x400 && i->kind != JSR && i->kind != JMP && i->kind != JMI) {
    port = i->arg & 3;
    write = i->kind == STA || i->kind == STX || i->kind == STY || i->kind == STZ;
  } else return 0;
  if(port < 2) return !port && !write ? 4 : 0;
  if(reg > 2 || (!write && reg >= 0 && reg != 2)) return 0;
  return port == 3 && reg != 0 ? 3 : 1;
}

/* Leave the access i to the interpreter, which comes soon after the one at asked. */
static void leave_close(struct Close *c, const Ins *i, u16 asked)
{
  if(!c->pc) *c = (struct Close){i->pc, asked, block_bank, 0};
  s16 *e = entry_at(JTAB[block_page], i->pc);
  if(!NO_CHUNK(e) && *e <= 0) *e = -9;
}

/* Where the block has to end for that, or stop */
static Ins *before_close(Ins *stop)
{
  int reg = -1;
  Ins *asked = 0, *cut = 0, *call = 0, *asked_call = 0;
  for(Ins *i = ins; i < stop; ++i) {
    if(i->kind == CALL) call = i;
    else if(i->kind == RET) call = 0;
    else if(i->kind == ST0) reg = i->arg & 31;
    else if(i->mode == AB && is_io(i->arg) && (i->arg & 0x1C03) == 0
            && (i->kind == STA || i->kind == STX || i->kind == STY || i->kind == STZ)) reg = -1;
    int is = vram_access(i, reg);
    if(!is) continue;
    struct Close *c = close_at(i->pc);
    if(c && c->runs < CLOSE_RUNS) {
      if(vram_mode != 3 && asked && i->before + i->cyc - asked->before - asked->cyc <= CLOSE) {
        Ins *from = asked_call ? asked_call : asked;
        if(!cut || from < cut) cut = from;
        leave_close(c, i, asked->pc);
      } else if(vram_mode == 3 || c->pc) {
        if(!cut) cut = call ? call : i;
        leave_close(c, i, i->pc);
      }
    }
    if(is & 2) {
      asked = i;
      asked_call = call;
    }
  }
  return cut ? cut : stop;
}
#endif

static int loop_calls(const Ins *i);
static int calls;	/* the last instruction repeats a loop with calls, see jit_idle_call */
#if PCE_CD_MEMORY && JIT_EXIT_FLAGS
static u16 sub_from[16], sub_to[16];
static int nsub;
#else
static int nsub;
#endif

static int decode(u16 pc, int *end)
{
  Ins *i = ins, *const stop = ins + MAXINS;
  const u8 *const code = block_code;
  int cyc = 0, ofs = pc & 0x1FFF, call_nsub = 0;
  Ins *call = NULL, *call2 = NULL, *plain = NULL;	/* the call being inlined, a tiny one inside it, one that cannot be */
  u16 call2_to = 0;
  nsub = 0;
  *end = END_FALL;
  for(;; ++i) {
    if(i >= stop) break;
    if(ofs >= 0x2000) break;	/* the next page is another bank */
    const u8 *b = code + ofs;
    int op = *b, cls = op_class[op], len = cls & OP_LEN;
    if(ofs + len > 0x2000) {
      *end = END_INTERP;
      break;
    }
    i->info[0] = op_info[op][0];
    i->info[1] = op_info[op][1];
    i->pc = pc;
    int arg = b[1];
    i->imm = arg;
    if(len == 1) i->imm = arg = 0;
    else if(len == 3) arg |= b[2] << 8;
    i->arg = arg;
    if(cls & OP_ODD) switch(i->mode) {
    case ZPREL: i->arg = b[1];
    case REL: i->target = pc + len + (s8)b[len - 1]; break;
    case IMZP: case IMZPX: i->arg = b[2]; break;
    case IMAB: case IMABX: i->arg = b[2] | (b[3] << 8); break;
    case BLK:
      i->arg = b[1] | (b[2] << 8);
      i->target = b[3] | (b[4] << 8);
      i->imm = b[6] ? 0 : b[5];
      i->cyc += (6 + video_cycles(AB, i->arg) + video_cycles(AB, i->target)) * i->imm;
      break;
    default: i->target = arg;	/* JMP */
    }
    if(cls & OP_CHECK) i->cyc += video_cycles(i->mode, i->arg);
    /* A branch to the next instruction takes longer when taken and skips
     * nothing to make up for it: the block would not have paid for it. */
    if((may_be_patched(ofs, len) && !live_operand(i, ofs, len)) || ((cls & OP_CHECK) && !translatable(i))
       || ((cls & OP_ENDS) && is_branch(i->kind) && !b[len - 1])) {
      if(call) {
undo:   /* Not this subroutine, then. Start over at the call. */
        i = plain = call;
        call = call2 = NULL;
        nsub = call_nsub;
        cyc = i->before;
        pc = i->pc;
        ofs = pc & 0x1FFF;
        --i;
        continue;
      }
      *end = END_INTERP;
      break;
    }
    if(i != ins && cyc + i->cyc > MAXCYC) break;
    if((i->kind == JSR || i->kind == BSR) && i != plain) {
      u16 to = i->kind == JSR ? i->arg : i->target;
#if JIT_EXIT_FLAGS
      if(call) {
        int count, c = !call2 && to >> 13 == block_page ? tiny_leaf(to, &count) : 0;
#if PCE_CD_MEMORY
        if(nsub >= 16) c = 0;
#endif
        if(!c || cyc + i->cyc + c > MAXCYC || i + count >= stop) goto undo;
        call2 = i;
        call2_to = to;
        i->kind = NOP;
        i->before = cyc;
        cyc += i->cyc;
        pc = to;
        ofs = pc & 0x1FFF;
        continue;
      }
#endif
      int count, c = to >> 13 == block_page ? leaf(to, &count) : 0;
      if(c && c + i->cyc <= MAXCYC) {
        if(cyc + i->cyc + c > MAXCYC || i + count >= stop) break;	/* it fits in the next block */
        call = i;
        call_nsub = nsub;
        i->kind = CALL;
        i->target = to;
        i->imm = count;
        i->before = cyc;
        cyc += i->cyc;
        pc = to;
        ofs = pc & 0x1FFF;
        continue;
      }
    }
    if(call && i->kind == RTS) {
#if JIT_EXIT_FLAGS
      if(call2) {
#if PCE_CD_MEMORY
        sub_from[nsub] = call2_to & 0x1FFF;
        sub_to[nsub] = i->pc & 0x1FFF;
        ++nsub;
#endif
        i->kind = NOP;
        i->before = cyc;
        cyc += i->cyc;
        pc = call2->pc + modelen[call2->mode];
        ofs = pc & 0x1FFF;
        call2 = NULL;
        continue;
      }
#endif
      for(const Ins *k = call + 1; k < i; ++k) if(is_branch(k->kind)) {
        const Ins *j = k + 1;
        while(j < i && j->pc != k->target) ++j;
        if(j->pc != k->target) goto undo;	/* into the middle of an instruction */
      }
      i->kind = RET;
      i->before = cyc;
      cyc += i->cyc;
      pc = call->pc + modelen[call->mode];
      ofs = pc & 0x1FFF;
      call = NULL;
      continue;
    }
    i->before = cyc;
    cyc += i->cyc;
    pc += len;
    ofs += len;
    if(cls & OP_ENDS) {
      if(is_branch(i->kind)) {
        if(((u16)(i->target - pc) >= 0x8000 && !leaves_loop(pc, i->target)) || i->target == i->pc) {
          *end = END_LOOP;
          ++i;
          break;
        }
      } else if(i->kind != TAM || !tam_inside(i)) {
        *end = END_JUMP;
        ++i;
        break;
      }
    }
    if(block_work && hits_next(i, ofs)) {
      ++i;
      break;
    }
  }
  if(*end == END_FALL && i[-1].kind != RET) {
    Ins *cut = before_diff(i);
    if(cut != i) {
      i = cut;
      pc = i->pc;
      cyc = i->before;
    }
  }
#if !DET
  if(!block_work) {
    Ins *stop = i;
    if(*end == END_LOOP) while(stop > ins && (u16)(stop[-1].pc - i[-1].target) < 0x8000) --stop;
    Ins *cut = before_close(stop);
    if(cut != stop) {
      i = cut;
      pc = i->pc;
      cyc = i->before;
      *end = END_INTERP;
    }
  }
#endif
  i->pc = pc;
  i->before = cyc;
  i->kind = BAD;
  i->label = 0;
  /* Go back once for the flags that are needed later and local branches. */
  int live = F_LIVE, n = i - ins;
  block_end = pc;
  calls = 0;
  if(n) {
    const Ins *l = i - 1;
    if(*end == END_LOOP || (*end == END_JUMP && (l->kind == BRA || l->kind == JMP))) calls = loop_calls(l);
    if(calls) ;	/* jit_idle_call compares all flags */
    else if(*end != END_JUMP) live = needed_at(pc);
    else if(l->kind == BRA || l->kind == BSR || l->kind == JMP) live = needed_at(l->target);
    else if(l->kind == JSR) live = needed_at(l->arg);
  }
  for(Ins *k = i; k-- > ins;) {
    if(is_branch(k->kind)) {
      int in = -1;
      for(Ins *j = k + 1; j < i; ++j) {
        if(j->pc == k->target) {
          k->local = j - ins;
          j->label = 1;
          in = (j->live & ~(j->flags >> 4)) | (j->flags & F_LIVE);
          break;
        }
        if(j->kind == CALL) j += j->imm;	/* not from outside */
      }
      if(in < 0) in = live == F_LIVE ? 0 : needed_at(k->target);
      live |= in;
    } else if(k->kind == TAM) live = F_LIVE;
    else if(may_hit_block(k)) live = F_LIVE;
    k->live = live;
    live = (live & ~(k->flags >> 4)) | (k->flags & F_LIVE);
  }
  return n;
}

/* Is the backward branch at the end a wait loop inside this block? */
static int idle_loop(const Ins *i)
{
  idle_cost = 0;
#if NO_IDLE
  return 0;
#endif
  if(i->target < block_pc) return 0;
  for(const Ins *j = ins; j <= i; ++j)
    if(j->pc == i->target) {
      int cost = idle_classify(i->pc, &idle_counter);
      if(!cost) return 0;
      idle_cost = cost;
      /* Pointers can change. */
      for(; j < i; ++j) if(j->mode == IND || j->mode >= LAB) idle_cost = 0;
      return 1;
    }
  return 0;
}

/* Does the loop closed by this instruction call subroutines? */
static int loop_calls(const Ins *i)
{
#if NO_IDLE
  return 0;
#endif
  u16 pc = i->target;
  if(block_work || pc >> 13 != block_page || i->pc < pc || i->pc - pc > 64) return 0;
  while(pc < i->pc) {
    int op = block_code[pc & 0x1FFF];
    if(op == 0x20 || op == 0x44) return 1;
    pc += modelen[optab[op][1]];
  }
  return 0;
}

/* ---- decompressor ---- */

/* Valis unpacks its pictures to VRAM a byte at a time, through five subroutines
 * and a pointer to the one that writes. This is all of it from the main loop
 * on. Copies of it run at several addresses. rt_lz does the work. */
#if PCE_CD_MEMORY && JIT_EXIT_FLAGS && !NO_LZ
#define LZ_COPY 0x35	/* start of the loop that repeats earlier output */
#define LZ_BYTE 0xB8	/* a variable between the code */
static const u8 lz_code[] = {
  0xAD, 0xD6, 0x2A, 0x1A, 0x29, 0x07, 0x8D, 0xD6, 0x2A, 0xD0, 0x05, 0x44, 0x50, 0x8D, 0xD7, 0x2A,
  0x44, 0x4B, 0x4E, 0xD7, 0x2A, 0x90, 0x0A, 0x44, 0x70, 0x44, 0x4B, 0xF0, 0x36, 0x44, 0x5A, 0x80,
  0xDF, 0x85, 0xD8, 0x44, 0x38, 0xAA, 0x4A, 0x4A, 0x4A, 0x4A, 0x09, 0x40, 0x85, 0xD9, 0x8A, 0x29,
  0x0F, 0x1A, 0x1A, 0x1A, 0xA8, 0xB2, 0xD8, 0xE6, 0xD8, 0xD0, 0x0B, 0xAA, 0xA5, 0xD9, 0x1A, 0x29,
  0x0F, 0x09, 0x40, 0x85, 0xD9, 0x8A, 0x44, 0x41, 0x44, 0x1C, 0xF0, 0x07, 0x44, 0x2B, 0x88, 0xD0,
  0xE4, 0x80, 0xAD, 0x9C, 0x72, 0x22, 0x68, 0x53, 0x40, 0x68, 0x53, 0x20, 0x60, 0xB2, 0xD0, 0xE6,
  0xD0, 0xD0, 0x02, 0xE6, 0xD1, 0x60, 0xAA, 0xA5, 0xD4, 0x3A, 0x85, 0xD4, 0x1A, 0xD0, 0x02, 0xC6,
  0xD5, 0xA5, 0xD4, 0x05, 0xD5, 0x22, 0xE0, 0x00, 0x60, 0x92, 0x9A, 0xE6, 0x9A, 0xD0, 0x09, 0xA5,
  0x9B, 0x1A, 0x29, 0x0F, 0x09, 0x40, 0x85, 0x9B, 0x60, 0xA2, 0x65, 0xDA, 0xA2, 0x0A, 0xDA, 0x6C,
  0xD6, 0x20, 0x92, 0xD2, 0xE6, 0xD2, 0xD0, 0x02, 0xE6, 0xD3, 0x48, 0xA5, 0xD2, 0xD0, 0x17, 0xA5,
  0xD3, 0xC9, 0xA0, 0xD0, 0x11, 0xA9, 0x80, 0x85, 0xD3, 0xEE, 0xDA, 0x2A, 0x5A, 0xAC, 0xDA, 0x2A,
  0xB9, 0x01, 0x24, 0x53, 0x10, 0x7A, 0x68, 0x60, 0xFF, 0xA2, 0x01, 0x8E, 0x72, 0x22, 0xAE, 0xD8,
  0x2A, 0xF0, 0x2B, 0xDA, 0xAA, 0x78, 0x03, 0x00, 0xAD, 0x44, 0x24, 0x8D, 0x02, 0x00, 0xAD, 0x45,
  0x24, 0x8D, 0x03, 0x00, 0x03, 0x02, 0xAD, 0x3B, 0x65, 0x8D, 0x02, 0x00, 0x8A, 0x8D, 0x03, 0x00,
  0x58, 0xFA, 0xEE, 0x44, 0x24, 0xD0, 0x03, 0xEE, 0x45, 0x24, 0x9C, 0xD8, 0x2A, 0x60, 0x8D, 0x3B,
  0x65, 0xCE, 0xD8, 0x2A, 0x60,
};

/* Is this one of its two loops? Returns 1 for the main loop, 2 for the other. */
static int lz_at(u16 pc)
{
  int ofs = pc & 0x1FFF, op = block_code[ofs], copy = op == lz_code[LZ_COPY];
  if((!copy && op != lz_code[0]) || !block_ram || io_pages != 1) return 0;
  if(copy) ofs -= LZ_COPY;
  if(ofs < 0 || ofs + sizeof(lz_code) > 0x2000) return 0;
  const u8 *b = block_code + ofs;
  u16 start = (pc & 0xE000) + ofs, ret = start + 0x87, var = start + LZ_BYTE;
  for(int i = 0; i < (int)sizeof(lz_code); ++i) {
    int want = lz_code[i];
    switch(i) {
    case LZ_BYTE: continue;
    case 0x8A: want = ret >> 8; break;
    case 0x8D: want = ret & 0xFF; break;
    case 0xD7: case 0xEF: want = var & 0xFF; break;
    case 0xD8: case 0xF0: want = var >> 8; break;
    }
    if(b[i] != want || patched(ofs + i)) return 0;
  }
  /* A change to any of it has to drop the block. */
  depends_far(block_bank, ofs, ofs + sizeof(lz_code) - 1);
  for(int i = ofs; i < ofs + (int)sizeof(lz_code); ++i)
    if(i != ofs + LZ_BYTE) code_map[block_bank - RAM_FIRST][i >> 3] |= 1 << (i & 7);
  return copy + 1;
}
#else
static int lz_at(u16 pc) { return 0; }
#endif

static int lz;	/* what lz_at says about the block */

/* ---- other loops done by hand ---- */

#if FRAY_LOOPS
/* Does one of the loops in loops.c start here? Returns its number + 1. */
static int c_loop_at(u16 pc, u16 *start)
{
  int loop_at(const u8 *code, u16 pc, u16 *start, u32 *len);
  u32 len;
  int n = block_ram && io_pages == 1 ? loop_at(block_code, pc, start, &len) : 0;
  if(!n) return 0;
  int from = *start & 0x1FFF, to = from + len;
  for(int i = from; i < to; ++i) if(patched(i)) return 0;
  /* A change to any of it has to drop the block. */
  depends_far(block_bank, from, to - 1);
  for(int i = from; i < to; ++i) code_map[block_bank - RAM_FIRST][i >> 3] |= 1 << (i & 7);
  return n;
}
#endif

static void (*kernel)(void);	/* the routine that runs before the block, or NULL */
static u16 kernel_data[2];

#if PCE_CD_MEMORY && !NO_KERNELS
/* A loop in Valis that sets the VRAM address for every word: SEI / ST0 #0 / LDA d /
 * STA $0002 / LDA d+1 / STA $0003 / ST0 #2 / LDA (p),Y / STA $0002 / INY / LDA (p),Y /
 * STA $0003 / INY / CLI / INC d / BNE / INC d+1 / CPY #0 / BNE. The CLI ends the
 * block, so compare the code itself. */
#define W_D 4
#define W_P 16
static int words_at(u16 pc)
{
  static const u8 code[] = {
    0x78, 0x03, 0x00, 0xA5, 0, 0x8D, 0x02, 0x00, 0xA5, 0, 0x8D, 0x03, 0x00, 0x03, 0x02, 0xB1,
    0, 0x8D, 0x02, 0x00, 0xC8, 0xB1, 0, 0x8D, 0x03, 0x00, 0xC8, 0x58, 0xE6, 0, 0xD0, 0x02,
    0xE6, 0, 0xC0, 0x00, 0xD0, 0xDA};
  int ofs = pc & 0x1FFF, cost = 2 + 4;	/* the branch back is taken, and four stores go to the VDC */
  const u8 *b = block_code + ofs;
  if(*b != 0x78 || io_pages != 1 || ofs + sizeof(code) > 0x2000) return 0;
  int d = b[W_D], p = b[W_P];
  if((d & 1) || (p & 1)) return 0;
  for(int i = 0; i < (int)sizeof(code); ++i) {
    int want = code[i];
    if(i == W_D || i == 29) want = d;
    else if(i == 9 || i == 33) want = d + 1;
    else if(i == W_P || i == 22) want = p;
    if(b[i] != want || patched(ofs + i)) return 0;
  }
  for(int i = 0; i < (int)sizeof(code); i += op_class[code[i]] & OP_LEN)
    if(i != 32) cost -= cpu_tbl_base[code[i]] >> 24;
  /* A change to any of it has to drop the block. */
  if(block_ram) {
    depends_far(block_bank, ofs, ofs + sizeof(code) - 1);
    for(int i = ofs; i < ofs + (int)sizeof(code); ++i) code_map[block_bank - RAM_FIRST][i >> 3] |= 1 << (i & 7);
  }
  kernel_data[0] = p | d << 8;
  kernel_data[1] = cost + 2;	/* and so is the one over the INC */
  return 1;
}
#endif

#if PCE_CD_MEMORY == 2 && !NO_KERNELS
/* Sapphire multiplies with a table of 128 KiB on the Arcade Card, hundreds of times per frame: LDA $00 / ASL / STA $1A32 / LDA $01 /
 * ROL / STA $1A33 / CLA / ADC #n / STA $1A34 / LDA $1A30 / STA $02 / LDA $1A30 / STA $03 / RTS */
#define MUL_N 14
static int mul_at(u16 pc)
{
  static const u8 code[] = {
    0xA5, 0x00, 0x0A, 0x8D, 0x32, 0x1A, 0xA5, 0x01, 0x2A, 0x8D, 0x33, 0x1A, 0x62, 0x69, 0, 0x8D, 0x34, 0x1A,
    0xAD, 0x30, 0x1A, 0x85, 0x02, 0xAD, 0x30, 0x1A, 0x85, 0x03, 0x60};
  int ofs = pc & 0x1FFF, cost = 0;
  const u8 *b = block_code + ofs;
  if(io_pages != 1 || ofs + sizeof(code) > 0x2000) return 0;
  for(int i = 0; i < (int)sizeof(code); ++i)
    if((b[i] != code[i] && i != MUL_N) || patched(ofs + i)) return 0;
  if(b[MUL_N] > 0xFE) return 0;
  for(int i = 0; i < (int)sizeof(code); i += op_class[code[i]] & OP_LEN) cost -= cpu_tbl_base[code[i]] >> 24;
  if(block_ram) {
    depends_far(block_bank, ofs, ofs + sizeof(code) - 1);
    for(int i = ofs; i < ofs + (int)sizeof(code); ++i) code_map[block_bank - RAM_FIRST][i >> 3] |= 1 << (i & 7);
  }
  kernel_data[0] = b[MUL_N];
  kernel_data[1] = cost;
  return 1;
}
#endif

/* The interrupt handler of Valis. On a raster interrupt it sets BXR from a table and asks
 * for the next line, which moves the title logo and other pictures line by line. The
 * same code is in 20 programs on the disc, with variables at two places. */
typedef struct {
  u16 pc;
  u16 wait, status, select, index, table, base, bxr, line, end, start, rcr, count;
  u16 cost, cost_wrap, cost_rcr, cost_bxr;	/* the latter two up to the end of the write */
} Lines;
#define LINE_HANDLERS 4
static Lines lines[LINE_HANDLERS];

#if PCE_CD_MEMORY && JIT_EXIT_FLAGS && !NO_KERNELS
/* PHA / PHX / PHY / STZ wait / LDA $0000 / STA status / LDA status / AND #VBlank /
 * BNE +3 / JMP. The bit is $20 or, in some programs, $08. */
#define HEAD 20
/* What the JMP leads to. Entries above 255 are parts of addresses. */
#define LO(var, ofs) (0x100 | __builtin_offsetof(Lines, var) << 2 | (ofs))
#define HI(var, ofs) (LO(var, ofs) | 2)
#define AD(var, ofs) LO(var, ofs), HI(var, ofs)
#define AT(ofs) 0x1000 | (ofs), 0x2000 | (ofs)
static const u16 lines_code[] = {
  /* 00 */ 0xA5, LO(status, 0), 0x29, 0x04, 0xF0, 0x03, 0x20, AT(0x12),
  /* 09 */ 0xA5, LO(select, 0), 0x8D, 0x00, 0x00, 0x7A, 0xFA, 0x68, 0x40,
  /* 12 */ 0x20, AT(0x29), 0x03, 0x07, 0xE3, AD(bxr, 0), 0x02, 0x00, 0x02, 0x00, 0x60,
  /* 1F */ 0x03, 0x06, 0xE3, AD(rcr, 0), 0x02, 0x00, 0x02, 0x00, 0x60,
  /* 29 */ 0xAC, AD(index, 0), 0xB1, LO(table, 0), 0x18, 0x6D, AD(base, 0), 0x85, LO(bxr, 0),
  /* 34 */ 0xC8, 0xB1, LO(table, 0), 0x6D, AD(base, 1), 0x85, LO(bxr, 1),
  /* 3C */ 0xAD, AD(line, 0), 0x38, 0xED, AD(end, 0), 0xAD, AD(line, 1), 0xED, AD(end, 1), 0x90, 0x0E,
  /* 4B */ 0x73, AD(start, 0), AD(line, 0), 0x02, 0x00, 0x73, AD(base, 0), AD(bxr, 0), 0x02, 0x00,
  /* 59 */ 0x73, AD(line, 0), AD(rcr, 0), 0x02, 0x00, 0x44, 0xBD,
  /* 62 */ 0xEE, AD(line, 0), 0xD0, 0x03, 0xEE, AD(line, 1),
  /* 6A */ 0x98, 0x1A, 0xCD, AD(count, 0), 0x90, 0x01, 0x62, 0x8D, AD(index, 0), 0x60};

/* Cycles of the code from offset a to b, with no branch taken */
static int cost_of(int a, int b)
{
  int cost = 0;
  while(a < b) {
    int op = block_code[a];
    cost -= cpu_tbl_base[op] >> 24;
    if(op == 0x73 || op == 0xE3) {	/* the latter goes to the VDC */
      cost += (op == 0xE3 ? 7 : 6) * block_code[a + 5];
      a += 7;
    } else {
      cost += video_cycles(optab[op][1], block_code[a + 1] | block_code[a + 2] << 8);
      a += modelen[optab[op][1]];
    }
  }
  return cost;
}

/* Yuna's IRQ1 handler tests eight possible splits on every line. Match just the
 * path that calls none of them, including the INCs of the ST1/ST2 operands.
 * Both the handler and the subroutine move between overlays. */
#define YUNA_LINES (PCE_CD_MEMORY == 1 && CD_GAMES && !DET && !NO_KERNELS)
#if YUNA_LINES
static int __attribute__((noinline)) yuna_at(u16 pc)
{
  static const u8 head[] = {0x48, 0xDA, 0x5A, 0xAD, 0, 0, 0x85, 0xF6, 0x5F, 0xF6, 0x43};
  static const u8 tail[] = {0x2F, 0xF6, 6, 0x6F, 0xF5, 3, 0x20};
  static const u8 restore[] = {0xA5, 0xF7, 0x8D, 0, 0, 0x7A, 0xFA, 0x68, 0x40};
  static const u8 tests[] = {
    0xA5, 0x45, 0x82,
    0x0F, 0x44, 4, 0xC5, 0x46, 0xF0, 56, 0xE8, 0x1F, 0x44, 4, 0xC5, 0x47, 0xF0, 48, 0xE8,
    0x2F, 0x44, 4, 0xC5, 0x48, 0xF0, 40, 0xE8, 0x3F, 0x44, 4, 0xC5, 0x49, 0xF0, 32, 0xE8,
    0x4F, 0x44, 4, 0xC5, 0x4A, 0xF0, 24, 0xE8, 0x5F, 0x44, 4, 0xC5, 0x4B, 0xF0, 16, 0xE8,
    0x6F, 0x44, 4, 0xC5, 0x4C, 0xF0, 8, 0xE8, 0x7F, 0x44, 22, 0xC5, 0x4D, 0xD0, 18};
  static const u8 step[] = {0xA5, 0x45, 0xC9, 0xF0, 0xB0, 4, 0xE6, 0x45, 0x80, 12};
  int a = pc & 0x1FFF;
  const u8 *b = block_code + a;
  if(!block_ram || block_page != 2 || a + 0x60 > 0x2000 || memcmp8(b, head, sizeof(head))
     || memcmp8(b + 0x4E, tail, sizeof(tail)) || memcmp8(b + 0x57, restore, sizeof(restore))) return 0;
  int sub = b[0x55] | b[0x56] << 8, s = sub & 0x1FFF;
  if(sub >> 13 != 2 || s + 0x79 > 0x2000 || (s < a + 0x60 && a < s + 0x79)) return 0;
  const u8 *r = block_code + s;
  if(memcmp8(r, tests, sizeof(tests)) || memcmp8(r + 0x54, step, sizeof(step))
     || r[0x6A] != 0xEE || (r[0x6B] | r[0x6C] << 8) != sub + 0x75 || r[0x6D] != 0xD0 || r[0x6E] != 3
     || r[0x6F] != 0xEE || (r[0x70] | r[0x71] << 8) != sub + 0x77 || r[0x72] != 3 || r[0x73] != 6
     || r[0x74] != 0x13 || r[0x76] != 0x23 || r[0x78] != 0x60) return 0;
  /* Protect only the instructions above. The callback and the two operands change. */
  const int ranges[][2] = {{a, a + 11}, {a + 0x4E, a + 0x60}, {s, s + 0x42}, {s + 0x54, s + 0x5E},
                          {s + 0x6A, s + 0x75}, {s + 0x76, s + 0x77}, {s + 0x78, s + 0x79}};
  for(unsigned j = 0; j < sizeof(ranges) / sizeof(*ranges); ++j)
    for(int i = ranges[j][0]; i < ranges[j][1]; ++i) if(patched(i)) return 0;
  depends_far(block_bank, a, a + 0x5F);
  depends_far(block_bank, s, s + 0x78);
  for(unsigned j = 0; j < sizeof(ranges) / sizeof(*ranges); ++j) cover(ranges[j][0], ranges[j][1]);
  return 1;
}
#endif

/* Returns 1 + the number of the handler at pc, or 0 if it is not one. */
static int lines_at(u16 pc)
{
  static const u8 head[HEAD] = {0x48, 0xDA, 0x5A, 0x9C, 0, 0, 0xAD, 0, 0, 0x85, 0, 0xA5, 0, 0x29, 0, 0xD0, 3, 0x4C};
  int ofs = pc & 0x1FFF;
  const u8 *b = block_code + ofs;
  if(*b != 0x48 || io_pages != 1 || ofs + HEAD > 0x2000) return 0;
#if YUNA_LINES
  /* rt_lines gets the IRQ address directly for Yuna, outside the range
   * of Valis's handler numbers. */
  if(b[3] == 0xAD && yuna_at(pc)) return pc + 1;
#endif
  for(int i = 0; i < HEAD - 2; ++i)
    if(patched(ofs + i) || (b[i] != head[i] && i != 4 && i != 5 && i != 10 && i != 12 && i != 14)) return 0;
  if(b[10] != b[12] || (b[14] != 0x20 && b[14] != 0x08)) return 0;
  u16 to = b[18] | b[19] << 8;
  int far = to & 0x1FFF;
  if(to >> 13 != block_page || far + 0x80 > 0x2000) return 0;
  const u8 *c = block_code + far;
#define W(i) (c[i] | c[(i) + 1] << 8)
  Lines l = {
    .pc = pc, .wait = b[4] | b[5] << 8, .status = 0x2000 | b[10], .select = 0x2000 | c[0x0A], .index = W(0x2A),
    .table = 0x2000 | c[0x2D], .base = W(0x30), .bxr = W(0x18), .line = W(0x3D), .end = W(0x41),
    .start = W(0x4C), .rcr = W(0x22), .count = W(0x6D)};
#undef W
  for(const u16 *v = &l.wait; v <= &l.count; ++v) if(*v < 0x2000 || *v >= 0x3FFF) return 0;
  if(l.bxr >= 0x20FF || l.table >= 0x20FF) return 0;
  for(int i = 0; i < (int)(sizeof(lines_code) / 2); ++i) {
    int want = lines_code[i];
    if(want & 0x3000) {
      int a = to + (want & 0xFF);
      want = want & 0x1000 ? a & 0xFF : a >> 8;
    } else if(want & 0x100) {
      int a = *(u16*)((u8*)&l + (want >> 2 & 0x3E)) + (want & 1);
      want = want & 2 ? a >> 8 : a & 0xFF;
    }
    if(c[i] != want || patched(far + i)) return 0;
  }
  /* Up to the end of each write to the VDC, and all of it. Three branches are taken. */
  int begin = cost_of(ofs, ofs + HEAD) + cost_of(far, far + 9) + cost_of(far + 0x12, far + 0x15);
  int calc = cost_of(far + 0x29, far + 0x4B) + 2 + cost_of(far + 0x59, far + 0x62);
  l.cost_rcr = begin + calc + cost_of(far + 0x1F, far + 0x28);
  l.cost_bxr = l.cost_rcr + cost_of(far + 0x28, far + 0x29) + cost_of(far + 0x62, far + 0x67) + 2
    + cost_of(far + 0x6A, far + 0x71) + 2 + cost_of(far + 0x72, far + 0x76) + cost_of(far + 0x15, far + 0x1E);
  l.cost = l.cost_bxr + cost_of(far + 0x1E, far + 0x1F) + cost_of(far + 9, far + 0x12);
  l.cost_wrap = cost_of(far + 0x4B, far + 0x59) - 2;
  int n = 0;
  while(n < line_handlers && memcmp8(&lines[n], &l, sizeof(l))) ++n;
  if(n == LINE_HANDLERS) return 0;
  memcpy8(&l, &lines[n], sizeof(l));	/* source first, unlike what std.h says */
  if(n == line_handlers) ++line_handlers;
  /* A change to any of it has to drop the block. */
  if(block_ram) {
    u8 *map = code_map[block_bank - RAM_FIRST];
    depends_far(block_bank, ofs, ofs + HEAD - 1);
    depends_far(block_bank, far, far + sizeof(lines_code) / 2 - 1);
    for(int i = ofs; i < ofs + HEAD; ++i) map[i >> 3] |= 1 << (i & 7);
    for(int i = far; i < far + (int)(sizeof(lines_code) / 2); ++i) map[i >> 3] |= 1 << (i & 7);
  }
  return n + 1;
}
#else
static int lines_at(u16 pc) { return 0; }
#endif

/* Is the block (n decoded instructions) one of the loops in rt.S? */
static void kernel_at(int n)
{
  kernel = NULL;
#if PCE_CD_MEMORY && !NO_KERNELS
  const Ins *i = ins;
  if(words_at(block_pc)) {
    kernel = rt_words;
    return;
  }
#if PCE_CD_MEMORY == 2
  if(mul_at(block_pc)) {
    kernel = rt_card_mul;
    return;
  }
#endif
#if FRAY_LOOPS
  int loop = c_loop_at(block_pc, &kernel_data[0]);
  if(loop) {
    kernel = rt_loop;
    kernel_data[1] = loop - 1;
    return;
  }
#endif
  int handler = lines_at(block_pc);
  if(handler) {
    kernel = rt_lines;
    kernel_data[0] = handler - 1;
    kernel_data[1] = 0;
    return;
  }
#define IS(k, m) (i->kind == (k) && i->mode == (m))
  if(io_pages != 1 || !IS(LDA, IY) || (i->arg & 1)) return;
  int p = i->arg, cost = ins[n].before;
  if(n == 10) {	/* cuts a shape out of a picture in Valis */
    int q = 0, d = 0;
    for(int half = 0; half < 2; ++half) {
      if(!IS(LDA, IY) || i->arg != p) return;
      ++i; if(!IS(AND, IY) || (half && i->arg != q)) return;
      q = i->arg;
      ++i; if(!IS(STA, IY) || (half && i->arg != d)) return;
      d = i->arg;
      ++i; if(!IS(INY, IMP)) return;
      ++i;
    }
    if(!IS(DEX, IMP) || (q | d) & 1) return;
    ++i; if(!IS(BNE, REL) || i->target != block_pc) return;
    kernel = rt_mask;
    kernel_data[0] = p | q << 8;
    kernel_data[1] = d | (cost + 2) << 8;
  }
#undef IS
#endif
}

#if WORK_CODE
/* Compare the code with what it was, except for operands that are read when they are
 * needed. The words at both ends are compared as a whole if nothing changes in them, as one run of whole words takes half
 * the time of three pieces. Data for rt_same, all aligned: PC, length, then runs of address, count and words, or
 * address, -1, word and mask, then 0 as the address. With WORK_CHAIN, two words more follow the first, see _rt_work. */
#if WORK_CHAIN
static u32 *work_skip;	/* where the distance to the block goes */
#endif
static void put32(u32 w)
{
  put16(w);
  put16(w >> 16);
}

#if WORK_CHAIN
static int marked(const u8 *map, int at, int len)
{
  for(int i = at; i < at + len; ++i) if(map[i >> 3] >> (i & 7) & 1) return 1;
  return 0;
}

/* Set chained: may the block after this one take it that no code in work RAM has changed since this one
 * began? That is so if each store goes to an address that is known, and where no block compares
 * code. Blocks that come later and have code there always compare it. Returns 1 if this is one.
 * A store through a pointer looks where it goes, and starts a new chain if that is work RAM (_rt_work_st). The block
 * ends after it, see hits_next. */
static int chain(int n)
{
  int from = block_pc & 0x1FFF, end = from + (u16)(ins[n].pc - block_pc), always = 0;
  for(int a = from; a < end; ++a) if(!patched(a)) {
    always |= marked(work_stores, a, 1);
    work_map[a >> 3] |= 1 << (a & 7);
  }
  chained = 0;
  for(int mark = 0; mark < 2; ++mark) for(const Ins *i = ins; i < ins + n; ++i) {
    int k = i->kind, a = i->arg, len = 1;
    if(k == TAM) return always;
    if(i->mode == BLK) {
      a = i->target;
      len = i->imm;
    } else if(!(k == STA || k == STX || k == STY || k == STZ || k == TSB || k == TRB || (k >= ASL && k <= INC && i->mode != IMP)))
      continue;
    else if(i->mode == ZP || i->mode == ZPX || i->mode == ZPY) continue;	/* no code there, nor on the stack */
    else if(i->mode == IY || i->mode == IND || i->mode == IX) continue;
    else if(i->mode != AB) return always;
    if(is_io(a)) continue;
    a = work_ram(a) & 0x1FFF;
    if(!work_ram(i->mode == BLK ? i->target : i->arg) || !len || a + len > 0x2000) return always;
    if(!mark) {
      if(marked(work_map, a, len)) return always;
    } else for(int b = a; b < a + len; ++b) work_stores[b >> 3] |= 1 << (b & 7);
  }
  chained = 1;
  return always;
}
#endif

static void emit_same(int n)
{
  int from = block_pc & 0x1FFF, end = from + (u16)(ins[n].pc - block_pc);
  u16 *count = NULL;
#if WORK_CHAIN
  jump(JAL, chain(n) ? rt_work_new : rt_work);
  put32(block_pc | (end - from) << 16);
  put32(0);
  work_skip = (u32*)out;
  put32(0);
#else
  jump(JAL, rt_same);
  put32(block_pc | (end - from) << 16);
#endif
  for(int a = from & ~3; a < end; a += 4) {
    u32 mask = 0, word = *(u32*)(block_code + a);
    for(int i = 0; i < 4; ++i) if(!patched(a + i)) mask |= 0xFFu << i * 8;
    if(!mask) count = NULL;
    else if(mask != ~0u) {
      put32(0xFFFF0000 | 0x2000 | a);
      put32(word & mask);
      put32(mask);
      count = NULL;
    } else {
      if(!count) {
        put32(0x2000 | a);
        count = out - 1;
      }
      ++*count;
      put32(word);
    }
  }
  put32(0);
}

/* rt_same found other code: drop the block at pc, which starts at head. If only a few bytes
 * differ and did so before, the guest keeps changing them, see patched. That includes bytes next to
 * the block in the same word: a variable there is left out after two changes. If the block itself
 * has changed as well, they may be new code, so only its own bytes count. */
void jit_changed(u16 pc, u16 *head)
{
  int n = JIDX[0xF8 * 8 + 1], few = 0;
  u32 len = head[3], from = pc & 0x1FFF;
  if(n) {
    s16 *e = entry_at(TABLE_BASE(n - 1, 1), pc);
    if(*e > 0 && BLOCK(*e) == head) {
      *e = 0;
      forgotten(e);
    }
  }
  for(int mark = 0; mark < 2; ++mark) {
    const u32 *d = (u32*)head + (WORK_CHAIN ? 4 : 2);
    while(*d) {
      const u8 *at = (u8*)(*d & 0xFFFF);
      int words = (s32)*d++ >> 16, part = words < 0;
      u32 mask = part ? d[1] : ~0u;
      for(int i = 0; i < (part ? 4 : words * 4); ++i) if(mask >> (i & 3) * 8 & 0xFF && ((u8*)d)[i] != at[i]) {
        u32 ofs = (u32)(at + i) & 0x1FFF;
        int own = ofs - from < len;
        if(!mark) few += own;
        else if(own ? few <= 4 : !few) set_mark(0xF8, ofs);
      }
      d += part ? 2 : words;
    }
  }
  /* Others may jump here. */
  out = head;
  clear_icache();
  jump(JAL, rt_exit);
  put16(pc);
}
#endif

static void emit_block(int n, int end)
{
  Ins *last = &ins[n - 1];
  u16 next = ins[n].pc;
  u16 *host[MAXINS];
  int idle = 0;
#if !DET
  late_in = late_done;	/* the same block may have been emitted at another place just now */
#endif
  block_cost = ins[n].before;
  tight = n <= 20 && (end == END_LOOP || last->kind == BRA || last->kind == JMP) && last->target == block_pc;
  if(end == END_LOOP) {
    block_cost += 2;	/* expect to loop */
    idle = idle_loop(last);
  } else if(last->kind == BRA || (last->kind == JMP && last->arg <= last->pc)) idle = idle_loop(last);

  if(lz) {
    /* The block is entered here. rt_lz returns behind the next 8 bytes. */
    jump(JAL, lz == 2 ? rt_lz_copy : rt_lz);
    put16(lz == 2 ? block_pc - 0x35 : block_pc);
    put16(0);
  } else if(kernel) {
#if YUNA_LINES
    /* During decompression there is no wait loop. Leave the IRQ to the
     * ordinary block below and save the trip through C on every line. */
    if(kernel == rt_lines && kernel_data[0] >= LINE_HANDLERS) {
      r3(LDH, LOW_IDLED, 0, 10);
      r2(CMPI, 0, 10);
      bcc_to(out, CC_Z, out + 9); /* skip kernel call, data and rt_bail */
      ++out;
    }
#endif
    jump(JAL, kernel);
    put16(kernel_data[0]);
    put16(kernel_data[1]);
  }
#if WORK_CHAIN
  chained = 0;
#endif
#if WORK_CODE
  if(block_work) emit_same(n);
#endif
#if WORK_BAIL
  jump(JAL, block_work ? rt_bail_work : rt_bail);
#else
  jump(JAL, rt_bail);
#endif
  put16(block_pc);
  put16(block_cost);
  block_host = out;
#if WORK_CHAIN
  if(block_work) *work_skip = (u32)out - (u32)(work_skip - 2);
#endif

  fl.nz = NZ;
  fl.form = MIXED;
  fl.c = C_REG;
  fl.junk = 0;
  A = A_REG;
  X = X_REG;
  z_at = c_at = NULL;
  both = NULL;
  nstubs = nfixes = hoisted = 0;

  r3(ADDI, -block_cost, LEFT, LEFT);	/* always 4 bytes, see rt_bail */
  /* A load fits between the subtraction and its test for free. */
  if(hoistable(ins) && !pair_ahead(n)) {
    r3(LDB, ins->mode == AB ? work_ram(ins->arg) : 0x2000 + ins->arg, 0, 10);
    hoisted = 1;
  }
  ++out;
  bcc_to(out - 1, CC_LE, block_host - 4);
  z_at = c_at = NULL;

  const int plain = end == END_FALL || end == END_INTERP;
  for(Ins *i = ins; i <= last; ++i) {
    if(i->label) {
      canon(i != ins ? i[-1].live : F_LIVE);
      fl.form = MIXED;
      z_at = c_at = NULL;
    }
    if(nstubs) check_range(0);
    if(i->label) host[i - ins] = out;
    if(!(op_class[i->op] & OP_ENDS) || i->kind >= CALL || i->kind == TAM && (i != last || plain)) i += emit(i, last - i - !plain);
    else if(is_branch(i->kind) && i != last) {
      if(i->local >= 0) {
        Ins *to = &ins[(int)i->local];
        /* Both ways meet with canonical flags. */
        canon_branch(i, i->kind == BBR || i->kind == BBS ? 0 : i->flags & F_ALL);
        int cc = condition(i);
        branch_stub(cc, ST_LOCAL, i->local, to->before - i[1].before - 2, 0);
      } else {
        int cc = condition(i);
        branch_stub(cc, ST_EXIT, i->target, block_cost - i[1].before - 2, i->live);
      }
    } else if(i == last && end == END_LOOP) {
      int e = entry_of(i->target);
      u16 *to = lasts(e) ? BLOCK(e) : NULL;
      /* Still the same code? Else leave() has to tell the next block of the chain. */
      if(chained) to = i->target == block_pc ? block_host : NULL;
      int skip_a = !idle && !calls && fl.junk && fl.nz != A && i->target == block_pc
        && i->kind != BBR && i->kind != BBS
        && ((ins[0].flags >> 4) & F_A) && !(ins[0].flags & F_A)
        && to && out - to < 110 && to - out < 110;
      if(idle || calls) canon(F_LIVE);
      else if(skip_a) {
        Ins tmp = *i;
        tmp.live &= ~F_A;
        canon_branch(&tmp, i->flags & F_ALL);
        fl.junk = 1;
      } else canon_branch(i, i->kind == BBR || i->kind == BBS ? 0 : i->flags & F_ALL);
      int cc = condition(i);
      if(idle) branch_stub(cc, ST_IDLE, i->pc, i->target, 0);
      else if(calls) branch_stub(cc, ST_CALLS, i->target, 0, 0);
      else if(to && out - to < 126 && to - out < 126) {
        ++out;
        bcc_to(out - 1, cc, to);
      } else branch_stub(cc, ST_EXIT, i->target, 0, i->live);
    } else if(i == last && end == END_JUMP) {
      canon(idle || calls ? F_LIVE : i->live);
      switch(i->kind) {
      case BRA:
        if(idle) {
          emit_idle(i->pc, i->target);
        } else if(calls) emit_idle_call(i->target);
        else leave(i->target, 0);
        break;
      case BSR: case JSR:
        li(next - 1, 10);
        jump(JAL, rt_push16);
        leave(i->kind == BSR ? i->target : i->arg, 0);
        comes(next);
        break;
      case JMP:
        if(idle) emit_idle(i->pc, i->target);
        else if(calls) emit_idle_call(i->target);
        else leave(i->arg, 0);
        break;
      case JMI:
        if(i->mode == AB && work_ram(i->arg) && !(i->arg & 1)) {
          r3(LDH, work_ram(i->arg), 0, 29);
          jump(JR, rt_jmpw);
          break;
        }
        address(i); jump(JAL, rt_jmpi); break;
      case RTS: jump(JR, chained ? rt_rts_work : rt_rts); break;
      case RTI: jump(JR, rt_rti); break;
      case PLP:
        jump(JAL, rt_plp);
        put16(next);
        comes(next);
        break;
      case CLI:
        andi(~PFLG_I & 0xFF, 27, 27);
        jump(JAL, rt_cli);
        put16(next);
        comes(next);
        break;
      case TAM:
        jump(JAL, rt_tam);
        put16(next);
        put16(i->arg);
        banks_after(i);
        comes(next);
        break;
      }
    } else if(i == last && is_branch(i->kind)) {
      int cc = condition(i);
      branch_stub(cc, ST_EXIT, i->target, -2, i->live);
    }
  }
  if(end != END_JUMP) {
    canon(last->live);
    if(end == END_INTERP) {
      jump(JAL, rt_interp);
      put16(next);
    } else leave(next, end == END_LOOP ? 2 : 0);
  }
  emit_stubs();
  for(int i = 0; i < nfixes; ++i) {
    u16 *save = out;
    out = fixes[i].at;
    jump(JR, host[fixes[i].label]);
    out = save;
  }
}

/* Is the block a loop, or part of one, that reads through a pointer and writes
 * to the VDC's data port? */
static int copies_to_vdc(int n)
{
  int rd = 0, wr = 0;
  for(int i = 0; i < n; ++i) {
    if(ins[i].kind == LDA && (ins[i].mode == IY || ins[i].mode == IND)) rd = 1;
    if(ins[i].mode == AB && ins[i].kind == STA && is_io(ins[i].arg) && (ins[i].arg & 0x1C02) == 2) wr = 1;
  }
  if(rd && wr) return 1;
  /* A test in the middle splits the loop into two blocks. */
  if(rd) {
    int ofs = ins[n].pc & 0x1FFF;	/* STA $0002 or $0003 soon after */
    for(int end = ofs + 24; ofs < end && ofs < 0x1FFE; ++ofs)
      if(block_code[ofs] == 0x8D && (block_code[ofs + 1] & 0xFE) == 2 && !block_code[ofs + 2]) return 1;
  }
  if(wr) {
    const Ins *last = &ins[n - 1];
    if(is_branch(last->kind) || last->kind == BRA || (last->kind == JMP && last->mode == AB))
      return (u16)(block_pc - last->target) < 64;	/* back to the first part */
  }
  return 0;
}

/* Copy loops would lose half of their speed if they evicted the routines they
 * call from the 1 KiB direct mapped instruction cache, and back. Returns the
 * next address where a block of this size does not. */
static u32 clear_of_hot(u32 at, u32 size)
{
  extern u8 vdc_hot[], vdc_hot_end[];
  u32 hot = (u32)vdc_hot & ~31, len = ((u32)vdc_hot_end + 31 & ~31) - hot;
  if(size + len > 1024 - 32) return at;
  u32 first = at & ~31;
  if(((hot - first) & 1023) >= (at - first) + size && ((first - hot) & 1023) >= len) return at;
  return at + ((hot + len - at) & 1023);
}

/* Where a block may start from pos on (a multiple of 8 bytes), if it is entered after so many halfwords */
static u16 *place(u16 *pos, int entry)
{
  return pos + ((jit_cache - pos - entry) & (UNIT - 1));
}

/* Have the instruction after an interpreted one translated when reached. */
static void mark_next(u16 pc)
{
  int op = block_code[pc & 0x1FFF], len;
  if(op == 0x00 || op == 0x40) return;
  len = (op & 0x1F) == 0x13 && op >= 0x73 && op != 0x83 && op != 0x93 && op != 0xA3 && op != 0xB3 ? 7
    : op == 0x73 ? 7 : modelen[optab[op][1]];
  if((pc & 0x1FFF) + len >= 0x2000) return;
  s16 *e = entry_at(JTAB[block_page], pc + len);
  if(!NO_CHUNK(e) && *e <= 0 && *e != -9) *e = -8;
  comes(pc + len);
}

#if PCE_CD_MEMORY
/* The guest changes a byte that was translated. Drop the blocks that depend on it: their
 * first instruction becomes an unlinked exit to the same address, for those that jump
 * there. Returns 0 if the whole bank has to go, since others may depend on it as
 * well, or because the guest seems to load something. */
static void drop_block(s16 *entry, u16 pc)
{
  int e = *entry;
  *entry = 0;
  if(e <= 0) return;
  forgotten(entry);
  u16 *keep = out;
  out = BLOCK(e);
  clear_icache();
  jump(JAL, rt_exit);
  put16(pc);
  out = keep;
}

static s16 *far_entry(u32 note)
{
  int n = JIDX[((note >> 16 & 31) + RAM_FIRST) * 8 + (note >> 13 & 7)];
  return n ? entry_at(TABLE_BASE(n - 1, note >> 13 & 7), note) : 0;
}

/* Forget those whose block is gone. If most are still there, the bits have to do. */
static void make_far_room(void)
{
  int left = 0;
  for(int i = 0; i < far_first; ++i) {
    s16 *e = far_entry(far_notes[i]);
    if(e && *e > 0) far_notes[left++] = far_notes[i];
  }
  if(left > FAR_NOTES * 3 / 4) {
    for(int i = 0; i < left; ++i) {
      u32 unit = far_notes[i] >> 21;
      FAR_MAP[(far_notes[i] >> 16 & 31) * 32 + (unit >> 3)] |= 1 << (unit & 7);
    }
    left = 0;
  }
  int first = left;
  for(int i = far_first; i < far_count; ++i) far_notes[left++] = far_notes[i];
  far_first = first;
  far_count = left;
}

#ifndef DROPS_PER_FRAME
#define DROPS_PER_FRAME 8
#endif
static int drop_blocks(int bank, int ofs)
{
  static u32 frame;
  static int left;
  if(frame != g_cpu.frames) {
    frame = g_cpu.frames;
    left = DROPS_PER_FRAME;
  }
  if(!left || FAR_MAP[(bank - RAM_FIRST) * 32 + (ofs >> 8)] >> (ofs >> 5 & 7) & 1) return 0;
  --left;
  for(int i = 0; i < far_count; ++i) if(far_notes[i] >> 16 == (u32)((bank - RAM_FIRST) | ofs >> 5 << 5)) {
    s16 *e = far_entry(far_notes[i]);
    if(e) drop_block(e, far_notes[i]);
  }
  const u8 *code = g_hwmap[bank];
  const int reach = MAXINS + LOOK_AHEAD;	/* instructions, see decode and needed_at */
  for(int page = 0; page < 8; ++page) {
    int n = JIDX[bank * 8 + page];
    if(!n) continue;
    const u32 tab = TABLE_BASE(n - 1, page);
    for(int from = ofs > reach * 7 ? ofs - reach * 7 : 0; from <= ofs; ++from) {
      s16 *entry = entry_at(tab, page << 13 | from);
      int at = from;
      if(!*entry) continue;
      for(int k = 0; k < reach && at <= ofs; ++k) {
        int op = code[at], kind = optab[op][0];
        at += op_class[op] & OP_LEN;
        if(kind == BRA || kind == JMP || kind == JMI || kind == RTS || kind == RTI) break;
      }
      if(at <= ofs) continue;	/* it ends before */
      drop_block(entry, page << 13 | from);
    }
  }
  return 1;
}
#endif

static u32 __attribute__((noinline)) translate(u16 pc, u32 tab);
#if JIT_AHEAD
static const u8 *banks_known;	/* those of pages 2 to 7 for jit_ahead, 0 = the current ones */
#endif

#if PCE_CD_MEMORY == 2
/* Translated code goes to pc, where the table is not used because of the ports mapped now. The
 * sprite routine of Sapphire maps one itself, so the rest of it was left to the interpreter each time. If that
 * goes on, start this table over with loads that expect ports in these pages. */
void jit_blocked(u16 pc)
{
  static u8 times[JIT_TABLES];
  int page = pc >> 13, n = JIDX[g_mprmap_val[page] * 8 + page];
  if(!mode_ok || !n || page == 7 || !(assumes[n - 1] & PORTS) || ++times[n - 1] < 32) return;	/* others jump straight to page 7 */
  times[n - 1] = 0;
  wary[n - 1] |= assumes[n - 1] & PORTS;
  clear_table(n - 1, page);
  ++jit_generation;
  update_table(page);
}
#endif

#if !DET
/* Does the display get to its first split soon, while the guest has yet to get to its own? A long block
 * takes 40 lines to translate, and an interrupt has to wait for that. Valis often does new things
 * in the frame in which it moves its status bar in VRAM, which then showed 16 lines too low or high. */
#ifndef SPLIT_SOON
#define SPLIT_SOON (RASTER_LEAD + 48)
#endif
static int split_soon(void)
{
  u32 live = LOW32(LOW_RP_LIVE);
  if(g_cpu.raster_left >= 0x20000 || !LOW8(LOW_RP_STARTED) || LOW32(LOW_RP_NEXT) != live + 8) return 0;
  s32 lines = *(u16*)(live + 8) + *(volatile s16*)LOW_RP_BASE - (in16(0x300) >> 5 & 511);
  return (u32)lines < SPLIT_SOON;
}
#endif

/* Translate the block at pc. Returns its host address, or 0 to interpret. */
u32 jit_translate(u16 pc)
{
  u32 tab = JTAB[pc >> 13];
#if !DET
  if(split_soon()) return 0;
#endif
  if(!budget && budget_frame == g_cpu.frames && g_cpu.frame_left > 0 && tab > 2) {
    int e = *entry_at(tab, pc);
    return e > 0 ? (u32)BLOCK(e) : 0;
  }
  return translate(pc, tab);
}

#if JIT_SPARSE
/* Free the oldest table of a bank that is not mapped. Its code stays in the cache until
 * the next flush, as in jit_store. Others only link to page 7. Returns 0 if there is none. */
static int free_table(void)
{
  static int next;
  for(int i = 0; i < JIT_TABLES; ++i) {
    int t = next++ % JIT_TABLES, key = table_key[t];
    if(JIDX[key] != t + 1 || g_mprmap_val[key & 7] == key >> 3 || (key & 7) == 7) continue;
    JIDX[key] = 0;
    clear_table(t, key & 7);
    ++jit_generation;
    return 1;
  }
  return 0;
}

static int new_table(void)
{
  if(tables_used < JIT_TABLES) return tables_used++;
  do {
    for(int t = 0; t < JIT_TABLES; ++t) if(JIDX[table_key[t]] != t + 1) return t;
  } while(free_table());
  jit_flush();
  return tables_used++;
}

/* Make room for the entries around pc in table t, which is mapped, and count the first
 * visit. If it takes a flush, that has to wait for the next one. */
static void new_chunk(int t, u16 pc)
{
  do {
    static int next;
    for(int n = 0; n < JIT_CHUNKS; ++n) {
      int i = next;
      if(++next == JIT_CHUNKS) next = 0;
      if(chunk_of[i]) continue;
      fill32(chunks[i], 0, sizeof(chunks[i]));
      chunk_of[i] = t + 1;
      chunk_blocks[i] = 0;
      SPARSE[t][pc / CHUNK % PARTS] = (u32)chunks[i] - pc / CHUNK * CHUNK * 2;
      chunks[i][pc % CHUNK] = -10;
      return;
    }
  } while(free_table());
  jit_flush();
}
#endif

#if JIT_SPARSE
/* Jumps to blocks that are dropped before the one with the jump. _rt_exit writes them down, and
 * does not make any if there is no room. */
#define old_links ((u32*)LOW_OLD_LINKS)	/* also in rt.S */
_Static_assert(LOW_OLD_LINKS + JIT_LINKS * 4 <= LOW_JIT_TWICE, "no room for old_links");
int old_link_count;

/* The blocks between two host addresses are dropped: undo the jumps there. */
static void unlink_old(u32 from, u32 to)
{
  u16 *keep = out;
  int left = 0;
  for(int i = 0; i < old_link_count; ++i) {
    u16 *at = (u16*)old_links[i];
    if((u32)at - from < to - from) continue;
    u32 target = (u32)at + ((s32)((u32)at[0] << 22) >> 6 | at[1]);
    if(target - from < to - from) {
      out = at;
      jump(JAL, rt_exit);	/* the PC still follows */
      continue;
    }
    old_links[left++] = (u32)at;
  }
  old_link_count = left;
  out = keep;
}

/* The cache is a ring of parts. Drop the blocks that start in the next one, the oldest, so
 * that Sapphire does not have to wait for all of its code at once. */
static void make_room(void)
{
  if((u32)cache_pos > (u32)jit_cache + JIT_CACHE_SIZE - 0x1000) {
#if !DET
    late_drop((u32)cache_pos, (u32)jit_cache + JIT_CACHE_SIZE);
#endif
    if((u32)cache_pos <= (u32)jit_cache + JIT_CACHE_SIZE) *(u32*)(cache_pos - 2) = 0;
    cache_pos = CACHE_START;
    cache_oldest = (u32*)(cache_pos - 2);
    cache_free = (u32)jit_cache;
    cache_wrapped = 1;
  }
  const u32 first = cache_free;
  while((u32)cache_pos > cache_free - 0x1000) cache_free += 1 << JIT_PART;
  if(cache_free > (u32)jit_cache + JIT_CACHE_SIZE) cache_free = (u32)jit_cache + JIT_CACHE_SIZE;
  unlink_old(first, cache_free);
#if !DET
  late_drop((u32)cache_pos, cache_free);
#endif
  /* Going through all tables instead took longer than a frame. */
  for(u32 next; (u32)cache_oldest < cache_free && (next = *cache_oldest); cache_oldest = (u32*)((u32)cache_oldest + (next >> 17) * 2)) {
    s16 *e = &chunks[0][next & 0x1FFFF];
    u32 at = *e > 0 ? (u32)BLOCK(*e) - (u32)cache_oldest : 0;
    if(at != 4 && at != 12) continue;	/* it was dropped before */
    if((u32)cache_oldest + at >= cache_free) break;	/* only this word is in this part */
    *e = 0;
    forgotten(e);
  }
  for(int i = 0; i < JIT_CHUNKS; ++i) if(chunk_of[i] && !chunk_blocks[i]) {
    int t = chunk_of[i] - 1;
    for(int k = (table_key[t] & 7) * PARTS, end = k + PARTS; k < end; ++k)
      if(SPARSE[t][k % PARTS] == (u32)chunks[i] - k * CHUNK * 2) SPARSE[t][k % PARTS] = (u32)jit_no_chunk - k * CHUNK * 2;
    chunk_of[i] = 0;
  }
  cache_old = 1;
  ++jit_generation;
}
#endif

static u32 translate(u16 pc, u32 tab)
{
  int page = pc >> 13, bank = g_mprmap_val[page], end;
  if(!tab) return 0;
  if(tab == 2) {
    /* First visit to this bank: only count. */
#if PARKS
    if(IS_RAM(bank)) {
      if(unpark(bank)) {
        stale = 0;
        if(JIDX[bank * 8 + page]) return 0;	/* found there from now on */
      } else if(stale) {
        stale = 0;
        if(g_cpu.frames - load_frame < PARK_FRAMES) {
          jit_flush();
          return 0;
        }
      }
    }
    int t = new_table();
#elif PCE_CD_MEMORY == 2
    int t = new_table();
#else
    if(tables_used == JIT_TABLES) jit_flush();
    int t = tables_used++;
#endif
#if PCE_CD_MEMORY == 2
    wary[t] = 0;
#endif
    clear_table(t, page);
    table_key[t] = bank * 8 + page;
    JIDX[bank * 8 + page] = t + 1;
    JTAB[page] = TABLE_BASE(t, page);
#if JIT_SPARSE
    new_chunk(t, pc);
#else
    *entry_at(JTAB[page], pc) = -10;
#endif
    return 0;
  }
  s16 *e = entry_at(tab, pc);
#if JIT_SPARSE
  if(NO_CHUNK(e)) {
    new_chunk(JIDX[bank * 8 + page] - 1, pc);
    return 0;
  }
#endif
  if(*e > 0) return (u32)BLOCK(*e);
  /* Without a VBlank interrupt, the guest goes on after its frame and does not get to another one. It has no
   * time to keep then, and would be interpreted until it turns the interrupt on. */
  if(budget_frame != g_cpu.frames || (!budget && g_cpu.frame_left <= 0)) {
    budget_frame = g_cpu.frames;
    budget = JIT_BLOCKS_PER_FRAME;
  }
  if(!budget) return 0;
  --budget;

#if JIT_FLUSH_EVERY
  static int made;
  if(++made >= JIT_FLUSH_EVERY) {
    made = 0;
    jit_flush();
    return 0;
  }
#endif
#if WORK_CODE
  block_work = page == 1;
  if(block_work && (pc & 0x1FFF) < 0x200) {	/* zero page and stack */
    *e = -9;
    return 0;
  }
#endif
  /* The largest block fits in 4 KiB. */
  if((u32)cache_pos > cache_free - 0x1000) {
#if JIT_SPARSE
    make_room();
#else
    jit_flush();
#endif
    return 0;
  }

  block_pc = pc;
  block_page = page;
  block_bank = bank;
  block_code = g_hwmap[bank];
  block_ram = IS_RAM(bank);
#if PCE_CD_MEMORY
  ram_exists = IS_RAM(RAM_FIRST);
  far_block = pc;
  far_first = far_count;
  block_marks = block_ram ? marked_twice[bank - RAM_FIRST] : block_work ? marked_twice[RAM_BANKS] : 0;
#endif
#if PCE_CD_MEMORY == 2
  block_assumes = 0;
  block_wary = wary[JIDX[bank * 8 + page] - 1];
#endif
  u32 start = (u32)cache_pos;
  int n = decode(pc, &end);
#if JIT_AHEAD
  for(int i = 0; i < 8; ++i) banks[i] = banks_known && i >= 2 ? banks_known[i - 2] : g_mprmap_val[i];
#endif
  if(!n) {
    *e = -9;
    mark_next(pc);
    return 0;
  }
  if(fixed_bank == -1 && !IS_RAM(g_mprmap_val[7])) fixed_bank = g_mprmap_val[7];
  lz = block_work ? 0 : lz_at(pc);
  if(block_work) kernel = NULL;
  else kernel_at(n);
  const int entry = lz || kernel || block_work ? 0 : 4;	/* after the call to rt_bail */
  out = place(cache_pos, entry);
  *e = (out + entry - jit_cache) / UNIT;
  emit_block(n, end);
  if(copies_to_vdc(n)) {
    u32 from = (u32)place(cache_pos, entry), size = (u32)out - from;
    u32 at = clear_of_hot(from, size);
    if(at != from && at + size < cache_free) {
#if JIT_SPARSE
      *(u32*)(cache_pos - 2) = (u32)(e - &chunks[0][0]) | (at - (u32)cache_pos) / 2 << 17;	/* to the real one */
#endif
      cache_pos = (u16*)at;
      out = place(cache_pos, entry);
      start = at;
      *e = (out + entry - jit_cache) / UNIT;
#if JIT_AHEAD
      for(int i = 2; i < 8; ++i) banks[i] = banks_known ? banks_known[i - 2] : g_mprmap_val[i];
#endif
      emit_block(n, end);
    }
  }
#if JIT_SPARSE
  u32 *head = (u32*)(cache_pos - 2);
#endif
  cache_pos = (u16*)(((u32)(out + NEXT_ROOM / 2) + 7) & ~7);
#if !DET
  late_done = late_in;
#endif
#if JIT_SPARSE
  *head = (u32)(e - &chunks[0][0]) | ((u32)(cache_pos - 2) - (u32)head) / 2 << 17;
  ++chunk_blocks[(u32)(e - &chunks[0][0]) / CHUNK];
#endif
  if(end == END_INTERP) mark_next(ins[n].pc);
#if PCE_CD_MEMORY == 2
  assumes[JIDX[bank * 8 + page] - 1] |= block_assumes;
#endif

#if PCE_CD_MEMORY
  if(block_ram) {
    /* Include the instruction the block stopped at. */
    int from = pc & 0x1FFF, to = (ins[n].pc & 0x1FFF) + 1;
    if(to < from) to = 0x2000;
    cover(from, to);
    for(const Ins *c = ins; c < ins + n; ++c) if(c->kind == CALL) {
      depends_far(bank, c->target & 0x1FFF, c[c->imm].pc & 0x1FFF);
      cover(c->target & 0x1FFF, (c[c->imm].pc & 0x1FFF) + 1);
    }
#if JIT_EXIT_FLAGS
    for(int k = 0; k < nsub; ++k) {
      depends_far(bank, sub_from[k], sub_to[k]);
      cover(sub_from[k], sub_to[k] + 1);
    }
#endif
    if(!bank_protected[bank]) {
      bank_protected[bank] = 1;
      for(int i = 0; i < 8; ++i) if(g_mprmap_val[i] == bank) update_page(i);
    }
  }
#endif
  cache_old = 0;
  clear_icache();
  return (u32)BLOCK(*e);
}

#if JIT_AHEAD
static void map_page(int page, int bank)
{
  if(g_mprmap_val[page] == bank) return;
  g_mprmap_val[page] = bank;
  g_mprmap[page] = g_hwmap[bank];
  g_mpr_write[page] = g_hw_write[bank];
  jit_update(page);
}

/* The guest waits for its VBlank: translate what it may need next, as long as no
 * block can take past it. */
void jit_ahead(void)
{
  int end = *(volatile s16*)LOW_RP_BASE + 0x40 + (vdc_regbuf[13] & 0x1FF);
  u8 mapped[8];
  if(!mode_ok || coming_in == coming_out) return;
  for(int i = 2; i < 7; ++i) mapped[i] = g_mprmap_val[i];
  while(coming_in != coming_out && g_cpu.frame_ready) {
    int left = end - (in16(0x300) >> 5 & 0x1FF);
    if(left < 0) left += 263;
    /* Much of it is never used, so leave room for the rest. */
    if(left < 48 || (u32)cache_pos > (u32)jit_cache + JIT_CACHE_SIZE - JIT_CACHE_SIZE / 4) break;
    Coming c = coming[coming_out++ % JIT_AHEAD];
    u16 pc = c.pc;
    int page = pc >> 13, bank = c.bank[page - 2], n = JIDX[bank * 8 + page];
    if(page == 7 && g_mprmap_val[7] != bank) continue;
    if(n ? jit_tables[n - 1][pc & 0x1FFF] > 0 || jit_tables[n - 1][pc & 0x1FFF] == -9
         : tables_used > JIT_TABLES - 4 && !PARKS) continue;
    /* Free memory is no code: $FF is a branch, and following it to the next ones filled half of the cache in Valis. */
    const u8 *code = g_hwmap[bank] + (pc & 0x1FFF);
    if((op_class[*code] & OP_LEN) > 1 && (pc & 0x1FFF) < 0x1FFE && code[1] == *code && code[2] == *code) continue;
    /* Those of the pages with I/O stay */
    for(int i = 2; i < 7; ++i)
      if(c.bank[i - 2] != NO_BANK && g_mprmap_val[i] != 0xFF) map_page(i, c.bank[i - 2]);
    if(!mode_ok || g_mprmap_val[page] != bank) continue;
    banks_known = c.bank;
    budget_frame = g_cpu.frames;
    budget = 2;
    if(!n) translate(pc, JTAB[page]);	/* makes the table */
    translate(pc, JTAB[page]);
    banks_known = 0;
  }
  for(int i = 2; i < 7; ++i) map_page(i, mapped[i]);
}
#else
void jit_ahead(void) {}
#endif

/* ---- wait loops with calls ---- */

/* Loops that wait for the CD or a button often call subroutines, which store
 * to memory. Try one iteration without touching anything. If it leaves all
 * registers and all memory as they are, so will the others until the next
 * event. Stores go to a log, as the stack may change on the way. */
#define TRY_INS 80
#define TRY_LOG 24
/* See the end of try_loop. Only the Super CD build has it, as no game for the Arcade Card needs it. */
#define TRY_TWICE (PCE_CD_MEMORY == 1 && !DET)
#ifndef IDLE_BACKOFF
#define IDLE_BACKOFF 16	/* a power of 2 */
#endif
static struct { u16 adr; u8 val; } wlog[TRY_LOG];
static int nlog, logged_code, try_bad;
/* An interrupt since the last iteration leaves other bytes below the stack pointer
 * than the loop does. The loop writes them again before it reads them, so that is
 * no change. They have to be written if an iteration is skipped, see put_stack. */
static int stack_differs;
static const Lines *try_lines;	/* the loop must not touch what this handler writes */

#define DEAD_STACK(a) ((a) >> 8 == 0x21 && ((a) & 0xFF) <= g_cpu.s)

static int line_variable(u16 a)
{
  const Lines *l = try_lines;
#define WORD(v) ((u16)(a - (v)) < 2)
  return a == l->wait || a == l->status || a == l->index || WORD(l->line) || WORD(l->bxr) || WORD(l->rcr)
    || (a >> 13 != 1 && g_mprmap_val[a >> 13] == 0xF8);
#undef WORD
}

static u8 try_read(u16 a)
{
  for(int i = 0; i < nlog; ++i) if(wlog[i].adr == a) return wlog[i].val;
  if(DEAD_STACK(a) || (try_lines && line_variable(a))) try_bad = 1;
  u8 *p = g_mprmap[a >> 13];
  if(p) return p[a & 0x1FFF];
  /* The bus phase of the CD drive only changes on a write to it or between
   * runs of the core. */
  if((a & 0x1FFF) == 0x1800 && g_cd_mode) return ext1_io_r(0, 0, 0);
  try_bad = 1;
  return 0;
}

static u8 try_fetch(u16 a)
{
  u8 *p = g_mprmap[a >> 13];
  if(logged_code || !p) return try_read(a);
  return p[a & 0x1FFF];
}

static void try_write(u16 a, u8 v)
{
  int i = 0;
  while(i < nlog && wlog[i].adr != a) ++i;
  /* A page mapped twice would get past the log. */
  if(i == TRY_LOG || !g_mprmap[a >> 13] || (a >> 13 != 1 && g_mprmap_val[a >> 13] == 0xF8)
     || (try_lines && line_variable(a))) {
    try_bad = 1;
    return;
  }
  if(i == nlog) wlog[nlog++].adr = a;
  wlog[i].val = v;
  if(a >> 13 != 1) logged_code = 1;
}

/* Cycles of one iteration of the loop at start, or 0 if it does something. */
static int try_loop(u16 start)
{
  u8 a = g_cpu.a, x = g_cpu.x, y = g_cpu.y, s = g_cpu.s;
  int c = g_cpu.p & 1, z = !(g_cpu.p & PFLG_Z), n = g_cpu.p & PFLG_N, v = g_cpu.p & PFLG_V;
  int cost = 0;
  u16 pc = start;
  nlog = logged_code = try_bad = stack_differs = 0;
#if TRY_TWICE
  u8 a0 = a, x0 = x, y0 = y, p0 = g_cpu.p;
  int again = try_lines != 0;
#endif
#define NZ8(r) (z = n = (r))
#define PUSH(b) (try_write(0x2100 | s, (b)), --s)
#define PULL() (++s, try_read(0x2100 | s))
  for(int count = 0; count < TRY_INS && !try_bad; ++count) {
    int op = try_fetch(pc), kind = optab[op][0], mode = optab[op][1], len = modelen[mode];
    u8 b1 = len > 1 ? try_fetch(pc + 1) : 0, b2 = len > 2 ? try_fetch(pc + 2) : 0, m;
    u16 at = 0, next = pc + len;
#if CD_GAMES
    /* Nearly all games wait for the end of a song with this call. */
    if(op == BIOS_OPCODE) {
      if(g_mprmap_val[pc >> 13] || !g_cd_mode || try_fetch(pc + 1) != BIOS_CD_STAT || a) return 0;
      NZ8(a = ext1_io_r(0, 0, 0) & 0x80);
      c = 1;
      cost += BIOS_STAT_CYCLES;
      pc += 2;
      continue;
    }
#endif
    int take = 0;
    cost -= cpu_tbl_base[op] >> 24;
    switch(mode) {
    case IMP: case IM: case REL: break;
    case ZP: case ZPREL: at = 0x2000 | b1; break;
    case ZPX: at = 0x2000 | (u8)(b1 + x); break;
    case ZPY: at = 0x2000 | (u8)(b1 + y); break;
    case IND: case IY:
      at = try_read(0x2000 | b1) | try_read(0x2000 | (u8)(b1 + 1)) << 8;
      if(mode == IY) at += y;
      break;
    case AB: at = b1 | b2 << 8; break;
    case ABX: at = (b1 | b2 << 8) + x; break;
    case ABY: at = (b1 | b2 << 8) + y; break;
    default: return 0;
    }
#define OPERAND (mode == IM ? b1 : try_read(at))
    switch(kind) {
    case LDA: a = OPERAND; NZ8(a); break;
    case LDX: x = OPERAND; NZ8(x); break;
    case LDY: y = OPERAND; NZ8(y); break;
    case STA: try_write(at, a); break;
    case STX: try_write(at, x); break;
    case STY: try_write(at, y); break;
    case STZ: try_write(at, 0); break;
    case AND: a &= OPERAND; NZ8(a); break;
    case ORA: a |= OPERAND; NZ8(a); break;
    case EOR: a ^= OPERAND; NZ8(a); break;
    case CMP: case CPX: case CPY: {
      u8 r = kind == CMP ? a : kind == CPX ? x : y;
      m = OPERAND;
      c = r >= m;
      NZ8((u8)(r - m));
      break;
    }
    case ADC: case SBC: {
      m = OPERAND;
      if(kind == SBC) m ^= 0xFF;
      int r = a + m + c;
      v = (a ^ r) & (m ^ r) & 0x80;
      c = r >> 8;
      a = r;
      NZ8(a);
      break;
    }
    case BIT: m = OPERAND; z = a & m; n = m; v = m & 0x40; break;
    case ASL: case LSR: case ROL: case ROR: case INC: case DEC: {
      m = mode == IMP ? a : try_read(at);
      int old = c;
      if(kind == ASL || kind == ROL) {
        c = m >> 7;
        m = m << 1 | (kind == ROL && old);
      } else if(kind == LSR || kind == ROR) {
        c = m & 1;
        m = m >> 1 | (kind == ROR ? old << 7 : 0);
      } else m += kind == INC ? 1 : -1;
      if(mode == IMP) a = m;
      else try_write(at, m);
      NZ8(m);
      break;
    }
    case RMB: try_write(at, try_read(at) & ~(1 << (op >> 4))); break;
    case SMB: try_write(at, try_read(at) | 1 << (op >> 4 & 7)); break;
    case BBR: take = !(try_read(at) >> (op >> 4) & 1); break;
    case BBS: take = try_read(at) >> (op >> 4 & 7) & 1; break;
    case BPL: take = !(n & 0x80); break;
    case BMI: take = n & 0x80; break;
    case BVC: take = !v; break;
    case BVS: take = v; break;
    case BCC: take = !c; break;
    case BCS: take = c; break;
    case BNE: take = z; break;
    case BEQ: take = !z; break;
    case BRA: next += (s8)b1; break;
    case BSR: case JSR:
      --next;
      PUSH(next >> 8);
      PUSH(next);
      next = kind == JSR ? at : (u16)(next + 1 + (s8)b1);
      break;
    case JMP: next = at; break;
    case RTS:
      next = PULL();
      next |= PULL() << 8;
      ++next;
      break;
    case PHA: PUSH(a); break;
    case PHX: PUSH(x); break;
    case PHY: PUSH(y); break;
    case PLA: a = PULL(); NZ8(a); break;
    case PLX: x = PULL(); NZ8(x); break;
    case PLY: y = PULL(); NZ8(y); break;
    case CLC: c = 0; break;
    case SEC: c = 1; break;
    case CLV: v = 0; break;
    case CLA: a = 0; break;
    case CLX: x = 0; break;
    case CLY: y = 0; break;
    case INX: ++x; NZ8(x); break;
    case INY: ++y; NZ8(y); break;
    case DEX: --x; NZ8(x); break;
    case DEY: --y; NZ8(y); break;
    case TXA: a = x; NZ8(a); break;
    case TYA: a = y; NZ8(a); break;
    case TAX: x = a; NZ8(x); break;
    case TAY: y = a; NZ8(y); break;
    case SAX: m = a; a = x; x = m; break;
    case SAY: m = a; a = y; y = m; break;
    case SXY: m = x; x = y; y = m; break;
    case NOP: break;
    default: return 0;
    }
    if(take) {
      next += (s8)(mode == ZPREL ? b2 : b1);
      cost += 2;
    }
    pc = next;
    if(pc == start) {
#if TRY_TWICE
      if(try_bad || s != g_cpu.s) return 0;
      int same = a == a0 && x == x0 && y == y0 && c == (p0 & 1) && !z == !!(p0 & PFLG_Z)
        && !(n & 0x80) == !(p0 & PFLG_N) && !v == !(p0 & PFLG_V);
      if(!same && !again) return 0;
#else
      if(try_bad || a != g_cpu.a || x != g_cpu.x || y != g_cpu.y || s != g_cpu.s
         || c != (g_cpu.p & 1) || !z != !!(g_cpu.p & PFLG_Z)
         || !(n & 0x80) != !(g_cpu.p & PFLG_N) || !v != !(g_cpu.p & PFLG_V)) return 0;
#endif
      for(int i = 0; i < nlog; ++i)
        if(g_mprmap[wlog[i].adr >> 13][wlog[i].adr & 0x1FFF] != wlog[i].val) {
          if(!DEAD_STACK(wlog[i].adr)) return 0;
          stack_differs = 1;
        }
#if TRY_TWICE
      if(same) return cost;
      /* Registers that the loop sets before it reads them can hold anything on the way in, and
       * translated code may never store them (see needed_at). For jit_lines it is enough that
       * nothing changes from the second iteration on. */
      again = 0;
      a0 = a;
      x0 = x;
      y0 = y;
      p0 = c | (z ? 0 : PFLG_Z) | (n & PFLG_N) | (v ? PFLG_V : 0);
#else
      return cost;
#endif
    }
  }
  return 0;
}

static void put_stack(void)
{
  for(int i = 0; i < nlog; ++i) if(DEAD_STACK(wlog[i].adr)) g_cpuram[wlog[i].adr & 0x1FFF] = wlog[i].val;
}

/* Called by _rt_idle_call with the registers in g_cpu. Returns the new
 * countdown. Loops that do work are tried less and less often. */
s32 jit_idle_call(s32 left, s16 *data)
{
  data[1] = 1;
  if(left <= 0) return left;
#if !DET
  /* Time runs freely now unless idle_spend can wait. */
  if(g_cpu.frame_left <= 0 && !g_cpu.frame_ready) {
    data[1] = 8;
    return left;
  }
#endif
  int cost = try_loop(data[0]);
  if(!cost) {
    if(data[2] < 256) data[2] *= IDLE_BACKOFF;
    else if(++data[2] == 260) {
      /* It works. Branch over the call and its data from now on. */
      data[-2] = 0x8000 | (CC_ALWAYS << 9) | 10;
      clear_icache();
    }
    data[1] = data[2];
    return left;
  }
  data[2] = 1;
  if(stack_differs && (!DET || left > cost)) put_stack();
#if DET
  return idle_spend(left, cost, 0, g_cpu.p);
#else
  /* Take the event on time and at the start of the loop, where jit_lines can tell that
   * the guest is waiting. */
  left = idle_spend(left, cost, 0, g_cpu.p);
  return g_cpu.frame_left > 0 && left > 0 ? 0 : left;
#endif
}

/* ---- raster interrupt on every line ---- */

/* The handler described by lines[n], called at its start with the registers in g_cpu.
 * If the guest was in a wait loop, the interrupts of the following lines
 * are done here as well, up to the next event of another kind. Returns the new
 * countdown at the RTI, or NOT_LINES if the translated code has to do it. */
#define NOT_LINES ((s32)0x80000000)
#define IRQ_COST 8
#define LINE_CYCLES 455
#define M(a) (*(volatile u8*)(u32)(a))	/* work RAM is at its guest address */
#define M16(a) (M(a) | M((a) + 1) << 8)

static inline void put_m16(u16 a, int v)
{
  M(a) = v;
  M(a + 1) = v >> 8;
}

/* Reading the status takes the interrupt back. A VBlank might have
 * arrived since the initial status check. */
#define TAKE_RASTER() do { \
  u32 psw; \
  __asm__ volatile("stsr psw, %0\n\tori 0x1000, %0, r10\n\tldsr r10, psw" : "=r"(psw) : : "r10", "memory"); \
  int now = vdc_flags == 4; \
  if(now) { \
    vdc_flags = 0; \
    g_cpu.irq_pend &= ~2; \
  } \
  __asm__ volatile("ldsr %0, psw" : : "r"(psw) : "memory"); \
  if(!now) return NOT_LINES; \
} while(0)

#if YUNA_LINES
/* Only these two waits stay unchanged across a run of empty lines. */
static int yuna_wait(u16 back)
{
  int page = back >> 13, offset = back & 0x1FFF;
  if(!IS_RAM(g_mprmap_val[page]) || offset > 0x1FFB) return 0;
  const u8 *p = g_mprmap[page] + offset;
  /* CMP $2241 / BEQ back, or BBS3 $43 to itself. */
  if(p[0] == 0xCD && p[1] == 0x41 && p[2] == 0x22 && p[3] == 0xF0 && p[4] == 0xFB
     && g_cpu.a == M(0x2241) && (M(0x2101 + g_cpu.s) & (PFLG_N | PFLG_Z | PFLG_C)) == (PFLG_Z | PFLG_C))
    return 9;
  if(p[0] == 0xBF && p[1] == 0x43 && p[2] == 0xFD && (M(0x2043) & 8)) return 8;
  return 0;
}

static s32 __attribute__((noinline)) yuna_lines(s32 left, int pc)
{
  /* IRQ and the System Card's BBS1 $F5 / JMP ($2202). */
  const int entry = IRQ_COST + 8 + 7;
  int stack = 0x2100 + g_cpu.s;
  if(vdc_flags != 4 || left <= 250 || g_cpu.frame_left <= 0 || g_cpu.s > 0xFC || g_cpu.s < 4 || (M(stack + 1) & (PFLG_I | PFLG_D | PFLG_T))
     || (M(0x20F5) & 0x42) != 0x42 || M16(0x2202) != pc || g_mprmap_val[7] != 0 || !g_cd_mode
     || (g_cpu.irq_mask & 2) || (g_cpu.irq_pend & ~g_cpu.irq_mask & 5)) return NOT_LINES;
  u8 *bank = g_mprmap[2];
  int period = yuna_wait(M16(stack + 2));
  if(!period) return NOT_LINES;
  int a = pc & 0x1FFF;
  int lo = ((bank[a + 0x55] | bank[a + 0x56] << 8) & 0x1FFF) + 0x75, hi = lo + 2;
  int rcr = bank[lo] | bank[hi] << 8;
  int at = M(0x2045), stop = 240, mask = M(0x2044);
  if(rcr != vdc_regbuf[6] || rcr < 0x40 || rcr >= 0x130) return NOT_LINES;
  /* A different block might still have either operand as a constant. */
  const u8 *map = code_map[g_mprmap_val[2] - RAM_FIRST];
  if((map[lo >> 3] & (1 << (lo & 7))) || (map[hi >> 3] & (1 << (hi & 7)))) return NOT_LINES;
  /* Through ST2: 46 to enter the subroutine, 84 to skip all eight
   * comparisons, 18 for the line counter, 11 for INC/BNE and 15 for ST0-2.
   * RTS through RTI takes another 36. */
  int cost = 210;
  for(int i = 0; i < 8; ++i) if(mask & (1 << i)) {
    int line = M(0x2046 + i);
    if(line >= at && line < stop) stop = line;
    cost += i == 7 ? 6 : 4;
  }
  if(at >= stop || LOW8(LOW_KICK)) return NOT_LINES;
  TAKE_RASTER();
  M(0x20F6) = 4;
  M(stack) = g_cpu.a;
  M(stack - 1) = g_cpu.x;
  M(stack - 2) = g_cpu.y;
  M(stack - 3) = (pc + 0x56) >> 8;
  M(stack - 4) = pc + 0x56;

  int span = g_cpu.span;
  ++at;
  vdc_regbuf[6] = ++rcr;
  left -= cost + (rcr == 256 ? 5 : 0);
  int cut = vdc_line_write(6, left + 36, 0, 0);
  if(cut > entry + 260 && left > cut && !LOW8(LOW_DUE) && !LOW8(LOW_KICK) && at < stop && rcr < 0x130) {
    /* Until the original deadline, leave time for the IRQ and a full
     * iteration of the wait. Each carry adds five cycles. */
    int n = 1 + (cut - entry - 260) / LINE_CYCLES;
    if(n > stop - at) n = stop - at;
    if(n > 0x130 - rcr) n = 0x130 - rcr;
    int elapsed = (n - 1) * LINE_CYCLES;
    int carry = rcr < 256 && rcr + n > 256 ? 5 : 0;
    /* The next interrupt is taken at the end of a wait iteration. Sum
     * only the cycles spent waiting to recover the phase on the last line. */
    int wait_cycles = left - cut + elapsed - (n - 1) * (entry + cost) - carry;
    int lag = (period - wait_cycles % period) % period;
    at += n;
    rcr += n;
    /* Restore the original deadline and schedule only the last write. */
    g_cpu.span = span;
    g_cpu.raster_left = 0x40000000;
    vdc_regbuf[6] = rcr;
    left = cut - elapsed - lag - entry - cost - (rcr == 256 ? 5 : 0);
    cut = vdc_line_write(6, left + 36, 0, 0);
  }
  if(cut < 0) {
    g_cpu.span -= left;
    left = 0;
  } else left -= cut;
  M(0x2045) = at;
  bank[lo] = rcr;
  bank[hi] = rcr >> 8;
  u8 select = M(0x20F7) & 0x1F;
  LOW8(LOW_VDC + 1) = select;
  out16(0x400, select);
  return left;
}
#endif

s32 jit_lines(s32 left, int n)
{
#if YUNA_LINES
  if(n >= LINE_HANDLERS) return yuna_lines(left, n);
#endif
  const Lines *l = &lines[n];
  const int longest = l->cost + l->cost_wrap + 5;	/* for a carry */
  u16 table = M16(l->table);
  const u8 *from = g_mprmap[table >> 13];
  if(vdc_flags != 4 || left <= longest || !from || (table & 0x1FFF) > 0x1F00 || g_cpu.s > 0xFC || !g_cpu.speed)
    return NOT_LINES;
  from += table & 0x1FFF;
#if !DET
  static int skip;	/* interrupts until the next look for a wait loop */
  int waiting = 0;
  if(skip) --skip;
  else if(!(g_cpu.irq_pend & ~g_cpu.irq_mask & 5) && !(g_cpu.irq_mask & 2)) {
    u16 frame = 0x2100 | g_cpu.s;
    u8 p = g_cpu.p;
    g_cpu.p = M(frame + 1);
    g_cpu.s += 3;
    try_lines = l;
    waiting = !(g_cpu.p & PFLG_I) && try_loop(M16(frame + 2));
    try_lines = 0;
    g_cpu.s -= 3;
    g_cpu.p = p;
    if(!waiting) skip = 31;
  }
  const s32 span = g_cpu.span;	/* up to the next event */
#endif
  TAKE_RASTER();

  for(;;) {
    int cost = l->cost, late = 0;
    M(l->wait) = 0;
    M(l->status) = 4;
    u8 y = M(l->index);
    int x = from[y];
    x |= from[++y] << 8;
    put_m16(l->bxr, x + M16(l->base));
    int line = M16(l->line);
    if(line >= M16(l->end)) {
      line = M16(l->start);
      put_m16(l->bxr, M16(l->base));
      late = l->cost_wrap;
    }
    put_m16(l->rcr, line);
    put_m16(l->line, line + 1);
    const int bxr = M16(l->bxr);
    const s32 at_rcr = left - l->cost_rcr - late;
    if((line & 0xFF) == 0xFF) late += 5;
    if(++y >= M(l->count)) y = 0;	/* takes as long as the branch */
    M(l->index) = y;
    vdc_regbuf[6] = line;
    vdc_regbuf[7] = bxr;
#if DET
    (void)at_rcr;
    out16(0x400, 6);
    out16(0x404, line);
    out16(0x400, 7);
    out16(0x404, bxr);
    left -= cost + late;
    break;
#else
    s32 cut = vdc_line_write(6, at_rcr, 0, 0);
    if(cut < 0) {	/* the next one is due already */
      vdc_line_write(7, left - l->cost_bxr - late, 0, 0);
      left -= cost + late;
      g_cpu.span -= left;
      left = 0;
      break;
    }
    left -= cut;
    vdc_line_write(7, left - l->cost_bxr - late, 0, 0);
    left -= cost + late;
    if(!waiting || LOW8(LOW_KICK) || LOW8(LOW_DUE) || g_cpu.span != g_cpu.raster_left) break;
    s32 next = span - g_cpu.raster_left;	/* countdown at the next interrupt */
    if(left < 0) next += left;
    next -= IRQ_COST;
    if(next <= longest) break;
    /* All but the last of the lines before that event */
    int many = (next - longest - 1) / LINE_CYCLES, to_end = M16(l->end) - M16(l->line);
    if(many > to_end) many = to_end;
    if(many > 0) {
      many = vdc_line_run(span - next + l->cost_bxr, M16(l->line), many, from, &M(l->index), M(l->count), M16(l->base));
      put_m16(l->line, M16(l->line) + many);
      next -= many * LINE_CYCLES;
    }
    g_cpu.raster_left = 0x40000000;	/* as cpu_event does */
    g_cpu.span = span;
    left = next;
#endif
  }
  u8 select = M(l->select) & 0x1F;
  ((volatile u8*)&vdc_flags)[1] = select;	/* first, for the 7up handler */
  out16(0x400, select);
  return left;
}
