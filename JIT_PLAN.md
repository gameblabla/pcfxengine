# Plan: reaching 60 fps with a HuC6280 → V810 translator

Written 2026-12-25 against commit 154c09c. All V810 figures come from
pcfxemu, whose CPU timing is fitted to console measurements. Nothing here has
been run on a real PC-FX yet.

## Status

Phases 1 to 5 are implemented, and `jit` is the default core. EMULATION.md describes the
result and its speed. Still open:

- Phase 0: the guest profiler patch is not in `tests/`. Lockstep compares two
  builds offline, once per guest frame, instead of after every block.
- Phase 1: Bugcatcher's split screen and the timer rate were not compared with
  the reference emulator.
- Phase 2: the average cost of an I/O write was not measured.
- Phase 3: only Reflectron reached 3,000 lockstep frames. The interpreter build
  got through 611 to 2,654 frames of the others in the time given.
- Phase 4: Uwol runs at 75%, not 100%. It takes 117 timer interrupts per frame.
  k was not measured. Keith Courage and Reflectron lose frames at scene changes.
- Phase 6: nothing has run on a console yet. `make CPU_CORE=asm` goes back
  to the interpreter. The old
  `src/cpu/jitc` can no longer be selected but its files are still there.

## 1. Summary

- We need a translator (JIT). The interpreter costs 21–45 V810 clocks per
  guest cycle and the budget is 3.0. No interpreter tuning closes that gap.
- A JIT alone is not enough. Guests spend 33–92% of their time in wait loops.
  Those have to be skipped, not executed quickly.
- Order of work: measurement tools, idle skipping, I/O fast paths, then the
  translator. The first three also help the interpreter, which stays as the
  fallback and as the reference for testing.
- Expected result: 60 fps in Keith Courage, Reflectron, Uwol and most of
  Valis. Bugcatcher is borderline. Frames where the guest is 100% busy
  (loading, decompression) will still slow down.

## 2. Where we are

Speed = guest frames completed per PC-FX frame. 100% is 60 fps.

| Game | Now | Idle-skip prototype |
| --- | ---: | ---: |
| Keith Courage (region set to US) | 8% | 21% |
| Reflectron | 8% | 28% |
| Uwol | 8% | 21% |
| Bugcatcher | 8% | invalid, see below |
| Valis opening (392 ticks) | 34% | 34% |

HuCards were measured over PC-FX frames 3200–4200 with RUN pressed
periodically. The faster build reaches later scenes, so the two columns do not
cover identical game content. Phase 0 fixes that.

The prototype used a hardcoded list of loop addresses. It broke Bugcatcher's
split screen while reporting 87%, so that number is discarded. Valis did not
move because its opening waits on `CMP / BEQ`, which the core already handles.

### What the guest does

Measured by instrumenting the PC Engine reference emulator
(`mednafenPceDev-main`). A frame is 119,660 guest cycles.

| Workload | Busy cycles/frame | Busy | I/O writes/frame | IRQs/frame |
| --- | ---: | ---: | ---: | ---: |
| Keith Courage, level 1 | 11,266 | 9% | 843 | 6 |
| Reflectron | 16,016 | 13% | 618 | 3 |
| Uwol | 9,148 | 8% | 148 | 116 |
| Bugcatcher | 79,674 | 67% | 1,105 | 3 |
| Valis, opening | 18,441 | 16% | 1,403 | 1 |
| Valis, intro scenes | 35,913 | 30% | 1,791 | 2 |

Valis gameplay was not reached. The intro scenes include frames that are 100%
busy.

Wait loops found:

| Loop | Used by |
| --- | --- |
| `LDA zp / BIT #n / BEQ` | Keith Courage |
| `INC lo / BNE / INC hi / CMP abs / BEQ` (HuC vsync, bumps a random seed) | Reflectron, Uwol, Bugcatcher |
| `TXA / CMP zp / BNE` | Valis |
| `LDA abs / AND #n / BEQ` | Valis |
| `LDA (zp) / BNE` | Valis |
| `CMP abs / BEQ` | Valis (already handled) |

### Cost of executing a guest cycle

Timed with the PC-FX hardware timer, instruction cache on. "Translated" is
hand-written code in the style the translator should emit, including the cycle
countdown and exit test.

