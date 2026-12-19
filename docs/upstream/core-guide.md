# Building a core in a fork

This is the guide for a core in a fork of this repository. It names this repository's tree and files. MultiCore's own core guide
([multicore/core-guide.md](multicore/core-guide.md)) is the background it was written from: that text describes MultiCore's tree
(`coreapp/cores/<name>.cc`, `host/layers.txt`, `mono/`, DFX partials), not yours. Read it for what the host does for a core (its
sections 4 and 6); do not follow its file names or its build steps.

## What a core is here

A core is a **large core** (ADR-0065, [multicore/adr-0065-large-cores-only.md](multicore/adr-0065-large-cores-only.md)): one full
bitstream of the XC7A50T that holds the host's top and your machine, packed with your app and an icon into one `.cor`. The host menu
starts it; the way back to the menu is a reconfiguration from flash (below). There is no partition, no partial bitstream and no
`pb_l2`. DFX cores belonged to 0.3.x; nothing in a fork builds one, so skip section 3 of the MultiCore guide.

## What is the host's and what is the example's

| The host's contract (never edited here; a change goes to MultiCore) | The example's own (copy, rename, change; `new_core.py` copies it for you) |
|---|---|
| `blocks/host/`, `blocks/common/`, `blocks/gideon/`, `blocks/icepi/`, `blocks/tools/` | `layer2_example.v` (except its port list) |
| the 247 ports of `layer2` (`blocks/contract/layer2_ports.txt`) | `rtl/example_regs.v`: the register block |
| the register window `cw_*` (0x101A0000), the DDR2 ports `c_*` and `e_*`, the halt rule (below) | `rtl/example_pixw.v`: the frame writer |
| the `[video]` rules of the frame buffer (below) | `rtl/example_dots.v`, `rtl/example_video.v`: the raster and the picture |
| | `rtl/example_clk_load.v`: a flop on each unused clock port (a carry-over from MultiCore's DFX builds; harmless in a flat build) |
| | `rtl/example_jrd.v`: the register window read over JTAG (`trx_j_rdata`, MultiCore's `trxdbg.sh trx`) |
| | `sim/l2/`, `app/`, `logo/` |

The picture path and the registers belong to your core; the example shows one way. Every file of `cores/example/` starts with the line that says it is the example's own; the RTL files, `layer2_example.v`, `app/desc.toml` and
`app/lib/example.cc` then list their fixed assumptions (sizes, stride, formats): read them before you reuse the file. The upstream folder `blocks/` holds the host
only. (Until v0.1.2 the example's modules were `blocks/ddt/`: [updates.md](updates.md).)

**The halt rule.** The app's stop (Freeze) reaches the core as `c64_halt_req = machine_ctl[3] | (app_stop & app_pause)`
(`blocks/host/top.v:1293`; `app_stop` is `app_s2[1] & !dbg_own`, top.v:1292). `app_pause` is a gate, not a request: `app_pause = gate_frz &&
!machine_ctl[4]` (top.v:1289) and `gate_frz` is your core's output, 1 in the example, so `app_pause` is 1 on the board all the time. Never
OR `app_pause` into the machine's halt: the machine is held from power-on (black, silent) and every bench of the machine alone is green.
The example's line is `halt = c64_halt_req | mc_halt_s[1] | machine_ctl[1] | ctrl[1]` (`layer2_example.v`). The layer2 bench
(`cores/<id>/sim/l2/l2.sh`) runs `layer2_<id>.v` with the host's values for these lines and fails when `| app_pause` is added to that line.

## A clock of the core's own

A core that makes its own clock (an MMCM or a `PLLE2_BASE` fed from one of the host's clocks) gives it a reset and a lock, and never waits on it
for ever (MultiCore #392: a `PLLE2_BASE` behind the host's `cpu_clk` with `RST` tied to 0, and an ack from its domain awaited without a time
limit, would stop the app at its first access if that PLL ever failed to lock):

- **Hold the PLL in reset while its input clock is not stable.** Feed it from `cpu_clk` where you can: `cpu_clk` (100 MHz, the host's
  `mmcm_ddr`) never changes, and its `RST` is `cpu_rst` (`rst_sync` releases it after that MMCM locked, `blocks/host/top.v:413`).
  `sys_clk` does change: a System Mode switch (`C64_VIDEOFORMAT`, `blocks/host/mode_ctl.v`) stops it at its `BUFGCE`, reprograms
  `mmcm_sys` and starts it again at another frequency, and `sys_rst` stays low through the switch on purpose (top.v:224-226, `mc_reconf`).
  A PLL fed from `sys_clk` therefore takes `RST = sys_rst | mc_halt_s[1]`: the port `mc_halt_s` is the switch's halt in `sys_clk`
  (top.v:1295-1298), high from before `sys_clk` stops until it runs at the new frequency with `mmcm_sys` and `mmcm_ref` locked again
  (mode_ctl.v, states S_HALT to S_I2C), so the PLL locks again to the new clock. Its VCO range must hold for the `sys_clk` of every System
  Mode (31.53 to 32.77 MHz). Never `RST` tied to 0: a PLL whose input clock is not stable when it starts, or changes under it, may lock
  wrong or not at all.
- **Run the domain from `LOCKED`.** Hold the logic of the new clock in reset until `LOCKED`, brought into that clock with two flops.
- **Wait with a time limit.** A request into that domain (a toggle and its ack across the clocks) gives up after a bound in the clock that waits,
  for example a counter of some thousand `cpu_clk`, and reports it (a status bit the app reads); the register window must answer every access
  (`cw_ack`) whatever the other domain does.

The example makes no clock of its own; the layer2 bench's `unisim.v` models `MMCME2_ADV` and `PLLE2_BASE` with `RST` and `LOCKED` (no lock
before 200 input clocks after `RST`; `tests/sim/pll_model.sh`), so a core's bench sees its reset and its lock.

## 60 Hz

The host's outputs start at the System Mode the app sets, PAL 50 Hz unless it sets another. A 60 Hz machine does two things (the example's
setting "Video system" shows both: [example-core.md](example-core.md)): the app calls `board->video_set_system(sys)` (1 NTSC, 2 PAL-60) and
nothing else of the host (no `io->video_format`, which moves `sys_clk`, the HDMI synthesizer's reference), and the gateware's raster on
`pix_y` gets fewer than 288 lines (263 lines of 501 dots of 4 `sys_clk`), following a register bit of the core's own that the app sets. The
library's `start` hook is the place for both calls when the machine has one system and no setting for it.

## The frame buffer the host reads

What the host does with the picture of a core that is not on the VIC scaler. Every fact is MultiCore's code (paths in MultiCore's tree,
read at the commit `blocks/` was taken from).

- **Row stride = `[video] w` x bytes per pixel.** The app writes it to the layer: `px_->w32(PX_STRIDE, d_.stride_bytes())`
  (`coreapp/src/video.cc:23`), `stride_bytes() = w * pixel_bytes()` (`coreapp/src/desc.h:229`), `pixel_bytes() = bpp == 4 ? 4 : 2`
  (`desc.h:220`), so RGB565 (`bpp` 0 or 2, `desc.h:218`) is 2 bytes a pixel. Rows are packed: no padding between the end of a row and the next
  row. Your frame writer writes row `y` at `buffer + y * w * 2`, whatever its own raster is. The writer's COLS is the descriptor's `w`
  (`example_pixw.v` derives its stride from COLS and refuses a COLS it cannot lay out).
- **Rows 16-byte aligned.** The layer takes its stride in whole 16-byte words: `r_stride <= {wv[15:4], 4'd0}` (`host/pix_layer.v:232`, "multiple of
  16", line 82), and the buffer's address likewise (`PX_FRONT`, line 79). So `w * 2` is a multiple of 16: `w` a multiple of 8. A `w` of 160 works
  (320 bytes), a `w` of 100 does not (200 bytes; the layer would read rows 8 bytes short of the writer's).
- **`nbuf` buffers at `fb_base` + n x `fb_stride`.** `desc.toml [video]` names `fb_base`, `fb_stride` (bytes) and `nbuf`; the app writes both
  values into the registers `reg_fb_base` and `reg_fb_stride` (32 bit, little endian; `video.cc:300-305`, `desc.h:213-217`) and shows buffer `n` at
  `fb_base + n * fb_stride` (`video.cc:345`). A buffer holds `w * h * 2` bytes; `fb_stride` has to be at least that. A register offset of 0 means
  "none" (the buffers are gateware parameters, nothing is written: `video.cc:300`, `303`). The example's values: buffers one MiB apart from 0x01C00000 (0x01C00000-0x01FFFFFF).
- **`latest` and `seq`, and how the app flips.** The app polls `reg_seq` (`video.cc:331`): when it equals the last value read, nothing happens. When it
  changed, the app reads `reg_latest` (`video.cc:336`): bit 7 must be set, bits 1:0 are the buffer of the newest complete frame, and the buffer number
  must be below `nbuf` (`video.cc:337`, `342`); then it makes that buffer the shown one (`front_ = fb_base + (latest & 3) * fb_stride`, `PX_BACK`,
  `video.cc:345-347`). So the core writes a frame completely, then sets `latest` and changes `seq` (the example: after the last line of the frame
  is acknowledged by the DDR2 side). A `seq` that changes before the frame is whole shows a torn picture; a `seq` that never changes shows the
  first picture for ever. At start the app reads `seq` once and takes it as the last value (`video.cc:307`).
- **DDR2 room.** The app writes the DDR2 through `ddr_write(off, ...)` at `0x01000000 + off` (`coreapp/src/hw.cc:26`, `50`; no range check there). The
  CPU's DDR2 ends at 0x04000000: the app's linker script gives `__reu_ram` 0x01000000-0x02000000, `__ram_disk` to 0x03000000, `__updater` to
  0x03C00000 and `__cart_rom` to 0x04000000 (`host-app/target/u64ii/riscv/coreapp/linker.x:277-287`). The Neo Geo app writes with `ddr_write` up to
  0x03F00000 and stages at 0x03F00000-0x03FFFFFF; above 64 MiB only the core's own gateware reaches (`cores/neogeo/app/lib/neoset.h:69-74`).
  While a large SDK core runs, nothing of the base holds 0x02000000-0x03FFFFFF: the temp RAM disk (`__ram_disk`) mounts only on `BOARD_MONOLITH`
  (`coreapp/src/tempdisk_exports.cc:24`), `__updater` has no user in the core app, `__cart_rom` is the C64 cartridge image only.
  Keep the frame buffers below 0x02000000 all the same: at start the app blanks every buffer first, but skips a buffer whose end lies past
  0x02000000 (`video.cc:8`, `289-292`), so such a buffer starts with whatever the DDR2 held. The core itself writes any address with `e_*`.
  The example's four 1 MiB buffers are 0x01C00000-0x01FFFFFF, all blanked.
- **No `[video]` (`w` = 0)** means the core draws its own picture on the VIC scaler path ([multicore/core-app-guide.md](multicore/core-app-guide.md) section 7): none of this applies.

What the layer does with the picture (size, position, scale) is the descriptor's `w`, `h`, `scale`, `x0`, `y0` (`video.cc:22-31`); the person's
choice of mode and scaling is the base's.

## The tree of a core

```
cores/<id>/
  core.toml           id, name, short, version, experimental, blocks, features, defs, rtl, icon   (layout.md)
  layer2_<id>.v       the module with exactly the 247 ports of the contract (blocks/contract/layer2_ports.txt)
  rtl/                your machine: your copies of the example's register block, frame writer, raster, picture, clock load and JTAG read (<id>_*.v)
  sim/l2/             the layer2 bench: layer2_<id>.v against the host's side of its ports (l2.sh, tb_l2.cpp)
  override/<block>/   a changed copy of one block file (layout.md, Overrides)
  app/                sdk.toml (TOML B), gateware.toml (TOML A), desc.toml (the menu record), lib/ (your code), tests/ (its host test), ue2emu.toml
  logo/               icon.rgb565
```

`tools/build_core.sh <id>` stages `blocks/` and `cores/<id>/` in MultiCore's shape (the host files as `host/`, your files beside them) and
runs Vivado; the host's top instantiates your module, renamed to `layer2`. There is no `core_sources.tcl`, no `mono/` folder and no
copy of the host under your core: the host files come from `blocks/host/` and a change of upstream's block moves your key (the
`blocks` list of `core.toml` names what you read). `tools/new_core.py` makes this tree from `cores/example/` ([fork.md](fork.md)).

## The three jobs

1. **The machine** (`layer2_<id>.v`, `rtl/`). Keep the contract's ports; `python3 tools/layer2_ports.py check <id>` checks them. What the
   host brings to a core (HDMI and the frame buffer, the overlay, audio, input, storage, DDR2, network, LEDs, flash protection) is section
   4 of [the MultiCore guide](multicore/core-guide.md). What can be copied (register block, frame writer, raster, clock load) is the
   example's own RTL, `cores/example/rtl/`: `tools/new_core.py` gives your core its own renamed copies, which are yours to change. They are
   not host files and not part of the contract; the contract is the next section's list.
2. **The app** (`app/`): the menu, settings, files and operations of your core, linked from the pinned SDK. The two guides are
   [multicore/core-app-guide.md](multicore/core-app-guide.md) and [multicore/sdk-guide.md](multicore/sdk-guide.md); the exact calls an
   app can make are the SDK's `api.md` and `include/` in `.sdk/trx64-sdk-<version>/` after `python3 tools/sdk_pin.py --fetch` (for
   example the wall clock of the board, `api->sys->wall_time`, for a cartridge's real-time clock).
3. **The delivery**: the pipeline ([pipeline.md](pipeline.md)) builds the app and packs `<id>.cor` with the bitstream entry of your
   key; a push to `main` publishes it ([releases.md](releases.md)). Files your core writes into its folder on the stick go into the `.cor`
   by `core.toml` `install_dir` (a committed folder) or `install_stage` (a script that makes them) ([layout.md](layout.md#coretoml)).

## Return to the host

The core app's menu entry "Return to host menu" writes the menu marker into the hand-over page (DDR2 keeps it) and reconfigures the
whole FPGA from flash address 0 with the ICAP's IPROG command (`WBSTAR := 0`, `CMD := IPROG`): the host bitstream is already in flash and
nothing is streamed through the ICAP. The host starts, reads the marker and shows its menu. The base app does this; the core writes no code
for it, but its bitstream must keep the host's ICAP loader (it does, as long as you keep the host's top) and must leave the flash and the
ICAP registers alone. The core must survive an IPROG at any moment. MultiCore's section 7 and
[multicore/handover-contract.md](multicore/handover-contract.md) section 7 say the same in more detail.

## Checklist for a new core

1. `python3 tools/new_core.py <id> --name "..."` ([fork.md](fork.md)); a second core: run it again.
2. Machine in `rtl/` and `layer2_<id>.v`; `layer2_ports.py check <id>` green; the layer2 bench `cores/<id>/sim/l2/l2.sh` green with its
   three controls failing (it needs `verilator`; adapt its checks when your picture is not the example's colour bars).
3. `core.toml`: only the blocks you read; `app/`: your registers (`gateware.toml`), menu (`desc.toml`), code (`lib/`) and its host test
   (`tests/`); `logo/`: your icon (lint warns while it is the example's, and while the core is the example unchanged: core.toml `template`).
4. `ci/lint.sh core:<id>` and `ci/lint.sh tree` green (they run on a Mac too: [build-local.md](build-local.md)).
5. The bitstream: `tools/build_local.sh <id> --publish`, or a Vivado of the pipeline ([pipeline.md](pipeline.md)).
6. `PROVENANCE.md` and the core's `NOTICE`: one row for every vendored part, in the same commit that adds it. No ROM, Kickstart or
   disk image goes into a core, a `.cor` or a release.
7. Board test by hand; the pre-release is the delivery.
