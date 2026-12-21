# Verification record

Date: 2026-12-21
Scope: companion `advanced-sequencer-base` 0.1.1 and Playhead module
`advanced-sequencer` 0.2.1-experimental on official core-dt2 1.2, including
TELOS store loading.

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

- `advanced-sequencer-base-0.1.1.elemod`: 33,097 bytes, SHA-256
  `91a2286b3981a780d7dd0dad03c8b483438bedb3892e2a452d3d3493cfe58e96`
  - `.run` 6,364, `.fast` 0, `.bss` 33,272
  - 4 sites, 174 relocations, imports nothing
- `advanced-sequencer-0.2.1-experimental.elemod`: 171,866 bytes, SHA-256
  `d60349c3d6ceeb21383022821e6d9328c0e1979ecfbba227f318fdc04b7132bf`
  - `.run` 32,824, `.fast` 0, `.bss` 5,392
  - 33 sites, 826 relocations
  - imports: `core_active_pattern`, `core_block_get`,
    `core_blocks_adopt_tail`, `core_blocks_init_all`,
    `core_blocks_loader_post`, `core_blocks_loader_pre`,
    `core_blocks_pattern_init`, `core_blocks_pattern_ready`,
    `core_blocks_pattern_reserve`, `core_blocks_register`,
    `core_blocks_storage_changed`, `fw_fillrect`, `fw_invalidate`,
    `fw_led_set`, `fw_textf`, `poc_mram_mark`, `poc_mram_sync`
- `dt2-advanced-sequencer.syx`: 1,955,616 bytes, SHA-256
  `64d3b72f2176e7166494e3a26bd458a45cbd240d733b8bf0c0027845db898350`,
  OS version `ASQ1`

The descriptor registry moved from an Elekloader `collections` table to
runtime registration (`core_blocks_register`) so the companion has no
collections and both mods are loadable from the TELOS store.

Lint results:

```text
OK: advanced-sequencer-base 0.1.1 (format 2) for Digitakt II 1.17: 4 sites, sections {'.run': 6364, '.bss': 33272}, imports none
OK: links as core 1.2 > advanced-sequencer-base 0.1.1; RAM 46036 of 262144 bytes, fast SRAM 0 of 3840
OK: advanced-sequencer 0.2.1-experimental (format 2) for Digitakt II 1.17: 33 sites, sections {'.run': 32824, '.bss': 5392}, imports ...
OK: links as core 1.2 > advanced-sequencer 0.2.1-experimental > advanced-sequencer-base 0.1.1; RAM 84264 of 262144 bytes, fast SRAM 0 of 3840
```

Companion sites (the legacy marker sites are not present):

```text
0x400e6094  core_project_created
0x400e5cdc  core_pattern_init_entry
0x400dc460  core_pattern_loader_pre_entry
0x400dc7b0  core_pattern_loader_post_entry
```

Patch result:

```text
the mods combine: no overlaps, stock bytes as expected, code sites whole instructions
linked core 1.2, advanced-sequencer 0.2.1-experimental, advanced-sequencer-base 0.1.1:
  RAM 0x47f00000-0x47f14928 (177880 bytes spare), .fast to 0x8000f100 (3840 spare),
  blob 43852 bytes
verified: sections 2, 4, 5, 7, 8, byte for byte; the main OS depacks to the patched image in place
```

## TELOS readiness and image

TELOS image built with the official TELOS 0.4 package:

- `build/telos/dt2-telos-0.4-core1.2.syx`: 1,961,632 bytes, SHA-256
  `b17d66425da6eef6d477db85f7fbda0ad3b3ca203883e4430ff95fae7a5edfc8`,
  version `TL04`
- Emulator launcher (`dt2-dsp-card`, DSP snapshot) boot check:
  `phase=ready`, `main_ui_reached=True`, `dsp=sharc`, `dsp_core=dt2-1.17`

Elekloader's `python -m elekloader.telos_ready` check against the built TELOS
image (including the stock-byte site checks):

```text
digitakt-mk2 1.17: 2 mods: 1 loads, 1 loads-with, 0 needs-flashed, 0 refused
advanced-sequencer-base 0.1.1       loads
advanced-sequencer 0.2.1-experimental  loads-with (with advanced-sequencer-base)
```