| Guest code | Interpreter | Translated | Ratio |
| --- | ---: | ---: | ---: |
| `DEX / BNE` | 20.7 | 2.15 | 9.6× |
| `LDA abs,X / EOR / STA abs,X / DEX / BNE` | 27.1 | 1.58 | 17× |
| `LDA zp / CLC / ADC / STA zp / DEX / BNE` | 32.8 | 1.22 | 27× |
| 6 KB straight-line mix, never cached | 44.7 | 3.52 | 13× |

Units are V810 clocks per guest cycle. **Budget at 100% busy: 3.0.**

Facts that shape the generated code:

- A guest RAM load costs 6–8 V810 clocks (page change, address stall).
- The instruction cache is 1 KB. A miss costs about 11 clocks plus one per
  word, so cold code is limited by its size in bytes.
- A conditional branch right after a flag-setting instruction stalls 2 clocks.
- Clearing one cache entry costs 43 clocks, clearing all 128 costs 309.

## 3. Budget and forecast

    clocks per frame = busy cycles × k + I/O writes × c + fixed costs
    available        = 358,989

Targets: **k ≤ 5** overall (hand-written code gives 1.2–3.5, the rest is
allowance for dispatch, bank lookups and exits), **c ≤ 60**, fixed ≤ 10%.

| Workload | CPU | I/O | Total before fixed costs |
| --- | ---: | ---: | ---: |
| Keith Courage | 56k | 51k | 30% |
| Reflectron | 80k | 37k | 33% |
| Uwol (plus about 23k for IRQs) | 46k | 9k | 22% |
| Valis, opening | 92k | 84k | 49% |
| Valis, intro scenes | 180k | 107k | 80% |
| Bugcatcher, k = 5 | 398k | 66k | 129% |
| Bugcatcher, k = 3.5 | 279k | 66k | 96% |

The model matches today's core: Valis at k = 44 plus I/O and idle burn
predicts 1.08M clocks per guest frame, measured 1.015M. The JIT rows are
forecasts, and `c = 60` is a target rather than a measurement.

## 4. Design

### 4.1 Division of labour

The interpreter stays and handles everything rare or awkward. Translated code
runs only while all of these hold ("JIT mode"):

- CPU in fast mode (CSH), D = 0, T = 0
- MPR0 = $FF (I/O) and MPR1 = $F8 (work RAM)
- no other MPR selects bank $FF

They are checked when entering translated code and after CSL, SED, SET, PLP,
RTI and TAM. This removes these checks from every generated instruction.

**Never translate code in bank $F8.** HuC games rewrite a block-transfer stub
in work RAM on every call, and nearly all guest stores go to that bank.
Leaving it to the interpreter means stores to work RAM need no protection.

### 4.2 Exact timing

A block may run only if no event falls inside it. Its prologue subtracts the
block's cycle cost from the countdown. If the result is not positive, it adds
the cost back and lets the interpreter step to the event.

IRQs and timer expiry therefore land on the same guest instruction in both
cores. That keeps the current accuracy and makes lockstep testing possible.

Block transfers, CLI, RTI, TAM and writes to $1402 end a block.

### 4.3 Registers

The mapping matches `src/cpu/asm/core.S`, so switching cores is a jump.

| V810 | Contents |
| --- | --- |
| r26, r25, r24 | A, X, Y (zero-extended) |
| r28 | S as $21xx |
| r27 | P: V, D, I, T, B |
| r23 | last result, from which N and Z are derived |
| r22 | carry, 0 or 1 |
| r20 | cycle countdown |
| r18 | host address of work RAM |
| r5 | `g_cpu`, extended with the MPR pointer tables |
| r10–r17, r19 | temporaries |

r22 and r23 are interpreter temporaries that are free between instructions.
Exit stubs fold carry and N/Z into P and load r29 with the guest PC. r18 must
be reloaded after calls into C.

### 4.4 Finding translated code

- Key: physical bank and logical page. The logical page matters because
  absolute addresses and JSR depend on it.
- Each (bank, page) pair that contains translated code gets a table of 8,192
  16-bit entries (16 KB) holding code-cache offsets. TAM switches the active
  table pointer for that page.
- The workloads used 2–10 code banks each, so a pool of 16 tables (256 KB) is
  enough. When it runs out, flush.
- Branches within a bank are linked directly. Jumps to another page, RTS and
  indirect jumps go through the table (about 25 clocks).

