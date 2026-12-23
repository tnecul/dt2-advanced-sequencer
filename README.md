# Advanced Sequencer for the Digitakt II

Elekloader-native format-2 mods for the Digitakt II OS 1.17 sequencer. The
current tree contains the shared companion and the Playhead module, built
against the official **core-dt2 1.2** package and loadable from **TELOS**.

This repository is independent of the legacy Modwerk workspace and its build
scripts. It ships no firmware, no stock OS data and no custom core.

## Contents

```text
mods/advanced-sequencer-base/   companion: block registry, BDIR, lifecycle,
                                loader staging, row rebuild, note-pool mirror
mods/advanced-sequencer/        Playhead module: ASQ1 block, engine and page
build.py                        pinned Elekloader build wrapper
docs/VERIFICATION.md            build, lint, TELOS and emulator evidence
tools/                          local Elekloader checkout and core package
                                (ignored; see Requirements)
```

### Companion

`advanced-sequencer-base` owns the generic per-pattern block registry
(`core_blocks_register`), pattern-tail adoption and reservation, stock loader
staging, stock row index/chain/bitmap rebuild (`core_blocks_rebuild_rows`),
the `BDIR` project directory contributed to the official `core_projdata`
table, the pattern lifecycle and the note-pool mirror (`poc_mram_mark` /
`poc_mram_sync`).

Its four hook sites are the stock project-created, pattern-init,
pattern-loader-pre and pattern-loader-post entries. Official core 1.2 owns
project and kit data persistence, so the old generation and kit-data hooks
are not part of this companion.

Module descriptors are registered at runtime through
`core_blocks_register()` rather than through an Elekloader `collections`
table, so the companion and modules do not need to be flashed: both are
TELOS-ready. The module also exposes a `drive_init` entry for TELOS's
after-link boot step; on flashed builds the same bring-up runs from the
first tick.

### Playhead module

`advanced-sequencer` (version `0.2.3-experimental`) registers its `ASQ1`
descriptor at runtime and stores the Playhead block as 2,488 physical rows
at `pattern + 0xF000`, size `0x3A50`, version 4, opening the
`ADVANCED SEQUENCER SETUP` page. It requires `core` and
`advanced-sequencer-base`.

Each physical row is `[0xFF][five logical bytes]`, carrying the unchanged
logical layout in `0x3090` bytes:

```text
0x000  16  header: 'ASQ1', version, header size, block size, CRC32
0x010 128  base table: 16 tracks x 8 bytes
0x090 12288 locks: 16 tracks x 128 steps x 6 bytes
0x3090     end
```

The leading `0xFF` makes the stock pattern row loader skip every row of the
block. TELOS links +Drive mods at `ev_fs_ready`, after the boot project decode
has already run the stock row loader, so this encoding keeps the block intact
during that unprotected boot scan. The module's boot init also adopts stock
rows out of the reserved range, reserves the bitmap, and migrates a raw
version-3 block from `pattern + 0xF9C0` into the new layout.

Pre-roll starts are left to the stock count-in path: when the metronome/click
is enabled and pre-roll bars are set, a fresh start clears the engine state
and calls stock `PLAY` directly instead of using the immediate-start
pause/preview pair. The transport state stays consistent during the count-in
(PLAY indication, live-rec quantization toggle and grid visibility), and
playback enters the Playhead engine at phase 0 when the count-in expires.

Live recording resolves its destination through the Playhead engine. All
five stock calls to the live/step step resolver `FUN_400d8e00` are wrapped by
`core_playhead_live_step_call`. While live recording is active on a Playhead
per-track pattern, the resolved stock step is translated through the phase
table to the physical Playhead step, preserving the stock micro-timing byte.
Quantized and unquantized timing keep their stock meaning; outside live
recording, on non-Playhead patterns, or during step recording the wrapper is
a pass-through.

## Deliberate changes from the legacy build

- Official `core-dt2 1.2` replaces the custom core. The module requires
  `core` and `advanced-sequencer-base`; the companion requires `core` 1.2.
- Both mods are format-2 `.elemod` packages built with Elekloader's SDK.
- Runtime descriptor registration replaces the `core_blocks` collection.
- Stock P-lock marker rows are not used: the legacy marker sites, storage IDs
  77/78, runtime rows 69/70 and `core_marker_*` API are gone.
- The Playhead block is stored in 0xFF-marked physical rows (version 4) so
  the stock row scan before TELOS links the mods skips it. Raw version 3
  blocks at `0xF9C0` are migrated on boot.
