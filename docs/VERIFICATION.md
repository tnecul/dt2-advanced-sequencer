# Verification record

Date: 2026-12-23
Scope: companion `advanced-sequencer-base` 0.1.2 and Playhead module
`advanced-sequencer` 0.2.4-experimental on official core-dt2 1.2, including
the grid playhead display fix, pre-roll start, live-record destination and
TELOS-ready packaging.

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
- `advanced-sequencer-0.2.4-experimental.elemod`: 178,930 bytes, SHA-256
  `ea3537f6fb81888533669dccac5e5f9bf0267afb3e11c712132ac398730eb93d`
  - `.run` 34,244, `.fast` 0, `.bss` 17,828
  - 38 sites, 846 relocations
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
- `dt2-advanced-sequencer.syx`: 1,957,536 bytes, SHA-256
  `30403a394753e9b4c512866822e3968c6d3750ff78754fd72e3afde2576d038d`,
  OS version `ASQ1`

Lint results:

```text
OK: advanced-sequencer-base 0.1.2 (format 2) for Digitakt II 1.17: 4 sites, sections {'.run': 7100, '.bss': 33272}, imports none
OK: links as core 1.2 > advanced-sequencer-base 0.1.2; RAM 46772 of 262144 bytes, fast SRAM 0 of 3840
OK: advanced-sequencer 0.2.4-experimental (format 2) for Digitakt II 1.17: 38 sites, sections {'.run': 34244, '.bss': 17828}, imports ...
OK: links as core 1.2 > advanced-sequencer 0.2.4-experimental > advanced-sequencer-base 0.1.2; RAM 98856 of 262144 bytes, fast SRAM 0 of 3840
```

Patch result:

```text
the mods combine: no overlaps, stock bytes as expected, code sites whole instructions
linked core 1.2, advanced-sequencer 0.2.4-experimental, advanced-sequencer-base 0.1.2:
  RAM 0x47f00000-0x47f18228 (163288 bytes spare), .fast to 0x8000f100 (3840 spare),
  blob 46008 bytes
packed the main OS: 3321624 -> 1207104 bytes
verified: sections 2, 4, 5, 7, 8, byte for byte; the main OS depacks to the patched image in place
flash ends 0x1f9140 (1601216 bytes spare)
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
advanced-sequencer 0.2.4-experimental     loads-with (with advanced-sequencer-base)
```

The full TELOS store upload/boot sequence was exercised in the emulator on
0.2.3; 0.2.4 keeps the same storage and TELOS path and passes `telos_ready`.

## Grid playhead display fix (0.2.4)

The stock audio/MIDI builder schedules the next stock step one step ahead,
while the stock grid getter `FUN_400d67fe` returns the sounding step
(`PREV_STEP`). The stock sequencer posts its display-poll event
(`DAT_4020e2ac`, type 7) after the tick loop updates `PREV_STEP`, but the
engine builder for the next stock step runs on the following tick. Caching a
builder step therefore either advanced the LED one step early (the original
first-step skip) or left the previous resolved step at the poll (starts
correctly, but shows the previous LED during playback).

The final fix:

- While `TRANSPORT == 1`, `core_playhead_grid_step` maps
  `PREV_STEP[track]` through `core_playhead_display_step_at()` at poll time,
  returning the sounding physical step at every stock boundary regardless of
  UI poll latency.
- `s_display_step` remains the stopped/paused display cache and fallback. On
  live builds it advances to the previously resolved sounding step (keeping
  the held step after a suppressed DIVIDE build); preview builds store the
  previewed step directly.
- Audio/trig resolution and step ordering are unchanged.

Verified on image `30403a39...` with `run.py` on DSP-enabled `dt2-dsp-card`.
Probes read the engine state and the stock grid LED bytes (`leds.get`;
GRID01..GRID16 are LED indices 25..40):

```text
FWD, length 16, stop -> play:
  start step  PREV_STEP=0, grid LED GRID01 active (0x11)
  next steps  grid LEDs advance to GRID02, GRID03, ... at each boundary
  wrap        last step GRID16; next cycle starts on GRID01
REV, length 16, stop -> play:
  start step  PREV_STEP=15, grid LED GRID16 active (0x11)
  next steps  grid LEDs advance to GRID15, GRID14, ... at each boundary
  wrap        GRID16 -> GRID15 ... -> GRID01 -> GRID16 at the cycle boundary
PEN window 4: grid cache/display 0,1,2,3,2,1,0,1 matches the sounding route
DIVIDE /2: suppressed builds keep the held LED; display advances when the
  previously resolved step starts sounding
pause -> resume: pause preview keeps the paused step; resume maps the stock
  sounding step through the phase table and continues in order
FREE mode (length 4, FWD and REV): display wraps at the cycle without a
  reset jump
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

- 0.2.4 image `30403a39...` (1,957,536 bytes) booted through the launcher to
  `phase=ready`, `main_ui_reached=True`; the launcher reported
  `firmware.syx_sha256` matching the build.
- The FWD/REV/PEN/DIVIDE/pause/FREE grid probes above ran on this image.
- `telos_ready` against the TELOS 0.4 core 1.2 image:
  `digitakt-mk2 1.17: 2 mods: 1 loads, 1 loads-with, 0 needs-flashed,
  0 refused`.

## Hardware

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
  0.2.4 passes the `telos_ready` check. The DT2 tick rate and wall-clock
  duration of TELOS's 300-tick crash guard remain unmeasured by TELOS.
- **Reproducibility:** package hashes depend on source bytes (including
  comments/embedded source hashes) and the pinned toolchain; a different
  compiler may produce different package bytes.
