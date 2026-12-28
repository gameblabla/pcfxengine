/* The backup RAM of the PC Engine, 2 KiB for all games, as a file in the memory of the PC-FX or on an FX-BMP.
 * A game gets no error if this fails, as a PC Engine has none for it: the backup RAM just is as volatile as
 * it was. The menu tells beforehand if there is no room. */
#include "top.h"
#include "cdmem.h"
#include "low.h"
#include "save.h"
#include <pcfx/filesys.h>

#if CD_GAMES
#define PATHS(suffix) {0, FILESYS_PATH_INTERNAL suffix, FILESYS_PATH_EXTERNAL suffix}
#define DIR "/PCFXENG"
#define FILE_NAME "/PCEBRAM.SAV"
static const char *const dirs[] = PATHS(DIR);
static const char *const files[] = PATHS(DIR FILE_NAME);
static const char *const old[] = PATHS(FILE_NAME);
static const char *const roots[] = PATHS("");
static u32 saved, last;	/* sums of what is in the file, and at the last look */

/* The BIOS needs 8 KiB for the time of a call, which the Arcade build has nowhere else, and is started again each
 * time, since it does not like that we use the drive without it. Interrupts would find its gp. */
static u8 *start(void)
{
  u8 *room = cd_borrow();
  return room && filesys_init(room, 8192) >= 0 ? room + 8192 : 0;
}

static int formatted(const u8 *p) { return p[0] == 'H' && p[1] == 'U' && p[2] == 'B' && p[3] == 'M'; }

/* Read one extra byte to reject oversized images. The disc buffer has 16 KiB,
 * of which the first 8 KiB belong to the BIOS. */
static int read_image(const char *path, u8 *room, int *size)
{
  u32 got = 0;
  int rc = filesys_load_file(path, room, BACKUP_SIZE + 1, &got);
  if (size) *size = rc < 0 ? rc : (int)got;
  return rc >= 0 && got == BACKUP_SIZE && formatted(room);
}

/* Both legacy states count as saved in the menu. Only PLACE_MOVE has
 * space for a second copy, including the directory if needed. */
enum { PLACE_OLD = PLACE_USED + 1, PLACE_MOVE };

static int look(int place, int *free, u8 *room)
{
  int left = filesys_diskfree(roots[place]), unit = filesys_getblocks(roots[place]);
  *free = left < 0 ? 0 : left;
  if (left < 0 || unit <= 0)
    return left == FILESYS_ERR_PATH_UNAVAILABLE || left == FILESYS_ERR_DEVICE_UNAVAILABLE ? PLACE_MISSING : PLACE_UNFORMATTED;
  int size;
  if (read_image(files[place], room, &size)) return PLACE_USED;
  int legacy = read_image(old[place], room, 0);
  int need = (BACKUP_SIZE + unit - 1) / unit;
  if (size >= 0)
    need -= (size + unit - 1) / unit;
  else {
    /* Opening a directory as a file gives a type mismatch. */
    int fd = filesys_open(dirs[place], FILESYS_OPEN_READ);
    if (fd >= 0) filesys_close(fd);
    if (fd == FILESYS_ERR_NOT_FOUND) ++need;
  }
  if (legacy) return left < need * unit ? PLACE_OLD : PLACE_MOVE;
  return left < need * unit ? PLACE_FULL : PLACE_FREE;
}

int save_look(int place, int *free)
{
  int irq = irq_disable();
  *free = 0;
  u8 *room = start();
  int r = room ? look(place, free, room) : PLACE_MISSING;
  irq_restore(irq);
  return r >= PLACE_USED ? PLACE_USED : r;
}

/* Only for a missing or invalid destination. Recreate even an empty file:
 * the BIOS can report success writing to an entry without a cluster. */
static int create(int place, u8 *room)
{
  int rc = filesys_mkdir(dirs[place]);
  if (rc < 0 && rc != FILESYS_ERR_ALREADY_EXISTS) return 0;
  filesys_remove(files[place]);
  if (filesys_save_file(files[place], g_backup, BACKUP_SIZE) == 0 &&
      read_image(files[place], room, 0)) {
    int i = 0;
    while (i < BACKUP_SIZE && room[i] == g_backup[i]) ++i;
    if (i == BACKUP_SIZE) return 1;
  }
  filesys_remove(files[place]);
  return 0;
}

static u32 sum(void)
{
  const u32 *w = (const u32*)g_backup;
  u32 s = 0;
  for (int i = 0; i < BACKUP_SIZE / 4; ++i)
    s = (s << 5 | s >> 27) + w[i];
  return s;
}

void save_load(void)
{
  int place = LOW8(LOW_SAVE_TO), irq = irq_disable();
  int free;
  /* If there is no file, what the last game left stays, to be written there. */
  last = 0;
  g_backup_touched = 1;
  saved = g_backup[16] | g_backup[17] ? 0 : sum();
  u8 *room = place ? start() : 0;
  if (room) {
    int state = look(place, &free, room);
    if (state >= PLACE_USED) {
      for (int i = 0; i < BACKUP_SIZE; ++i)
        g_backup[i] = room[i];
      saved = sum();
      if (state == PLACE_MOVE && create(place, room)) filesys_remove(old[place]);
    }
  }
  irq_restore(irq);
}

static void store(u32 now)
{
  int place = LOW8(LOW_SAVE_TO), free, irq = irq_disable();
  u8 *room = start();
  if (room) {
    saved = now;	/* also if it fails: try again after the next change, not all the time */
    int state = look(place, &free, room);
    if (state == PLACE_FREE) create(place, room);
    if (state == PLACE_USED) filesys_save_file(files[place], g_backup, BACKUP_SIZE);
    if (state >= PLACE_OLD) {
      /* Migration could not finish. Update only the existing file, even on a full card. */
      int fd = filesys_open(old[place], FILESYS_OPEN_READWRITE);
      if (fd >= 0) {
        filesys_write(fd, g_backup, BACKUP_SIZE);
        filesys_close(fd);
      }
    }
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
