# Verification record

Date: 2026-12-21
Scope: companion `advanced-sequencer-base` 0.1.0 and Playhead module
`advanced-sequencer` 0.2.0-experimental on official core-dt2 1.2.

## Inputs and toolchain

| Input | Value |
|---|---|
| Stock firmware | `Digitakt_II_OS1.17.syx`, 1,882,016 bytes, SHA-256 `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Elekloader | v0.12.1, commit `fc371e30e31bae089ac869bcb82df07548e3c55e` |
| Core package | official `core-dt2 1.2` release asset, SHA-256 `c567e4583a2789573ec82574387755992ad08a444acd8d1d1fb8d8709410861b` |
| Compiler | `m68k-elf-gcc (GCC) 16.2.0` |
| Linker | `GNU ld (GNU Binutils) 2.47.20260726` |
| Build environment | Docker image `modwerk-source-tools:latest` (Python 3.12.3), re-executed by `build.py` |

The build command was:

```sh
python3 build.py --stock /path/to/Digitakt_II_OS1.17.syx
```

## Packages and image

- `advanced-sequencer-base-0.1.0.elemod`: 31,535 bytes, SHA-256
  `2d34a2485386b08e4aebd4489de6fdf5696b1314eb6685fe006655635241fd46`
  - `.run` 6,112, `.fast` 0, `.bss` 33,236
  - 4 sites, 162 relocations, imports `core_blocks`
- `advanced-sequencer-0.2.0-experimental.elemod`: 171,616 bytes, SHA-256
  `7e538b208d5e5204f865ae8877f6cbff5b8fc04bfb0fa66a54ff364ed4177bf6`
  - `.run` 32,800, `.fast` 0, `.bss` 5,392
  - 33 sites, 822 relocations
  - imports: `core_active_pattern`, `core_block_get`,
    `core_blocks_adopt_tail`, `core_blocks_init_all`,
    `core_blocks_loader_post`, `core_blocks_loader_pre`,
    `core_blocks_pattern_init`, `core_blocks_pattern_ready`,
    `core_blocks_pattern_reserve`, `core_blocks_storage_changed`,
    `fw_fillrect`, `fw_invalidate`, `fw_led_set`, `fw_textf`,
    `poc_mram_mark`, `poc_mram_sync`
- `dt2-advanced-sequencer.syx`: 1,955,488 bytes, SHA-256
  `93e542a1ef0731bd3c7000256d1bfb93dcb2dbfa83417c219a734741fea782fa`,
  OS version `ASQ1`

Lint results:

```text
OK: advanced-sequencer-base 0.1.0 (format 2) for Digitakt II 1.17: 4 sites, sections {'.run': 6112, '.bss': 33236}, imports core_blocks
OK: links as core 1.2 > advanced-sequencer-base 0.1.0; RAM 45752 of 262144 bytes, fast SRAM 0 of 3840
OK: advanced-sequencer 0.2.0-experimental (format 2) for Digitakt II 1.17: 33 sites, sections {'.run': 32800, '.bss': 5392}, imports ...
OK: links as core 1.2 > advanced-sequencer 0.2.0-experimental > advanced-sequencer-base 0.1.0; RAM 83960 of 262144 bytes, fast SRAM 0 of 3840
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
linked core 1.2, advanced-sequencer 0.2.0-experimental, advanced-sequencer-base 0.1.0:
  RAM 0x47f00000-0x47f147f8 (178184 bytes spare), .fast to 0x8000f100 (3840 spare),
  blob 43584 bytes
verified: sections 2, 4, 5, 7, 8, byte for byte; the main OS depacks to the patched image in place
```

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
firmware  syx_sha256=93e542a1ef0731bd3c7000256d1bfb93dcb2dbfa83417c219a734741fea782fa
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
    version/flags 3/3, descriptor `0x47f08fa4` (`core_playhead_block`)
  - `core_blocks` table: `[0x47f08fa4, 0, 0]`
  - active pattern `+0xF9C0`: tag `0x41535131`; header words `0x00030010`,
    `0x00003090` (version 3, header size `0x10`, block size `0x3090`)
  - after opening the page: pattern mode byte `active+0x1DB79 = 1`,
    page-2 state `= 1`
- Source/package audit: no `marker` symbols, sites, storage IDs or imports
  remain in either mod package or source tree.

## Hardware

- Status: **PASS**
- Date: 2026-12-21
- Tester: `lucent`
- Image: `build/out/dt2-advanced-sequencer.syx`, 1,955,488 bytes, SHA-256
  `93e542a1ef0731bd3c7000256d1bfb93dcb2dbfa83417c219a734741fea782fa`,
  version `ASQ1`
- Result: all functions work; reboot, temp and project persistence are
  intact; the UI lock marker and red PAGE LED work.

The older PH02 hardware PASS applies to a different image
(`ab2cd66561ac08df540a3880ff40be3956e9eddb10c49cf34518aff6327b7b7a`) built
on the legacy custom core and does not cover these bytes.

## Limits / not yet verified

- **FX module:** not migrated yet. `FXL1`, its page and its module-side FX key
  LED remain a follow-up port on the same companion and official core 1.2.
- **Stock P-lock marker dots:** intentionally not reproduced. The module's
  page UI, lock marker and red PAGE LED are module-side; the stock grid
  indicator count at `pattern+0x5510` is not written by this build.
- **Legacy projects:** `BDIR` uses official `core_projdata`. The emulator
  probe did not include a save/load round-trip; hardware testing confirmed
  project persistence. Compatibility with projects saved by the legacy
  Modwerk build (including marker storage IDs 77/78) is not a target and was
  not tested.
- **Reproducibility:** package hashes depend on the source bytes and the
  pinned toolchain; a different compiler may produce different package bytes.
  `build.py` warns if the supplied core package is not the official release
  asset hash above.
