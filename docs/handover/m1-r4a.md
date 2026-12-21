# m1-r4a: sector buffer and WD279x face (9.1 row 8, WP-R4a RTL half). Branch `m1-r4a`

Files: `cores/msx/rtl/own/msx_secbuf.sv`, `msx_wdface.sv`, `cores/msx/sim/fdc/{tb_fdc.sv,gen.py,compare.py,run.sh}`. Lint-clean with `verilator --lint-only -Wall`
(own files); **the bench was not run** (day mode; run `sim/fdc/run.sh` at night: ~200 M clocks per model, it has never executed, expect first-run fixes in the bench itself).
Hub contract taken from `m1-mem:docs/handover/m1-mem.md` 1 (`sb_*`); state convention from `m1-state:docs/specs/msx-savestate.md` (words 0x300-0x302).

## 1. What it is

**`msx_secbuf`** (3.2): two 512-byte pages in one RAMB18 (true dual port: port A `msx_free`, port B `msx_clk`), the engine on `msx_free` (never gated: a write-back goes on while the
menu holds the machine), the mount state of 2 units, the timebase of a spinning disk in machine time (1 kHz, 32 us byte time, 200 ms rotation, 4 ms index window), the DISK registers
(100-13F) and the link to the app. **The app link is the base's `[sector_media]`** (weighed, 9.2): one request at a time in a mailbox, a staging sector in DDR2, the base does
mount, eject, write-back, idle sync, "Saving media", persist; our own service would duplicate all of it. Cost: the base cannot tell the core a file is read only (see 5).
Reads are read ahead (LBA+1 into the other page while the face streams this one); writes are written into a page and queued (commit), flushed in order in the background, a later read of that LBA
hits the page.

