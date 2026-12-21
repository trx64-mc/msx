# Media integration: `.rom` cartridges, `.dsk` disks and saves into `m1` (integrator, 2026-12-21)

Plan: `docs/handover/media-plan.md` (decisions D1-D9 and the order in its section 5). Branch `m1`, from `a97c5eb` (= `origin/m1`, the head the
Vivado run 50778274235 builds). **Not pushed**: the orchestrator pushes after that run, so the next run only repacks.

## 1. Merged

| Branch | Commits | How |
|---|---|---|
| `media-m5` | M3 `755f3b2` `9e5efb3` `0813ab9`, M2 `8d6a083` `a1357c4`, M1 `e0bbd47` `69c02b8` `aac35d7`, M4 `5365914` `92d59d4` `1f52056` `5582095` `407016f`, merge `f893211` (media-m4 into media-m5), M5 `dd7e40a` | fast-forward of `m1` to `f893211` |
| `media-m1` | `c3c26eb` (cart_slots against the XMLs, msx2 stepped comparison, memory limit test, `ERR_NO_MEMORY` text) | merge `83ef055` |

M1's follow-up answered its three questions: `cart_slots` equals the XMLs' `<cart>` for all 252 machines (`msx` 116 A+B / 13 A / 2 none, `msx2` 109 A+B / 12 A); the
`ERR_NO_MEMORY` of machines 91/167 was a test artifact (all 252 load; two 16 MiB images are refused, tested, with a user text); stepped = one-shot for all 504 loads.

No gateware change: `git diff a97c5eb..HEAD` touches `cores/msx/app/**`, `cores/msx2/app/**` (generated), `cores/msx/sim/loader/tb_loader.cpp` (two Request defaults) and docs.

## 2. What the integrator changed (this commit)

1. `app/tests/test_machine_app.cc`: `rec.nstates == 4` is a lookup by name (`msx.machine`, `msx.machines`, `msx.status`); `test_msx.cc` L1 owns the whole list (11 states,
   18 ops).
2. **A disk in a drive the machine does not have says so** (plan 2.2.1, D-rule "no silent no-op"). Where the app learns it: `msx_config.fdd[1:0]` of the last good load,
   `msxload::Result.t.config` bits 10-11 (`msxload.cc` `finish`), one bit per drive of the one FDC position; the gateware shows an image to the controller only where the bit
   is set (`rtl/own/msx_secbuf.sv:209` `d_present = ok && fdd_en`, `fdd_en = msx_config.fdd[1:0]` `rtl/msx_top.sv:264`; upstream `blockDevMux.sv:80-86`). It covers the
   machine's own WD2793 / TC8566AF and the FDC cartridge in slot A (the firmware pack's FDC config writes the same bits, `msxload.cc:1032-1037`).
   - `lib/msxapp.{h,cc}`: `drives()` (the mask, -1 before a good load), `drive_missing()` (the sentence: "The machine has no disk drive: set Slot 1 to FDC, or choose a
     machine with one" / "... choose a machine with one" when it has no slot A / "The machine has only drive A"), `status_note()`.
   - `lib/msx.cc`: `msx.disk_mount` and `msx.disk_create` append the sentence to the answer ("a.dsk in drive A. The machine has no disk drive: ..."); "and reset" judges
     the machine the reset left (a Slot 1 = FDC applied by that reset gives a drive) and also stores the answer as a notice (the action closes the menu); after every
     load (release hook, cartridge job) the status ("Last load" in F5, the answer of `msx.pick`) names the mounted disks without a drive: "drive A (a.dsk), drive B
     (b.dsk) not read. The machine has no disk drive: ...". The disk stays mounted (it works once the machine has the drive).
   - Measured over the 252 (`test_machine_app` M9): `msx` 124 machines without a drive, 7 with drive A only; `msx2` 47 without, 62 drive A only, 12 A and B; never
     drive B alone; the mask is not 0 exactly when the machine has a controller.
3. `cores/msx2` regenerated (`make_variant.py msx2 --write`, `--check` green): only `cores/msx2/app/**` changed.
4. Comments the code contradicted: `msxapp.h` (disks are no longer "later"), `msxapp.cc` (the firmware pack comment: cartridges exist), `msxdisk.cc` (the boot sector
   check, section 4), `desc.toml` (the disk comment), `msx.cc` header.
5. Docs: `docs/specs/msx.md` (progress entry with D1-D9 and the order; open decision 6 closed by D1), `docs/specs/msx-architecture.md` (3.2 the measured memory worst
   case: largest machine 104 (`msx2`) 6,365,184 bytes, with two 8 MiB cartridges 23,142,400 bytes = 22.1 MiB, ends at `0x03611FFF` of the hole to `0x03EFEFFF`; 4.2 the
   mapper under B; 4.5 the names (D5) and `[sector_media]` decided; 9.2 WP-R4a, WP-R2, "after milestone 1"; 9.5 the DISK row), `docs/handover/m1-app.md`,
   `docs/handover/m1-r4a.md` 4 (`[sector_media]` + `[[media]]` with `eject_op`, no `media_slot` key; open point 2 answered). The plan's section 7 items in `msx.cc:6` and
   `desc.toml:22` were already fixed by M5.

## 3. Test results (2026-12-21, one at a time, `nice -n 20`)

Host tests (plan 3 compile line; `cores/msx/app/tests/*.cc` linked with every `lib/*.cc` of the core, the driver table of its own `gateware.toml`; never `test_machine.cc`):

| Test | `msx` | `msx2` (its generated `lib/`, its `gateware.toml`) |
|---|---|---|
| `test_machine_app` | green (139 ok) | green |
| `test_msx` | green (79 ok) | green |
| `test_msxdisk` | green | green |
| `test_msxkbd` | green | green |
| `test_msxload` | green | green |
| `test_msxnv` | green (2279 ok) | green |
| `test_pack` | green | green |
| `test_vendor` | green (red before G: `make_variant --check`) | green |

Also green: `descrec.py compile` (desc.bin `msx` 4067, `msx2` 4074 bytes), `app_build.py build --dry-run` (78 base sources, 8 library sources), `make_variant.py msx2
--check`, `tools/test_mkdsk.py`, `tools/test_make_variant.py`. No compiler warnings. **Not run:** `ci/lint.sh` (both groups build Verilator models where Verilator is
installed: `tree` the PLLE2 model, `core:msx` `sim/l2` and `test_machine.cc`), the riscv link, CI's `ue2emu core_round` (the push's run does them).

