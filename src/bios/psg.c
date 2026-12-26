/* The sound driver of the CD BIOS (psg_bios): plays songs on the main track and sound
 * effects on the sub track, which takes channels from the former.
 *
 * All variables are where the System Card keeps them, $E6-$EB, $22D0-$22ED and one block
 * per track, since games look at some. The songs are read through the banks that the game
 * chose for pages 4 and 5. tests/psg.py compares the variables and what goes to the PSG
 * with a recording of the card.
 */
#include "top.h"
#include "cdmem.h"

#if CD_GAMES || defined(PSG_TEST)
#include "bios/psgdata.h"

#define Z(a) g_cpuram[a]
#define R(a) g_cpuram[(a) & 0x1FFF]

enum { BUSY = 0xE6, MODE = 0xE7 };	/* MODE: 1 = by VBlank, not timer, $80 = stopped */
enum {
  SONGS = 0x22D0, WAVES = 0x22D2, TEMPO = 0x22D4, ENVELOPE_TABLE = 0x22D5, FM_TABLE = 0x22D7, PE_TABLE = 0x22D9,
  DRUMS = 0x22DB, DELAY = 0x22DD, STOPPED = 0x22DE, TRACKS = 0x22DF, CHANNEL = 0x22E0, SONG = 0x22E1, SONG_WAVE = 0x22E2,
  BANKS = 0x22EB, SELECTED = 0x22ED
};
#define MAIN_STOPPED 0x80	/* in STOPPED. The low bits count DELAY. */
#define SUB_STOPPED 0x40
/* TRACKS: 0 = main only, 1 = sub only, others = both */

/* Variables of the main track, six bytes each for the channels. Those of the sub track follow. */
enum {
  AT = 0x22EE, OCTAVE = 0x22FA, NOTE = 0x2300, LENGTH = 0x230C, VOLUME = 0x2312, GATE = 0x2318, GATE_LEFT = 0x231E,
  LOOP = 0x2324, TRANSPOSE = 0x2330, UNIT = 0x2336, ENV = 0x233C, ENV_POS = 0x2348, LEVEL = 0x234E, RATE = 0x235A,
  RELEASE = 0x2366, ENV_LEFT = 0x2372, FM = 0x2378, FM_POS = 0x2384, FM_DELAY = 0x238A, FM_WAIT = 0x2390,
  FM_SCALE = 0x2396, PE = 0x239C, PE_POS = 0x23A8, PE_DELAY = 0x23AE, PE_WAIT = 0x23B4, DETUNE = 0x23BA,
  VOL_SLIDE = 0x23C0, VOL_PART = 0x23C6, RIGHT_SLIDE = 0x23CC, RIGHT_PART = 0x23D2, LEFT_SLIDE = 0x23D8,
  LEFT_PART = 0x23DE, SWEEP = 0x23E4, SWEPT = 0x23EA, SWEEP_TIME = 0x23F6, SWEEP_WAIT = 0x23FC, DRUM = 0x2402,
  STACK = 0x240E,
  /* From here on the sub track is a bit closer, since its stacks are smaller */
  KIND = 0x2456, PERIOD = 0x245C, OUT_VOLUME = 0x2468, PAN = 0x246E, WAVE = 0x2474, NOISE = 0x2476, ACTIVE = 0x247C,
  STATE = 0x2482, FADE = 0x2488, FADE_PART = 0x2489, FADED = 0x248A
};
#define SUB1 0x19D
#define SUB2 0x18B
#define SUB_ACTIVE (ACTIVE + SUB2)
/* KIND: number of bytes on the stack, and in the upper half 1 = drums, more = noise on channels 4 and 5
 * ACTIVE: 0 = no, 1 = yes, 2 = stop it, $FF = pausing
 * STATE: 0 = rest, 1 = on, $81 = released, 2 = starts, 3 = tied to the next note */

