# Integrator, turn 5 (branch `m1`, 2026-12-19): the files for the board test of design 9.1

Input: turn 4 (run 50482510598, `m1` 18a2506, both bitstreams routed), the app of the first picture (`m1-app` 4d5b3df, WP9a) and the review of
turn 4 (`m1-review` da96cdf, `docs/reviews/m1-turn4-review.md`). Goal: the two `.cor` files Alex takes to the board (9.1 "The board").

## 1. Merged

- `m1-app` (WP9a: machine list, ROM lookup, load through `msxload`, F5 "Machine", `msx.pick`; review R1: `[video]` and `msx.cc` at 576 x 576;
  `cores/msx2` regenerated there). No conflict: `m1` had changed only `docs/specs/` since 18a2506.
- `m1-review` (the review file).
- `cores/msx2/` regenerated after every change below (`make_variant.py msx2 --write`), never merged by hand.

## 2. Review fixes (from the code)

| id | file | what was wrong | fix |
|---|---|---|---|
| R2 | `rtl/msx_fbw.v` T_JOB | `half <= ~half` ran also when the line was dropped (slot busy) or had no row (`t_cnt == 0`); T_FILL then cleared the half the running job still read, and the next line overwrote it | `half` flips only with `issue(J_LINE, ...)`. A dropped line, or one outside the rows, keeps its half; T_FILL clears that half, which nothing reads. The `t_cnt == 0` case had the same fault (PAL: line 291 after the last visible line 290); harmless there only because a one-row job ends long before the next line's tail |
| R4 | `rtl/msx_ddr.v:14`, `rtl/msx_avl.sv:5-6,105,115`, also `rtl/own/msx_devram.sv:37,85` | comments said the data moves a clock before its pointer / toggle; the code moves both at the same edge | comments say what the receiver gives: it takes the data in the clock after its second synchroniser flop changed, two receiving clocks after the first flop saw the edge (ddr: `wp_s1`, `wp_s2`, then `ent` into `c_wdf_data`; avl: `rq_s` / `dn_s` three flops, edge from 2 and 3; devram: `ack_s`, then `dout_c`). No needed property was stated: no code change. The request side of devram (data a cpu_clk before `req_tgl`) was right and stays |
| R5 | `layer2_msx.v` | `mem_stall`, `dev_win` (msx_clk instance) and `mem_idle_c` (`status`) used before their declarations: implicit nets | declarations above the msx_clk instance; `` `default_nettype none `` after `timescale`, `` `default_nettype wire `` after `endmodule` (MultiCore's c64u/c128 tops close the same way). `sim/lint.sh` elaborates the layer2 under it: no undeclared net |
| R6 | `rtl/msx_regs.v` | a KEY_HI write in the clock the pending event left for the crossing set `kpend`, the later assignment cleared it: the new event was lost | `kpend` is cleared only without a KEY_HI write in the same clock (`key_hi_w`); the new `kdata` goes next. Header: KEY holds one event, the app writes it only with STATUS b4 low (`app/lib/msxkbd.cc:434-438` does) |
| R7 | `rtl/msx_fbw.v`, `layer2_msx.v` | `vinfo` wired to a net nobody reads; the header said msx_regs / the app read it | removed: no register of 9.5 holds it (video 0C0-0CB "as today"), no app code reads it (grep `vinfo` over `cores/msx`: only the port). Gone with it: `tot_c`, `tot_p`, `n_p`, which only fed it. WP14 (picture geometry, PAL/NTSC) brings it back with a register if it needs it |

**A fault the bench extension found while being written** (`rtl/own/msx_devram.sv`, FLMAP): turn 4 let a window write of FLMAP wait in S_A0
while a mark was pending, so the marks were written first and the window's byte overwrote them. A flash write the engine holds across the
window write (it holds `sdram_req` until done, `flash.sv:220-232`) lost its mark; the old flip-flop design kept it (a mark won over a window
write of the same clock), and the comment claimed the same. Now the window's byte has FLMAP's port in its one S_A0 clock and the waiting marks
follow (`mk_wr = mk_any && !map_wr`), so a mark always lands after a window write it meets. S_A0 no longer waits. In use this cannot happen
yet (the app writes FLMAP only at a load, machine held), but a lost mark is a flash block not saved.

**Bus skew (R3): not added.** MultiCore constrains no crossing beyond `set_clock_groups -asynchronous`: grep `set_bus_skew|set_max_delay|datapath_only`
over `host/*.xdc`, `cores/*/*.xdc`, `cores/*/mono/host/*.xdc`, `tools/*.tcl`, `designs/*/pins.xdc` of `~/Development/TRX64U-MultiCore`: no
hit (one test string in `ci/layers_check.sh:108`). Its own gray-pointer FIFOs and toggle crossings of the same kind (`host/pktport_host.v:37-59`,
`host/con_ring.v:20-46`) are covered by `host/pins.xdc:181` alone. Ours keep two receiving clocks of margin (R4); unconstrained routing
across a 50T stays well inside 13.3 ns (ui_clk) or 46.6 ns (msx_clk). If Alex wants them, it is one `set_bus_skew` per gray bus in `msx.xdc`.

## 3. `sim/nv`: the three paths of R8 (code, not run: night list)

`sim/nv/tb_nv.cpp` (and `nv.sh`: six scenarios, controls 1-8), once per scenario after the first load:
- (a) `check_fa_readback`: all 64 bytes of the FLASH table written (all ones, then random), read back, compared with the bits of
  `flash_area_t`'s fields (en 1 bit at byte 0, addr 27 at 1, lo 23 at 5, size 17 at 8; the rest 0), derived from the field widths, not from
  `msx_devram`'s mask table; then the scenario's table again. Control 7: byte 4 expected one bit wider.
- (b) `check_map_behind_mark`: the flash request of arm B raised before GO and held 24 machine clocks; the window writes the FLMAP byte as it
  stands with the block's bit cleared; checks: the access ends inside the hold, the byte reads back with the bit set; arm A gets the same flash
  write, so the next save compares the same map. Control 8: the flash write ends before GO, the window's byte overwrites the mark: red.
  Against turn 4's devram both checks are red (the access waits out the hold, then clears the bit).
- (c) scenario "overlap": cartridge A's areas 0x200000+128K (chip 0) and 0x210000+128K (chip 0x40000) overlap in 0x210000-0x21FFFF; a write at
  0x218000 marks blocks 1 and 4 in one clock (two marks wait at once, both in FLMAP byte 0); each chip block keeps one system address, so both
  arms' images are defined. The random stimulus adds more writes there.
- Syntax checked only: `c++ -fsyntax-only -Wall` of `tb_nv.cpp` and `nv_app.cc` against a stub of `Vtb_nv.h` (no model built).

Night list: `sim/nv/nv.sh` (all of the above; it also proves turn 4's slimming), `sim/fdc`, `sim/l2`, `sim/machine`.

## 4. Record 8: the C-BIOS, `vampier.db` and the notices in the `.cor`

- **What the kit offers:** nothing. Upstream's `tools/pack_core.sh` passes no `--files`; `trx64cfg.core()` knows no install key; `ci/lane.sh`
  runs `pack_core.sh` with no hook; overrides cover block files only. grep `install_dir|install_old|--files` over `tools/ ci/ docs/upstream/*.md`:
  only MultiCore's own guides under `docs/upstream/multicore/`.
- **MultiCore's way:** `core.toml` `install_dir` / `install_old`, a committed folder under `cores/<id>/`, read by `tools/pack_large_cor.sh:60-64`
  and `tools/pack_cores_mc.sh:85-86`, passed as `--files` / `--files-old` (`tools/core_toml.py:79-83`, T175).
- **Why not a committed folder here:** the C-BIOS ROMs may exist only in their vendored place (`app/tests/test_vendor.cc` S1.4: no ROM-like file
  anywhere in `cores/msx/` but `app/data/msx_mister/tools/CreateMSXpack/ROM/cbios/*.rom`; decision Q3). The set also differs per bitstream.
- **The change (minimal, diverges from upstream):** `tools/pack_core.sh` (+5 lines, marked `FORK CHANGE`): `core.toml` `install_stage` names a
  script (repository path); `pack_core.sh` runs `python3 -I <script> <id> build/<id>/files` and adds `--files build/<id>/files` to `pack-large`.
  Without the key nothing changes (the example core, `tests/tools/test_build_scripts.sh`: its cases are `--app-only`, before the change).
  `cores/msx/core.toml`: `install_stage = "cores/msx/app/tools/make_files.py"`; `make_variant.py` copies the key into `cores/msx2/core.toml`
  (same script, id `msx2`). Not in the bitstream key (`ci/keys.py` CORE_KEYS). `ci/lint.sh tree` shows one ownership warning for it
  (`check_ownership.py` fork mode is green unless `--strict`; before this commit: 0 upstream paths changed). A pull request to core-example
  (an install key in `pack_core.sh`) is Alex's call.
- **Contents** (`make_files.py`, the app coder's, unchanged): `roms/` the C-BIOS ROMs the bitstream's machines name (`mkmachines.py --cbios`),
  `vampier.db`, `NOTICE`, `ESE-NOTICE`, `CBIOS-LICENSE`. `msx`: 10 files, 262,123 bytes (6 ROMs: `cbios_disk`, `cbios_logo_msx1`,
  `cbios_main_msx1{,_br,_eu,_jp}`); `msx2`: 17 files, 442,347 bytes (13 ROMs). Each file under `FILES_MAX` (256 KiB).
- **Checked:** `make_files.py` under python 3.10 and 3.12 (same output); `cor_pack.py files-record` of both folders; `pack-large` with the
  bitstream and app taken out of a turn-4 `msx.cor` plus `--files`: `cor_pack.py check` passes, record 8 lists the 10 paths, manifest
  `files_count` 10.
- **Licence:** C-BIOS's clause 2 (binary redistribution reproduces the notice in the materials) is met by `CBIOS-LICENSE` beside the ROMs in
  record 8, and by `NOTICE` (now names what a `.cor` carries). `PROVENANCE.md` and `LICENSING.md` say what record 8 holds; `make_notice.py`
  text and `app/data/NOTICE` regenerated (`cores/msx2` copy too). The ROMs of Alex's machines never enter the tree or a `.cor` (Q3, Q6).

## 5. Checks (day rule: `nice -n 20`, one at a time; no model build, no bench, no Vivado)

- `sim/lint.sh`: green (both lists; the layer2 under `default_nettype none`; steps 1-7 with controls).
- `verilator --lint-only -Wall` of `msx_devram.sv` alone: 58 warnings, the same set as before the change (PROCASSINIT and the known unused bits).
- `make_variant.py msx2 --check`: green under 3.10 and 3.12. `test_make_variant.py`: all green under 3.10 and 3.12.
- `make_notice.py --check`: ok. `mkmachines.py --check`: current (252 machines).
- App host tests, built as `ci/lint.sh core:msx` builds them (SDK 0.6.6 include, the TOML A's driver table): `test_machine_app`, `test_msx`,
  `test_msxload`, `test_msxkbd`, `test_vendor`: all pass.
- `layer2_ports.py check msx`, `check msx2`: 247 ports.
- Not run: `ci/lint.sh` (day rule), `sim/nv`, `sim/fdc`, `sim/l2`, `sim/machine`, `test_pack`, `test_machine`.

## 6. What the run must show

- **lint:** green; one ownership warning (`tools/pack_core.sh`).
- **Both keys move** (code changes in `msx_fbw.v`, `msx_regs.v`, `msx_devram.sv`, `layer2_msx.v`; the comment-only edits of `msx_ddr.v`, `msx_avl.sv`
  alone would not): two builder runs.
- **`msx`:** routed, WNS >= 0, LUT about turn 4's 25,778 (R2 +0; `vinfo` and its 30 FF had no reader, so Vivado swept them already; the FLMAP port mux is the same size). `vivado.log`: no
  `[Synth 8-8895]` for `dev_win` / `mem_stall`.
- **`msx2`:** routed, WNS >= 0, about 27,793 LUT.
- **core lanes:** step "6, 11 The app and the .cor" prints `make_files: msx: 10 files, 262123 bytes` / `msx2: 17 files, 442347 bytes` and
  `<id>.cor: ... checked`; the `.cor` is that much larger than turn 4's.
- **Emulator: msx / msx2:** green. The base writes the record's files into the emulated core folder at the start; a red round here would be
  the first place it shows.

## 7. Where Alex gets the `.cor` files

`m1` is not in `[releases] publish_refs` (`["main"]`), so the run makes **no `msx-<sha8>` / `msx2-<sha8>` pre-release**. Each core's lane uploads
the **workflow artifact `deliver-msx` and `deliver-msx2`** (`.github/workflows/matrix.yml:424-429`, kept 14 days): `<id>.cor`, `<id>.elf`,
`deliver.json`, `SHA256SUMS`.

```
gh run download <run id> -R Jondalar/TRX64U-MC-MSX -n deliver-msx  -D ~/Downloads/msx-turn5
gh run download <run id> -R Jondalar/TRX64U-MC-MSX -n deliver-msx2 -D ~/Downloads/msx2-turn5
```

The bitstreams with their reports are the pre-releases `bit-msx-<key>` and `bit-msx2-<key>` (the keys are in the run's dispatch log).
On the stick: the `.cor` where the host menu takes cores from (the emulator profile uses `/Usb0/cores/msx.cor`); at its first start the core
writes `roms/cbios_*.rom`, `vampier.db` and the three notices into its folder (`cores/msx/`, `cores/msx2/`; `desc.toml` `folder`), and with no
`machine.sel` it loads the bitstream's first C-BIOS machine (`msxapp.cc` `default_index`): the C-BIOS logo is the first picture to expect.
Alex's own ROMs go into the same `roms/` folder by their openMSX names (4.4); F5 "Machine" picks the machine.

## 8. Open, and Alex's

- Alex's: a pull request to core-example for an install key in `tools/pack_core.sh` (outward); pixel aspect 4:3 or 1:1 and machine choice as
  a file (both from `docs/handover/m1-app.md`).
- Night list: `sim/nv` (R8 paths, turn 4's slimming, the FLMAP order fix), `sim/fdc`, `sim/l2`, `sim/machine`.
- WP9b: `--files-old` once a C-BIOS or `vampier.db` changes (the base writes a record-8 file only when it is missing).

## Paths

`cores/msx/rtl/msx_fbw.v`, `rtl/msx_regs.v`, `rtl/msx_ddr.v`, `rtl/msx_avl.sv`, `rtl/own/msx_devram.sv`, `layer2_msx.v`, `core.toml`,
`sim/nv/tb_nv.cpp`, `sim/nv/nv.sh`, `app/tools/make_notice.py`, `app/data/NOTICE`; `cores/msx2/` (generated); `tools/pack_core.sh` (fork change);
`PROVENANCE.md`, `LICENSING.md`; `docs/specs/msx-architecture.md` (4.3, 9.1, 9.4), `docs/specs/msx.md` (progress); this file.
