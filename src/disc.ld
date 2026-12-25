/* Where the PC-FX BIOS loads disc.S */
SECTIONS
{
  . = 0x8000;
  .text : { *(.text) }
}
