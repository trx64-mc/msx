# Integrator, turn 6 (branch `m1`, 2026-12-19): core-example v0.1.6, record 8 through upstream's `install_stage`

Input: turn 5 (`m1` 08e642c, run 50536397438 green; keys `msx-aa9d59cf95a80548`, `msx2-57b618463018fd22`) and core-example's tag `v0.1.6`
(annotated, on 777cc801d; our PR #23 merged). **Not pushed:** both bitstream keys move, because of upstream's changes alone (section 4).

## 1. The merge (7639c18)

- `git fetch upstream tag v0.1.6`, `git merge --no-ff v0.1.6`, done as d575e98 did v0.1.5. Two conflicts:
  - `tools/pack_core.sh`: upstream's (`git checkout --theirs`, as `docs/upstream/updates.md` says). The turn-5 `FORK CHANGE` is gone.
  - `README.md`: ours (the fork's README; upstream changed only its registry text).
- Upstream's paths are now byte-equal to `v0.1.6` (`git diff v0.1.6 -- tools ci blocks tests docs/upstream .github .claude sdk.pin` empty).
  `tools/check_ownership.py` (after `git fetch upstream main`, 777cc80): **0 upstream paths changed**, 0 overrides. Turn 5 had one (`pack_core.sh`).
- The tag brings: install keys `install_dir` / `install_stage` (#23), build keys `vhdl2008` / `include_dirs` / `data_files` (#22), `[registry] listed`
  (#18-#20), the registry's new name `trx64-mc/registry`, `sdk.pin` 0.6.7 (MultiCore 2fa7d7f0), the `FROM` lines of every synced folder.

## 2. Record 8 through `install_stage`

- `cores/msx/app/tools/make_files.py` -> `cores/msx/install/make_files.py` (`git mv`). Its sources: `MASTER = <script>/../../msx/app`, so the same
  bytes work from `cores/msx/install/` and from `cores/msx2/install/` (msx2 has no C-BIOS ROMs and no `mkmachines.py`). Nothing else in it changed.
- `cores/msx/core.toml`: `install_stage = "install/make_files.py"` (relative to the core folder, as `tools/trx64cfg.py` wants; it refuses `app/`).
- `make_variant.py`: `root_copy` takes `install/*.py`; `cores/msx2/core.toml` gets the same relative value, `cores/msx2/install/make_files.py` is a
  byte-equal copy. Regenerated with `--write`; `--check` green (167 files).
- `test_make_variant.py` T8: the master's key and script, msx2's key and byte-equal copy (nothing else in `install/`), and both copies run from the
  tree stage msx 10 files (6 ROMs) and msx2 17 (13 ROMs). The T2 "nothing extra" check accepts `install/`.
- `NOTICE` (`make_notice.py`, both copies), `PROVENANCE.md`, `msx-architecture.md` 4.3 and 9.4, `core.toml` comment: the new path; "a fork change of
  upstream's script" is gone.
- **Output:** the same paths as turn 5 (msx 10, msx2 17). Checked against record 8 of the turn-5 `.cor` files (run 50536397438, `deliver-msx`,
  `deliver-msx2`): before the `NOTICE` edit byte-equal (msx sha256 `c64bd6a0a0c554a3`, msx2 `cf93bb7b2472da27`); after it every file is equal but
  `NOTICE`, which names `install/make_files.py` instead of `app/tools/make_files.py` (24,347 bytes instead of 24,349). `make_files` now prints
  `msx: 10 files, 262121 bytes` / `msx2: 17 files, 442345 bytes`. A stick that already has the turn-5 `NOTICE` keeps it (the base writes a
  record-8 file only when it is missing).
- Run as `tools/pack_core.sh` runs it (`cd` root, `python3 -I cores/<id>/install/make_files.py <id> build/<id>/files` into an existing empty
  folder): fine; `cor_pack.py files-record` of both folders: fine.

## 3. `[registry] listed`

v0.1.6 brings the key (`tools/trx64cfg.py`: hidden / test / stable, default stable). `trx64.toml`: `listed = "test"` (Alex 2026-12-18), `msx.md`
section 5 item 7 closed. In the same section: the stale note "Off until the registry repository exists" -> upstream's "Off until tools/register.py
sets publish = true", `repository = "trx64-mc/registry"` (`trx64cfg.py` MOVED already read the old name as this one).

## 4. Bitstream keys: both move, through upstream alone

`ci/keys.py` with the pinned code-hash libraries (`ci/install_codehash.sh` into the scratchpad; the old `keys.py` of 08e642c reproduces turn 5's
keys, so the setup is sound):

| keys.py | tree | msx | msx2 |
|---|---|---|---|
| turn 5's | 08e642c (turn 5) | `aa9d59cf95a80548` | `57b618463018fd22` |
| turn 5's | 08e642c + `blocks/*/FROM` of v0.1.6 | `aa9d59cf95a80548` | `57b618463018fd22` |
| turn 5's | 08e642c + `tools/build_core.sh` of v0.1.6 | `b94b7e46483c5f27` | `214ffe9e76ed35b0` |
| turn 5's | 08e642c + `tools/build_core.tcl` of v0.1.6 | `7748aaddc3783ddb` | `37db528988615aa2` |
| turn 5's | 7639c18 (the merge) | `c7a70cb4bee5b8d7` | `c464fa22e982a185` |
| v0.1.6's | 08e642c (turn 5) | `4ee8b1f41e1b4372` | `526bf2a2b0cec0be` |
| v0.1.6's | 7639c18 (the merge) | `42e46768edda0011` | `ced5c3d6e7445113` |
| v0.1.6's | this commit (record 8 moved, listed) | **`42e46768edda0011`** | **`ced5c3d6e7445113`** |

- Why: (a) `tools/build_core.sh` and `tools/build_core.tcl` are key files (`BUILD_FILES`) and #22 changed their code (data files copied into
  `stage/host/`, `TRX_VHDL2008`, `TRX_INCLUDE_DIRS`); each alone moves the key. (b) #22 added `vhdl2008`, `include_dirs`, `data_files` to
  `CORE_KEYS`: the build values' JSON gains three empty keys, which moves every key even on turn 5's tree. The `FROM` files move nothing.
- Our change moves nothing: `install/make_files.py` is out of the key (`install_paths`), `core.toml` is out, `install_stage` is no build value.
- Vivado's input for our cores is the same as turn 5's: no `vhdl2008` (`read_vhdl` without `-vhdl2008`, as before), no `include_dirs`
  (`-include_dirs [list $core .]`, as before), no `data_files`. The rebuild would cost two builder runs and give the same design.
- No entry exists: `gh release view bit-msx-42e46768edda0011` / `bit-msx2-ced5c3d6e7445113`: not found. A push of `m1` queues two Vivado builds.
- Upstream's `docs/upstream/updates.md` says of #23 that a core without the install keys "keeps its bitstream key". True for #23, but #22 in
  the same tag moves every core's key, and the guide does not say so. It is upstream's file: a note to core-example is an outward step.

## 5. Checks (day rule: `nice -n 20`, one at a time; no model build, no bench, no Vivado)

- `sim/lint.sh`: green (both lists, steps 1-7 with controls).
- `make_variant.py msx2 --check`: green under 3.10 and 3.12. `test_make_variant.py`: all green (42) under 3.10 and 3.12.
- `make_notice.py --check`: ok. `mkmachines.py --check`: current (252 machines).
- SDK 0.6.7 (`tools/sdk_pin.py --fetch`): `descrec.py compile` and `app_build.py build --dry-run` of both cores fine; app host tests built as
  `ci/lint.sh core:msx` builds them (0.6.7 include, the TOML A's driver table): `test_machine_app`, `test_msx`, `test_msxload`, `test_msxkbd`,
  `test_vendor`: all pass.
- Upstream's `tests/tools`: `test_trx64cfg.py`, `test_build_keys.py`, `test_install_keys.py`, `test_check_ownership.py`, `test_build_scripts.sh`
  (fakes): all pass.
- `tools/build_core.sh msx|msx2 --stage-only`: fine. `layer2_ports.py check msx|msx2`: 247 ports.
- `make_files.py` of both cores under 3.10 and 3.12: the same output.
- Not run: `ci/lint.sh` (day rule), `sim/nv`, `sim/fdc`, `sim/l2`, `sim/machine`.

## 6. Open

- **Push of `m1` (two builder runs for a design that has not changed): the orchestrator's / Alex's call.** After it: the lanes print the
  `make_files` lines of section 2; `cor_pack.py check` of `deliver-msx` / `deliver-msx2`, and record 8 against section 2 (only `NOTICE` differs from
  turn 5's).
- The shared `.sdk/` now also holds 0.6.7 and its `CURRENT` names it; a checkout still pinned to 0.6.6 (`main`) unpacks its own again from the
  tarball that is there.
- A note to core-example about `updates.md` (section 4): outward, Alex's.

## Paths

`cores/msx/install/make_files.py` (moved from `app/tools/`), `cores/msx/core.toml`, `cores/msx/app/tools/make_variant.py`, `test_make_variant.py`,
`make_notice.py`, `cores/msx/app/data/NOTICE`; `cores/msx2/` (generated: `core.toml`, `app/data/NOTICE`, `install/make_files.py`); `trx64.toml`;
`PROVENANCE.md`; `docs/specs/msx.md` (item 7, progress), `docs/specs/msx-architecture.md` (4.3, 9.4); this file.

## 8. core-example v0.1.7 taken (2026-12-20, integrator #10)

- Merge `0a8128e` of tag `v0.1.7` (ea7a810, PR #24): `ci/keys.py`, `tests/tools/test_build_keys.py`, `docs/upstream/updates.md`, `.claude/skills/multicore-core/SKILL.md`. No conflict; nothing of the fork touched.
- Keys with the new `ci/keys.py` (same pinned code-hash libs): **msx `42e46768edda0011`, msx2 `ced5c3d6e7445113`** — unchanged from section 4; no entry moves.
- `check_ownership.py` against upstream's current main (ea7a810): 0 upstream paths changed, 0 overrides. (Against a stale `upstream` ref it lists 4 paths: the files this merge brought; fetch main first.)
- Checks (`nice -n 20`, one at a time): every `tests/tools` test, `test_build_scripts.sh`, `cores/msx/sim/lint.sh` (green), `make_variant.py msx2 --check` (167 files), `test_make_variant.py`: all green. No model build, bench or Vivado.
- `m1` stays unpushed until the next gateware change.

## 9. SDK 0.7.0 from the foundation (2026-12-21, integrator #11)

- MultiCore no longer publishes SDK releases: the SDK is `trx64-mc/sdk-foundation`, first release `sdk-0.7.0` (commit `e626fd47`, base API 4.5, ABI 4). Pinned by hand (`python3 tools/sdk_pin.py sdk-0.7.0 --repository trx64-mc/sdk-foundation`; core-example main 4314df0 does the same, untagged): `sdk.pin` names the foundation, tarball sha256 `dd0d2c1c...3fe3d`. `sdk_pin.py` writes only `sdk.pin`; `--fetch` unpacks into `.sdk/` and rewrites `.sdk/CURRENT` / `BUILT.json`, so the worktree got its own `.sdk/` (the shared one still holds 0.6.5-0.6.7 and its `CURRENT`).
- One break: `base_blocks` named `partition`; 0.7.0's `host.toml` has none (api.md 6.17.5.2: no partition, no decoupler since host 0.4.x). `cores/msx/app/sdk.toml` drops it (as core-example main's example), `cores/msx2/` regenerated by `make_variant.py --write`. No other app code touched; the app uses no `partition` symbol.
- `descrec.py compile` and `app_build.py build --dry-run` of both cores fine; host tests against the 0.7.0 include: `test_machine_app`, `test_msx`, `test_msxkbd`, `test_msxload`, `test_pack`, `test_vendor` pass; `test_make_variant.py` green, `make_variant.py msx2 --check` ok (167 files), `mkmachines --check` current (252), `make_notice.py --check` ok. Slip: running every `app/tests/test_*.cc` also ran `test_machine`, which calls `sim/machine/machine.sh --quick` (a Verilator model build, day rule); it stopped at the model build (`msx_tcface.sv` path error in `build/`), nothing left running. Not a 0.7.0 matter.
- Keys with `ci/keys.py` on the commit: **msx `42e46768edda0011`, msx2 `ced5c3d6e7445113`** — unchanged (the SDK is outside the key). No Vivado difference; `m1` stays unpushed.

