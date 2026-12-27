#ifndef FXENG_DISC_H
#define FXENG_DISC_H

/* Read n sectors, up to DISC_SECTORS, while the guest runs. The last read has to be over. */
void disc_start(u32 lba, u32 n);
/* The same for a command of 10 bytes without data. It is tried only once, unless the bus had to be reset. */
void disc_command(const u8 *cdb);
/* A command of 10 bytes with a short reply, up to n bytes to "to". Tried only once, too. */
void disc_query(const u8 *cdb, u8 *to, u32 n);
/* Is one of them still under way? */
int disc_busy(void);
/* Go on with it: 1 when all sectors are there, 0 not yet, -1 if it failed. To be called about once per frame or more. */
int disc_poll(void);
/* The same, but wait for the end */
int disc_wait(void);
/* n of the sectors read, from the one with this number on */
void disc_copy(u8 *to, u32 first, u32 n);
/* Make the drive ready for a command, whatever it is doing. */
void disc_free_bus(void);

#endif