## 4. The blank disk's boot sector (M3): verdict

No openMSX source is on this machine (searched `~/Development`, the vendored tree, Spotlight). Checked instead against real MSX disk images found locally (605 `.dsk`,
those of 737,280 / 368,640 bytes, formatted by NO$MSX, DSKTOOL, DiskMgr, fMSX, RuMSX and Sony, Canon, Melco disk ROMs): the BPB (0x0B-0x1D) of our 720 KB and 360 KB images
is byte-equal to theirs (512, 2, 1, 2, 112, 1440 / 720, F9 / F8, 3 / 2, 9, 2 / 1, 0); FAT bytes 0-2 equal (F9/F8 FF FF); 0x1E = RET with zeros after it is exactly what
NO$MSX's blank disks carry (the other formatters put D0 = RET NC and an MSX-DOS loader there). The only boot-sector difference to the NO$MSX image is byte 1 (EB **3C** 90
against EB **FE** 90) and the OEM name. **Verdict:** the format follows the convention of real MSX disks; that a disk ROM boots it to Disk BASIC and `FILES` lists it stays
the board's check.

## 5. What the board session must check (plan 3.3, per core)

C-BIOS and an own machine; per item a note in `msx.md`:
- a 32 KB ROM and a MegaROM (Konami SCC) by database; a ROM not in the DB (guessed, then "Choose mapper");
- an ASCII8-SRAM game saved, Reset, restart of the core, still there; FM-PAC SRAM (BASIC `CALL FMPAC` save); missing `FM_PAC_EN.ROM` refused with its SHA1; a flash ROM
  written and kept;
- `.dsk` boot on a drive machine (`msx`: Philips VG8020 + Slot 1 = FDC; `msx2`: e.g. HB-F700P) and on a TC8566AF machine (`msx2`); a file saved from MSX-DOS, ejected, read
  back on the Mac (`mkdsk.py ls`); read-only file -> "Write protect error"; setting WP On -> same; disk swap; blank disk made by us listed by `FILES`; Persist medium mounts;
  Return to host right after a disk write: file intact;
- the USB keyboard types (the `media.poll` fix);
- **new:** a disk into a machine without a drive (C-BIOS): the answer names it, "and reset" shows the notice at the next menu opening, F5 "Last load" names it; drive B on
  a one-drive machine says "only drive A".
- **review fixes (section 8):** a disk swapped in the menu while DOS runs: `FILES` lists the new disk and nothing of the old one is written to it (B2, WD and TC machine);
  "Choose mapper", Reset, the mapper stays; a ROM inserted with Slot 1 = SCC stays after Reset and Slot 1 reads "Cartridge file"; F5 machine change after a plain Reset
  (B3); keys typed in the open menu do not reach the MSX (G3); a save file made unreadable (e.g. a wrong header) is not overwritten by the autosave (G2).

## 6. What stays untested before the board

