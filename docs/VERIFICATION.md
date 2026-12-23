# Verification record

Date: 2026-12-24
Scope: companion `advanced-sequencer-base` 0.1.2 and Playhead module
`advanced-sequencer` 0.2.5-experimental on official core-dt2 1.2, including
the stock pattern-boundary grid display fix, pre-roll start, live-record
destination and TELOS-ready packaging.

## Inputs and toolchain

| Input | Value |
|---|---|
| Stock firmware | `Digitakt_II_OS1.17.syx`, 1,882,016 bytes, SHA-256 `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Elekloader | v0.12.1, commit `fc371e30e31bae089ac869bcb82df07548e3c55e` |
| Core package | official `core-dt2 1.2` release asset, SHA-256 `c567e4583a2789573ec82574387755992ad08a444acd8d1d1fb8d8709410861b` |
| TELOS package | official `telos-0.4-dt2-1.17.elemod`, 216,577 bytes, SHA-256 `8f1f0f29abe9fbec0cd24721ac19f3e2067f75e1831d516d0c16325bab4f8f0a` |
| Compiler | `m68k-elf-gcc (GCC) 16.2.0` |
| Linker | `GNU ld (GNU Binutils) 2.47.20260726` |
| Build environment | Docker image `modwerk-source-tools:latest` (Python 3.12.3), re-executed by `build.py` |

The build command was:

```sh
python3 build.py --stock /path/to/Digitakt_II_OS1.17.syx
```

## Packages and image

- `advanced-sequencer-base-0.1.2.elemod`: 35,801 bytes, SHA-256
  `1017f8618acacd609d9479af84b79d5766ca2aa72f7e23088a34cb97be8bc663`
  - `.run` 7,100, `.fast` 0, `.bss` 33,272
  - 4 sites, 182 relocations, imports nothing
  - TELOS title: `ADV-SEQ-BASE`
- `advanced-sequencer-0.2.5-experimental.elemod`: 182,590 bytes, SHA-256
  `7dba37a38ad1cc1b1089e940f9a8b3eff5dec11300bdfd21b826326a7ad0c786`
  - `.run` 35,232, `.fast` 0, `.bss` 17,828
  - 38 sites, 864 relocations
  - TELOS title: `ADV-SEQ`
  - imports: `core_active_pattern`, `core_block_get`,
    `core_blocks_adopt_tail`, `core_blocks_init_all`,
    `core_blocks_loader_post`, `core_blocks_loader_pre`,
    `core_blocks_pattern_init`, `core_blocks_pattern_ready`,
    `core_blocks_pattern_reserve`, `core_blocks_rebuild_rows`,
    `core_blocks_register`, `core_blocks_storage_changed`, `fw_fillrect`,
    `fw_invalidate`, `fw_led_set`, `fw_textf`, `poc_mram_mark`,
    `poc_mram_sync`
  - includes `drive_init` (TELOS after-link bring-up)
- `dt2-advanced-sequencer.syx`: 1,958,304 bytes, SHA-256
  `db5fb96aa0803a4bb6f55d0992cef47aef110293b33fa0fca2a9b25de19e50f2`,
  OS version `ASQ1`

Lint results:

```text
OK: advanced-sequencer-base 0.1.2 (format 2) for Digitakt II 1.17: 4 sites, sections {'.run': 7100, '.bss': 33272}, imports none
OK: links as core 1.2 > advanced-sequencer-base 0.1.2; RAM 46772 of 262144 bytes, fast SRAM 0 of 3840
OK: advanced-sequencer 0.2.5-experimental (format 2) for Digitakt II 1.17: 38 sites, sections {'.run': 35232, '.bss': 17828}, imports ...
OK: links as core 1.2 > advanced-sequencer 0.2.5-experimental > advanced-sequencer-base 0.1.2; RAM 99844 of 262144 bytes, fast SRAM 0 of 3840
```

Patch result:

```text
the mods combine: no overlaps, stock bytes as expected, code sites whole instructions
linked core 1.2, advanced-sequencer 0.2.5-experimental, advanced-sequencer-base 0.1.2:
  RAM 0x47f00000-0x47f18604 (162300 bytes spare), .fast to 0x8000f100 (3840 spare),
  blob 46996 bytes
