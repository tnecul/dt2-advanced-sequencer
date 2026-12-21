# Advanced Sequencer for the Digitakt II

Elekloader-native format-2 mods for the Digitakt II OS 1.17 sequencer. The
current tree contains the shared companion and the Playhead module, built
against the official **core-dt2 1.2** package.

This repository is independent of the legacy Modwerk workspace and its build
scripts. It ships no firmware, no stock OS data and no custom core.

## Contents

```text
mods/advanced-sequencer-base/   companion: block registry, BDIR, lifecycle,
                                loader staging, note-pool mirror
mods/advanced-sequencer/        Playhead module: ASQ1 block, engine and page
build.py                        pinned Elekloader build wrapper
docs/VERIFICATION.md            build, lint and emulator evidence
tools/                          local Elekloader checkout and core package
                                (ignored; see Requirements)
```

### Companion

`advanced-sequencer-base` owns the generic per-pattern block registry
(`core_blocks` collection), pattern-tail adoption and reservation, stock
loader staging, the `BDIR` project directory contributed to the official
`core_projdata` table, the pattern lifecycle and the note-pool mirror
(`poc_mram_mark` / `poc_mram_sync`).

Its four hook sites are the stock project-created, pattern-init,
pattern-loader-pre and pattern-loader-post entries. Official core 1.2 owns
project and kit data persistence, so the old generation and kit-data hooks
are not part of this companion.

### Playhead module

`advanced-sequencer` (version `0.2.0-experimental`) contributes its `ASQ1`
descriptor to the companion's `core_blocks` collection. It stores the Playhead
block at `pattern + 0xF9C0`, size `0x3090`, version 3, and opens the
`ADVANCED SEQUENCER SETUP` page.

## Deliberate changes from the legacy build

- Official `core-dt2 1.2` replaces the custom core. The module requires
  `core` and `advanced-sequencer-base`; the companion requires `core` 1.2.
- Both mods are format-2 `.elemod` packages built with Elekloader's SDK.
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
| `advanced-sequencer-base-0.1.0.elemod` | 31,535 | `2d34a2485386b08e4aebd4489de6fdf5696b1314eb6685fe006655635241fd46` |
| `advanced-sequencer-0.2.0-experimental.elemod` | 171,616 | `7e538b208d5e5204f865ae8877f6cbff5b8fc04bfb0fa66a54ff364ed4177bf6` |
| `dt2-advanced-sequencer.syx` | 1,955,488 | `93e542a1ef0731bd3c7000256d1bfb93dcb2dbfa83417c219a734741fea782fa` |

## Verification

Emulator checks ran through the Digitakt II research launcher on
`dt2-dsp-card` (DSP-enabled snapshot) on 2026-12-21. The image booted to
`phase=ready`, `main_ui_reached=True`, `dsp=sharc`, `dsp_core=dt2-1.17`.
Opening the page with `FUNC+PAGE`, `FUNC+YES`, `DOWN` showed
`ADVANCED SEQUENCER SETUP`, `TRK.1`; the runtime directory reported `BDIR`
version 1 with one `ASQ1` entry at `0xF9C0`, size `0x3090`, version 3,
active+linked, and `core_blocks = [core_playhead_block]`.

**Hardware status:** PASS on 2026-12-21 (tester `lucent`) on the clean
core-1.2 image above (`93e542a1…`, 1,955,488 bytes, version `ASQ1`): all
Playhead functions work; reboot, temp and project persistence are intact;
the UI lock marker and red PAGE LED work. This is the clean core-1.2 image,
distinct from the older PH02 hardware pass (`ab2cd665…`) built on the legacy
custom core. See [docs/VERIFICATION.md](docs/VERIFICATION.md) for details
and known limits.

## License

GPL-2.0-or-later. See `LICENSE` and `NOTICE`. Digitakt, Digitakt II and
Elektron are trademarks of Elektron Music Machines; this project is not
affiliated with or endorsed by Elektron. Modified firmware is not an official
Elektron update; flashing is at your own risk. Keep a stock firmware file to
restore the unit.