/* The track (0 = main, 1 = sub) and channel being worked on, and where their variables are. These are
 * parameters, not globals: a store of a byte might change a global, so all would be loaded again after each. */
#define ON const int sub, const int ch, u8 *const v1, u8 *const v2
#define THIS sub, ch, v1, v2
#define CHANNEL_IS(n) \
  const int ch = (n); \
  u8 *const v1 = &g_cpuram[(sub ? SUB1 : 0) + ch], *const v2 = &g_cpuram[(sub ? SUB2 : 0) + ch]; \
  (void)v1; (void)v2
#define V(a) (*((a) < KIND ? &v1[(a) & 0x1FFF] : &v2[(a) & 0x1FFF]))
/* Words have six low bytes, then six high ones. */
#define GET(a) (V(a) | V((a) + 6) << 8)
#define SET(a, v) do { u32 v_ = (v); V(a) = v_; V((a) + 6) = v_ >> 8; } while (0)
#define ONE(a) R((a) + (sub ? SUB2 : 0))	/* not for each channel */

#ifdef PSG_TEST
static void psg(int reg, u8 v) { bios_w8(0x1FE800 | reg, v); }
#else
static void psg(int reg, u8 v) { psg_io_w(reg, v); }	/* It leaves r20 alone, so there is no need for trap.S. */
#endif

static void pick(int channel)
{
  R(SELECTED) = channel;
  psg(0, channel);
}

static void silence(int channel)
{
  pick(channel);
  psg(4, 0);
}

/* A byte of the song */
static u8 get(u16 at)
{
  int page = at >> 13;
  if (page == 6) {	/* where the card has its tables */
    u32 i = at - ENVELOPES;
    return i < sizeof(envelopes) ? envelopes[i] : 0xFF;
  }
  const u8 *p = page == 4 || page == 5 ? g_hwmap[R(BANKS + page - 4)] : g_mprmap[page];
  return p ? p[at & 0x1FFF] : 0xFF;
}
static u16 word(u16 at) { return get(at) | get(at + 1) << 8; }
/* Word n of a table that variable a points to */
static u16 entry(int a, u8 n) { return word((R(a) | R(a + 1) << 8) + (u8)(n * 2)); }

static u16 envelope(u8 n)
{
  return n < 16 ? ENVELOPES + envelope_at[n] : entry(ENVELOPE_TABLE, n - 16);
}

static void set_tempo(u8 v) { R(TEMPO) = tempos[v < 35 ? 0 : v - 35]; }

/* ---- a new song ---- */

static void start_song(const int sub)
{
  static const u16 clear1[] = {
    GATE, VOLUME, FM_DELAY, PE_DELAY, FM_SCALE, DETUNE, SWEEP, SWEEP_TIME, TRANSPOSE, VOL_SLIDE, RIGHT_SLIDE,
    LEFT_SLIDE, UNIT, KIND, STATE};
  u8 n = R(SONG);
  if (n & 0x80)
    return;
  u16 at = entry(SONGS, n);
  u8 head = get(at), mask = head;	/* bit 7: for the sub track, 6: SONG_WAVE has the wave */
  if ((head >> 7) != sub)
    return;
  for (int c = 0; c < 6; ++c, mask >>= 1) {
    if (!(mask & 1))
      continue;
    CHANNEL_IS(c);
    V(ACTIVE) = 1;
    V(LENGTH) = 1;
    for (u32 i = 0; i < sizeof(clear1) / sizeof(clear1[0]); ++i)
      V(clear1[i]) = 0;
    SET(ENV, ENVELOPES);
    V(RELEASE + 6) = 0x84;
    V(OCTAVE) = 4;
    u16 from = word(at + 1);
    at += 2;
    SET(AT, from);
    SET(LOOP, from);
    if (ch >= 4)
      V(NOISE) = 0x80;
    V(WAVE) = head & 0x40 ? R(SONG_WAVE) : 0x80;
  }
  ONE(FADE) = 0;
  ONE(FADED) = 0;
  R(SONG) |= 0x80;
  if (sub)
    R(STOPPED) &= ~SUB_STOPPED;
  else
    R(STOPPED) = (R(STOPPED) & 0x70) | R(DELAY);
}

