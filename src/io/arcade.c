/* Arcade Card: 2 MiB behind four ports with address registers at $1A00-$1A3F, which
 * banks $40-$43 repeat all over, and a 32-bit shifter.
 *
 * The PC-FX has 2 MiB of main RAM, and the emulator needs about half. So the pages of
 * the card are spread: main RAM including the space of the HuCard, which nobody
 * needs once a CD was chosen, then KING RAM and the VRAM of 7up-B. The latter are
 * reached through ports. */
#include "top.h"
#include "cdmem.h"
#include "low.h"

#if PCE_CD_MEMORY == 2

#define PAGE_SIZE 0x2000
#define PAGES 256
#define MAIN_PAGES (ARCADE_MAIN / PAGE_SIZE)
extern u8 arcade_main[], arcade_main_end[], g_tmprom[];	/* in rom/tmprom.S */

/* Main RAM: the address. KRAM: IN_KRAM | word address with the page in bit 31, as the
 * KING wants it. 7up-B: IN_7UP | word address. */
#define IN_KRAM 0x40000000
#define IN_7UP 0x20000000
#define arcade_pages ((u32*)LOW_AC_PAGES)	/* also in ext2.S, as are the ports */

typedef struct {
  u32 base;	/* 24 bits */
  u16 offset, step;
  u8 control;
} Port;
Port arcade_ports[4];
static u32 latch;
static u8 shift, rotate;

/* What cdrom.c, ui.c and backdrop.c leave of KRAM, in words */
static const struct { u32 from, to; } kram[] = {
  {0x80000000, 0x80040000}, {0x4000, ARCADE_SCRATCH}, {ARCADE_SCRATCH_END, ARCADE_ADPCM}, {0, ARCADE_TEXT}};

static void forget(void);

void arcade_init(void)
{
  int n = 0;
  for(u8 *p = arcade_main; p + PAGE_SIZE <= arcade_main_end; p += PAGE_SIZE) arcade_pages[n++] = (u32)p;
  for(u8 *p = g_tmprom; n < MAIN_PAGES; p += PAGE_SIZE) arcade_pages[n++] = (u32)p;
  for(u32 i = 0; i < sizeof(kram) / sizeof(kram[0]); ++i)
    for(u32 a = kram[i].from; a != kram[i].to; a += PAGE_SIZE / 2) arcade_pages[n++] = IN_KRAM | a;
  for(u32 a = 0; a < 0x10000; a += PAGE_SIZE / 2) arcade_pages[n++] = IN_7UP | a;
  /* n is PAGES now, see ARCADE_MAIN. */
  forget();
}

void arcade_reset(void)
{
  fill32(arcade_ports, 0, sizeof(arcade_ports));
  latch = shift = rotate = 0;
  forget();
}

/* Interrupts must be off for these two, since the debugger uses the KING. */
static void read_from(u32 at)
{
  if(at & IN_KRAM) king_set_kram_read(at & ~IN_KRAM, 1);
  else {
    out16(0x500, 1);
    out16(0x504, at);
    out16(0x500, 2);
  }
}

static void write_from(u32 at)
{
  if(at & IN_KRAM) king_set_kram_write(at & ~IN_KRAM, 1);
  else {
    out16(0x500, 0);
    out16(0x504, at);
    out16(0x500, 2);
  }
}

static inline u32 read_word(u32 at) { return at & IN_KRAM ? king_kram_read() : in16(0x504); }

static inline void write_word(u32 at, u32 v)
{
  if(at & IN_KRAM) king_kram_write(v);
  else out16(0x504, v);
}

#define MAIN(p) ((p) < IN_7UP)
#define WORD_AT(p, a) ((p) + (((a) & (PAGE_SIZE - 1)) >> 1))

/* KRAM and 7up-B only take words, but games write and read bytes in a row. So the byte for an even address waits here for
 * the next one, and the last word that was read stays. Everything that uses this memory has to call settle first, and all that
 * writes to it forgets the word. */
#define NOWHERE ~0u
#define half_at (((u32*)LOW_AC_HALF)[0])	/* address and value of the byte, also in ext2.S */
#define half (((u32*)LOW_AC_HALF)[1])
#define seen_at (((u32*)LOW_AC_HALF)[2])	/* address of the word and its value */
#define seen (((u32*)LOW_AC_HALF)[3])

