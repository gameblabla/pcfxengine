# PC Engine on PC-FX

The emulator routes the guest VDC to 7up-A. The
debugger uses 7up-B and KING BG0. VWR transfers can use the word port
directly when TIA starts at port 2, reads a single direct-mapped bank
and writes complete pairs. Other transfers use byte accesses.

The HuC6280 timer counts guest cycles. The interpreter charges block
transfers as a group and takes interrupts between instructions. Starting the timer ends the
time granted so far, or its first interrupts would come late or get lost. An access sees an
expiry 3 cycles after the counter ran out (`TIMER_LATE`), and a stop rounds to half a unit.
After CLI, PLP and a write to $1402 one more instruction runs before a pending interrupt
(`LOW_IRQ_STEP`), even if it is SEI. Block transfers read zeros from $0800-$17FF.
7up still generates DMA and VBlank events on the PC-FX clock. Raster
interrupts follow guest time, see below.
The bridge coalesces VBlank IRQs within a guest frame of 262 or 263 lines of 455 fast CPU clocks (`LOW_FRAME`), as bit 2 of the
VCE's control register says. The display always has 263. This prevents a slow guest from receiving many frame IRQs
during one update. A VBlank that arrives while the guest is still inside
its frame is latched and delivered at the frame deadline. The PSG sample
timing is approximate. TETSU uses its faster clock for both higher
PC Engine pixel rates. The C core does not implement the assembly
interpreter's timer accounting.

## Palette timing

The HuC6261 manual (C6261, sections 2.1.3 and 2.2.3) warns that accessing palette RAM during display puts noise on the screen.
The guest can be several lines or whole fields behind the PC-FX. Even a guest VBlank handler can write in the middle of
the picture. Yuna keeps sending entries $70 through $7F while waiting for a button in the alley dialogue.

Byte writes and TIA update the guest's 512 colors in RAM immediately. `vce.S` also keeps the converted YUV values and sets
one bit per changed bank of 16. The VBlank of 7up-B comes at TETSU line 262 (hardware test B18), independent of the timing
the game gives 7up-A. Its handler in `ui.c` sends these banks through the auto-incrementing palette port. Before each bank
it checks two matching status reads and leaves at least two lines before display starts at 22. An interrupt delayed past
that window leaves the remaining banks for the next field. This can delay a color change by a field and coalesces changes
to the same entry within a field. Raster effects that need multiple colors at one index in the same picture are approximate.

## Raster effects

Writing BYR restarts the background's line counter at the current line, so
a write that comes N lines late moves the picture by N lines. The guest is
never exactly in step with the display. Passing on 7up raster interrupts in
real time made the picture of Bugcatcher, Reflectron and others jump up and
down.

The guest now takes raster interrupts at the guest cycle that belongs to
the line. `src/io/vdcline.c` records its writes to BXR, BYR and the display
enables with the line they affect, and the 7up handler replays them with
raster interrupts of its own. If the guest repeats the splits of the frame
on display, new values go straight into it. Otherwise the new frame is shown
from the next VBlank. A guest that is too slow repeats its last frame.

7up latches BYR some 270 clocks after a raster interrupt, about as long as
the handler takes to get there. The replay therefore interrupts one line
early and writes in the middle of that line. The TETSU line counter tells
the handler if it is later than that, and it corrects BYR to match.

The guest only sees status flags that the 7up handler passes on. Other VDC
registers and VRAM are still written at once, so changing those in the
middle of the picture remains approximate.

Writes that change nothing are dropped early, and so are BYR writes that only
continue the count. A game that writes a register on every line is still
slow, see `tests/raster.py`. The title of Valis moves its logo like this. Its interrupt
handler has a native version, `jit_lines` in `jit.c`. If the guest was in a wait loop, that does
the interrupts of all lines up to the next event of another kind at once, and
`vdc_line_run` records their splits. This takes the title from 22% to full speed.

A guest that is late changes VRAM long before it gets to its raster interrupts, so the
old splits were shown over the new VRAM. In Valis stage 1 the status bar jumped by 16 lines or dots
for a frame, in about 1% of them. So the timer of the PC-FX warns `RASTER_LEAD` lines before the display
gets to the first split. If the guest is further away than that, it gets its raster
interrupt right then, as on a PC Engine. `LOW_RP_SKEW` holds how far its raster clock is ahead of its frame
from then on. A late frame that would start just before the split waits until the display
has passed it.

A late guest has two frames in flight: its writes go to the splits on display and also to the frame
that waits for the next VBlank, or that one would show old values over new VRAM. `find` ignores
entries that do not scroll when it compares frames, since a VBlank handler that takes long leaves
one near the top. The warning also checks which line the guest waits for, so that such an entry does
not trigger it, and `LOW_RP_SKEW` is set when the guest takes the interrupt, not when it is raised.
A frame that is done before the display gets to a split is shown at once.

The guest may take the early interrupt only after the next VBlank of the 7up, which must not forget it
(`LOW_RP_LATE` 2). Otherwise the raster clock stays behind, and the scroll of the status bar goes to the top of the picture.
If the split is on one of the first lines of the picture, `RASTER_LEAD` lines before it is right after the VBlank, and starting
a frame already takes that long. Every guest looked late then, and got the raster interrupt inside its VBlank handler. The
prologue of Akumajou Dracula X waits for the VBlank flag in a copy of the VDC status that both write (`BBR5 $3A` to itself), so it
stood still for up to half a minute, or for good. For these splits the warning looks again `RASTER_LEAD_TOP` lines before the
split. Such loops of BBR and BBS now also count as wait loops (`idle.c`).

A guest also takes some lines to write BXR and BYR byte by byte. The frame on display keeps its old values
until the new ones are complete, see `update`.

When the picture of Valis has scrolled by 16 dots or lines, the game draws its status bar at another place in VRAM and moves the split along. If
only one of the two is on display, the bar is 16 lines too low or too far to the side for a frame. That was in 10 of 56 random fights of 1500 frames, for
three reasons, and is in none of 168 now (12 layouts of the code with 14 fights each; it depends on the layout, `.space` in the text section):

- The warning came in time, but the V810 was translating a block, which takes up to 40 lines. `split_soon` in `jit.c` leaves new
  code to the interpreter from `SPLIT_SOON` lines before the split on, until the guest had its raster interrupt.
- `vdc_w_line` in `vdc.S` passes the countdown on to C. If the warning came right after it was copied, the handler ended the span, and the write was
  recorded 30 lines too early, as a split of its own. The next frame then did not match the one on display. These lines are no longer in `_kick_ranges`, nor is `lines_c` in `rt.S`.
- A guest that is a whole field behind drew the bar in its VBlank handler while the display got there. Its frame now
  starts after the split if it would start in the last `LATE_START` lines before, 96 instead of 48. Only the Super CD build does this. It costs Asuka 18 more
  lost fields of 7000 and Dracula X 4 of 11000. Valis loses 105 instead of 114 with all three.

The title and intro of Fray lost their background or jumped for one to three fields, whenever the guest was late, for three reasons:

- Before it calls the raster interrupt routine of a game, the BIOS writes the scroll in `BXR_RCR` and `BYR_RCR`. Fray leaves both at 0 and writes the real
  ones a few lines later. The zeros went into the frame on display. Now they wait until the routine writes its own or returns
  (`vdc_line_hold`, `vdc_line_release`).
- Such zeros after the last line are also what the next frame starts with, until its VBlank handler sets the scroll. If the picture is about to start, the
  display keeps the values it has (`START_LEAD`).
- If interrupts are off for long, the first entry of the replay came in the middle of the picture, and its BYR started the background
  over there. The handler now adds the lines it missed, up to 240 instead of 15, and catches up with all splits that have passed.

In the stages of Fray the status bar of the tile map showed in the middle of the picture for a field, about 10 times in 1500 fields. The game has a split
that skips these rows of the map. It moves along with the scroll and is not there at some positions, and its line is set at the end of the frame
before. Four things went wrong:

- If the warning for the first split came between the VBlank and the guest's look at its flags, the BIOS handled both with one interrupt. The split was
  recorded at the top of the picture, and as Fray counts its splits, the next one was missing. The warning now waits for the guest to read the flag.
- The warning also came if the display had passed the guest's split already, where it is of no use.
- The new scroll went to the frame on display, which still had the old splits. As RCR is known by then, `in_step` moves the first
  split along (`MOVED`), or leaves the old frame alone if the splits are others.
- A frame that is done before the display gets to its first split is shown at once, but the top of the picture has the old scroll by
  then. If the split belongs to a row of the map, it now stays where the old scroll needs it.

After that, single lines of the status bar still flashed up at the split, and rarely the bar on screen was 10 to 34 lines too high for a field:

- The guest took its raster interrupt one to four lines late, as a call of the BIOS runs in one go here and Fray turns interrupts off. The split was
  recorded that much further down. `LOW_RP_LAG` is how long the interrupt had to wait, up to `RASTER_LAG` lines, and is taken off
  the line of what the handler writes. `CPU_RASTER` goes on counting from 0x40000000 for this.
- `in_step` moved the split of the frame on display, and `update` wrote the new scroll shortly after. If the picture started in between, it had the old
  scroll with the new split. Both now happen with interrupts off.
- `in_step` and `vdc_frame_end` took the last split, that of the status bar on screen, for the one that moves. They now leave it alone.
- `cpuop_bios` copied the countdown before it cleared `LOW_RUN`. If the warning came between the two, the handler ended the span, but the copy had the old
  value, and all writes of the BIOS call were recorded too early.

24 runs of 1500 fields (four layouts) show none of either. Asuka loses 1073 instead of 1066 fields of 28000 (four layouts), Fray 462 instead of 470 of 20000, Valis 241
instead of 260 and Dracula X 148 instead of 147. In the stage of Fray, where the code ends up matters more: 16 runs of 600 fields lost 450 fields before, 539 with
this and 449 with 32 unused bytes in `vdcline.c`, while such bytes made the old code up to 20% worse.

