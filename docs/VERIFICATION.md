# Verification record

Date: 2026-12-21
Scope: companion `advanced-sequencer-base` 0.1.2 and Playhead module
`advanced-sequencer` 0.2.2-experimental on official core-dt2 1.2, including
TELOS store loading and the TELOS boot-persistence fix.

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
- `advanced-sequencer-0.2.2-experimental.elemod`: 175,333 bytes, SHA-256
  `ddadfd65952828f284a2193ee9eaf3c50a1b96957f0fe5b7c194db607c0c2a26`
  - `.run` 34,076, `.fast` 0, `.bss` 17,828
  - 33 sites, 827 relocations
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
  `3dd727a5682130fa21f7cb5e660806162a391a3e16e76a894b74fe50bc260144`,
  OS version `ASQ1`

Lint results:

```text
OK: advanced-sequencer-base 0.1.2 (format 2) for Digitakt II 1.17: 4 sites, sections {'.run': 7100, '.bss': 33272}, imports none
OK: links as core 1.2 > advanced-sequencer-base 0.1.2; RAM 46772 of 262144 bytes, fast SRAM 0 of 3840
OK: advanced-sequencer 0.2.2-experimental (format 2) for Digitakt II 1.17: 33 sites, sections {'.run': 34076, '.bss': 17828}, imports ...
OK: links as core 1.2 > advanced-sequencer 0.2.2-experimental > advanced-sequencer-base 0.1.2; RAM 98688 of 262144 bytes, fast SRAM 0 of 3840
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
linked core 1.2, advanced-sequencer 0.2.2-experimental, advanced-sequencer-base 0.1.2:
  RAM 0x47f00000-0x47f18180 (163456 bytes spare), .fast to 0x8000f100 (3840 spare),
  blob 45840 bytes
packed the main OS: 3321456 -> 1207112 bytes
verified: sections 2, 4, 5, 7, 8, byte for byte; the main OS depacks to the patched image in place
flash ends 0x1f9150 (1601200 bytes spare)
```

## TELOS readiness and image

TELOS image built from official core 1.2 + TELOS 0.4 (no workspace mods):

- `build/telos/dt2-telos-0.4-core1.2.syx`: 1,961,632 bytes, SHA-256
  `b17d66425da6eef6d477db85f7fbda0ad3b3ca203883e4430ff95fae7a5edfc8`,
  version `TL04`
- Emulator launcher (`dt2-dsp-card`, DSP snapshot) boot:
  `phase=ready`, `main_ui_reached=True`, `dsp=sharc`, `dsp_core=dt2-1.17`

Elekloader's `telos_ready` check against the built TELOS image with the two
new packages:

```text
digitakt-mk2 1.17: 2 mods: 1 loads, 1 loads-with, 0 needs-flashed, 0 refused
advanced-sequencer-base 0.1.2             loads
advanced-sequencer 0.2.2-experimental     loads-with (with advanced-sequencer-base)
```

## TELOS persistence root cause

TELOS links +Drive mods at `ev_fs_ready` on the Digitakt II, after the boot
project decode has already copied the saved pattern rows and run the stock row
loader `0x400dc438`. That loader interprets each 6-byte row of the 0xC000
pattern row pool whose first byte is not `0xFF` as a stock P-lock row: it
signs the first byte (`signed byte * 128 + unsigned byte1`) and writes a row
index through `index[key]` at `row_pool + 0xC000 + key*2`; a negative key from
a first byte in `0xD0..0xFE` therefore writes back inside the 6-byte row pool.

The previous raw version-3 `ASQ1` block at `pattern + 0xF9C0` contained such
row starts. A direction lock produced a lock record row `f8 ff ff ff ff ff`
(`signed(0xF8) = -8`, `key = -769`), which wrote two bytes at block offset
`0x2A8E`. Reproduced on stock 1.17 in the emulator with the real
`0x400dc438` code:

```text
raw_block_unchanged False diff_count 2
first_diffs [('0x2a8e', '0xff', '0x18'), ('0x2a8f', '0xff', '0x0')]
header_crc 0x31463f8a body_crc 0x766d7140 crc_valid False
```

The CRC then failed on the next page access, resetting the whole block to
defaults. Changing base values only did not necessarily create such a row,
which matches the reported "values persist, a lock resets it" behavior.

The fix stores the same logical 0x3090-byte block as 2,488 physical rows of
6 bytes, each `[0xFF][five logical bytes]`, at `pattern + 0xF000`, physical
size `0x3A50`, version 4. Every physical row starts with `0xFF`, so the stock
row loader skips every row. The module's `drive_init` (and first-tick path on
flashed builds) then migrates/initializes all 128 patterns, reserves the
block bitmap rows, and rebuilds the stock row index/chain/bitmap with the
block ranges excluded.

## Emulator evidence

All runs used `tools/emu/run.py` on `dt2-dsp-card` (DSP-enabled snapshot);
the flashed image was loaded through `firmware.load` and the TELOS image
booted with the store on its session card.

- Flashed image boot (`--boot-check`): `start_used cold`, `main_changed True`,
  `sections [3]`, `boot phase=ready main_ui_reached=True dsp=sharc
  dsp_core=dt2-1.17`, `firmware syx_sha256=3dd727a5...`, `audio frames=0
  dsp_frames=0`.
