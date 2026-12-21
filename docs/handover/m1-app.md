# WP9a: app core for the first picture (branch m1-app, from m1 18a2506)

## Done
- `lib/msxapp.{h,cc}` (host-testable): machine choice (`<core folder>/machine.sel`, the id "Vendor/Name"), ROM lookup by openMSX name in own `roms/` then the other core's folder (4.4), packs from `msxpack`, load through `msxload` (mem_limit = the hole of 3.2), errors as text (missing ROM: file name + SHA1; other core's machine: the sentence of 9.4; loader errors by `error_text`), the F5 rows (252, other core marked `disabled`, current `cyan`).
- `lib/msx.cc`: `release` hook loads the chosen machine while held, hands layout + character table to `msxkbd`, then releases; a failure keeps it held (b0), message = hook message + `ctx->notice` + state `msx.status`. `init` writes the status word once per app start (zeros, MiSTer's start values) and commits. Op `msx.pick` (stores the choice, `machine.cold_reset`), states `msx.machine`, `msx.machines`, `msx.status`.
- `menu.toml` (library menu, merged into record 6 - checked with cor_pack's `toml_b_libs`/`merge_menus`): F5 tab "Machine" with a list node. `sdk.toml`: msxpack/msxapp linked, `needs msxkbd`, `menu`.
- `msxpack`: `MachineInfo::bitstream` (generation 1 -> msx, else msx2), `machine_chars`. `mkmachines.py --cbios`, `make_files.py <id> <dir>` stage record 8 (C-BIOS of that bitstream, vampier.db, notices).
- **Review R1 fixed:** `desc.toml [video]` and `msx.cc` W/H were 352x200; now 576x576 (msx_fbw COLS/ROWS, msx_regs GEOM_LINES/PIX_W, layer2 all 576), x0/y0 centred. `msx.save` now writes the BMP row by row (a 663 KB buffer is gone). cores/msx2 regenerated, `make_variant --check` green.
- Tests (host, run): `test_machine_app` (all 252 machines load in their bitstream, other core refused before anything is touched, lookup/other folder/missing SHA1, choice file, list, hooks on a real folder with the real C-BIOS, msx.pick), `test_msx` updated; `test_msxload`, `test_msxkbd`, `test_make_variant.py`, `mkmachines --check`, `make_variant --check`, descrec compile, `app_build --dry-run` green. Not run here: `test_pack` (python oracle), `test_machine` (Verilator), the riscv link (no toolchain locally), `ue2emu core_round` - CI.

## Needs others
- **Record 8 (integrator / upstream):** `tools/pack_core.sh` is upstream's and passes no `--files`. It must run `python3 -I cores/msx/app/tools/make_files.py <id> build/<id>/files` and give `cor_pack.py pack-large ... --files build/<id>/files`. Until then Alex copies `roms/cbios_*.rom` and `vampier.db` into the core folder by hand (`make_files.py` stages exactly that).
- Progress line in msx.md (integrator's file).
- No gateware change needed.

## Media work (2026-12-21, `docs/handover/media-plan.md`, `docs/handover/media-integration.md`)
The lines below that said "cartridges empty", "disk, saves later" are superseded: packages M1-M5 are merged into `m1`. `.rom/.mx1/.mx2` into slot 1 / 2 as a job with progress
(`msx.cart_insert`), mapper by `vampier.db` CRC32 / header / guess / "Choose mapper", the slot types of the settings "Slot 1" / "Slot 2" (a firmware cartridge whose ROM is
missing is refused naming file and SHA1), saves (`msxnv`: `saves/<ROM>.sav`, `saves/<machine>.nv`, FM-PAC / GM2), Reset without reload unless something changed (D3),
`.dsk` in drives A / B through the base's `[sector_media]` (read-only bit, write protect, blank disks, a drive the machine lacks is said), the `[mount]` slots "Cart 1/2",
the library poll `msx.poll` that runs the base's `media.poll` (the USB keyboard's events and the disk mailbox). Untried on the board.

## First-cut / later packages
- Firmware pack region by keyboard (JIS -> JP); a firmware pack that cannot be written is not offered, and a slot type that needs it says so (media work).
- SHA1 index / "SHA1 differs" / Scan ROM folder: WP9b (`Io::find` already gets the SHA1). No per-row "ROMs found" in the list.
- A load from the release hook (start, Reset after a change, a restored cartridge) runs in one call with no progress display; an insert from the browser is a job with progress (media work).
- Held-mode PC layouts [87:90] (WP-R3): not done. Tape, mouse/joystick settings: WP13/WP16 (disk and saves: media work).
- STATUS bit 0 of the word comes from CTRL b0; only the kana bits are ever set besides.

## Alex's decisions
- **Pixel aspect:** `aspect_x:aspect_y = 4:3` is the video coder's proposal (about a PAL TMS pixel); square 1:1 is the other. The host draws 4:3 at Scale Fit; at Integer scale 1 the SDK's `width_factor` (video.cc) rounds 4/3 to 1 (square).
  Board test 2026-12-21 (turn 5): HB-75P to BASIC, picture 96 source pixels left of centre in both cores: `x0 = 576` assumed a 768-wide picture, the SDK centres at 672 and takes the rest as the core's offset (`init_bias`). Fixed: `x0 = 672`. The text looks wide because the border is off (status bit 41): open decision.
- Machine choice is a file (`machine.sel`), not a settings row; confirm.