- Every path through the gateware: `msx_secbuf`, the WD and TC faces, `msx_devram` (saves), `msx_mem` ch2 (flash). `sim/fdc`, `sim/fdc/tc`, `sim/nv`, `sim/machine` S7 have
  never run (WP-N, after the board by Alex's order).
- The base's job stepping of `msx.cart_insert` (`job_step`, progress, cancel, menu closed mid-job): only the fake base of `test_msx` drives it.
- Autosave end to end: `freeze_start` -> poll -> `nv_save` with the real base's freeze order and `CTX_FROZEN`; `media_flush` before the base's `sec_sync_all` (plan risk 2:
  a sector still queued in `msx_secbuf` at Return to host / power-off is written after the base's sync).
- The boot sector by a real disk ROM (section 4).
- Load time of a big persisted cartridge inside the release hook (one call, no progress; plan risk 3).

## 7. Open points

- `make_variant.py`'s generated headers read "GENERATED by cores/msx2/app/tools/make_variant.py" in `cores/msx2` (the identity substitution rewrites the tool's own path;
  the tool lives in `cores/msx/app/tools/`). Cosmetic, but fixing it changes the banner of `layer2_msx2.v`, so it belongs in a run that moves the `msx2` key anyway.
- Without the firmware pack (not writable) a ROM cartridge's configuration cannot be read either: the load stops with `ERR_NOT_FW_CONF` (`msxload.cc` `search_crc`) and
  msxload's generic text, while a firmware slot type gets the app's sentence "needs the cartridge firmware pack, which cannot be written". Not silent; read in the code,
  not tested.

## 8. Review fixes (media review of 2026-12-21, app only, no gateware)

The review (3 blockers, 3 bugs, 12 nits) was checked against the code; every finding held. Each blocker and bug has a test that failed before the fix (`test_msx` L8, L11-L15,
`test_machine_app` M8, `test_msxnv` N7). `test_msx`'s fake base now does what `boot_cold_reset` does (media_flush, init, every reset-time setting, release) and its
`sectors.mount` writes DISK +0 = 0, size, +0 = 1 like `sectors.cc`.

- **B1 fixed.** `slot_type_op` remembers the value it last applied (`g_slot_set`) and does nothing for the same value; `set_slot_type` with the slot's own type changes nothing,
  another type keeps path and mapper (they come back with "Cartridge file"). The setting follows the slot (`slot_setting_follow`) after insert, eject, cancel and the mount slots
  (a ROM = "Cartridge file", an emptied firmware type = "Empty"), and a new type calls `mount_notify` so the stored spec is "" and the next start does not put the ROM back.
- **B2 fixed (app).** `mount_disk` writes DISK +0 = 1 once more after a good `sectors.mount`: three toggles of `m_gen` per mount, an odd count the faces see as a change
  after the freeze (`msx_wdface.sv` / `msx_tcface.sv`: `gen_q != d_gen` latches `dskchg`; while the clock runs each toggle latches the same flag). Eject is one write: odd already.
  Left: a mount the base makes by itself while frozen (config load: a reset follows; a REST mount with the menu open) still toggles twice.
- **B3 fixed.** `chosen()` closes the read cache right after reading `machine.sel`, on every path.
- **G1 fixed.** A failed write (save image, or the disk's queue not draining) stops the first action that needs it with the reason and "Do it again to go on without it"; the
  same action again goes on with a notice. The write is retried at every later flush; the mark clears when a write works or nothing waits. It stops once on purpose: Return to
  host leaves the core, where no notice is read. Autosave failures are notices only.
- **G2 fixed.** `msxnv::load` names in `unloaded` every owner whose file is there and did not load (no open: `Files::exists` = `fs->stat`; header or flash header mismatch;
  window failure; LOST). Those owners (`nv_keep`) are left out of the autosave, `media_flush`, the save before a reload and `media_pending`; the status and a notice say
  "<file> not loaded, not overwritten (Save battery RAM now replaces it)". Only "Save battery RAM now" writes them.
- **G3 fixed.** With the menu open (`CTX_FROZEN` or `CTX_MENU_OPEN`) `msx.poll` calls `media.poll` only while DISK STATUS b0 or MBOX b0 is set, and never in the poll that
  takes `freeze_start`'s mark. Left: while a sector drains with the menu open, `rawkeys_pace` still runs (the base has no operation for the mailbox alone).
- Nits fixed: 1 (`NAME.tmp` loads when `NAME` is gone), 2 (window opened before the queue wait, save and load), 3 (LOST cleared before the load's writes, read after: owner 0
  named, text), 4 (the reload's failed save kept in the status, with a notice; not a stop: the door before the load already stopped once, G1), 5 (`slot_spec` -1 when it
  does not fit), 6 (the slot in "mapper is not known" from `loader.r.cart_id`), 7 (a status with a warning becomes a notice, its tail when longer than 199 bytes), 8, 9, 10
  (".dsk" added unless the name ends in it, any case), 11 (the old read-only bit back when the mount fails), 12 (`slot_spec` 0 while the insert job runs; `mount_notify` at its end).
- Nit 10 left in part: "Create blank disk" always goes into drive A (D7: the task carries no drive; a drive choice needs a menu change).
- Tests (one at a time, `nice -n 20`, never `test_machine.cc`): `msx` test_msx 133, test_machine_app 156, test_msxdisk 43, test_msxkbd 96, test_msxload 159, test_msxnv
  2289, test_pack 378, test_vendor 41 checks, all green; `cores/msx2`'s library (regenerated) under the same tests except test_vendor: green. `descrec.py compile` (records
  byte-equal to before: comments only), `app_build.py --dry-run`, `make_variant.py msx2 --check`: both cores.
- Later, gateware (next run that moves the keys): a sticky per-unit change flag in `msx_secbuf` (set on cpu_clk by every mount event, cleared by the face's ack) would make
  any mount visible whatever the count; and a CM of a sector whose page is dirty after a mount (`msx_secbuf.sv` CM path), same owner, lower priority.