/* ---- commands of a song ---- */

static void set_stack(ON, int used) { V(KIND) = (V(KIND) & 0xF0) | (used & 15); }
#define STACKED (V(KIND) & 15)
/* The card gives each main channel 12 bytes and those of the sub track 9. */
static u8 *stack(ON) { return &R(sub ? 0x25AB + ch * 9 : STACK + ch * 12); }

static u8 magnitude(u8 v) { return v & 0x80 ? -v : v; }

/* Up to the next note or rest */
static void next_note(ON)
{
  if (--V(LENGTH))
    return;
  u16 at = GET(AT);
  u8 op, arg;
  while ((op = get(at++)) >= 0xD0) {
    arg = get(at);
    switch (op) {
    case 0xD0: V(UNIT) = arg & 15; ++at; break;
    case 0xD1: case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6: case 0xD7:
      V(OCTAVE) = op & 7;
      break;
    case 0xD8: ++V(OCTAVE); break;
    case 0xD9: --V(OCTAVE); break;
    case 0xDA: V(STATE) = 3; break;
    case 0xDB:	/* the sub track has no tempo, and takes the number for a command */
      if (!sub) {
        set_tempo(arg);
        ++at;
      }
      break;
    case 0xDC:
      V(VOLUME) = (arg & 31) - 31;
      V(VOL_SLIDE) = 0;
      ++at;
      break;
    case 0xDD:
      V(PAN) = arg;
      V(RIGHT_SLIDE) = V(LEFT_SLIDE) = 0;
      ++at;
      break;
    case 0xDE: V(GATE) = 7 - ((arg - 1) & 7); ++at; break;
    case 0xDF: {
      u8 v = V(VOLUME) + arg;
      V(VOLUME) = !(v & 0x80) ? 0 : v < 0xE1 ? 0xE1 : v;
      ++at;
      break;
    }
    case 0xE1: at = GET(LOOP); break;
    case 0xE2: SET(LOOP, at); break;
    case 0xE3: {	/* repeat: where to and how often */
      int n = STACKED;
      u8 *s = stack(THIS) + n;
      ++at;
      s[0] = at;
      s[1] = at >> 8;
      s[2] = arg ? arg : 2;
      set_stack(THIS, n + 3);
      break;
    }
    case 0xE4: {
      int n = STACKED;
      u8 *s = stack(THIS) + n - 3;
      if (--s[2])
        at = s[0] | s[1] << 8;
      else {
        s[2] = 1;	/* the card does not store the 0 */
        set_stack(THIS, n - 3);
      }
      break;
    }
    case 0xE5: V(WAVE) = arg; ++at; break;
    case 0xE6: {
      u16 e = envelope(arg);
      SET(RELEASE, 0);
      if (get(e) == 0xFB) {
        SET(RELEASE, word(e + 1));
        e += 3;
      }
      SET(ENV, e);
      V(ENV_LEFT) = V(LEVEL + 6) = 0;
      SET(RATE, 0);
      ++at;
      break;
    }
    case 0xE7: SET(FM, entry(FM_TABLE, arg)); V(FM_POS) = 0; ++at; break;
    case 0xE8: V(FM_DELAY) = arg; ++at; break;
    case 0xE9: V(FM_SCALE) = arg & 7; ++at; break;
    case 0xEA: SET(PE, entry(PE_TABLE, arg)); V(PE_POS) = 0; ++at; break;
    case 0xEB: V(PE_DELAY) = arg; ++at; break;
    case 0xEC: V(DETUNE) = arg; ++at; break;
    case 0xED: V(SWEEP) = arg; ++at; break;
    case 0xEE: V(SWEEP_TIME) = arg; ++at; break;
    case 0xEF: at = word(at); break;
    case 0xF0: {	/* call. The address is that of the operand. */
      int n = STACKED;
      u8 *s = stack(THIS) + n;
      s[0] = at;
      s[1] = at >> 8;
      set_stack(THIS, n + 2);
      at = word(at);
      break;
    }
    case 0xF1: {
      int n = STACKED - 2;
      u8 *s = stack(THIS) + n;
      at = (s[0] | s[1] << 8) + 2;
      set_stack(THIS, n);
      break;
    }
    case 0xF2: V(TRANSPOSE) = arg * 2; ++at; break;
    case 0xF3: V(TRANSPOSE) += arg * 2; ++at; break;
    case 0xF4: {
      for (int c = 0; c < 6; ++c) {
        CHANNEL_IS(c);
        if (V(ACTIVE))
          V(TRANSPOSE) = arg * 2;
      }
      ++at;
      break;
    }
    case 0xF5: V(VOL_SLIDE) = arg; V(VOL_PART) = 0; ++at; break;
    case 0xF6: V(RIGHT_SLIDE) = arg; V(RIGHT_PART) = 0; ++at; break;
    case 0xF7: V(LEFT_SLIDE) = arg; V(LEFT_PART) = 0; ++at; break;
    case 0xF8:
      V(KIND) = (V(KIND) & 15) | arg << 4;
      if (arg == 1)
        SET(RELEASE, 0);
      ++at;
      break;
    case 0xFE:
      if (arg & 0x7F) {
        ONE(FADE) = magnitude(arg);
        ONE(FADE_PART) = ONE(FADED) = 0;
      }
      ++at;
      break;
    case 0xFF: V(ACTIVE) = 2; return;
    }
  }
  /* A note: its length is in units, or in the next byte */
  u8 length = V(UNIT) ? ((op & 15) + 1) * V(UNIT) : get(at++);
  V(LENGTH) = length;
  V(GATE_LEFT) = get(at) == 0xDA ? length : length - (length >> 3) * V(GATE);
  SET(AT, at);
  int note = (op >> 4) - 1, kind = V(KIND) & 0xF0;
  if (note < 0) {
    V(STATE) = 0;
    return;
  }
  if (kind == 0x10)
    SET(DRUM, entry(DRUMS, note));
  else if (kind && ch >= 4)
    V(NOISE) = (u8)(note * 2 + V(TRANSPOSE)) >> 1;
  else {
    static const u8 octaves[9] = {0x28, 0, 0x18, 0x30, 0x48, 0x60, 0x78, 0x90, 0xA8};
    u8 o = V(OCTAVE), i = (o < 9 ? octaves[o] : 0) + note * 2 + V(TRANSPOSE);
    /* The card reads on into its next table. */
    SET(NOTE, i < 170 ? periods[i / 2] : tempos[i - 170] | tempos[i - 169] << 8);
    if (ch >= 4)
      V(NOISE) = 0x80;
  }
  if (V(STATE) == 3) {
    V(STATE) = 1;
    return;
  }
  V(FM_POS) = V(PE_POS) = 0;
  SET(SWEPT, 0);
  V(FM_WAIT) = V(FM_DELAY);
  V(PE_WAIT) = V(PE_DELAY);
  V(SWEEP_WAIT) = V(SWEEP_TIME);
  V(STATE) = 2;
}