Whenever a voice of Fray started or stopped, the status bar was at the top of the picture for a field. All commands to the drive but reads took the guest a
whole frame at once (`DRIVE_CYCLES`), from the time when they held up the V810. That jumped over its raster interrupts: one frame had no split,
and the next started with the scroll of the status bar. Commands for audio run in the background by now, so they take no time of their own any more, and
neither do the few that still wait. Only `CD_BLOCKING` needs it. A replay of a boss scene with its dialogue had this 6 times in 3500 fields, and has it no more.
`tests/adpcm.c` checks that starting audio takes no time.

The turbo-tests (`tests/turbo.py`) showed three more errors in the timing of raster interrupts:

- Each access to the VDC or the VCE takes one cycle more than the table of the interpreter says. `VIDEO_CYCLE` in `memintf.S` adds it, block transfers add
  one for each byte, and translated code has it in the cost of the instruction (`video_cycles` in `jit.c`). Before, no test that waits for a certain cycle of a
  line could get in step.
- A guest with the VBlank interrupt turned off or masked ran on after the end of its frame, up to the VBlank of the display, without raster interrupts. Now
  `cpu_frame_end` holds it if CR has the VBlank or the raster interrupt on. `cpu_wait_irq` also returns at the VBlank, as such a guest gets no interrupt then.
- The VBlank comes 99 or 100 cycles after the raster interrupt of the line before (`RASTER_PHASE`), not 114.

The games lose as many fields as before. When Fray closes a dialogue, its status bar is 16 lines too high for one frame. That is the game: its raster interrupt
routine ($4111) writes the new scroll first, and only then works out the new line of the split for the next frame.

All 22 tests of `interrupts` and all 14 of `raster` pass now. What they needed:

- The CPU decides about an interrupt shortly before the end of an instruction, so before the extra cycle of an access to the VDC or the VCE, and
  with the I flag and the mask in $1402 from before the instruction. `_event_late` in `src/cpu/asm/late.S` looks at `lp`, which still tells which
  routine of the interpreter ran last. So this costs nothing until an event is due. It runs before `cpu_event` turns the interrupts
  off: when it ran after that, the 7up handler came too late now and then, and one line of a picture that scrolls every line was wrong (`tests/rows.py`).
- A guest frame has 262 lines unless the VCE is set to 263. The distance from a raster interrupt to the VBlank depends on the
  dot clock and the width of the picture (`set_timing` in `vdcline.c`). What an instruction takes past the end of a frame counts for the next one.
- A new RCR counts for a line if it is written more than 2 cycles before the interrupt, the enable bits in CR until right before it. If the write to CR falls
  in the instruction in which the frame ends, the old value decides about the VBlank interrupt (`LOW_BLANK_WAS`).
- Writes to the VDC in translated code that do not know which register is selected leave the cycles charged ahead in a list, where `vdc_line_write` finds them (`jit_late_at`).
  That was a table of 64 entries, which some 350 such writes shared, so for most of them the cycles were lost and the write counted as up to 120 cycles too late.
  Sapphire hung in stage 2, before the boss: a scrolling zone ends one line before the end of the picture's list of zones, so its handler asks for the
  next line twice in a row. The second time came 14 cycles after that line instead of 25 before it. The interrupt did not come, and the main program waited for it (`$43`) for good.
  `tests/latesites.py` checks this.
- A read of the status in the cycle in which a raster interrupt is due takes the flag, but at high speed the interrupt still comes (`vdc_status_late`).
- The timer starts 2 cycles after the write (`TIMER_START`). After a stop that requests an interrupt one more instruction runs. On a PC Engine it is two at high
  speed, which is what is left of test 20 of `timer`.
- In VRAM access mode 3 a second write waits for most of a line (`vdc_wait`, see below).

Speed, old and new: Fray loses 115.7 instead of 109.2 fields of 2900 (12 runs, two layouts), 0.2% of its speed. No single one of these rules costs that much. Asuka loses
400 instead of 387 fields of 13600 (four runs that vary by more than that), Valis 62 in both, Dracula X 80 instead of 84. The cards in `tests/speed.py` are within 0.6% either way.

All 15 tests of `vdc` pass too:

- Bit 6 of the status says that an access to VRAM still waits (`vdc_busy`).
- A write to the low byte of MARR alone changes the address of the next word, but not the word that the VDC has read already. The 7up cannot do that,
  so the write waits until the guest has taken that word (`_vdc_marr_low`). Bit 15 of the stored MARR says so, which costs a read of a word one branch. TAI from the
  port does not look at it (`tests/marr.py` checks the rest).

The new code is in `late.S`, and what games run often stays where it was in the instruction cache. Lost fields, old and new, mean of two layouts: Valis 62.5 and 63.5, Asuka 248.5 and 246.5,
Fray 128 and 125, Dracula X 24.5 and 25, all within what the layout changes.

All 20 tests of `vram` pass, with both cores and from eight start times of the display. They measure how long an access to VRAM waits for the one before:

- `vram_done` in `vdcline.c` finds the slot in which the VDC does an access. It counts dots without those that the VDC skips after the sync, so the slots are at the
  same dots of every character. In access mode 3 it also needs the sprites of the next row, which `find_sprites` reads when the VDC copies them. Left out: the time
  that sprites take in the modes 0 to 2, and in mode 0 the few cycles more right after the sync.
- Only the interpreter waits (`_vdc_w_wait` and `_vdc_io_r_wait` in `late.S`). The countdown after the last access (`LOW_VRAM_REQ`) mostly rules a wait out, without a call.
- Translated code does not wait. `before_close` in `jit.c` leaves an access that ends within 9 cycles of another to the interpreter, and in mode 3 all of them. Loops stay
  translated, and so does what waited `CLOSE_RUNS` times. So in what runs often, unrolled writes are still a bit too fast.
- MWR counts from the next VBlank on (`mwr_late`). Whether a frame has no background and sprites at all is decided in the line before VDS (`is_burst`).

What cost speed at first: the BIOS and a loop of Dracula X that clears VRAM called `vdc_wait` for every byte, and Fray, which uses access mode 2 while it loads, lost all its
translated code at each change of the mode. Now only mode 3 starts over. Lost fields of 3200, old and new, mean of three layouts: Valis 54 and 57, Asuka 115 and 109, Fray 107 and 110,
Dracula X 9 and 9, Sapphire 379 and 389, all about what the layout changes. The cards take the same time over several layouts. The default one was a bad one for them now, so `JIT_PAD`
is 128 without CD. All this is in the emulator, which may not wait for the VRAM of the 7up as a PC-FX does.

With `CPU_CORE=asm`, test 14 of `raster` depends on where the display is when the guest starts: it failed for 5 of 12 start times before this and for 3 of 12 after it. The translator passes for all of them.

## Sprites

The VDC copies its table of sprites from VRAM at the VBlank, if the guest wrote to DVSSR or, with bit 4 of DCR, every time. The
7up did the same at the VBlank of the display. A guest that is behind may be just rewriting the table then, so
sprites dropped out for a frame, mostly in the busiest scenes. Ginga Fukei Densetsu Sapphire has bit 4 set and was in the middle of the table in 4% of
the fields of its demo. Now the 7up only copies when `show_sprites` in `vdcline.c` says so, which is when the guest gets to its
own VBlank and the table is complete:

- If the guest is on time, it waits for the display, and the 7up copies from the guest's address.
- If it is late, it goes on at once. So `copy_sprites` puts a copy at $FE00 or $FF00, above the 32K words of a PC Engine,
  for the 7up to take at the next VBlank.

The copy takes 9000 to 13000 cycles, nearly all of it for access to the 7up, and only in late frames. Bugcatcher and Uwol lost 0.7 and 0.5% of their speed to it.

Sapphire lost all its sprites at once in 6% of the fields of its demo, for another reason. It turns them off for the status bar, and its
VBlank handler sets the scroll, then turns them on. Writes in the VBlank go into the frame on display too (`update` in `vdcline.c`), and
the one for the scroll took the old state of the sprites along. If the picture began before the next write, it had none.
Now each write only changes what it is about. No picture of the demo is without sprites any more.

A guest can also be on time and have more to do than fits in a frame, like Fray while it fades. When its frame ended before that of the display, it
went on until the display got to its VBlank. So it rewrote its table before the 7up had copied it, and got its VBlank interrupt up to most of a frame late, at places where
that never happens on a PC Engine. Now it is held at the end of its frame (`cpu_frame_end` in `idle.c`), as wait loops always were, unless it was in one during this frame
(`LOW_IDLED`) or has the interrupt turned off. The translator works ahead meanwhile. This costs no speed: fields without progress of the guest, before and after all of these changes:

| Game | Fields | `JIT_PAD` | Before | After |
| --- | ---: | ---: | ---: | ---: |
| Fray | 5000 | 4 | 121 | 109 |
| Valis | 5000 | 4 | 64 | 62 |
| Asuka 120% | 7000 | 4 | 249 | 246 |
| Akumajou Dracula X | 7000 | 4 | 38 | 30 |
| Sapphire (with the start) | 5000 | 6 | 1740 | 1743 |

### Transfers, contacts and too many sprites

All tests of `satb` (18), `dma` (22) and `sprites` (22) pass, with the translator and with `CPU_CORE=asm`, where `sprites` takes 12000 fields. Before, it was 2, 8 and 14. The 7up did
the transfers and looked for contacts on the time of the display, and the guest is seldom exactly there. Now `vdcline.c` does all this on guest time.
Test 20 of `dma` (writes that get lost in access mode 3) fails with the translator in about one of four code layouts since the page lookups are aligned. The code
before does so too if it gets a `nop` in the same places, so it is a matter of time, and the reason is not known. No game tried copies in VRAM.


- The 7up never gets DCR, SOUR, DESR or LENR, nor the bits of CR for contacts and too many sprites. `vdc_line_write` passes the writes to DCR to DVSSR on to `dma_write`.
- The end of a transfer shares the deadline of the raster interrupt (`raster_left`), so waiting for it costs `cpu_event` nothing. `LOW_DUE` says that it is one of
  these, and `due_extra` how far the raster interrupt is behind it.
