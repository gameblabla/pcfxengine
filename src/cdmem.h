#ifndef FXENG_CDMEM_H
#define FXENG_CDMEM_H

/* Optional backing storage only. Select with make -B CD_MEMORY=1 (Super) or 2 (Arcade). */
#ifndef PCE_CD_MEMORY
#define PCE_CD_MEMORY 0
#endif
#if PCE_CD_MEMORY < 0 || PCE_CD_MEMORY > 2
#error Invalid PCE_CD_MEMORY
#endif

#if PCE_CD_MEMORY == 2
/* Byte offsets into the Arcade Card's 21-bit address space. */
u8 arcade_ram_read(u32 offset);
void arcade_ram_write(u32 offset, u8 value);
#endif
#endif
