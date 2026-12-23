# PC Engine on PC-FX

The default assembly interpreter routes the guest VDC to 7up-A. The
debugger uses 7up-B and KING BG0. VWR transfers can use the word port
directly when TIA starts at port 2, reads a single direct-mapped bank
and writes complete pairs. Other transfers use byte accesses.

The HuC6280 timer counts guest cycles. The interpreter charges block
transfers as a group and samples interrupts between instructions.
7up still generates raster, DMA and VBlank events on the PC-FX clock.
The bridge coalesces VBlank IRQs within 119665 fast CPU clocks, assuming
263 lines. This prevents a slow guest from receiving many frame IRQs
during one update. Raster effects, the 262-line mode and PSG sample
timing are approximate. TETSU uses its faster clock for both higher
PC Engine pixel rates. The experimental C and JIT cores do not implement
the assembly interpreter's timer accounting.

## CD memory experiments

Use a fresh build when changing profiles. The default is HuCard.

| Command | Additional storage |
| --- | --- |
| `make -B CD_MEMORY=1` | 192 KiB at banks 68–7F and 64 KiB at 80–87 (hex) |
| `make -B CD_MEMORY=2` | Same banks plus 2 MiB exposed through the byte accessors in `src/cdmem.h` |

The Arcade profile uses 1040 KiB of main RAM and 1008 KiB of KING KRAM.
It reserves the first 16 KiB of KRAM page 0 for the debug display. The
remaining KRAM cannot simultaneously hold disc buffers or ADPCM data.
Account for the embedded ROM, code, BSS and stack within 2 MiB of
main RAM. Use `v810-size fxeng.elf` to include BSS in that estimate.

These profiles provide storage for future work. The guest still needs
CD commands, disc access, CD audio, ADPCM, save RAM and Arcade Card
registers. The Arcade accessors preserve the other byte of each word
and wrap at 21 bits. They do not initialize KRAM contents.

## Regression test

Run `python3 tests/headless.py` with the V810 toolchain on PATH,
V810DEV set and a PC-FX BIOS available to pcfxemu. Set PCFX_HEADLESS
to override the sibling pcfxemu binary. The test builds temporary
CD images with a generated diagnostic ROM, checks guest RAM signatures
and checks for a varying audio signal in each profile. The Arcade
boundary checks call the storage API from the PC-FX side.