- Copies in VRAM are done by the V810, at once when they start, as translated code does not wait for them. Up to 128 words can be taken back, if the guest changes a register
  meanwhile (`copy_change`). A longer copy does not notice such changes. It takes about 40 cycles for each word by the measure of `copy_sprites`, more with the words to take back. Valis, Asuka, Fray, Dracula X and Sapphire
  never copied in 6000 fields each.
- While a transfer has the VRAM, the interpreter waits for its end (`vram_done`).
- Only the high byte of DVSSR asks for the table. A write to it counts for this VBlank up to its first clocks, and so does one to the table.
- For contacts, `next_contact` compares the patterns of sprite 0 with those near it, from the table as it was at the VBlank. `next_over` counts cells. They run at the
  start of the picture, after CR changes and after the guest has read the flag, and only if the guest has turned these interrupts on. Of the five games only Valis did, for 18 frames.
- A guest that did so in the last 255 frames (`exact`) starts its frames exactly on time: the warning of `LOW_RP_LATE` and `LATE_START` are off for it, unless
  it has had a split that scrolls for some frames (`STEADY`), as for a status bar. Valis has this interrupt on in all of its stages. Without the two its bar was 16 lines or dots off, or the
  end of the map showed in it, for a field whenever the guest was late: 25 times in 12 fights of 1500 fields. Now there are none in 56 (four layouts). `tests/valisbar.py` checks this.
  One such write alone does not count, since the turbo-tests set BYR in the middle of the picture when they reset the screen.
- `load_sprites` counts the cells in each 16 lines as it reads the table. If they fit, `next_over` has nothing to look for in this frame (`calm`). A late guest's copy for the 7up comes from there too, so
  the table is read once. The fights of Valis lose 35 fields of 18000 instead of 76.
- Test 20 of `sprites` depends on how long the emulator takes for a frame, not only on what it does: with a loop of 100 to 1200 `nop` in `vdc_frame_end`, the code
  before this failed in 7 of 24 cases, always with SYNC, and this code does in 4 of 22 layouts. Test 7 and 13 of `vram` can fail in the same way in a few. The reason is not known.

The end of the table's transfer can set its flag a second time on a PC Engine, if the guest reads the status right then. That is left out.

Lost fields of 2800, old and new, mean of five layouts: Valis 56 and 59, Asuka 119 and 127, Fray 102 and 107. Dracula X 8 and 8, Sapphire 387 and 390 (three layouts). The layouts differ by up to 18.
The Arcade build had 1 KiB left, so the new code is compiled for size. Without the hardware tests and with `-Oz` for the BIOS, the drive,
the sound driver, the menu and saves it got back 14 KiB, of which 10 went to `JIT_CHUNKS` (220 again). Sapphire loses as many fields as before.

The patterns of sprites have no such protection. `tests/sprites.py` checks this.

## Border color

The PC Engine shows color 0 behind the picture and color 256 around it.
TETSU shows color 0 wherever the 7up draws nothing. If the two differ
and the picture is smaller than the screen, `src/io/backdrop.c` puts the
border color in entry 0 and fills the picture area with a KING background
behind the 7up. `tests/border.py` checks this.

## Booting a HuCard or CD

Build with [v810-llvm](https://github.com/gameblabla/v810-llvm-pcfx) (439c4a46c914
or later) and libgamefx, a fork of libpcfx. Set `V810_LLVM` to the install
directory of the former and `LIBGAMEFX` to the source of the latter if they are
not where the Makefile looks. Each build compiles its own libgamefx.
`TOOLCHAIN=gcc` uses `v810-gcc` 4.9 from PATH instead, to compare. The C code
takes 6 to 7% fewer cycles with clang, but most of the time goes to assembly and
translated code, so games run at the same speed with both.
Assembly functions that return `u8` or `u16` to C must clear the upper bits for
clang, or be called through a wrapper as in `mem.h`.
ld.lld warns about the alignment of `.bss`, which has no effect.
CD games need no System Card, and there is no support for one, see below. ROMs stay local and
are ignored by Git. The PC-FX boot executable embeds the HuCard, if any, so it is in RAM before the swap.

| Command | Boot options |
| --- | --- |
| `make cd` | All CD games: CD-ROM², Super CD-ROM² and Arcade CD-ROM² |
| `make cd HUCARD=game.pce` | The same plus this headerless HuCard, in the menu. CD games without the card then get a cache of 192 KiB |
| `make cd CD_MEMORY=1` | Only the program for games without the Arcade Card |
| `make cd CD_MEMORY=2` | Only the one with the card, which other games run in too, but slower |
| `make cd CD_MEMORY=0 HUCARD=game.pce` | Only this HuCard, which starts at once. Without `HUCARD`, `src/rom/shanghai.pce` |

HuCards are not in the default build to leave its RAM to CD games (`src/cdmem.h`): the test for the kind of
game, `g_cd_mode`, is then a constant.

### One disc, two programs

The 2 MiB of the Arcade Card take most of the RAM, which leaves the translator a cache of 256 KiB and small tables.
Games without it get 512 KiB and full tables. Code that decides this at run time would be slower for both, so
the disc has both programs, each with its own constants (`src/disc.S`, `DISC_PART`):

- The BIOS loads both. The one with the card (174 KiB) is kept at `KEPT`, above the stack of the other, which starts and has the menu.
  About 200 KiB of its RAM are still free.
- A game that wants the card reads its ID or version at $1AFE or $1AFF. Sapphire does that in the first program that it
  loads, before it shows anything. The first program then resets the devices and copies the second over itself, which boots the
  disc in the drive once more, now with nearly all of the RAM (`card_start` in `main.c`). That takes about 2 seconds. The other games tried never look.
- Games that can do without the card, but use it if it is there, also end up with it. The menu has an entry to
  leave it out, which gives them the larger cache, and one to start with the card right away.

`fxeng.elf` has the symbols of the first program, `obj/arcade/fxeng.elf` those of the second.

Boot `fxeng_cd.cue`. Use Up or Down and button I. At the swap prompt,
replace the boot disc with a PC Engine game disc without resetting.
Press I after closing the drive, or II to go back. The game starts at once.

### Saves

When the console starts, it asks where to keep the saves of CD games: in its internal memory, on an FX-BMP, or nowhere. The cursor starts
where there are saves already, else where there is room. The menu can change this later. `src/save.c` keeps
the 2 KiB of backup RAM, which all games share as on a PC Engine, in `/SRAM/PCFXENG/PCEBRAM.SAV` or `/CARD/PCFXENG/PCEBRAM.SAV`.

- When a game starts, a 2 KiB file with the `HUBM` header in the folder takes precedence. If it is missing or invalid,
  the engine tries the old `PCEBRAM.SAV` in the selected device’s root. It copies that file into the folder and
  reads it back byte for byte before removing the original. If the copy fails, the engine keeps using the original
  and tries to move it again the next time a game starts.
- The engine writes backup RAM half a second after the last change (`save_poll`), so wait a second before the power goes off.
- The menu counts space for both the file and its folder. It warns about full, missing or unformatted devices. It never formats anything.
- A game is not told if writing fails. The backup RAM then lasts until the power goes off. It is tried again
  after the next change. A place without a file gets what the last game left.
- The file system is that of the BIOS. `src/bios/fsys.S` calls it with our own gp, since libgamefx lets it write to $1F0000, where
  we have the second program or the Arcade Card. It borrows the disc buffer as its heap.

HuCards have no backup RAM here.

### Back to the menu

Moving either MODE switch of the pad during a game goes back to the menu. The program silences the
devices and starts over (`menu_return` in `main.c`), only the settings from $7C00 on and the backup RAM stay. The game itself is lost.

The program for the Arcade Card has a menu of its own then, as the first is no longer in RAM. It also runs games
without the card, but slower. "Back to the boot disc" restarts the console, for the disc with both programs.

`make DEBUGGER=1` gives the switches their old use: MODE 2 shows the registers of the guest, MODE 1 also stops it.

### CD speed

An entry of the menu below the games, changed with Left, Right or I. It starts at 2X.

The drive of the PC-FX reads data at double speed and audio at normal speed, and its firmware chooses that itself. NEC's
SCSI reference has no command for it (page 2BH of MODE SELECT is the pitch of audio), so the menu does not change the drive. It
decides when the guest gets the sectors:

- 2X: as soon as they are there. Loads are as short as they can be, but a game that counts on the pace of the drive gets its data too early.
- 1X: the first after three sectors of time, then 75 per second of guest time (`read_chunk` in `cdrom.c`). Until then the
  bus shows no REQ. If the drive is late, the sectors come as fast as the guest takes them until it has caught up.

The setting is at $7C00, as the startup code of the second program
clears what is below. `tests/drivespeed.py` measures both speeds for all ways to read. No game that needs 1X has been tried yet.

### Reads in the background

The V810 used to wait for the drive, about half a second for each read or seek, and the picture stood still. Now `src/io/disc.c`
sends the command and starts the DMA to KRAM, and `cd_poll` looks twice a frame where the drive is. The guest runs on and
sees a drive that is busy, without REQ, like on a PC Engine (`WAIT` in `cdrom.c`). The calls of the BIOS that
read, seek or play audio wait in traps that go on after each event, so interrupts, music and animations continue.

- A read is handed out only when all of it is there and was checked, as the status of the drive does not tell of lost
  data. Each sector of KRAM gets a mark that has to be gone. Three attempts, then the guest gets the error.
- 8 sectors per poll go on to RAM. Once KRAM is empty, the drive goes on with the rest of the request while
  the guest takes these.
- The place in the audio, which `cd_poll` asks for (sub-Q) to tell the guest of the end, comes the same way (`disc_query`): each poll
  takes the bytes that are there. Waiting for it took a tenth of a field each time.