packed the main OS: 3322612 -> 1207756 bytes
verified: sections 2, 4, 5, 7, 8, byte for byte; the main OS depacks to the patched image in place
flash ends 0x1f93d0 (1600560 bytes spare)
```

## TELOS

TELOS image built from official core 1.2 + TELOS 0.4 (no workspace mods):
`build/telos/dt2-telos-0.4-core1.2.syx`, 1,961,632 bytes, SHA-256
`b17d66425da6eef6d477db85f7fbda0ad3b3ca203883e4430ff95fae7a5edfc8`,
version `TL04`, emulator boot `phase=ready`, `main_ui_reached=True`,
`dsp=sharc`, `dsp_core=dt2-1.17`.

Elekloader's `telos_ready` check against that TELOS image:

```text
digitakt-mk2 1.17: 2 mods: 1 loads, 1 loads-with, 0 needs-flashed, 0 refused
advanced-sequencer-base 0.1.2             loads
advanced-sequencer 0.2.5-experimental     loads-with (with advanced-sequencer-base)
```

The full TELOS store upload/boot sequence was exercised in the emulator on
0.2.3; the same storage and TELOS path passes `telos_ready` for 0.2.5.

## Grid playhead display and stock boundary fix (0.2.5)

The stock audio/MIDI builder schedules the next stock step one step ahead,
while the stock grid getter `FUN_400d67fe` returns the sounding step
(`PREV_STEP`). The stock handler updates `PREV_STEP` and posts its display-poll
event (`DAT_4020e2ac`, type 7) before the engine builder for the next stock
step runs. At the pattern boundary the stock also cancels the pending track
event and calls the builder again with a resynchronized stock step to
reschedule that boundary. Under FREE/PTN CHG this resync is not a Playhead
step: the stock step is not the sequential successor of the last built stock
step.

The 0.2.5 fix:

- `core_playhead_builder_step` detects the first live build after the armed
  stock boundary when the stock step is non-sequential for FREE/PTN CHG. It
  keeps `s_phase`, reschedules the already-resolved upcoming step, and leaves
  the sounding `s_display_step` cache unchanged. The real track step update
  after the boundary advances the engine once, without skipping a step or
  double-advancing near the pattern reset.
- While `TRANSPORT == 1`, `core_playhead_grid_step` returns `s_resolved` when
  the last built stock step equals `PREV_STEP` (the poll happens after the
  stock step update and before the next engine build), otherwise it returns
  the cached sounding `s_display_step`. Stopped/paused display and fallback
  use the same cache. The grid therefore follows the engine's own step
  sequence across stock native resets without the FREE/PTN CHG LED reset or
  first-step skip.
- `core_playhead_display_step_at()` remains the phase-table mapping for live
  recording; audio/trig resolution uses the engine step sequence.

Verified on image `db5fb96a...` (1,958,304 bytes) with `run.py` on DSP-enabled
`dt2-dsp-card`. Probes read the engine state and the stock grid display cache:

```text
FWD, length 16, stop -> play:
  start step  PREV_STEP=0, grid cache 0; next boundaries advance 1,2,3...
  wrap        step 15 -> step 0 at the cycle boundary
REV, length 16, stop -> play:
  start step  PREV_STEP=15, grid cache 15; next boundaries advance
              14,13,...; wrap continues 0 -> 15 at the cycle boundary
PEN window 4: grid cache/display 0,1,2,3,2,1,0,1 matches the sounding route
DIVIDE /2: suppressed builds keep the held LED; display advances when the
  previously resolved step starts sounding
pause -> resume: pause preview keeps the paused step; resume continues in
  order from the sounding step
FREE mode (length 4, FWD and REV): display wraps at the cycle without a
  reset jump
Stock boundary reset, track speed 1/4, length 16, RESET=FREE, stock RESET=16:
  grid cache continues 2,3,4,5,6 across the pattern boundary (no reset to 0
  and no skipped step); the boundary reschedule leaves the sounding cache
  unchanged and reschedules the already-resolved upcoming step