### 4.5 Memory accesses

| Access | Generated code |
| --- | --- |
| Zero page, stack, `abs` in $2000–$3FFF | direct load/store from r18 |
| `abs` in pages 2–7, read | pointer from `g_cpu`, then load |
| `abs` in pages 2–7, write | same, with a null test for protected banks |
| `abs` in $0000–$1FFF | call to the specific handler, chosen at translation |
| `(zp)`, `(zp),Y`, `(zp,X)` | shared helper, null pointer means I/O |
| Indexed access that may cross a page | shared helper |

ROM writes keep going to the existing sink.

### 4.6 Modified code

- HuCard ROM cannot change, so it needs nothing.
- When code in a CD RAM bank is translated, that bank's write pointer becomes
  null. Stores then take a slow path that does the write and checks a bitmap of
  translated bytes.
- A store that hits translated code drops the whole bank's table, removes the
  protection and returns to the interpreter after the current instruction.
- Only branches inside a bank are linked, so no live code can jump into a
  dropped bank. Its memory is reused only after a full flush.

Valis makes about 150 stores per frame into CD RAM banks that hold code. The
ones that hit old code are overlay reloads, so invalidations should be rare.
CD reads and ADPCM DMA into RAM must use the same check.

### 4.7 Code cache

- 192 KB, filled linearly, full flush when exhausted. The games executed
  1–16 KB of distinct guest code, and the hand-written mix grew 3.6×.
- After writing a block, clear the instruction cache (309 clocks).
- Translate on the 8th execution of a block, so one-off code stays interpreted.
- New blocks per frame are normally 0–28, with peaks near 670 at scene changes.
  Cap translation time per frame so a scene change does not stall audio.

Memory needed is about 500 KB for cache, tables, bitmaps and translator:

| Configuration | Free now (after 16 KB stack) |
| --- | ---: |
| 256 KB HuCard, no System Card | 1.54 MB |
| CD only | 1.29 MB |
| 256 KB HuCard + System Card | 1.04 MB |

A 1 MB HuCard with the System Card needs a smaller cache and table pool.

### 4.8 Translator passes

1. **Decode** until a control transfer, the end of the 8 KB page, or 32
   instructions. An instruction that straddles a page is left to the
   interpreter.
2. **Liveness**, backwards, for N/Z, C and V. Most flag results are never read.
3. **Emit** from templates, preferring 16-bit encodings.
4. **Combine** common pairs: compare + branch, `DEX / BNE`, load + branch,
   `CLC / ADC`, `SEC / SBC`, `ST1 / ST2`.
5. **Schedule** one useful instruction between a flag write and its branch.
6. **Link** to existing blocks in the same bank and patch waiting exits.

Write it in C with a small assembly runtime. The prototype in
`src/cpu/jitc/test/` is worth keeping only as an opcode reference: its emitter
macros recurse, memory access ignores the MPRs, and its fixed 2 KB blocks would
use 512 KB.

### 4.9 Idle loops

Classify a short backward loop once, then cache the verdict by physical PC.

- **Pure**: no stores, no I/O reads, and registers at the end depend only on
  memory. Repeating it changes nothing until an interrupt.
- **Counting**: as above, plus an `INC` chain on RAM. Skip n iterations and
  add n to the counter, which keeps the HuC random seed correct.

Skip whole iterations up to the next deadline (timer, frame or slice), so the
loop phase stays exact. Once the guest frame is over and it is waiting for the
physical VBlank, guest time must stand still. Otherwise the guest timer runs
too fast and music speeds up. Use the V810 `halt` instruction there.

Raster interrupts come from the real 7up in real time. If one is enabled, skip
only to its expected line. This is the likely cause of the Bugcatcher failure
and must be confirmed in Phase 1.

## 5. Phases

Each phase ends with a commit and must leave all existing tests passing.

### Phase 0: measurement and correctness base

1. Add the speed metric (guest frames per PC-FX frame) as `tests/speed.py`,
   run from saved states or scripted input so scenes match between builds.
2. Add the guest profiler patch for the reference emulator under `tests/`.
3. Add a build option for the console region. Keith Courage is black today
   because `ioprt.S` always reports a Japanese console. The dump itself is fine.
4. Boot HuCard tests through the BIOS. With `--pcfxboot` most HuCards run but
   show a black screen.