**`msx_wdface`**: replaces `dev_WD2793` + `wd279x*` + modulator/demodulator + `fdd` (+ `track_buffer`, `transmit`, `receive`, `motor`, `track`, `clockEnabler`). Register styles 0-6 and the four command
machines are the vendored ones, read instruction by instruction; the drive (motor, head, settle, READY/TRACK0/WPROT/INDEX, disk change) is `fdd`'s expressions; the medium is the virtual
track (`transmit`'s field machine without the modulator): ID complete, data mark, one byte at the 32 us byte time. Every command: types I-IV incl. Read Address, Read/Write Track
(parsed as `receive.sv` does), Force Interrupt, both drives. 9.1 first-cut: command timing +- a few byte times; restore of a command in flight (below).

## 2. Ports (all `msx_clk` unless named)

`msx_secbuf #(sysCLK = MSX::CLK_CORE_HZ)`: `clk` msx_clk, `clk_free` msx_free, `rst_free` (engine reset: `!locked`); timebase `t_ms t_byte t_rot0 t_idxw` (out, to the face);
`fdd_en[1:0]` (in: `msx_config.fdd[1:0]`, what `blockDevMux` gated), `d_present d_ds d_spt8 d_ro d_gen` (out, `[1:0]`); the face port `f_req f_op[1:0] f_drv f_lba[11:0]` (in) `f_ack` (out) `f_ra[8:0]`
`f_rq[7:0]` `f_we f_wa[8:0] f_wd[7:0]`; register window `cpu_clk dk_we dk_re fw_addr[5:0] fw_wdata[7:0]` (in) `dk_rdata[7:0]` (out, registered at `dk_re|dk_we`); hub `ui_clk ui_rst` and
`sb_req sb_we sb_line[22:0] sb_wdata[127:0] sb_mask[15:0]` (out) `sb_done sb_rdata[127:0]` (in).
`msx_wdface`: `clk reset mreq req rd wr addr[15:0] din[7:0]` (= `cpu_bus`), `cs param[7:0]` (= `io_device[DEV_WD2793][0].enable && device_ref match`, `.param`), `data data_oe_rq`,
`busy` (= `fdc_busy`), `motor_on` (= `leds.fdd`), the timebase/drive inputs and the face port of the secbuf (`sp_*` = `f_*`), `SaveStateBus_*`.
**Face-port protocol for R4b** (levels, 4-phase): hold `f_req` with `f_op` (0 RD, 1 WR, 2 CM), `f_drv`, `f_lba` until `f_ack`; drop; start the next only after `f_ack` has fallen. RD: the sector (drive, LBA
`(cyl*sides+side)*spt+sec-1`) is in the page, read `f_ra` -> `f_rq` (1 clk). WR: a page for a sector the face overwrites whole; write `f_we/f_wa/f_wd`; CM: it is the sector (dirty, queued). Dropping `f_req`
cancels. `d_gen` toggles at every mount event (the face's disk-change latch). R4b shares the timebase and the port; the two faces are muxed by `tc_enable` (face port inputs, `dk` stays one).

## 3. Registers (DISK 100-13F = `dk` bus; offsets from 0x100)

00-07 / 08-0F per unit: +0 b0 present (the base writes it last; each write is a mount event), +1 b0 read only (msxdisk writes it, see 5), +4..7 size in SECTORS (little endian). 10 FEATURES = 01 (sectors).
14 MBOX (b0 pending, b1 write, b2 unit, b7:4 tag), 18-1B LBA, 1C DONE (W; tag compared). 20 STATUS (b0 dirty/write-back running: the app waits for 0 before ejecting; b1 hub error sticky, W1C; b2 busy).
24-27 FETCHES, 28-2B FLUSHES (32 bit; read from `msx_free` flops, **not** a cpu_clk copy, a torn value is possible: statistics first-cut), 30-33 STAGE_OFF = 0x00B10000.
`SectorMediaSpec` for `desc.toml [sector_media]`: `prefix "DSK"`, `nunits 2`, `mount_reg 0x100`, `mount_step 8`, `feat_reg 0x110`, `feat_sectors 1`, `mbox_status 0x114`, `mbox_lba 0x118`, `mbox_done 0x11C`,
`stage_off 0x00B10000` (window offset: 0x01B10000 - 0x01000000), `idle_sync_ms 1000`, `done_tag_mask 0xF0`. (Absolute offsets are the base's register space: 0x101A0000 + them.)
`gateware.toml`: one block `disk` 0x100-0x13F replaces `disk.data`; fields as above.
Differences from integrator-plan §0: the bus is `dk_we dk_re fw_addr[5:0]` (low six bits of `fw_addr`), `dk_rdata` also registered on a write (harmless); no ack. The statistics read is the exception above.

## 4. msxdisk (app half; built by the media work, 2026-12-21)

Built as media-plan package M3 + M5 (`docs/handover/media-plan.md` 3.1, `docs/handover/media-integration.md`), not as first sketched here. The units are the base's
sector server: `desc.toml` `[sector_media]` (prefix "DSK", the offsets above) plus one `[[media]]` per drive with `eject_op = "msx.disk_eject"` (the record keys of SDK
`descrec.py`; there is no `media_slot` key). `lib/msx.cc` mounts through the op `sectors.mount` (size checked first by `msxdisk::geometry`), writes unit +1 b0 = file read
only OR the drive's "Write protect" setting before the mount and follows `media_source("DSK0/1")` for mounts the base makes by itself; eject and `media_flush` wait for
DISK STATUS b0 = 0 (`msxdisk::drain`, serving `media.poll`); the library poll `msx.poll` runs the base's `media.poll`, which serves the mailbox. A disk in a drive the
loaded machine lacks (`msx_config.fdd`) is mounted and the answer says so. `lib/msxdisk.cc` and `app/tools/mkdsk.py` write the blank 720 / 360 KB images (FAT12, BPB
byte-equal to real MSX disks, RET at 0x1E); `mkdsk.py add` / `ls` put files in and list them. 640 / 320 KB are mounted, not created.

## 5. Open points (Alex)

1. **FM** is not built (N4 already ties the vendored density to MFM; no in-scope machine sets `param[5]`): confirm N4 stands for the face; FM would be the constant table of the generator + the shorter write gap.
2. ~~Read-only images~~: answered by the media work: `lib/msx.cc` opens the file, asks the file service's `writable()` and writes unit +1 before `sectors.mount` (and on every change the base makes by itself), so the face reports WPROT.
3. **State restore** of a command in flight is not covered (the four machines are held in idle under `act`; flags, registers, head, spin-up and run-on of both drives are words 0x300-0x302), rotation phase not covered.
4. A literal CRC in a Write Track stream (no F7) is not checked; a Write Track data field with no preceding ID is dropped (needs the page before the mark).
5. Hub: m1-mem.md says lines `0x01B100..0x01B1FF` for 64 KiB; 0x01B10000 >> 4 is `0x1B1000`, 4,096 lines to `0x1B1FFF`; I use 0x1B1000 + line (0..31).
6. If `msx_clk` stops with a request in flight nothing is lost; the engine runs on `msx_free` (so the machine-side status words cross as plain levels of one clock object).

## 6. Hand-over to the integrator

**core.toml `rtl`** (both lists; after `rtl/msx_ram.sv` and `rtl/patched/fdc_package.sv`): `rtl/own/msx_secbuf.sv`, `rtl/own/msx_wdface.sv`. Out of both lists: `rtl/patched/fdc.sv` (dev_FDC's WD half; see hunk),
`vendor/.../devices/wd2793.sv`, `FDC/WD279x/*`, `FDC/modem/*` (unless `msx2`'s TC chain still needs them until R4b), `rtl/patched/{wd279x_demodulator,wd279x_modulator,transmit,receive}.sv`, `FDD/*`,
`blockDevMux.sv`. `rtl/patched/fdc_package.sv` stays (CRC; `msx_secbuf` imports `FDC_PKG`). NOTICE "replaced by" lines: wd2793.sv, wd279x*.sv, fdd.sv and its parts, blockDevMux (disk side) -> `rtl/own/msx_wdface.sv` /
`msx_secbuf.sv`; PROVENANCE: `msx_wdface.sv` derived from `wd2793.sv`, `wd279x*.sv`, `fdd.sv`, `transmit.sv`, `receive.sv` (GPL-3.0-or-later, Molekula); `msx_secbuf.sv` written for this core (shape of MultiCore cpc_fdc.v, not its code).
**layer2_msx.v**: `msx_secbuf sb (.clk(msx_clk), .clk_free(msx_free), .rst_free(!locked_f), ..., .cpu_clk, .dk_we, .dk_re, .fw_addr(fw_addr[5:0]), .fw_wdata, .dk_rdata, .ui_clk, .ui_rst, .sb_*(msx_ddr's sb_*))`; the face-side
ports go into `msx_top` (new ports: `t_*`, `d_*`, `sp_*` as a bundle; `fdd_en` from `msx_config.fdd[1:0]`) and on into `dev_FDC`.
**dev_FDC hunk** (copy of `msx/devices/fdc.sv`, replacing the patched `fdc.sv`): in `FDC_INSTANCES` the `begin : wd ... end` block (dev_WD2793 + `wd_bus`) becomes
`msx_wdface wd (.clk(cpu_bus.clk), .reset(cpu_bus.reset), .mreq(cpu_bus.mreq), .req(cpu_bus.req), .rd(cpu_bus.rd), .wr(cpu_bus.wr), .addr(cpu_bus.addr), .din(cpu_bus.data), .cs(cs_dev), .param(io_device[DEV_WD2793][i].param), .data(wd_data), .data_oe_rq(wd_oe_rq), .busy(wd_busy), .motor_on(wd_motor), <timebase/drive/sp_*>, <SaveStateBus_*>)`;
`fdd_if_mux`, `wd_bus`, `FDD_bus[]` out of dev_FDC and `devices.sv` (port `FDD_bus`), `msx_system.sv` (`FDD_if FDD_bus[]`, the whole `g_fdd` generate with `fdd`, `block_device_FDD`, `fdd_motor` -> `wd_motor`, `fdc_busy` -> `wd_busy` gated by enable),
`msx_top.sv` (`block_device_FDD`, the FDD slots of `blockDevMux`; with R2's NV out the whole `blockDevMux` and `hps_sd_*`, `hps_img_*` go). `sp_*` of the WD face and of R4b's face are muxed by `tc_enable` in dev_FDC.
**XDC** (all in `msx.xdc`): `msx_secbuf`: `cpu_clk` -> `msx_free`/`msx_clk` synchronisers (`rq_s_c`/`dn_s_f`, `dirty_s_c`, `busy_s_c`, `herr_s_c`, `herrc_s_f`, `gen_s_*`, `ok_s_m ds_s_m s8_s_m ro_s_m`, `ds_s_f s8_s_f`: `set_false_path -to` their first flop);
quasi-static payloads `set_max_delay -datapath_only 10 -from mb_wr_f/mb_unit_f/mb_lba_f/mb_tag_f/n_fetch_f/n_flush_f -to dk_rdata` and `-from m_size/m_present... -to g_*`; `msx_free` <-> `ui_clk`: `set_max_delay -datapath_only 13 -from x_we/x_line/x_wdata -to`
the `ui_clk` capture regs, `-from xd_rdata/xd_err -to` the engine's capture, toggles (`x_tgl`, `xd_tgl`) `set_false_path -to xr_s[0]`/`xd_s_f[0]`. `msx_free` and `msx_clk` are one timed clock object: the page RAM's two ports and the face port are not crossings.
**Block RAM**: one RAMB18 (`mem`, 1 KiB). `MSX1`: the savestate `SaveStateBus_*` ports of the face are tied by the state bus (words 0x300-0x302).