/* ---- what goes on during a note ---- */

/* Add the speed of a slide to its fraction. Returns 1 if that makes a whole step. */
static int slide(ON, int speed, int part)
{
  u8 v = magnitude(V(speed)) + V(part);
  V(part) = v & 0x7F;
  return v >> 7;
}

static void pan_slide(ON, int speed, int part, int shift)
{
  if (!V(speed))
    return;
  int step = slide(THIS, speed, part), v = V(PAN) >> shift & 15;
  if (V(speed) & 0x80) {
    if (!(v -= step))	/* from 0 it goes to 15, and all of PAN to $FF on the right */
      V(speed) = 0;
  } else if ((v += step) > 15) {
    v = 15;
    V(speed) = 0;
  }
  V(PAN) = (V(PAN) & ~(15 << shift)) | (v & (shift ? 15 : 0xFF)) << shift;
}

static void slides(ON)
{
  if (V(VOL_SLIDE)) {
    int step = slide(THIS, VOL_SLIDE, VOL_PART);
    u8 v;
    if (V(VOL_SLIDE) & 0x80) {
      v = V(VOLUME) - step;
      if (v && v < 0xE1) {
        v = 0xE1;
        V(VOL_SLIDE) = 0;
      }
    } else {
      v = V(VOLUME) + step;
      if (v && !(v & 0x80))
        v = V(VOL_SLIDE) = 0;
    }
    V(VOLUME) = v;
  }
  pan_slide(THIS, RIGHT_SLIDE, RIGHT_PART, 0);
  pan_slide(THIS, LEFT_SLIDE, LEFT_PART, 4);
}