5. Write a lockstep test: run two cores from the same state and compare
   registers, countdown, RAM and the I/O write log after every block.
6. Get a gameplay state for Valis and at least two commercial HuCards.

**Done when** one command prints a speed table for all games.

### Phase 1: idle skipping and event cost

1. Loop classifier and skip as in 4.9, in the interpreter.
2. Jump to the next deadline instead of burning 256 cycles at a time. In the
   Valis opening, the idle burn and event code take about 19% of all clocks.
3. Let the 7up interrupt handler end the current span at once, then raise the
   256-cycle cap. Interrupts arrive sooner and polling costs less.

**Done when** idle time costs under 2% of a frame, Bugcatcher's split screen is
correct and the timer rate matches the reference emulator.

### Phase 2: I/O fast paths

1. Direct entry points for VDC select, low and high writes, and for
   `ST0/ST1/ST2`, with low/high data pairs merged into one port write.
2. VCE: write the hardware once per colour, on the high byte. Today each byte
   does a full address and colour update.
3. Fast paths for TIA to the VCE and for TII between RAM banks.
4. Read the pad once per frame instead of on every $1000 access.
5. Move ADPCM conversion (about 5% of the Valis opening) to a table.

**Done when** the average I/O write costs at most 60 clocks.

### Phase 3: minimal translator

1. Runtime: entry, exit stubs, tables, cache allocation, flush.
2. Loads, stores, transfers, logic, INC/DEC, compares, branches, JMP, JSR, RTS.
   Everything else exits to the interpreter.
3. HuCard ROM only. No linking, liveness or pair combining.
4. Replace the broken `CPU_CORE=jitc` with this core. Keep `asm` the default.

**Done when** lockstep passes on every HuCard for 3,000 frames and k ≤ 12.

**Decision point.** If k is above 12, find out why before continuing. The hand
measurements say a simple translator should beat that comfortably.

### Phase 4: optimisation

In this order, measuring after each: block linking, flag liveness, pair
combining, ADC/SBC/shifts/bit operations, inline I/O, scheduling, forward
branches with side exits so blocks are longer than today's average of 3
instructions.

**Done when** k ≤ 5, and Keith Courage, Reflectron and Uwol hold 100%.

### Phase 5: CD games

1. Bank protection and invalidation as in 4.6.
2. Hook CD loads and DMA.
3. Stress test: a guest program that patches its own code in CD RAM, including
   the instruction right after the store.

**Done when** the Valis opening takes at most 400 PC-FX frames for 392 ticks
(1,108 today) and the CD boot test passes.

### Phase 6: hardware and default

1. Test on a real PC-FX: cache clearing, timing and long runs.
2. Tune cache size, translation threshold and per-frame translation cap.
3. Make the JIT the default and update EMULATION.md.
4. Remove the old `jitc` files and the C core if nothing uses them.

## 6. Testing

| Check | Catches |
| --- | --- |
| Lockstep against the interpreter | translation errors, timing drift |
| Generated tests per opcode with all flag inputs | flag and liveness errors |
| `tests/cpu.py` run on both cores | slice, timer and bank-edge errors |
| I/O log compared with the reference emulator | event order |
| Screenshots at matching guest frames | visible regressions |
| Forced flush every N blocks | stale links and pointers |
| Speed table | performance regressions |

Lockstep needs a deterministic run. In that mode, drive VBlank from guest time
instead of the physical 7up.

## 7. Risks

| Risk | Response |
| --- | --- |
| Generated code is larger than estimated and always misses the cache | track bytes per guest instruction, move rare paths out of line |
| Games as busy as Bugcatcher miss 60 fps | expected, they slow down evenly. Phase 4 decides by how much |
| Idle skipping upsets raster effects | skip only to the next raster line, keep a per-game off switch |
| Timer interrupts bunch up when time is skipped, so music jitters | average rate stays right. If audible, pace skips with the PC-FX timer |
| Overlay loads cause repeated flushes | protection is lifted after the first hit and returns only with new code |
| Translation bursts at scene changes stall audio | threshold and per-frame cap |
| Emulator timing differs from hardware | test the Phase 3 build on a console before Phase 4 |

## 8. Out of scope

Arcade Card, SuperGrafx, 6-button pad, cycle-exact mid-scanline effects, slow
CPU mode in translated code, and ADPCM accuracy.