- The drive may stop in the middle of an answer. Dracula X stayed black on a console after the title, most likely because of that:
  the game ordered its next audio, and we waited without end for our own query at the end of the title music. Now a query has
  three seconds, a guest that orders audio meanwhile sees a busy drive (`LATER` in `cdrom.c`), and `disc_free_bus` waits for half a
  second at most before it resets the bus. Commands after a reset are tried up to 12 times, as the drive reports the reset first and
  then is not ready for a while. `tests/drivehang.py` does this with `PCFX_CD_SUBQ_HANG` of pcfxemu.
- The table of contents, a sub-Q that the guest asks for and other commands with a reply still hold up the guest, for 10 to 20 fields.
- `-DCD_BLOCKING=1`, the default with `DET=1`, waits as before.

Fields without progress of the guest in the first 5000 of each game, up to the first stage, with the longest stretch:

| Game | Before | Now |
| --- | ---: | ---: |
| Valis | 713 (64) | 218 (12) |
| Asuka 120% | 1030 (48) | 212 (4) |
| Fray | 620 (42) | 331 (12) |
| Sapphire | 1618 (53) | 1038 (22) |

The rest is mostly the time before the game itself runs.

Later changes to the translator and the timer, over longer runs with other input (so not comparable with the table above).
Fields without progress of the guest for two `JIT_PAD` (0 and 264):

| Game | Fields | Before | Now |
| --- | ---: | ---: | ---: |
| Valis | 7000 | 146, 115 | 121, 118 |
| Asuka 120% | 7000 | 461, 444 | 417, 388 |
| Fray | 5000 | 280, 286 | 228, 237 |
| Akumajou Dracula X | 11000 | 94, 94 | 95, 94 |

- Fray leaves the timer on at 7 kHz while it loads a stage. The handler of the BIOS does nothing as long as the sound driver is
  off, but took a third of the time. `QUIET_TIMER` (`regs.h`) ends such interrupts at once. `DET=1` does not have it, so `tests/lockstep.py` and
  `tests/jitfuzz.py` do not test it.
- Asuka has so many blocks that depend on code in other banks that the list of them (`far_notes`) was full. Then any change dropped a whole bank.
- Valis loads its game over program over three banks of the stage, and "continue" loads the same bytes there again. That translated
  129 KiB once more, as each load dropped the blocks of these banks and the second one also flushed the cache, which was just over half full. Now a bank
  whose code is replaced within 60 frames of a read from the disc keeps its tables with a copy of the code (`parks` in `jit.c`, 8 banks). When a bank without
  tables is about to run and all bytes are back that its blocks depend on, they are used again. The flush after a load waits
  to see if that happens, unless the cache is three quarters full. The same bytes over translated code are also copied at once (`cd_writable`). From
  "continue" to the stage, 12 or 13 fields are lost instead of 43 to 45, with four `JIT_PAD`. Only the Super CD build has this.
  To test it, build `tests/jitfuzz.py` with `--defs="-DPARKS=8 -DDROPS_PER_FRAME=0 -DPARK_FRAMES=0x7fffffff -DPARK_AGAIN=0"`.
- The title of Valis has a raster interrupt in each line, and ran at a quarter of its speed for up to 200 fields before the logo appeared,
  depending on the field in which START skipped the opening. `jit_lines` does the lines together only if the guest waits, that is, if
  an iteration of its loop changes nothing. This one starts with `TXA / CMP $03`, so nobody reads the A and flags from before it, and translated code
  never stores the right ones. If they differed on the way in, the loop did not count as waiting for the whole second. Now it is enough that
  the second iteration changes nothing (`TRY_TWICE`). Only the Super CD build has this.
- Asuka unpacks its first pictures with a loop in work RAM. Each of its blocks compared its code on every entry, five times for each pass, which took
  a third of the time. Now a block compares once per chain (`_rt_work` in `rt2.S`, `chain` in `jit.c`): as long as blocks in work RAM go straight from one to the next, and
  store only to known addresses without such code, nothing can have changed it. Anything else in between starts a new chain. Asuka loses 355 fields of 7000
  instead of 398 (mean of 11 `JIT_PAD`), Dracula X 92 instead of 94 (4 `JIT_PAD`), and Valis and Fray as many as before. Only the Super CD build has this. `chains` in `tests/jitfuzz.py` tests it.
- Asuka's other unpacker, for its title and menus, still started a new chain three times per pass, and spent half of the time on comparing. Now a chain goes on
  after a store through a pointer unless that hits work RAM (`_rt_work_st`), after an event without an interrupt, like the timer that the BIOS ignores (`_rt_bail_work`), after a
  loop's branch to another block nearby, and after an RTS to $3Fxx. Comparing took 48 thousand instructions there instead of 4 million, and Asuka loses 289 fields of 7000
  instead of 327 (mean of 8 `JIT_PAD`). Fray, Valis and Dracula X lose as many as before. `DET=1` does not have `_rt_bail_work`, so `tests/jitfuzz.py` does not test that part.
- Half of what Fray lost was in two loops: an unpacker with a window of 4 KiB, and a fade that takes about 100 instructions for each color. `src/cpu/jit/loops.c` does them in C
  (`jit_loop`), with the cycles, flags and leftovers of the guest code. Fray loses 135 fields of 5000 instead of 186 (mean of 8 `JIT_PAD`). The other games lose as many as before. The unpacker is on the disc
  twice, so its address may differ. Only the Super CD build has this, `-DFRAY_LOOPS=0` turns it off, and `tests/kernels.py` tests it.
- The same Super CD code recognizes Yuna's two picture loops wherever they appear in CD RAM. One expands a mask
  into eight bytes, the other applies an XOR to earlier rows. They stop at bank boundaries and before a guest event.
  The guest handles the last byte and any subtraction that would set the overflow flag. The XOR loop and Fray's fade
  start with the same opcode, so a failed match must still check the fade.
- The 30 fields that Asuka loses in a row at the start of a fight go to the translator: about 30 KiB of new code within a few guest frames.
- Means over fewer than about 8 `JIT_PAD` do not show differences below 5 fields for Asuka: one run varies by 15. Moving the translator in the instruction cache by steps of 128 bytes
  changed Valis and Fray by 3 fields at most.
- A faster division for `MA_DIV16U` alone did not help Asuka, and moved the code behind it so that Sapphire lost 12% more fields. Together with the
  changes to the BIOS calls below, that is no longer so.
- The drive may take up to 1.5 million cycles to answer when it is selected. The guest runs on meanwhile (`SELECTING` in `disc.c`).

### The native CD BIOS

`src/bios/bios.c` does the calls of the System Card 3 in C, as well as its interrupt
handlers and the start of the disc. `CPU_CORE=c` cannot run CD games. Most entry points in bank 0 start with an unused opcode (`FC`), the number of
the call and an RTS. The interpreter passes it to `bios_trap` with the registers of the
guest in `g_cpu`. The variables stay where the card has them, as games
use them directly. Reads from the disc and copies to and from ADPCM RAM stop for each
event and go on after it, so games still get their VBlanks. They are charged about
a fifth of the time that the card takes, plus the time of the drive.

Yuna copies the operands of the JMPs at $E063 (EX_JOYSNS) and $E0E1 (PSG_DRIVER) to calls in its VBlank
handler. With traps there it called $6021 and $604B in its own code and stayed black on the way to the title.
These two entries now jump to traps one page higher. The opening after START reads 32 sectors straight to VRAM.
In this mode ($FF) the drive supplies the exact length. Stopping at the 16-bit byte count of zero left the previous
tiles in place. `tests/cdcopy.py` checks both indirect calls and all 65536 bytes of that transfer.

Fray redraws the map on the way to the water dragon while requesting palette transfers. At $447D it holds the
low byte of a tile in A. The VBlank handler used to leave the result of EX_COLORCMD in A before saving the
registers for the game's hook. That changed tile $10D0 to $1001 at VRAM word $0274 until the area loaded again.
Only a direct call to EX_COLORCMD now sets A. `tests/cdcopy.py` checks that A survives a palette transfer
with and without a VBlank hook.

BIOS code runs at 5 to 6 cycles per instruction, mostly because it is not in the instruction cache (1 KiB, about 26 cycles per
line of 32 bytes). So what matters is how many lines a call touches:

- `bios_trap` does interrupts itself and leaves the rest to `call`, which is many times the size of the cache. Arithmetic is on its own as well (`math`).
- Products and quotients come from `MULU` and `DIVU`. The registers, flags and zero page that the loops of the card leave are computed.
- `trap.S` has short ways to the VDC status and the pads, and to other ports without looking up the bank.
- What is in low RAM (`low.h`) has a constant address in C too, which takes one instruction instead of two. That made the program 7 KB smaller.
- `copy_up` (`copy.S`) does the copies of the BIOS, the disc, ADPCM RAM and block transfers. Each change of the 2 KiB page of the DRAM takes 3 clocks, so it loads eight words before it
  stores them. It is ascending also if both overlap, since the guest repeats patterns that way.
- `color_command` sends whole runs with `vce_tia`, which leaves out colors that did not change. Fray sends all 512 in every frame of a scene, which took 70% of the time.

Fields without progress of the guest before and after these changes, the selection of the drive above, and smaller ones to the interpreter and to the comparison of
code in work RAM. Two `JIT_PAD` (0 and 136), for Sapphire the mean of four:

| Game | Fields | Before | Now |
| --- | ---: | ---: | ---: |
| Valis | 7000 | 103, 106 | 92, 98 |
| Asuka 120% | 7000 | 377, 386 | 317, 335 |
| Fray | 5000 | 226, 240 | 170, 189 |
| Akumajou Dracula X | 11000 | 97, 98 | 78, 74 |
| Sapphire (demo) | | 226 | 186 |

- Kanji come from the ROM of the PC-FX. Of the 16x16 characters that both have at $8140-$98FF, 76% are the same as
  on the card, the rest and most of the 12x12 ones are drawn a little differently. Codes
  that the PC-FX lacks are blank.
- `src/bios/psg.c` is the sound driver (`psg_bios` and `psg_driver`), with all commands of songs. Sapphire and
  Fray use it for sound effects. Songs choose the default waveforms and envelopes by number, so
  `psgdata.h` has the tables of the card (1.7 KB).
