# Take upstream's updates; the SDK pin

## Merge a release tag (D5)

Upstream tags each release `v<x.y.z>`. A fork takes it by a merge:

```
git remote add upstream https://github.com/trx64-mc/core-example.git   # once
git fetch upstream --tags
git merge v<x.y.z>
git push
```

GitHub's "Sync fork" button does the same with upstream's `main` (not a release).

Upstream changes only upstream paths ([layout.md](layout.md)), so the merge has no conflict in your files. It moves `sdk.pin`,
`blocks/`, `ci/`, `tools/`, `tests/`, `.github/workflows/`, `docs/upstream/`, `.claude/skills/` and `cores/example/`. It changes no file
of `cores/<your core>/`, not `trx64.toml` and not your documents (scenario S7).

Before the merge, `python3 tools/check_ownership.py` lists the upstream paths your fork changed. Those can conflict. After the merge it
lists every override whose upstream file moved (scenario S8).

What can move your bitstream key: a change of a block your core reads, of the build scripts, or of `[vivado] image`. The first run after
the merge then needs Vivado (or a published entry: [build-local.md](build-local.md)). A merge that touches none of them needs none. A
`core.toml` build key that upstream adds after v0.1.6 enters your key only when your core sets it (`ci/keys.py` `CORE_KEYS_ALWAYS`).

New keys in `trx64.toml`: upstream never edits your `trx64.toml`. A new key has a default in `tools/trx64cfg.py`; the release notes name
it. Add it to your file when you want another value.

## Upgrade notes

**`blocks/ddt/` is gone (the release after v0.1.2).** The register block, the frame writer, the raster and the clock load of the example are
the example's own files now, `cores/example/rtl/example_{regs,pixw,dots,clk_load}.v`, and a core owns its copies. The merge deletes
`blocks/ddt/` and `tools/build_core.tcl` no longer reads it. A fork core made before this that reads those modules (its `core.toml` `blocks`
names `ddt`; `layer2_<id>.v` instantiates `ddt_regs`, `ddt_pixw`, `ddt_dots` or `ddt_clk_load`) copies them into its own core **before** it
takes the merge:

```
for m in regs pixw dots clk_load; do git show v0.1.2:blocks/ddt/ddt_$m.v > cores/<id>/rtl/ddt_$m.v; done
```

Then in `cores/<id>/core.toml` drop `"ddt"` from `blocks` and add the four files to `rtl` (`"rtl/ddt_regs.v"`, `"rtl/ddt_pixw.v"`, `"rtl/ddt_dots.v"`,
`"rtl/ddt_clk_load.v"`), commit, then merge. The copies keep their module names, so the rest of your core does not change; your key moves
once (the files are now in `cores/<id>/`, not in a block). Two things to know about the old `ddt_pixw.v`: its row stride is fixed to 352 pixels
(704 bytes) whatever `COLS` is, so a core whose picture is not 352 wide writes rows the host does not read (right picture in the DDR2, noise on
HDMI). Take `example_pixw.v` of this release instead (its stride follows `COLS`) or fix your copy the same way. And an `app_pause` ORed
into a machine's halt holds the machine from power-on; see "The halt rule" in [core-guide.md](core-guide.md) and add the layer2 bench
(`cores/example/sim/l2/`, copy it to `cores/<id>/sim/l2/`).

A core made with `new_core.py` after this release needs nothing: it has its own `rtl/<id>_*.v`.

**The example 0.1.5 (T321 P6).** The merge changes `cores/example/` only; a core made from an earlier example keeps its own copies and is not
changed. What the example does now, for a core that wants the same (each is in [example-core.md](example-core.md)):
- its core hooks `init` and `release` hold and release the machine (CTRL b0): with hooks that do nothing, neither the base's Reset nor Restart
  Core resets the machine;
- the setting "Video system" and the `start` hook: `board->video_set_system` and a raster of 263 lines for 60 Hz, no `io->video_format`
  ([core-guide.md](core-guide.md), "60 Hz");
- the test picture is in a register of its own (PICTURE 0x0A2), not in CTRL b3:2: a `reg_bind` register is written whole at every commit;
- `rtl/example_jrd.v`: `trx_j_rdata` reads the register window over JTAG (it was 0);
- the layer2 bench drives `cw_*` through the host's two register stages and reads the window over JTAG; the app has a host test
  (`app/tests/test_example.cc`, run by `ci/lint.sh core:<id>`).
A core made with this `new_core.py` gets core.toml `template` (lint warns while the core is the example unchanged) and its own `app/tests/`.

**v0.1.6: every core's bitstream key moves once.** The build keys `vhdl2008`, `include_dirs` and `data_files` (MultiCore T329,
[layout.md](layout.md#coretoml)) changed `tools/build_core.sh` and `tools/build_core.tcl` and added the three keys to the build values
of the key. So the first run after the merge of v0.1.6 builds each core with Vivado, also a core that sets none of them: its design is
the same as before. A fork that waits for its next gateware change before it takes v0.1.6 builds once instead of twice.

**`[registry] listed` (MultiCore T239.4.6).** `tools/trx64cfg.py` knows the key `listed`: `stable` (default), `test` or `hidden`, whether the
board lists the entry of every core of `[fork] cores` (hidden: never; test: on request). Upstream does not edit your `trx64.toml`. A fork may
add `listed = "test"` or `listed = "hidden"` to its own `[registry]`; without the key its cores are stable.

**`core.toml` `install_dir`, `install_stage` (record 8).** `tools/pack_core.sh` packs the files a core writes into its folder on the stick
when its `core.toml` names one of the two keys ([layout.md](layout.md#coretoml)). A core without them packs the same `.cor` as before;
the two keys move no bitstream key. A fork that changed its copy of `tools/pack_core.sh` for `--files` takes upstream's file in the merge
(`git checkout --theirs tools/pack_core.sh`) and names the key in its `core.toml`; the script or folder lies in `cores/<id>/`, outside `app/`.

## The SDK pin (D7)

The SDK of TRX64U MultiCore (headers, base archives, `descrec.py`, `cor_pack.py`, `app_build.py`, the menu simulator) is not in git.
`sdk.pin` names one SDK release of MultiCore's builds repository with every hash:

| Key | What it is |
|---|---|
| `sdk_version`, `sdk_release`, `sdk_repository` | the release |
| `sdk_tarball`, `sdk_tarball_sha256` | the file and its SHA-256 |
| `source_commit` | the MultiCore commit it was built from |
| `base_api`, `abi_major` | the API of the base the app links against |
| `api_headers_sha256`, `base_archive_sha256` | the headers and the base archive |

- `python3 tools/sdk_pin.py --fetch` downloads the tarball, checks it against the pin and unpacks it into `.sdk/`. The build and the
  pipeline do this.
- `python3 tools/sdk_pin.py <release>` writes every value of `sdk.pin` from a release. Upstream does this (never by hand); a fork gets
  the new pin with the merge.
- To try a newer SDK before upstream moves the pin, set `[sdk] release = "<release>"` in `trx64.toml`. The tarball is then checked
  against that release's `SHA256SUMS` only, and the run says so. Remove the key when the merge brings the pin. `deliver.json` and the
  pre-release's `manifest.json` name the SDK that was built (`.sdk/BUILT.json`, written by `--fetch`), so a trial names the trial.
- Upstream moves `sdk.pin` at each MultiCore release that changes the SDK (D19), in one change with the sync from the same MultiCore
  commit ([upkeep.md](upkeep.md)).

An `abi_major` bump means the libraries of the app are linked again; the pipeline does that at every run anyway.