```

## Retained behavior (0.2.3 fixes)

- **Pre-roll:** a fresh start with click and pre-roll bars set leaves the
  stock count-down running while keeping the UI transport state and grid
  visible, then enters Playhead playback at phase 0 when the count-in ends.
  Emulator checks covered REC+PLAY count-in, live-rec quantization toggle,
  STOP, normal PLAY and pre-roll-off REC+PLAY.
- **Live-record destination:** the five stock resolver call sites
  (`0x401203d4`, `0x401205fc`, `0x4011f682`, `0x4011f79e`, `0x4011f8c4`)
  are wrapped by `core_playhead_live_step_call`. With track 0 in REV, a MIDI
  note and a panel TRIG key both recorded at physical Playhead step 13 while
  the stock target step was 1; only the expected track-0 flag word changed.
- **ASQ1 v4 storage:** 2,488 `[0xFF][five logical bytes]` rows at
  `pattern + 0xF000`, size `0x3A50`, keep the block skipped by the stock boot
  row scan; raw version-3 blocks at `0xF9C0` migrate on boot.

## Emulator evidence

All runs used `tools/emu/run.py` on `dt2-dsp-card` (DSP-enabled snapshot); the
flashed image was loaded through `firmware.load`.

- 0.2.5 image `db5fb96a...` (1,958,304 bytes) booted through the launcher to
  `phase=ready`, `main_ui_reached=True`; the launcher reported
  `firmware.syx_sha256` matching the build.
- The FWD/REV/PEN/DIVIDE/pause/FREE and speed-1/4 stock-boundary grid probes
  above ran on this image.
- `telos_ready` against the TELOS 0.4 core 1.2 image:
  `digitakt-mk2 1.17: 2 mods: 1 loads, 1 loads-with, 0 needs-flashed,
  0 refused`.

## Hardware

- **0.2.5-experimental / base 0.1.2** — **Status: PASS** on 2026-12-24,
  tester `lucent`, Digitakt II OS 1.17: image `db5fb96a…` (1,958,304 bytes,
  SHA-256
  `db5fb96aa0803a4bb6f55d0992cef47aef110293b33fa0fca2a9b25de19e50f2`),
  module package `7dba37a38ad1cc1b1089e940f9a8b3eff5dec11300bdfd21b826326a7ad0c786`,
  base package `1017f8618acacd609d9479af84b79d5766ca2aa72f7e23088a34cb97be8bc663`.
  Hardware test of the stock-boundary FREE/PTN CHG grid display fix reported
  working.
- **0.2.4-experimental / base 0.1.2** — **Status: PASS** on 2026-12-23,
  tester `lucent`, Digitakt II OS 1.17: image `30403a39…` (1,957,536 bytes,
  SHA-256
  `30403a394753e9b4c512866822e3968c6d3750ff78754fd72e3afde2576d038d`),
  module package `ea3537f6fb81888533669dccac5e5f9bf0267afb3e11c712132ac398730eb93d`,
  base package `1017f8618acacd609d9479af84b79d5766ca2aa72f7e23088a34cb97be8bc663`.
  The grid playhead starts on the correct step and tracks playback without
  lag or stutter.

## Limits / not yet verified

- **Stock P-lock marker dots:** intentionally not reproduced. The module's
  page UI, lock marker and red PAGE LED are module-side; the stock grid
  indicator count at `pattern+0x5510` is not written by this build.
- **Project format:** current `ASQ1` version 4 only. The boot migration covers
  a raw v3 block in the working project/arena; older saved slots still holding
  the raw v3 layout are not migrated.
- **TELOS:** Digitakt II TELOS 0.4 is marked beta in Elekloader's docs. The
  full store upload/boot workflow was exercised in the emulator on 0.2.3;
  0.2.5 passes the `telos_ready` check. The DT2 tick rate and wall-clock
  duration of TELOS's 300-tick crash guard remain unmeasured by TELOS.
- **Reproducibility:** package hashes depend on source bytes (including
  comments/embedded source hashes) and the pinned toolchain; a different
  compiler may produce different package bytes.
