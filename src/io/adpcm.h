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

/* The two steps above as tables. decode_table is indexed by input step * 16
 * + code and holds the signed step in the upper half and the next index in
 * the lower. encode_table depends on the output rate. */
struct encode_entry {
  s16 step, half, delta[8];
  u8 next[8];
  u32 pad;
};
static s32 decode_table[49 * 16];
static struct encode_entry encode_table[49];
static int table_rate = -1;

static void build_tables(int rate)
{
  if (table_rate < 0)
    for (int i = 0; i < 49 * 16; ++i) {
      struct converter c = {0, i >> 4, 0, 0};
      s32 delta = decode(&c, i & 15) / 8;
      decode_table[i] = delta * 65536 + c.input_step * 16;
    }
  if (table_rate == rate)
    return;
  table_rate = rate;
  for (int i = 0; i < 49; ++i) {
    struct encode_entry *e = &encode_table[i];
    e->step = steps[i];
    e->half = (steps[i] + 1) >> 1;
    for (int n = 0; n < 8; ++n) {
      e->delta[n] = ((steps[i] * (n + 1)) >> rate) << rate;
      e->next[n] = next_step(i, n);
    }
  }
}

/* encode() in terms of the local variables of convert() */
#define ENCODE(target)                                                         \
  do {                                                                         \
    int distance = (target) - output, sign = 0, n = 0, step = e->step;         \
    if (distance < 0) {                                                        \
      distance = -distance;                                                    \
      sign = 8;                                                                \
    }                                                                          \
    distance -= e->half;                                                       \
    if (distance >= step * 4) {                                                \
      n = 4;                                                                   \
      distance -= step * 4;                                                    \
    }                                                                          \
    if (distance >= step * 2) {                                                \
      n += 2;                                                                  \
      distance -= step * 2;                                                    \
    }                                                                          \
    if (distance >= step)                                                      \
      ++n;                                                                     \
    if (sign) {                                                                \
      output -= e->delta[n];                                                   \
      if (output < -16384)                                                     \
        output = -16384;                                                       \
    } else {                                                                   \
      output += e->delta[n];                                                   \
      if (output > 16383)                                                      \
        output = 16383;                                                        \
    }                                                                          \
    e = &encode_table[e->next[n]];                                             \
    word |= (u32)(sign | n) << shift;                                          \
    shift += 4;                                                                \
    if (shift == 16) {                                                         \
      eris_king_kram_write(word);                                              \
      ++words;                                                                 \
      word = shift = 0;                                                        \
    }                                                                          \
  } while (0)

/* Full blocks contain a multiple of 1024 bytes, so the fractional
 * position and KING word packing both start at zero on each call.
 * The final partial word repeats the last target, never adjacent RAM. */
static u32 convert(struct converter *c, const u8 *ram, u16 addr, u32 count,
                   int divisor, int rate)
{
  int period = 1 << rate, phase = period;
  int pcm = c->pcm + 2048, index = c->input_step * 16;
  int output = c->output, target = c->pcm * 8;
  u32 words = 0, word = 0, shift = 0;
  int reciprocal = 65536 / divisor;
  build_tables(rate);
  struct encode_entry *e = &encode_table[c->output_step];
  while (count--) {
    int byte = ram[addr++];
    for (int bit = 4; bit >= 0; bit -= 4) {
      int previous = (pcm - 2048) * 8;
      s32 entry = decode_table[index + ((byte >> bit) & 15)];
      pcm = (pcm + (entry >> 16)) & 4095;
      index = entry & 0xffff;
      int current = (pcm - 2048) * 8;
      if (period == divisor) {
        /* One output sample per input sample */
        target = current;
        ENCODE(target);
        continue;
      }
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
  if (shift)
    do
      ENCODE(target);
    while (shift);
  c->pcm = pcm - 2048;
  c->input_step = index >> 4;
  c->output = output;
  c->output_step = e - encode_table;
  return words;
}