- Per-step Playhead locks remain in `ASQ1`. The module's own PAGE key LED is
  driven from module state; stock-grid P-lock markers are not written by this
  build.
- Compatibility with projects saved by the legacy Modwerk build is not a
  goal.

FX migration is a later step. The existing FX source still uses the legacy
marker API and is not part of this repository yet.

## Requirements

- **Stock firmware**: a legally obtained `Digitakt_II_OS1.17.syx` (1,882,016
  bytes, SHA-256
  `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`). It is
  not included.
- **Elekloader v0.12.1** checkout at `tools/elekloader`, commit
  `fc371e30e31bae089ac869bcb82df07548e3c55e`:

  ```sh
  git clone --depth 1 --branch v0.12.1 \
    https://github.com/elekloader/elekloader.git tools/elekloader
  ```

- **Official core-dt2 1.2** package at `tools/core/core-dt2-1.2.elemod`,
  SHA-256
  `c567e4583a2789573ec82574387755992ad08a444acd8d1d1fb8d8709410861b`:

  ```sh
  mkdir -p tools/core
  curl -fsSL -o tools/core/core-dt2-1.2.elemod \
    https://github.com/elekloader/elekloader/releases/download/v0.12.1/core-dt2-1.2.elemod
  ```

- **Toolchain**: Python 3.10+ and an `m68k-elf-` cross toolchain (tested with
  GCC 16.2.0 and binutils 2.47). If `m68k-elf-gcc` is not on `PATH`,
  `build.py` reruns itself in Docker with
  `ASQ_TOOLCHAIN_IMAGE` (default `modwerk-source-tools:latest`). Run the
  wrapper from a WSL/Linux shell when possible.

## Build

From the repository root:

```sh
python3 build.py --stock /path/to/Digitakt_II_OS1.17.syx
```

The wrapper builds both `.elemod` packages, lints them against official core
1.2 and the companion, and patches the stock image. Use `--out DIR` to change
the output directory (`build/out` by default), `--version TEXT` to change the
4-character OS version (default `ASQ1`), and `--no-patch` to stop after the
package lint.

Outputs in `build/out/` with the pinned inputs above:

| File | Bytes | SHA-256 |
|---|---:|---|
| `advanced-sequencer-base-0.1.2.elemod` | 35,801 | `1017f8618acacd609d9479af84b79d5766ca2aa72f7e23088a34cb97be8bc663` |
| `advanced-sequencer-0.2.3-experimental.elemod` | 178,397 | `cd0b194a76503fde119135365da54e7ebbedbc3d8d1ae69da97ebbbe0bbaa00c` |
| `dt2-advanced-sequencer.syx` | 1,957,664 | `a7a158fb32b5bb4b531eacb0cbd2b012e8a844b08c4e344a61b03639bfb3282f` |

## TELOS (load mods from the unit)

Both packages are **TELOS-ready** for Digitakt II OS 1.17 with official
core-dt2 1.2 + TELOS 0.4. The companion loads on its own; the module loads
with `advanced-sequencer-base` beside it in the store. No collections or
flashed companion needed. TELOS displays them with the short titles
`ADV-SEQ-BASE` and `ADV-SEQ`.

1. Flash once a build with core-dt2 1.2 + TELOS 0.4 (`telos-0.4-dt2-1.17.elemod`,
   SHA-256 `8f1f0f29abe9fbec0cd24721ac19f3e2067f75e1831d516d0c16325bab4f8f0a`):

   ```sh
   PYTHONPATH=tools/elekloader python3 -m elekloader.patch \
     --stock /path/to/Digitakt_II_OS1.17.syx \
     --mod tools/core/core-dt2-1.2.elemod \
     --mod /path/to/telos-0.4-dt2-1.17.elemod \
     --out build/telos/dt2-telos-0.4-core1.2.syx --version TL04
   ```

   A locally built image from 2026-12-21 is at
   `build/telos/dt2-telos-0.4-core1.2.syx` (1,961,632 bytes, SHA-256
   `b17d66425da6eef6d477db85f7fbda0ad3b3ca203883e4430ff95fae7a5edfc8`).