/* A drum has a list with one period, or noise, per step. */
static void drum(ON)
{
  if ((V(KIND) & 0xF0) != 0x10 || !V(STATE))
    return;
  u16 at = GET(DRUM);
  for (;;) {
    u8 op = get(at++);
    if (op < 0xB0) {
      if (ch >= 4)
        V(NOISE) = op & 31;
      break;
    }
    u8 arg = get(at);
    switch (op >> 4) {
    case 0xB:
      ++at;
      SET(PERIOD, arg | (op - 0xB0) << 8);
      if (ch >= 4)
        V(NOISE) = 0x80;
      goto done;
    case 0xC: SET(ENV, envelope(arg)); ++at; break;
    case 0xD: V(PAN) = arg; ++at; break;
    case 0xE: V(WAVE) = arg; ++at; break;
    default:
      V(STATE) = 0;
      --at;
      goto done;
    }
  }
done:
  SET(DRUM, at);
}

/* The level goes from 0 to $7CFF. */
static void add_level(ON, u16 rate)
{
  u16 v = GET(LEVEL) + rate;
  if (v & 0x8000)
    v = rate & 0x8000 ? 0 : 0x7C00;
  SET(LEVEL, v);
}

static void volume(ON)
{
  int state = V(STATE), look = 0;
  if (!state) {
    V(OUT_VOLUME) = 0;
    return;
  }
  if (state & 0x80)
    add_level(THIS, GET(RELEASE));
  else if (state == 2) {
    V(STATE) = 1;
    V(ENV_POS) = 0;
    look = 1;
  } else {
    if (!--V(GATE_LEFT))
      V(STATE) = state | 0x80;
    if (!V(ENV_LEFT))
      look = 1;
    else {
      add_level(THIS, GET(RATE));
      if (V(ENV_LEFT) != 0xFF)
        --V(ENV_LEFT);
    }
  }
  if (look) {	/* the next part of the envelope */
    u16 at = GET(ENV);
    u8 y = V(ENV_POS), op = get(at + y);
    while (op == 0xFB) {
      y += 3;
      op = get(at + y);
    }
    if (op > 0xFC) {	/* stays as it is */
      V(ENV_LEFT) = 0xFF;
      SET(RATE, 0);
    } else {
      if (op == 0xFC) {
        SET(LEVEL, word(at + (u8)(y + 1)));
        y += 3;
        op = get(at + y);
      }
      if (op < 0xFB) {
        V(ENV_LEFT) = op ? op : 0xFF;
        SET(RATE, word(at + (u8)(y + 1)));
        y += 3;
      } else
        V(ENV_LEFT) = 0;
      V(ENV_POS) = y;
    }
  }
  u8 v = (V(LEVEL + 6) >> 2) + V(VOLUME);
  V(OUT_VOLUME) = v & 0x80 ? 0 : v;
}

