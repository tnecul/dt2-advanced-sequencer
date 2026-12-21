# Advanced Sequencer for the Digitakt II

Elekloader-native format-2 mods for the Digitakt II OS 1.17 sequencer. The
current tree contains the shared companion and the Playhead module, built
against the official **core-dt2 1.2** package and loadable from **TELOS**.

This repository is independent of the legacy Modwerk workspace and its build
scripts. It ships no firmware, no stock OS data and no custom core.

## Contents

```text
mods/advanced-sequencer-base/   companion: block registry, BDIR, lifecycle,
                                loader staging, note-pool mirror
mods/advanced-sequencer/        Playhead module: ASQ1 block, engine and page
build.py                        pinned Elekloader build wrapper
docs/VERIFICATION.md            build, lint, TELOS and emulator evidence
tools/                          local Elekloader checkout and core package
                                (ignored; see Requirements)
```

### Companion

`advanced-sequencer-base` owns the generic per-pattern block registry
(`core_blocks_register`), pattern-tail adoption and reservation, stock loader
staging, the `BDIR` project directory contributed to the official
`core_projdata` table, the pattern lifecycle and the note-pool mirror
(`poc_mram_mark` / `poc_mram_sync`).

Its four hook sites are the stock project-created, pattern-init,
pattern-loader-pre and pattern-loader-post entries. Official core 1.2 owns
project and kit data persistence, so the old generation and kit-data hooks
are not part of this companion.

Module descriptors are registered at runtime through
`core_blocks_register()` rather than through an Elekloader `collections`
table, so the companion and modules do not need to be flashed: both are
TELOS-ready.

### Playhead module

`advanced-sequencer` (version `0.2.1-experimental`) registers its `ASQ1`
descriptor at runtime and stores the Playhead block at `pattern + 0xF9C0`,
size `0x3090`, version 3, opening the `ADVANCED SEQUENCER SETUP` page. It
requires `core` and `advanced-sequencer-base`.

## Deliberate changes from the legacy build

- Official `core-dt2 1.2` replaces the custom core. The module requires
  `core` and `advanced-sequencer-base`; the companion requires `core` 1.2.
- Both mods are format-2 `.elemod` packages built with Elekloader's SDK.
- Runtime descriptor registration replaces the `core_blocks` collection.
- Stock P-lock marker rows are not used: the legacy marker sites, storage IDs
  77/78, runtime rows 69/70 and `core_marker_*` API are gone.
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
| `advanced-sequencer-base-0.1.1.elemod` | 33,097 | `91a2286b3981a780d7dd0dad03c8b483438bedb3892e2a452d3d3493cfe58e96` |
| `advanced-sequencer-0.2.1-experimental.elemod` | 171,866 | `d60349c3d6ceeb21383022821e6d9328c0e1979ecfbba227f318fdc04b7132bf` |
| `dt2-advanced-sequencer.syx` | 1,955,616 | `64d3b72f2176e7166494e3a26bd458a45cbd240d733b8bf0c0027845db898350` |

## TELOS (load mods from the unit)

Both packages are **TELOS-ready** for Digitakt II OS 1.17 with official
core-dt2 1.2 + TELOS 0.4. The companion loads on its own; the module loads
with `advanced-sequencer-base` beside it in the store. No collections or
flashed companion needed.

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
     add advanced-sequencer-base-0.1.1.elemod advanced-sequencer-0.2.1-experimental.elemod
   python tools/telos.py unit --device digitakt-mk2 --port "Digitakt II" restart
   ```

   Then switch them in `SETTINGS > MODS (TELOS)`. TELOS does not touch the
   bootloader; the stock OS file always restores the unit. TELOS for the
   Digitakt II is marked beta in Elekloader's docs (emulator-tested, not yet
   hardware-tested by its maintainer).

## Verification

Emulator checks ran through the Digitakt II research launcher on
`dt2-dsp-card` (DSP-enabled snapshot) on 2026-12-21. The TELOS-capable
0.2.1-experimental image built with the pinned inputs boots to `phase=ready`,
`main_ui_reached=True`, `dsp=sharc`, `dsp_core=dt2-1.17`; opening the page
with `FUNC+PAGE`, `FUNC+YES`, `DOWN` shows `ADVANCED SEQUENCER SETUP`,
`TRK.1`. The runtime directory reports `BDIR` version 1 with one `ASQ1`
entry at `0xF9C0`, size `0x3090`, version 3, active+linked. Elekloader's
TELOS boot-link check against the built TELOS image reports
`advanced-sequencer-base 0.1.1`: loads; `advanced-sequencer 0.2.1-experimental`:
loads with the base beside it. The TELOS image itself boots in the emulator.

**Hardware status:** both builds were tested on a Digitakt II OS 1.17 on
2026-12-21 (tester `lucent`): the earlier 0.2.0-experimental / base 0.1.0
image (`93e542a1…`) with all Playhead functions, reboot, temp and project
persistence, UI lock indicator and red PAGE LED working; and the current
TELOS-ready 0.2.1-experimental / base 0.1.1 image with no problems so far.
The TELOS store workflow itself was verified in the emulator and the
TELOS boot-link check, not yet on the unit. See
[docs/VERIFICATION.md](docs/VERIFICATION.md) for details and known limits.

## License

GPL-2.0-or-later. See `LICENSE` and `NOTICE`. Digitakt, Digitakt II and
Elektron are trademarks of Elektron Music Machines; this project is not
affiliated with or endorsed by Elektron. Modified firmware is not an official
Elektron update; flashing is at your own risk. Keep a stock firmware file to
restore the unit.