2. Send the two `.elemod` files to the unit's TELOS store (close Transfer and
   Overbridge first; use the TELOS view on the Shop or `tools/telos.py`):

   ```sh
   python tools/telos.py unit --device digitakt-mk2 --port "Digitakt II" \
     add advanced-sequencer-base-0.1.2.elemod advanced-sequencer-0.2.3-experimental.elemod
   python tools/telos.py unit --device digitakt-mk2 --port "Digitakt II" restart
   ```

   Then switch them in `SETTINGS > MODS (TELOS)`. TELOS does not touch the
   bootloader; the stock OS file always restores the unit. TELOS for the
   Digitakt II is marked beta in Elekloader's docs (emulator-tested, not yet
   hardware-tested by its maintainer).

   TELOS arms its store crash guard (`ARMD`, store sector 16) on every boot
   that links mods and clears it only after 300 ticks (about 10 seconds at
   the assumed 30 Hz tick rate). A restart or power-off before it clears
   leaves the guard set; the next boot deliberately links nothing once and
   shows enabled rows as `+ON`, then the following boot loads them normally.
   That is TELOS's one-safe-boot guard, not a module refusal (`E<n>`).

## Verification

Emulator checks ran through the Digitakt II research launcher on
`dt2-dsp-card` (DSP-enabled snapshot) on 2026-12-21 for 0.2.2 and
2026-12-23 for 0.2.3. Both images built with the pinned inputs boot to
`phase=ready`, `main_ui_reached=True`, `dsp=sharc`, `dsp_core=dt2-1.17`.
For 0.2.2, opening the page with `FUNC+PAGE`, `FUNC+YES`, `DOWN` showed
`ADVANCED SEQUENCER SETUP`, `TRK.1`; the runtime directory reported `BDIR`
version 1 with one `ASQ1` entry at `0xF000`, size `0x3A50`, version 4,
active+linked. Its TELOS store test loaded both packages (the store
shortened their names to `advanced-sequencer-843d.elemod` and
`advanced-sequencer-0.2.2.elemod`) and preserved base values and a direction
lock across a boot-record save and reboot that runs the unprotected stock
row loader before TELOS links the mods. A raw version-3 block was also
reproduced as corrupted at offset `0x2A8E` by the stock loader, and the boot
migration resealed it as version 4 with the surviving base value and lock
intact. Elekloader's TELOS boot-link check against the built TELOS image
reports `digitakt-mk2 1.17: 2 mods: 1 loads, 1 loads-with, 0 needs-flashed,
0 refused` for both releases (base loads; module loads with the base beside
it). The TELOS image itself boots in the emulator.

The current 0.2.3-experimental / base 0.1.2 image also passed the new
pre-roll and live-record checks. With pre-roll bars enabled, REC+PLAY kept
`TRANSPORT=0` / `TRANSPORT_MIRROR=1` during the count-in, showed live-rec
mode and a decreasing count-down (88 to 0) while toggling quantization
`0 -> 1 -> 0`, then entered Playhead playback at phase 0; normal PLAY and
pre-roll-off REC+PLAY started immediately; STOP cleared the transport and
UI state. With track 0 DIRECTION=REV (`ptmode=1`), a MIDI note and a panel
TRIG key both recorded at physical Playhead step 13 (displayed step 13,
stock target step 1): track-0 flag word 13 changed `0010 -> 0391`. In the
TELOS 0.4 store, both packages loaded together (state loaded, code 0);
clear/re-add and off/on sequences loaded consistently once the TELOS crash
guard was clear. See
[docs/VERIFICATION.md](docs/VERIFICATION.md) for detailed evidence,
including TELOS's `ARMD` guard behavior.

**Hardware status:** builds were tested on a Digitakt II OS 1.17 on
2026-12-21 (tester `lucent`): 0.2.0-experimental / base 0.1.0 image
(`93e542a1…`) with all Playhead functions, reboot, temp and project
persistence, UI lock indicator and red PAGE LED working;
0.2.1-experimental / base 0.1.1 then exposed the TELOS lock-persistence bug;
and 0.2.2-experimental / base 0.1.2 (TELOS store) confirmed parameters and
locks persistence across reboot. 0.2.3-experimental / base 0.1.2 (TELOS
store) image `a7a158fb…` passed on 2026-12-23 (tester `lucent`): the latest
build behaved as intended, including pre-roll and live-record destination.
See [docs/VERIFICATION.md](docs/VERIFICATION.md) for details and known
limits.

## License

GPL-2.0-or-later. See `LICENSE` and `NOTICE`. Digitakt, Digitakt II and
Elektron are trademarks of Elektron Music Machines; this project is not
affiliated with or endorsed by Elektron. Modified firmware is not an official
Elektron update; flashing is at your own risk. Keep a stock firmware file to
restore the unit.