/* A signed change of the period, larger in lower octaves if the song wants that */
static u16 scaled(ON, u8 v)
{
  u16 d = (s8)v;
  if (V(FM_SCALE)) {
    int n = (s8)(V(FM_SCALE) - V(OCTAVE));
    if (n >= 0)
      d = n < 16 ? d << n : 0;
    else {
      d = n > -16 ? d >> -n : 0;
      if (d >> 8)
        d |= 0xFF00;
    }
  }
  return d;
}

/* Has the delay in a gone by? It stays at 1 then. */
static int waited(ON, int a)
{
  if (--V(a))
    return 0;
  V(a) = 1;
  return 1;
}

static void period(ON)
{
  if (V(KIND) & 0xF0)
    return;
  u16 p = GET(NOTE);
  if (V(SWEEP)) {
    u16 swept = GET(SWEPT);
    if (!V(SWEEP_TIME) || !waited(THIS, SWEEP_WAIT)) {
      swept += scaled(THIS, V(SWEEP));
      SET(SWEPT, swept);
    }
    p += swept;
  }
  if (V(DETUNE))
    p += scaled(THIS, V(DETUNE));
  if (V(PE_DELAY) && waited(THIS, PE_WAIT)) {	/* once, then the last value stays */
    u16 at = GET(PE);
    u8 y = V(PE_POS), v = get(at + y);
    if (v != 0x80 || y) {
      if (v == 0x80)
        v = get(at + --y);
      p += scaled(THIS, v);
      V(PE_POS) = y == 0xFF ? y : y + 1;
    }
  }
  if (V(FM_DELAY) && waited(THIS, FM_WAIT)) {	/* over and over */
    u16 at = GET(FM);
    u8 y = V(FM_POS), v = get(at + y);
    if (v == 0x80 && y) {
      V(FM_POS) = y = 0;
      v = get(at);
    }
    if (v != 0x80) {
      p += scaled(THIS, v);
      V(FM_POS) = y + 1;
    }
  }
  SET(PERIOD, p);
}

static void fade(const int sub)
{
  if (!ONE(FADE))
    return;
  u8 v = ONE(FADE) + ONE(FADE_PART);
  if (v & 0x80)
    ++ONE(FADED);
  ONE(FADE_PART) = v & 0x7F;
  if (ONE(FADED) >= 30)
    for (int c = 0; c < 6; ++c) {
      CHANNEL_IS(c);
      if (V(ACTIVE))
        V(ACTIVE) = 2;
    }
}

static void load_wave(u8 n)
{
  u16 at = (R(WAVES) | R(WAVES + 1) << 8) + (n - 45) * 32;
  psg(4, 0x40);	/* starts at the first value */
  psg(4, 0);
  for (int i = 0; i < 32; ++i)
    psg(6, n < 45 ? waves[n][i] : get(at + i));
}

static void output(const int sub)
{
  for (int c = 5; c >= 0; --c) {
    CHANNEL_IS(c);
    u8 active = V(ACTIVE);
    if (!active || active > 0x80)
      continue;
    psg(0, ch);
    if (active != 1) {
      psg(4, 0);
      V(ACTIVE) = 0;
      if (sub && R(TRACKS) != 1 && R(ACTIVE + ch))
        R(WAVE + ch) &= 0x7F;	/* the main track gets its channel back */
      continue;
    }
    if (!sub && R(TRACKS) && R(SUB_ACTIVE + ch) == 1)
      continue;
    if (!(V(WAVE) & 0x80)) {
      load_wave(V(WAVE));
      V(WAVE) |= 0x80;
    }
    if (ch >= 4 && !(V(NOISE) & 0x80))
      psg(7, V(NOISE) | 0x80);
    else {
      psg(7, 0);
      psg(2, V(PERIOD));
      psg(3, V(PERIOD + 6));
    }
    psg(5, V(PAN));
    u8 v = V(OUT_VOLUME) - ONE(FADED);
    psg(4, v && !(v & 0x80) ? v | 0x80 : 0);
  }
}

