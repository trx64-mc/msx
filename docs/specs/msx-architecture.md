# MSX core: architecture and work breakdown (`cores/msx/`)

**Status:** PROPOSED by the Architect, 2026-12-17, revised the same day after the review `docs/specs/msx-architecture-review.md`
(dispositions in section 10). Input to `docs/specs/msx.md` (D1-D4, Q1-Q6). Revised 2026-12-18 with the first measurement: fit in 6.1 and 6.5,
decision order in 8, packages in 9; again the same day with the measured lever run (`bit-msx-a52f6a4a052852f6`): 6.1, 6.5.1-6.5.4, 7, 8, 9;
and after the fit review `docs/reviews/fit-review.md` (dispositions in section 10): N1 in a fixed form, both routing lines, the rewrites'
ranges, option G, the two-step path. **Re-planned 2026-12-18 for option B** (decision 3, Alex): 0, 3.2-3.5, 4.1-4.5 (notes), 6.1, 6.4,
6.5.4, 7, 8, 9 (new: packages, order, two bitstreams), 12. Revised the same day after the review `docs/reviews/plan-b-review.md`
(dispositions in section 10): the register map and the loader's contract (9.5), 2.1, 3.2-3.5, 4.5, 7, 8 (one question due now), 9;
and after its fix check (F1-F6: section 10): the status word's handshake, RAWKEY and the USB keyboard by `[rawkeys]`, STATUS b3, worktrees
and the shared files (9.3), section 12 with the searches behind each request. **Re-planned 2026-12-18 for whole design first** (Alex;
fpga-gateware skill §1a): 0, 3.4, 3.6, 6.1, 7, 8, 9 (9.1 milestone 1 and the turns, 9.3 who writes what).
**Evidence:** file:line of code read. Upstream paths are MSX_MiSTer `0aac8a51d36db9fb8ea3cf8cafa68131946982bb` (`rtl/...`, `tools/...`,
`MSX.sv` at its root), host paths this fork's (`blocks/host/...`, `tools/...`, `ci/...`), SDK paths the pinned 0.6.6 (`sdk.pin`, `source_commit`
`5e6bd9df`; `.sdk/trx64-sdk-0.6.6/...`). The sections cited from 0.6.5 (4.14.8, 4.15.7, 4.15.11, 4.15.15) read the same in 0.6.6. The pin is 0.7.0 since 2026-12-21 (`trx64-mc/sdk-foundation`; the SDK paths cited here were read in 0.6.6).
The step-1 Vivado entry `bit-msx-47b268e228b57685` (`reports.tar.gz`) was read for the measured baseline. Comments are not evidence;
section 11 lists those found wrong.

## 0. The six choices that shape everything

1. **The boundary is `msx_system`** (`rtl/msx_system.sv:21`), held by a SystemVerilog shell `rtl/msx_top.sv` under `layer2_msx.v`.
   Upstream files are vendored unchanged; what we change are patched copies with a `.diff` each (1.3; each carries its modification
   notice, 1.4), the trim is our copy of `package.sv` plus stub modules, and four upstream parts are replaced by our own files in
   `rtl/own/` (6.5.3: loader, NV side, keyboard, disk chain); their vendored originals stay in the tree, no longer compiled.
2. **One clock, 21.477273 MHz exact, from the free fifth MMCM**, and the machine on a **BUFGCE-gated copy** of it. A cache miss stops the
   whole machine; it never sees a latency (3.3). One override opens the gate while the menu freezes: the reset and load holds (CTRL b0,
   b2; the save window of 4.5 goes with R2, which may take a device-RAM window instead, 3.3).
3. **VRAM in block RAM, all other system memory in DDR2** (`BRAM_WIDTH = 0`) at `0x02000000`, inside the app's window (3.2), behind a
   16 KiB 2-way write-through cache on `c_*` with write-combining. `ddram.sv` stays unchanged on the machine clock behind an Avalon
   adapter, for the tape only (3.5).
4. **The app does what MiSTer's ARM side and four upstream modules did** (option B, 6.5.3): from the packs it already writes byte for
   byte it computes the loader's tables and writes them and the ROM bytes (R1); it loads and saves SRAM, flash images and device RAMs
   itself (R2); it translates keys into the MSX matrix (R3); it serves `.DSK` sectors behind our WD279x and TC8566AF register faces (R4).
   No Main_MiSTer protocol, no save window, and download emulation only for the cassette (index 5, 3.5).
5. **Two bitstreams, decided 2026-12-18 (option B, section 8):** MSX1 (131 machines, core `msx`) and MSX2/2+ (121, core `msx2`: both
   FDCs, one OPLL), two core ids of this fork (9.4). Nothing fits as upstream wrote it (6.5.1); with the no-loss levers, R1-R4 and N6,
   MSX2/2+ lies at -0.7k [-1.6k..+0.3k] LUT against the 87 % line at the middle of the range, MSX1 at -4.1k (6.1).
6. **Whole design first (Alex, 2026-12-18):** milestone 1 is the first full build of both bitstreams with every block of B in it, pushed
   early; each Vivado turn then fixes every cause its reports name in one push. One integrator owns the top and the shared files, the
   whole machine is simulated beside the builds, and reviews look at each turn, not at each block (9.1, 9.3).

---

## 1. P1: source and provenance

### 1.1 Two trees: RTL inside the bitstream key, everything else outside

The key covers all of `cores/msx/` except `app/**`, `sim/**`, `logo/**`, `core.toml` (`ci/keys.py:38-41`). So:

- **`cores/msx/vendor/msx_mister/`** (in the key): only the RTL that is compiled, at its upstream relative path.
- **`cores/msx/app/data/msx_mister/`** (outside): machine XMLs, `createComp.py`, `createDev.py`, `tools.py`, `*.json`, `Extension/CART_FW_{EN,JP}.xml`,
  `tools/CreateCRC/{vampier.db,createDB.py,romtypes.json,mappersOverride.txt}`, the 19 C-BIOS 0.34 ROMs, the upstream `LICENSE`.
- **`cores/msx/app/data/`**: `NOTICE`, `ESE-NOTICE`, `CBIOS-LICENSE` (C-BIOS's BSD-2 text from the C-BIOS project, not in MSX_MiSTer),
  `MANIFEST.sha256` (sha256 + size of every vendored file of both trees, the commit on line 1). Our tools: `cores/msx/app/tools/`.
- A DB refresh, an XML fix or a notice edit then moves no bitstream key.

| Group (`vendor/msx_mister/rtl/...`) | Files | Licence (headers read) |
|---|---|---|
| Machine | `msx_system.sv` (vendored pristine, compiled as patched copy, 1.3), `msx.sv`, `msx_cpu.sv`, `system_memory.sv`, `memory_upload.sv`, `msx_config.sv`, `nvram.sv`, `nvram_hps.sv`, `blockDevMux.sv`, `cfg_report.sv` (inside `ifdef MSX_CFG_REPORT`, `msx_system.sv:302`, not built), `clock.sv`, `lib/crc32.sv`, `lib/reset_sync.sv`, `package.sv` (pristine; compiled as our copy) | Molekula GPL-3.0-or-later; `crc32.sv` no header |
| Slots, mappers | `msx/msx_slots.sv`, `msx/msx_slots/{subslot,mappers}.sv`, `msx/msx_slots/mappers/*.sv` except the stubbed (1.3) | GPL-3.0-or-later; `megaram.sv` ESE |
| Devices | `msx/devices.sv`, `msx/sound_mix.sv`, `msx/devices/*.sv` except the stubbed | GPL-3.0-or-later |
| CPU | `peripheral/CPU/tv80.sv`, `tv80a.sv`, `tv80_alu.sv`, `tv80_mcode.sv`, `tv80_reg.sv` (the core is `TV80a`, `msx_cpu.sv:274`); **not** `tv80n.sv` | **Daniel Wallner's T80 licence** (BSD-style; "Redistributions in synthesized form must reproduce the above copyright notice", `tv80a.sv` header) |
| VDP | `peripheral/VIDEO/VDP/*.sv`, `peripheral/VIDEO/VDP18/*.sv` | VDP: ESE (14 files); `vdp_ram.sv` no header; `vdp_access_slots.sv` no header, "after openMSX" (`:1-4`): licence asked of upstream (1.4); VDP18 BSD-style (Arnim Laeuger) |
| Sound | `peripheral/SOUND/scc_wave.sv`, `.../jt49/hdl/**` + `LICENSE`, `.../ikaopll/src/**` (without `IKAOPLL_tb.sv`) + `LICENSE` | `scc_wave.sv` ESE; jt49 GPL-3.0; IKAOPLL BSD-2 (its `LICENSE`, modules without header) |
| Disk | `peripheral/FDC/package.sv`, `.../FDC/WD279x/*.sv`, `.../FDC/TC8566AF/*.sv`, `.../FDC/modem/*.sv`, `.../FDD/*.sv` | WD279x, FDD GPL-3.0-or-later; TC8566AF, modem **GPL-3.0-only** |
| Peripheral | `peripheral/{jt8255.v,keyboard.sv,ps2mouse.sv,rtc.sv,tape.sv,flash.sv,ddram.sv}`, `peripheral/UART/uart_rx.sv`, `peripheral/{kbd.mif,kbd_pc.mif}` | `jt8255.v` **MIT**; `tape.sv` **GPL-2.0-or-later**; `rtc.sv` ESE; `ddram.sv` GPL-3.0-or-later (Sorgelig); `uart_rx.sv` GPL-3.0-or-later; `ps2mouse.sv` no header, "after MSX-old_MiSTer ps2mouse.v" (`:1-2`): that file's licence is read in WP1; others GPL-3.0 |

`uart_rx` is vendored because `msx_system.sv:247` instantiates it; its input is tied idle.

### 1.2 Left out (never copied)

- MiSTer framework: `sys/`, `MSX.sv`, `MSX.qsf/qpf/sdc/srf`, `rtl/pll*`, `rtl/peripheral/sdram.sv`, `rtl/peripheral/bram.vhd` (Altera
  `altsyncram`), `rtl/led_overlay*`, `rtl/midi_port.sv`, `rtl/spi_divmmc.sv`, every `*.qip`.
- Out of scope (Q2): `peripheral/SOUND/{jt51,opl4}/**`, `msx/devices/{opm,ym2148,msx_midi,ocm,s1990,turbor_pcm,turbor_pause,systimer}.sv`,
  `peripheral/UART/` except `uart_rx.sv`, `msx_slots/mappers/{mfrsd,yamanooto,ocm_ipl,turbor_fdc,dram,eseRam}.sv`. `eseRam.sv` is the OCM's
  MegaSD (`mappers.sv:308-316`, enabled only by `ocm_megaSD_enable`); `ocm.sv` (ESE) is not in the tree.
- `tv80n.sv` (not instantiated; it names a `tv80_core` that does not exist), every test bench (`rtl/**/tb/`), every ROM-like file except
  the C-BIOS set (`tools/*/*.rom`, `ROM/ocm/`, `CreateKeyMap/*.bin`, `releases/*.rbf`). S1 refuses `*.rom|bin|dsk|cas|mx1|mx2|rbf`
  outside the C-BIOS list.

### 1.3 Changed copies, stubs, generated files

- **14 changed copies**, each with its `.diff`, each with a first line "Modified 2026-12-18 for TRX64U-MC-MSX (GPL-3.0 section 5(a)): ...; see <name>.diff" (the diff carries it;
  `make_notice.py` writes the list of NOTICE from these lines). The two `tv80` copies are under Wallner's licence, not the GPL: their line is a plain modification notice without
  "GPL-3.0 section 5(a)" (WP2 fix check F2; `rtl/patched/tv80.sv` and `tv80_mcode.sv` still carry the GPL wording and are corrected with their diffs). The reasons are four: our parameters, three Vivado refusals, the shell's ports, a one-line fix.
  - `cores/msx/rtl/msx_package.sv`: `package.sv` with the parameters of 2.2, and the enum types in `package MSX_TYPES` (a package must not name `$unit`: Synth 8-10854).
    `N_OPLL` and `N_TC8566AF` follow `MSX_V_OPLL1` / `MSX_V_NO_TC` for the measurement variants (6.2). Both declare `package MSX`; only ours is in `rtl`.
  - `rtl/patched/fdc_package.sv` and its five users `receive.sv`, `transmit.sv`, `tc8566af.sv`, `wd279x_demodulator.sv`, `wd279x_modulator.sv`: `package FDC` becomes
    `FDC_PKG` (Xilinx has the primitive `FDC`: Synth 8-11475).
  - `rtl/patched/dev_latch_port.sv`, `dev_msx2_ram.sv`, `memory_upload.sv`, `tv80.sv`, `tv80_mcode.sv`: a bare `output` driven in an `always` block is declared `output logic`
    (Vivado refuses it; semantics unchanged). `memory_upload.sv` also: `mem_limit` counts no byte of block RAM when `BRAM_WIDTH` is 0 (`(1 << 0)` was 1 byte, so a byte at exactly 32 MiB passed `no_room`).
- `cores/msx/rtl/patched/msx_system.sv` (+ `.diff`), three changes:
  1. `:558` `.block_device(block_device_FDD[2*fi:2*fi+1])` becomes `.block_device(block_device_FDD)` (the slice of an interface array is
     the construct Vivado is most likely to refuse; with one FDC it is the whole array, `:44`). Guard: a generate-if that instantiates
     the missing module `msx_requires_n_fdc_1` when `N_FDC != 1`, which both Verilator and Vivado refuse (no reliance on `$error`).
  2. Three outputs: `nv_busy = nv_hold || nv_pause` (`:132`, `:449-450`), `upload_busy` (`:146`) and `nv_dirty` (from the patched
     `nvram.sv` below): the save window (4.5) and the load sequence (4.2) need them, and nothing else outside shows them.
  3. Only if a variant without the V99 is chosen (section 6): a VRAM parameter that builds `vram_lo` with 14 address bits and no `vram_hi`
     (`:385-400`; the TMS writes `we_lo` and reads `q_lo` only, `tms.sv:54-55,79`): 4 RAMB36.
- `cores/msx/rtl/patched/nvram.sv` (+ `.diff`): one output `nv_dirty = |flush` (`nvram.sv:221`, dirty owners that can be saved), so the app
  knows "something to save" without opening the gate (4.5).
- `cores/msx/rtl/stub/*.sv`: same module name and ports, idle outputs: `dev_YM2148`, `dev_msx_midi`, `dev_ocm`, `dev_s1990`,
  `dev_turbor_pcm`, `dev_turbor_pause`, `dev_systimer`, `dev_opm`, `dev_opl4` (`devices.sv:136,150,164,178,248,414,422,429,494`),
  `mapper_mfrsd`, `mapper_yamanooto`, `mapper_ocm_ipl`, `mapper_turbor_fdc`, `mapper_dram`, `mapper_eseRam` (`mappers.sv:111,173,276,294,308,329`).
- `cores/msx/rtl/msx_ram.sv`: `spram`, `dpram` with `bram.vhd`'s names and generics, inferred, one write port each (`dpram` as two processes: the one-process form is
  dissolved to registers by Vivado). `dpram_dif` is not built: no vendored file instantiates it. `cores/msx/app/tools/mif2mem.py` makes `rtl/gen/kbd.mem`, `kbd_pc.mem`; committed, regenerated and compared by S1.
- `cores/msx/rtl/stub/msx1/*.sv` (V99, RTC, S1985, Matsushita, Kanji12, rensha, mapper RAM) and `rtl/stub/msx2/dev_tms.sv`: the idle versions of the devices outside a bitstream's set (9.4), in the `rtl` list of the bitstream that needs them (WP-M1; they were `measure/stub/*.sv` for the OOC variants). `cores/msx/measure/`: `variants.tcl` (`msx2`, the MSX2/2+ list, and the lever variants) and `lever/`; `build.tcl` runs the variants only with `msx_measure` 1.
- The vendored tree itself never changes. (P14 would have added patched copies the same way; savestates are out, Q-P14.)

### 1.4 NOTICE, PROVENANCE, LICENSING

- `NOTICE`: upstream, commit, the groups of 1.1 with each licence, what was left out, every patched copy with its diff, the header-less
  files and how each is read. **Reproduced in full** (their binary clauses): the ESE terms (`ESE-NOTICE`, the Japanese text and the
  reference translation, `vdp.sv:5-56`), Wallner's T80 notice, IKAOPLL's BSD-2, Laeuger's VDP18 notice, jt8255's MIT, C-BIOS's BSD-2.
  These files go into the core folder through `.cor` record 8 and are linked from the release text.
- Each changed copy (1.3) starts with a dated modification notice (GPL-3.0 section 5(a)); the `.diff` carries it, so the check of 1.5 keeps the notice true. `NOTICE` lists the copies, generated from those lines (`make_notice.py --check` is in S1.5).
- Root `PROVENANCE.md`: one row per group; vampier.db: no data licence found, the source dump is not in the repository because it holds
  personal data (`tools/CreateCRC/README.md:139-140`), removed if the author objects (D4).
- Root `LICENSING.md`: licence per group (TC8566AF and modem are GPL-3.0-only); ESE parts no sale and no commercial use without
  written permission; BSD/MIT parts keep their notices; `tape.sv` is GPL-2.0-or-later. The ESE terms against GPL-3.0 §10/§12 in one
  bitstream: **decided 2026-12-18 (Alex, option a)**: distributed as MiSTer does, free and non-commercial, with the conflict stated
  openly in `NOTICE` (as MultiCore does with its CERN-licensed parts; section 8).
- **Open, before the release text is final:** `vdp_access_slots.sv` (no header; Molekula's file, slot tables generated from openMSX's measured cycle
  lists, logic his own; openMSX is GPL-2.0-only) is asked of MSX_MiSTer upstream; until answered it is read as GPL-3.0-or-later. Asking is an outward step: the orchestrator does it with Alex's OK.

### 1.5 S1

`ci/lint.sh core:msx` runs the app's host tests on GitHub too; `ci/` is upstream's. So S1 is `cores/msx/app/tests/test_vendor.cc`: the
manifest over both trees, no unlisted file in `vendor/` or `app/data/msx_mister/`, the ROM-name rule, the `.mem` regeneration, every
`.diff` applied to the vendored file equals our copy (compared by applying, not by diff text: the test applies the unified diff itself, fuzz 0 and offset 0, no `patch` needed;
every copy has a diff and every diff its copy). Controls: a copy with one byte flipped, a diff with one line changed, a copy without its diff, a diff without its copy, a diff naming no vendored
file, a hunk at another line: each fails. `sim/lint.sh` step 1 is the same check with `patch -F0`, run locally.

---

## 2. P2/P3: the machine, its trim, clocks, fit

### 2.1 What replaces MiSTer around `msx_system`

`msx_system`'s ports are interfaces, interface arrays and package structs (`msx_system.sv:22,44-45,64-67`); `tools/build_core.tcl:82`
reads a `.v` without `-sv` and `:84` reads `layer2` as plain Verilog. So `rtl/msx_top.sv` (SV) holds the interface instances, the patched
`msx_system`, `blockDevMux`, `clock.sv`, `ddram.sv`, and exposes flat ports; `layer2_msx.v` (Verilog) instantiates `msx_top` and our `.v` blocks.
The `rtl` list of `core.toml` names packages first (`FDC/package.sv`, `msx_package.sv`, `vdp_package.sv`, `vdp18` packages), each file
is read separately in list order (`build_core.tcl:81-83`).

