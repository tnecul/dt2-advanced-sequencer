# Advanced Sequencer for the Digitakt II

Elekloader-native format-2 companion and Playhead module for the Digitakt II
OS 1.17 sequencer, built against official **core-dt2 1.2** and loadable from
**TELOS**.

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

## Companion

`advanced-sequencer-base` owns the generic per-pattern block registry
(`core_blocks_register`), pattern-tail adoption and reservation, stock loader
staging, stock row index/chain/bitmap rebuild (`core_blocks_rebuild_rows`),
the `BDIR` project directory contributed to official `core_projdata`, the
pattern lifecycle and the note-pool mirror (`poc_mram_mark` / `poc_mram_sync`).

Its four hook sites are the stock project-created, pattern-init,
pattern-loader-pre and pattern-loader-post entries.

Module descriptors register at runtime through `core_blocks_register()` rather
than through an Elekloader `collections` table, so both packages load from the
TELOS store. The module also exposes a `drive_init` entry for TELOS's
after-link boot step; on flashed builds the same bring-up runs from the first
tick.

## Playhead module

`advanced-sequencer` (version `0.2.4-experimental`) registers its `ASQ1`
descriptor at runtime and stores the Playhead block as 2,488 physical rows at
`pattern + 0xF000`, size `0x3A50`, version 4, opening the
`ADVANCED SEQUENCER SETUP` page. It requires `core` and
`advanced-sequencer-base`.

Each physical row is `[0xFF][five logical bytes]`, carrying the logical layout
in `0x3090` bytes:

```text
0x000  16  header: 'ASQ1', version, header size, block size, CRC32
0x010 128  base table: 16 tracks x 8 bytes
0x090 12288 locks: 16 tracks x 128 steps x 6 bytes
0x3090     end
```

The leading `0xFF` makes the stock pattern row loader skip every row of the
block. The module's boot init adopts stock rows out of the reserved range,
reserves the bitmap, and migrates a raw version-3 block from `pattern + 0xF9C0`
into the current layout.

- **Pre-roll:** when metronome/click and pre-roll bars are set, a fresh start
  uses the stock count-in path and enters the Playhead engine at phase 0 when
  the count-in expires.
- **Live recording:** all five stock live-step resolver call sites are wrapped
  by `core_playhead_live_step_call`. While live recording is active on a
  Playhead per-track pattern, the resolved stock step is translated through
  the phase table to the physical Playhead step; the micro-timing byte is
  preserved.
- **Grid display:** while the transport runs, `core_playhead_grid_step` maps
  the stock sounding `PREV_STEP` through the phase table at poll time. The
  grid therefore follows the sounding step without UI-poll lag or the
  first-step LED skip (FWD starts on step 1; REV starts on step 16). The cached
  display step covers stopped/paused display and fallback.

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
  `ASQ_TOOLCHAIN_IMAGE` (default `modwerk-source-tools:latest`).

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
| `advanced-sequencer-0.2.4-experimental.elemod` | 178,930 | `ea3537f6fb81888533669dccac5e5f9bf0267afb3e11c712132ac398730eb93d` |
| `dt2-advanced-sequencer.syx` | 1,957,536 | `30403a394753e9b4c512866822e3968c6d3750ff78754fd72e3afde2576d038d` |

## TELOS

Both packages are **TELOS-ready** for Digitakt II OS 1.17 with official
core-dt2 1.2 + TELOS 0.4. The companion loads on its own; the module loads
with `advanced-sequencer-base` beside it in the store. TELOS displays them
with the short titles `ADV-SEQ-BASE` and `ADV-SEQ`.

1. Flash once a build with core-dt2 1.2 + TELOS 0.4:
   `telos-0.4-dt2-1.17.elemod` (SHA-256
   `8f1f0f29abe9fbec0cd24721ac19f3e2067f75e1831d516d0c16325bab4f8f0a`):

   ```sh
   PYTHONPATH=tools/elekloader python3 -m elekloader.patch \
     --stock /path/to/Digitakt_II_OS1.17.syx \
     --mod tools/core/core-dt2-1.2.elemod \
     --mod /path/to/telos-0.4-dt2-1.17.elemod \
     --out build/telos/dt2-telos-0.4-core1.2.syx --version TL04
   ```

2. Send the two `.elemod` files to the unit's TELOS store, then restart:

   ```sh
   python tools/telos.py unit --device digitakt-mk2 --port "Digitakt II" \
     add advanced-sequencer-base-0.1.2.elemod advanced-sequencer-0.2.4-experimental.elemod
   python tools/telos.py unit --device digitakt-mk2 --port "Digitakt II" restart
   ```

   Switch them in `SETTINGS > MODS (TELOS)`. TELOS does not touch the
   bootloader; the stock OS file restores the unit. TELOS for the Digitakt II
   is marked beta in Elekloader's docs.

   TELOS arms its store crash guard (`ARMD`, store sector 16) on every boot
   that links mods and clears it after 300 ticks. Restarting before it clears
   leaves the guard set; the next boot deliberately links nothing once and
   shows enabled rows as `+ON`, then the following boot loads normally. This
   is TELOS's one-safe-boot guard, not a module refusal (`E<n>`).

## Verification

Current build: companion `0.1.2`, module `0.2.4-experimental`, official
core-dt2 1.2.

**Hardware PASS:** tested on a Digitakt II OS 1.17 on 2026-12-23 (tester
`lucent`): image `30403a39…` (1,957,536 bytes), module package `ea3537f6…`,
base package `1017f861…`. The Playhead grid starts on the correct step and
tracks playback without lag or stutter.

**Emulator:** booted through the DSP-enabled launcher (`run.py` on
`dt2-dsp-card`) to `phase=ready`, `main_ui_reached=True`, `dsp=sharc`. Probes
verified FWD/REV length-16 stop/start and cycle wrap, PEN window 4, DIVIDE /2
held steps, pause/resume and FREE-mode wraps. `telos_ready` reports the base
`loads` and the module `loads-with` the base.

See [docs/VERIFICATION.md](docs/VERIFICATION.md) for the full verification
record and hashes.

## License

GPL-2.0-or-later. See `LICENSE` and `NOTICE`. Digitakt, Digitakt II and
Elektron are trademarks of Elektron Music Machines; this project is not
affiliated with or endorsed by Elektron. Modified firmware is not an official
Elektron update; flashing is at your own risk. Keep a stock firmware file to
restore the unit.
