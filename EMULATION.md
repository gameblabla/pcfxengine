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

## Booting a HuCard or CD

Build with the V810 toolchain, liberis and libpcfx (including
`eris_cd_read_dma`). Set `V810DEV` and put its bin directory on PATH.
Supply a raw 256 KiB `syscard3.pce` at the project root. ROMs stay
local and are ignored by Git. The PC-FX boot executable embeds the
System Card and optional HuCard, so both are in RAM before the swap.

| Command | Boot options |
| --- | --- |
| `make cd` | CD-ROM² and Super CD-ROM², plus HuCard if `src/rom/shanghai.pce` exists |
| `make cd HUCARD=game.pce` | Include a headerless HuCard of your choice |
| `make cd HUCARD=` | Show only CD-ROM² |
| `make cd CD_MEMORY=0 HUCARD=game.pce` | Boot the HuCard directly without a System Card |

Boot `fxeng_cd.cue`. Use Up or Down and button I. At the swap prompt,
replace the boot disc with a PC Engine game disc without resetting.
Press I after closing the drive, or II to go back. Press RUN at the
System Card title. The same System Card handles both disc formats.

The CD interface exposes 64 KiB at banks 80–87 and 192 KiB at 68–7F
(hex). Bank F7 holds a formatted, volatile backup area. Saves do not
survive a power cycle. The guest issues SCSI commands at $1800–$180F.
READ(6) uses synchronous READ(10) chunks of up to eight sectors via
KING KRAM word 0x8000. The drive handles CD audio, TOC and sub-Q.
ADPCM uses a 64 KiB guest buffer and a playback snapshot at KING word
0x10000. Playback uses the nearest available hardware rate. Live edits
to playing samples, subchannel streams, audio metering and exact bus
and interrupt timing are incomplete. The guest runs slower than the
drive, so audio can finish well before an opening sequence does.

The default assembly interpreter services audio between CPU slices.
The diagnostic profiles `CD_MEMORY=1 SYSCARD=` and `CD_MEMORY=2` keep
the CD RAM mapped for HuCard probes. Profile 2 also reserves 1040 KiB
of main RAM and 1008 KiB of KING KRAM for the Arcade storage accessors.
This conflicts with the disc buffers. Arcade Card registers are
unimplemented. The link check reserves 16 KiB for the stack within
the 2 MiB RAM budget.

## Regression test

Run `python3 tests/headless.py` with the V810 toolchain on PATH,
V810DEV set and a PC-FX BIOS available to pcfxemu. Set PCFX_HEADLESS
to override the sibling pcfxemu binary. The test builds temporary
CD images with a generated diagnostic ROM, checks guest RAM signatures
and checks for a varying audio signal in each profile. The Arcade
boundary checks call the storage API from the PC-FX side.

Run `python3 tests/cdboot.py` with the local System Card and a
pcfx-headless build supporting `--swap-disc FRAME FILE`. It builds a
CD-only launcher and a temporary two-track test disc, selects CD,
swaps before frame 1400 and presses RUN. Its IPL loads nine sectors
and checks a marker from the last sector, Super RAM, the card ID,
backup protection, ADPCM RAM, a direct CD-to-ADPCM transfer and
playback completion. No retail game image is needed.

## ASM performance and timing checks

Run `python3 tests/cpu.py` for instruction and slice boundary checks and
`python3 tests/bench.py` for throughput. Both use the headless emulator's
`--pcfxboot` mode. Each benchmark counts guest loops completed in 240
emulated PC-FX frames, including startup. The following measurements
compare the previous ASM core (97c6cb3) with the optimized core using
the same toolchain, launcher and emulator. They measure synthetic CPU
workloads. Game frame rates also depend on device and I/O costs.

| Workload | Previous loops | Optimized loops | Gain |
| --- | ---: | ---: | ---: |
| Register and branch | 6,248 | 9,421 | 51% |
| Indexed RAM | 1,892 | 2,893 | 53% |
| Timer and arithmetic | 1,619 | 2,454 | 52% |
| IRQ enabled, stack and indirect RAM | 25,925 | 34,993 | 35% |

The ASM dispatcher loads a handler address and signed cycle cost in one
word. It keeps the slice budget and speed shift in registers. Mapped
instructions reuse the opcode pointer for operands, with bus reads near
bank boundaries and for I/O. When IRQs are disabled and the slice has
time left, index increments and decrements can execute a following
BEQ or BNE directly. The branch bytes are read live and its cycles
are charged separately.

The experimental JIT has an empty `jit_get_block` and no slice return
path in `cpu_run`. A usable JIT would need to track MPR changes, handle
writes to executable RAM, synchronize generated code with the V810
instruction cache and preserve interrupt and timer boundaries. The
ASM approach avoids allocating a translation cache within the 2 MiB
budget. The measurements above compare two interpreter versions.

### Valis opening benchmark

Run `python3 tests/valis.py "/path/to/Mugen Senshi Valis - The Legend of a Fantasm Soldier (Japan).cue"`
with the same prerequisites as the CD boot test and a headless build
supporting `--ram-csv`. The test samples the saved guest PC and the game's
counter at $22D2 once per PC-FX frame. It times 392 consecutive increments
from the first observation of 1 in the $4089/$408C wait loop through the
first observation of 137 after the counter wraps. The script checks
every transition and excludes the launcher, System Card and initial load.

| Opening measurement | b2cdc17 | Updated ASM |
| --- | ---: | ---: |
| First sampled tick, PC-FX frame | 4,110 | 4,044 |
| Last sampled tick, PC-FX frame | 10,838 | 6,041 |
| Elapsed PC-FX frames | 6,728 | 1,997 |

The same headless emulator and local release build settings gave 70.3%
less emulated PC-FX time for this polling-heavy section (3.37× throughput).
This measures elapsed frames, including device work and interrupts.
Host CPU utilization and active gameplay performance remain unmeasured.

The interpreter recognizes absolute and zero-page CMP followed by a
taken BEQ or BNE back to the CMP. Mapped memory stays unchanged until
guest code can run outside that pair. The interpreter reuses the result
while charging each instruction and checking slice and interrupt boundaries.
I/O reads and bank-edge fetches follow the ordinary interpreter path.
Zero-page LDA and STA also use MPR1 directly with separate read and write
maps and a fallback for I/O.