The earlier 0.2.0 packages without this change were refused (`advanced-sequencer-base`
`E7 feature: uses collections, which a +Drive mod cannot`; module needed the
base flashed). They are no longer used.

## Emulator: boot and Playhead page

The image was launched only through the research workspace launcher
(`tools/emu/run.py`), which uses the default DSP-enabled snapshot
`dt2-dsp-card` and loads the patched image through `firmware.load`.

Boot check:

```text
start_used     cold
main_changed   True
sections       [3]
dsp            not applied: the DSP section is the base's
boot      phase=ready main_ui_reached=True dsp=sharc dsp_core=dt2-1.17 mode=paused
firmware  syx_sha256=64d3b72f2176e7166494e3a26bd458a45cbd240d733b8bf0c0027845db898350
audio     frames=0 dsp_frames=0
```

Functional probe on the same image and launcher (free-running session, key
taps held 1.5M instructions with waits so chords did not overlap):

- Key sequence `FUNC+PAGE`, `FUNC+YES`, `DOWN` (key codes `17+22`, `17+10`,
  `14`; stock Sequencer Page Setup then PER TRACK then the second subpage).
- Captured 128x64 panel frame showed `ADVANCED SEQUENCER SETUP`, `TRK.1`,
  `FWD / OFF / FULL / P.RST` and `OFF / OFF / OFF / 50%`
  (`frame_sha256=15ee2fcacddea0c5ab67c0c9fa63479f93ea27ec5108e1c8b468cbcae95b740c`).
- Memory reads via `mem.cf.peek` (addresses are for this linked image):
  - `s_project_ready = 1`, `s_block_count = 1`
  - active pattern pointer `0x4316501C -> 0x41776cb8`
  - `BDIR`: magic `0x42444952`, version/count word `0x00010100`
    (version 1, count 1); entry 0 words `0x41535131`, `0xf9c03090`,
    `0x00030003` (`ASQ1`, offset `0xF9C0`, size `0x3090`, version 3,
    flags active+linked)
  - `s_block[0]`: tag `ASQ1`, offset `0xF9C0`, size `0x3090`,
    version/flags 3/3, descriptor `0x47f08fbc` (`core_playhead_block`)
  - runtime registration table: `[0x47f08fbc, 0]`
  - active pattern `+0xF9C0`: tag `0x41535131`; header words `0x00030010`,
    `0x00003090` (version 3, header size `0x10`, block size `0x3090`)
  - after opening the page: pattern mode byte `active+0x1DB79 = 1`,
    page-2 state `= 1`
- Source/package audit: no Elekloader collection declaration or contribution,
  and no `marker` symbols, sites, storage IDs or imports remain.

## Hardware

- **0.2.0-experimental / base 0.1.0** image `93e542a1…` (link-time
  collections): PASS on 2026-12-21, tester `lucent` — all Playhead functions,
  reboot, temp and project persistence, UI lock indicator and red PAGE LED.
- **0.2.1-experimental / base 0.1.1** image `64d3b72f…` (TELOS-ready
  runtime registration): tested on a Digitakt II OS 1.17 on 2026-12-21,
  tester `lucent`; no problems so far.

## Limits / not yet verified

- **FX module:** not migrated yet. `FXL1`, its page and its module-side FX key
  LED remain a follow-up port on the same companion.
- **Stock P-lock marker dots:** intentionally not reproduced. The module's
  page UI, lock marker and red PAGE LED are module-side; the stock grid
  indicator count at `pattern+0x5510` is not written by this build.
- **Legacy projects:** `BDIR` uses official `core_projdata`. Compatibility
  with projects saved by the legacy Modwerk build (including marker storage
  IDs 77/78) is not a target and was not tested.
- **TELOS:** Digitakt II TELOS 0.4 is marked beta in Elekloader's docs. The
  TELOS boot-link check and image boot were tested in this workspace; the
  TELOS store workflow (sending mods over USB and switching them on the unit)
  was not run on hardware here. The 0.2.1 mod build itself was tested on a
  unit.
- **Reproducibility:** package hashes depend on the source bytes and the
  pinned toolchain; a different compiler may produce different package bytes.
  `build.py` warns if the supplied core package is not the official release
  asset hash above.