static u32 get_word(u32 a)
{
  u32 p = WORD_AT(arcade_pages[a / PAGE_SIZE % PAGES], a);
  int irq = irq_disable();
  read_from(p);
  u32 w = read_word(p);
  irq_restore(irq);
  return w;
}

static void put_word(u32 a, u32 v)
{
  u32 p = WORD_AT(arcade_pages[a / PAGE_SIZE % PAGES], a);
  int irq = irq_disable();
  write_from(p);
  write_word(p, v);
  irq_restore(irq);
}

static void forget(void) { half_at = seen_at = NOWHERE; }

static void settle(void)
{
  u32 a = half_at;
  if(a == NOWHERE) return;
  half_at = NOWHERE;
  put_word(a, (get_word(a) & 0xFF00) | half);
}

/* The same as the next two for addresses that are not in main RAM. ext2.S calls them, too. */
u8 arcade_far_read(u32 a)
{
  a &= 0x1FFFFF;
  if((a & ~1) != seen_at) {
    settle();
    seen = get_word(a);
    seen_at = a & ~1;
  }
  return a & 1 ? seen >> 8 : seen;
}

void arcade_far_write(u32 a, u8 v)
{
  a &= 0x1FFFFF;
  seen_at = NOWHERE;
  if(!(a & 1)) {
    if(half_at != a) settle();
    half_at = a;
    half = v;
  } else if(half_at == a - 1) {
    half_at = NOWHERE;
    put_word(a, half | v << 8);
  } else {
    settle();
    put_word(a, (get_word(a) & 0xFF) | v << 8);
  }
}

u8 arcade_ram_read(u32 a)
{
  u32 p = arcade_pages[a / PAGE_SIZE % PAGES];
  return MAIN(p) ? ((u8*)p)[a % PAGE_SIZE] : arcade_far_read(a);
}

void arcade_ram_write(u32 a, u8 v)
{
  u32 p = arcade_pages[a / PAGE_SIZE % PAGES];
  if(MAIN(p)) {
    ((u8*)p)[a % PAGE_SIZE] = v;
    return;
  }
  arcade_far_write(a, v);
}

static inline u32 address(const Port *p)
{
  u32 a = p->base;
  if(p->control & 2) a += p->offset + (p->control & 8 ? 0xFF0000 : 0);
  return a & 0x1FFFFF;
}

static inline void advance(Port *p, u32 n)
{
  if(!(p->control & 1)) return;
  if(p->control & 0x10) p->base = (p->base + p->step * n) & 0xFFFFFF;
  else p->offset += p->step * n;
}

static void add_offset(Port *p, int when)
{
  if((p->control & 0x60) == when)
    p->base = (p->base + p->offset + (p->control & 8 ? 0xFF0000 : 0)) & 0xFFFFFF;
}

/* adr: the lower 8 bits */
u8 arcade_r(u32 adr)
{
  if(adr < 0x80) {
    Port *p = &arcade_ports[adr >> 4 & 3];
    switch(adr & 15) {
    case 0: case 1: {
      u8 v = arcade_ram_read(address(p));
      advance(p, 1);
      return v;
    }
    case 2: return p->base;
    case 3: return p->base >> 8;
    case 4: return p->base >> 16;
    case 5: return p->offset;
    case 6: return p->offset >> 8;
    case 7: return p->step;
    case 8: return p->step >> 8;
    case 9: return p->control;
    }
  } else if(adr >= 0xE0) switch(adr & 31) {
  case 0: case 1: case 2: case 3: return latch >> (adr & 3) * 8;
  case 4: return shift;
  case 5: return rotate;
  case 28: case 29: return 0;
  case 30: return 0x10;	/* version */
  case 31: return 0x51;	/* the card is there */
  }
  return 0xFF;
}