- TELOS store upload of the two new packages: shortened names
  `advanced-sequencer-843d.elemod` (base) and
  `advanced-sequencer-0.2.2.elemod` (module); after TELOS restart both showed
  state loaded (code 0). The Playhead page opened with frame hash
  `15ee2fcacddea0c5ab67c0c9fa63479f93ea27ec5108e1c8b468cbcae95b740c`
  (`ADVANCED SEQUENCER SETUP`, `TRK.1`). The runtime directory reported one
  `ASQ1` entry at `0xF000`, size `0x3A50`, version 4, active+linked.
- TELOS boot init: active pattern `0x41776cb8`, physical block `0x41785cb8`;
  0 bad row markers among 2,488 rows; logical header `'ASQ1'` version 4,
  header size 16, logical size `0x3090`, CRC `0x22ef5b32`; base/lock defaults
  valid; bitmap rows 5704..8191 reserved (word 178 = `0x000000FF`).
- Page edit: three OFFSET detents changed base0 byte 1 to `1`; REC + held
  TRIG 1 + encoder 1 placed the direction lock `f8 ff ff ff ff ff`; the
  arena mirror (`0x44FBE904` dst `0x409A229C`) contained the same physical
  block with all 2,488 markers `0xFF`.
- Unprotected stock loader test: restored the stock 6 bytes at `0x400dc460`
  (companion loader-pre site) and invoked stock `0x400dc438` on the live row
  pool. The encoded block stayed byte-identical: valid CRC `0xd3caa617`,
  base0 offset `1`, lock0 `f8 ff ff ff ff ff`, 0 bad markers; the stock
  loader's bitmap left the block rows free and its chain arrays clean of
  block rows.
- End-to-end TELOS reboot persistence: saved the guest arena with the
  stock boot-record writer `0x400f05ae` after an edit, waited out TELOS's
  300-tick crash guard, then sent a TELOS restart. The next boot decoded the
  record through the unprotected stock row loader before TELOS linked the
  mods, then linked both packages (state loaded, code 0). Active pattern
  block remained valid with base0 offset `1`, lock0 `f8 ff ff ff ff ff` and
  0 bad markers.
- Version-3 migration: inserted a raw v3 block at `0xF9C0` in the arena with
  base offset `7` and lock0 `f8 ff ff ff ff ff`, saved it to the boot record,
  waited out the crash guard and restarted TELOS. The boot stock scan
  corrupted raw offset `0x2A8E` as reproduced above; the module boot
  migration still detected the v3 header, encoded the surviving data into
  the v4 physical block, resealed it (version 4, CRC valid, 0 bad markers)
  and kept base0 offset `7` and lock0 `f8 ff ff ff ff ff` (including the
  2-byte boot-scan artifact at logical `0x2A8E`).

## Hardware

- **0.2.0-experimental / base 0.1.0** image `93e542a1…` (link-time
  collections): PASS on 2026-12-21, tester `lucent` — all Playhead functions,
  reboot, temp and project persistence, UI lock indicator and red PAGE LED.
- **0.2.1-experimental / base 0.1.1** image `64d3b72f…` (TELOS-ready runtime
  registration): tested on a Digitakt II OS 1.17 on 2026-12-21, tester
  `lucent`; base values persisted across reboot, but placing a Playhead lock
  reset the block to defaults after reboot (the TELOS boot-scan corruption
  reproduced above).
- **0.2.2-experimental / base 0.1.2** image `3dd727a5…`, TELOS store packages
  `ddadfd65952828f284a2193ee9eaf3c50a1b96957f0fe5b7c194db607c0c2a26`
  (module) and `1017f8618acacd609d9479af84b79d5766ca2aa72f7e23088a34cb97be8bc663`
  (base): PASS on 2026-12-21, tester `lucent` — parameters and Playhead locks
  persisted across reboot on a Digitakt II OS 1.17 with TELOS store loading.

## Limits / not yet verified

- **FX module:** not migrated yet. `FXL1`, its page and its module-side FX key
  LED remain a follow-up port on the same companion. Its module RAM budget
  must account for the companion's enlarged block descriptor and row-marked
  layout.
- **Stock P-lock marker dots:** intentionally not reproduced. The module's
  page UI, lock marker and red PAGE LED are module-side; the stock grid
  indicator count at `pattern+0x5510` is not written by this build.
- **Legacy projects:** `BDIR` uses official `core_projdata`. Compatibility
  with projects saved by the legacy Modwerk build (including marker storage
  IDs 77/78) is not a target and was not tested. The boot migration covers a
  raw v3 block in the working project/arena; loading an older saved project
  slot that still contains the raw v3 layout is not a migration target.
- **TELOS:** Digitakt II TELOS 0.4 is marked beta in Elekloader's docs. The
  TELOS store workflow and boot persistence were exercised in the emulator
  and parameters/locks persistence was confirmed on hardware on 2026-12-21;
  TELOS itself remains beta.
- **Reproducibility:** package hashes depend on source bytes (including
  comments/embedded source hashes) and the pinned toolchain; a different
  compiler may produce different package bytes. `build.py` warns if the
  supplied core package is not the official release asset hash above.