- The graphics driver (`grp_bios`) is missing and does nothing. `bios_missing` counts such calls. None of
  the four games below made any so far.
- Of the card's insides, there is only the routine at $C950 in bank 1 that prints tiles, since Valis calls it. All
  other places are an RTS. Other games may need more.
- There is no title screen, and the CD player and backup RAM menu of the card are missing.
- Errors of the drive end a call after 8 attempts. The card tries some of them for good.

Valis, Asuka 120% Maxima, Fray and Sapphire have been tried, only their first stages. Akumajou Dracula X plays
its opening, the prologue and stage 0.

A command to the drive may take several seconds because of long seeks. If the
SCSI bus is still busy after that, `src/io/cdrom.c` resets it. Valis
once froze with the drive waiting for the rest of a command, probably since
one was sent while it was still seeking.

The CD interface exposes 64 KiB at banks 80–87 and 192 KiB at 68–7F
(hex). Bank F7 holds the backup RAM, see above. The guest issues SCSI commands at $1800–$180F.
READ(6) uses READ(10) commands via KING KRAM word 0x8000, see above. The
drive takes about half a second to start, so a command fetches the whole
request, up to 64 sectors, and that many ahead if it follows on from the
last one. The BIOS copies as many bytes at once as fit before the next event, and charges some
time for them, since games run scripts in the VBlank during a load. Two loops with which games
read sectors on their own, to RAM or the Arcade Card, are recognized by their code and get the same treatment (`run_loop`,
`-DNO_BULK=1` turns it off). Without it, such a loop goes back and forth between translated code and the interpreter
for each byte. The first load of Sapphire took 1650 fields like that and takes 470 now, the one of a stage 1500 and 390. Commands for which the V810
waits take the guest a frame. Valis hangs with a black screen after START in the
intro if it sees no VBlank during a seek. The drive handles CD audio, TOC and
sub-Q. Audio that ends with an interrupt keeps the drive busy until then.

ADPCM RAM is a byte-exact 64 KiB circular buffer with independent
cursors, a delayed CPU read latch and a saturating 17-bit length
counter. CD-to-ADPCM DMA copies words (`copy_up`) and splits
at wraparound. It never interprets the bytes as audio. CPU transfers
are synchronous, so busy bits and IRQ timing are approximate.

During playback the V810 decodes high-nibble-first MSM5205 samples,
interpolates to a supported SoundBox rate and encodes low-nibble-first
KING words. Playback starts after the first slice, which lasts two frames, and the rest follows
in slices while it plays. Converting a block of 1 KiB first took up to 0.8 frames, which delayed
the sample and the game. What was converted stays in KRAM for the next time the same sound plays (`struct sound` in `cdrom.c`), until the guest
writes to that part of ADPCM RAM or there is no more room. Before, Sapphire spent up to a sixth of its time converting the same few sounds. All 16 divisors retain their relative speeds. The PC-FX
base clock is about 2% slower and re-encoding is lossy. Channel 0 uses
KRAM words 0x20000–0x3FFFF, separate from the SCSI scratch area.
KING reports block boundaries and stops at the last uploaded word if
the CPU falls behind. Cursor and IRQ
updates have 1024-byte granularity, and writes or rate changes cannot
alter the two blocks already queued. Subchannel streams and audio
metering remain incomplete. The guest runs slower than the drive, so
audio can finish well before an opening sequence does.

The assembly interpreter services audio between CPU slices.
`BOOT_HUCARD=1` with `CD_MEMORY=1` or `CD_MEMORY=2` is for tests: it starts the HuCard without a menu and
with the CD RAM mapped, but leaves out the BIOS. The link check reserves 16 KiB for the stack within
the 2 MiB RAM budget.

### Arcade Card

The program for `CD_MEMORY=2` adds the card (`src/io/arcade.c`): its 2 MiB, four ports with their address registers, the
same ports in banks $40-$43, and the shifter. The memory is in pages of 8 KiB at four places
(`src/cdmem.h`):

| Place | KiB |
| --- | ---: |
| Main RAM, including the space of a HuCard if there is one, which nobody needs once a CD was chosen | 1040 |
| KRAM page 1 | 512 |
| KRAM page 0, between the menu, the disc buffer and ADPCM, and over the text of the menu | 368 |
| VRAM of 7up-B, which shows nothing | 128 |

To make room, the disc buffer has 16 sectors, not 64, the translator has a cache of 256 KiB and does without `jit_ahead`, and the bytes that a guest changes in its own
code are in a hash table. The block tables are sparse: 512 bytes for each 256 of the guest with code in them, instead of 16 KiB for
a bank. With pieces for 1 KiB the cache had only 168 KiB. Converted ADPCM sounds have 48K words of KRAM, and the stack
has a reserve of 8 KiB, of which Sapphire used about 1.

KRAM and 7up-B only take words, but games write and read bytes in a row. So a byte for an even address waits for the next one
(`arcade_far_write`), and the last word read is kept. Everything else that uses this memory calls `settle` first.
Sapphire tests the whole card before its first load, which took 8.6 seconds and takes 3.9 now.

Block transfers between the card and RAM or VRAM are done at once, also through two pages, and so are the
registers that games use most, in assembly. Runs of `LDA $1A00 / STA $0002 / LDA $1A00 / STA $0003`, which copy the
patterns of large sprites in Ginga Fukei Densetsu Sapphire, become one call (`rt_card_words`).

Sapphire has more code than fits, spread over a dozen banks, and changes some of it. What made it slow was
translating the same code again, so:

- A store to translated code that does not change the byte is ignored, and one that does only drops the blocks that
  depend on it (`drop_blocks`). It used to be the bank. This also applies to the Super CD build. Blocks that depend on code elsewhere
  in CD RAM are in a list (`far_notes`), and the bank is only dropped if there are too many changes or notes.
- The cache is a ring. When it is full, only the oldest 16 KiB are dropped (`make_room`). A word before each block tells where its entry and the
  next block are. Looking through all tables for them took 1.5 fields each time. As the ring drops what is stale anyway, nothing is
  flushed after a read from the disc: Sapphire goes on with much of the same code, and translated it all again for seconds. Jumps from a
  block to an older one are written down, and undone when that is dropped (`unlink_old`).
- Code in work RAM is translated too, in all CD builds. Stores there are not checked, so each of these blocks first
  compares its code with what it was (`rt_same`). Asuka 120% unpacks pictures with such code: what took 636 fields
  before its title takes 134 now. Part of that is `TII $0002,$0002,2`, which copies a word within VRAM (`vdc_copy`).
- Loads from fixed addresses do not check for the ports of the card in $40-$43. While a game has one of these banks in
  pages 2 to 7, tables with such loads are hidden and the interpreter runs their code (`find_ports`). If the bank
  stays there for 8 frames, that page gets the check from then on.
  Sapphire's sprite routine maps a port itself for a moment and goes on in a hidden table, so its remainder was interpreted in every frame. If code
  runs into a hidden table 32 times, that table alone starts over with the check (`jit_blocked`).

Stage 1 runs at about 95% speed, and at 85 to 95% with a bomb on screen. It is slower for some seconds after a load, while
its code is translated. About 1 to 2% of the frames with a bomb still show wrong patterns in its middle, as the guest is late.
Mednafen does not show these. The two-player demo of stage 2, which starts some time after a game over, runs at 95.8%
including its loads, over three `JIT_PAD`. It was 85.7% before converted ADPCM sounds were kept, sub-Q was asked in the background, addresses that the
guest rewrites were translated and tables stayed on with a port mapped. The fields without progress of the guest fell from 373 to 150 of about 1450.
Over the whole demo (4300 fields) they fell from 565 to 330 with a cache of 228 KiB, the list of far blocks and no flush after
loads, and to about 215 (mean of six `JIT_PAD`) with 256 KiB, more room for tables and that list, and `QUIET_TIMER`, and the first stage starts 9 to 13 seconds sooner after power-on.
The first version of this build took 1.5 times as long, and 7% of the fields had a wrong split. Now that is 0 to 5 of 5000. The stages after that were not
tried, nor other Arcade Card games.

In the fight with a boss in stage 1 the game ran at less than half its speed, for two reasons:

- The background is bent with a raster interrupt on each line, up to 180 in a row, which take BYR from a table. Each went through two traps of the BIOS, code in work RAM
  and the interpreter. `rows` in `bios.c` knows this routine (by a checksum) and does all lines up to the next event at once, with `vdc_line_rows` for the
  splits. `tests/rows.py` checks it.
- Products come from a table of 128 KiB on the card, some 260 times per frame. That takes three writes to registers and two reads of the port each. The table
  is in the VRAM of 7up-B, so `rt_card_mul` reads one word instead (`mul_at` in `jit.c`).

The BIOS part of a raster interrupt took 216 cycles up to the game's routine, but takes 176 on the card, and 29 instead of 22 after it (counted from its code). One line of
Sapphire's routine takes 385 with that (`ROW_CYCLES`), which was also measured with the guest code. This gives two such interrupts in a row 80 cycles more to spare.
Lost fields of 2500, old and new, mean of three layouts: Valis 56 and 58, Asuka 129 and 133, Dracula X 8 and 8, Sapphire 378 and 361. Fray 100 and 102 (nine layouts).

From a state at the start of that fight, 90 of 1200 fields are lost instead of 235, and 126 instead of 253 with the player firing. About 47 of
these are the load of the next section.

### Block transfers

Those within one bank have been fast for long. `mem_block` in `mem.c` does the ones through several banks, fills with `TAI` or with `TII` to the next address, `TDD`, and `TAI` from the
data ports of the VDC and VCE, in all builds. In a bank that also has translated code, `cd_writable` tells how much can be stored without the translator, and `jit_store` does the rest. Sapphire sets up a
stage with transfers of 30 KB to VRAM, which took 200 cycles for each byte, half a second in all. C code must not call the
routines in `vdc.S` and `memintf.S` for this: if an interrupt comes there, `irq_kick` takes R20 for the guest's cycles and changes it.
`copy_up` is outside of the range that `irq_kick` looks at, so C code may use it. Assembly with a live countdown has to call `_cpu_kick_check` after it.