/* ---- the entry points ---- */

static u8 playing(int active)
{
  u8 mask = 0;
  for (int i = 5; i >= 0; --i)
    mask = mask << 1 | (R(active + i) != 0);
  return mask;
}

/* One step of a track. Returns how many channels it had. */
static int play(const int sub)
{
  int n = 0;
  start_song(sub);
  if (R(STOPPED) & (sub ? SUB_STOPPED : MAIN_STOPPED))
    goto end;
  if (!sub) {	/* its songs may be for a slower timer than the effects */
    u8 count = R(STOPPED)++ & 15;
    if (count < R(DELAY))
      goto end;
    R(STOPPED) &= 0xF0;
  }
  for (int c = 5; c >= 0; --c) {
    CHANNEL_IS(c);
    if (V(ACTIVE)) {
      next_note(THIS);
      slides(THIS);
      drum(THIS);
      volume(THIS);
      period(THIS);
      ++n;
    }
  }
  R(CHANNEL) = 0xFF;
  fade(sub);
  output(sub);
end:
  if (!playing(sub ? SUB_ACTIVE : ACTIVE))
    R(STOPPED) |= sub ? SUB_STOPPED : MAIN_STOPPED;
  return n;
}

/* From the timer or VBlank interrupt. Returns the cycles to charge. */
u32 psg_step(void)
{
  int n = 0;
  if (R(TRACKS))
    n = play(1);
  if (R(TRACKS) != 1)
    n += play(0);
  if (!(Z(MODE) & 1) && !(R(TEMPO) & 0x80)) {
    bios_w8(0x1FEC00, R(TEMPO));
    R(TEMPO) |= 0x80;
  }
  psg(0, R(SELECTED));
  return 150 + n * 250;
}

static void stop_all(void)
{
  Z(MODE) |= 0x80;
  R(STOPPED) = MAIN_STOPPED | SUB_STOPPED;
  for (int i = 5; i >= 0; --i) {
    if (R(TRACKS) != 1)
      R(ACTIVE + i) = 0;
    if (R(TRACKS))
      R(SUB_ACTIVE + i) = 0;
    silence(i);
  }
}

static void init(u8 tracks)
{
  static const u8 delay[6] = {0, 0, 0, 1, 3, 4}, tempo[6] = {0x26, 0x26, 0x26, 0x4D, 0x9B, 0xC3};
  /* The card has a TIN to the PSG here, which it changes. */
  static const u8 copy[8] = {0xD3, 0, 0, 6, 8, 0x20, 0, 0x60};
  if (tracks > 5)
    tracks = 2;
  for (int i = 5; i >= 0; --i) {
    pick(i);
    load_wave(0);
  }
  psg(1, 0xFF);
  psg(8, 1);
  psg(9, 0);
  for (int a = SONGS; a < AT; ++a)
    R(a) = 0;
  for (int i = 0; i < 8; ++i)
    R(0x22E3 + i) = copy[i];
  R(TRACKS) = tracks;
  if (tracks != 1)
    for (int a = AT; a < AT + SUB1; ++a)
      R(a) = 0;
  if (tracks)
    for (int a = AT + SUB1; a < 0x2616; ++a)
      R(a) = 0;
  for (int a = 0xE8; a < 0xEC; ++a)
    Z(a) = 0;
  Z(BUSY) = 0;
  Z(MODE) |= 0x80;
  R(SONG) = 0x80;
  R(STOPPED) = MAIN_STOPPED | SUB_STOPPED;
  R(DELAY) = delay[tracks];
  set_tempo(tempo[tracks]);
}

static void set_pointer(int a, u8 low, u8 high)
{
  R(a) = low;
  R(a + 1) = high;
}

/* Is a channel of the main track heard, or that of the sub track over it? */
static int covered(int i) { return R(TRACKS) && R(SUB_ACTIVE + i) == 1; }

