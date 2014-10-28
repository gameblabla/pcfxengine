#include "top.h"

#include "cpu/cpu.h"
#include "cpu/jitc/core.h"



u8 jit_cache[JIT_CACHE_SIZE];

void* jit_blocks[0x10000];

void jit_setup(void)
{
}

void* jit_get_block(u16 pc)
{
}
