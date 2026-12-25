#ifndef FXENG_SAVE_H
#define FXENG_SAVE_H

/* Where the backup RAM of the PC Engine is kept, in LOW_SAVE_TO */
enum { SAVE_NOWHERE, SAVE_INTERNAL, SAVE_CARD };
enum { PLACE_MISSING, PLACE_UNFORMATTED, PLACE_FULL, PLACE_FREE, PLACE_USED /* has our file */ };
int save_look(int place, int *free);	/* one of the above, and the free bytes */
void save_load(void);	/* before a game */
void save_poll(void);	/* about twice a frame */
void save_now(void);

#endif
