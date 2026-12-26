/* The backup RAM of the PC Engine, 2 KiB for all games, as a file in the memory of the PC-FX or on an FX-BMP.
 * A game gets no error if this fails, as a PC Engine has none for it: the backup RAM just is as volatile as
 * it was. The menu tells beforehand if there is no room. */
#include "top.h"
#include "cdmem.h"
#include "low.h"
#include "save.h"
#include <pcfx/filesys.h>

#if CD_GAMES
static const char *const files[] = {0, FILESYS_PATH_INTERNAL "/PCEBRAM.SAV", FILESYS_PATH_EXTERNAL "/PCEBRAM.SAV"};
static const char *const roots[] = {0, FILESYS_PATH_INTERNAL, FILESYS_PATH_EXTERNAL};
static u32 saved, last;	/* sums of what is in the file, and at the last look */

/* The BIOS needs 8 KiB for the time of a call, which the Arcade build has nowhere else, and is started again each
 * time, since it does not like that we use the drive without it. Interrupts would find its gp. */
static int start(void)
{
  u8 *room = cd_borrow();
  return room && filesys_init(room, 8192) >= 0;
}

static int look(int place, int *free)
{
  int left = filesys_diskfree(roots[place]), unit = filesys_getblocks(roots[place]);
  *free = left < 0 ? 0 : left;
  if (left < 0 || unit <= 0)
    return left == FILESYS_ERR_PATH_UNAVAILABLE || left == FILESYS_ERR_DEVICE_UNAVAILABLE ? PLACE_MISSING : PLACE_UNFORMATTED;
  int fd = filesys_open(files[place], FILESYS_OPEN_READ);
  if (fd >= 0) {	/* it keeps its room when it is written again */
    filesys_close(fd);
    return PLACE_USED;
  }
  return left < (BACKUP_SIZE + unit - 1) / unit * unit ? PLACE_FULL : PLACE_FREE;
}

int save_look(int place, int *free)
{
  int irq = irq_disable();
  *free = 0;
  int r = start() ? look(place, free) : PLACE_MISSING;
  irq_restore(irq);
  return r;
}

static u32 sum(void)
{
  const u32 *w = (const u32*)g_backup;
  u32 s = 0;
  for (int i = 0; i < BACKUP_SIZE / 4; ++i)
    s = (s << 5 | s >> 27) + w[i];
  return s;
}

static int formatted(const u8 *p) { return p[0] == 'H' && p[1] == 'U' && p[2] == 'B' && p[3] == 'M'; }

void save_load(void)
{
  int place = LOW8(LOW_SAVE_TO), irq = irq_disable();
  u32 got = 0;
  /* If there is no file, what the last game left stays, to be written there. */
  last = 0;
  g_backup_touched = 1;
  saved = g_backup[16] | g_backup[17] ? 0 : sum();
  if (place && start()) {
    u8 *room = cd_borrow() + 8192;
    if (filesys_load_file(files[place], room, BACKUP_SIZE, &got) >= 0 && got == BACKUP_SIZE && formatted(room)) {
      for (int i = 0; i < BACKUP_SIZE; ++i)
        g_backup[i] = room[i];
      saved = sum();
    }
  }
  irq_restore(irq);
}

static void store(u32 now)
{
  int place = LOW8(LOW_SAVE_TO), free, irq = irq_disable();
  if (start()) {
    saved = now;	/* also if it fails: try again after the next change, not all the time */
    int state = look(place, &free);
    if (state >= PLACE_FREE && filesys_save_file(files[place], g_backup, BACKUP_SIZE) < 0 && state == PLACE_FREE)
      filesys_remove(files[place]);
  }
  irq_restore(irq);
}

/* Once the backup RAM is different and has stayed as it is for half a second. The sum takes 5000 cycles, so there is none
 * until something could write there. */
void save_poll(void)
{
  static u8 polls;
  if (!g_backup_touched || !LOW8(LOW_SAVE_TO) || ++polls & 63)
    return;
  u32 now = sum();
  if (now == last) {
    int known = formatted(g_backup);
    if (now != saved && known)
      store(now);
    /* Not if the file could not be written now, or while it is still open */
    if ((now == saved || !known) && g_hwmap[0xf7] != g_backup)
      g_backup_touched = 0;
  }
  last = now;
}

void save_now(void)
{
  u32 now = sum();
  if (LOW8(LOW_SAVE_TO) && now != saved && formatted(g_backup))
    store(now);
}
#endif