| `msx_system` port (`msx_system.sv:22-80`) | MiSTer source | Ours |
|---|---|---|
| `clock_bus` | `pll` + `clock.sv` | `clock.sv` vendored unchanged on the gated clock (its power-up phases `:25-26` stay as upstream's benches see them); `clk_mem` = the same clock (`flash.sv:27` never uses it) |
| `rst_core_async`, `status[0]` | `RESET`, OSD | MMCM lock; CTRL b0 reset hold (the app's `init`) drives `status[0]`. **Under B** CTRL b2 (load hold) drives `upload_reset` in R1's place (9.5) |
| `status[127:0]`, `osd_status`, `status_menumask`, `info_req`/`info` | hps_io OSD | **Under B:** STATUS_WORD, 16 bytes the app writes and commits (9.5); `status[0]` from CTRL b0, `status[27]` held 0 (upstream's "Pause when OSD open", `msx_config.sv:103-104` -> `devices.sv:441`; our halt replaces it); `osd_status` and `status[38]` held 0 until R2 (they start `nvram`'s saves, `msx_system.sv:458-459`); `info`, `info_req` and the menumask are not built (the app computes errors and configuration, R1). Who sets each option of the word: 9.5 "Upstream's options" |
| `ps2_key`, `ps2_mouse`, `joy[2]` | hps_io | **Under B:** `ps2_key` from the KEY register (R3's events, 9.5); `ps2_mouse` and `joy` from `rtl/msx_input.v` (P11) |
| `ioctl_download/index/addr`, `sdram_sz` | hps_io | **Under B:** index 5 (the cassette) only, from the TAPE registers (3.5); `sdram_sz` = 32 MiB, value 1, read only by `memory_upload` (`memory_upload.sv:164-167`; the patch makes the limit exactly 32 MiB, `memory_upload.sv.diff`), so only the benches' `MSX_UPSTREAM_LOADER` build sees it (9.5) |
| `rtc[64:0]` | hps_io RTC | registers from `wall_time` (P12) |
| `hps_ext_*` (`:481-496` to `nvram_hps`) | Main_MiSTer `support/msx` on EXT_BUS | **EXT port** in `msx_regs`: 16-bit `io_din`, strobe, enable, `io_dout`/`dout_en` readback, machine side on `msx_clk`, CDC by toggles; the app plays the protocol (4.5). **Under B not built:** R2 removes `nvram_hps`, the port is tied idle |
| `block_device_FDD[2]`, `block_device_NV[3]`, `img_*` | hps_io SD sector protocol | `blockDevMux.sv` vendored; its hps side to `rtl/msx_hps.v`, a sector service through a DDR2 sector buffer (4.5, P7). **Under B not built:** R2 and R4 take both sides; the FDD side becomes R4's sector buffer (WP-R4a) |
| `video_bus` | video mixer | `rtl/msx_fbw.v`, RGB565 on `e_*`; publishes no frame while halted |
| `audio_L/R` | audio out | `rtl/msx_audio.v`; silent while halted |
| `memory_bus_sdram_ch1..3`, `wave_bus_sdram_ch4`, `cpu_*` hints | `sdram.sv` | `rtl/msx_mem.v` + `rtl/msx_ddr.v` (3.4); ch4 idle |
| `ddram` byte port | `ddram.sv` on the core clock (`MSX.sv:602`) | `ddram.sv` unchanged on `msx_clk` + `rtl/msx_avl.sv` (3.5) |
| `uart_*`, `tape_adc`, `ext_SD_card_bus`, `led*`, `pause` (output) | MIDI, ADC, SD | idle; `led_kana`, `led_caps` into STATUS b5, b6 (9.5); `led_fdd`, `led_pause`, `led_turbo`, `led_r800` and `pause` unconnected (our halt is the pause; no R800) |

### 2.2 The trimmed device set

`msx_package.sv` (our copy of `package.sv:615-637`), the full-scope set that P3 measures first:

| Parameter | Upstream | Ours | Why |
|---|---|---|---|
| `BRAM_WIDTH` | 18 | **0** | 3.1 (`system_memory.sv:42-43`: `in_bram` false, `:214` no BRAM) |
| `N_OPLL` | 2 | 2 | machine MSX-MUSIC (15 MSX2+) + FM-PAC; 1 is a lever (6) |
| `N_OPM`, `N_OPL4` | 1, 1 | 0, 0 | Q2 |
| `N_SCC` | 2 | 2 | SCC cartridges in both slots; 1 is a lever |
| `N_PSG`, `N_MEM_MAPPER` | 2, 2 | 1, 1 | second copies only for Yamanooto / MFRSD (`CART_FW_EN.xml:94,287`) |
| `N_DAC`, `N_LATCH_PORT`, `N_RESET_STATUS`, `N_FDC`, `N_TC8566AF` | 2, 3, 1, 1, 1 | same | |

`dev_ciel_turbo` stays (shares `matsushita.sv`); the pack never enables CIEL_TURBO, OPM or YM2148 (4.1). R800 logic in `tv80a`/`msx_cpu`
stays until a lever removes it (6).

**Census of the 252 in-scope definitions** (`python3 -I` over the XMLs; the reviewer's count agrees): MSX1 131 (TMS99xx, PSG, PPI, WD2793 7,
KANJI 3, LATCH_PORT 2); MSX2 102 (V9938, RTC 90, MEM_MAPPER 65, WD2793 59, S1985 35, KANJI 22, RENSHA 3, MATSUSHITA 2, KANJI12 2, TC8566AF 2);
MSX2+ 19 (V9958, OPLL 15, RESET_STATUS 17, WD2793 7, TC8566AF 6, MATSUSHITA 6, RENSHA 7, KANJI 9, S1985 2, CIEL_TURBO 1). No MSX2 has OPLL.
TC8566AF: FS-A1F, FS-A1FM, FS-A1FX, FS-A1WX, FS-A1WSX, PHC-70FD, PHC-70FD2, AX370. Every CPU Z80, `cpu_frequency` 0.

### 2.3 Clocks

| Clock | Source | Frequency | Holds |
|---|---|---|---|
| `msx_free` | fifth MMCM (host: `top.v:180,208,234`, `hdmi_out.v:107`; step-1 `utilization.rpt:167` MMCME2_ADV 4/5) from `cpu_clk`, DIVCLK 5, MULT_F 47.25, CLKOUT0_DIVIDE_F 44 (PFD 20, VCO 945 MHz), BUFG | 21.477273 MHz (0 ppm to 6 x 315/88) | cache lookup, miss handling, the gate logic, save window FSM |
| `msx_clk` | BUFGCE of the same output, CE = `run` (3.3) | same, gated | all of `msx_top`, the capture sides of writer/audio/input/sector service/EXT port, `ddram.sv` + the adapter's machine side |
| `ui_clk` | host, 75 MHz (`ddr2_lean.v:75-77`) | | `msx_ddr`, the adapter's and writer's DDR2 sides |
| `cpu_clk` | host, 100 MHz | | register window, JTAG read |
| `mclk` | host, 12.2887 MHz, `audio_sample_en` 48.003 kHz | | audio output |

MMCM per core-guide: `RST = cpu_rst`, domain in reset until `LOCKED`, a status bit. `msx_free`/`msx_clk` are one clock for timing; the MMCM
output is its own asynchronous group in `cores/msx/msx.xdc` (as `gameboy.xdc`). BUFGCTRL 16/32 used (`utilization.rpt:165`), we add 2.

### 2.4 Fit: the estimate (replaced by P3)

Measured baseline, step-1 entry (read): **host + example 13,236 LUT** (`utilization.rpt:35`), 17,212 FF, 26.5 tiles = 19 RAMB36 + 15 RAMB18,
of which the example holds 2 RAMB36 (`vivado.log` final mapping: `l2/pixw/lb_reg` 128 x 128), so **the host holds 17 RAMB36 + 15 RAMB18**;
35 DSP (`:121`); WNS +0.084 ns. The highest total that ever routed here: 87.27 % = 28,450 LUT (C128, T142); above ~80-85 % routing is luck.

| Block | LUT | Basis |
|---|---|---|
| host + example | 13,236 | measured |
| our glue, net of the example's it replaces (registers, writer, hub, cache, adapter, sector service, EXT port, input, audio) | +1,500 .. 2,500 | NES glue 1,569 (T142), ZX glue 2,667 (T116) |
| `TV80a` + `msx_cpu` | 2,700 .. 3,300 | reviewer's yosys: TV80a 2,639 LUT, 1 DSP |
| ESE V9938/V9958 | 2,000 .. 3,000 | bounded by OCM's whole `emsx_top` 6,374 (ohrz) |
| `vdp18` | 600 .. 1,000 | |
| IKAOPLL x2 | 2,200 .. 2,400 | reviewer's yosys: ~990 LUT + 137 SRL16, 3 DSP each |
| jt49, SCC x2, DAC x2, `sound_mix` | 1,100 .. 1,700 | jt49 yosys 301 |
| WD2793 + FDD + modem | 1,500 .. 2,500 | |
| TC8566AF | 1,500 .. 3,000 | 4,520 lines |
| `memory_upload` + CRC | 1,500 .. 2,500 | tables with one write each (`memory_upload.sv:220-226`; their `ramstyle = "MLAB"` is Altera's and Vivado ignores it) |
| slots + 30 mappers, other devices, keyboard, mouse, nvram, nvram_hps, blockDevMux, tape | 4,800 .. 7,600 | |
| **total** | **32,600 .. 42,700** (100-131 %) | core side 19,400 .. 29,500 against 15,214 of headroom to the best routed total |

15,214 = 28,450 - 13,236 is headroom to the best routed total, not what has routed beside a host: the C128 put ~17.0k beside an 11.4k
host (T142). The total is the ceiling. My first version (35-51k) counted the example's glue twice and IKAOPLL high. The conclusion holds and is stronger: even the low end is
~4,200 LUT above anything that has routed. DSP: 35 + ~10 of 120, no limit.

**Block RAM** (tile = 1 RAMB36 or 2 RAMB18):
- Host 17 RAMB36 + 15 RAMB18. If every host RAMB18 sits alone in a tile, **43 whole tiles** remain for RAMB36 and 15 halves for RAMB18;
  if they pair up, 50 whole tiles. So 50.5 tile-equivalents are left, of which only **43 whole tiles are certain**.
- **Measured, WP2 (OOC `msx_top`, `d8ef0b8`): 36 RAMB36 + 17 RAMB18**, not 42 + 4-9. The RAMB36: VRAM 32, track buffer 2, `pc_rom` 2. The 17 RAMB18: IKAOPLL `logsinrom` and
  `exprom` (2 + 2 per OPLL = 8 with `N_OPLL = 2`), `jt49_exp` (1), and `matsushita`, `rtc` `ram_v`, `kbd_ram`, `chr_ram`, the V99 FIFO and two sprite line buffers, nvram's buffer.
  Plus the shell (not built yet): cache data 4 + writer line buffer 2 RAMB36, tags 1 RAMB18. With the host's 17 RAMB36 + 15 RAMB18:
  **59 RAMB36 + 33 RAMB18 = at least 76 tiles of 75, even if every RAMB18 pairs with another (the flat core pairs across host and core). The full set is over by one tile**;
  the earlier "fits with one whole tile spare" was wrong (it missed 8 RAMB18). With `N_OPLL = 1`: 29 RAMB18, 73.5 tiles at best; whole tiles for RAMB36 are 43 of the 75 only if the host's RAMB18 sit alone.
- Lever N3, measured (6.5.2): `rom_style` distributed on the IKAOPLL ROMs and `jt49_exp`. As an XDC property it matched no cell; as an
  attribute in patched copies of `IKAOPLL_op.v` and `jt49_exp.v` it gives -5 RAMB18 for +82 LUT with one OPLL, -9 RAMB18 with two (`full_nl`).
- Levers: a direct-mapped 8 KiB cache (512 x 128 = 2 RAMB36, saves 2); an 8 KiB 2-way cache saves nothing (256 bits wide = 4 RAMB36 at any
  depth); 16 KiB needs at least 4 RAMB36 by capacity (131,072 bits > 2 x 36,864). Keyboard character mode (`pc_rom`) saves 2. An MSX1
  variant needs 16 KiB VRAM (4 RAMB36), saving 28.

### 2.5 P3: how the per-block numbers are produced and published

A green builder run publishes `timing.rpt`, `utilization.rpt`, `route_status.rpt`, `wns.txt` (`ci/bits.py:36`) and `vivado.log`
(`reports.tar.gz` of the step-1 entry); `build_core.sh:87` copies no hierarchical report, and `utilization_hier_synth.rpt`
(`build_core.tcl:94`) stays on the builder. A failed run publishes what it left as `bitlog-*` (`docs/upstream/pipeline.md:100`).

**Chosen: our own `cores/msx/build.tcl`** (fork-owned path; `build_core.sh:76-77` takes it before `tools/build_core.tcl`):
1. **Measurement variants first, out of context.** For each entry of `cores/msx/measure/variants.tcl` (a name, a file list delta and
   defines: `full`, `msx1`, `msx2`, `msx2_wd`, `msx2_tc`, `full_opll1`, `msx2_wd_opll1`, `no_r800`, ...): `create_project -in_memory`, read
   the list, `synth_design -mode out_of_context -top msx_top`, `report_utilization -hierarchical -hierarchical_depth 10`, `close_project`.
   Each table is `puts` into `vivado.log` **before** the flat flow starts. Five to eight variants of ~20k LUT add an estimated 40-80 min to
   the 180-min limit (`trx64.toml` `[vivado] timeout_minutes`); the list is cut if the first run shows otherwise.
2. **Then upstream's flow unchanged,** sourced at global level (`source ../tools/build_core.tcl` at the top of `build.tcl`, a top-level
   `catch` around it; not inside a proc: `build_core.tcl:18-20` sets `bdir`, `stop` as globals and `impl_pass` reads `$::stop`, `:106`).
   It ends without `exit` and `return`s at `TRX_STOP synth` (`:96`).
3. **After it:** the flat design's `report_utilization -hierarchical` (which also gives the host's own blocks: JTAG debug master,
   network) and the OOC tables are appended to `$bdir/utilization.rpt`; on an error the error is raised again so the run stays red.

**The variant the flat flow builds moves the key.** Only `blocks`, `features`, `defs`, `rtl`, `layer2_extra` of `core.toml` are key fields
(`ci/keys.py:35`); any other field, or `build.tcl` reading the staged `core.toml`, moves no key, and `ci/builder_bits.sh:21` answers "in
the cache already". So a variant is named by `defs` (`MSX_V_<name>`, reaching Vivado as `TRX_DEFS`, `build_core.sh:83`) plus its `rtl`
delta (stubs in the list); `build.tcl` takes the variant from `$::env(TRX_DEFS)`; `measure/variants.tcl` lies under `cores/msx/` (keyed).

**Where the numbers arrive.** The flat flow builds the variant most likely to route, but at the middle of 6.2 even `msx1` is ~2,200 LUT
over, so a red run is planned for:
- green: the entry `bit-msx-<key>` (`bits.py:129-135`: `utilization.rpt` with the appended tables, `vivado.log.gz`), read with
  `gh release download bit-msx-<key> -R Jondalar/TRX64U-MC-MSX`;
- red (place, route or WNS < 0: `build_core.sh:90-94`; `builder_bits.sh:23` then stops before `bits.py stage`): the builder's pre-release
  `bitlog-msx-<key>-<n>` in this repository with `vivado.log.gz` and the reports (`docs/upstream/pipeline.md:99-104`); the status
  `builder/bits-msx` links it. The OOC tables are in that log because they are written before the flat flow. This channel has never been
  used in this fork: if a red run leaves no bitlog, the fallback is a run whose flat flow builds the example's picture path (a define
  `MSX_V_MEASURE` in `layer2_msx.v` that leaves `msx_top` out), which routes as step 1 did, with every MSX number from OOC.

**First Vivado contact in WP2, not WP4.** `build.tcl` starts in WP2 with one OOC entry (`full` against `msx_top`) and the unchanged flow on
the example's layer2 still in place, so the run stays green (step 1 took 5 min 13 s, synthesis 2 min 46 s) and Vivado's verdict on the
shell, the interface-array ports (`msx_system.sv:44-45`) and the packages comes before WP3 builds on them.

**The OOC half of WP4, built (2026-12-18, pulled ahead of WP3 by the orchestrator).** `build.tcl` measures `full` first (as in WP2), then every `variant <name> {defines} {rtl entries left out} {files added}` of
`cores/msx/measure/variants.tcl`: `msx1`, `msx2_wd`, `msx2_tc` (each `N_OPLL = 1`). A define is `MSX_V_OPLL1` (`N_OPLL = 1`) or `MSX_V_NO_TC` (`N_TC8566AF = 0`), read by `rtl/msx_package.sv` (its `.diff` carries the `ifdef`s) and given to
`synth_design -verilog_define`; a device that a variant removes is replaced by an idle module of the same name and ports in `measure/stub/` (the not-enabled output values of the original). Each variant prints
`=== VARIANT <name>: LUT .. FF .. RAMB36 .. RAMB18 .. DSP .. BRAMtiles ..`, its summary and its hierarchical table into `vivado.log` and `utilization.rpt` (and `utilization_ooc_<name>.rpt`), and a
`=== VARIANT TABLE` of all of them. A variant that does not synthesize makes the run red after the flat flow. Everything under `cores/msx/measure/` is keyed, so the builder runs it. The flat flow is untouched.
`sim/lint.sh` step 6 elaborates each variant with Verilator, with a control (the same without its stubs fails) and checks that the defines reach the package. **The lever run, built (2026-12-18).** `variants.tcl` has the optional fifth field (XDC files, `read_xdc` before `synth_design`); 14 lever variants more (17 in all); `MSX_V_SCC1` in `msx_package.sv`;
`measure/lever/` holds `tv80_reg.sv` (N1), `msx_cpu.sv` (N2), `fdc.sv` (N4 WD), `tc8566af.sv` (N4 TC + N5) as copies of the vendored (or patched) file with a `.diff` to the vendored original and the dated first line,
and `rom_style.xdc` (N3); `measure/stub/` gains `tape`, `flash`, `keyboard`, `fdd`. `app/tests/test_vendor.cc` S1.7 checks the lever copies like `rtl/patched/` (with controls); `sim/lint.sh` step 6 elaborates all 17 variants, each with a
control, checks the lever copies' first line, the XDC names and that nothing of `measure/` is in the `rtl` list. Where the build differs from the plan of 6.5.2:
- The host switches are **not** a `core.toml` change. After the flat flow `build.tcl` sources `tools/build_core.tcl` three more times (`TRX_STOP=synth`, own `TRX_BUILD`): no JTAG debug master, `NO_NET`, both. The published bitstream and its key
  are the flat flow's; no second push. The flat flow's post-route hierarchy (depth 4) and the synthesis hierarchies (depth 8) of all four go into `utilization.rpt`. A failed pass does not turn the run red.
- `features = ""` would **not** have switched the JTAG master off: an empty `features` means the default `jtag` (`build_core.tcl:36-37`). Any non-empty list without `jtag` does (the passes use `none`). For N6 in a release build the field must be set to such a value.
- The TC lever forces `MF` (the command's MFM bit) to 1 in every command; it does not add the "FM command answers no data" reply, a few LUT. N5 ties units 2 and 3 off inside `tc8566af.sv` (busy 0, seek error, no step), not through `readyv`.
- N3: the first lever run (50231085861, entry `bit-msx-eec52120e5577abf`) did not measure it: Vivado 2024.1 takes no `foreach`/`puts` in an XDC file (Designutils 20-1307), so `rom_style.xdc` did nothing (`msx2_wd_rom` = `msx2_wd` -21 LUT, RAMB18 still 13). The XDC is now three plain `set_property ROM_STYLE` lines (`msx2_wd_rom`), and `msx2_wd_rom_rtl` plus the four `*_nl` variants carry the attribute in patched copies of `IKAOPLL_op.v` and `jt49_exp.v` (`measure/lever/`, with diffs).


Rejected: a failing-on-purpose build as the plan (only one configuration per run); a pull request first (it would block P3 on upstream). Requested of core-example all the same, so every fork gets it: `tools/build_core.sh:87` copy and `ci/bits.py:36` `REPORTS`
gain `utilization_hier_synth.rpt` (section 12). Local checks before every push: Verilator `--lint-only` of the exact list
(`cores/msx/sim/lint.sh`), `tools/build_core.sh msx --stage-only`, `ci/lint.sh core:msx`, `cores/msx/sim/l2/l2.sh`. Vivado only on the builder.

---

## 3. P4: memory

### 3.1 BRAM or DDR2

VRAM in block RAM: both VDPs share it (`devices.sv:108-116`) and read it in fixed slots; through a cache a bitmap screen (SCREEN 8 reads
54 KB a frame) would stall the machine ~10 %. System memory (RAM, ROMs, cartridge images, SRAM, Kanji ROMs) in DDR2, `BRAM_WIDTH = 0`.
The small RAMs stay where upstream puts them (2.4).

### 3.2 The DDR2 map (byte addresses)

The app reaches `0x01000000 + off` up to `0x03FFFFFF` (`api.md` 4.15.7); above `0x04000000` only the core's gateware. **Map under B**
(WP3b builds it): R1 and R2 need system memory where the app can write ROM bytes and read and write save images, so system memory moves
into the app's window; the packs, the DB and the cartridges are no longer staged (R1 reads them as files), and there is no P14 transfer window (savestates are out, Q-P14).

| Range | Size | Use |
|---|---|---|
| `0x00000000-0x00FFFFFF` | 16 MiB | the base: app, heap, stacks, and its fixed drive/cartridge areas `0x00EA8000-0x00EFFFFF` (`api.md` 4.15.11) |
| `0x01000000-0x010FFFFF` | 1 MiB | staging: cassette (`tape.sv` reads it through `ddram.sv`, `msx_system.sv:500,512,522`) |
| `0x01100000-0x01AFFFFF` | 10 MiB | not used by this core |
| `0x01B00000-0x01B00FFF` | 4 KiB | reserved: `DDR3_INFO` of `cfg_report`, built only with `MSX_CFG_REPORT` (`msx_system.sv:302-321`); our `defs` never sets it |
| `0x01B10000-0x01B1FFFF` | 64 KiB | sector buffer of R4 (WP-R4a): the faces' sectors, the app's `.DSK` service |
| `0x01B20000-0x01BFFFFF` | 896 KiB | was reserved for P14 (CPU and device state); savestates are out (Q-P14), nothing uses it |
| `0x01C00000-0x01FFFFFF` | 4 MiB | four frame buffers of 1 MiB (576 x 576 x 2 = 648 KiB used each) |
| `0x02000000-0x03EFEFFF` | 31 MiB - 4 KiB | system memory (`0x02000000 + sysaddr`): the machine through the cache; the app writes ROM bytes (R1), reads and writes save images (R2) while the machine is held. The machine uses at most 22.1 MiB of it (`0x02000000-0x03611FFF`, measured, below); the rest of the range is the limit R1 checks against, not a pool for anything else |
| `0x03EFF000-0x03EFFFFF` | 4 KiB | **on loan to the base:** the hand-over page (`coreapp/src/handover.h:11`), written before the core starts, copied by the app at its start; never reached by the machine (the measured worst case ends at `0x03611FFF`) |
| `0x03F00000-0x03FFFFFF` | 1 MiB | **on loan to the base:** the host's core loader runs its copy routine at `0x03F00000` (`host/app/lib/coreboot.h:16`) and stages an app at `0x03000000` and a partial bitstream at `0x03400000-0x03BFFFFF` (`coreboot.h:12-14`); both only while a core is being started, before this machine exists. Not used by this core |
| `0x04000000-0x07FFFFFF` | 64 MiB | not used by this core |

Before B the range `0x02000000-0x03FFFFFF` held the staging areas (machine pack, firmware pack, `vampier.db`, cassette, cartridges A and B)
and a P14 transfer window (since dropped), and system memory sat at `0x04000000` (core only).

Limits: a cartridge image up to 8 MiB a slot (upstream 16 MiB, `package.sv:612`; larger is refused with a message), a cassette up to
1 MiB. System memory worst case, measured by `msxload` over all 252 machines (`app/tests/test_msxload.cc`, media work 2026-12-21): the largest
machine (104, `msx2`) uses 6,365,184 bytes (6.07 MiB); with two 8 MiB ROM cartridges 23,142,400 bytes (22.1 MiB,
`0x02000000-0x03611FFF`) of the 31 MiB - 4 KiB (32,501,760 bytes) that end below the hand-over page; two 16 MiB images are refused
(`ERR_NO_MEMORY`, tested). The earlier estimate (machine ~2.2 MiB, < 21 MiB) was low. R1's memory limit is that hole (`0x03EFF000 - 0x02000000`), not 32 MiB as `memory_upload` with `sdram_sz` = 1 has it:
a recorded difference that no image within the 8 MiB limit reaches (9.5). The core writes only at or above
`0x01B00000`, so no write toggles the RISC-V cache flush (`ddr2_port.v:212`: below 16-bit word `0x0750000` = byte `0x00EA0000`), and the app reads
the core's buffers and system memory coherently (`blocks/host/rv_dcache.vhd:33,198`: addresses from `0x00EA0000` are not cached). The
machine's own cache is the app's to respect: it writes system memory only while the machine is held, then invalidates (WP7), and reads it
only after the write queue is empty (WP7's status).

### 3.3 The pacer: stop the whole machine on a miss

Upstream's CPU takes `memory_bus.q` without a ready (`msx.sv:227-230`); with BRAM the byte is there one clock after the address
(`system_memory.sv:69,214`); `sdram.sv:177-183` starts ch1 on a rising `ram_cs`.
- **`ext_wait` rejected:** it is `/WAIT` and hold of the CPU (`msx.sv:187` -> `msx_cpu.sv:269,281`): wait states move the CPU against VDP,
  PSG and interrupts, so the result would depend on the DDR2 latency.
- **Clock-enable pacer rejected:** every flip-flop would need our enable (`clock.sv:61-70` and the VDP make their own enables).
- **Clock pacer chosen:** `msx_clk` is a BUFGCE copy (the host's own pattern, `top.v:195-202`). Edge k: address and `ram_cs` out. Edge k+1
  (`msx_free`): tag and data RAMs take the address; compare after it. Hit: `q` before edge k+2, the earliest sample. Miss: `run` falls
  before k+2, the line comes, `run` rises, edge k+2 sees the right `q`. CE path: tag RAM clock-to-out + compare + route, 46.6 ns.

**The gate under B (WP3a):** `run = locked && !(lookup && miss) && !wq_full && !(halt_f && !hold_f && !dev_win)`, combinational from
the compare; `_f` = synchronised into `msx_free`. (Before B it had `nv_win`, the save window of 4.5, and STATUS `gate_open` for the EXT
port; neither is built.)
- `halt = c64_halt_req | mc_halt_s[1] | machine_ctl[1] | ctrl[1]` (never `app_pause`; `layer2_msx.v:273`).
- `hold = ctrl[0] | ctrl[2]`: the reset hold (the app's `init`) and the load hold (R1, 9.5). The machine is in reset, so the gate stays
  open under the menu freeze: a reset needs running clocks to reach the machine, and the device SRAMs need >= 2,048 of them to be
  filled with FFh (9.5).
- `dev_win`: **reserved for WP-R2, tied 0 until then.** The RTC, S1985 and Matsushita RAMs are clocked by the gated clock (`msx.sv:127`
  `cpu_bus(clock_bus.clk, ...)`; port B too: `peripheral/rtc.sv:487`, `matsushita.sv:124`, `s1985.sv:64`), so with the gate shut they
  cannot be read. WP-R2 takes one of two forms before it codes (4.5): a device-RAM window (this term, the CPU held through
  `system_memory`'s `cpu_held` as `nvram` holds it today, `msx_system.sv:378-379`; ~2.2k machine clocks per save move the VDP and the
  sound on, as upstream's saves do) or port B of the three RAMs on `cpu_clk` in patched copies (no machine time moves; the term stays 0).
  The term is in the formula now so that WP-R2 does not rewrite the gate.
- **STATUS b1 "held" and `c64_halted` (the base's freeze waits for it, `freeze.cc:17-23`, `desc.toml [freeze]` mask 0x02, 200 ms):**
  `halt && (ack_c || !locked_c)`. `ack_f` is `halt_f` registered once more on `msx_free`, so it rises only after the gate term has seen
  the halt (with `hold` clear the clock has stopped then; with `hold` set the clock runs by design, and b1 still reads 1, because R1
  loads with the menu frozen); `ack_c` is `ack_f` synchronised back to `cpu_clk`. Without a lock `msx_free` stands, so `!locked_c`
  answers. b1 falls with `halt`. Today b1 is the registered request (`layer2_msx.v:274-285`), which says nothing about the clock.
  `sim/l2/l2.sh` checks: halt without a hold, no `msx_clk` edge after b1 is seen; halt under the load hold, b1 = 1 and `msx_clk` runs;
  control: b1 taken straight from `halt` fails the first check.
- Everything on `msx_free` that takes a signal from `msx_clk` acts only on clocks where `run` was 1 (no double count during a stall).
- While `halt`: the writer publishes no frame, the audio is silent.
- Audio is made in machine time, taken one sample per `audio_sample_en` (zero-order hold when empty); pitch and the RTC slow by the
  held share (expected < 1 %; SNES 1.08 %, T142).

### 3.4 Cache and DDR2 hub

The cache is in milestone 1 (9.1); its bypass (CTRL b3, 9.5) is the uncached path on the board without a new build. The app writes
system memory itself (R1's ROM bytes, R2's images) only while the machine is held, so the cache has an invalidate and
STATUS b7 "no machine write in flight" (9.5).

- **Cache** (`msx_mem.v`, `msx_free`): 16 KiB, 2-way, 16-byte lines (one `c_*` word), 512 sets, LRU bit; data 512 x 256 (4 RAMB36), tags
  0.5 tile. Write-through, no allocate on a write miss, update on a hit; an invalidate the app triggers after it wrote system memory.
- **Channels through the one cache:** ch1 the machine; ch2 the flash programmer (`flash.sv`: **busy** for flash cartridges,
  `ascii16x.sv:52-59`, `kuc.sv:84-87`, FW IDs 57 and 24), with the req/ready/done handshake of `sdram.sv:186-200`, served in clocks
  without a ch1 lookup. Every writer of system memory inside the machine goes through `system_memory` (`msx_system.sv:366-381`, the flash
  programmer's bus `:350-356` included), so ch1 and ch2 stay coherent. ch3 (`nvram`'s backup) is tied idle: `nvram` is inert until R2
  removes it (9.5), and no loader uses ch1 (R1's app writes the DDR2 directly).
- **Write queue, in order, with combining:** 16 entries, gray FIFO to `ui_clk`. A write to the line of the youngest queued write merges
  into it (byte mask); it is closed by a write to another line, a fill (so a fill after a write sees it), 64 clocks of age, or a flush.
- **Hub on `c_*`** (`msx_ddr.v`, `ui_clk`): clients the bridge or the cache, the tape adapter (3.5), R4's sector buffer, fixed priority.
  `c_*` beats video and the RISC-V whenever `c_en` is up (`ddr2_port.v:148`, others only with `!c_en`, `:150-153`), so the hub drops
  `c_en` for one `ui_clk` after every command: the video client gets its turn while the machine runs from DDR2.
- Address: `c_addr = (0x02000000 + sysaddr) >> 1`, low 3 bits 0. Statistics: fills, writes, held clocks, queue high water.
- **Frame writer on `e_*`:** before video unless urgent (`ddr2_port.v:151`); 576 x 480 x 2 x 60 = 33 MB/s.

### 3.5 Staging: `ddram.sv` unchanged on `msx_clk`, an Avalon adapter behind it

**Under B** the loader no longer reads through it (R1 replaces `memory_upload`): `ddram.sv` and the adapter serve the tape only, from the
cassette area of 3.2. The download emulation at the end of this section stays for index 5 only: `msx_system.sv:505-516` takes the
cassette's size from `ioctl_addr` and its load from the falling `ioctl_download` of index 5.

`ddram.sv`'s contract is single-clock: `rd_rq = ~old_rd && rd` (`ddram.sv:69`); a hit updates `ram_q` on that edge, a miss sets `rd_pend`;
`ready = state == IDLE && ~rd_pend && ~wr_pend` (`:65`). `memory_upload.sv:368-371` takes `ready && rd` one clock after its request as
accepted and `:380` steps on `ready && ~rd`; the tape uses the same `ready` (`msx_system.sv:522`). Upstream runs it on the core clock
(`MSX.sv:602`). Any crossing between `rd` and `ready` would let the loader take a stale byte.
- So `ddram.sv` is vendored unchanged and runs on `msx_clk` (its 8-byte line is the read buffer).
- `rtl/msx_avl.sv` (machine side on `msx_clk`) answers its Avalon side: `DDRAM_BUSY` while a request is open, `DDRAM_RD/WE`, 29-bit word
  address `{4'b0011, ram_address[27:3]}`, `DDRAM_BE`, 64-bit `DIN/DOUT`, one-clock `DOUT_READY`. Requests and answers cross to `ui_clk` by
  toggles (a stopped `msx_clk` loses nothing). It remaps the regions of `package.sv:605-611` onto 3.2 and picks the 64-bit half of a 128-bit
  word; an address outside them reads `FF` and sets a sticky error bit.
- **Download emulation, index 5 only:** the app writes the `.CAS` into the cassette area, then SIZE, then a strobe (the TAPE registers,
  9.5, reserved for WP13): `ioctl_download` high with `ioctl_index = 5` and `ioctl_addr = SIZE` for a few clocks, then low, the event
  `msx_system.sv:506-518` takes (size while high, `cas_load` on the fall). Indexes 1-4 and 6 are R1's (no download).

### 3.6 Benches

Both run in the whole-machine bench (`cores/msx/sim/machine/`, 9.3); `sim/ddr/` and `sim/mem/` are not built.
- The adapter path (WP3b): a tape read through adapter + `ddram.sv` + hub against the latency model; control: `ready` of the adapter path
  delayed one clock makes a sequential read return a stale byte and must fail.
- **S4** (WP7): the machine with cache, hub, adapter against the first mode's ideal memory and the DDR2 model (293-693 ns random;
  T142/GameBoy, not a board figure). C-BIOS MSX1 and MSX2 to their logo, our Z80 test program. Compared at equal machine frame numbers:
  system memory, VRAM, frame hashes, CPU registers. Pass: identical; held share reported. Controls that must fail: a dropped write-through;
  a writer strobe on `msx_free` without the advance rule; `ext_wait` instead of the pacer; a merge across two lines in the write queue.

---

## 4. P5/P6, the machine chosen at run time, saves

### 4.1 Machine table at build time, packs at run time

**Under B** the packs stay: R1 computes `memory_upload`'s tables from them in the app (the pack format pinned at `0aac8a5`), and each
machine of the table carries its bitstream (9.4).

- A pack holds the ROM bytes, and its records depend on each file's size (`createComp.py:300-308`: size rounded to 16 KiB, mirror test,
  `rom_blocks = len(data) // 16384`; `:335`, `:345`, `:361` for other record kinds). So the size-dependent part runs in the app.
- `cores/msx/app/tools/mkmachines.py` (`python3 -I`, app build and lint) imports the vendored `createComp.py` through a runner that puts
  its folder on `sys.path` explicitly (`runpy`): `-I` drops the script's folder and `createComp.py:8` imports `tools`. It writes
  `app/lib/machines.inc`: per machine name, vendor, generation, region, VDP, the ROM-independent records as bytes, each ROM reference
  (SHA1, openMSX name, skip, size attribute, mirror flag, position), the keyboard tables deduplicated (2 layouts, 29 character tables,
  ~23 KB). About 98 KB of constants plus about 8 KB of code in the app image (limit of a large core's app: 4 MiB, `cor_pack.py` `LARGE_APP_MAX`; the 1 MiB of `U2A3_IMAGE_MAX` is the limit of a `.u2a` library image, not of this app). Not linked yet: WP9 measures the real image end. CIEL_TURBO, OPM and YM2148 records are left out.
- `app/lib/msxpack.cc` reproduces the ROM-dependent steps and streams the pack into staging in steps (`slot_steps`, SDK base 4.2).
- **Firmware pack:** not made by `createComp.py` (it skips `fwConfig` files) but by `tools/CreateMSXpack/createDev.py` (vendored by the WP1 fix): 16 byte
  header, a 256-entry directory by fixed IDs (`memory_upload.sv:1044`, `:1070-1071`: `DDR3_BASE_FW_ADDR + 0x10 + FW_ID*4`; IDs from `vampier.db` byte 4, fixed by
  `cart_device.json`; an ID without a configuration points at the empty one), the configurations (6 byte records), the ROM address table, the ROMs, a name table.
  It holds every ROM-mapper configuration, not only firmware ROMs. A firmware ROM that is missing is not marked: `createDev.py` leaves that ROM record out and the
  writer does the same and names the file. The cartridge does **not** then have no ROM: in `memory_upload.sv` the blocks of the cartridge were cleared to RAM entry 0, no ROM
  record sets their address, and the mapper record (`BLOCK_MAPPER` -> `STATE_SET_LAYOUT`) maps that entry, which is the first memory of the machine pack (normally its BIOS ROM); no
  error is raised. What the app does with the list of missing files is open (msx.md section 5, with decision 1). Which configurations are in is `msxscope.FIRMWARE_OUT` (decision 1, open).
- Table as built (WP8): 252 machines, 97,619 bytes (ops 32,373; ROM references 20,448; strings 15,312; keyboard 23,404; firmware 1,754; names 1,304; machine records 3,024).
  `app/tools/msxscope.py` holds what is out (machines by device, devices, firmware).
- **S5:** `app/tools/s5_oracle.py` runs the vendored `createComp.py` / `createDev.py` in process (`msxoracle.py`, `runpy`; the pack folder on `sys.path`) and
  `app/tests/test_pack.cc` compares the writer with its output byte for byte in six variants: the 24 C-BIOS machines with the real files, and all 252 machines with generated stand-in ROMs of
  usual sizes, odd sizes and empty files, with every third ROM not offered, and with ROMs shorter than their definition's skip + size; both firmware packs (EN, JP)
  with all, one, none of the firmware ROMs. The oracle gets the definition with the out devices and firmware configurations removed and each stand-in's SHA1 written
  in. A missing file is named (and only files that are not offered); a pack the oracle does not write is not written. A ROM file shorter than skip + size is a
  `PACK_ERROR` that names the file and both sizes (the oracle writes a pack from it that is whole when the file is a byte short and has a ROM record that promises more
  than follows when it is a block short); a ROM that goes away while the pack streams, or whose size change changes the pack's size (grown, or a block shorter), is an error, and a stream ends at exactly the
  measured size or fails; a size change inside the ROM's last 16 KiB block gives the pack of the file as it now is. Scope (S5.6): the oracle also writes every pack from the definition as vendored; the records the strip of Q2's devices took out are pinned (9 machines:
  8 Yamahas, CIEL Expert-Turbo) and so are the 4 firmware configurations that are out. Controls go through the writer or the table: a changed byte of the writer's
  output, two of its records swapped, one byte short, an Io that flips a ROM byte (shows at that offset), an Io that cuts a file, machine i against the pack of machine j,
  a stale table, a strip of more than Q2 (the PPI; the SFG block's ROM and mapper), a firmware directory entry changed.

### 4.2 Load sequence (the app)

**Under B replaced by WP-R1's sequence:** reset hold (the gate stays open, 3.3); the app writes the tables and the ROM bytes into system
memory (3.2); WP-R2 loads the save images the same way; cache invalidate; release. No staging, no download of index 1-4 and 6, no EXT
traffic; errors are the app's own, the same codes `memory_upload` reports (R1's equivalence bench compares them). The sequence below is
the reference behaviour.

1. `init`: CTRL reset hold (`status[0]`); the gate stays open (3.3). EXT hello `0x72` once per core start, before the first file.
2. `vampier.db` (index 6, no upload), firmware pack (index 2: it starts an upload of its own, `memory_upload.sv:90`, whose error is ignored),
   **machine pack last** (index 1). Cartridges: index 3/4 after it.
3. Wait for `!upload_busy && !nv_busy` (patched outputs). `load_sram` rises in `STATE_RESET` (`memory_upload.sv:479`) while `upload_busy`
   is still high (`:73`), and `nvram` then waits for the ack (`nvram.sv:303-304`); so waiting for `upload_busy` alone would release with the
   ack still open. In every step of the wait `nv_service()` runs (4.5), the gate open by `hold_reset`: the ack comes within the 2 s, then
   `nvram` loads the images. An 8 MiB flash image takes ~35 s at the base's ~240 KB/s SD read (GameBoy fork's figure): progress is shown.
4. Read `info_req`/`info` (`msx_system.sv:162-163`): an `error_t` code becomes a message (`ERR_NO_CRC_FOUND`, `ERR_DEVICE_MISSING`, ...).
5. `release`.

The mapper comes from the CRC32 search in `vampier.db`; a menu override sets the cartridge type through the status bits as MiSTer's OSD does.
**Under B** the status bits [17:20]/[29:32] reach nothing (R1 drops `cart_conf`, 9.5). The app chooses (media work, 2026-12-21,
`docs/handover/media-plan.md`): the slot type is `msxload::Request.cart_typ` from the settings "Slot 1" / "Slot 2" (`lib/msxapp.cc`);
a ROM file's mapper is `vampier.db`'s configuration id by CRC32 (the DB has CRC32 and the id only, no SHA1), else the header (<= 64 KiB),
else a guess from the bank writes (Konami, Konami SCC, ASCII8, ASCII16; media decision D2), else "Cartridge n -> Choose mapper";
the chosen one (`Request.cart_cfg`) replaces the search. The load runs in steps as a job with progress (`msxload::load_begin/step/end`);
a Reset reloads only when the machine, a slot, its type or its mapper changed (D3), else it is the machine's own reset.

### 4.3 What the `.cor` carries

The app with table and pack writer; **record 8** (installed into the core folder, `FILES_MAX` 256 KiB a file, `cor_pack.py:93`): the 19 C-BIOS
ROMs into `roms/`, `vampier.db`, `NOTICE`, `ESE-NOTICE`, `CBIOS-LICENSE`. The base writes such a file only when it is missing
(`cor_pack.py:53`), so a changed C-BIOS or DB ships with `--files-old` (WP9b). C-BIOS machines are listed first and need no user file (Q3).
Under B each core's record 8 holds the C-BIOS ROMs its own machines name (MSX1: `cbios_main_msx1*`, `cbios_logo_msx1`, and the shared
ones they use; MSX2/2+: the `msx2`/`msx2+` set), plus the DB and the notices. How it is packed: core-example's install key (v0.1.6,
merged turn 6): `tools/pack_core.sh` runs core.toml `install_stage = "install/make_files.py"` from the repository's root as
`python3 -I cores/<id>/install/make_files.py <id> build/<id>/files` and gives the folder to `cor_pack.py --files`; `ci/keys.py` leaves the script
out of the bitstream key. A script, not a committed folder (`install_dir`): the ROMs may exist only in their vendored place (`test_vendor.cc`
S1.4). `cores/msx2/install/` holds the generator's byte-equal copy (a core names only a script of its own folder); both read `cores/msx/app/`.

### 4.4 ROM lookup

By openMSX file name in `roms/` first (D3; a differing SHA1 is used and marked "SHA1 differs"), then by SHA1 from `roms/.sha1index`, written by
the task "Scan ROM folder". A missing file is named with its openMSX name and SHA1. No fall-back to C-BIOS (Q3). Package WP9a (by name)
and WP9b (SHA1 index, scan), with app tests. Under B a core also looks in the other MSX core's `roms/` (its folder beside this one,
`core_folder`, `api.md` 4.14.8), so one ROM set serves both.

### 4.5 SRAM, RTC and S1985 RAM: the NV protocol and the save window

**Under B not built (R2, WP-R2):** the app loads the images into system memory before the release and saves them itself
(`lib/msxnv.cc`, media work 2026-12-21: under the reset hold after STATUS b3 fell, from `msxload`'s `after_reset`; written when dirty at
the menu's opening with "Autosave battery RAM", at Reset, eject, Return to host and power-off through `media_flush`, and by the task
"Save battery RAM now"). The names under B are media decision D5, not step 1's below: `saves/<ROM file name without extension>.sav`,
`saves/<machine id, '/' as '_'>.nv`, `saves/FM-PAC.sav` / `GM2.sav`, `-B` before `.sav` for slot B when both slots hold the same ROM file or the same firmware cartridge. The device
RAMs (RTC, S1985, Matsushita) are loaded under the reset hold (CTRL b0, gate open) after STATUS b3 has fallen, never under the load
hold: `sram_init` writes FFh for as long as it is high, every clock, its counters wrapping (`matsushita.sv:111-116`, `s1985.sv:85-86`,
`peripheral/rtc.sv:441-452`), so a load under b2 is wiped (fix check F4). Saving needs them while the base has the machine
frozen (`freeze.cc:17`: on menu open, "Save SRAM", `media_flush`), and they are clocked by the gated clock (3.3, `dev_win`), so "a small
port while the gate is shut" does not work as written. WP-R2 chooses before it codes, with its bench as the judge:
(a) **a device-RAM window**: `dev_win` opens the gate with the CPU held through `system_memory`'s `cpu_held`/`cpu_wait` (the path `nvram`
drives today, `msx_system.sv:223,378-379`) and the existing `nvram_dev`/`nvram_q` port of the devices (`msx_system.sv:244-246`); ~2.2k
machine clocks per save, VDP and sound running, as upstream's saves; no vendored device changes;
(b) **port B on `cpu_clk`**: patched copies of `peripheral/rtc.sv` (`ram_v`, ESE terms: a plain modification notice as the `tv80` copies
have, 1.3), `matsushita.sv`, `s1985.sv` and the two files that route the clock (`msx.sv`, `devices.sv`); nothing moves while saving.
Default (a): it is upstream's own mechanism and the bench compares it directly; (b) if the window disturbs the machine measurably. Either
way the app reads only while STATUS b1 says held. This section stays as the reference: the owners, the file
names of step 1 below, the image formats `nvram.sv` writes (the R2 bench compares the app's files byte for byte with them) and when
upstream saves (menu open with "Autosave SRAM", "Save SRAM", exit). No EXT port, no `nv_service()`, no save window, no `sim/nv/` of the
form below.

**What upstream needs (B1).** `nvram` loads and saves only after Main_MiSTer has spoken on EXT_BUS: `hps_ok = main_seen` (`nvram.sv:189`),
set by hello or an ack (`:264`); after an upload it waits for the ack of the new generation for `T_ACK` = 2 s of machine time (`:82-83`,
`:316-324`), the machine held in reset (`hold`, `:253`; `reset` `msx_system.sv:185`); `can_save` needs `valid`, set only after that load
(`:220`, `:329`). The words are `nvram_hps.sv:63-86`: `0x72` hello; `0x70` read: `'NV'`, `{gen, 3}`, per owner `{vd, kind}`, sectors,
CRC32 low, high, 16 words of the ID; `0x71` write: the mounted generation. Owners: 0 machine (`kind` 1, ID = machine ID, RTC/S1985/
Matsushita/SRAM), 1 and 2 slots A/B (`kind` 2 ROM with key = ROM CRC32, `kind` 3 firmware cartridge with ID = cart type;
`msx_system.sv:423-430`). A flash cartridge's image is 8 MiB + 1 sector (`nvram.sv:98`, `:105-106`).

**The app's `nv_service()`** (one function, its own mutex; called from a 1 ms poll with `when_frozen`, from the load wait of 4.2 and from
`media_flush`; it never waits for the others). `nvram_hps` acts only on `msx_clk` edges (`msx_system.sv:483`, `nvram_hps.sv:69-90`), so
`nv_service()` uses EXT only while STATUS `gate_open` is set; `gen` moves only on `load_rise`, which needs a running clock, so nothing is
missed meanwhile. The EXT port runs each command as `io_enable` high, its words, `io_enable` low, also when the app abandons it, so
`byte_cnt` is cleared before the next command (`nvram_hps.sv:72-77`).
1. Read `0x70`; when `gen` differs from the last acked one: for each owner with `kind != 0` derive the file in `saves/`:
   `<machine ID>.nv`; ROM: `<ROM file stem>-<CRC32>.sav`; firmware cartridge: `<cart ID>.sav` (`-B` added when both slots hold the same type).
2. Mount it in `msx_hps` at its `vd` with its size (0 when missing: nothing is loaded, `nvram.sv:322`; the file is created at the first
   write, `sectors` long), read-only when the medium is.
3. Write `0x71` with `gen`. Typical cost: one EXT read of ~62 words and three file opens, well under the 2 s.
4. Serve sector requests of `block_device_NV` (and FDD) through the sector buffer.
A late answer gives "not loaded" (`valid` stays 0, nothing saved) and a notice; S6 has it as a control.

**The save window (B2).** Every SRAM byte leaves through `nvram` -> backup channel -> `block_device_NV` -> `msx_hps`, all on `msx_clk`; the app
cannot read system memory (above `0x03FFFFFF`). Upstream saves when the OSD opens (`msx_system.sv:453` `save_dirty(!status[28] && osd_q[1])`)
or on `status[38]` (`save_all`, `:452`) — under our menu freeze `msx_clk` would stand still. So:
- The app writes SAVE with a kind (DIRTY or ALL) and a mode (AUTO or EXIT). On `msx_free` the window FSM sets `nv_win`: the gate opens
  under halt (3.3); it drives `osd_status` (DIRTY, `status[28]` held 0) or `status[38]` (ALL) for 3 advanced clocks (both latched on
  their edge, `nvram.sv:260-261`); "started" = `nv_busy` **high** at any advanced clock of the start limit (it may already be high,
  `:253`); then it waits for `nv_busy` low, closes (`nv_win` = 0) and toggles STATUS with the outcome (done / not started / cut).
- **AUTO** (autosave on menu open): start limit 64 clocks, whole window at most 5 s; cut or not started, the request stays latched in
  `nvram` and finishes when the machine runs again. The FDC being busy (`disk_ok = !disk_busy || disk_t == 0`, `nvram.sv:197,307-310`) is
  the usual "not started"; the CPU then runs those 64 clocks (~10 T states) under the frozen menu. Harmless.
- **EXIT** (`media_flush`): the machine is about to be let go, so the start limit is `T_DISK` (1 s of machine clocks, `nvram.sv:84`,
  counted only while the clock runs, `:282-283`) plus 64 clocks, and the window stays open until `nv_busy` falls; the app bounds the
  whole by `T_DISK` + the dirty images at the SD write rate, then answers the reason. Without this a machine frozen mid-disk-access keeps
  `fdc_busy` high (`msx_system.sv:454`), every short window advances `disk_t` by 64 of 21.5 M, and the base refuses the reset, reload,
  return or power-off (`engines.cc:55`; callers `boot.cc:501`, `engines.cc:185`, `power.cc:29`, `mediamounts.cc:1143`). Under EXIT the CPU
  may run until the disk access ends (at most `T_DISK`).
- The CPU is held by `nv_pause` (`nvram.sv:254` -> `cpu_held`, `msx_system.sv:373`) from the clock after the save starts. The VDP and sound
  run on during a window; the writer publishes nothing and the audio is silent while halted.
- **When:** the poll sees `CTX_MENU_OPEN` rise and sends DIRTY/AUTO when "Autosave SRAM" is on and STATUS `nv_dirty` is set (upstream's
  autosave on OSD open); the task "Save SRAM" sends ALL/AUTO; `media_flush` sends DIRTY/EXIT when `nv_dirty` is set and serves sectors until
  the toggle. `media_pending` answers `nv_dirty` (exact, so the 90 machines with an RTC show "Saving media..." only when something changed).
- Rejected: running `nvram`, `nvram_hps`, `blockDevMux` on `msx_free`. `nvram` reads device RAMs (`dev_q`, `nvram.sv:78-79`) and the backup
  channel through `system_memory`, which answer on `msx_clk`; moving it means patching devices too.
- Rejected before B: the base's sector-server media kind (`[sector_media]`, `coreapp/src/sectors.h`): at most `SEC_UNITS_MAX` = 3 units
  (`sectors.h:14`), and MSX needed 2 FDD + 3 NV. **Under B** the NV images are the app's (R2), and the 2 FDD units fit; the Amiga core
  serves three hard disks with it (MultiCore `cores/amiga/app/desc.toml:524`). Decided by WP-R4a: the DISK block is that link
  (`rtl/own/msx_secbuf.sv:22-35`), `desc.toml [sector_media]` with two units "DSK0/1" (media work 2026-12-21).

**Proof:** `cores/msx/sim/nv/` (WP10): `nvram` + `nvram_hps` + `blockDevMux` + `msx_hps` + EXT port + window FSM with a scripted app: load
after the ack, release only after `!nv_busy`; a save ALL under halt writes the image and `msx_clk` stops again after it; EXIT with the FDC
busy at the freeze completes; no EXT word is issued while `gate_open` is low; controls: window forced off (the save never ends under halt),
an ack after 2 s (nothing loaded) and EXIT with the AUTO limits (the FDC-busy save fails) must fail their checks. App host test: the EXT sequence, the names, `media_flush`.

---

## 5. P7-P14: what they demand of P1-P4

**Under B** (9.1): P7 is WP-R4a/WP-R4b (sector level; no `msx_hps` FDD path), the keyboard of P11 is WP-R3, P14 is out (Q-P14).

- **P6 cartridges:** cartridge types offered per slot by `msx_config.sv:49-79` (ROM, FDC, SCC, SCC+, FM-PAC, MegaSCC 1/2, MFRSD, GM2,
  MoonSound, MSX-MIDI, MegaRAM ASCII-8/16); in/out is decision 1 (8). Flash cartridges (`ASCII16X`, `KUC`) are ROM types from `vampier.db`:
  ch2 programs them and their save image is 8 MiB + 1 sector; the sector service and `saves/` must take that.
- **P7 disk:** FDD sectors through `msx_hps`; `.DSK` 720/360 KB; the app writes back after a write. A `.DSK` builder tool is part of WP-R4a (was WP12).
  WD2793 is tested with C-BIOS's disk ROM; TC8566AF by our Z80 program driving its registers (read ID, read and write a sector) in the
  machine bench, and with a Panasonic ROM on the board (S15).
- **P8 tape:** `tape.sv` reads the CAS region through `ddram.sv` at run time.
- **P9 picture:** frame buffer 576 x 576 (PAL's 288 visible lines doubled; NTSC uses 480 of it); V99 pixel every 2 clocks (`v99.sv:50`),
  TMS every 4 (`tms.sv:48`), so TMS pixels are doubled; interlace weaves its fields.
- **P10 sound:** `sound_mix` mixes; ours decimates and hands over (3.3).
- **P11 input:** events into `keyboard.sv`; C64 keys (`c64_keys`, the base's USB keyboard merged as C64 positions, `app_input.v`) through a
  table; the USB keyboard as raw key events through the app record `[rawkeys]` (SDK 0.6.6: `coreapp/src/rawkeys.h`, `tools/descrec.py:39`,
  `docs/upstream/multicore/core-app-guide.md:124,320`; MultiCore's Amiga core routes its whole USB keyboard this way). KANA on USB only (Q5).
- **P12:** `rtc[64:0]` from `wall_time`; RTC RAM through NV (4.5).
- **P13:** machine choice in F5; slots Cartridge 1/2, Disk A/B, Tape; "Persist medium mounts"; Reset; power cycle = a new index-1 download.
- **P14 savestates: out of both cores (Q-P14, 2026-12-18).** No upstream support; every stateful module would have needed a state path
  (patched copies with `.diff`), a VRAM port and a copy engine. The first build measured the state ports at +6,948 LUT (msx) and +9,206 LUT (msx2): too much for the part.

---

## 6. Fit strategy

### 6.1 Verdict (2026-12-18, measured: the variants and the lever run; the estimate of 2.4 is history)

**Decided 2026-12-18: option B** (section 8, decision 3): MSX1 (131 machines, core `msx`) and MSX2/2+ (121, core `msx2`) as two
bitstreams, R1-R4 in both where they apply, the no-loss levers N1 (fixed form), N2, N3 (rtl attribute), N4 WD, N7 (MSX1); N4 TC's "FM
command answers no data" and N5's two units are rules of R4's TC face, which replaces the vendored TC chain. L2 (one OPLL in MSX2/2+) is
part of B. Figures in k LUT against the 87 % line, low / middle [the rewrites' own range] / high, with N6:
- **MSX2/2+:** -2.2 / -0.7 [-1.6..+0.3] / +0.9; with L3 + L1 at the high end -0.4. Without N6 add 1.0 (-1.2 / +0.3 / +1.9). Against
  the 80 % line +0.2 / +1.7 / +3.2. Whole tiles 42, against 47 certain with N6 and 43 without (6.5.3).
- **MSX1** with R1-R3: -5.5 / -4.1 / -2.7, below the 80 % line at the middle (-1.7); without N6 -4.5 / -3.1 / -1.7. B gives it R4's WD
  face too (one disk path in both bitstreams), worth 0.7k-1.1k more (estimate, 6.5.3). 28 tiles.
- **First picture** (`msx`, turn 1 of milestone 1, 9.1): the whole MSX1 design as a dev build with the JTAG debug master, R1-R3,
  R4a's WD face and the cache: -4.5 / -3.1 / -1.7 (MSX1 without N6, above), the WD face's 0.7k-1.1k not counted. If it does not route,
  the turn's reports name where it pinches; no lossy lever.
- **N6 and L3 decided 2026-12-19 for `msx2`** (section 8): `features = "none"` and `NO_NET` in its `core.toml` (`make_variant.py`'s table);
  `msx` keeps the JTAG debug master and Ethernet. **L1 unused** (8, decision 9): `msx2` routes with two SCCs.
- **Measured in turn 4** (run 50482510598, `m1` 18a2506, all jobs green; the estimates above and below stay as history, they are not the
  present figures): `msx` (`bit-msx-0653b687814da857`): 25,778 LUT (79.1 %), 36 of 75 BRAM tiles, WNS +0.217 ns, 0 routing errors.
  `msx2` (`bit-msx2-3edab15a9e2e86e3`, N6 + L3, `N_SCC = 2`): 27,793 LUT (85.3 %; 29,158 after `opt_design`), 62.5 of 75 BRAM tiles,
  WNS +0.104 ns, 0 routing errors. So the 87 % line holds for both, `msx2` with 1.5k under it; the 80 % line does not hold for `msx2`.

The measured basis, as before the decision:

Low / middle / high = OOC-to-flat factor 0.92 / 0.96 / 1.00 with the shell +1.6k / 2.6k / 3.5k (6.5.1). Two lines: **87 %** = 15,214 LUT
beside our host, the largest flat design that ever routed on this part (a ceiling, not a target); **80 %** = 12,844, below which routing
is expected (6.5, 6.5.4 "What fits means"). "Over" is against the 87 % line; the 80 % line is 2.4k lower still.
- **Nothing fits as upstream wrote it** (6.5.1): `msx1` is 1.7k / 3.3k / 4.9k over, `msx2_wd` 4.4k / 6.2k / 7.9k, `msx2_tc` 6.6k / 8.4k /
  10.2k, `full` 8.8k / 10.8k / 12.7k. D2's condition is met by measurement.
- **The levers that lose nothing** (6.5.2): N1-N5 measured 1,168-1,776 OOC LUT, but N1 as measured breaks the flags of the block I/O
  instructions; its fixed form saves ~0.12k instead of 0.225k (estimate), so N1-N5 are ~1.06k-1.67k OOC. With N6 (JTAG debug master off
  in release builds, 1.0k flat and 4 RAMB18) that is 2.0k-2.6k flat: the low end of the 2.0k-3.1k estimated, like for like. After them
  `msx1` is 0.3k under / 1.3k over / 2.9k over, `msx2_wd` 2.5k / 4.2k / 5.9k over, `msx2_tc` 4.3k / 6.1k / 7.9k, `full` 6.3k / 8.2k / 10.0k.
- **Lossy levers** (6.5.2): `msx1` closes at the middle with L5 alone (flash cartridges, 0.1k), L1 + L3 + L4 (0.1k) or L7 alone (its disk,
  0.8k); at the high end with L1 + L3 + L4 + L5 (even) or L5 + L7 (0.8k). Every such set leaves MSX1 at 85-87 % of the part, 1.6k-2.3k
  above the 80 % line. No MSX2/2+ variant closes with them (`msx2_wd` at the middle with disk, flash and Ethernet out is even).
- **Block RAM:** with N3 MSX2/2+ and `full` need 47 whole tiles. N6 raises the certain figure beside the host from 43 to 47 (no tile
  spare), N6 + L3 to 51.
- **Every MSX2/2+ option needs step 4** (6.5.3). With R1-R4 at the middle of their estimates (no code), MSX2/2+ with both FDCs in one
  bitstream is 2.2k / 0.7k under and 0.9k over the 87 % line; at the middle point the rewrites' own range moves it from 1.6k under to
  0.3k over. So B fits at the middle if R1-R4 reach the middle of their estimates; at their low end it is 0.3k over. All 252 in one are 1.3k
  under / 0.3k over / 1.8k over. Every MSX2/2+ bitstream lies above the 80 % line at the middle. Splitting by machines does not replace
  step 4: the parts that make MSX2/2+ large (CPU, V99, loader, NV) are in every MSX2 machine.
- The options are 6.5.4: none dominates. R1 + R3 are shared by every option except A with lossy levers, so the choice can be taken in
  two steps with R1 and R3 measured first (6.5.4). Decision 3 was due then; decided: B (above).

### 6.2 Estimated core-side LUT per variant (P3 measures each, 2.5)

Budget: 15,214 (87.3 %, best ever routed) / 14,474 (85 %). Columns: low .. high of 2.4.

| Variant | Machines | Drops (against full) | Core side |
|---|---|---|---|
| `full` | 252 | | 19,400 .. 29,500 |
| `msx1` | 131 | V99, TC8566AF, one OPLL, RTC/S1985/Matsushita/Kanji12/rensha/reset status/mapper RAM; VRAM 16 KiB | 14,000 .. 20,800 |
| `msx2` | 121 | `vdp18` | 18,800 .. 28,500 |
| `msx2_wd` (+ no FDC) | 113 | `vdp18`, TC8566AF | 17,300 .. 25,500 |
| `msx2_wd_opll1` | 113 | + one OPLL | 16,200 .. 24,300 |
| `msx2_tc_opll1` | 8 | `vdp18`, WD279x controller, one OPLL | 17,000 .. 26,100 |
| `msx2_noopll` (MSX2 only) | 102 | `vdp18`, both OPLL (FM-PAC lost) | 16,600 .. 26,100 |

**Measured (OOC, release `bit-msx-54704fa4305b95bd`, commit `34ea086`, run 50223863251, `msx_top` alone, no WP3 shell, no `opt_design`; Vivado's combined LUT count).** Variants of `measure/variants.tcl`, each `N_OPLL = 1` except `full`:

| Variant | LUT | FF | RAMB36 | RAMB18 | DSP | Over the 15,214 (OOC only) |
|---|---|---|---|---|---|---|
| `full` (`N_OPLL = 2`, as built) | 24,381 | 14,840 | 36 | 17 | 9 | 9,167 |
| `msx1` (TMS, WD2793; no V99, TC8566AF, RTC, S1985, Matsushita/CIEL, Kanji12, rensha, MSX2 mapper RAM) | 16,630 | 9,988 | 20 | 8 | 9 | 1,416 |
| `msx2_wd` (V99, WD2793; no TMS, TC8566AF) | 19,613 | 12,132 | 36 | 13 | 9 | 4,399 |
| `msx2_tc` (V99, TC8566AF; no TMS, WD2793) | 21,918 | 12,746 | 36 | 13 | 9 | 6,704 |

Top blocks (LUT; the same block differs by a few LUT between variants): TV80a 2,835-3,084 (`msx_cpu` 2,845-3,093); `memory_upload` 3,928-4,152; TC8566AF 3,709-3,721; WD2793 1,515-1,532; `fdd` drive model 1,247-1,293; V99 2,139 (full) or 2,591 (TMS stubbed);
OPLL 913 (one) / 1,842 (two); `dev_scc` 919-928 (both SCC copies, ~460 each; `N_SCC = 2` in every variant); `nvram` 1,577-1,613.
The `full` run adds 3 LUT to the WP2 run (24,378): the patched copies changed no logic.

Block RAM tiles, counted with the host (17 RAMB36 + 15 RAMB18) and the shell (cache data 4 + writer 2 RAMB36, tags 1 RAMB18), RAMB36 + RAMB18 / 2 (a tile is one RAMB36 or two RAMB18): `full` 76, `msx1` 55, `msx2_wd` 74, `msx2_tc` 74 of 75, **if every RAMB18 pairs, also across host and core**.
Usable whole tiles beside the host: 75 - 17 = 58 minus the RAMB18 tiles: 43 if the host's 15 RAMB18 sit alone (certain), 50 if they pair. Without any pairing between host and core (core and shell RAMB18 only pair among themselves) `msx2_wd`/`msx2_tc` need 59 + 15 + 7 = 81.
The fit drawn from these numbers (shell, OOC-to-flat range, levers) is 6.5.

**Against the estimates above:** all three measured variants lie inside their low .. high ranges, near the middle of `msx2_wd_opll1` (16,200 .. 24,300 core side: 19,613 before the shell) and in the lower half of `msx2_tc_opll1`'s. What did not match:
- `msx1` has 20 RAMB36, not the 16 KiB-VRAM case of 1.3 item 3: without the patched VRAM depth the unused `vram_hi` is swept, so VRAM is 16 RAMB36 (`vram_lo`, 64 K x 8).
  Against the full set's 32, the depth patch (not built) brings VRAM to 4 RAMB36, a saving of 28 (6.4): 16 of them the measured `msx1` already shows, the patch adds 12.
  With host and shell: 55 tiles measured, 43 with the patch.
- Stubbing the TMS makes the V99 larger by 452 LUT (2,139 -> 2,591), all of it in `VDP_i`'s own logic (5 -> 462; its sub-blocks within 15 LUT). The TMS row is 584 LUT; removing it saves ~130-150 net.

### 6.3 The ladder

Order: measure, then cuts that lose nothing, then cuts that lose a feature, then splits; each step re-measured; each feature cut and each
split one question to Alex with the numbers.
0. **Measure** (WP4): the variants of 6.2 are measured (2026-12-18); the lever run of 6.5.2 is measured (2026-12-18, 6.5.2 "Measured").
1. **No loss (my decisions, patched copies):** N1-N5 and N7 of 6.5.2 (N1 in its fixed form with the M1 copy, N3 as the rtl attribute,
   N4 TC with the FM reply: 6.5.2 "Adoption"); `eseRam` stubbed (done in 1.3).
2. **Levers for Alex, one at a time:** N6 (JTAG debug master off in release builds: nothing lost for the user, but no JTAG debugging of
   the release build, 6.5.4) and L1-L7 of 6.5.2 (`N_SCC = 1`,
   `N_OPLL = 1`, `NO_NET`, cassette, flash cartridges, keyboard character mode, disk).
3. **Splits (Alex):** by generation (MSX1 | MSX2/2+), by FDC type inside MSX2/2+; measured, they do not reach MSX2/2+ without step 4 (6.1).
4. **Our own implementations of upstream parts** (6.5.3), or machines left out. Alex's (6.5.4).

The "smallest set covering all 252" of the first version (three bitstreams at the low end of the estimates) is superseded by 6.5.

### 6.4 What a split costs

**Under B** the split is planned in 9.4 (two core ids, a generated copy, the machine table split, what the app does across them). The
points below are the analysis it starts from.

- `tools/build_core.sh` stages only `cores/<id>/` (`:58`), one `core.toml` per id: a second bitstream is a second core id with its own
  copy of the vendored tree, or an upstream feature (section 12). Fallback inside the fork: `cores/msx/app/tools/make_variant.py` generates
  `cores/msx1/` etc. from `cores/msx/`, committed, and S1 checks the copies equal.
- The user sees one core per bitstream in the host menu (MSX1, MSX2 ...), each listing its machines, unless MultiCore adds a switch from
  one core's app to another core's bitstream (section 12). The app is the same code with a variant filter.
- An MSX1 variant uses the patched VRAM depth (1.3): 28 RAMB36 fewer than the full set, 12 fewer than the measured `msx1` (6.2).

### 6.5 Fit after the first measurement (2026-12-18)

**Inputs.** The OOC tables of 6.2, read from the per-hierarchy tables in `utilization.rpt` of `bit-msx-54704fa4305b95bd` (run 50223863251).
The budget is the headroom to the best routed total: 15,214 LUT = 28,450 - 13,236. The 28,450 is MultiCore's C128 flat build (T113 task 5,
`b_r6`): 28,451 LUT = 87.27 %, 73 of 75 tiles, WNS +0.039, host overlay stubbed. Its core and glue put 17,034 LUT beside an 11,417 host
(T142 §1). It is one build: WNS +0.039 ns on the first pass, the overlay stubbed to free block RAM, never run on the board. Our host +
example is 13,236 (step 1), with the menu overlay. Above ~80 % (26,080, i.e. 12,844 beside our host) routing depends on the build
(c64u-gateware §2; fpga-gateware skill: the host pblock routed at 81.5 % once and not after a 10-line change); that is a pblock, so for a flat design
the line is an analogy, not a measurement. So 15,214 is a ceiling, not a target, and both lines are given (6.5.4 "What fits means").

#### 6.5.1 The gap per variant

Core side = OOC x f + shell.

**f (OOC to flat): 0.92-1.00.**
- Down: the flat flow runs `opt_design`, which removed 969 cells of host + example (Retarget 309, Sweep 660, `vivado.log`). It absorbs
  part of `msx_top`'s 1,655 LUT1, and it sweeps the outputs layer2 leaves open (`cpu_acc_start`, `cpu_mem_free`, LEDs).
- Up: in the flat design `msx_top`'s inputs come from registers, not constants, so little more propagates. Placement replicates drivers.
  The OOC figure is already Vivado's combined count (28,841 LUT primitives counted as 24,381).
- The review's 0.92-0.98 lies inside this range. I keep 1.00 as the upper end because nothing measured excludes it.

**Shell, net of the example's layer2 it replaces: +1.6k-3.5k (middle 2.6k).** Design 2.4 had 1.5k-2.5k, the review 2.0k-3.5k; the first
version of this table +1.4k-3.6k with the layer2 unmeasured.

| Part (WP) | Holds | LUT | Basis |
|---|---|---|---|
| clock, gate, registers, JTAG read (3a) | MMCM, BUFGCE, `run`; STATUS, download, EXT port with framing and readback FIFO, save window FSM, `info` latch, statistics counters. Under B (9.5): no EXT port, save window or `info`; instead the status word with its commit, the KEY event, the loader page's forward, the halt acknowledge and the `msx_clk` counter (range kept) | 650-1,000 | `nes_regs` 613 (MultiCore T95 §5.17); `msx_regs.v` 193 + `msx_jrd.v` 98 lines today |
| DDR2 (3b, 7) | hub with 4 clients and the `c_en` gap 200-350; 16 KiB 2-way cache with ch1-ch3 300-550; write queue with combining and gray FIFO 250-450; staging adapter 150-300 | 900-1,650 | `nes_mem` 392 (a simpler cache, T95) |
| writer (3c) | 576 x 576 RGB565, TMS doubling, interlace | 250-450 | `nes_pixw` 235; `msx_pixw.v` 215 lines |
| audio (3c) | hold, silence under halt | 50-150 | `nes_audio` 57 |
| input (3c) | events into `keyboard.sv`, joysticks, mouse | 150-400 | |
| sector service (3c) | `blockDevMux`'s hps side, 2 FDD + 3 NV, sector buffer as a hub client | 250-500 | |
| the example's layer2 it replaces | regs, pixw, dots, video, jrd, clk_load (681 lines) | -631 | measured after routing (lever run, 6.5.2): `msx_jrd` 226, `msx_pixw` 169 (+2 RAMB36, 2 DSP), `msx_video` 140 (`msx_dots` 128), own 47, `msx_regs` 47, clock loads 3 |
| **net** | gross 2,250..4,150 | **+1,619..3,519** | |

Block RAM of the shell: cache data 4 RAMB36 and writer 2 RAMB36, tags 1 RAMB18.

**LUT.** Low = f 0.92 with shell 1,619; middle = 0.96 with 2,569; high = 1.00 with 3,519. The bases as upstream wrote them (the levers: 6.5.2):

| Variant | OOC | Core side low / middle / high | Over 15,214: low / middle / high |
|---|---|---|---|
| `full` | 24,381 | 24,050 / 25,975 / 27,900 | 8,836 / 10,761 / 12,686 |
| `msx1` | 16,630 | 16,919 / 18,534 / 20,149 | 1,705 / 3,320 / 4,935 |
| `msx2_wd` | 19,613 | 19,663 / 21,397 / 23,132 | 4,449 / 6,183 / 7,918 |
| `msx2_tc` | 21,918 | 21,784 / 23,610 / 25,437 | 6,570 / 8,396 / 10,223 |

Against the 80 % line, add 2,370 to each "over". A host switch (N6, L3) moves both lines by the same amount, so the 2,370 holds.

**Block RAM, whole tiles beside the host.** 75 - 17 RAMB36 = 58 tiles. The host's 15 RAMB18 take 15 of them if each sits alone, leaving
**43 (certain)**, or 8 if they pair, leaving **50**. Two core RAMB18 share one tile (if the placer does not pair them, our own XDC can,
by LOC; the host's RAMB18 move with every build, so a pair across host and core is not certain). As upstream wrote them (after N3 and
the host switches: 6.5.2 "After the measured levers"):

| Variant | RAMB36 (core + shell) | RAMB18 (core + tags) -> tiles | Tiles | Against 43 / 50 |
|---|---|---|---|---|
| `full` | 36 + 6 = 42 | 18 -> 9 | 51 | 8 over / 1 over |
| `msx1` | 20 + 6 = 26 | 9 -> 5 | 31 | 12 spare / 19 spare |
| `msx2_wd`, `msx2_tc` | 42 | 14 -> 7 | 49 | 6 over / 1 spare |

#### 6.5.2 The levers

Savings are LUT per variant (`-` = less). Estimates name their basis; the lever run below measures each one.

**No loss for the user:**

| # | Lever (how) | `msx1` | `msx2_wd` | `msx2_tc` | `full` | Cost |
|---|---|---|---|---|---|---|
| N1 | `TV80_Reg` as a RAM: patched `tv80_reg.sv` without `DIRSet`/`DIR`/`DOR`, one write port and three reads, 8 RAM32M. What keeps the 128 FF today is the all-pairs read `DOR` (`tv80_reg.sv:101-102`), not the all-pairs load: that is `DIRSet` = `swap` (`msx_cpu.sv:226,307`), which never fires with the S1990 stub's `r800 = 0` (`rtl/stub/dev_s1990.sv:14`). `DOR` is live: TV80 copies BC, HL and IX/IY out of it at every M1 (`rtl/patched/tv80.sv:839-841`) for the flags of INI/IND/OUTI/OUTD and their repeats (`:796-813`, into F at `:711-712`) and for MEMPTR (`:743,767-786`). **Fixed form:** a second set of 8 RAM32M (32 LUTRAM) on the same write port whose three read ports give BC, HL and IX/IY (addresses by `Alternate`, `XY_State`) for that copy | as measured -225, **with function lost** (`DOR = '0`: after every INI/OUTI Z = 0, S = 1; an OUTI / JR NZ loop never ends). Fixed form ~-120 (estimate: -225 + 76 + 32, below) | same | same | same | none for the user in the fixed form. P14 reads the registers through the RAMs' read ports while the CPU is stopped |
| N2 | R800 out: patched `msx_cpu.sv` with `TV80a #(.R800_MULU(0))` and `.R800_mode(1'b0)` (`msx_cpu.sv:274-276`). This removes the MULUB/MULUW decode (`tv80_mcode.sv:2046,2066`), the 16 x 4 multiply-add (`tv80.sv:863-889`) and the R800 branches (`tv80.sv:555,566,805,831`) | -100..300 (estimate) | same | same | same | none: every in-scope CPU is a Z80 (2.2) |
| N3 | `rom_style = "distributed"` as an attribute in patched copies of `IKAOPLL_op.v` and `jt49_exp.v` (an XDC property matched no cell in the lever run): `IKAOPLL_logsinrom`/`IKAOPLL_exprom` (`IKAOPLL_op.v:277,325`: case ROMs of 32 x 46 and 32 x 48, 2 RAMB18 each today) and `jt49_exp` (128 x 8) | +60..120, -5 RAMB18 | same | same | +110..220, -9 RAMB18 | none |
| N4 | MFM only in the disk chain. WD: `fdc.sv:56` `.density(...)` tied to MFM (patched copy, one line). No in-scope definition sets `density` (`deviceParams.json`: default 0 = MFM; none of the XMLs names it), so the WD's `fmdem` (348) and the drive's `dem_fm` (355) and `mod_fm` (32) are dead logic Vivado cannot see. TC: the patched `tc8566af.sv` answers an FM command (MF = 0) with "no data", as a real drive does on an MFM disk; then its `FMD` (477) and the drive's FM path go | -650..800 | -650..800 | -750..950 | -1,100..1,300 | none: a `.DSK` holds sectors, no density (`fdd.sv:62-68`). The drive model makes FM sectors from it only because it is asked (`receive.sv:65-69`); a real MFM disk would not answer |
| N5 | TC with two head-seek units: `hds2`, `hds3` (`tc8566af.sv:4279,4300`, 195 + 205 LUT) out. As built (`measure/lever/tc8566af.sv.diff`), `readyv` stays as upstream has it (`{4{READYn}}`, `msx/devices/tc8566af.sv:131`) and a seek on unit 2 or 3 ends with a seek error (`seek_errv = 1`) | | | -350..400 | -350..400 | none: one drive model serves two drives (`fdd.sv` `sel = FDD_bus.USEL`); S15 shows that the Panasonic disk ROM never addresses US 2/3 |
| N6 | JTAG debug master off in release builds: `core.toml` `features` non-empty without `jtag`, e.g. `"none"` (an empty `features` means the default `jtag`, `build_core.tcl:36-37`; `top.v:1229-1244`) | -690..734 | same | same | same | none for the user. Board debugging (trxdbg console, statistics, `msx_jrd`) only in dev builds. MultiCore measured `jtag_dbg` 692-696 + `rv_dbg` 38 (T140, T164). Probably also -4 RAMB18: `con_ring` has no other reader (`top.v:1172,1240,1249`) |
| N7 | VRAM 16 KiB (1.3 item 3) | 0, -12 RAMB36 | | | | none; not needed (block RAM is not MSX1's limit) |
| N8 | 8 KiB direct-mapped cache (2.4) | -2 RAMB36 | same | same | same | more misses (held share); no function lost |

Estimated before the run: N1-N6 together, net of N3, `msx1` and `msx2_wd` -2.0k..2.6k, `msx2_tc` -2.4k..3.1k, `full` -2.7k..3.5k.
Measured: N1-N5 -1,168 (`msx2_wd`) .. -1,776 (`full`) OOC with N1 as built; with N1 fixed ~-1,060 .. -1,668. N6 ~-1.0k flat (below).

**With a loss (Alex, one at a time):**

| # | Lever | Saving | What is lost |
|---|---|---|---|
| L1 | `N_SCC = 1` (define `MSX_V_SCC1`; `N_SCC` 0..2, `msx_package.sv:638`, `scc.sv:56`) | -440..470 (one `scc_wave` 454-465) | two SCC-class cartridges (SCC, SCC+, MegaSCC) sounding at once in slots A and B |
| L2 | `N_OPLL = 1` (already in the three variants and in every split MSX2/2+ bitstream of 6.5.4) | `full` -~920; -4 RAMB18 only without N3 (with N3 the OPLL ROMs are LUTs) | FM-PAC together with a built-in MSX-MUSIC (the 15 MSX2+ with OPLL) |
| L3 | `NO_NET`: `core.toml` `defs` (`top.v:126-134,780-825,1260-1268`; `ultimate_sys.vhd:637`) | -~730 (T164), -4 RAMB18 (`g_eth` FIFOs and table, `pkh`: flat `vivado.log` block RAM map) | wired Ethernet, and what the base serves over it, while the MSX core runs |
| L4 | cassette out | -250..400 (`tape` 195, `ddram` 60, the adapter's tape part) | P8 |
| L5 | flash cartridges out | -~600 (`flash` 596) | ASCII16X/KUC flash types (changes decision 1) |
| L6 | keyboard character mode out | -~400, -2 RAMB36 | typing by character; without that loss as R3 (6.5.3) |
| L7 | disk out (MSX2/2+) | `msx2_wd` -~2.8k (`dev_FDC` + `fdd`) | the disk drive, the main medium of European MSX2 software |

The savings in the two tables above are the estimates before the run; the measured figures and what follows from them are below
("Measured", "After the measured levers").

**The lever run (built and measured 2026-12-18; the plan as written before the run).**
- `measure/variants.tcl` gains an optional fifth field: XDC files that `build.tcl` reads with `read_xdc` before `synth_design`.
- `rtl/msx_package.sv` gains `MSX_V_SCC1` (its `.diff` grows; `sim/lint.sh` checks that the define reaches the package).
- New `measure/lever/`: `tv80_reg.sv` (N1), `msx_cpu.sv` (N2), `rom_style.xdc` (N3), `fdc.sv` (N4 WD), `tc8566af.sv` (N4 TC + N5).
  Each is the vendored or patched file with only the lever's change.
- New `measure/stub/`: idle `tape`, `flash`, `keyboard` (all keys up), `fdd`.
- In the table below, `+tms` means `tms.sv` is left out and `measure/stub/dev_tms.sv` is added, as `msx2_wd` already does. Defines
  `MSX_V_OPLL1 MSX_V_NO_TC` unless named.

| Variant | Left out -> added | Measures |
|---|---|---|
| `msx2_wd_reg` | `+tms`; `peripheral/CPU/tv80_reg.sv` -> `lever/tv80_reg.sv` | N1 |
| `msx2_wd_r800` | `+tms`; `msx_cpu.sv` -> `lever/msx_cpu.sv` | N2 |
| `msx2_wd_rom` | `+tms`; XDC `lever/rom_style.xdc` | N3 (RAMB18 13 -> 8) |
| `msx2_wd_mfm` | `+tms`; `msx/devices/fdc.sv` -> `lever/fdc.sv` | N4 WD |
| `msx2_tc_tc2` | (`MSX_V_OPLL1`) `+tms`, `wd2793.sv` -> `stub/dev_WD2793.sv`; `rtl/patched/tc8566af.sv` -> `lever/tc8566af.sv` | N4 TC + N5 |
| `msx1_nl`, `msx2_wd_nl`, `msx2_tc_nl`, `full_nl` | each base with every no-loss lever that applies (N1-N5) | the bases after the no-loss levers, with their interactions |
| `msx2_wd_scc1` | `+tms`; define `MSX_V_SCC1` | L1 |
| `msx2_wd_notape`, `msx2_wd_noflash` | `+tms`; `tape.sv` / `flash.sv` -> stub | L4, L5 |
| `msx2_wd_kbd` | `+tms`; `keyboard.sv` -> stub | L6, and the upper bound of R3 |
| `msx2_wd_nodisk` | `+tms`; `wd2793.sv`, `fdd.sv` -> stubs | L7 |

- 14 variants of about 2 min each: about 30 min more.
- In the same run, `core.toml` `features = ""` and `defs = "NO_NET"`. These are key fields, so the flat total against 13,236 gives
  N6 + L3 together; MultiCore's figures give the split. The setting is reverted in the next push. That run's pre-release `.cor` has no
  JTAG and no Ethernet; `core_round` must stay green. (Built otherwise: three extra synthesis passes, 2.5; `features = ""` would not
  have switched JTAG off.)
- `build.tcl` also appends the flat design's `report_utilization -hierarchical -hierarchical_depth 4` to `utilization.rpt`. That gives the
  host's own blocks and the example's layer2, which the shell estimate above nets out.
- `memory_upload`, `nvram` and the disk rewrite (6.5.3) cannot be measured by a stub: constant tables or idle device ports would collapse
  logic downstream and overstate the saving. Their figures come from their own rows.

**Measured (OOC, release `bit-msx-a52f6a4a052852f6`, 2026-12-18; run 50237961125, commit `6c9b889`).** `msx_top` alone, no shell, Vivado's combined LUT count. Run 50231085861 (`bit-msx-eec52120e5577abf`) gave the same figures except N3.

| Variant | what | LUT | FF | RAMB36 | RAMB18 | DSP | base | dLUT | dRAMB36 | dRAMB18 |
|---|---|---|---|---|---|---|---|---|---|---|
| `full` | base | 24,381 | 14,840 | 36 | 17 | 9 | | | | |
| `msx1` | base | 16,630 | 9,988 | 20 | 8 | 9 | | | | |
| `msx2_wd` | base | 19,613 | 12,132 | 36 | 13 | 9 | | | | |
| `msx2_tc` | base | 21,918 | 12,746 | 36 | 13 | 9 | | | | |
| `msx2_wd_reg` | N1 TV80_Reg as RAM | 19,388 | 11,960 | 36 | 13 | 9 | `msx2_wd` | -225 | +0 | +0 |
| `msx2_wd_r800` | N2 R800 out | 19,494 | 12,077 | 36 | 13 | 9 | `msx2_wd` | -119 | +0 | +0 |
| `msx2_wd_rom` | N3 XDC (matched no cell: no effect) | 19,592 | 12,132 | 36 | 13 | 9 | `msx2_wd` | -21 | +0 | +0 |
| `msx2_wd_rom_rtl` | N3 rom_style attribute in rtl | 19,695 | 12,230 | 36 | 8 | 9 | `msx2_wd` | +82 | +0 | -5 |
| `msx2_wd_mfm` | N4 WD, MFM only | 18,802 | 11,702 | 36 | 13 | 9 | `msx2_wd` | -811 | +0 | +0 |
| `msx2_tc_tc2` | N4 TC + N5 (MF = 1, hds2/3 out) | 20,838 | 12,244 | 36 | 13 | 9 | `msx2_tc` | -1,080 | +0 | +0 |
| `msx1_nl` | N1-N4 + N3(rtl) | 15,457 | 9,422 | 20 | 3 | 9 | `msx1` | -1,173 | +0 | -5 |
| `msx2_wd_nl` | N1-N4 + N3(rtl) | 18,445 | 11,567 | 36 | 8 | 9 | `msx2_wd` | -1,168 | +0 | -5 |
| `msx2_tc_nl` | N1-N5 + N3(rtl) | 20,479 | 12,109 | 36 | 8 | 9 | `msx2_tc` | -1,439 | +0 | -5 |
| `full_nl` | N1-N5 + N3(rtl) | 22,605 | 14,086 | 36 | 8 | 9 | `full` | -1,776 | +0 | -9 |
| `msx2_wd_scc1` | L1 N_SCC = 1 | 19,060 | 11,689 | 36 | 13 | 9 | `msx2_wd` | -553 | +0 | +0 |
| `msx2_wd_notape` | L4 no cassette | 19,404 | 11,958 | 36 | 13 | 9 | `msx2_wd` | -209 | +0 | +0 |
| `msx2_wd_noflash` | L5 no flash | 18,046 | 11,792 | 36 | 13 | 9 | `msx2_wd` | -1,567 | +0 | +0 |
| `msx2_wd_kbd` | L6 keyboard stubbed | 18,977 | 11,656 | 34 | 11 | 9 | `msx2_wd` | -636 | -2 | -2 |
| `msx2_wd_nodisk` | L7 no disk (WD2793 + fdd stubbed) | 16,663 | 10,418 | 34 | 13 | 9 | `msx2_wd` | -2,950 | -2 | +0 |

- N3 by XDC measured nothing: `get_cells` found no cell (Common 17-55, after Designutils 20-1307 in the first run); the attribute in `IKAOPLL_op.v`/`jt49_exp.v` gives RAMB18 -5, LUT +82.
- N1 is -225, not -700..780, and as measured it removes function (the N1 row). In `msx2_wd_reg` against `msx2_wd`: `TV80_Reg` 809 LUT
  and 128 FF -> 680 LUT (648 + 32 LUTRAM) and 0 FF; TV80's own logic 2,233 -> 2,157 LUT and 466 -> 422 FF: the M1 copy of BC/HL/IX/IY
  and what it feeds (block I/O flags, MEMPTR) folded away, 76 LUT and 44 FF of the 225. With N2 as well (`_nl`) `TV80_Reg` is 423-431
  (391-399 + 32 LUTRAM). The fixed form brings the 76 back and adds 32 LUTRAM: ~-117, so every `_nl` base below is +108 OOC (estimate;
  in the combined runs N1 and N2 interact, the CPU is -406 against -284 for the two single levers, so N1's share there is not exactly
  -225; WP5 measures the fixed form). N4 WD -811 (est. 650-800), TC with N5 -1,080 (est. 1,100-1,350). The sums of the single levers on `msx2_wd` (-225 -119 +82 -811 = -1,073) and the combined `msx2_wd_nl` (-1,168) differ by 95.
- L5 -1,567 (est. ~600): the stub holds `flash_bus.data_valid` at 0 and `sdram_req` at 0, so what they feed collapses too. L1 -553 (est. 440-470), L4 -209 (est. 250-400), L6 -636 and -2 RAMB36, -2 RAMB18, L7 -2,950 and -2 RAMB36. What the stubs stand for is under "Lossy levers, realistic" below.
- The `_nl` runs leave the bases at `msx1_nl` 15,457, `msx2_wd_nl` 18,445, `msx2_tc_nl` 20,479, `full_nl` 22,605 OOC LUT, and 8 RAMB18
  (`msx1_nl` 3). With N1 in its fixed form (+108): **15,565, 18,553, 20,587, 22,713** (used from here on).

| Host top (flat design, synthesis only, before `opt_design`; example layer2 as the MSX picture path) | LUT | FF | RAMB36 | RAMB18 | DSP | tiles | dLUT | dRAMB18 |
|---|---|---|---|---|---|---|---|---|
| as published (`features = "jtag"`) | 14,051 | 17,829 | 19 | 15 | 35 | 26.5 | | |
| no JTAG debug master (N6; `features = "none"`) | 12,990 | 16,624 | 19 | 11 | 35 | 24.5 | -1,061 | -4 |
| `NO_NET` (L3) | 13,364 | 16,842 | 19 | 11 | 34 | 24.5 | -687 | -4 |
| both | 12,287 | 15,684 | 19 | 7 | 34 | 22.5 | -1,764 | -8 |

The published flat design after `opt_design` and routing is 13,236 LUT (`report_utilization`, depth 4; the 14,051 above is the synthesis count of the same design: `opt_design` takes ~800 off). In it: `ultimate_sys` 4,750, `hdmi_out` 4,485, `ddr2_ctrl` 776, `jtag_dbg` 665, **`layer2` (the example's, which the shell replaces) 631**, `c64u_keyboard` 293, `mig_arb` 257, `trx_tone` 222, `rmii_transceiver` 137, `con_ring` 121 (+4 RAMB18). In synthesis without JTAG, `con_ring` is 18 LUT (121 with it) and `layer2` 561 (641; its JTAG read sees constants).
- N6 measured -1,061 LUT (est. 690-734) and -4 RAMB18; L3 -687 (est. ~730) and -4 RAMB18, as estimated. Together -1,764 and -8 RAMB18. `features = ""` would not have switched JTAG off: empty means the default `jtag` (`tools/build_core.tcl:36-37`).
- The example's `layer2` is 631 LUT after routing, inside the -500..-900 the shell estimate nets out; 6.5.1 now nets out 631.

**Host switches at the flat count.** The switch figures are synthesis counts (14,051 before `opt_design`), the budget is the routed count
(13,236): `opt_design` takes 815, 5.8 %. Proportionally N6 is -1.0k and L3 -0.65k. The blocks they remove lose less than that in
`opt_design` (`jtag_dbg` 674 -> 665, `con_ring` 121 -> 121, `rmii_transceiver` 138 -> 137; `pktport_host` 42 -> 23; the loss sits in
the top glue 319 -> 41, `ultimate_sys` and `hdmi_out`), so the flat savings are N6 -1.0k..-1.06k and L3 -0.65k..-0.69k. Used below:
-1.0k and -0.65k, at every point of the range. 80 of N6's 1,061 is the example layer2's JTAG read (641 -> 561); our shell's `msx_jrd`
sees the same constants, so the figure carries over.

**Adoption (what WP5 builds from the lever copies).**
- N2, N4 WD, N5: as measured. N4 WD ties a pin no in-scope definition sets (`fdc.sv:56`), so it changes no behaviour.
- **N1 is not adoptable as measured** (the N1 row): its fixed form keeps the M1 copy of BC/HL/IX/IY through a second RAM32M set. The CPU
  bench gets two checks: an OUTI / JR NZ loop that ends, and the flags of INI/IND/OUTI/OUTD and their repeats against openMSX
  (`CPUCore` BLOCK_IN/BLOCK_OUT); a control with the copy tied to 0 must fail them.
- N3: the attribute in patched copies of `IKAOPLL_op.v` and `jt49_exp.v` (with `.diff`); the XDC is dropped. -5 RAMB18 for +82 LUT
  (`msx2_wd`), -9 RAMB18 in `full`.
- **N4 TC is not adoptable as measured.** The lever forces `MF` to 1 in every command (`measure/lever/tc8566af.sv.diff`), so an FM
  command reads the image as MFM and returns the data. Upstream returns the data too, FM-modulated
  (`peripheral/FDC/TC8566AF/tc8566af.sv:4518` `mfm = MF`, `msx/devices/tc8566af.sv:104` `FDD_bus.MFM`, `receive.sv:65-69`). A real drive
  with an MFM disk ends the command after two index holes with IC = 01 and MA. N4 counts as "no loss" only because it does what the real
  drive does; the lever does what neither the drive nor upstream does. For reads that succeed it is no regression against upstream: the
  bytes are the same. It is still a gap, and it has to be closed before adoption.
  Fix: latch the command's MF bit in a register of its own that only blocks the ID-mark match (`es_IAM0`,
  `rtl/patched/tc8566af.sv:1301` and the same state of the other commands). The internal MF stays 1, so every FM branch still folds, and
  the existing two-index-hole timeout (`:1236-1256`, `sIC <= 2'b01`, `sMA`) answers. A few LUT; WP5 measures it, and until then
  `msx2_tc_nl` and `full_nl` are low by that much. FORMAT A TRACK with MF = 0 then writes MFM: a `.DSK` holds no density. So an FM
  read of a track the program has just formatted in FM is refused, where a real drive reads it: rare, a known difference recorded in the
  TC bench.
- N6: `features` non-empty without `jtag` (`"none"`); decided 2026-12-19 for `msx2`, `msx` keeps `jtag` (section 8). Without the
  debug master `pins.xdc:180` finds no `dbg/bscan/TCK`, so `jtag_tck` does not exist and the `set_clock_groups` naming it (`:181-190`) is
  dropped whole (three critical warnings `[Vivado 12-4739]` a synthesis; MultiCore T164 run 1119: one empty group, every crossing timed,
  WNS -6.155 ns). `cores/msx/build.tcl` (`msx_clock_groups`) reads the same command again without the `jtag_tck` line before such a
  synthesis: the warnings are expected, the groups hold.

**Lossy levers, realistic.** What each measured figure stands for, in OOC LUT on `msx2_wd`; in the flat design x f, except L3.

| # | Measured | What the figure stands for | Used below | After R1-R3 |
|---|---|---|---|---|
| L1 | -553 (the define) | exact: one `scc` (928 -> 445) and the CPU's share | -553 | same |
| L3 | -687 synthesis, -4 RAMB18 (host) | flat -0.65k..-0.69k (above) | -650 flat | same |
| L4 | -209 (`cass` 195) | the core part; the shell's tape part is not in it | -209 | same |
| L5 | -1,567 | **the saving, not only a bound**: every block that shrank is flash-only. `flash` 596; `memory_upload` -499 and `nvram` -504 are the flash write addressing, not tables: `memory_upload` keeps its 2,092 FF and 216 LUTRAM (`ram_flash` stays), `nvram` loses only 26 FF. What goes: `fl_we_q`/`fl_addr_q` (28 FF) and the four `fl_off`/`fl_chip`/`fl_hit`/`fl_blk` paths (`nvram.sv:111-127`), the `fl_map` set decode (`:278-281`); Vivado books part of it under `memory_upload`, whose `flash_area` registers the comparators read. All of it is fed only by the flash engine's write (`fl_we`/`fl_addr` = `flash_req`/`flash_addr`, `msx_system.sv:463-465`). `fl_map` stays, as it is also loaded from the saved image (`nvram.sv:447`). CPU and slots -50. A build without flash types removes more (the ascii16x/kuc mappers, `fl_map`, the NV flash image), so ~1.5k is not optimistic | -1,500 | ~-600: R1 and R2 replace the loader's and the NV side's flash parts anyway |
| L6 | -636, -2 RAMB36, -2 RAMB18 (whole keyboard stubbed) | an upper bound. Character mode alone is `pc_rom` (2 RAMB36), `chr_ram` (1 RAMB18) and the search and typing states of `msx_key`'s 346 own LUT; the positional path (`kbd_ram`, the event FIFO, `row_pos`: `keyboard.sv:40,73,109,216,394`) stays | ~-400, -2 RAMB36, -1 RAMB18 (estimate from the rows) | 0: R3 removes the same blocks and loses nothing, so L6 is never the better choice |
| L7 | -2,950, -2 RAMB36 (on the base) | after N4 less: N4's -811 lies inside the WD chain (`msx2_wd_nl`: WD2793 1,055 + `fdd` 882) | -2,139 (WD); the TC chain is 3,925 (`msx2_tc_nl`) | -2.0k (R1 takes the loader's 160) |

**After the measured levers** (N1 fixed, N2-N5 OOC; N6 -1.0k flat; f and shell of 6.5.1; over (+) or under (-) the 87 % line).

| Variant | OOC `_nl` measured -> with N1 fixed | Core side low / middle / high | Over 15,214 with N6: low / middle / high | Over the 80 % line |
|---|---|---|---|---|
| `msx1` | 15,457 -> 15,565 | 15,939 / 17,511 / 19,084 | -275 / 1,297 / 2,870 | 2,095 / 3,667 / 5,240 |
| `msx2_wd` | 18,445 -> 18,553 | 18,688 / 20,380 / 22,072 | 2,474 / 4,166 / 5,858 | 4,844 / 6,536 / 8,228 |
| `msx2_tc` | 20,479 -> 20,587 | 20,559 / 22,333 / 24,106 | 4,345 / 6,119 / 7,892 | 6,715 / 8,489 / 10,262 |
| `full` | 22,605 -> 22,713 | 22,515 / 24,373 / 26,232 | 6,301 / 8,159 / 10,018 | 8,671 / 10,529 / 12,388 |

Arithmetic: core side = OOC x f + shell (e.g. `msx1` low 15,565 x 0.92 + 1,619 = 15,939); over = core side - 15,214 - 1,000 (N6);
the 80 % line is 2,370 lower. Without N6 add 1,000 to every "over".

**Minimal lossy sets** (fewest levers that reach the 87 % line; L1-L7 as "Used below"; in brackets what is left under it):

| Variant | Middle | High |
|---|---|---|
| `msx1` | L7 alone (0.76k; the disk), L5 alone (0.14k), or L1 + L3 + L4 (0.08k) | L5 + L7 (0.77k), or L1 + L3 + L4 + L5 (0.04k: even); L3 + L7 is 0.08k over |
| `msx2_wd` | L7 + L5 + L3 (0.02k over: even) | none: L1 and L3-L7 together leave 0.4k over |
| `msx2_tc` | none: the small levers leave 2.9k; without its disk it is the disk-less MSX2/2+ of `msx2_wd` + L7 | none |
| `full` | none short of both disk controllers and every small lever | none |

**Block RAM, whole tiles** (tile = one RAMB36 or two RAMB18; core and shell RAMB18 pair among themselves, host RAMB18 alone for
"certain").
- Beside the host: 75 - 17 RAMB36 = 58. Host RAMB18 15 as published: 58 - 15 = **43 certain** (58 - 8 = 50 if they pair). With N6
  11: **47** (52). With N6 + L3 7: **51** (54).
- Core + shell, MSX2/2+ and `full`: RAMB36 36 + 6 = 42; RAMB18 13 + 1 = 14 -> 7 tiles, **49**. With N3: 8 + 1 = 9 -> 5 tiles (the ninth
  takes a tile alone), **47**: N3 saves 2 whole tiles here and 4 in `full` (18 -> 9 RAMB18) for +82 LUT.
- `msx1`: 26 + (3 + 1 -> 2) = **28** with N3.
- So N6 turns the certain 43 into 47: MSX2/2+ with N3 fits with no tile spare; with L3 as well, 4 spare. Without N6, 4 over.
- R3 takes `pc_rom` (2 RAMB36), `chr_ram` and `kbd_ram` (2 RAMB18): 40 + (7 -> 4) = 44. R2-R4 (6.5.3): 42. L7: 45.


#### 6.5.3 Step 4: our own implementations of upstream parts

| # | Part (row in `full`) | Today (code) | Ours | Saving | Effort | Risk |
|---|---|---|---|---|---|---|
| R1 | `memory_upload` 4,120 LUT, 2,185 FF, 216 LUTRAM (17 %) | Parses the machine pack, the firmware pack and `vampier.db` in DDR2 at load time. Fills `io_device[32][3]`, the slot expanders, the block/RAM lookups by `layout_id`, `lookup_SRAM`, `flash_area`, `msx_config` (`memory_upload.sv:19-56`), and copies the ROMs into system memory | The app computes the same tables (it writes the packs byte for byte already, WP8) and writes them into a register file and the two lookup RAMs. The app writes the ROM bytes itself into system memory in the app's window (3.2: 0x01000000-0x03FFFFFF, 32 MiB of it freed when staging goes), which needs WP3b's new DDR2 map; R2 needs that window anyway. (The other way, the copy engine of 3.4, is P14's shell logic and not in the shell table of 6.5.1: it would add its LUT to R1.) | -2.9k..3.5k (0.6k-1.2k left; with the app's window, nothing more in the shell) | L | M: every loader behaviour must be reproduced (firmware switch, reload, eject, cartridge configuration, flash areas, error codes). Proof: an equivalence bench, the vendored `memory_upload` in Verilator on each pack against the app's table writes, all 252 machines and the cartridge cases of S5/S6 |
| R2 | `nvram` 1,613 + `nvram_hps` 201, the NV side of `blockDevMux`; in the shell the EXT port, the save window FSM and the NV sector path | Main_MiSTer's NV protocol and a save window under halt (4.5) | Needs R1 with system memory in the app's window. The app reads and writes SRAM and flash images directly. The RTC, S1985 and Matsushita RAMs go through a small device-RAM port while the gate is shut. The app finds dirty images by comparing with the last saved copy | -1.5k..1.7k core, -0.2k..0.5k shell | L | M. Removes risk 3 rather than proving it; WP10 shrinks |
| R3 | `keyboard.sv` 521, `kbd_ram`, `chr_ram`, `pc_rom` | PS/2 events translated by position and by character in RTL (`keyboard.sv:73,82,92`) | The app translates (it already holds the 2 layouts and 29 character tables, 4.1). The core keeps a 16 x 8 matrix written through `ps2_key` | -420..470, -2 RAMB36, -2 RAMB18 | M | L |
| R4 | WD2793 1,523, TC8566AF 3,721, `fdd` 1,250 (6,497) | The drive model MFM-modulates each sector of the `.DSK` and the controller demodulates it, and back on a write. The medium is a plain sector image (`fdd.sv:62-68`: 720/640/360/320 KB only), so nothing the bit level adds reaches the software | A WD279x face and a µPD765/TC8566AF face (registers, commands, status, DRQ and INT timing in machine clocks) on a shared sector buffer that talks to the sector service | Both FDCs in one bitstream: 4,964 (`full_nl`) -> 1.9k-2.8k, saving 2.2k-3.1k. Each face alone carries the shared sector buffer and its link to the sector service (~0.2k-0.3k, estimate), which both faces share once; consistent with "both": WD with drive 1,937 after N4 (measured, `msx2_wd_nl`) -> 0.85k-1.25k, saving 0.7k-1.1k; TC 3,925 after N4/N5 (`msx2_tc_nl`) -> 1.25k-1.85k, saving 2.1k-2.7k. (The first version had 0.7k-1.0k and 1.0k-1.5k, whose sum was below "both"; if those hold, "both" is 1.4k-2.3k and B and C gain ~0.5k.) | WD L, TC L-XL (the TC face serves the 8 TC machines) | M: disk-ROM polling and status behaviour. WD proven with C-BIOS's disk ROM (S7), TC with our Z80 program and a Panasonic ROM on the board (S15) |

- An alternative form of R4: the app serves the FDC commands while the gate holds the machine (3.3), so machine time does not move. The
  core keeps only the register faces and a buffer (~0.3k-0.6k for both). That saves ~1k more, but the mechanism is new. XL, risk M-H.
- Not candidates: TV80a beyond N1/N2, the V99 (2.1k-2.6k), IKAOPLL, slots and mappers (829). No smaller equivalent is known; the mapper set
  follows decision 1.

**What step 4 reaches** (the bases after N1 fixed, N2-N5 and N6 of 6.5.2; R1-R4 at the middle of their estimates, which have no code:
R1-R3 5,245 OOC (4,820-5,670) + 350 shell (200-500), R4 as in its row; f and shell of 6.5.1; over (+) or under (-) the 87 % line at
low / middle / high; in brackets the middle point with R1-R4 at the two ends of their own ranges):

| Variant | R1-R3 | R1-R4 |
|---|---|---|
| `msx1` | -5.5k / -4.1k [-4.6k..-3.5k] / -2.7k | |
| `msx2_wd` | -2.7k / -1.2k [-1.8k..-0.7k] / +0.3k | -3.5k / -2.1k [-2.8k..-1.3k] / -0.6k |
| `msx2_tc` | -0.8k / +0.7k [+0.2k..+1.3k] / +2.3k | -3.0k / -1.5k [-2.4k..-0.7k] / -0.1k |
| MSX2/2+ with both FDCs, `N_OPLL = 1`, no TMS (OOC 21,756 after N1 fixed-N5: `msx2_tc_nl` 20,479 + the WD2793 1,049 + ~120 CPU and decode + 108; or `full_nl` - the TMS 584 - the second OPLL ~970 + the V99's growth without the TMS 452 + 108 = 21,611) | +0.2k / +1.9k / +3.5k | **-2.2k / -0.7k [-1.6k..+0.3k] / +0.9k** (OOC 13,897; 13,022-14,772) |
| all 252 (`full`, two OPLL) | +1.1k / +2.8k / +4.4k | -1.3k / +0.3k [-0.7k..+1.3k] / +1.8k (OOC 14,854) |

- Arithmetic, MSX2/2+ with both FDCs at the middle: 21,756 - 5,245 - 2,614 = 13,897 OOC; x 0.96 + 2,569 - 350 = 15,560; - 16,214 =
  -654 (-0.7k; the first version had 15,422 and -792). With the rewrites at their low end: 21,756 - 4,820 - 2,164 = 14,772; x 0.96 + 2,569 - 200 - 16,214 = +336.
- R1 alone: `msx1` -3.2k / -1.8k [-2.1k..-1.5k] / -0.3k, so MSX1 fits the 87 % line everywhere without a lossy lever.
- Against the 80 % line add 2.4k: at the middle only MSX1 with R1-R3 lies below it (-1.7k); MSX2/2+ with both FDCs is 1.7k above it,
  all 252 2.6k.
- Lossy levers after R1-R3 save less: L5 only its `flash` module (~0.6k), L6 nothing, L7 ~2.0k.
- Tiles: VRAM 32 + shell 6 RAMB36 (`pc_rom` out by R3, the track buffer by R4); RAMB18 5 core (`chr_ram`, `kbd_ram` out by R3, `nvram`'s
  buffer by R2) + a sector buffer + tags = 7 -> 4 tiles; **42**, against 47 certain with N6 (5 spare), 43 without (1 spare). The same for
  all 252 in one.

**The "vendored pristine" rule.** A replaced module stays vendored unchanged in `vendor/` and is no longer compiled. Our file lives in
`cores/msx/rtl/own/` with its own header: GPL-3.0-or-later where written from the interface, GPL-3.0-only where derived from the
TC8566AF code. NOTICE lists it as "replaced by". S1 still proves the vendored tree. Upstream fixes to these modules then no longer flow in
by themselves; the pack format is pinned with `createComp.py` at `0aac8a5`. D1's "vendored unchanged" then holds for the tree, not for
what is compiled. That is part of decision 3.

#### 6.5.4 Options for Alex (decision 3)

**Decided 2026-12-18: B**, directly, without the two-step path below (Alex: "Ne mach einfach B, wir haben keinen Stress"). R1 and R3
are still measured first by their own OOC variants as their packages end (9.2). The options stay as the record of the choice.

**What fits means.** Two lines, in k LUT under (-) or over (+):
- **87 %** (15,214 beside our host): no bigger than the largest flat design that ever routed on this part (MultiCore's C128 `b_r6`, WNS
  +0.039 ns, overlay stubbed, never run on the board). A ceiling; above it there is no precedent.
- **80 %** (12,844): below it routing is expected (6.5).
- Between the two a build may route, and any later change can flip it. The first to fail is the host's 100 MHz domain, +0.084 ns today
  at 40.6 % (risk 13); its remedy is a floorplan or host changes, not LUT levers.
- Every figure includes WP5's no-loss levers (N1 fixed) and N6; without N6 add 1.0k, and the certain tiles drop from 47 to 43. R1-R4 at
  the middle of their estimates (no code); in brackets the middle point with the rewrites at the ends of their own ranges. Single
  estimates of this design missed by a factor of 2-3 either way (N1, L5, N6). The 80 % column is the same build as the first figure of
  each 87 % cell; "share" is host + core side of the part's 32,600 LUT at the middle.

| | On the board | Costs: rewrites, lossy levers, bitstreams | 87 %: low / middle [range] / high | 80 %: low / middle / high | Share |
|---|---|---|---|---|---|
| A, lossy | MSX1 only: 131 machines (HitBit MSX1, Philips, C-BIOS MSX1, ...), cartridges, disk (WD2793), cassette. No MSX2/2+ (HB-F700P, HB-F1XD, FS-A1F, ...) | No rewrite. Middle L5 (flash cartridges; changes decision 1) or L7 (the disk); high L1 + L3 + L4 + L5. One bitstream, 28 tiles | -0.3 (no lever) / -0.1 (L5) / 0.0 (L1 + L3 + L4 + L5) | +2.1 / +2.2 / +2.3 | 87 % |
| A, R1 | as A | R1 (L) instead of every lossy lever; R3 (M) adds 0.45k. One bitstream, 28 tiles | -3.2 / -1.8 [-2.1..-1.5] / -0.3 | -0.8 / +0.6 / +2.0 | 82 % |
| B | All 252 as two bitstreams: MSX1 (131) and MSX2/2+ (121) with both FDCs | R1 (L), R2 (L), R3 (M), R4: WD face (L) and TC face (L-XL, for the 8 TC machines). At the high end L3 + L1. Second core id; 42 tiles | MSX2/2+: -2.2 / -0.7 [-1.6..+0.3] / +0.9 (L3 + L1: -0.4) | +0.2 / +1.7 / +3.2 | 85 % |
| C | All 252 in one bitstream (two OPLL) | B's work; at the middle L3, at the high end L1 + L3 + L4 + L5. One bitstream, 42 tiles | -1.3 / +0.3 [-0.7..+1.3] (L3: -0.4) / +1.8 (L1 + L3 + L4 + L5: -0.2) | +1.1 / +2.6 / +4.2 | 88 % |
| D | All 252 as three bitstreams: MSX1, MSX2/2+ with WD2793 or no disk (113), MSX2/2+ with TC8566AF (8) | R1-R3, no R4. TC bitstream: L3 + L1 at the middle; at the high end no lossy set closes it. Third core id; 44 tiles | WD: as G. TC: -0.8 / +0.7 [+0.2..+1.3] (L3 + L1: -0.4) / +2.3 (every small lever: +0.3) | TC: +1.5 / +3.1 / +4.7 | TC 90 % (86 % with L3 + L1) |
| E | All 252 as two bitstreams; MSX2/2+ (121) without a disk drive | R1 (L) and L7 (the disk; most European MSX2 software comes on disk); at the high end L3 + R3. Second core id; 45 tiles | MSX2/2+: -2.3 / -0.8 [-1.1..-0.5] / +0.7 (L3 + R3: -0.4) | +0.1 / +1.6 / +3.0 | 85 % |
| G | 244 as two bitstreams: MSX1 and MSX2/2+ with WD2793 or no disk (113). Left out: the 8 TC machines, Panasonic FS-A1F, FS-A1FM (MSX2), FS-A1FX, FS-A1WX, FS-A1WSX, Sanyo PHC-70FD, PHC-70FD2, Al Alamiah AX370 (MSX2+) | R1 (L), R2 (L), R3 (M), no R4; at the high end L3 (or R4's WD face). Second core id; 44 tiles | MSX2/2+: -2.7 / -1.2 [-1.8..-0.7] / +0.3 (L3: -0.4) | -0.3 / +1.2 / +2.6 | 84 % |

- Every MSX2/2+ bitstream of B, D, E, G has one OPLL (L2: no FM-PAC beside a built-in MSX-MUSIC, the 15 MSX2+ with OPLL); only C
  keeps two.
- In B, D, G the MSX1 bitstream carries R1-R3: -5.5 / -4.1 / -2.7, 75 %, the only bitstream under the 80 % line at the middle (-1.7).
  In E it carries R1: as "A, R1".
- **F, beside any option:** a smaller host, by the define `NO_C64VIDEO`, which this fork's host already has: `blocks/host/hdmi_out.v:168-185`
  leaves out `vic_scaler`, `:253-262` `c64_text`, and `core.toml` `defs` reach the whole flat design (`tools/build_core.tcl:38-41`). In our
  flat design `vic_scaler` is 93 LUT + 1 RAMB36 and `c64_text` 205 LUT (T164 had ~360 LUT + 4 RAMB36). It helps every option by ~0.3k and
  1 tile and decides none. No request: a `defs` value, measured by a fourth host-switch pass (WP3a, `build.tcl`) and set in `defs` by
  WP-M1 if the base's menu shows on the board with it (the menu draws through the pixel layer, not the C64 text). A partial-reconfiguration path is closed (ADR-0065, Alex 2026-12-04).

**The two-step path** (a choice of its own, beside A-G: section 8, decision 3).
1. Now: WP5's no-loss half (N1 fixed), WP-R1 and WP-R3, WP3a's clock, gate and registers; WP8 beside. Each rewrite measured by its own
   OOC variant.
2. With R1 and R3 measured: A (R1), B, C, D, E or G, before WP3a's EXT port and save window (A builds them, B-G replace them with R2) and
   before WP3b (R1's DDR2 map).
- No work is lost unless step 2 answers A with lossy levers; then R1 (L) and R3 (M) were not needed. "A, lossy" itself cannot wait for
  step 1: it builds WP3a's EXT port and WP3b as written.

**Dominance: none.**
- "A, lossy" is the cheapest and sits at the 87 % line at every point (86-87 %), 2.1k-2.3k above the 80 % line, for 131 machines.
  "A, R1" costs R1 and lies 5 points lower.
- G is the first part of B and of D. B = G + R4 (L and L-XL) and brings the 8 TC machines. D = G + a third bitstream that needs L3 + L1 at
  the middle and does not fit at the high end.
- B and C are one piece of work; the measured total decides one bitstream (C) or two (B). At the low end C is the better result (all 252
  in one bitstream, two OPLL, no lossy lever); at the middle it needs L3, at the high end four lossy levers, where B needs none beyond L2 at
  the middle and L3 + L1 at the high end.
- E saves R2 against G (and R3 at the middle) and loses the disk on every MSX2/2+ machine.
- So it is machines against rewrites, Alex's: 131 (A, none or R1), 244 (G, R1-R3), 252 (B/C, R1-R4).

**Debugging after N6.** N6 takes the JTAG debug master out of the release build: the trxdbg console, every debug register, the JTAG DDR2
port, `msx_jrd` (`top.v:1229-1244`). A release build keeps what the app reads through the register window (status, statistics) and shows.
A dev build with the master is 1.0k LUT and 4 RAMB18 larger (43 certain tiles):
- MSX1 with R1-R3: -4.5 / -3.1 / -1.7, full debug everywhere. "A, R1": -2.2 / -0.8 / +0.7. "A, lossy": +0.7 at the low end with no
  lever, so its dev builds need more lossy levers than its release.
- B's MSX2/2+: -1.2 / +0.3 / +1.9. Without Ethernet (L3) in the dev build: -1.8 / -0.3 / +1.2; at the high end the dev build also leaves
  out a part not under test (the TC face, ~1.3k).
- G's and D's WD bitstream: -1.7 / -0.2 / +1.3, but 44 tiles against 43; with L3 (47) -2.4 / -0.9 / +0.6. A C dev build is B's.
- For board bring-up this means: the bitstream that ships is never the one debugged over JTAG. S15 and the statistics of risk 7 run on
  dev builds. A fault only the release build shows (placement, the host's timing at 85 % and more) is visible only through the app.

---

## 7. Risks and unknowns, ranked

| # | Risk | Resolved by |
|---|---|---|
| 1 | **Fit (measured, 6.5; B decided):** MSX2/2+ with R1-R4 lies at -0.7k [-1.6k..+0.3k] against the 87 % line at the middle and +0.9k at the high end, above the 80 % line everywhere (+0.2k / +1.7k / +3.2k). R1-R4 have no code yet; single estimates of this design missed by a factor of 2-3 (N1, L5, N6). MSX1 is not at risk (-4.1k at the middle) | milestone 1's flat builds (9.1): each rewrite's LUT from the per-hierarchy report of its first turn; `msx2` on branch `m1`; N6 and L3 decided for `msx2` (2026-12-19), L1 after its routing trial with two SCCs (8) |
| 2 | Vivado 2024.1 refuses MSX_MiSTer's SystemVerilog (interface arrays, struct-array ports `memory_upload.sv:43`, `'{default:...}` `:76`, casts `msx_system.sv:163`, block-local `logic` in `always_ff` `memory_upload.sv:85`) | `:558` patched up front (1.3); Verilator lint in WP2; the OOC entry of `build.tcl` pushed with WP2 is the first Vivado elaboration, before WP3 builds on the shell (2.5); a refused construct becomes a patched copy. **Found by Vivado in WP2:** `package FDC` collides with the unisim primitive (Synth 8-11475), a package may not name `$unit` (Synth 8-10854), a bare `output` driven in an `always` block is refused (five copies). **Open, not closed by synthesis:** 47 Synth 8-7137 warnings ("set and reset with same priority") in vendored files: `VDP/` (vdp_register 7, vdp_sprite 7, vdp_ssg 3, vdp_text12, vdp_command), `VDP18/vdp18_col_mux` 3, the FDC (seekcont 4, fmdem/mfmdem 2 each, ...), jt49 (3). Example `vdp_register.sv:463` loads `FF_SPVDPS0RESETREQ <= ~SPVDPS0RESETACK` in the asynchronous reset branch (not a constant: a flip-flop with PRE and CLR driven by logic); it can differ from Quartus only while reset is active, and the Verilator bench runs the source, not the netlist. A board fault in the VDP sprite collision, the FDC seek or the PSG envelope looks here first |
| 3 | **Saves by the app (R2; the NV protocol and save window of 4.5 are not built):** the app reads system memory behind a write-through cache whose queue may still hold writes; the device RAMs run on the gated clock, so with the gate shut they cannot be read (3.3); a dirty image is found by comparison; the file formats must stay those of `nvram.sv` | WP7's invalidate and STATUS b7; the reserved gate term `dev_win` and WP-R2's choice of (a) window or (b) port B (4.5); WP-R2's bench: byte-equal images against the vendored `nvram`, a control that reads before the queue is empty and must fail; S6/S12/S15 on the board |
| 4 | Block RAM: measured 59 RAMB36 + 33 RAMB18 with host and shell = at least 76 tiles of 75 (2.4); MSX2/2+ 49 tiles against 43 certain (6.5.1); with N3 47, against 47 certain with N6 (no tile spare) | under B: `N_OPLL = 1` (L2), N3 as the rtl attribute (WP5), R2-R4 take `pc_rom`, `chr_ram`, `kbd_ram`, `nvram`'s buffer and the track buffer: 42 tiles against 43 certain without N6, 47 with it (6.5.3); MSX1 28 |
| 5 | Pacer exactness: a `msx_free` consumer that ignores the advance rule, the CE path timing | S4 with four controls; CE path in `timing.rpt` |
| 6 | **Closed (fix check F2):** the USB keyboard reaches a core as raw key events through `[rawkeys]` (`coreapp/src/rawkeys.h`, `engines.cc:117-135`; the Amiga core: `desc.toml:459-475`, RAWKEY `gateware.toml:379-390`). The earlier "no raw USB keyboard" came from `api.md` alone, which documents no record section; it was not searched | WP-R3 builds the `[rawkeys]` table now; RAWKEY queue in WP3a (9.5) |
| 7 | Board DDR2 latency differs from the model; held share too high | statistics registers read over JTAG on the board |
| 8 | **Two core ids (9.4):** `cores/msx2/` is a generated copy of files of `cores/msx/`; a change under `cores/msx/` outside `app/`, `sim/`, `logo/` moves `msx`'s key even when only MSX2/2+ compiles it (one Vivado run more, on a builder shared with MultiCore); two MSX cores in the host menu. A comment edit usually moves no key, because `ci/code_hash.py` cuts comment nodes before hashing (`:97-110`, `normalise`); but a comment that names a tool word (`vivado`, `verilator`, `xilinx`, `synthesis`, `pragma`, ...: `_PRAGMA`, `:94`) counts as a token, and a file whose cut text does not re-parse to the same tokens is hashed raw (`:160-171`): in both cases a comment edit moves the key | `make_variant.py --check` in CI (WP-V); the `[[variant]]` request to core-example (12, wanted); the core switch request (8, open) |
| 9 | Licences: header-less files, `vdp_access_slots.sv` after openMSX, binary notices | WP1; the upstream question (12) |
| 10 | Pack drift from `createComp.py` | S5 |
| 11 | **Closed 2026-12-18: savestates out (Q-P14).** (Was: P14 touches ~40 vendored modules and our own (R3's matrix, R4's faces).) | The state ports cost +6,948 LUT (msx) and +9,206 LUT (msx2) in the first build; nothing is built. Earlier plan, kept as history: patched copies with diffs, one XL package last; N1 takes away the CPU registers' all-pairs read (P14 reads them through the RAMs' read ports while the CPU is stopped); under B the app reads and writes system memory directly (no copy engine) and the device RAMs through R2's path (4.5); R3's matrix needs no port: its writers are the app's events and the base's USB events, and a savestate is taken from the menu, where the base has released every USB key (`rawkeys.cc:272-281`) and ignores keys held across the close (`:284-303`), so the app's copy of its own keys is the whole state; R4's faces get a state port from the start (Q-P14 decided yes, section 8). The LUT of P14's state ports is in no fit figure of 6.5 |
| 12 | Audio pitch and RTC drift under stalls | held share < 1 % expected; RTC set from the wall clock |
| 13 | **Host timing at a fuller part:** the published flat build (`timing.rpt` of `bit-msx-a52f6a4a052852f6`) has `cpu_mmcm` (100 MHz) at WNS +0.084 ns with 40.6 % LUT, `pix_mmcm` +0.532 ns. Every option's largest bitstream ends at 82-90 % of the part at the middle (6.5.4); the only precedent at 87 % closed with +0.039 ns. The MSX clock (21.477 MHz, 46.6 ns) is not the issue | the flat build per bitstream (milestone 1, 9.1: S3, WNS >= 0); if the 100 MHz domain fails, a floorplan for it or host changes asked of MultiCore (12), not LUT levers. With N6 the release build cannot be inspected over JTAG (6.5.4) |
| 14 | **The rewrites must reproduce upstream:** the loader's behaviour (firmware switch, reload, eject, cartridge configuration, flash areas, error codes), the save images, the key matrix, the disk ROMs' status polling and DRQ/INT timing. Upstream fixes to the replaced modules no longer flow in (the pack format pinned at `0aac8a5`) | an equivalence bench per rewrite with the vendored module as the reference and controls (WP-R1 to WP-R4b); S15 with the Philips and Panasonic disk ROMs on the board |
| 15 | **A pre-release needs every core green:** the matrix builds both lanes and the pre-release of each core follows a green matrix (`docs/upstream/releases.md`), so a red `msx2` stops `msx`'s pre-release too | `msx2` enters `trx64.toml` `[fork] cores` on `main` only with WP-F2's green flat build. `cores/msx2/` itself lives on `main` from WP-V on, outside `[fork] cores` (as `cores/example/` does today; `ci/dispatch.py:48` and `ci/lint.sh:48` read only the listed cores), kept in step by `--check`; only the `trx64.toml` line goes on a branch for builder runs (the builder builds a maintainer push on any branch: trust rule a, `pull/trust.py`; `pipeline.yml` runs on every branch) |

---

## 8. Decisions for Alex, in the order the work needs them

**Decided:**
1. **Cartridge types — DECIDED 2026-12-18 (Alex: "Ich sage mal ja", as proposed):** in: ROM (flash types included), FDC cartridges, SCC,
   SCC+, FM-PAC, Game Master 2, MegaSCC 1/2, MegaRAM ASCII-8/16; out: MegaFlashROM SCC+ SD, Yamanooto, MoonSound, MSX-MIDI.
2. **ESE terms against GPL-3.0 (§10/§12) in one bitstream — DECIDED 2026-12-18 (Alex, option a: "Ja, das machen wir mit den Cern
   Licence teile in MultiCore auch. Weiter. Wer was dagegen hat wird sich melden"):** distributed as MiSTer does, free and
   non-commercial, the conflict stated openly in `NOTICE` (1.4).
3. **Fit option — DECIDED 2026-12-18: B** (Alex: "ich kenne die Maschinen nicht .. würde aber zu B oder G tendieren, Tokens sind kein
   Thema", then "Ne mach einfach B, wir haben keinen Stress"): all 252 machines as two bitstreams, MSX1 (131) and MSX2/2+ (121) with both
   FDCs; our own R1-R4 (6.5.3); the no-loss levers (N1 in its fixed form only, N2-N5, N3 as the rtl attribute, N4 TC answering an FM
   command with "no data"; under B N4 TC and N5 are rules of R4's TC face, 6.1). L2 (one OPLL in MSX2/2+) is part of B. G first is not
   required. Two bitstreams reach the user as two cores in the host menu, the only way the SDK has today (9.4).

(Q-USB is gone: the USB keyboard reaches a core already, fix check F2, risk 6.)

- **Q-P14: are savestates part of the MSX cores? DECIDED 2026-12-18 (Alex): OUT of both cores.** *What:* save the running machine at any
  moment and continue it later, as a file (was WP19, block 11 of milestone 1). *History:* decided "yes" earlier the same day (option 1,
  "Versuchen wir es mal. A.") on the condition that it is asked again if MSX2/2+ does not fit with the state ports. *Measured* by the first
  full build (synthesis, whole design, same flat flow; run 50341373962 on branch `m1` at `348c7e7`; write-up `docs/handover/integrator-turn2.md`
  on branch `m1`, commit `0891736`; pre-state `m1` at `24ad2f8`):

  | bitstream | LUT with state ports | without | difference | FF difference |
  |---|---|---|---|---|
  | msx | 34,836 | 27,888 | +6,948 | +1,638 |
  | msx2 | 41,480 | 32,274 | +9,206 | +2,083 |

  After opt_design (about -1.5k) msx with the ports is ~102 % of the part's 32,600 LUT, ~96 % even with a much leaner read path (the cost is
  the read side: one 64-bit OR tree of every port's read data); msx without them is ~81 %. msx2 without them is ~94 %, still about 2.4k over
  the 87 % routing ceiling (the levers N6, L3, L1 are a separate, open decision). *Asked again with this figure, Alex: "Dann raus."*
  *Options were:* (1) yes (chosen first); (2) no: block 11 and WP19 go, the faces stay smaller. **Chosen: (2).** The state convention and the
  patched copies stay in git history: branch `m1`, merge `a58053e` of branch `m1-state` (head `f1114f8`), with `docs/specs/msx-savestate.md`
  there. Milestone 1 is blocks 1-10. The review rows below that mention Q-P14 are history.

- **N6 and L3 for `msx2` — DECIDED 2026-12-19 (Alex).** N6: no JTAG debug master in `msx2`'s bitstream, `features = "none"` (empty would be
  the default `jtag`, `build_core.tcl:36-37`). L3: `NO_NET` in `msx2`'s `defs`, no wired Ethernet while it runs (the WiFi UART stays,
  `top.v:126-134`). Both in `make_variant.py`'s table, `cores/msx2/core.toml` is generated; `msx` keeps JTAG and Ethernet. *Measured* in
  turn 3 (run 50374832426, `msx2`, LUT after `opt_design`): base 31,886; N6 30,552 (-1,334); L3 31,178 (-708); L1 31,329 (-557); all three
  29,356 (-2,530). Each N6 synthesis prints three critical warnings (`pins.xdc`: no `dbg/bscan/TCK`, so no `jtag_tck`; six in a turn-4 log:
  the flat flow and the L1 pass): expected, because `cores/msx/build.tcl` reads the clock groups they drop again (6.5.2).

**Open, one question at a time, each by the point named** (earlier is fine; section 9 is planned so that no answer causes rework):
4. **Notices with the bitstream entries** (the rest of the old decision 2). Alex: every release carries GitHub's source archive of its
   tag, with the notices (`msx.md`). Left: on the builder host the `bit-msx-<key>` release is created by trx64mc-builder
   (`pull/publish.py:208`, `target_commitish` = the default branch, `:325-327`), and on the other hosts by `ci/bits.py` through
   `ci/ghrel.py:166-167` (the built commit in its own repository, else the default branch); so on our builder host the tag points at `main`
   at upload time, not at the built commit, and its archive may show a later tree. And the core-example request for a `notices` list (12).
   **By push 1 of milestone 1** (9.1), the first flat design with TV80a and the VDPs inside.
5. ~~Savestates (P14) in scope~~: decided 2026-12-18, out (Q-P14 above).
6. **The core switch request to MultiCore** (12; was decision 4): a call from one core's app that starts the other MSX core with the
   chosen machine. Until it exists both apps list all 252 machines and point to the other core (9.4); with it the same entry calls the
   switch. **By the time `msx2` reaches `main` (WP-F2)**, when the second core appears in the host menu; at the latest before WP18.
   Outward: the orchestrator sends it with Alex's OK.
7. **A firmware cartridge whose ROM file is missing** (`msx.md` open point): its mapper maps the machine's first memory, with no error
   (4.1); the review proposes refusing that cartridge type and naming the file. It is the app's policy above R1 (R1 reproduces
   `memory_upload` either way). **By WP11.**
8. ~~N6, the JTAG debug master off in release builds~~: decided 2026-12-19 for `msx2` (above); `msx` keeps it.
9. **L1 (`N_SCC = 1`: no two SCC-class cartridges sounding at once).** L3 decided 2026-12-19 for `msx2` (above). Alex wants to see first
   whether `msx2` routes with two SCCs: turn 4 builds it with N6 + L3 and `N_SCC = 2`, and measures L1 beside it as a pass (`build.tcl`
   `lever_l1`). Under consideration, Alex's idea (as in reDIP-SID): one SCC clocked twice per sample, offset, playing both slots: two SCCs'
   state, one datapath, so two SCCs for less LUT. Not designed or measured. **Closed for now, 2026-12-19: L1 stays unused.** Turn 4's run
   (50482510598) routes `msx2` with two SCCs (27,793 LUT, 85.3 %, WNS +0.104 ns); its L1 pass (`N_SCC = 1` on top) gave 28,601 after
   `opt_design` against 29,158 for the flat build, and is not needed. The serial SCC (one datapath per SCC over its 5 channels, 6 machine
   clocks per SCC step at 21.477 MHz) is optional headroom, not needed for fit; open only if a later change takes the room.

Outward requests that need Alex's OK (12), not design decisions: the licence of
`vdp_access_slots.sv` and the header-less files (before the release text is final), the wanted core-example features.

Decided here (technical defaults): cartridge images up to 8 MiB a slot; a ROM found by name with a differing SHA1 is used and marked; cache
16 KiB 2-way; frame buffer 576 x 576; "Autosave SRAM" on by default; save names of 4.5; R800 paths and `eseRam` removed; the no-loss levers
of 6.1 (N1 in its fixed form); local runs under the load rule of 9.3, with timeouts. Under B: system memory at `0x02000000` (3.2); R4's WD face
in both bitstreams (one disk path); `cores/msx/` builds MSX1 and is the only folder edited, `cores/msx2/` is generated and lives on
`main` outside `[fork] cores` until WP-F2 (9.4); both apps list all 252 machines; the cache in milestone 1 with a bypass (CTRL b3). After the
plan-b review: the register map of 9.5 (loader page, load hold CTRL b2, STATUS bits, status word with commit, KEY event); R1 enters the
`rtl` list at WP-R1's end, the vendored loader stays for the benches behind `MSX_UPSTREAM_LOADER`; R1's memory limit is the hole below
the hand-over page; the gate term `dev_win` reserved for WP-R2; R3's matrix without a read port (no state port: every USB key is up in the menu); the USB keyboard by `[rawkeys]`; `msx2`'s own ID "MSX2".

---

## 9. Work breakdown (option B, whole design first: re-planned 2026-12-18)

**Method (Alex, 2026-12-18; fpga-gateware skill §1a).** No path of small packages to a picture: milestone 1 is the **first full build of
both bitstreams**, every gateware block of B in it and wired to the top, pushed early; from then on each Vivado turn fixes every cause its
reports name, in one push. The whole machine is simulated beside it (9.3). On main: step 1, WP1, WP2, WP4, WP8, WP6's first mode, WP5's
levers (N1 fixed, N2, N3, N4 WD in `core.toml`). The packages of 9.2 stay as block descriptions; **WP-M1 and WP-F2 now name turn 1 of `msx`
and of `msx2`**, and "WP-M1's push" elsewhere in this document is push 1.

### 9.1 Milestone 1: the blocks, push 1, the turns, the board

Paths under `cores/msx/`. Searched for every "to write" (2026-12-18): none of these files exists on any ref of this repository (`git ls-tree -r`
over `git for-each-ref`) or in the worktrees; the MultiCore files named are where to start, not code to take unread.

| # | Block (packages of 9.2) | Own paths | Source | Writer | In milestone 1 |
|---|---|---|---|---|---|
| 1 | Clock, gate, register map, top (WP3a) | `layer2_msx.v`, `rtl/msx_clk.v`, `rtl/msx_regs.v`, `msx.xdc` | branch `wp3a`, lands first | WP3a coder, then the integrator | complete; `MSX_V_MEASURE` out, `msx_top` in; each reserved range of 9.5 forwarded to the block that owns it, as page 1 is; the RTC vector (WP17) |
| 2 | Machine: shell, trim, levers, MSX1 set (WP2, WP5, N7) | `rtl/msx_top.sv`, `rtl/msx_package.sv`, the copies in `rtl/patched/` on main, `rtl/stub/` | main; `rtl/stub/msx1/` (from `measure/stub/`), `rtl/stub/msx2/dev_tms.sv` and N7 to write (S) | integrator | complete |
| 3 | Loader R1 (WP-R1) | `rtl/own/msx_loader.sv` | branch `wp-r1` (RTL written, bench in work) | R1 coder | complete |
| 4 | Keyboard R3 (WP-R3) | `rtl/own/keyboard.sv` | branch `wp-r3`, done | R3 coder | complete |
| 5 | Memory: hub, cache, tape adapter (WP3b + WP7, one block) | `rtl/msx_ddr.v`, `rtl/msx_mem.v`, `rtl/msx_avl.sv` | to write; start from MultiCore `cores/snes/trx/snes_mem.v`, `snes_cch.v` (line caches, write queue, the `ui_clk` engine) | coder M | complete datapath: 16 KiB 2-way, queue with combining, ch2, invalidate, STATUS b7, `stall` into the gate, the CTRL b3 bypass (9.5: every access misses, the uncached path); TAPE registers; statistics first-cut |
| 6 | Picture, sound, input (WP3c; RTL of WP14-WP16) | `rtl/msx_fbw.v`, `rtl/msx_audio.v`, `rtl/msx_input.v` | to write; from `rtl/msx_pixw.v` (main) and MultiCore `cores/coleco/rtl/trx/coleco_pixw.v` (TMS9918), `cores/snes/trx/snes_audio.v` | coder V | the writer complete at 576 x 576 on `e_*`; interlace, PAL/NTSC, the decimator, mouse modes first-cut; MOUSE registers |
| 7 | Device RAMs R2 (WP-R2) | `rtl/own/msx_devram.sv`, form (b)'s device copies | to write | coder R2 | form (a) or (b) chosen first (4.5), the path complete; `nvram`, `nvram_hps` out; NV registers |
| 8 | Sector buffer, WD face R4a (WP-R4a) | `rtl/own/msx_secbuf.sv`, `rtl/own/msx_wdface.sv` | to write; weigh MultiCore `cores/cpc/trx/cpc_fdc.v` first (the sector service from DDR2 behind MiSTer's `sd_*`, T92, T233) | coder R4a | every command, both drives, every `model` style; WD2793, `fdd`, `blockDevMux` out; command timing first-cut; DISK registers; both bitstreams |
| 9 | TC face R4b (WP-R4b), `msx2` only | `rtl/own/msx_tcface.sv` | to write; weigh MultiCore `cores/cpc/rtl/u765/u765.sv` (GPL-2.0+) first | coder R4b | every command with its three phases, N4 TC, N5; the TC chain out; timing first-cut |
| 10 | Second core id (WP-V) | `app/tools/make_variant.py`, `cores/msx2/**` | to write | coder G | complete: `msx2` cannot build without it |
| ~~11~~ | ~~State ports (WP19)~~ | removed 2026-12-18: savestates out, the ports cost +6,948 / +9,206 LUT (8, Q-P14); milestone 1 is blocks 1-10 | - | - | - |

**Complete, or the reports mean nothing:** everything that holds block RAM (VRAM with N7, cache data and tags, the writer's lines, the
sector buffer, R2's RAMs); every clock and crossing with its constraint (`msx_free`, the BUFGCE, `ui_clk`, `cpu_clk`); the paths at the edge
(tag compare -> `run` -> CE, 3.3; R1's asynchronous table reads in the slot path, 9.5; `c_*`, `e_*`); the datapath of each rewrite at full
width, since their LUT is the open range of 6.1. **First-cut allowed:** timing of commands, error corners, statistics, modes beyond the
first picture. **Never:** a block of the bitstream left out, put behind a define, or replaced by a stub with constant outputs (the idle
stubs of devices outside a bitstream's set, 9.4, are not that): Vivado sweeps the logic behind such a stub (L5's showed 1,567 LUT where ~600
were meant, 6.5.2).

**Push 1** when every block of a bitstream has its cut and `sim/lint.sh` elaborates the integrated top; `msx` does not wait for the TC face.
Expected two coder sessions in parallel after WP3a lands (the memory block and the TC face are the longest cuts). On branch `m1` with
`trx64.toml` `[fork] cores = ["msx", "msx2"]`; `main` takes it once `msx` is green, `msx2` in `[fork] cores` only with its own green build
(risk 15). Decision 4 is due by push 1.

**Turns.** After each run the integrator reads the reports (utilization per hierarchy, failing paths to their cells, congestion, DRC,
methodology and CDC), writes every cause with its file and owner into `msx.md`, the owners fix in their paths, and the next push carries
every fix at once (skill §1a.3; read first, no lotto, skill §1). `build.tcl`'s OOC variant loop and host-switch passes are off for turns
(they measured before a flat design existed); a lever question turns them on for one run. N6 and L3 are decided for `msx2` (2026-12-19);
L1 stays unused: `msx2` routed with two SCCs in turn 4 (decision 9).

**Turn 4 result** (run 50482510598, `m1` 18a2506, all jobs green incl. "Emulator: msx/msx2"). First full build of both bitstreams:
`msx` `bit-msx-0653b687814da857` 25,778 LUT (79.1 %), 36 / 75 BRAM tiles, WNS +0.217 ns; `msx2` `bit-msx2-3edab15a9e2e86e3` (N6 + L3,
`N_SCC = 2`) 27,793 LUT (85.3 %), 62.5 / 75 tiles, WNS +0.104 ns; 0 routing errors in both. Still unproven: the devram slimming of
`802b137` (`sim/nv`, night only); `sim/nv`, `sim/fdc`, `sim/l2`, `sim/machine` are on the night list. The board step (The board, below)
waits for the app (WP9a, in work).

**Turn 5** (`m1`, 2026-12-19): WP9a merged (the app of the first picture, 576 x 576); review fixes R2, R4-R7 and a FLMAP order fault of
`msx_devram`; record 8 in both `.cor` files (4.3). These are the files of the board step (`docs/handover/integrator-turn5.md`).

**The board.** The first picture is `msx` at its first turn with WNS >= 0, **expected turn 1** (MSX1 as a dev build: -3.1k at the middle
[-4.5..-1.7], 6.1, the WD face's saving not counted). Its app (9.3) is written in parallel and lies outside the key (`app/`, 9.4), so it
never costs a turn. Alex then tests: C-BIOS MSX1 (EU, JP, BR) to its logo on HDMI; an MSX1 from his own ROMs (found by name, 4.4) to BASIC,
typing on the C64 keys and a USB keyboard, the PSG. `msx2` at its first turn with WNS >= 0 (at the middle -0.7k with N6, +0.3k without, both
above the 80 % line, so likely after decision 8, perhaps 9): C-BIOS MSX2 and MSX2+ to their logos, his own ROMs. Disk, tape, saves,
cartridges and the menu have their gateware from turn 1; each goes to the board when its app part lands, and a fault found there is a cause
for the next turn.

### 9.2 The blocks, package by package

Paths under `cores/msx/` unless named. Every own module of R1-R4 lives in `rtl/own/` with its own header (6.5.3 "The vendored pristine
rule"); `make_notice.py` lists each in `NOTICE` as "replaced by". The order is 9.1's, not a column. What a row changes in a file of the
integrator's (`core.toml`, `measure/`, `msx_top.sv`, `msx_system.sv`, `sim/lint.sh`, the licence files, ...) the integrator changes, and
what a row proves in `sim/ddr/` or `sim/mem/` is proven in the whole-machine bench (9.3). S = one agent session, M = one to two, L = two
to four, XL = more. A block is done when its function works on the board (WP-M1, WP-F2, WP20), not when its bench is green.

| # | Package | Outputs | Proven by | Size |
|---|---|---|---|---|
| WP3a | Clock, gate, registers, layer2 | The register map of 9.5, built: `rtl/msx_regs.v` (every offset of page 0 that 9.5 gives WP3a; page 1 forwarded as the loader bus, write only; reserved offsets read 0), `rtl/msx_clk.v` (MMCM, BUFGCE, `run` of 3.3 with `dev_win` tied 0, the halt acknowledge, the load counter, the crossings of CTRL, KEY and the status word into `msx_clk`, the `msx_free` frequency counter that keeps the MMCM loaded until WP-M1), `layer2_msx.v` (the `msx_top` instance and the bundle of 9.5, `msx_top` out of the flat flow behind `MSX_V_MEASURE` until WP-M1), `rtl/msx_top.sv` (the bundle's ports only, unconnected inside: WP-R1 connects them), `rtl/msx_jrd.v`, `msx.xdc` (the `msx_free` group asynchronous; the loader bus named as quasi-static), `app/gateware.toml` (every block WP3a builds, the loader page and RAWKEY as blocks of their own), `core.toml` (`rtl/msx_clk.v`; `defs` `MSX_V_MEASURE`), `build.tcl` (F3: `:194` appends the host switch's defines to `TRX_DEFS` instead of replacing them, so the three host-switch passes keep `MSX_V_MEASURE`; a fourth pass with `NO_C64VIDEO`, option F), `sim/l2/l2.sh` (passes `core.toml`'s `defs` as `-D`) | `layer2_ports.py check msx`; `sim/l2/l2.sh` with controls: the halt rule; STATUS b1 (3.3, both cases and its control); the gate open under halt only with CTRL b0 or b2; a loader-bus write outside the load hold is not forwarded; two status-word commits while the gate is shut, the second word arrives (control: a bare toggle loses it); STATUS b3 only after 4,096 advanced clocks of the load hold (control: 2,047 leaves it 0) and falls only after advanced clocks with the hold low; 9 RAWKEY writes with the gate shut, b0 falls at 9 and all arrive in order when it opens; the frequency counter reads 21,477,27x | M |
| WP3b | DDR2 hub, tape adapter (with WP7: block 5 of 9.1) | `rtl/msx_ddr.v` (hub on `c_*`: cache, adapter, sector buffer; combining, `c_en` gap), `rtl/msx_mem.v` (WP7's cache; its bypass, CTRL b3, is the uncached path to `0x02000000 + sysaddr`), `rtl/msx_avl.sv` (tape only; index-5 size and strobe) | in the whole-machine bench (9.3): order, combining, the map of 3.2, a tape read; control: `ready` one clock late fails | M |
| WP3c | Writer, audio, input | `rtl/msx_fbw.v` (576 x 576 RGB565, TMS doubling), `rtl/msx_audio.v`, `rtl/msx_input.v` (joysticks, mouse), `app/desc.toml` `[video]`; in shared files: `GEOM_LINES`/`PIX_W` in `rtl/msx_regs.v` (WP3a's file) and `W`/`H` in `app/lib/msx.cc` (WP9a's file) | `l2.sh` writer checks at 576 x 576; audio silent under halt | M |
| WP5 | No-loss levers | `rtl/patched/` copies with `.diff` and dated first line: `tv80_reg.sv` (N1 fixed: a second RAM32M set for the M1 copy), `msx_cpu.sv` (N2), `IKAOPLL_op.v`, `jt49_exp.v` (N3 attribute, the XDC dropped), `fdc.sv` (N4 WD, until R4a replaces it), the changed `tv80.sv`; `sim/cpu/`; `measure/lever/` (the copies leave it); each lever's OOC variant; `app/tests/test_vendor.cc`: no `measure/` file in the `rtl` list; in its end commit `app/data/NOTICE` (`make_notice.py`), `sim/lint.sh`, `PROVENANCE.md`/`LICENSING.md` (the count of changed copies), `core.toml` `rtl` (the copies for the vendored entries) and `measure/variants.tcl` in step (every lever variant whose dropped entry the copy replaces: `build.tcl:143` turns a variant whose dropped entry is not in `rtl` red) | CPU bench: an OUTI / JR NZ loop ends, INI/IND/OUTI/OUTD flags and repeats against openMSX's `CPUCore`, control with the M1 copy tied to 0 fails; OOC figures against the `_nl` bases | M |
| WP6 | Machine bench (P2) | `sim/machine/` (`msx_top` with ideal memory, Verilator), our Z80 test program and its generator. The first mode builds with `MSX_UPSTREAM_LOADER` now and adds `rtl/patched/memory_upload.sv` and `lib/crc32.sv` to its own list (harmless before WP-R1; its list is `core.toml`'s, `tb_machine.cpp:2`, and WP-R1 takes both files out of that, so WP-R1 never touches `sim/machine/`); the second mode drives the loader bus from `msxload` compiled for the host. In milestone 1 it grows into the whole-machine bench of 9.3, its file list per variant (MSX1 from `core.toml`, MSX2/2+ from the generator's table, I6/I7) | S2: C-BIOS MSX1, MSX2, MSX2+ logo frame hashes (the golden hash from a rendered frame checked once by eye and committed) and the test program's signature, in both modes (equal); the reset contract of 9.5 (Matsushita SRAM all FFh after a load; control: a hold of 2,047 clocks fails); control: one opcode wrong fails | L |
| WP-R1 | Loader by the app (R1) | The contract of 9.5 ("WP-R1"): `rtl/own/msx_loader.sv` (behind the loader bus: the tables, the live firmware-switch gate, `upload_reset` from the load hold, the tie-offs of every other `memory_upload` output), `rtl/patched/msx_system.sv` + `.diff` (the loader in `memory_upload`'s place, the vendored loader kept behind `MSX_UPSTREAM_LOADER`, the bundle's ports), `rtl/msx_top.sv` (the bundle connected), `core.toml` `rtl` (`rtl/own/msx_loader.sv` in; `rtl/patched/memory_upload.sv`, `lib/crc32.sv` out), `measure/variants.tcl` and `sim/lint.sh` in step (lint also elaborates the `MSX_UPSTREAM_LOADER` list), `app/lib/msxload.{h,cc}` (the tables from the packs, the ROM bytes into system memory by `ddr_write`, the CRC search in `vampier.db` with the menu override, the error codes, the sequence of 4.2 under B; static buffers, 9.5), `app/sdk.toml` (its source), `app/tests/` (host tests), `sim/loader/`, `app/tools/make_notice.py` ("replaced by") | The equivalence bench of 9.5 (per bitstream package, outputs compared, all cases, the controls); R1's figure: the OOC tables of WP-R1's push against the push before it (R1 is in every variant then) | L |
| WP-R3 | Keys by the app (R3) | `rtl/own/keyboard.sv` (module `keyboard` with the vendored ports, `peripheral/keyboard.sv:23-36`: a 16 x 8 matrix set and cleared by the events on `ps2_key` (the app's KEY events and the base's RAWKEY events through one crossing, 9.5), `pause` toggled by one of them, `upload_memory` unused; so `ppi.sv` and `msx_system.sv` stay as they are. No read port, whatever Q-P14 answers: a savestate is taken from the menu, where every USB key is up, so the app's copy of its own keys is the state), `app/desc.toml` `[rawkeys]` (the USB keyboard by position: HID usage -> row * 8 + column for 128 codes, `mod`, `caps_usage`, as the Amiga core's `desc.toml:459-475`; event mode, no code), `app/lib/msxkbd.{h,cc}` (the meaning of the KEY register's 10 bits and of the RAWKEY codes, the copy of the app's own keys, C64 keys by position per layout, typing by character from the tables of 4.1, kana by the KANA LED in STATUS b5, the options [87:90], [93:94] of 9.5 as app settings), `sim/kbd/`; in its end commit `core.toml` `rtl` (`rtl/own/keyboard.sv` for `peripheral/keyboard.sv`), `measure/variants.tcl` (`msx2_wd_kbd` retired: the entry it drops is gone) with `measure/stub/keyboard.sv` (lint step 6 turns an unused stub red, `sim/lint.sh:180`), `app/desc.toml`, `app/sdk.toml`, `app/tools/make_notice.py`; R3's figure from the OOC tables of its push | Equivalence: vendored `keyboard.sv` fed PS/2 events against ours fed the app's events: the same matrix for every key of both layouts and every character of every table; the `[rawkeys]` table: every HID usage of a full USB keyboard lands on its MSX position (host test); control: one table entry changed fails | M |
| WP9a | App core for the first picture | `app/lib/msx.cc` (hooks, F5 list of all 252 with the split of 9.4, load through `msxload`, errors as messages), ROM lookup by name (4.4), `mkmachines.py` + `machines.inc` (each machine's bitstream), `app/desc.toml`, `app/sdk.toml`, record 8 of 4.3; the status word written at every start with upstream's defaults (MiSTer's status bits start at 0) and committed (9.5) | app host tests: load order, lookup by name, every machine's devices inside its bitstream's set, the answer for the other bitstream's machines (9.4); `core_round` in the emulator | M |
| WP-M1 | **Turn 1 of `msx` (9.1): MSX1 on the board** | `core.toml` of `msx` as MSX1 (`rtl`, `defs` without `MSX_V_MEASURE`), `rtl/stub/msx1/` (V99, TC8566AF, RTC, S1985, Matsushita, Kanji12, rensha, MSX2 mapper RAM: the idle versions WP4 measured, now built), N7 in `rtl/patched/msx_system.sv`, `layer2_msx.v` with `msx_top` and every block of 9.1 wired; `build.tcl`'s OOC loop and host-switch passes off for turns (`measure/variants.tcl` brought in step with the MSX1 list when a lever question runs it); `sim/lint.sh` step 6 in step; pre-release `msx-<sha8>` once green | S2 in the whole-machine bench with this `rtl` list; S3 on the builder (LUT, tiles, WNS >= 0, the 100 MHz domain); Alex boots C-BIOS MSX1 (EU, JP, BR) to its logo on HDMI, photo in `msx.md`, and an MSX1 of his own ROMs to BASIC with both keyboards (9.1) | M (integrator, + builder, Alex) |
| WP7 | Cache (P4; with WP3b: block 5 of 9.1) | `rtl/msx_mem.v` cache (3.4), write queue with combining, ch2 (flash), invalidate (INVAL at `0A6`, 9.5), STATUS b7 "no machine write in flight", the bypass (CTRL b3, 9.5), statistics | S4 in the whole-machine bench with the four controls of 3.6; held share on the board | L |
| WP-R2 | Saves by the app (R2) | `rtl/own/msx_devram.sv` (RTC, S1985, Matsushita RAMs: loaded under the reset hold after STATUS b3 has fallen (4.5), saved in form (a) or (b) of 4.5, chosen in its spec before coding; (a) fills the reserved term `dev_win` of `rtl/msx_clk.v`, (b) adds the patched device copies; the registers at the reserved NV offsets and page 2 of 9.5; `osd_status`, `status[28]`, `status[38]` then mean nothing: the options are the app's), `rtl/patched/msx_system.sv` (`nvram`, `nvram_hps` out), `rtl/msx_top.sv` (`blockDevMux`'s NV side out), `app/lib/msxnv.{h,cc}` (load before the release; save on menu open with "Autosave SRAM", the task "Save SRAM", `media_flush`/`media_pending`; the names of 4.5, under B media decision D5; flash images of 8 MiB + 1 sector; built 2026-12-21 by the media work), `sim/nv/` (new), OOC variant | Equivalence: the vendored `nvram` + `nvram_hps` with a scripted Main_MiSTer against the app on the same machine run: byte-equal files for SRAM, RTC, S1985, Matsushita, flash; a load restores the same memory; controls: a dirty image not saved, a read before the queue is empty, a changed byte; app host test of names and triggers | L |
| WP-R4a | Disk: sector buffer, `.DSK` service, WD279x face (R4) | `rtl/own/msx_secbuf.sv` (the buffer of 3.2, the link to the app), `rtl/own/msx_wdface.sv` (registers, commands, status, DRQ/INTRQ in machine clocks; every `model` style of `fdc.sv`, the Philips cartridge VY0010 included), patched `devices.sv`/`msx_system.sv`/`msx_top.sv` (the WD half of `dev_FDC`, `fdd`, `blockDevMux` out), `app/lib/msxdisk.{h,cc}` (Disk A/B, read, write, write-back; weighed and decided: the DISK block is the base's `[sector_media]` mailbox, `msx_secbuf.sv:22-35`; the app half is the media work of 2026-12-21: `msxdisk` geometry, blank images, the read-only bit and the drain, `msx.cc` the ops and `media.poll`), `app/tools/mkdsk.py`, `sim/fdc/`, OOC variants; in both bitstreams | Equivalence at register level: vendored WD2793 + `fdd` on a `.DSK` against face + buffer + the app's service model, every command, each style, both drives, timing within a stated tolerance; S7 in `sim/machine/`: C-BIOS with `cbios_disk.rom` boots, reads, writes a `.DSK`, the write-back equal; control | L |
| WP-R4b | TC8566AF face (R4) | `rtl/own/msx_tcface.sv` (GPL-3.0-only where derived from the TC code): µPD765 commands, MFM only (an FM command ends after two index holes with IC = 01 and MA: N4 TC), units 0 and 1 (2 and 3 end in a seek error: N5); MSX2/2+ only | Equivalence with the vendored TC chain for MFM commands; the FM and unit-2/3 answers against their rule (a recorded difference to upstream); our Z80 program in `sim/machine/` (read ID, read and write a sector); S15 with a Panasonic ROM on the board | L-XL |
| WP-V | Second core id `msx2` | `app/tools/make_variant.py`, `cores/msx2/**` (generated, committed on `main`, outside `[fork] cores`: 9.4), its identity (`msx2`, name "MSX2", `short` `MSX2`; the ID register "MSX2" = `32'h3258534D` in `layer2_msx2.v` where `layer2_msx.v:295` has "MSXC", the same four characters in `desc.toml [core] id` and `gateware.toml [identity] id`: the base refuses to release a core whose ID block differs, `coreapp/src/run.cc:860-868`; the alternative MultiCore's A500/A1200 use, one ID with `id_shared` and `[id_feature]` reading VARIANT (`core-app-guide.md:311,318,431`), is WP-V's to weigh; VARIANT = 2; `desc.toml` name, title, folder, store), its record 8 list; `build.tcl` runs the `full` OOC, the variant loop and the three host-switch passes only where `measure/variants.tcl` exists (`build.tcl:102,135,190` run them unconditionally today), so `msx2`'s builder run is the flat flow alone; the variant table read by `sim/lint.sh` and `sim/machine/` too (nothing elaborates `cores/msx2/` locally otherwise); README, BUILD, PROVENANCE and LICENSING name both cores (`docs/upstream/fork.md`, "A second core") | `make_variant.py --check` from `app/tests/test_vendor.cc` (CI): every file of `cores/msx2/` equals its source or the generator's output, nothing else there; control: a byte changed in the copy fails; `ci/lint.sh core:msx2`, `tools/build_core.sh msx2 --stage-only` | M |
| WP-F2 | **Turn 1 of `msx2` (9.1): MSX2/2+ on the board** | the MSX2/2+ variant in the generator (`N_OPLL = 1`, both faces, `rtl/stub/msx2/dev_tms.sv`), `cores/msx2/` regenerated, `trx64.toml` `cores = ["msx", "msx2"]` on branch `m1` for its builder runs, on `main` once its flat build is green (risk 15) | S2 for MSX2 and MSX2+ in the whole-machine bench; S3 on the builder; Alex boots C-BIOS MSX2 and MSX2+ on the board. Decisions 8 and 9 asked here with the measured build | M (integrator, + builder, Alex) |
| WP9b | ROM scan and SHA1 index | task "Scan ROM folder", `roms/.sha1index`, "SHA1 differs", the other core's `roms/` (4.4), `--files-old` for record 8 | app host tests (lookup by SHA1, the other folder) | S-M |
| WP11 | Cartridges (P6) | slots A/B, mapper by CRC with the menu override, firmware cartridges (FM-PAC, GM2, SCC, SCC+, MegaSCC, MegaRAM, FDC VY0010), flash images | S6: generated banked ROMs per mapper on the machine bench; ASCII8-SRAM saved only after a change; a flash case; FM-PAC beside a built-in MSX-MUSIC refused with a message (L2) | L |
| WP13 | Cassette (P8) | CAS into the cassette area (3.2), size and strobe at the reserved TAPE offsets (9.5), tape controls; the options [9], [40], [42] of 9.5 (the ADC source only if the host's `adc_*` input of `layer2` can carry a cassette signal: WP13 reads it; otherwise that option goes to Alex as a drop) | S8: our `.CAS` with C-BIOS | S-M |
| WP14 | Picture (P9) | geometry, interlace, PAL/NTSC, `video_set_system` | S9: TMS screen 2, V9938 screens 5/7/8 hashes | M |
| WP15 | Sound (P10) | decimator, silence under halt | S10: PSG, SCC, OPLL tones | S-M |
| WP16 | Joysticks, pad, mouse (P11; keys are WP-R3) | joystick and pad mapping, mouse (the reserved MOUSE offsets, 9.5); before it builds input of its own it weighs the base's `[mouse]` sink (`coreapp/src/mousesink.h`, the USB mouse) and `[pad]` (`pad.h`, USB pads); the options [13], [84:86], [95:96] of 9.5 | S11: joystick and mouse bits | S-M |
| WP17 | Clock (P12) | RTC vector from `wall_time` (MSX2/2+) at the reserved RTC offsets (9.5) | S12: time after start; RTC RAM across a restart (board) | S |
| WP18 | Menu and media (P13) | icons of both cores, slots, persist, progress, Reset, power cycle; the other bitstream's machines (pointer, or the switch if MultiCore gives it: decision 6); the options [26], [41], [57:83] of 9.5 and every option no earlier package took | S13 on the board | M |
| WP19 | Savestates (P14) | **Dropped 2026-12-18** (Q-P14: out, "Dann raus."). Was: the state ports as block 11 of milestone 1, save and load in both apps | S14 not built | - |
| WP20 | Board sessions | photos, notes into `msx.md` | S15 per bitstream (with Alex's ROMs) | S (Alex) |

**After milestone 1** the open work is the app parts (WP9b, WP11, WP13-WP18, the app halves of R2 and R4), the
equivalence benches and the board sessions (WP20); their gateware is in milestone 1. The media work of 2026-12-21 (`docs/handover/media-plan.md`,
packages M1-M5, merged into `m1`, `docs/handover/media-integration.md`) built WP11's app side and the app halves of R2 and R4: `.rom`
cartridges, firmware cartridges, `.dsk` disks, the save images; untried on the board (3.3 of the plan), the benches of WP-N after it. Size by option B's own work: R1 L, R2 L, R3 M,
R4a L, R4b L-XL, WP-V M, WP-M1 and WP-F2 M each.

### 9.3 Who writes what, simulation, reviews, local load

- **The integrator** (one agent) owns `layer2_msx.v`, `rtl/msx_regs.v`, `rtl/msx_clk.v`, `rtl/msx_top.sv`, `rtl/msx_package.sv`,
  `rtl/patched/msx_system.sv` + `.diff` and every vendored copy two blocks change (`devices.sv`, `msx.sv`), `rtl/stub/`, `msx.xdc`,
  `core.toml`, `build.tcl`, `measure/`, `app/gateware.toml`, `sim/lint.sh`, `sim/l2/`, the licence files (`app/data/NOTICE`,
  `app/tools/make_notice.py`, `app/tests/test_vendor.cc`, `PROVENANCE.md`, `LICENSING.md`), `trx64.toml` on `m1`, the progress in `msx.md`.
  It merges the coders' branches in the order they are ready, wires each block, pushes every turn and holds the landing order. A coder who
  needs a change in these files hands it over (a hunk or its spec) and never edits them. Its first act after WP3a lands: every register
  range of 9.5 declared in `gateware.toml`, so each library's `DRV_` names exist before its block does.
- **Coders**, each in a worktree of its own cut from `main`, write only their paths of 9.1 and their own: R1 `app/lib/msxload.{h,cc}`,
  `app/tests/test_msxload.cc`, `sim/loader/`; R2 `app/lib/msxnv.{h,cc}`, `sim/nv/`; R4a `app/lib/msxdisk.{h,cc}`, `app/tools/mkdsk.py`,
  `sim/fdc/`; R4b `sim/fdc/tc/`. They commit in their worktree and push no branch that changes files outside `app/` and `sim/` (each such
  push orders a builder run). **The app coder** (the first picture: WP9a, R3's open points: held mode, WP3a's `DRV_` names) owns
  `app/lib/msx.cc`, `app/lib/msxkbd.{h,cc}`, `app/desc.toml`, `app/sdk.toml`, `app/tools/mkmachines.py`, `app/lib/machines.inc`; the others
  hand their `desc.toml`/`sdk.toml` lines to it. **The bench coder** owns `sim/machine/`. `app/lib/` stays one link unit (`ci/lint.sh:147`):
  every non-static symbol carries its library's prefix.
- **Whole-machine simulation** (skill §1a.2): `sim/machine/` grows into the whole core: `sim/l2`'s layer2 harness as its top, the DDR2
  latency model of 3.6 on `c_*` and `e_*`, the app's libraries compiled for the host on `cw_*` (`msxload`'s tables and ROM bytes, the status
  word, KEY), frames hashed from the frame buffer; per bitstream (MSX1 from `core.toml`, MSX2/2+ from the generator's table). It takes on
  S2, S4 (against the first mode's ideal memory, with the four controls of 3.6), S7, S8, S10, S11, R2's device-RAM round trip and the reset
  contract of 9.5 as the blocks can run them. It runs beside the turns and never holds a push; its failures are causes like the reports'.
  Before a push only: `sim/lint.sh` (both lists), the yosys implicit-net check (skill §3), `ci/lint.sh core:msx`.
- **Unit benches:** *stay*, beside, never holding a push: the equivalence benches `sim/loader/`, `sim/kbd/`, `sim/nv/`, `sim/fdc/` (their
  reference is the upstream module the design no longer holds, so the whole cannot check them) and `sim/cpu/` (the changed CPU, a
  proven-risky part). *Frozen as landed* (no new checks): `sim/l2/` (later registers are checked in `sim/machine/`), `sim/kbd/`, `sim/cpu/`.
  *Dropped:* `sim/ddr/` and `sim/mem/` (hub, adapter and cache are checked in the whole, S4).
- **Reviews** (skill §1a.4): one per turn, of the integrated design, none per block. It reads push N's diff as one design (each new port's
  consumer, its clock and reset, each crossing and its constraint), turn N's reports (LUT per hierarchy against 6.1, failing paths to their
  cells, congestion, DRC, CDC), whether every cause of turn N-1 is fixed and nothing was changed on a guess, the whole-machine bench on the
  same commit, and the docs in step. Its findings join turn N+1's causes; it never holds the builder.
- **Every agent:** past ~250k tokens of context it finishes the step, commits its own paths (never `git add -A`) and writes a hand-over.
- **Local load** (Alex, 2026-12-18): by day every local build and bench runs under `nice -n 20`, at most two jobs, one heavy bench at a
  time, quick forms only; full runs (the whole-machine bench, the equivalence benches, full lint) at night; Vivado on the builder at any
  time.

### 9.4 Two bitstreams

**What the SDK and the pipeline support (read).**
- One core id is one folder, one key, one bitstream, one `.cor`: `tools/build_core.sh:57-58` stages `cores/<id>/` and nothing else of
  the fork; `ci/keys.py` `specs()` hashes `cores/<id>` without `app/`, `sim/`, `logo/`, `core.toml`, plus the blocks; `ci/release.py`
  releases each id of `[fork] cores`. Nothing builds two bitstreams from one id, and a fork may not add a block (`ci/upstream.toml`:
  `blocks/*` is upstream's).
- A fork may hold several ids: `trx64.toml` `[fork] cores` is a list, `ci/dispatch.py:48` gives each a lane, `tools/new_core.py`
  ("a further run ... ADDS the id") and `docs/upstream/fork.md` "A second core in the same repository". `new_core.py` copies
  `cores/example/`, not our core, so it is not the tool here.
- So B is **two core ids, `msx` and `msx2`**.

**Which is which.** `cores/msx/` stays the one folder that is edited (the vendored tree, `rtl/own/`, `rtl/patched/`, `measure/`, every
bench) and builds **MSX1**; `cores/msx2/` is generated from it and builds **MSX2/2+**. Why: MSX1 is the smaller design and the likelier first
picture (9.1); `msx` keeps its entries and pre-releases; `msx2` is the generated one (WP-V, in milestone 1). The cost (risk 8): every
change under `cores/msx/` outside `app/`, `sim/`, `logo/` moves `msx`'s key, also for MSX2/2+-only files (WP-R4b, the TMS stub), so the
builder builds MSX1 once more; `msx2`'s key moves only for the files it holds.

**The generator** (`cores/msx/app/tools/make_variant.py`, `python3 -I`, outside the key; WP-V):
- Input: the variant table in the generator: id `msx2`, name "MSX2", `short` `MSX2`, `defs`, the `rtl` list. Record 8 is not in it:
  `core.toml` `install_stage` and `install/make_files.py` are copied, and `make_files.py msx2` stages the MSX2/2+ set (4.3).
- Output: `cores/msx2/` with exactly what the variant compiles and packs (each file its `rtl` list names, `rtl/gen/*.mem`, the XDC, `build.tcl`, `install/`),
  `layer2_msx2.v` (module renamed, the ID literal "MSX2" and VARIANT 2: WP-V), `core.toml`, the app (sources and tools its build needs; `desc.toml` and `sdk.toml` with the new
  identity, `gateware.toml` with the same ID, `ue2emu.toml`), `logo/`. No `measure/` (`build.tcl` runs the `full` OOC, the variant loop
  and the host-switch passes only where `measure/variants.tcl` exists, so measurements stay in `msx`'s build), no `sim/`, no vendored-tree
  test: the master's S1 proves the tree, `--check` the copy. `cores/msx2/` is committed on `main` from WP-V on, outside `[fork] cores`
  (as `cores/example/` is), so a rebase never regenerates it on a long branch; `sim/lint.sh` and `sim/machine/` read the variant table.
- `--check` runs from the master's `app/tests/test_vendor.cc`, so CI runs it. Equal files cost git no space (one blob).
- If core-example ships `[[variant]]` (12), the table moves into `core.toml` and `cores/msx2/` and the generator go; the app and the split
  stay.

**The machine table split.** `mkmachines.py` writes each machine's bitstream into `machines.inc` (1: the 131 MSX1, 2: the 121 MSX2 and
MSX2+); both apps carry all 252 (the same table, 4.1). Each bitstream's device set is fixed by its package parameters and stubs: MSX1 has
the TMS, PSG, PPI, WD face, Kanji, latch port; MSX2/2+ the V99, RTC, mapper RAM, S1985, Kanji and Kanji12, rensha, Matsushita, reset
status, both faces, one OPLL; both the cartridge devices of decision 1. WP9a's host test proves every machine's devices lie inside its
bitstream's set and every cartridge type runs in both, except FM-PAC beside a built-in MSX-MUSIC (L2: refused with a message). The app
learns its bitstream from the variant register (WP3a), never from its own build, so app and bitstream cannot disagree.

**A machine of the other bitstream, until a core switch exists.** Both cores list all 252 machines, the other core's marked "(core
MSX2)" or "(core MSX)". Choosing one changes nothing and says "<machine> runs in the core MSX2. Return to the host menu and start that
core." With MultiCore's core switch (decision 6) the same entry calls the switch with the machine as start argument; nothing else
changes. The ROM lookup also searches the other core's `roms/` (4.4), so one ROM set serves both; saves stay in each core's `saves/`
(a cartridge played in both cores has a save file in each).

**Outside the fork.**
- **Builder: nothing.** The row `msx` takes any entry `^([a-z][a-z0-9_]{1,23})-([0-9a-f]{16})$` with the lane `bits:{id}`, up to 32 per
  order (trx64mc-builder `pull/config.py:49-51`, `1ba07f6`), and computes the names with this repository's `ci/keys.sh --data`, which
  covers every id of `[fork] cores`. Cost: a push that moves both keys orders two Vivado builds, each a heavy slot shared with
  MultiCore's rows.
- **GitHub: nothing new.** The environments `vivado` and `bitstreams` are per repository and exist; the pipeline makes `msx2-<sha8>`
  pre-releases and `bit-msx2-<key>` entries; `keep_prereleases` counts per core.
- **Steps:** `trx64.toml` `[fork] cores = ["msx", "msx2"]`: on a branch for `msx2`'s builder runs (WP-V, WP-F2), on `main` with WP-F2's green
  flat build (risk 15). The registry when `[registry] publish` is turned on
  (Alex's step; off today): `tools/register.py` registers the ids of `[fork] cores` at that moment, so it runs after `msx2` exists, or
  again after it (the registry team merges the change).
- **Requests (12):** core-example `[[variant]]` (wanted, not needed); MultiCore's core switch (decision 6).

### 9.5 The register map under B and the loader's contract (WP3a, WP-R1)

The app's only register path is the window `cw_*` (17 address bits, `blocks/contract/layer2_ports.txt`); `msx_regs.v` decodes page 0 and
forwards page 6 today (`msx_regs.v:94-100,122,142`). WP3a builds this map whole; in milestone 1 `msx_regs` forwards each reserved range
to the block of 9.1 that owns its registers, as it forwards page 1, and the integrator declares it in `gateware.toml` (9.3).

**Page 0** (offsets from `0x101A0000`):

| Offset | Register | Dir | Content | Built by |
|---|---|---|---|---|
| 000-03F | ident, IRQ, DDR_CAL, GEOM | | as today (the decode, `msx_regs.v:122-160`); ID "MSXC", `msx2` "MSX2" (WP-V) | kept |
| 0A0 | CTRL | RW | b0 reset hold -> `status[0]`; b1 halt; **b2 load hold** -> `upload_reset` (9.5 below). b0 or b2 opens the gate under halt (3.3); **b3 cache bypass**: every access misses, the uncached path (WP7; for a board fault without a new build). The app changes its own bits only (read-modify-write, as `msx.cc` `ctrl_hold` does) | WP3a; b3 WP7 |
| 0A1, 0A2 | VMODE, PICTURE | RW | as today (PICTURE until the test picture goes at WP-M1) | kept |
| 0A4 | STATUS | R | b0 in reset (CTRL b0 or b2, or no lock); b1 held (3.3); b2 MMCM locked; b3 load done: a machine-side flag synchronised back, set after >= 4,096 advanced machine clocks with `load_hold` high (twice the 2,048 Matsushita needs) and cleared only after two advanced clocks with `load_hold` low, so `sram_init` has fallen (`msx_system.sv:189`; fix check F4); b4 key busy: a KEY event not yet taken on `msx_clk`, or RAWKEY's queue not empty; b5 KANA LED; b6 CAPS LED (`led_kana`, `led_caps` of `msx_top`); b7 no machine write in flight (WP3b's bridge, then WP7's queue; reads 1 until WP3b) | WP3a; b7 WP3b, WP7 |
| 0A5 | VARIANT | R | 1 MSX1 (`msx`), 2 MSX2/2+ (`msx2`): a parameter of the layer2, set by the generator; the app learns its bitstream here (9.4) | WP3a |
| 0A6 | INVAL | W | any write: WP7's cache drops every line (after R1 or R2 wrote system memory behind it) | WP3a (register), WP7 |
| 0A8-0AB | FRAMES | R | as today | kept |
| 0B0-0B1 | KEY | W | `ps2_key[9:0]`; the write of 0B1 flips `ps2_key[10]` (the event, as hps_io's toggle); crossed by that toggle into `msx_clk`; the meaning of the 10 bits is WP-R3's | WP3a (register), WP-R3 (meaning) |
| 0B2 | RAWKEY | RW | W: one event `{release, code}` of the base's `[rawkeys]` into a queue of 16 on `cpu_clk`; R b0: room for 8 more (count <= 8), the base writes up to 8 only then (`rawkeys.cc:98-112`). On `cpu_clk` because the base writes while the machine is frozen (the releases at menu open, `rawkeys.cc:272-281`). The queue drains one event at a time into KEY's crossing, a pending KEY event first; STATUS b4 covers both. Reads 0 and is never written until WP-R3's `[rawkeys]` exists. As the Amiga core's RAWKEY (`amiga_input.v:103-133`) | WP3a (queue), WP-R3 (codes) |
| 0B4-0B7 | MOUSE | W | reserved: `ps2_mouse[23:0]`, the write of 0B6 flips `[24]` | WP16 |
| 0C0-0CB | video | | as today | kept |
| 0D0-0DF | STATUS_WORD | RW | `status[127:0]`, byte i = bits `8i+7..8i`; bit 0 comes from CTRL b0, bit 27 is held 0 (2.1) | WP3a |
| 0E0 | SW_COMMIT | RW | W: request; the 16 bytes are copied into a shadow on `cpu_clk` and taken by a request/acknowledge handshake into a register on `msx_free` (it runs while the machine is frozen; the machine reads it on `msx_clk`, the same clock gated, so the whole word changes between two machine edges). A request while one is in flight is merged: when the acknowledge returns, the newest word goes out. R b0: in flight or pending. The base applies live settings at once with the machine frozen, so two changes in one menu session are two commits (fix check F1) | WP3a |
| 0E4-0EC | RTC | W | reserved: `rtc[64:0]`, the write of 0EC flips `rtc[64]` | WP17 |
| 0F0-0F7 | TAPE | W | reserved: SIZE and the index-5 strobe (3.5) | WP13 |
| 100-13F | DISK | RW | the base's `[sector_media]` link (`rtl/own/msx_secbuf.sv:22-35`, `app/gateware.toml` block `disk`): units at 100/108 (+1 read only, written by `lib/msx.cc`), FEATURES 110, mailbox 114/118/11C, STATUS 120 | WP-R4a |
| 140-17F | NV | RW | reserved: the device-RAM path of 4.5 | WP-R2 |
| 180-1BF | STATS | R | 180-183 MSX_HZ: `msx_free` edges per second of `cpu_clk` (21,477,27x; it gives the MMCM a load before WP-M1 and a board check); 184-187 held clocks; the rest reserved for WP3b/WP7 (fills, writes, queue high water) | WP3a; WP3b, WP7 |

**Page 1** (`0x101A1000-0x101A1FFF`): **the loader page**, write only (reads 0). `msx_regs` forwards a write as `ld_we`, `ld_addr[11:0]`,
`ld_wdata[7:0]` on `cpu_clk`, as it forwards page 6 to the host's pixel layer, and only while CTRL b2 is set, so a stray write cannot
reach a running machine. The byte map inside the page (the tables below need ~750 bytes) is WP-R1's, written down in the header of
`rtl/own/msx_loader.sv` and in `app/lib/msxload.h`; `gateware.toml` declares the page as one block (`loader`) so the app names its base.
**Page 2** reserved for WP-R2's form (b). **Page 6** the host's pixel layer, as today. Everything else reads 0.

**The bundle** (layer2 -> `msx_top` -> `msx_system`): `cpu_clk`, `ld_we`, `ld_addr`, `ld_wdata` (the write side, `cpu_clk`), `load_hold`
(CTRL b2 synchronised to `msx_clk`), `status[127:0]` and `ps2_key[10:0]` (machine side, after their crossings); `led_kana`, `led_caps` back.
KEY and RAWKEY share one crossing into `msx_clk` (one event path into R3's keyboard); the status word crosses into `msx_free` by its
handshake. The tables are written on `cpu_clk` and read on `msx_clk`, two asynchronous groups (2.3). They are quasi-static: written only under the
load hold, with the machine in reset. `msx.xdc` and the loader's header say so; no path between them is timed.

**Who builds what.** WP3a: `msx_regs.v` (decode, the forward, the registers above), `msx_clk.v` (gate, crossings, counters), `layer2_msx.v`
(the bundle wired to the `msx_top` instance), the bundle's ports on `msx_top.sv` (unconnected inside; unused inputs pass `sim/lint.sh`,
whose warning classes do not include them, `sim/lint.sh:81-90`), `msx.xdc`, `gateware.toml`. WP-R1: only what sits behind the bundle:
`msx_loader.sv`, its instance in the patched `msx_system.sv`, the connection inside `msx_top.sv` (after WP3a's commit), the page's byte
map, `msxload`.

**What the loader drives: every port of `memory_upload`** (`memory_upload.sv:19-60`; consumers in `rtl/patched/msx_system.sv`). Each is
a table the app writes, live RTL, or tied:

| Port | Read by | Under R1 |
|---|---|---|
| `active_block` (`lay_slots[layout_id]`) | `msx_slots` (`msx_slots.sv:113-128`) | table: 64 x 20 bits in LUT RAM with an **asynchronous read**, as upstream (`memory_upload.sv:220,263`): `layout_id` is combinational from the CPU address and the result is used in the same clock, so a block RAM's extra clock breaks every slot access |
| `active_block.external` | nothing | tied 0, as upstream (`memory_upload.sv:277`) |
| `active_block.mapper`, firmware switch | `msx_slots` | **live RTL:** `fw_block[layout_id] && !firmware_sw ? MAPPER_NONE : mapper` (`memory_upload.sv:271-274`); `firmware_sw` is `status[26]` (`msx_config.sv:97`) and changes while the machine runs; `fw_block` is 64 table bits |
| `active_RAM` (`ram_slots[ref_ram]`) | `msx_slots` | table: 16 x 45 bits, LUT RAM, asynchronous (`:223,264`) |
| `lookup_SRAM[4]` | `msx_slots` (`:116`), `nvram` (`nvram.sv:91-96`) | table |
| `io_device[32][3]` | the devices; `msx_system.sv:560-564` (FDC), `:447-449` (`nvram`'s enables) | table (96 entries; the app writes all of them) |
| `io_memory[8]` | `kanji.sv:39-40`, `kanji12.sv:36-37` (Kanji in 34 of the 252) | table (set at `memory_upload.sv:579-586,864-866`) |
| `slot_expander[4]` | `msx` (`msx.sv:67,312`) | table |
| `msx_config` | `msx.sv:183-193` (clock select, wait count, CMOS Z80, VDP I/O wait); `blockDevMux.sv:80-86` (FDD sides) until WP-R4a | table |
| `reset` (`upload_reset`) | `hard_reset`, `sram_init`, `reset` (`msx_system.sv:187-192`) | **live:** `load_hold` |
| `main_RAM`, `main_ram` | `msx_slots.sv:141,156` | tied (`en` 0): only `PANASONIC_RAM` sets them (`memory_upload.sv:987-990`), named only by NIA-2001, FS-A1GT, FS-A1ST, all out of scope; the bench confirms no in-scope pack sets them |
| `fw_switch` | the menumask only (`msx_system.sv:162`) | not in RTL: the app shows the firmware switch setting from its own tables (`fw_mapper` feeds only this, `memory_upload.sv:272-273`) |
| `flash_area[4]` | `nvram` only (`nvram.sv:98-122`) | tied 0 until R2 (`nvram` inert); the app computes it, R2 uses it, the bench compares it |
| `upload`, `memory_bus` | `system_memory`'s ch1 mux (`system_memory.sv:61-64`) | tied 0 / idle: the app writes system memory through `ddr_write` |
| `ddr3_addr`, `ddr3_rd`, `ddr3_request` | the DDR3 mux before the tape (`msx_system.sv:330-333`) | tied 0: the tape alone uses `ddram.sv` |
| `kb_upload_memory` | the keyboard | idle (R3's tables are the app's) |
| `load_sram` | `nvram`: `hold = load_sram \|\| ...` (`nvram.sv:256`), `load_rise` | **tied 0** (1 keeps the machine in reset) |
| `upload_busy`, `upload_pending` | `nvram` (`msx_system.sv:450-451`), `msx_system`'s port `upload_busy` | tied 0 |
| `machine_id`, `rom_crc[2]` | `nvram_hps`'s IDs and keys (`msx_system.sv:432-436`) | tied 0 until R2 (EXT idle) |
| `error` | `info`, `info_req` (`msx_system.sv:167-168`) | tied `ERR_NONE`: the errors are the app's |
| `done`, `cart_report[2]` | `cfg_report` only (`ifdef MSX_CFG_REPORT`, never set) | tied |

Inputs R1 drops: `ioctl_*` of indexes 1-4 and 6, `rom_eject` (`status[10]`) and `reload` (`msx_config.sv:125`: the app reloads itself
when a cartridge changes), `cart_conf`, `sdram_sz`, `nv_wait` (`!nv_upload_ok`). Inputs that stay: `layout_id` (the read address),
`firmware_sw`.

**`nvram` until R2 removes it** is inert, and that is the intended state: with `load_sram` 0 there is no `load_rise`, `gen` stays 0 and
nothing is mounted (`msx_system.sv:427`); with the EXT port idle `main_seen` never rises, so `S_WAIT_ACK` is never entered
(`nvram.sv:307`) and `valid` stays 0; `osd_status` and `status[38]` held 0 start no save (otherwise a request passes `S_OWNER` with
nothing to do and holds the CPU one clock through `pause`, `nvram.sv:257,263-264`). The R1 bench checks that `nv_busy` stays 0.

**The reset contract.** CTRL b2 drives `upload_reset`, so `reset`, `hard_reset` and `sram_init` together; CTRL b0 drives only
`status[0]`, which does not reach `sram_init` (`msx_system.sv:188-189`). `sram_init` fills the device SRAMs with FFh: Matsushita needs
>= 2,048 clocks (`init_cnt` of 11 bits, `matsushita.sv:111-116`), the RTC 64 (`peripheral/rtc.sv:441-452`), the S1985 one
(`s1985.sv:85-86`). At run time it is the only FFh fill: the `initial` contents (`matsushita.sv:109`, `s1985.sv:62`, `ram_v`) count once,
at configuration, so every load after the first needs it. **The load sequence:** CTRL b0 and b2 set; the app writes the tables
(page 1) and the ROM bytes (`ddr_write`); it waits for STATUS b3; it clears b2 and waits for b3 = 0 (`sram_init` has fallen, b0 keeps
the machine in reset; a device-RAM write before that is wiped, 4.5); R2 loads the save images and device RAMs (upstream also loads them after `upload_reset`, through `nvram`'s hold); cache invalidate (WP7);
b0 cleared. A b0 hold alone (the base's Reset) keeps the SRAMs, as MiSTer's `status[0]` does.

**Both loaders in one tree** (WP6's second mode). The patched `msx_system.sv` keeps `memory_upload` behind `ifdef MSX_UPSTREAM_LOADER`
(fed by `ioctl_*` and `ddram.sv` as today) and instantiates `msx_loader` otherwise. Only benches set the define; `core.toml` `defs` never.
R1 enters the `rtl` list at WP-R1's end (`rtl/patched/memory_upload.sv` and `lib/crc32.sv`, used by nothing else, leave it; the benches
add both). The flat bitstream does not change until WP-M1 (`msx_top` is out), and every OOC variant measures R1 from that push on, so
R1's figure is that push's tables against the push before; no `msx1_r1`/`msx2_r1` variants.

**The equivalence bench** (`sim/loader/`, WP-R1):
- **Per bitstream package.** Free device copies come from `MSX::dev_slots` of the build's package (`memory_upload.sv:176-178`), so
  `ERR_DEVICE_MISSING`/`ERR_MISSING_SOURCE` (`:573,870`) and the FDC position (`:189,811`) depend on the `N_*`. The bench runs with MSX1's
  package and defines (`MSX_V_OPLL1 MSX_V_NO_TC`) and with MSX2/2+'s (`MSX_V_OPLL1`). `msxload` holds each bitstream's device-copy table and
  takes the one VARIANT names; the two runs keep it equal to the packages (example: FM-PAC beside a built-in MSX-MUSIC is
  `ERR_DEVICE_MISSING` only with `N_OPLL = 1`, which WP11 relies on).
- **Outputs, not encodings:** for each of the 64 `layout_id` and both `firmware_sw`: `active_block`, `active_RAM`,
  `lookup_SRAM[active_block.ref_sram]`; the 96 `io_device` entries, `io_memory`, `slot_expander`, `msx_config`, `flash_area`, the error
  code; the system memory image over `[0, final ram_addr)`: ROM bytes, the RAM power-on patterns (`:661-669`) and the FFh fills of
  SRAM and flash (`:689-692,736-740`).
- **Cases:** all 252 machines (C-BIOS real, stand-ins), the S5 variants, both firmware packs with all, one, none of their ROMs, the
  cartridges (ROM types by CRC and by override, firmware cartridges, flash areas, reload, eject, the firmware switch), and: an FDC
  cartridge in a machine with its own FDC (the restart through `fdc_cart_off`, `:817-823`); `ERR_FDC_PRESENT` (`:824-828`); a plain ROM
  without a DB entry, placed by its header (`:285-311`); `ERR_ROM_TOO_BIG` (`:756-759`, `ROM_MAX` 16 MiB, kept by R1; the app's 8 MiB
  limit is policy above R1); `ERR_NO_MEMORY` (`:932-936`, a synthetic pack over the limit, the same limit on both sides: the bench's
  32 MiB; the product's R1 limit is the hole of 3.2, a recorded difference no image within 8 MiB reaches); `ERR_NOT_SUPPORTED_CONF` for a
  newer pack (`:499-501`).
- **Controls:** a table entry changed, a ROM byte, machine i against j, a stale DB, the other package's device table.
- The reset contract is proven in the machine bench (WP6, 9.2).

**The app side's memory** (`sdk.toml` `heap_keep = heap_peak = 0` stays): static buffers in `msxload.cc`: `vampier.db` whole (65,208
bytes), the firmware pack's directory, configurations and ROM address table (<= 8 KiB), one ROM stream buffer of 16 KiB.

**Upstream's options** (`msx_config.sv:83-104`; in the patched `msx_system.sv:188-191,458-459`): each is built by a package or goes to Alex as a drop.
- [0] CTRL b0. [27] held 0 (our halt). [10] and [21] reset the machine directly (`msx_system.sv:190`): held 0 in the word; eject and
  reset are app actions. [9] tape rewind, [40] cassette source (file or ADC), [42] tape monitor: WP13. eject, [17:20] and
  [29:32] slot types: WP11 (the app reloads; R1). [13] joystick swap, [84:86] rensha speed, [95:96] mouse mode: WP16. [87:90]
  keyboard layout, [93:94] kana layout: WP-R3 (the app's translation). [28] "Autosave SRAM", [38] "Save SRAM": WP-R2. [26] firmware
  switch (shown only for machines that have it), [41] border, [57:83] the audio page: WP18 (WP15 for the mixer behind it). Reset: the base's
  Reset (CTRL b0).
- Out of scope already (no question): [55:56] R800 speed (no R800, N2); [11], [12], [15], [16], [22:24] OCM (Q2).
- The first picture (WP9a) writes all of them 0, MiSTer's start values, and commits.

---

## 10. Review findings and their disposition

Review: `docs/specs/msx-architecture-review.md`. Every finding was checked against the code before it was taken or refused.

| Finding | Disposition | Where |
|---|---|---|
| B1 NV protocol on `hps_ext_*` missing | **Accepted.** Checked `nvram.sv:189,253-254,264,316-329`, `nvram_hps.sv:63-86`, `msx_system.sv:155,423-430,481-496`. EXT port + `nv_service()` | 2.1, 4.2, 4.5, WP3a, WP10 |
| B2 no save under the menu freeze | **Accepted.** Checked `msx_system.sv:452-453`, `nvram.sv:254`; also the base's exits (`engines.cc:35-58`). Save window in the gate; the `msx_free` alternative refused (4.5) | 3.3, 4.5 |
| B3 staging on `ui_clk` breaks `ddram.sv`'s contract | **Accepted.** Checked `ddram.sv:65,69`, `memory_upload.sv:368-371,380`, `MSX.sv:602`. `ddram.sv` unchanged on `msx_clk` + adapter | 3.5 |
| I1 LUT basis | **Accepted** (step-1 report read: 13,236 LUT). **Partly refused:** "MSX1 fits": at the middle of the estimates MSX1 is ~2,000 over; it fits only at the low end. FDC split taken as a lever | 2.4, 6 |
| I2 BRAM figure | **Accepted** (vivado.log mapping read: host 17 RAMB36 + 15 RAMB18). **Partly refused:** a direct-mapped 16 KiB cache at 128 bits needs 4 RAMB36, not 2 (131,072 bits > 2 x 36,864); only 8 KiB direct-mapped saves | 2.4 |
| I3 Verilog wrapper cannot hold `msx_system` | **Accepted** (`build_core.tcl:82,84`). `rtl/msx_top.sv` | 2.1 |
| I4 `uart_rx` | **Accepted** (`msx_system.sv:247`). Vendored, input idle | 1.1 |
| I5 no per-block numbers from a green run | **Accepted** (`build_core.sh:87`, `bits.py:36`). Own `build.tcl` with OOC variants; upstream request | 2.5, 12 |
| I6 data inside the key | **Accepted** (`keys.py:38-41`). Two trees | 1.1 |
| I7 flash cartridges | **Accepted** (`ascii16x.sv:52-59`, `kuc.sv:84-87`, `nvram.sv:98`) | 3.4, 5, WP11 |
| I8 licences | **Accepted** (headers read: Wallner, MIT, GPL-2.0-or-later, `vdp_access_slots.sv:1-4`, `ps2mouse.sv:1-2`; C-BIOS 508,768 bytes, no licence file) | 1.1, 1.4 |
| I9 interface-array slice `:558` | **Accepted**; patched with an `N_FDC == 1` guard that both tools refuse | 1.3, risk 2 |
| I10 firmware pack by fixed IDs | **Accepted** (`memory_upload.sv:1044,1070-1071`) | 4.1 |
| I11 cartridge types without a decision | **Accepted** (`msx_config.sv:49-79`) | decision 1 |
| I12 ROM lookup package, `.DSK` tool, TC test, menumask, `nv_saved` | **Accepted.** P14 8 MiB limit **refused by design:** the copy engine works in chunks through the window | WP9, WP12, 2.1, 3.4 |
| I13 write-combining on `c_*` | **Accepted** (`ddr2_port.v:148,150-153`); plus a `c_en` gap after each command | 3.4 |
| Minor: `python3 -I createComp.py` | Accepted (`createComp.py:8`): `runpy` runner | 4.1 |
| Minor: vendor `clock.sv` | Accepted (`clock.sv:25-26`) | 2.1 |
| Minor: cassette index 5; firmware download starts an upload | Accepted (`msx_system.sv:500`, `memory_upload.sv:90`) | 3.5, 4.2 |
| Minor: DSP; base areas in `0x00...`; PAL lines; `mem_limit`; `eseRam` | Accepted: 35 + ~10 DSP; `api.md` 4.15.11; 576 lines; noted; `eseRam` stubbed (OCM-only, `mappers.sv:308-316`) | 2.4, 3.2, 5, 2.1, 1.2 |

**Second pass** (no blocking findings; all checked against the code):

| Finding | Disposition | Where |
|---|---|---|
| S1 EXT traffic while the gate is shut; release with the ack open | **Accepted** (`msx_system.sv:483`, `nvram_hps.sv:72-77`, `memory_upload.sv:73,479`, `nvram.sv:303-304`): STATUS `gate_open`, EXT only then, enable framing; release after `!upload_busy && !nv_busy` | 3.3, 4.2, 4.5, WP3a |
| S2 FDC busy blocks reset, return, power-off | **Accepted** (`nvram.sv:84,197,282-283`, `msx_system.sv:454`, `engines.cc:55`): EXIT mode with `T_DISK`; `nv_dirty` from a patched `nvram.sv` | 1.3, 4.5, WP10 |
| S3 variant selection must move the key | **Accepted** (`keys.py:35`, `builder_bits.sh:21`): variants by `defs` + `rtl`; the `[[variant]]` request follows the same rule | 2.5, 12 |
| S4 a red run publishes only through the bitlog | **Accepted** (`build_core.sh:90-94`, `builder_bits.sh:23`, `pipeline.md:99-104`): both channels named, `MSX_V_MEASURE` fallback | 2.5, WP4 |
| S5 first Vivado elaboration too late | **Accepted**: one OOC entry with WP2's push | 2.5, WP2, risk 2 |
| M1 "rise" vs already high; M2 `osd_status` feeds `osd_pause`; M3 no upper bound for the autosave; M4 CPU runs 64 clocks | **Accepted** (`nvram.sv:253`, `msx_config.sv:103-104`): "high within", `status[27]` held 0, AUTO 5 s, text corrected | 2.1, 4.5 |
| M5 source at global level; M6 the guard must stop Vivado | **Accepted** (`build_core.tcl:18-20,106`): global `source`; missing-module guard | 2.5, 1.3 |
| M7 wording of 15,214; M8 6.1/6.2 optimistic | **Accepted**: "headroom to the best routed total"; MSX1 ~2,200 over at the middle; host-switch savings named as unmeasured | 2.4, 6 |
| M9 copy engine bypasses the cache | **Accepted** (WP19 has since been dropped, Q-P14) | 3.4 |
| M10 bitstream entries carry no notice | **Accepted** (`bits.py:129-137`): decision 2 and a request | 8, 12 |
| VRAM parameter must drop `vram_hi` | **Accepted** (`tms.sv:54-55,79`) | 1.3 |

**Fit review** (`docs/reviews/fit-review.md`, 2026-12-18; release `bit-msx-a52f6a4a052852f6` downloaded again, SHA256SUMS checked,
`utilization.rpt` and `timing.rpt` read):

| Finding | Disposition | Where |
|---|---|---|
| B1 N1 as measured breaks the block I/O flags and MEMPTR | **Accepted** (`rtl/patched/tv80.sv:711-712,743,767-786,796-813,839-841`, `msx_cpu.sv:226,307`, `rtl/stub/dev_s1990.sv:14`; report: `TV80_Reg` 809 -> 680, TV80's own 2,233 -> 2,157 LUT, 466 -> 422 FF). Fixed form with a second RAM32M set, ~-117 (estimate); every `_nl` base +108; bench checks | 6.5.2, 6.5.3, 6.5.4, 6.1, 6.3, 8, WP5, risk 11 |
| I1 "fits" only against 87 % | **Accepted**: both lines and the share in every row, what each line means | 6.5, 6.5.4 |
| I2 rewrites held at their middle | **Accepted**: ranges carried (B's middle -1.6k..+0.3k with R2's shell part varied as well) | 6.1, 6.5.3, 6.5.4 |
| I3 the order of the choice | **Accepted**: the two-step path | 6.5.4, 8, 9 |
| I4 missing option, TC machines, "B best everywhere" | **Accepted** (the 10 XMLs naming TC8566AF minus FS-A1ST/GT; `machines.inc` generations): option G; "B and C are one piece of work" | 6.5.4 |
| I5 no debug build with N6 | **Accepted** (`top.v:1229-1244`): what dev builds fit, the consequence for bring-up | 6.5.4, 8 |
| I6 host timing | **Accepted** (`timing.rpt`: `cpu_mmcm` +0.084 ns, `pix_mmcm` +0.532 ns, 40.60 % LUT) | risk 13, 6.5.4 |
| M1, M2, M3, M4, M5, M6, M7, M8, M9, M10, M11 | **Accepted** (M3: report rows `memory_upload` 2,092 FF / 216 LUTRAM kept, `nvram` 632 -> 606 FF; M9: `measure/lever/tc8566af.sv.diff`; M11: 18 `variant` entries). M6 reconciled by keeping "both" and raising the single faces | 6.5.2, 6.5.3, 6.5.4, 6.1, WP4 |
| M12 stale comments, M13 measurement time, M14 guard only local | **Accepted**, in WP5 (files outside this document) | WP5 |

**Plan-B review** (`docs/reviews/plan-b-review.md`, 2026-12-18; every finding checked against the code; two blocking, both in the briefs,
not a re-plan):

| Finding | Disposition | Where |
|---|---|---|
| B1 no register path to R1's tables; "paths disjoint" false | **Accepted** (`msx_regs.v:94-100,122,142`; `layer2_msx.v:295`): the whole map for B with a loader page, the load hold, the bundle; WP3a builds the decode and the ports, WP-R1 only what sits behind them; quasi-static crossing named in XDC and header; shared files listed | 9.5, 9.2, 9.3 |
| B2 the loader's output list incomplete | **Accepted** (`memory_upload.sv:19-60`; consumers read in `msx_system.sv`, `msx_slots.sv`, `kanji*.sv`, `nvram.sv`, `system_memory.sv`, `blockDevMux.sv`, `msx.sv`). Added beyond the review: `msx_config`'s FDD bits feed `blockDevMux` until R4a; `upload` and `ddr3_*` tied; `error`, `done`, `cart_report` tied; `reload`/`rom_eject` become the app's. **Partly refused:** `fw_mapper` need not be a table bit: it feeds only `fw_switch`, the menu item (`memory_upload.sv:272-273`, `msx_system.sv:162`); `fw_block` is. `sram_init` is the only FFh fill **at run time**: the `initial` contents fill at configuration once | 9.5 |
| I1 bench per package, outputs, missing cases, reset contract | **Accepted**; `ERR_ROM_TOO_BIG` and `ERR_NO_MEMORY` with R1 keeping upstream's limits in the bench, the app's 8 MiB and the hole below the hand-over page as recorded differences | 9.5, WP6 |
| I2 both loaders in one tree; R1 in `rtl` or a variant | **Accepted**: `MSX_UPSTREAM_LOADER` for benches only; R1 enters `rtl` at WP-R1's end, no `*_r1` variants | 9.5, WP-R1, WP6 |
| I3 STATUS b1 under the gate | **Accepted** (`freeze.cc:17-23`, `layer2_msx.v:273-285`): an acknowledge from `msx_free`; also answers without a lock | 3.3, WP3a |
| I4 status word and options without a package | **Accepted** (`msx_config.sv:83-104`): STATUS_WORD + commit (WP3a), every option to a package; the ADC cassette source depends on the host's `adc_*` input (WP13 reads it; a drop goes to Alex) | 9.5, WP9a, WP13, WP16, WP18, WP-R2, WP-R3 |
| I5 device RAMs on the gated clock | **Accepted** (`msx.sv:127`, `peripheral/rtc.sv:487`, `matsushita.sv:124`, `s1985.sv:64`): `dev_win` reserved in the gate now; WP-R2 chooses (a) window (default) or (b) port B before coding | 3.3, 4.5, WP-R2, risk 3 |
| I6 WP-M1 changes the measurement base | **Accepted** (`build.tcl:32-41,135-143`): WP-M1 rewrites `variants.tcl`, lint step 6, the machine bench's list; every package that changes `rtl` keeps `variants.tcl` in step (`build.tcl:143` turns a missing dropped entry red) | WP-M1, WP5, WP-R1, WP-R3, 9.3 |
| I7 identity register, builder time, documents, `msx2`'s list | **Accepted** (`coreapp/src/run.cc:860-868`, `layer2_msx.v:295`, `build.tcl:102,135,190`) | WP-V, 9.4 |
| I8 Q-USB and P14 due now | **Accepted** for Q-P14 (section 8; since decided out, 2026-12-18). Q-USB was written, then withdrawn by the fix check (F2). R3's matrix needs no read port, so WP-R3 does not wait for Q-P14 | 8, WP-R3, risk 11 |
| M1 3.4 body stale | **Accepted**: rewritten (no copy engine, no ch3, `0x02000000`) | 3.4 |
| M2 "32 MiB + 1 byte" | **Accepted** (`memory_upload.sv.diff`) | 2.1 |
| M3 "no download emulation" | **Accepted**: index 5 only | 0, 3.5 |
| M4 R1 is on the critical path | **Accepted**: the first picture waits for R1 + WP9a | 9.3 |
| M5 WP-M1 does not exercise R3 | **Accepted**: key path in WP20/S15 | WP-M1 |
| M6 WP3c's edits in shared files | **Accepted** | WP3c, 9.3 |
| M7 MMCM without a load until WP-M1 | **Accepted**: MSX_HZ counter | 9.5, WP3a |
| M8 SDK 0.6.6 | **Accepted**, with a correction: `sdk.pin` names `source_commit` `5e6bd9df` (`VERSION` of the unpacked SDK agrees), not `6960dbf` | header |
| M9 who creates the `bit-*` release | **Accepted** (trx64mc-builder `pull/publish.py:208,325-327` at `1ba07f6`; `ci/ghrel.py:166-167`) | 8 (decision 4) |
| M10 6.5.3 arithmetic | **Accepted**: 15,560 / -654; the headline -0.7k holds | 6.5.3 |
| M11 `msx.md` "both with both FDCs" | **Accepted** (`CART_FW_EN.xml:222`, `CART_FW_JP.xml:221`: the only FDC cartridge is the Philips WD2793): **`msx.md` line 220 is to be corrected by its owner** (this pass edits only this document): MSX1 has the WD face only, MSX2/2+ both | `msx.md` |
| M12 hand-over page | **Accepted**, and more on loan than the review named: the host's core loader stages at `0x03000000-0x03BFFFFF` and runs its copy routine at `0x03F00000` (`host/app/lib/coreboot.h:12-16`), only while a core is being started. The temp RAM disk at `0x02000000-0x02FFFFFF` exists on the monolith board only (`coreapp/src/tempdisk_exports.cc` `tempdisk_lib_init`: `BOARD_MONOLITH`), not under MultiCore | 3.2 |
| M13 R1's app memory | **Accepted**: static buffers named | 9.5 |
| M14 `cores/msx2/` on `main` | **Accepted** (`ci/dispatch.py:48`, `ci/lint.sh:48` read only `[fork] cores`; `cores/example/` is the precedent) | 9.4, risk 15, WP-V, WP-F2 |
| M15 comment edits and the key | **Accepted**, sharpened: a comment naming a tool word (`_PRAGMA`, `ci/code_hash.py:94`) is a token too | risk 8 |
| M16 WP-M1 depends on decision 4 | **Accepted** | WP-M1 |

**Fix check** (the second pass, appended to `docs/reviews/plan-b-review.md`, 2026-12-18; each checked against the code):

| Finding | Disposition | Where |
|---|---|---|
| F1 SW_COMMIT as a bare toggle loses a second live change while frozen | **Accepted**: request/acknowledge into `msx_free`, merged while in flight, read b0; `l2.sh` check and control | 9.5, WP3a |
| F2 the USB keyboard reaches a core today (`[rawkeys]`, SDK 0.6.6; the Amiga core uses it) | **Accepted** (`rawkeys.h`, `rawkeys.cc:98-112,272-303`, `engines.cc:129`, `descrec.py:39,1755`; MultiCore `cores/amiga/app/desc.toml:459`, `gateware.toml:379-390`, `amiga_input.v:103-133`): Q-USB and the section 12 request gone, risk 6 closed, WP-R3 builds `[rawkeys]` now, RAWKEY queue in the map, the savestate wording of the matrix fixed. The miss came from reading `api.md` only, which documents no record section; section 12 now carries each search | 5, 7, 8, 9.2, 9.3, 9.5, 12 |
| F3 `MSX_V_MEASURE` lost in the host-switch passes and `l2.sh` | **Accepted** (`build.tcl:194` replaces `TRX_DEFS`; `l2.sh:68` passes no `-D`): both fixed in WP3a's end commit; `build.tcl` WP3a's until WP-V | WP3a, 9.3 |
| F4 `sram_init` fills for as long as it is high | **Accepted** (`matsushita.sv:111-116`, `s1985.sv:85-86`, `peripheral/rtc.sv:441-452`): b3 machine-side, cleared only after `sram_init` fell; device RAMs loaded after b3 = 0 | 4.5, 9.5, WP-R2 |
| F5 RAWKEY and WP7's invalidate have no offset | **Accepted**: `0B2` RAWKEY, `0A6` INVAL | 9.5 |
| F6 one checkout; shared-file list incomplete; WP6's list | **Accepted** (WP5's uncommitted edits seen in `git status`; `ci/lint.sh:147`; `test_vendor.cc:369`; `sim/lint.sh:179-180`; `PROVENANCE.md:17`, `LICENSING.md:18`; `tb_machine.cpp:2`): worktrees for WP3a, WP-R1, WP-R3; end commits one at a time, rebased, with `make_notice.py`, `sim/lint.sh`, `ci/lint.sh core:msx` green; WP3a first; the missing shared files listed; WP6 builds with `MSX_UPSTREAM_LOADER` now | 9.3, WP5, WP6 |
| Point 1: `[sector_media]`, `[mouse]`, `[pad]` not weighed | **Accepted**: WP-R4a and WP16 weigh them before coding (`sectors.h:14`; MultiCore `amiga/app/desc.toml:524`) | 4.5, WP-R4a, WP16 |
| Point 1 minor: `status[10]`, `status[21]` reset the machine; 2.1's "pause and LEDs into STATUS" | **Accepted** (`msx_system.sv:190`): held 0; LEDs kana/caps in STATUS b5/b6, the rest unconnected | 9.5, 2.1 |
| Point 2 nit: `active_block.external` | **Accepted** (tied 0 upstream, `memory_upload.sv:277`; no reader) | 9.5 |
| Point 5: Q-P14's margin | **Accepted** (6.1: -0.7k against 87 % with N6, +1.7k against 80 %) | 8 |
| Point 5: option F is a `defs` value | **Accepted** (`blocks/host/hdmi_out.v:168-185,253-262`; `tools/build_core.tcl:38-41`): a fourth host-switch pass in WP3a, set by WP-M1 if the menu shows | 6.5.4, 12, WP3a |
| Point 5: A500/A1200 one ID with `id_shared` | **Noted**: own ID "MSX2" stays the plan; WP-V weighs the shared ID with `[id_feature]` on VARIANT | WP-V |

---

## 11. Code against comments: what was found

- `package.sv:604`, `:618` point to `doc/konfigurace.md`, `doc/pocty-zarizeni.md`; there is no `doc/` folder.
- `package.sv:637` "Every other device type is a single copy": true, but always built (`devices.sv` instantiates them); a trim needs stubs.
- `Computer/Sony/Sony_HB-F700P.xml:3` "Not in the core: S1985"; lines 8-9 declare the S1985 engine and device, and `dev_s1985` exists.
- `peripheral/flash.sv:27` declares `clk_sdram`; nothing uses it.
- `memory_upload.sv:220-226` mark tables `ramstyle = "MLAB"`: an Altera attribute, ignored by Vivado (not wrong, but no evidence of mapping here).
- `msx.md` Q2 "Fit (computed)": "logic is not the limit" rests on OCM's size; MSX_MiSTer is larger (2.4, 6). `msx.md` 1.1: the ESE `rtc.sv` is
  `rtl/peripheral/rtc.sv` (`rtl/msx/devices/rtc.sv` is Molekula's GPL wrapper); the CPU is TV80a under Wallner's T80 licence, there is no T80.

---

## 12. Requests outside this fork

The fork never edits `tools/`, `ci/`, `.github/` (`ci/upstream.toml`). What it needs there goes through the MultiCore coordinator. Each
entry says what was searched to find the thing missing (Alex, 2026-12-18: a claim that something is missing carries its search):
- **core-example, report publication** (wanted, not blocking): `tools/build_core.tcl:94` writes `utilization_hier_synth.rpt`, but
  `tools/build_core.sh:87` copies only `vivado.log timing.rpt utilization.rpt utilization_synth.rpt route_status.rpt` and `ci/bits.py:36`
  `REPORTS` lists `timing.rpt utilization.rpt route_status.rpt wns.txt` (searched: `utilization_hier` in `tools/`, `ci/`). Asked: copy and
  publish it, so every core's entry carries per-block numbers.
- **core-example, variants** (wanted under B, not needed: the fork's generator covers it, 9.4): several bitstreams from one `cores/<id>/`
  folder: `core.toml` `[[variant]]` (`id`, `short`, `defs`, `rtl` additions and removals), each with its own key, `.cor` and release asset,
  `build_core.sh` staging the shared folder. The variant's fields must be key fields (`ci/keys.py:35` `CORE_KEYS`), or a variant switch is
  answered from the cache. Searched: `[[variant]]`, `"variant"` in `tools/`, `ci/`: nothing. MultiCore's own A500/A1200 are two core
  folders on one ID (`id_shared`, `[id_feature]`), not variants.
- **core-example, notices** (decision 4 of section 8, by WP-M1's push): a `core.toml` list `notices` whose files `bits.py stage` copies into
  every `bit-<id>-<key>` entry (beside `msx.bit`, `bits.py:129-137`) and names in the release text. Searched: `notices` in `tools/`, `ci/`:
  nothing.
- **MultiCore base, core switch** (open: decision 6 of section 8, by the time `msx2` reaches `main`): a call from a core's app that loads
  another installed core's bitstream with a start argument (the chosen machine), so one MSX menu can offer every machine across
  bitstreams (9.4). Searched: `other core`, `another core`, `switch.*core`, `start_core`, `core_start`, `boot_core` in the SDK's `api.md`
  and `base/inc/`, `docs/upstream/multicore/*.md`: the host starts a core (the start file, `handover-contract.md` section 7) and a core
  returns only to the host's menu (IPROG, ibid.); no call starts another core from a core's app.
- **Builder, GitHub:** nothing for the second core id (9.4).
- **MSX_MiSTer upstream** (outward; with Alex's OK): the licence of `vdp_access_slots.sv`, `vdp_ram.sv`, `crc32.sv`, `ps2mouse.sv`
  (searched: `licen`, `copyright`, `SPDX`, `GPL` in each: none).
- **Withdrawn after the fix check:** the USB keyboard events (the SDK has `[rawkeys]`, F2) and `NO_C64VIDEO` (this fork's
  `blocks/host/hdmi_out.v:168-185,253-262` has it: a `defs` value, 6.5.4 option F). A partial-reconfiguration path is not asked:
  ADR-0065 (Alex, 2026-12-04) closed it.
