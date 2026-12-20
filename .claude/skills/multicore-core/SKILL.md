---
name: multicore-core
description: Build or improve a core for TRX64U MultiCore (C64 Ultimate / Ultimate 64 Elite II, XC7A50T) in a fork of core-example - the large core (host top + layer2 module, one bitstream), core.toml and the blocks, overrides of host files, the 247-port contract, the app on the pinned SDK (TOML A gateware.toml, TOML B sdk.toml, desc.toml menu record, the core's library), the bitstream key and the Vivado hosts (none, local runner, rented server), the pre-release and the registry entry, taking upstream's release tags. Use before changing anything under cores/, trx64.toml, an override, or when a pipeline run of a fork is red.
---

# Building a core with the MultiCore framework

This skill is the method for a core repository that is a fork of `trx64-mc/core-example` (T279 skill 3, T279.1 D12). For RTL,
timing and Vivado practice on the XC7A50T load the other skill, `.claude/skills/c64u-gateware/`. Its paths are MultiCore's tree: there
`host/` is here `blocks/host/`, `cores/common/` is `blocks/common/`.

The code is the evidence: the scripts, the reports of Vivado, the run's log. Read them before you believe a comment or a guide.

## 1. What a core is

- From 0.4.x every core is a **large core**: one full bitstream of the XC7A50T = MultiCore's host top (`blocks/host/top.v`: HDMI, the A/V
  port, DDR2, the RISC-V system with Gideon's peripherals, USB, network, buttons, the ICAP loader) + the core's module `layer2_<id>`.
  The host menu starts it; "Return to host menu" goes back by an IPROG from flash address 0 through the ICAP loader (hand-over contract §7, `docs/upstream/core-guide.md`). DFX partial cores are
  MultiCore's past (ADR-0065, `docs/upstream/multicore/adr-0065-large-cores-only.md`); do not build one here.
- `layer2_<id>` has exactly the 247 ports of `blocks/contract/layer2_ports.txt`. `tools/build_core.sh` renames it to `layer2`.
  `python3 tools/layer2_ports.py check <id>` is the check; `decl` prints the declarations.
- A core is `cores/<id>/`: `core.toml`, `layer2_<id>.v`, `rtl/`, `app/`, `logo/`, optional `override/` and `build.tcl`.
- The `.cor` = bitstream + app + menu record (record 6) + icon, packed by the SDK's `cor_pack.py pack-large`, checked by `cor_pack.py check`;
  record 8, the files the core writes into its folder, from `core.toml` `install_dir` (a committed folder) or `install_stage` (a script that
  writes `build/<id>/files`), one of the two (`docs/upstream/layout.md`). Neither moves the bitstream key.

## 2. Ownership: never edit upstream's paths in a fork

`ci/upstream.toml` decides. Upstream owns `.github/workflows/`, `ci/`, `runners/`, `vivado/`, `blocks/`, `sdk.pin`, `tools/`,
`tests/`, `cores/example/`, `docs/upstream/`, `.claude/skills/`. The fork owns `trx64.toml`, `cores/<id>/`, its documents, `docs/`
outside `upstream/`. A fork that edits an upstream path gets a conflict at the next merge of an upstream tag.

- A fix of an upstream path: a pull request to upstream (or to MultiCore for a synced file: `FROM` says which).
- A core that must change a block file: `cores/<id>/override/<block>/<path>` (the build copies it over, prints one line, and it enters
  the key). `python3 tools/check_ownership.py` lists the overrides whose upstream file moved after a merge; reconcile them.
- `trx64.toml` holds every per-fork value. Read it with `python3 tools/trx64cfg.py json`. No script may hold a per-fork value.

## 3. The gateware

1. Start from `cores/example/` (`tools/new_core.py <id>`): the register block, the frame writer and the raster are the example's own files, copied
   and renamed into your core's `rtl/` (yours to change, not host files); the picture is an RGB565 frame buffer in DDR2 that the host shows on HDMI
   and the A/V port. The rules the host reads it by (row stride = `[video] w` x 2, 16-byte rows, `latest`/`seq`) and the halt rule (never OR
   `app_pause` into a halt) are in `docs/upstream/core-guide.md`.
2. `core.toml` `blocks` = only what the gateware reads. Each extra block moves the key on every upstream change of it.
3. Unused outputs sit at the idle value of the host's decoupler (see `blocks/host/top.v`), never floating.
4. Check without Vivado first: `tools/build_core.sh <id> --stage-only`, `ci/lint.sh core:<id>`, `cores/<id>/sim/l2/l2.sh` (layer2 against the host's side), a simulation bench of your RTL.
5. Vivado: `tools/build_local.sh <id>` (Linux x86-64, the fork's own `vivado-env` image). Negative WNS fails the build. The budget is
   the XC7A50T: the host takes its share; read `utilization.rpt`, not an estimate.

## 4. The app

- Its own app, linked from the pinned SDK alone (`tools/pack_core.sh`): no code goes into MultiCore's shared app (T192 D24).
- `app/gateware.toml` (TOML A): the core's register blocks; the SDK generates `drvtab.h` (`DRV_<block>_<property>_ADDR`) from it.
- `app/sdk.toml` (TOML B): `toml_a`, `base_toml_a = "host.toml"` with `base_blocks` (the host's mode register, the ICAP loader, the
  partition block, audio), the `[sizes]`, the libraries with their `register` function and exports.
- `app/desc.toml`: the menu record (core identity, `[video]` frame buffer, Freeze, `[[core_setting]]` bound to registers, `[[task]]`
  bound to operations). `descrec.py compile` checks it against the `[sizes]`.
- `app/lib/`: the core hooks and the operations and states; files through the base (USB stick, SD card), the network's REST service
  exposes every operation.
- `app/ue2emu.toml`: the emulator profile; `tests/coreapp/emu/core_round.sh` must see the core identified, started, its menu opened and
  closed.
- References: `docs/upstream/multicore/core-app-guide.md`, `sdk-guide.md`; the SDK's `example/` and `python3 .sdk/trx64-sdk-*/tools/app_build.py table`.

## 5. The pipeline of a fork

- `ci/dispatch.py` makes the plan from `trx64.toml` and `cores/*/core.toml`; `ci/lane.sh <id> <step>` runs a step; `ci/lint.sh tree|core:<id>`.
- The bitstream key (`ci/keys.py <id>`): the normalised content (comments and documentation out) of the core's blocks, the core without
  `app/`, `sim/`, `logo/`, `core.toml`, the install folder or script, the build scripts, plus the part, the image and `core.toml`'s build values (a build key added after v0.1.6 only when the core sets it). Same content = same
  key in every fork; `ci/bits.py` fetches `<prefix>bit-<id>-<key>` from the fork's releases, then upstream's.
- `[vivado] host`: `none` (default: a missing key is red, the message says `tools/build_local.sh <id> --publish`), `local`
  (`runners/local/install.sh`, one label, no default labels, a hook that refuses all but push/dispatch of `pipeline.yml`), `ephemeral`
  (`ci/ephemeral/`, a Hetzner server from the fork's snapshot, keeper and sweep), `builder` (the maintainer's builder, only for a
  repository it has a row for: the work order, the job `bitstreams`, `ci/keys.sh --data`, `ci/builder_bits.sh`; docs/upstream/pipeline.md).
  A pull request never reaches any of them.
- A red run: read the job's log first. `LANE RED: <id> fetch` = no entry for the key (publish one or switch the host); `LINT RED` names
  the file; `core_round` names the first missing step and prints the end of the emulator console.
- Do not iterate over CI: run `ci/lint.sh`, `tools/build_core.sh --stage-only`, `tools/pack_core.sh --app-only` locally first.

## 6. Delivery

- A push to `[releases] publish_refs` (or a tag `v<x.y.z>`) publishes `<prefix><id>-<sha8>` (or `-v<x.y.z>`): `<id>.cor`,
  `manifest.json`, `SHA256SUMS`. Draft, upload, verify, publish: never a half release. Older pre-releases are
  cleaned (`keep_prereleases`).
- The registry step (T239.4.5) calls the registry's `publish-entry.yml` on a tag `v<x.y.z>`; it is on after `python3 tools/register.py` (`[registry] publish = true`), see `docs/upstream/registry.md`.

## 7. Upstream's updates

`git fetch upstream --tags && git merge v<x.y.z>` (docs/upstream/updates.md). It moves `sdk.pin`, blocks, CI, tools, guides, skills and
`cores/example/`, never your files. After the merge: `python3 tools/check_ownership.py` (overrides whose `FROM` moved), then push; a
moved key needs Vivado or a published entry.

## 8. Never

- Commit a ROM, a disk image, a Kickstart or any file you may not distribute (the emulator round uses zero-filled stand-ins and Gideon's
  public `roms/`, fetched in the run).
- Open or copy Gideon's UltiSID, Copper, low-pass filter or sampler sources (MultiCore's clean room).
- Push the `vivado-env` image to a registry (AMD's licence).
- Run a pull request's code on the local runner or the rented server.