## Hardware tests and the stop screen

`make cd HWTESTS=1` builds a disc with these. Others leave them out, with their entry in the menu, and only return from an NMI (`src/stop.h`).

The first screens show the date and hash of the commit, with a + if the source was changed since.

"Hardware tests" in the menu loads a separate program from sector 200 of the boot disc (`src/hwtest`). It tests what the emulator
asks of 7up-A and B, TETSU, KING, the timer, the interrupts, the cache and the drive, the last also with `disc.c` and the
commands of the games. Next to each result is that of pcfxemu, from `src/hwtest/ref.h`. After a change of the tests or of
pcfxemu run `tests/hwtest.py --write` and build again. Without the option it compares.

An exception, an NMI, or a main loop that stands still for 32 seconds shows the registers, the lines of the SCSI bus and the last
eight commands to the drive (`src/stop.c`). III, VI and SELECT for two seconds do the same. That needs the VBlank interrupt, except
for exceptions.

The top right of that screen counts the NMIs so far, and the third number of `FE` is where the last one came.

### NMIs on a console

On 2026-12-27 Fray stopped on a console with an NMI (ECR `FFD0FEC0`) right after `ld.w 0[r10]` in `_rt_stx`, with an odd address in R10.
The BIOS has no way back from an NMI, so the picture stood still. Now `stop_nmi` counts it and goes on: the load is complete, and
FEPC is the next instruction. With that Fray works on the console.

The cause are loads from addresses that are not multiples of their size. The CPU ignores the lower bits, and we used that for all
lookups of a page (`sar 11`, then a load from `LOW_JRD`, `LOW_JWR` or `LOW_JTAB`) and in `STORE_PROTECTED`, about 500 times per frame in
Fray. N01 to N04 made 2 million such loads each in tight loops and had an NMI in one of 10 to 13. The same loads from aligned
addresses (N05) had none, and neither did any other chip test. In games it must be far less, as they ran for minutes until the first
one stopped them. N06 to N12 try to find what makes the difference: single loads 1, 2, 3 and 0 bytes off, the sequence of
`STORE_PROTECTED`, a load after a store, and two in a row.

How many there are in a game is not known. We assume many, so now all loads and stores are aligned (`sar 13`, `shl 2`: one more clock each).
Five CD games lose as many fields as before in pcfxemu, which has no NMIs by default, within the differences between layouts. The handler stays, for loads that
nobody found. `PCFXEMU_MISALIGN=2` ends pcfxemu at the first misaligned access, and `PCFXEMU_MISALIGN=1` lists them all. Run the tests with the former after
changes of the assembly code (`tests/opcodes.py` needs an old tree that is aligned too). It also found that the tables that `fill32` clears were not always aligned: that
missed their last halfword and cleared the one before them.

To try the handler, `PCFXEMU_MISALIGN=3` makes pcfxemu raise an NMI at each of these loads, and `PCFXEMU_MISALIGN=n` from 16 on at one in n.

### Results of the console, 2026-12-27 (revision a3123d8)

- C01, C02: changed code still ran as the old code in 130 of 429 cases if only its 3 entries of the instruction cache were cleared, and in 3
  if 128 were, from its first one on. Not explained: an earlier test had such clears work, also past entry 127. The translator now clears
  all of it, from entry 0 on.
- A03: the VDC adds the step to MARR when VRR is read, with the step that CR has then. pcfxemu did so at the write to MARR; fixed.
- A04: single bytes to and from the VDC differ. pcfxengine does not use them. A43 to A46 now show the words.
- After the chip tests there were no more interrupts (all "its fields" were 0, and the picture P2 stood still). It was not so when the drive
  tests ran alone. The last line of the results now tells after which test that is, with PSW, the mask and the requests.
- The drive takes up to 5.5 ms to BSY, 1.3 ms from there to COMMAND, 7.3 ms from STATUS to MESSAGE and 1.4 ms to let go of the bus.
  D51 to D56 now give the mean as well, before pcfxemu follows that.
- KRAM is 8% slower to write and 14% to read than in pcfxemu, ports about 8%.

### Clears from an entry past 127 on: C20 to C29

These clear the cache in several ways and look at all 128 entries. The result has the first entry that had new code, the last and how many:
`007F0080` is all, `FFFF0000` none. C20 clears nothing and C21 all (`00008003`), to check the test itself.

Results of the console, 2026-12-27 (revision 0c56bbb, 24 differences from pcfxemu 9461d73):

- C22 to C28: a clear that starts past entry 127 clears nothing, as the manual says. That includes `FFFF8001`, which the startup code of libpcfx and
  the loader of ZFighter 3D write (`movea` extends the sign of `0x8001`). Use `ori 0x8001` to clear all, as we do. C23: off and on clears nothing either.
- ZFighter 3D works on a console all the same, as its loader is never in the cache: the BIOS starts a program with the cache off. The loader turns it on
  right before it jumps to its copy, and these last words come from the prefetch queue, not through the cache. pcfxemu put them into the cache, and
  9461d73 hid that with a clear that does not exist. The rule for the queue (its 4 words, or up to a jump) is derived from the game, not measured directly.
- C01, C02, C14 to C17: 2 failures, both for the code that goes from entry 127 on into 0 and 1, which are not cleared. pcfxemu had none,
  as a miss there replaced words behind it that were already valid. The console keeps them.
- pcfxemu now gives the console's result for all of C01, C02 and C14 to C29.

pcfxemu had the wrong time for these, fixed later the same day:

- C04, C05, C07 to C11, K03, K04: a taken branch takes 1 clock more if a load, store, port access or `mul` ran since the last taken one, no matter how many or how
  long ago. `nop` and `div` alone do not do that. This first seemed wrong, as rows of FE_game's console tests then failed, but these had been fitted with
  other clocks in place of this one: a slower timer read, a slower first read of the KING bus and a longer fetch period of KING. Without those they fit better than before.
- C12: with the cache off every taken branch takes 1 more, and not another one for the above.
- K04 also needs 1 clock more for a read of KRAM while the microprogram runs. Without it a read is 1 faster than before. Why is not known.
- A07, A10: during the display a word written to the VDC takes 17 clocks instead of 18, and a read 2 more than without the picture.
- T03: the counter of the timer reads 0 for a moment before it starts again. For how long is not known, pcfxemu uses 3 clocks.

Still different, and not in pcfxemu:

- E05: 1 line, which depends on where the loop of the test stops.
- N01 to N11: NMIs after misaligned loads. N06 to N08 have one in exactly every second round (124999 of 250000), N09 one per round of three loads, N10 and N11 one in two rounds,
  N01 to N04 one in 8 to 9 loads. N05 and N12 (aligned) have none. That looks like a shortest time between two NMIs, but does not explain why games ran for minutes
  until the first one.

## Regression test

Run `python3 tests/headless.py` with the toolchain set up as above
and a PC-FX BIOS available to pcfxemu. Set PCFX_HEADLESS
to override the sibling pcfxemu binary. The test builds temporary
CD images with a generated diagnostic ROM, checks guest RAM signatures
and checks for a varying audio signal in each profile. The Arcade
boundary checks call the storage API from the PC-FX side.

Run `python3 tests/cdboot.py` with a
pcfx-headless build supporting `--swap-disc FRAME FILE`. It builds a
CD-only launcher and a temporary two-track test disc, selects CD,
and swaps before frame 1400. Its IPL loads nine sectors
and checks a marker from the last sector, Super RAM, the ID of the BIOS,
backup protection, ADPCM RAM, a direct CD-to-ADPCM transfer and
playback completion. It checks pitch and duration of a generated tone
at divisor 3 and reads the marker back after playback. No retail game
image is needed.

Run the host register and converter tests with the headers of libgamefx.

```sh
cc -O2 -Wall -Isrc -idirafter "$LIBGAMEFX/include" tests/adpcm.c -o /tmp/adpcm-test
/tmp/adpcm-test
```

These cover all rate divisors, length hold and saturation, IRQ flags,
delayed polls, and aligned and unaligned DMA spanning more than 64 KiB. `tests/psg.c` is built the same way. It plays
random songs on the sound driver and compares all writes and variables with a recording of the System Card
(`tests/psg.inc`). `psg-test 4000 syscard3.pce` runs the driver of a card next to it, and shows the differences.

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
bank boundaries and for I/O. When no event is due, index increments and decrements can execute a following
BEQ or BNE directly. The branch bytes are read live and its cycles
are charged separately.

`fetch_slow` collects an instruction that is in I/O or could reach the next bank in a buffer (`LOW_FETCH`), with zeros behind it. So the handlers take their
operands from the cursor without looking at that.

### Stalls

What helps all games is code without waits, in the interpreter and in the routines that translated code calls (`rt.S`, `vdc.S`):

- A conditional branch waits until 2 clocks after the instruction that sets its flags, 3 after a shift. MOV, MOVEA, MOVHI, loads and stores leave the flags alone and fit in between.
- A load or store waits until 3 clocks after the instruction that computes its address, a load 4 after one that loads it.
- A load waits until all writes before it are done. A port takes long, so `_vdc_w_pair` loads first and writes then, which saves about 13 clocks each time.
- Another 2 KiB page of the DRAM takes 3 clocks. The opcode table (`LOW_OPS`) is in the same one as the pointers of the banks.
- `_vdc_hot` and `_jit_live` have their place in the instruction cache. 12 bytes more in `_vdc_hot` made a line of the picture late now and then (`tests/rows.py`, seed 14), so keep their size.

Before and after (728fc4d and 2495872), fields without progress of the guest, mean of four `JIT_PAD`. Nothing of this knows a game:

| Game | Fields | Before | After |
| --- | ---: | ---: | ---: |
| Valis | 7000 | 92 | 81 |
| Asuka 120% | 7000 | 283 | 249 |
| Fray | 5000 | 136 | 127 |
| Akumajou Dracula X | 8000 | 50 | 43 |
| Sapphire (demo) | | 214 | 164 |