static void off(void)
{
  if (!(Z(MODE) & 0x80))
    stop_all();
  if (!(Z(MODE) & 1))
    bios_w8(0x1FEC01, 0);
}

/* psg_bios: function n with AL and AH. Returns A. */
u8 psg_call(int n, u8 al, u8 ah)
{
  const int tracks = R(TRACKS), main_too = tracks != 1;
  switch (n) {
  case 0:
    if (!(Z(MODE) & 0x80))
      off();
    Z(MODE) = 0x80 | (al & 1);
    if (!(al & 1))
      bios_w8(0x1FEC01, 1);
    return 1;
  case 1: off(); return Z(MODE) & 1;
  case 2: init(al); return 2;
  case 3: set_pointer(BANKS, al, ah); return ah;
  case 4: set_pointer(SONGS, al, ah); return ah;
  case 5: set_pointer(WAVES, al, ah); return ah;
  case 6: set_pointer(ENVELOPE_TABLE, al, ah); return ah;
  case 7: set_pointer(FM_TABLE, al, ah); return ah;
  case 8: set_pointer(PE_TABLE, al, ah); return ah;
  case 9: set_pointer(DRUMS, al, ah); return ah;
  case 10: set_tempo(al); return 2;
  case 11:
    R(SONG) = al;
    R(SONG_WAVE) = ah;
    return Z(MODE) &= 0x7F;
  case 12: return main_too ? playing(ACTIVE) : 0x80;
  case 13: return tracks ? playing(SUB_ACTIVE) : 0x80;
  case 14:	/* stop channels of the main track, or pause it */
    if (!main_too)
      break;
    if (al & 0x80)
      R(STOPPED) |= MAIN_STOPPED;
    for (int i = 0; i < 6; ++i)
      if (R(ACTIVE + i)) {
        if (!(al & 0x80)) {
          if (!(al >> i & 1))
            continue;
          R(ACTIVE + i) = 0;
        }
        if (!covered(i))
          silence(i);
      }
    return (s8)al >> 6;	/* what is left of it after six channels */
  case 15:
    if (!tracks)
      break;
    if (al & 0x80)
      R(STOPPED) |= SUB_STOPPED;
    for (int i = 0; i < 6; ++i)
      if (R(SUB_ACTIVE + i)) {
        if (al & 0x80)
          R(SUB_ACTIVE + i) = 0xFF;
        else if (al >> i & 1)
          R(SUB_ACTIVE + i) = 0;
        else
          continue;
        if (main_too && R(ACTIVE + i)) {
          R(WAVE + i) &= 0x7F;
          if (!(R(STOPPED) & MAIN_STOPPED))
            continue;
        }
        silence(i);
      }
    return (s8)al >> 6;
  case 16: stop_all(); return 0xC0;
  case 17:	/* mute channels of the main track */
    if (!main_too)
      break;
    for (int i = 0; i < 6; ++i)
      if ((al >> i & 1) && R(ACTIVE + i)) {
        R(ACTIVE + i) = 0xFF;
        if (!covered(i))
          silence(i);
      }
    return 0;
  case 18:	/* go on */
    if (main_too && al != 1) {
      for (int i = 0; i < 6; ++i)
        if (R(ACTIVE + i))
          R(ACTIVE + i) = 1;
      R(STOPPED) &= ~MAIN_STOPPED;
    }
    if (tracks && al) {
      for (int i = 0; i < 6; ++i)
        if (R(SUB_ACTIVE + i)) {
          R(SUB_ACTIVE + i) = 1;
          R(WAVE + SUB2 + i) &= 0x7F;
        }
      R(STOPPED) &= ~SUB_STOPPED;
    }
    return Z(MODE) &= 0x7F;
  case 19:
    if (main_too && (al & 0x7F)) {
      R(FADE_PART) = R(FADED) = 0;
      return R(FADE) = magnitude(al);
    }
    break;
  case 20: return R(DELAY) = al & 7;
  default: return n;
  }
  return al;
}
#endif