void arcade_w(u32 adr, u8 v)
{
  if(adr < 0x80) {
    Port *p = &arcade_ports[adr >> 4 & 3];
    switch(adr & 15) {
    case 0: case 1:
      arcade_ram_write(address(p), v);
      advance(p, 1);
      break;
    case 2: p->base = (p->base & 0xFFFF00) | v; break;
    case 3: p->base = (p->base & 0xFF00FF) | v << 8; break;
    case 4: p->base = (p->base & 0x00FFFF) | v << 16; break;
    case 5:
      p->offset = (p->offset & 0xFF00) | v;
      add_offset(p, 0x20);
      break;
    case 6:
      p->offset = (p->offset & 0xFF) | v << 8;
      add_offset(p, 0x40);
      break;
    case 7: p->step = (p->step & 0xFF00) | v; break;
    case 8: p->step = (p->step & 0xFF) | v << 8; break;
    case 9: p->control = v & 0x7F; break;
    case 10: add_offset(p, 0x60); break;
    }
  } else if(adr >= 0xE0) switch(adr & 31) {
  case 0: case 1: case 2: case 3: {
    int s = (adr & 3) * 8;
    latch = (latch & ~(0xFFu << s)) | (u32)v << s;
    break;
  }
  case 4:	/* 1 to 7 left, 8 to 15 = 8 to 1 right */
    shift = v & 15;
    if(shift & 8) latch >>= 16 - shift;
    else latch <<= shift;
    break;
  case 5:
    rotate = v & 15;
    if(rotate) {
      int left = rotate & 8 ? 16 + rotate : rotate;
      latch = latch << left | latch >> (32 - left);
    }
    break;
  }
}

/* Block transfers. How many of n bytes through this port are in a row in one page? */
static u32 run(const Port *p, u32 a, u32 n)
{
  if((p->control & 1) && p->step == 1) {
    u32 room = PAGE_SIZE - a % PAGE_SIZE;
    if((p->control & 0x12) == 2 && room > 0x10000u - p->offset) room = 0x10000 - p->offset;	/* it wraps */
    return n < room ? n : room;
  }
  return 1;
}

/* Interrupts are off for that many words at most. */
#define BURST 32

static void copy(u8 *to, const u8 *from, u32 n)
{
  typedef u32 __attribute__((may_alias)) Word;
  typedef u16 __attribute__((may_alias)) Half;
  u32 odd = (u32)to ^ (u32)from;
  if(!(odd & 1) && n > 8) {
    for(; (u32)to & (odd & 2 ? 1 : 3); --n) *to++ = *from++;
    if(!(odd & 2)) for(; n >= 16; n -= 16, to += 16, from += 16) {
      u32 a = ((const Word*)from)[0], b = ((const Word*)from)[1], c = ((const Word*)from)[2], d = ((const Word*)from)[3];
      ((Word*)to)[0] = a;
      ((Word*)to)[1] = b;
      ((Word*)to)[2] = c;
      ((Word*)to)[3] = d;
    }
    for(; n >= 2; n -= 2, to += 2, from += 2) *(Half*)to = *(const Half*)from;
  }
  while(n--) *to++ = *from++;
}

static void get(Port *p, u8 *to, u32 n)
{
  while(n) {
    u32 a = address(p), k = run(p, a, n), host = arcade_pages[a / PAGE_SIZE];
    if(MAIN(host)) {
      copy(to, (u8*)host + a % PAGE_SIZE, k);
    } else if(k < 2 || (a & 1)) {
      k = 1;
      *to = arcade_ram_read(a);
    } else {
      k = (k > 2 * BURST ? 2 * BURST : k) & ~1;
      host = WORD_AT(host, a);
      settle();
      int irq = irq_disable();
      read_from(host);
      for(u32 i = 0; i < k; i += 2) {
        u32 w = read_word(host);
        to[i] = w;
        to[i+1] = w >> 8;
      }
      irq_restore(irq);
    }
    advance(p, k);
    to += k;
    n -= k;
  }
}

static void put(Port *p, const u8 *from, u32 n)
{
  while(n) {
    u32 a = address(p), k = run(p, a, n), host = arcade_pages[a / PAGE_SIZE];
    if(MAIN(host)) {
      copy((u8*)host + a % PAGE_SIZE, from, k);
    } else if(k < 2 || (a & 1)) {
      k = 1;
      arcade_ram_write(a, *from);
    } else {
      k = (k > 2 * BURST ? 2 * BURST : k) & ~1;
      host = WORD_AT(host, a);
      settle();
      seen_at = NOWHERE;
      int irq = irq_disable();
      write_from(host);
      for(u32 i = 0; i < k; i += 2) write_word(host, from[i] | from[i+1] << 8);
      irq_restore(irq);
    }
    advance(p, k);
    from += k;
    n -= k;
  }
}

void arcade_put(int port, const u8 *from, u32 n) { put(&arcade_ports[port], from, n); }

/* The port whose data register is at guest address a, and if it goes on in the next
 * bytes as well (span), or 0 */