The loops of `tests/bench.py` with the interpreter alone went from 9,826 to 16,721 (registers), 2,576 to 4,228 (indexed RAM), 2,820 to 3,128 (timer) and
24,963 to 34,836 (IRQ).

The interpreter then got shorter, which saves instruction cache misses more than anything else:

- N and Z are set in one place (`end_zn` in `core.S`), right before the fetch of the next instruction, and ADC, SBC and the comparisons are there once
  instead of once per way of addressing. The routines of the instructions went from 16.1 to 9.2 KB.
- Without the translator, the fetch remembers where the page of the last instruction is in host memory (`ERG_BASE`, `ERG_DELTA`) instead of
  looking it up each time, and the sign of `ERG_SHIFT` says if page 1 is not work RAM.
- `_cpu_run` and what follows have their place in the instruction cache (`CORE_PAD`). Eight places made between 123 and 216 lost fields in four games.

| `tests/bench.py`, interpreter alone | Before (6509214) | After |
| --- | ---: | ---: |
| Registers | 21,401 | 25,317 |
| Indexed RAM | 4,409 | 5,980 |
| Timer | 4,062 | 5,895 |
| IRQ | 55,363 | 68,177 |

With the translator, games hardly run the interpreter, so little changes there: 293 instead of 307 lost fields in Fray, Asuka 120%, Dracula X and Valis
(3800 fields, two pads each), where one or two fields are chance.

The translator may only make so many blocks per frame of the guest (`JIT_BLOCKS_PER_FRAME`). A guest without VBlank interrupt has no
frames, so it got no new blocks before its first one, and was interpreted. It has no time to keep either, so there is no limit
then. The loops of `tests/bench.py` are such a guest: 196,576 (registers), 120,791 (indexed RAM), 74,938 (timer) and 908,281 (IRQ), from
16,421, 4,046, 3,380 and 31,632.

### Valis opening benchmark

Run `python3 tests/valis.py "/path/to/Mugen Senshi Valis - The Legend of a Fantasm Soldier (Japan).cue"`
with the same prerequisites as the CD boot test and a headless build
supporting `--ram-csv`. The test samples the saved guest PC and the game's
counter at $22D2 once per PC-FX frame. It times 392 consecutive increments
from the first observation of 1 in the $4089/$408C wait loop through the
first observation of 137 after the counter wraps. The script checks
every transition and excludes the launcher and initial load.

| Opening measurement | b2cdc17 | Updated ASM |
| --- | ---: | ---: |
| First sampled tick, PC-FX frame | 4,110 | 4,044 |
| Last sampled tick, PC-FX frame | 10,838 | 6,041 |
| Elapsed PC-FX frames | 6,728 | 1,997 |

The same headless emulator and local release build settings gave 70.3%
less emulated PC-FX time for this polling-heavy section (3.37× throughput).
This measures elapsed frames, including device work and interrupts.
Host CPU utilization and active gameplay performance remain unmeasured.

Zero-page LDA and STA use MPR1 directly with separate read and write
maps and a fallback for I/O.

### Event scheduling

The ASM core keeps one countdown in a register. `g_cpu.span` holds the
cycles granted to it, so span minus countdown is the time elapsed since
the last event. When it expires, `cpu_event` commits that time to the
slice, timer and guest frame, takes a pending interrupt and grants time
up to the nearest deadline. Instructions no
longer update the timer and frame counters or test for interrupts.

Timer expiry stays exact to the instruction. The 7up interrupt handler
ends the span in place if it interrupted code that keeps the countdown in
its register (the ranges in `_kick_ranges`). Otherwise it leaves a note
that is tested before such code runs again. C code uses that register for
values of its own, so it must not call into those ranges unless `LOW_RUN` is
clear, as the CD handlers in `ext2.S` do. CLI, PLP and RTI force an event
if an interrupt is due, so unmasking one takes effect at once.

`src/cpu/idle.c` recognizes short loops that only wait for memory to
change, including the HuC runtime's loop with its random seed counter, and
skips whole iterations up to the next event. If the guest already finished
its frame, the V810 halts until the VBlank.

The translator also handles wait loops that call subroutines, like the title
screen of Valis. It tries one iteration and logs its writes. If registers
and memory end up as they were, whole iterations are skipped up to the next
event. Loops that never qualify are tried less and less often, then no more.
Bytes below the stack pointer may differ, since an interrupt leaves its own there. Without
that the title of Valis stayed at 25% even when the logo stood still.
`tests/waitloop.py` compares such loops with the interpreter.

These figures compare 004aa42 with the event scheduler using the same
toolchain, flags and emulator:

| Measurement | 004aa42 | Event scheduler | Change |
| --- | ---: | ---: | ---: |
| Register and branch, loops | 12,951 | 17,677 | +36% |
| Indexed RAM, loops | 2,968 | 4,755 | +60% |
| Timer and arithmetic, loops | 2,672 | 3,939 | +47% |
| IRQ enabled, loops | 38,087 | 47,717 | +25% |
| Valis opening, PC-FX frames | 2,048 | 1,108 | -46% |

The Valis gain also includes the VBlank latch. Previously a VBlank that
arrived just before the frame deadline was dropped, and the guest waited
for the following one.

`tests/valisprof.py` lists the hottest V810 code while Valis runs. Point
PCFX_HEADLESS_PROF at a headless build made with `PROFILE=1` that
supports `--swap-disc`.

## Translator

The default core, `jit`, adds a HuC6280 to V810 translator (`src/cpu/jit`)
to the assembly interpreter. `make CPU_CORE=asm` leaves it out. The
translator has only run in the emulator, not on a console. JIT_PLAN.md has
the reasoning behind the design. What was built differs in a few points:

- A block starts at an address reached twice and runs to the next
  jump, backward branch or unsupported instruction, at most 32
  instructions or 120 cycles. Links between blocks of a page, and to page 7 as long as
  its bank has never changed, are patched in place. Up to 60 blocks are translated per guest frame, or 250 in the Super CD
  build, where a frame with so much new code is lost anyway and interpreting the rest takes longer. That did not help the Arcade Card build.
- A block subtracts its cycles first. If a raster interrupt falls inside, it
  leaves to the interpreter, which takes it at the exact instruction. A block
  or wait loop finishes before any other event, so a timer interrupt can come
  up to 120 cycles late. With a timer period of `TIMER_EXACT` (2048) cycles or more it is exact too,
  since the turbo-tests count cycles that way. So is the first expiry after a start, whatever the period. Uwol has a faster one and would lose a fifth of its speed. The test mode (`DET=1`) is exact for all of them.
- Translated code runs in fast mode with work RAM in page 1. It is specialized
  for the pages that hold I/O. If a guest settles on another layout, as NES
  ports with work RAM in page 0 do, all code is dropped and translated again
  for that one. Interrupt handlers may map I/O to page 0 for a moment. That
  part is interpreted.
- A is only masked to 8 bits when something needs it, and SAX only swaps the
  roles of two registers until the block ends.
- Two instruction groups that handle the low and high byte of a 16-bit value in
  work RAM (add, subtract, move, shift, clear) become one 16-bit operation.
  `-DNO_PAIRS` turns that off.
- The translator looks up to 12 instructions (six in CD RAM) past the end of a block. Flags and
  A are left wrong if they get overwritten there before anything reads them.
  An interrupt may save such a value, but nobody uses it. The test mode does
  without this unless `DET_LOOSE=1`.
- Adding a carry to the upper bytes of a sum is skipped if there is none. If the
  flags are needed after it, that goes for all bytes but the last.
- `SEC / LDA (p),Y / SBC (p+4),Y / STA / LDA (p+2),Y / SBC (p+6),Y`, the heart of
  multiplications with tables of squares, is one call (`_rt_diff`). Blocks that
  get too long end before such a group instead of inside it.
- The decompressor that Valis uses for its pictures calls five subroutines per byte.
  `lz_at` recognizes its code, wherever it was loaded, and `rt_lz` does whole steps of
  it that end before the next event, with the cycles they take on the PC Engine. The
  translated code does the rest. `-DNO_LZ` turns this off, as does the test mode
  without `DET_LOOSE=1`.
- `kernel_at` does the same for two small loops in Valis, which cut a shape out of a picture and
  copy it to VRAM. It also finds the raster interrupt handler of Valis (`lines_at`), which is in 20
  programs on the disc with variables at different addresses. `-DNO_KERNELS` turns all of them off.
- A write to VDC port 2 and one to port 3 soon after become one call.
- A short subroutine in the same bank becomes part of the block that calls it,
  if it is straight code but for branches forward and leaves the stack alone.
  Then the return address is not written below the stack pointer either. The
  test mode writes it, unless `DET_LOOSE=1`. `-DNO_LEAF` turns this off.
- A loop that is left by a branch backward in its middle is one block. Blocks
  that are a whole loop load through pointers without a call.
- The interpreter runs everything else, code in work RAM, decimal
  mode, SET, most block transfers and access to the timer, $1402 and CD ports.
  Transfers of up to 4 bytes within work RAM and TIA of 2 bytes to the VDC are
  translated.
- An operand in CD RAM that the guest has changed twice is read when the block
  runs (`live_operand`): a value, the address of a load or store, or where a JMP goes. Otherwise each change would drop
  the translations of the bank. The interpreter still does the rest, like read-modify-write and JSR.
  Yuna rewrites the ST1 and ST2 operands for the next raster interrupt on nearly every line. Reading the
  changing bytes at run time, while keeping a single word write for adjacent ST1 and ST2, took the title
  from 184 to 226 guest frames in 700 fields and the start of the animated opening from 182 to 224.
  These were fields 3000 to 3700 in pcfxemu, with the English v1.0 disc inserted at 1400 and RUN at 2200
  to skip the story. For the opening, RUN and I alternated every 70 fields from 2200.
  `tests/cdcopy.py` checks the words with either operand changing or both,
  including separate writes.
