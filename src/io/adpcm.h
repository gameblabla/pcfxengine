/* Playback-only MSM5205 to SoundBox conversion. Keep both predictors so
 * an encoding error is corrected on the next sample instead of drifting. */
struct converter {
  int pcm, input_step, output, output_step;
};

static const int steps[49] = {
    16,  17,  19,  21,  23,  25,   28,   31,   34,   37,  41,  45,  50,
    55,  60,  66,  73,  80,  88,   97,   107,  118,  130, 143, 157, 173,
    190, 209, 230, 253, 279, 307,  337,  371,  408,  449, 494, 544, 598,
    658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552};

static inline int next_step(int index, int magnitude)
{
  index += magnitude < 4 ? -1 : 2 * magnitude - 6;
  return index < 0 ? 0 : index > 48 ? 48 : index;
}

static inline int decode(struct converter *c, int code)
{
  int step = steps[c->input_step], m = code & 7;
  int delta = (step >> 3) + ((m & 1) ? step >> 2 : 0) +
              ((m & 2) ? step >> 1 : 0) + ((m & 4) ? step : 0);
  c->input_step = next_step(c->input_step, m);
  /* The 12-bit accumulator wraps. Scale into KING's signed 15 bits. */
  c->pcm = ((c->pcm + (code & 8 ? -delta : delta) + 2048) & 4095) - 2048;
  return c->pcm * 8;
}

static inline int encode(struct converter *c, int target, int rate)
{
  int step = steps[c->output_step];
  int error = target - c->output;
  int distance = error < 0 ? -error : error;
  /* Round to the nearest of 1..8 steps without a V810 divide. */
  int n = 1;
  distance -= (step + 1) >> 1;
  if (distance >= step * 4) {
    n += 4;
    distance -= step * 4;
  }
  if (distance >= step * 2) {
    n += 2;
    distance -= step * 2;
  }
  if (distance >= step)
    ++n;
  /* SoundBox truncates each linear interpolation increment. */
  int delta = ((step * n) >> rate) << rate;
  int value = c->output + (error < 0 ? -delta : delta);
  c->output = value < -16384 ? -16384 : value > 16383 ? 16383 : value;
  c->output_step = next_step(c->output_step, n - 1);
  return (error < 0 ? 8 : 0) | (n - 1);
}

/* The two steps above as tables, so that a sample takes one load from each.
 * decode_table is indexed by input step * 16 + code. It holds the signed change in
 * the upper 12 bits, where a sum wraps as it should, and the next index in the lower 16.
 * encode_table is indexed by output step * 8 + n - 1 and holds the size of the next
 * step in the upper half and its first index in the lower. */
#ifdef __v810__
/* In the first 4 KiB of the RAM, which nothing else uses. The Arcade build is short of it. */
#define FREE_LOW __attribute__((section(".zbss")))
#define encode_table ((u32*)LOW_ENCODE)
#else
#define FREE_LOW
static u32 encode_table[49 * 8];
#endif
static FREE_LOW u32 decode_table[49 * 16];
static int tables_built;

static void build_tables(void)
{
  if (tables_built)
    return;
  tables_built = 1;
  for (int i = 0; i < 49 * 16; ++i) {
    struct converter c = {0, i >> 4, 0, 0};
    s32 delta = decode(&c, i & 15) / 8;
    decode_table[i] = (u32)delta << 20 | c.input_step * 16;
  }
  for (int i = 0; i < 49 * 8; ++i) {
    int next = next_step(i >> 3, i & 7);
    encode_table[i] = (u32)steps[next] << 16 | next * 8;
  }
}

/* encode() in terms of the local variables of convert(). output, limit and the distances are twice
 * as large as there: half a step is then a whole number, and does not have to be rounded, since
 * only one side of each comparison can be odd. Samples enter word at the
 * top. The bit of EMPTY goes ahead of them and is about to fall out when the fourth one comes. */
#define EMPTY 0x8000u
#define ENCODE(target)                                                         \
  do {                                                                         \
    int distance = (target) * 2 - output, n = row, big = step << 3;            \
    int delta = step << 1;                                                     \
    u32 sign = 0;                                                              \
    if (distance < 0) {                                                        \
      distance = -distance;                                                    \
      sign = 1u << 31;                                                         \
    }                                                                          \
    distance -= step;                                                          \
    if (distance >= big) {                                                     \
      n += 4;                                                                  \
      distance -= big;                                                         \
      delta += big;                                                            \
    }                                                                          \
    big >>= 1;                                                                 \
    if (distance >= big) {                                                     \
      n += 2;                                                                  \
      distance -= big;                                                         \
      delta += big;                                                            \
    }                                                                          \
    big >>= 1;                                                                 \
    if (distance >= big) {                                                     \
      n += 1;                                                                  \
      delta += big;                                                            \
    }                                                                          \
    delta &= whole;                                                            \
    if (sign) {                                                                \
      output -= delta;                                                         \
      if (output < -32768)                                                     \
        output = -32768;                                                       \
    } else {                                                                   \
      output += delta;                                                         \
      if (output > 32766)                                                      \
        output = 32766;                                                        \
    }                                                                          \
    u32 full = word & 8, next = encode_table[n];                          \
    word = word >> 4 | sign | (u32)n << 29 >> 1;                               \
    step = next >> 16;                                                         \
    row = next & 0xffff;                                                       \
    if (full) {                                                                \
      king_kram_write(word >> 16);                                             \
      ++words;                                                                 \
      word = EMPTY;                                                            \
    }                                                                          \
  } while (0)
/* Full blocks contain a multiple of 1024 bytes, so the fractional
 * position and KING word packing both start at zero on each call.
 * The final partial word repeats the last target, never adjacent RAM. */
static u32 convert(struct converter *c, const u8 *ram, u16 addr, u32 count,
                   int divisor, int rate)
{
  int period = 1 << rate, phase = period, whole = -period * 2;
  u32 pcm = (u32)c->pcm << 20, index = c->input_step * 16;
  int output = c->output * 2, target = c->pcm * 8;
  u32 words = 0, word = EMPTY;
  build_tables();
  int step = steps[c->output_step], row = c->output_step * 8;
  if (period == divisor)
    /* One output sample per input sample */
    while (count--) {
      u32 byte = ram[addr++];
      for (int bit = 4; bit >= 0; bit -= 4) {
        u32 entry = decode_table[index + (byte >> bit & 15)];
        index = entry & 0xffff;
        pcm += entry - index;
        target = (s32)pcm >> 17;
        ENCODE(target);
      }
    }
  else {
    int reciprocal = 65536 / divisor;
    while (count--) {
      u32 byte = ram[addr++];
      for (int bit = 4; bit >= 0; bit -= 4) {
        int previous = (s32)pcm >> 17;
        u32 entry = decode_table[index + (byte >> bit & 15)];
        index = entry & 0xffff;
        pcm += entry - index;
        int current = (s32)pcm >> 17;
        while (phase <= divisor) {
          target =
              phase == divisor
                  ? current
                  : previous +
                        (((current - previous) * (phase * reciprocal)) >> 16);
          ENCODE(target);
          phase += period;
        }
        phase -= divisor;
      }
    }
  }
  while (word != EMPTY)
    ENCODE(target);
  c->pcm = (s32)pcm >> 20;
  c->input_step = index >> 4;
  c->output = output >> 1;
  c->output_step = row >> 3;
  return words;
}