static Port *data_port(u32 a, int span)
{
  u32 bank = g_mprmap_val[a >> 13], ofs = a & 0x1FFF;
  if((bank & 0xFC) == 0x40) return &arcade_ports[bank & 3];
  if(bank == 0xFF && (ofs & 0x1F80) == 0x1A00 && (ofs & 15) + span < 2) return &arcade_ports[ofs >> 4 & 3];
  return 0;
}

enum { TIA, TII, TIN, TAI };	/* as in cpu/asm/prims.inc.S */

/* Memory in one bank for n bytes from guest address a on, or 0 */
static u8 *direct(u8 *const *map, u32 a, u32 n)
{
  u8 *p = map[a >> 13];
  return p && (a & 0x1FFF) + n <= 0x2000 ? p + (a & 0x1FFF) : 0;
}

/* A block transfer in one page on each side, with a port of the card on either. Returns 0 if
 * it is something else, or one that is better done a byte at a time. test: only tell */
static int transfer(u32 from, u32 to, u32 n, int kind, int test)
{
  static u8 part[256] __attribute__((aligned(4)));
  Port *p;
  if(!g_mpr_write[to >> 13] && (p = data_port(to, kind != TIN))) {
    if(kind == TAI || (kind == TII && (g_mprmap_val[to >> 13] == 0xFF || (to & 0x1FFF) + n > 0x2000))) return 0;
    const u8 *src = direct(g_mprmap, from, n);
    if(!src) return 0;
    if(!test) put(p, src, n);
    return 1;
  }
  if(g_mprmap[from >> 13] || !(p = data_port(from, 1))) return 0;
  if(kind != TAI && (g_mprmap_val[from >> 13] == 0xFF || (from & 0x1FFF) + n > 0x2000)) return 0;
  u8 *dst = kind == TII || kind == TAI ? direct(g_mpr_write, to, n) : 0;
  if(dst) {
    if(!test) get(p, dst, n);
    return 1;
  }
  /* To VRAM */
  if(kind != TIA || (n & 1) || g_mprmap_val[to >> 13] != 0xFF || (to & 0x1FFF) != 2 || LOW8(LOW_VDC + 1) != 2) return 0;
  if(test) return 1;
  u16 *vdc = (u16*)LOW_VDC;
  while(n) {
    u32 k = n > sizeof(part) ? sizeof(part) : n, word = 0;
    const u8 *src = part;
    u32 a = address(p), host = arcade_pages[a / PAGE_SIZE];
    if(MAIN(host) && !(a & 3) && run(p, a, k) == k) {	/* most of them */
      src = (u8*)host + a % PAGE_SIZE;
      advance(p, k);
    } else get(p, part, k);
    u32 i = 0;
    for(; i + 4 <= k; i += 4) {
      word = *(const u32*)(src + i);
      out16(0x404, word);
      word >>= 16;
      out16(0x404, word);
    }
    if(i < k) {
      word = *(const u16*)(src + i);
      out16(0x404, word);
    }
    vdc[2] += vdc[1] * (k >> 1);	/* MAWR, see vdc.S */
    vdc[4] = word;
    n -= k;
  }
  return 1;
}

/* The same for any length: Sapphire copies 16 KB to VRAM through two pages. */
int arcade_block(u32 from, u32 to, u32 n, int kind)
{
  if(!n) return 0;
  for(int test = 1; test >= 0; --test) {
    u32 k;
    for(u32 done = 0; done < n; done += k) {
      u32 f = kind == TAI ? from : (from + done) & 0xFFFF, t = kind == TII || kind == TAI ? (to + done) & 0xFFFF : to;
      k = n - done;
      if(kind != TAI && k > 0x2000 - (f & 0x1FFF)) k = 0x2000 - (f & 0x1FFF);
      if((kind == TII || kind == TAI) && k > 0x2000 - (t & 0x1FFF)) k = 0x2000 - (t & 0x1FFF);
      if((done & 1) && (kind == TIA || kind == TAI)) return 0;	/* the other address is next */
      if(!transfer(f, t, k, kind, test)) return 0;
    }
  }
  /* Each access to the VDC takes a cycle more, see mem_block. */
  return kind == TIA && g_mprmap_val[to >> 13] == 0xFF && (to & 0x1FFF) == 2 ? 1 + n : 1;
}
#endif