- Yuna checks eight possible splits on every scanline. In the Super CD build, `yuna_at` checks the instructions
  of the interrupt handler and its subroutine, wherever they moved in the current overlay. During a wait for the
  frame counter or a bit of $2043, `yuna_lines` advances the counter and the two operands together, up to the
  next split or other event. The guest still runs the callbacks, the end of the frame and interrupts during
  active work. The same 700 fields now give 700 guest frames on the title and about 635 in the opening.
- A bank of CD RAM with translated code is write protected. A store that
  hits translated bytes drops all code of that bank. `LOW_JCODE` has the map of
  translated bytes for each page, so other stores to the bank are quick.
- If only the timer ran out, `jit_event` takes the interrupt without leaving translated code, and RTI
  goes straight back. Everything else about events is still up to `cpu_event`. Uwol takes 117 of these
  interrupts per frame and needs a fifth fewer cycles. `-DNO_FAST_EVENT=1` turns both off, and the test
  mode takes all events in `cpu_event`.
- Code size matters more than instruction count: the 1 KiB instruction
  cache rarely keeps a block until its next run. Longer sequences are
  shared routines in `rt.S`. Loops that copy to VRAM, also those
  split into two blocks, are placed so that they do not share cache lines with
  the routines they call in `vdc.S`.

Translating is a large part of the time at scene changes, so its cost matters
too. A block takes about 1 ms, and a game that did something for the first time could stand still for two
frames. `jit_ahead` translates where existing blocks lead while the guest waits for its
VBlank, which cuts the time lost by far. Each address is queued with the banks that the code there
will see (`comes`), as most calls go to pages whose bank changes all the time. A queue of 256 lost a
thousand of them at the start of a stage. Following jump tables as well made Valis worse, since many
entries belong to code that is not loaded, and a store to data that was taken for code drops the bank. Three equal bytes
of an instruction with operands are taken for free memory (`FF FF FF`) and not followed: that was most of what Valis had in the cache. A
cache that is half full is emptied after a read from the disc, so that it does not fill up in the middle of a
stage. Translating fewer blocks per frame instead makes it worse, since
the interpreter then runs the loops among them. The tables and state of the translator are in low RAM (see `low.h`), and
only the instruction cache entry at the start of a new block is cleared.

Where a block lands in the instruction cache changes the speed by a percent or
two. To compare two versions, average some builds with different `-DJIT_PAD=n`
(bytes, a multiple of 8), which moves all blocks.
The most used runtime routines are next to each other and end where those of
`vdc.S` begin (`RT_PAD` in `jit.h`), so they never evict each other. They, the memory routines (`MEM_PAD` in
`memintf.S`) and the start of the translated code (in `rt.S`) are at fixed places
in the cache. The Fractal Engine demo is 2% slower if the latter moves by half
the cache. `src/cpu/jit/rt2.S` is linked last and has a fixed place too (`RT2_PAD`), so its routines do not move any
others. New runtime code belongs there: the same routines in the middle of `rt.S` made Sapphire take 3% more cycles.

The block tables take 256 KiB, or 384 KiB in builds without HuCards (see `jit.h`). The cache takes 512 KiB in builds without HuCards and 192 KiB with them.
The Arcade Card leaves less for both. The tables have 15 bits for the place of a block, so blocks start at
multiples of 16 bytes if the cache is larger than 256 KiB. Asuka 120% Maxima needs this: with 192 KiB, all of its code was
dropped 8 to 10 times in 9500 frames, and the guest ran at 71% on average, loads included. It is 86% now, and 96 to
100% in the fights. With 16 tables they ran out once, as work RAM needs one too. Valis and Fray fit in 192 KiB as far as they were played.

### Speed

Share of full speed over guest frames 200 to 1700 with scripted input
(`python3 tests/speed.py --core jit`, mean of four `JIT_PAD` for jit), and PC-FX frames for 380 ticks of
the Valis opening:

| | asm | jit |
| --- | ---: | ---: |
| Bugcatcher | 19.2% | 95.3% |
| Keith Courage | 28.8% | 98.2% |
| Reflectron | 35.5% | 99.7% |
| Super Mario Bros. port | 20.0% | 99.7% |
| Uwol | 23.7% | 95.4% |
| Fractal Engine demo | 7.1% | 95.7% |
| Valis opening, frames | 523 | 379 |

Keith Courage and Reflectron only fall behind at scene changes. Code in
work RAM and slow mode is up to 50% slower than with `asm`, since each
instruction there also looks for translated code.

### Checks

| Command | Checks |
| --- | --- |
| `tests/turbo.py` | Results of the turbo-tests in `rom_tests`, which compare with a real console, against the list of known failures. `vce` and `geometry` only run if named. The known ones do not depend on where the code is (four `JIT_PAD`) |
| `tests/marr.py` | After a write to the low byte of MARR alone, reads and copies give the same words as a model on both cores |
| `tests/lockstep.py` | Both cores compute the same registers, RAM and VDC state on every card in `tests/roms` |
| `tests/opcodes.py OLDTREE` | Each instruction of the interpreter does the same as in another version of the source, from random states, also with decimal mode and T, which the translator leaves to the interpreter |
| `tests/jitfuzz.py` | The same for random programs in ROM and CD RAM that also patch themselves and cross banks. Odd seeds use the memory layout of NES ports. Try `--defs=-DJIT_FLUSH_EVERY=37`, and `--memory 2 --defs=-DJIT_TABLES=5` for the Arcade build |
| `tests/raster.py` | A split screen stays in place on both cores while the guest is busy, a picture that scrolls every line on its own is right, and interrupts do not change pad reads |
| `tests/sprites.py` | No sprites drop out when the guest is too slow for the display |
| `tests/blocks.py` | Block transfers through several banks, with any overlap and to VRAM, move the same bytes as a model |
| `tests/valisbar.py CUE [DISC]` | The status bar of Valis stays in place in random fights, where the guest is late. Prints lost fields too |
| `tests/border.py` | The border and the area behind a small picture have their own colors |
| `tests/palette.py` | Byte writes and block transfers match a model in both guest and TETSU RAM, with no active-display writes in pcfxemu |
| `tests/waitloop.py` | Skipping wait loops with subroutine calls leaves the same state as running them |
| `tests/unpack.py` | The native decompressor for Valis leaves the same state as the guest code, on random data with interrupts in between |
| `tests/kernels.py` | The same for the loops in `kernel_at` and `loops.c` |
| `tests/lines.py` | The native raster interrupt handler leaves the same state as the guest code, and the lines it does together show the same picture |
| `tests/latesites.py` | A raster interrupt for the next line is asked for in time by translated code if it is by the interpreter, with hundreds of other blocks that write to the VDC |
| `tests/yuna.py` | Yuna's two raster waits run faster with identical pictures, callbacks and counters. Checks busy code and a change to the handler too |
| `tests/rows.py` | The native version of Sapphire's raster interrupt routine shows the same picture and leaves the same variables as the guest code, and is faster. No line may be wrong in any of 31 frames in a row |
| `tests/cdcopy.py` | The BIOS calls that copy move the right data between the disc, RAM, VRAM and ADPCM RAM |
| `tests/bios.py` | About 200 calls leave the same registers, variables, VRAM, colors and ADPCM RAM with the native BIOS as the System Card did, of which `tests/bios.json.gz` is a recording. What the card's loops leave behind by chance is listed there and skipped |
| `tests/onedisc.py` | The disc with two programs starts the right one, also if a game looks for the Arcade Card late, with sound and interrupts running |
| `tests/drivehang.py` | Audio plays on after the drive stopped for good in the middle of an answer, in each phase of the bus. Needs a pcfxemu with `PCFX_CD_SUBQ_HANG` |
| `tests/saves.py` | Checks folder layout, migration from root, cold boots, full memory and missing cards. MODE switches lead back to the menu from both programs |
| `tests/arcade.py` | Random use of the ports, registers and shifter of the Arcade Card gives the same as a model, with addresses around the borders between its kinds of memory, and so does Sapphire's multiplication |
| `tests/speed.py` | Speed, and that no card froze |
| `tests/jitdump.py` | Disassembles translated blocks from a RAM dump, with `v810-objdump` |

Put headerless HuCards in `tests/roms`, which Git ignores. Lockstep builds
with `DET=1`: VBlank, raster interrupts and input then follow guest time, and
a hash of the state is logged each guest frame. With `--loose`, lockstep and
jitfuzz test the flags left out at the end of blocks, and do not compare A, the
flags and the stack. The interpreter is slow, so
compare two builds of the translator to get further into a game:
`tests/lockstep.py --cores jit,jit --guest 1100 --defs="-DMAXINS=1 -DMAXCYC=90"`. The other suites test the
interpreter alone with `MAKEFLAGS=CPU_CORE=asm python3 tests/...`.

### Results of the console, 2026-12-27 (revision e32e868)

Only "Chips and pictures", 27 differences.

- N01 to N05: see NMIs on a console.
- Revision c269992 stopped in C01 with an illegal opcode (ECR FF90) at `_held`, behind the code that the test wrote. It clears 3 entries of the cache
  from 127 on, and clears end at 127, so the entry with the new return was old. The CPU ran on through the zeros behind the buffer. That is a mistake of the
  test, which now puts returns everywhere. The translator clears all of the cache.
- Interrupts were alive to the end (the last line has 0 after IRQ), and the lines of picture P2 wave. So they were not lost to
  the chip tests as such; the first recording had them gone after "Everything".
- C18, C19: clearing entries of the instruction cache does as told, but ends at entry 127 and does not go on at 0. C02 fits that: its
  3 failures are all at places that are 3 past a multiple of 4, as the one at entry 127 is. C01 had 1 failure instead of 130, but
  C14 and C15 did not count it; not explained. The translator clears all of the cache, which does not depend on this.
- A43 to A46: a byte written to a VDC port is a whole word with the other half 0, at the odd address the upper half. A byte read takes
  its half and also moves MARR on. pcfxemu now does the same, and ends a clear at entry 127.
- C04, C05, C07 to C12 and K03 take 1 clock per round of their loop more than in pcfxemu, C03 and C06 none. So ports are not slower
  as such, it is something in the loops. K04 takes 4 more per word. Not in pcfxemu yet.
