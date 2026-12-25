# Advanced Sequencer for the Digitakt II

Elekloader-native format-2 Playhead module for the Digitakt II OS 1.17
sequencer, built against official **core-dt2 1.2** and loadable from **TELOS**.
It requires the external shared base package `dt2-base-expander` 0.2.0
(`https://github.com/tnecul/dt2-base-expander`).

## Contents

```text
mods/advanced-sequencer/        Playhead module: ASQ1 block, engine and page
build.py                        pinned Elekloader build wrapper
docs/VERIFICATION.md            build, lint, TELOS and emulator evidence
tools/                          local Elekloader checkout, core package and
                                external base package (ignored;
                                see Requirements)
```

## Playhead module

`advanced-sequencer` (version `0.2.6-experimental`) registers its `ASQ1`
descriptor at runtime and stores the Playhead block as 2,488 physical rows at
`pattern + 0xF000`, size `0x3A50`, version 4, opening the
`ADVANCED SEQUENCER SETUP` page. It requires `core` and `dt2-base-expander`.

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
into the current layout. The shared block registry, `BDIR` project directory,
loader staging, row rebuild and note-pool mirror live in `dt2-base-expander`;
the module registers its descriptor through `core_blocks_register()` and
exposes `drive_init` for TELOS's after-link boot step.

- **Pre-roll:** when metronome/click and pre-roll bars are set, a fresh start
  uses the stock count-in path and enters the Playhead engine at phase 0 when
  the count-in expires.
- **Live recording:** all five stock live-step resolver call sites are wrapped
  by `core_playhead_live_step_call`. While live recording is active on a
  Playhead per-track pattern, the resolved stock step is translated through
  the phase table to the physical Playhead step; the micro-timing byte is
  preserved.
- **Grid display:** while the transport runs, `core_playhead_grid_step`
  returns the engine's sounding step from its own step sequence: at a stock
  boundary poll it uses the step resolved for the new sounding step before the
  next builder runs, otherwise the cached previous resolved step. The stock
  pattern-boundary reschedule under FREE/PTN CHG keeps the engine phase and
  reschedules the already-resolved upcoming step, so a stock native reset
  cannot advance the engine twice, skip a step or reset the LED. The cached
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

- **External base** `dt2-base-expander` 0.2.0 at
  `tools/base/dt2-base-expander-0.2.0.elemod`, 35,786 bytes, SHA-256
  `b3a460fbbec955b7517d97e86e5349ea9dfc0ade07dc8a117342fd6737245ce1`.
  Build it from the `dt2-base-expander` repository or copy its released package
  into `tools/base/`. The module is not loaded without this package.
- **Toolchain**: Python 3.10+ and an `m68k-elf-` cross toolchain (tested with
  GCC 16.2.0 and binutils 2.47). If `m68k-elf-gcc` is not on `PATH`,
  `build.py` reruns itself in Docker with
  `ASQ_TOOLCHAIN_IMAGE` (default `modwerk-source-tools:latest`).

## Build

From the repository root:

```sh
python3 build.py --stock /path/to/Digitakt_II_OS1.17.syx
```

The wrapper builds the module `.elemod`, lints it against official core 1.2
and the external base package, and patches the stock image. Use `--out DIR`
to change the output directory (`build/out` by default), `--base PATH` to use
a different base package, `--version TEXT` to change the 4-character OS
version (default `ASQ1`), and `--no-patch` to stop after the package lint.

Outputs in `build/out/` with the pinned inputs above:

| File | Bytes | SHA-256 |
|---|---:|---|
| `advanced-sequencer-0.2.6-experimental.elemod` | 182,584 | `1fdb8fbeef4954f7d01d48440668879d60c26820684ba3b7629bf3ac0ea0f146` |
| `dt2-advanced-sequencer.syx` | 1,958,304 | `db5fb96aa0803a4bb6f55d0992cef47aef110293b33fa0fca2a9b25de19e50f2` |

## TELOS

Both packages are **TELOS-ready** for Digitakt II OS 1.17 with official
core-dt2 1.2 + TELOS 0.4. The external `dt2-base-expander` package loads on
its own; `advanced-sequencer` loads with it beside it in the store. TELOS
displays them with the titles `BASE-XPAND` and `ADV-SEQ`.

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

2. Send the external base and the module packages to the unit's TELOS store,
   then restart:

   ```sh
   python tools/telos.py unit --device digitakt-mk2 --port "Digitakt II" \
     add dt2-base-expander-0.2.0.elemod advanced-sequencer-0.2.6-experimental.elemod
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

Current build: module `0.2.6-experimental`, external base `dt2-base-expander`
`0.2.0`, official core-dt2 1.2.

**Hardware PASS record:** `0.2.5-experimental` with the former
`advanced-sequencer-base 0.1.2` package was tested on a Digitakt II OS 1.17 on
2026-12-24 (tester `lucent`): image `db5fb96a…` (1,958,304 bytes), and the
stock-boundary `RESET=FREE` / `PTN CHG` grid display fix was reported working.
The `0.2.6-experimental` image has the same byte-identical hash
`db5fb96a…`; the module/base package metadata and `dt2-base-expander` id were
not separately hardware-tested yet.

**Emulator:** booted through the DSP-enabled launcher (`run.py` on
`dt2-dsp-card`) to `phase=ready`, `main_ui_reached=True`, `dsp=sharc`. Probes
verified FWD/REV length-16 stop/start and cycle wrap, PEN window 4, DIVIDE /2
held steps, pause/resume, FREE-mode wraps, and the speed-1/4 FREE track across
the stock pattern boundary without an LED reset or skipped step. `telos_ready`
reports `dt2-base-expander` `loads` and `advanced-sequencer` `loads-with` it.

See [docs/VERIFICATION.md](docs/VERIFICATION.md) for the full verification
record and hashes.

## License

GPL-2.0-or-later. See `LICENSE` and `NOTICE`. Digitakt, Digitakt II and
Elektron are trademarks of Elektron Music Machines; this project is not
affiliated with or endorsed by Elektron. Modified firmware is not an official
Elektron update; flashing is at your own risk. Keep a stock firmware file to
restore the unit.
