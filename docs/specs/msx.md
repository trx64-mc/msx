# Spec: MSX and Sony HitBit core (`cores/msx/`)

**Status:** DECIDED for Q1–Q6 (answered 2026-12-17, section 3), the cartridge types, the licence conflict and the scope: option B (2026-12-18, section 3); D1–D4 stay proposals. Step 1 (fork path) is done (section 5, Progress). The design `docs/specs/msx-architecture.md` is committed; WP1 done. Next: the Architect re-plans the work packages for B. The decisions listed in section 5 are pending with Alex.

**Origin:** Alex, 2026-12-17 (translated): "Note this down as a test project for the SDK:
https://github.com/opengateware/computer-msx. Build the possible Sony HitBit and MSX computers as FPGA, not in the MultiCore folder but in
separate sessions, like GameBoy. ... MiSTer has cores too, experimental ones, put them into the spec. ... Here is
https://github.com/MiSTer-devel/MSX_MiSTer, the MiSTer stuff."

**What this repository is:**
- A fork of `trx64-mc/core-example`, like `Jondalar/TRX64U-MC-GameBoy`. It was set up on 2026-12-17 as a clone of core-example main
  `c7ab838` in `~/Development/TRX64U-MC-MSX`, with the remote `upstream`. The GitHub repository was `Jondalar/TRX64U-MC-MSX` (public, 2026-12-17) and is `trx64-mc/msx` since 2026-12-22 (section "Move to trx64-mc").
- It is a test project for the SDK and the fork kit (MultiCore T321). Whatever the SDK or core-example lacks is reported to MultiCore
  as an issue, or built there on a branch that the MultiCore coordinator reviews and pushes, as the GameBoy session does.

**Start here:**
1. Read `docs/upstream/fork.md` and `docs/upstream/core-guide.md`. Read the GameBoy fork's spec
   (`~/Development/TRX64U-MC-GameBoy/docs/specs/gameboy.md`): it walks the same path, from a DDR2 cartridge port to saves and the menu.
2. Done: the questions of section 3 are answered and recorded there, quoted.
3. Then build in the order of section 5.
4. Context rule: past about 250k tokens of context, finish the step, commit (own paths only), write a hand-over (done, next step, paths,
   open points) and stop.

---

## 1. The machines and the sources

### 1.1 Sources read on 2026-12-17

| Source | What it is | Licence | Use here |
|---|---|---|---|
| [MiSTer-devel/MSX_MiSTer](https://github.com/MiSTer-devel/MSX_MiSTer) `0aac8a51` (2026-12-16) | Molekula's former MSX1_MiSTer, renamed and grown into one core configured at run time. It covers MSX1, MSX2, MSX2+, turbo R and the 1chipMSX with 256 machine definitions, all 37 Sony models among them (`tools/CreateMSXpack/Computer/Sony/`, counted). README: WIP. It is MiSTer's official MSX core now (`MSX_20261212.rbf`). `MiSTer-devel/MSX1_MiSTer` forwards to it | Repository GPL-3.0. Per file: Molekula GPL-3.0-or-later; jt49/jt51 GPL-3; TC8566AF GPL-3.0-only; T80/TV80 BSD-style (tv80n MIT); vdp18 BSD-style; IKAOPLL BSD-2. **ESE licence** on the V9938/V9958 (`rtl/peripheral/VIDEO/VDP/*`, 14 files), `scc_wave.sv`, `eseRam.sv`, `megaram.sv`, `ocm.sv` and `rtc.sv` (checked: `grep -l commercial`) | **the source** (D1) |
| [opengateware/computer-msx](https://github.com/opengateware/computer-msx) `0ee7a742` (2024-11-12, the only commit) | Molekula's MSX1_MiSTer as of 2022 on the Analogue Pocket. One fixed machine after the Philips VG8020/00: C-BIOS, 64 KB RAM, two cartridge slots, TMS9918 (vdp18), YM2149. No disk and no cassette in its menus | GPL-3.0-or-later; ESE on `rtl/cart/scc_wave.vhd`, `rtl/cart/ram.vhd`. It embeds the Philips VY-0010 disk ROM (`rtl/rom/vy0010.mif`) | reference: an older state of the same code |
| [MiSTer-devel/MSX-old_MiSTer](https://github.com/MiSTer-devel/MSX-old_MiSTer) (archived 2026-12-02) | Sorgelig's port of KdL's OCM-PLD 3.4.1: one machine, the 1chipMSX (MSX2+ class, V9958). Everything in SDRAM. Its nightly MiSTer-unstable-nightlies/MSX_MiSTer is measured at 29,944 logic cells on the Cyclone V, with MiSTer's `sys` | ESE (MSX-SYSTEM3) on nearly all of `rtl/` | not used: archived, superseded |
| [muhanpong/MSX1_MiSTer](https://github.com/muhanpong/MSX1_MiSTer) (fork of MSX_MiSTer, pushed 2026-12-07) | experimental "MSX2++": HRA!'s V9968 VDP (4 MB VRAM), Geo3D, MSX-AUDIO, a Y8960 cartridge; branches for V9990 and NextZ80. Needs SDRAM (128 MB recommended) | GitHub: GPL-2.0. README: V9968 "no commercial use without permission", Geo3D MIT | later (section 6) |
| [uiterlix/MiSTeR-NMS8245](https://github.com/uiterlix/MiSTeR-NMS8245) (created 2026-12-16) | experimental, Philips NMS 8245 only (MSX2): T80, its own V9938 written after openMSX, WD2793. README: "block RAM was 98% used", the cartridge from SDRAM within 9 clocks of MREQ | no LICENSE file; `v9938.sv` header GPL-2.0-or-later | the only V9938 without the ESE clause; a fallback for Q1 |
| MSX1FPGA ports (fbelavenuto/msx1fpga GPL-3.0; MiSTer and MiSTeX ports 2022-2025) | MSX1 | GPL-3.0 plus OCM (ESE) parts | not used |
| [cbios/cbios](https://github.com/cbios/cbios) (pushed 2026-12-12) | C-BIOS, a free MSX1/2/2+ BIOS. It runs cartridges. Since 0.33 it boots MSX-DOS 1 from a WD2793 disk, since 0.32 it handles cassette, since 0.31 mouse. **No MSX-BASIC** | BSD-2 | the BIOS that ships (Q3) |

Related, not MiSTer:
- **ohrz/fpga-mister** (GPL-2.0, Zynq, Vivado) [their measurement]: `emsx_top` is 6,374 LUT and 10.5 RAMB36 out of context, the VRAM pages in BRAM, other memory through a cache to DDR with a "pacer" that stalls the core's clock enable on a miss and catches up. This is the pattern for our DDR2 (P4).
- **msxinart** (OCM on an XC7A35T, no licence) [their measurement]: 128 KB VRAM = 64 RAMB18; SCREEN 7/8 need the VDP's interleaved VRAM addressing (`vdp_graphic4567`).

Already in MultiCore: `cores/coleco` vendors T80, vdp18 and YM2149; `cores/zx` T80 and `ym2149.sv`. MultiCore ships non-commercial
licences already (`cores/atari800`, `cores/defender`; MultiCore `LICENSING.md`, `PROVENANCE.md`).

### 1.2 How MSX_MiSTer is built (code read)

- **The machine comes from files at run time.** A machine pack `<model>.msx` holds slots, blocks, devices and keyboard tables in 8-byte records
  with the ROM data inline. `tools/CreateMSXpack/createComp.py` builds it from `Computer/<Vendor>/<Model>.xml` plus ROM dumps matched by SHA1.
  A firmware pack `CART_FW_EN/JP.msx` holds the cartridge firmwares (FM-PAC, GM2, VY0010, MegaFlashROM SD, yrw801). `vampier.db` maps a
  cartridge's CRC32 to its mapper. The core's own loader (`rtl/memory_upload.sv`) reads them. MiSTer's ARM side only puts the files at fixed
  DDR3 addresses (`package.sv`).
- **Devices are build parameters** (`rtl/package.sv`): `N_OPLL=2`, `N_OPM=1`, `N_SCC=2`, `N_PSG=2`, `N_OPL4=1`, `N_TC8566AF=1`, and others.
  The core can be trimmed.
- **Memory.** System memory below `2^BRAM_WIDTH` (`BRAM_WIDTH = 18`: 256 KB, `package.sv:615`) is BRAM, the rest SDRAM
  (`system_memory.sv`, 4 channels). VRAM is 128 KB in BRAM. 213 of the 256 machines need no SDRAM; the largest pack (1chipMSX) is about
  8 MB.
- **Timing.** Core clock 21.477 MHz (6 x 3.58 MHz), SDRAM 85.909 MHz. The CPU path assumes a fixed SDRAM latency; there is no ready-wait on
  channel 1. `ext_wait` exists for devices.
- **Not implemented there** [README]: MSX-AUDIO, V9990, printer, paddles, light gun, RS-232, tape output, 1.44 MB/XSA/DMK disks.

### 1.3 The Sony HitBit models

All 37 openMSX Sony definitions are in MSX_MiSTer. File names and SHA1s: `docs/research/openmsx-sony-roms.txt`.

| Generation | Models | VDP | Notes |
|---|---|---|---|
| MSX1 | HB-10, HB-10P, HB-11, HB-20P, HB-55P, HB-75, HB-75D, HB-75P, HB-101, HB-101P, HB-201, HB-201P, HB-501P, HB-701, HB-701FD | TMS9918/9928/9929/9118/9129, T6950 | most with the 16 KB Personal Data Bank firmware; HB-701FD with a WD2793 drive; HB-11 needs more than 256 KB |
| MSX2 | HB-F1, HB-F1II, HB-F1XD, HB-F1XDmk2, HB-F5, HB-F500, HB-F500 v2, HB-F500P, HB-F700D/F/P/S, HB-F900, HB-F9P, HB-F9P Russian, HB-F9S, HB-G900AP, HB-G900D, HB-G900P, HB-T600 | V9938 | HB-F700x, HB-F900, HB-G900AP and HB-T600 have 128-512 KB mapper RAM (DDR2) |
| MSX2+ | HB-F1XDJ, HB-F1XV (Japan only) | V9958 | MSX-MUSIC, Kanji, MSX-JE (Halnote mapper, about 1 MB ROM) |

Sony features no source emulates: the HB-F1 speed controller, superimpose and S-Link (HB-701, HB-F900, HB-G900), the digitizer (HB-F900),
RS-232C (HB-G900), the modem (HB-T600), the tape deck (HB-501P), the RAM mirror of the HB-10P, the third slot of the HB-F500P, and the printer port.

### 1.4 What our board gives a core

- XC7A50T beside the host. In the GameBoy fork, host + example core measured 13,097 LUT and 26.5 of 75 block RAM tiles
  (`gameboy.md` section 1). That leaves about 19,000 LUT and 48 RAMB36 for the core. **Superseded:** this MSX fork's host + example measured 13,236 LUT and 26.5 tiles in step 1, and the design's estimates (`msx-architecture.md` 2.4) show logic as the limit; see section 3, Q2 background.
- DDR2 behind a request/answer port with latency (GameBoy `rtl/gb_cartmem.v`).
- HDMI through the host's scaler.
- C64 keyboard, USB keyboard, USB pad, the two C64 joystick ports.
- Files on SD and USB through the app.

The arithmetic for MSX1 (from the sizes above, not measured): VRAM 16 KB = 4 RAMB36, RAM 64 KB = 16, BIOS and firmware 48 KB = 12.
- MSX1 fits in BRAM.
- MSX2/2+: the VRAM alone is 32 RAMB36, so main RAM, ROMs and cartridges must go to DDR2 (`BRAM_WIDTH = 0`).
- No Vivado number exists for MSX_MiSTer. P3 measures it first.

## 2. Parts

- **P1 Source and provenance.** MSX_MiSTer vendored pristine at a named commit, with checksums. Every module and its licence goes into
  `PROVENANCE.md`, `LICENSING.md` and a `NOTICE`, the ESE terms quoted. No ROM in the tree: the VY-0010 and other ROM files of the sources
  stay out.
- **P2 The machine runs.** Z80, slots and subslots, memory mapper, PPI, PSG, VDP (TMS99xx and V9938/V9958), RTC, the MSX-Engine (S1985),
  interrupts, PAL and NTSC.
- **P3 Fit.** LUT, block RAM, DSP and timing on the XC7A50T beside the host, from Vivado's reports. Measured first, with the devices the
  machine set of Q2 needs.
- **P4 Memory in DDR2.** Main RAM above BRAM, ROMs and cartridges in the DDR2. The core waits on a late answer: `ext_wait` or a clock-enable
  pacer (section 1.1, ohrz). A bench shows that the machine's result does not change with the latency.
- **P5 Machines and ROMs.**
  - The app builds a machine from MSX_MiSTer's XML definitions and the user's ROM files. ROMs are found in the core folder's `roms/` under
    openMSX's file names (as the Commodore cores take VICE's names, MultiCore T289) and by SHA1.
  - A machine whose ROMs are missing says which file is missing.
  - C-BIOS runs without any user file (Q3).
- **P6 Cartridges.** `.ROM` files in two slots, mapper from the CRC database or chosen in the menu; cartridge SRAM saved to the core folder's
  `saves/`; the firmware cartridges (FM-PAC with its SRAM, Game Master 2).
- **P7 Disk.** `.DSK` (720K, 360K) on the machine's FDC (WD2793 in Sony wiring, TC8566AF where the machine has it), read and write, written
  back to the file.
- **P8 Cassette.** `.CAS` playback (MSX_MiSTer has no recording).
- **P9 Picture.** 256 x 192 (TMS), up to 512 x 212/424 (V99x8), the border, PAL/NTSC, through the host's scaler.
- **P10 Sound.** PSG, SCC, OPLL (MSX-MUSIC) mixed to `audio_l`/`audio_r`.
- **P11 Input.**
  - The C64 keyboard and the USB keyboard drive the MSX matrix through the machine's keyboard table. Japanese machines need kana (Q5).
  - The C64 joystick ports and the USB pad give MSX joysticks with two buttons. A USB mouse gives the MSX mouse.
- **P12 Clock and battery.** The RP5C01 and S1985 backup RAM are saved to `saves/`. The clock reads the wall time (SDK `api->sys->wall_time`).
- **P13 Menu and media.**
  - The icon "MSX" in MultiCore's style.
  - Machine choice in F5, mount slots "Cartridge 1", "Cartridge 2", "Disk A" and "Tape", with "Persist medium mounts" and loading
    progress as in the GameBoy fork.
  - Reset and power cycle of the machine.
- **P14 Savestates: OUT of both cores (Alex, 2026-12-18, "Dann raus.").** Decided in scope earlier the same day on the condition that it is asked again if MSX2/2+ does not fit with the state ports. The first full build measured them: +6,948 LUT (msx), +9,206 LUT (msx2), so msx with ports would be ~102 % of the part. Asked again with the figure: out. Details in `msx-architecture.md` Q-P14. The state convention and the patched copies stay in git history (branch `m1`, merge `a58053e` of `m1-state`).

## 3. Decisions and the questions for Alex

The proposals below are the coordinator's (2026-12-17). Each becomes a decision only with Alex's answer, quoted here. D1–D4 were not asked separately and stay proposals (D2's "one `.cor`" was explained to Alex, who went on without objection). Q1–Q6 are answered in "The answers" below.

| # | Proposal |
|---|---|
| D1 | One core `msx`, from MSX_MiSTer. The machine is chosen at run time, as MiSTer does. opengateware is the same code at an older state, so it is not used. |
| D2 | A large core on core-example (MultiCore ADR-0065), one `.cor`. A second build variant only if P3 shows that MSX1 and MSX2+ do not fit one bitstream. The design expects that the full scope does not fit one bitstream. Covering all 252 machines would take three bitstreams (MSX1 / MSX2/2+ with WD2793 or no disk / MSX2/2+ with TC8566AF), each with `N_OPLL=1`, and only if P3 lands in the lower third of the estimates. Otherwise upstream modules must be rewritten. Every cut and split is a decision for Alex with measured numbers (design 6.3, the ladder). D2 stays a proposal until then. |
| D3 | Accept openMSX's ROM file names beside the SHA1 lookup (the rule of MultiCore T289, transferred). |
| D4 | Provenance as in MultiCore: every source and licence named. If an author objects, their code goes. |

Questions, in this order:
- **Q1 Licence.** The V9938/V9958 of MSX_MiSTer, its SCC and its RTC are under the ESE terms: no sale and no commercial use without written
  permission. MultiCore ships such terms already (atari800, defender). Take them with a `NOTICE`? The alternative for MSX2 is uiterlix's
  V9938 (GPL-2.0-or-later, two days old, no V9958).
- **Q2 Machine set.** Which machines first?
  - Proposal: all Sony models (MSX1, MSX2, MSX2+), the C-BIOS machines, and every other MSX1/2/2+ definition that runs on the same devices.
  - turbo R (R800, needs a cache) and the 1chipMSX come later.
  - The Sony features of section 1.3 that no source has stay out.
- **Q3 C-BIOS in the core.** C-BIOS (BSD-2) built in, so the core starts without any ROM file (as the GameBoy fork built in SameBoy's boot
  ROM, its D7)?
- **Q4 Repository.** `Jondalar/TRX64U-MC-MSX`, public, as the GameBoy fork? The build session creates it with `tools/new_core.py msx --repo ...`.
- **Q5 Japanese keyboards.** Kana on a USB keyboard only, or a C64 key layout too?
- **Q6 The cartridge database.** `vampier.db` is built from romdb.vampier.net. May its data go into the core, or does the user put it into
  the core folder?

### The answers (2026-12-17)

Alex's words are quoted in German, with a translation in brackets.

**Q1 Licence.** Alex: "A" (take the ESE parts with a `NOTICE`).
- Decided: take MSX_MiSTer's ESE-licensed parts with a `NOTICE` that quotes the terms, as MultiCore does for atari800 and defender.
- The question as first written named only the VDP, SCC and RTC. The full ESE set is: V9938/V9958 (`rtl/peripheral/VIDEO/VDP/*`), `scc_wave.sv`, `rtc.sv`, `eseRam.sv`, `megaram.sv`. `ocm.sv` belongs to the 1chipMSX, which is out (Q2).

**Q2 Machine set.** Alex first asked: "Was wurde in Europa/USA verkauft ? was war der meistverkaufte in JP und was passt "rein" in den Artix7 50T. In der Reihenfolge legen wir die Prio fest. Ich denke Hitbit MSX1 und 2 sind sicher das wichtigste, aber ich kann mich brutal irren" [What was sold in Europe/USA? What was the best seller in Japan, and what fits into the Artix7 50T? We set the priority in that order. I think HitBit MSX1 and 2 are surely the most important, but I may be badly wrong]. Then: "ok, im Grunde geht es dann um MSX1 und MSX2 und MSX2+" [so it is basically MSX1, MSX2 and MSX2+]. On the eight Yamahas, first put "raus" (out) under the misunderstanding that they would be mute, Alex corrected: "nein. Ich meinte "stumme" rechner. Wenn sie sound ausgeben dann rein" [no. I meant "mute" machines. If they give sound, they are in].
- **In:** every MSX1, MSX2 and MSX2+ definition of MSX_MiSTer `0aac8a5`: 252 of the 256 files in `tools/CreateMSXpack/Computer/`.
- **Out:** the turbo R machines (Aucnet NIA-2001, Panasonic FS-A1ST, FS-A1GT) and the 1chipMSX (OCM).
- **In, without one device each:**
  - The eight Yamahas with the SFG FM unit run with their PSG but without the OPM (YM2151) and the MIDI UART YM2148: CX5M, CX5MU, CX5F (MSX1, TMS99xx) and CX5MII, CX5MII-128, CX7M-128, CX11, AX200 (V9938 per their definitions).
  - The CIEL Expert-Turbo runs without its turbo (device CIEL_TURBO).
- **Rule behind it (Alex's):** a machine that gives sound is in.
- **Devices in scope:** all devices the 252 definitions name, except OPM, YM2148 and CIEL_TURBO. Every CPU tag is Z80.

Device count over all 256 definitions (the `<device>` tags, counted 2026-12-17):

| Device | Count | Device | Count | Device | Count |
|---|---|---|---|---|---|
| PSG | 256 | KANJI | 38 | YM2148 | 8 |
| PPI | 256 | S1985 | 37 | OPM | 8 |
| TMS99xx | 131 | RESET_STATUS | 21 | MATSUSHITA | 8 |
| V99xx | 125 | OPLL | 19 | SYSTIMER | 4 |
| RTC | 113 | RENSHA_TURBO | 12 | TURBOR_PCM | 3 |
| MEM_MAPPER | 88 | TC8566AF | 10 | TURBOR_PAUSE | 3 |
| WD2793 | 73 | S1990 | 3 | SCC | 2 |
| LATCH_PORT | 2 | KANJI12 | 2 | OCM_BOOT | 1 |
| MSX_MIDI | 1 | CIEL_TURBO | 1 | | |

Background the answer rests on:
- **USA:** MSX barely sold there. The Yamaha CX5M/CX5MII and the Spectravideo SVI-738 were sold; no Sony.
- **Europe:** Sony's European models carry P (QWERTY), D (German), F (French, SECAM), S (Spanish).
  - MSX1: HB-10P, HB-20P, HB-55P, HB-75P/D, HB-101P, HB-201P, HB-501P.
  - MSX2: HB-F9P/S, HB-F500P, HB-F700P/D/F/S, HB-G900P/D/AP.
  - No MSX2+ (Japan only). Philips was the main other brand (Netherlands).
- **Japan:** no per-model sales figures found. Sony was the most popular brand after the launch. In the 1988 year-end season the disk MSX2s HB-F1XD and Panasonic FS-A1F sold 220,000 together (Weekly ASCII, MSX 30th anniversary article). From 1990 only Panasonic made MSX.
- **Fit (computed, not measured):**
  - **Superseded (design `docs/specs/msx-architecture.md` 2.4 and 6, review `docs/specs/msx-architecture-review.md`): logic IS the limit.** All numbers below are estimates until P3 measures them.
    - Architect: the core side needs 19,400–29,500 LUT. The headroom to the best routed total on this part is about 15,200 LUT (28,450 LUT routed, C128). Host plus example measured 13,236 LUT in step 1.
    - Reviewer: 32,600–42,700 LUT in total with the host, against the part's 32,600.
    - Block RAM: 50.5 tile-equivalents are left beside the host, but only 43 whole tiles in the worst case. The core needs about 42 RAMB36 plus 4–9 RAMB18.
  - The old text said: about 19,000–21,000 LUT and 48–62 tiles left, logic not the limit, block RAM the limit. Reason it is superseded: the basis was OCM's `emsx_top` (about 6,400 LUT), and that is not the size of MSX_MiSTer's machine.
  - What stays: MSX1 fits whole in BRAM at about 32 tiles. MSX2/2+ need main RAM and ROMs in DDR2 (P4), because the 128 KB VRAM alone is 32 tiles.
- **A Sony HitBit and a Philips MSX1 differ only in their definition.** Compared: `Sony_HB-75P.xml` against `Philips_VG_8020-00.xml`.
  - Same: Z80, TMS99xx PAL, PSG, PPI, ports, wait count, key matrix.
  - Different: the BIOS ROMs, the Sony's 16 KB Personal Data Bank, RAM in slot 2 against slot 3, cartridge slots 1+3 against 1+2, a few character-table entries.

**Q3 C-BIOS.** Alex asked: "Der Hitbit läd dann aber sein Bios noch ?" [The HitBit then still loads its BIOS?] and "wieviele Cores haben als .cor files am Ende ?" [how many cores do we have as .cor files in the end?]. Answered: one `msx.cor`; the machine is chosen in the menu. C-BIOS is its own set of 24 machine definitions in `Computer/C-BIOS/`: MSX1/2/2+ x INT/EU/JP/BR x with/without disk; the disk ones use C-BIOS's own `cbios_disk.rom`. Then Alex: "jo" [yes].
- Decided: C-BIOS is built into `msx.cor`.
- The HitBits and every other machine load the user's ROM files from `roms/`.
- A missing file is named. There is no silent fall-back to C-BIOS.

**Q4 Repository.** Alex: "ja" [yes]. `Jondalar/TRX64U-MC-MSX`, public, created 2026-12-17; moved to `trx64-mc/msx` on 2026-12-22 (Alex).

**Q5 Japanese keyboards.** Alex: "Nur USB" [USB only]. The KANA key on the USB keyboard only; no C64-keyboard mapping for it.

**Q6 Cartridge database.** Alex: "a". `vampier.db` goes into the core.
- It is MSX_MiSTer's `tools/CreateCRC/vampier.db` (65,208 bytes), made by `createDB.py` from the public romdb.vampier.net SQL dump.
- No licence for the data was found. `PROVENANCE.md` says so, and by D4 the data goes if the author objects.

**Cartridge types (decision 1, 2026-12-18).** Asked: "Bleiben die vier Cartridge-Typen MegaFlashROM SCC+ SD, Yamanooto, MoonSound und MSX-MIDI draußen, wie vorgeschlagen?" Alex: "Ich sage mal ja".
- IN: ROM/flash, FDC, SCC, SCC+, FM-PAC, GM2, MegaSCC, MegaRAM.
- OUT: MegaFlashROM SCC+ SD, Yamanooto, MoonSound, MSX-MIDI.

**Licence conflict (decision 2, 2026-12-18).** Q1 was answered "A" without naming that the ESE terms forbid commercial use without permission while GPL-3.0 (section 10, section 12) forbids such further restrictions in a combined work; MiSTer distributes the same combination. Asked: a) distribute as MiSTer does, free and non-commercial, the conflict stated openly in `NOTICE`; b) as a, and ask the authors. Alex: "Ja, das machen wir mit den Cern Licence teile in MultiCore auch. Weiter. Wer was dagegen hat wird sich melden" [Yes, we do that with the CERN licence parts in MultiCore too. Go on. Whoever has something against it will speak up].
- Decided: option a. No author is contacted; under D4 a part goes if its author objects. `NOTICE`, `LICENSING.md` and `PROVENANCE.md` state this.

**Scope (decision 3, 2026-12-18).** Asked: which fit option of design 6.5.4 (A, G, B, C offered; D, E worse), with a two-step path (R1 + R3 first, then G or B). Alex: "ich kenne die Maschinen nicht .. würde aber zu B oder G tendieren, Tokens sind kein Thema" [I do not know the machines .. would lean to B or G, tokens are no issue]. B contains G as its first stage. Alex: "Ne mach einfach B, wir haben keinen Stress" [No, just do B, we are not in a hurry].
- Decided: **option B.** All 252 machines as two bitstreams: MSX1 (131) and MSX2/2+ (121), both with both FDCs.
- Our own implementations: R1 (a loader replaces `memory_upload`; the app builds the tables), R2 (NV/SRAM saves by the app), R3 (keyboard translation in the app), R4 (WD279x and TC8566AF register faces on a sector buffer). The no-loss levers.
- Not decided (section 5): the core switch request to MultiCore. L1 (N_SCC=1) stays unused (turn 4 routed `msx2` with two SCCs). N6 and L3: decided 2026-12-19 for `msx2` (section 5).

## 4. Scenarios

Test programs are ours, C-BIOS, or ones whose licence allows it (named per program, licence file beside it). Commercial software and
Sony ROMs are hand steps with Alex's files.

| # | Part | Scenario | Test |
|---|---|---|---|
| S1 | P1 | The vendored tree equals the upstream commit (checksums). `NOTICE`, `PROVENANCE.md` and `LICENSING.md` name every module and licence. No ROM file is in the tree | lint (a check script); one changed vendored byte turns it red |
| S2 | P2 | C-BIOS MSX1 and MSX2 reach their start screen on an ideal memory. A Z80 test program of ours runs to its pass signature | `cores/msx/sim/` bench, frame hash |
| S3 | P3 | The core's bitstream routes with WNS >= 0. LUT, block RAM and DSP are read from `utilization.rpt` | the builder's report; red when a number is over |
| S4 | P4 | With RAM and ROM in the DDR2 model and its latency, the C-BIOS boot and the test program give the same memory dumps and frame hashes as the ideal memory. The held share of clocks is reported | bench |
| S5 | P5 | A machine built from its XML and a set of test ROM files places every block in its slot, page and subslot, as the XML says. A missing file is named in the message | app host test |
| S6 | P6 | A generated cartridge with its bank number in each bank reads back right for each mapper. The SRAM of an ASCII8-SRAM cartridge is written to `saves/` after a change, and only then | bench and app test |
| S7 | P7 | A `.DSK` made by our tool: C-BIOS boots MSX-DOS 1 from it on the WD2793 (Sony wiring), reads a file and writes one. The file on SD changes only after a write | bench and app test |
| S8 | P8 | A `.CAS` of ours loads with C-BIOS's cassette loader | bench |
| S9 | P9 | TMS screen 2 and V9938 screens 5, 7 and 8 test pictures (ours) give their reference hashes, PAL and NTSC | bench |
| S10 | P10 | PSG, SCC and OPLL each show their tone at the audio port; muted is silent | bench |
| S11 | P11 | Every key of the C64 keyboard and the USB keyboard sets its row and column in the matrix of the international table. The joystick and mouse bits arrive at the PSG ports | bench and app test |
| S12 | P12 | The RTC keeps its registers across a restart of the core, and its time advances by the time it was off | app test, board |
| S13 | P13 | On the board: the machine choice, both cartridge slots, the disk and the tape mount, "Persist medium mounts" and Reset work as in the GameBoy fork | board, with a photo |
| S14 | P14 | not built: dropped with P14 (2026-12-18) | - |
| S15 | all | On the board, with Alex's files: an HB-75P with its Personal Data Bank, an HB-F700P booting a disk, an HB-F1XV with MSX-MUSIC, a MegaROM game with SCC; picture, sound, keys, joystick, a save across a restart | hand step, with a photo |

## 5. Order

1. **Fork path.** As GameBoy's step 0: `new_core.py msx`, the GitHub repository (Q4), the pipeline green, a pre-release `.cor`, the example
   picture on the board.
2. **P3 first.** Vendor P1, trim the devices to Q2's set, run Vivado on the builder and read the numbers. The numbers decide D2.
3. P2 and P4 (benches S2 and S4), then P5 to P13 (P14 is out). The board steps go to Alex in one session (MultiCore practice: board sessions
   bundled).

The work order is now the design's section 9, WP1–WP20 (`docs/specs/msx-architecture.md`). The list above stays as the short form.

### Decisions open for Alex

In the order the work needs them, one question at a time; decided ones say so in their line.
1. Before WP3a, how published bitstreams carry the licence notices. Alex, 2026-12-18: every GitHub release carries GitHub's automatic source archive of its tag, with `NOTICE`, `ESE-NOTICE`, `CBIOS-LICENSE`, `PROVENANCE.md` and `LICENSING.md`. Checked: pre-release `msx-<sha8>` tags point at the built commit, so that requirement is met there. Still open:
   - `bit-msx-<key>` releases are tagged at "main at upload time" (`target_commitish` "main", `ci/bits.py`), not at the built commit (e.g. `bit-msx-a52f6a4a052852f6` was built from `6c9b889`); their source archive may show a later tree. Possibly report to MultiCore.
   - Optional: a credits page inside the core, for `.cor` files passed on without their release.
2. ~~N6~~: decided 2026-12-19 (Alex): `msx2` without the JTAG debug master (`features = "none"`); `msx` keeps it. The three critical warnings per synthesis (no `jtag_tck`) are expected; `cores/msx/build.tcl` keeps the clock groups they drop (design 6.5.2).
3. Lossy levers. L3 decided 2026-12-19 (Alex): `NO_NET` in `msx2` (wired Ethernet only, WiFi stays); `msx` keeps it. L1 (N_SCC=1): unused, 2026-12-19: `msx2` routes with two SCCs (turn 4, 85.3 % LUT, WNS +0.104 ns). Alex's idea (as in reDIP-SID), a serial SCC (one datapath per SCC over its 5 channels, 6 machine clocks per SCC step at 21.477 MHz), is optional headroom, not needed for fit.
4. The core switch request to MultiCore for two bitstreams; with it, one core per bitstream in the host menu (before WP5).
5. ~~Savestates (P14) in scope~~: decided 2026-12-18, out (Alex, "Dann raus."), after the first build measured the state ports (Q-P14 in `msx-architecture.md`).
6. Open with the cartridge types (decided 2026-12-18): a firmware cartridge whose ROM file is missing is not a cartridge "without ROM" (design 4.1): its mapper maps the machine's first memory (usually its BIOS), with no error. What the app does with the writer's list of missing files: decided 2026-12-21 (media decision D1, Alex "Ja"): that slot type is refused, naming the file and its SHA1 (`lib/msxapp.cc` `load_begin`).
7. ~~Registry field `listed`~~ (MultiCore T239.4.6: hidden / test / stable, read by F5 Download): decided 2026-12-18, Alex "test ja": `test` while the core is in work, `stable` at its first real release. Done 2026-12-19 (`m1`): core-example v0.1.6 brought the key (`tools/trx64cfg.py`, default `stable`); `trx64.toml` `[registry] listed = "test"`. At the first real release: `stable`.

### Progress

**Setup, done 2026-12-17.** Alex asked "kannst du das bitte mit safari MCP machen ?" [can you please do this with Safari MCP?] and, for the builder row, "Mach du das hier gerne." [feel free to do that one here].
- **GitHub:** repository `Jondalar/TRX64U-MC-MSX` public; default workflow permissions read; the GitHub App `trx64-builder` installation extended to it.
  - Environment `vivado`: required reviewer Jondalar (id 682272), no admin bypass.
  - Environment `bitstreams`: custom protection rule of the App `trx64-builder` (integration 5845742), no admin bypass.
  - Both are the same as in the GameBoy fork.
  - The builder's fine-grained tokens T1 `BUILDS_UPLOAD_TOKEN` and T2 `SRC_API_TOKEN` are extended to the repository (token values unchanged).
- **Builder:** the row `msx` (variables `MX_`, caches `/cache/msx/{bit,runs,trx}`, key code list `pull/keycode-mx.txt`) is live on `TREX/trx64mc-builder` `main` `1ba07f6`. `pull/run_tests.sh`: 228 tests green.

**Move to trx64-mc, 2026-12-22 (Alex).** GitHub transfer of `Jondalar/TRX64U-MC-MSX` to `trx64-mc/msx`, as the organization's other cores.
- Branches, releases (all `bit-*` entries) and run history moved along; the old address forwards.
- Vivado runs on the organization's rented Hetzner server: `trx64.toml` `[vivado] host = "ephemeral"`, the organization's `HCLOUD_TOKEN`,
  `EPH_APP_ID` and `EPH_APP_KEY`, the hourly server sweep on. The host is not in the bitstream key, so no key moved. No Vivado run there yet.
- The builder setup above is history: the App `trx64-builder` is not installed in the organization, the environment `bitstreams` is unused.
  The builder's row is off (`msx` out of `SOURCES`, `MX_KEYCODE_REF` deleted).

**First publication, 2026-12-22 (Alex: "gern so, weil dann kann auch mal ein anderer testen").** `m1` goes to `main`; the tag `v0.1.0` releases `msx` and
`msx2` 0.1.0 and enters them in the registry: `publish = true`, maintainer Jondalar, state experimental, `listed = "test"`. Published before the
board test of cartridges, disks and saves; the README says so.

**Step 1 (fork path), 2026-12-17.**
- `tools/new_core.py msx --name "MSX" --four-cc MSXC`: `cores/msx` (ID register `MSXC`), the five documents rendered for this repository; `layer2_ports.py check msx`: 247 ports.
- `trx64.toml`: `cores = ["msx"]`, `[vivado] host = "builder"`, `approvers = [682272]`, `[releases]` as the GameBoy fork (repository and tag_prefix empty).
- Local checks green: `ci/lint.sh tree`, `check_ownership.py --mode fork` (0 upstream paths changed).
- Pipeline run 50152277195 (push 9edad20): lint, builder Vivado, `.cor`, emulator round green. Bitstream `bit-msx-47b268e228b57685`: WNS 0.084, 13236 slice LUTs (40.6 %), 26.5 block RAM tiles (35.3 %). `msx.cor` sha256 `22446a8e5ba9b7c40c136de7f017d5be55cef26aac5719dca40a3b84e1b41b45` (artifact `deliver-msx`).
- **Step 1 is done and pushed.** The first run is green (`bit-msx-47b268e228b57685`, WNS +0.084, 13,236 LUT, 26.5 tiles).
- **No pre-release**, because of a core-example bug with one-core forks: download-artifact v8 unpacks flat with one match, and a step is kept green by `| tee`. Reported to MultiCore and fixed upstream in core-example PR #15 (`f3170d8`). The fork merges it with the next core-example release tag.
- **Architecture and review committed** (design `docs/specs/msx-architecture.md`, revised twice; review `docs/specs/msx-architecture-review.md` with its second pass).
- The Gitea variable `SOURCES` carries `msx` (set and read back 2026-12-17); the fork's Actions settings are done (sweep workflow disabled).

**WP1 (vendor and provenance), 2026-12-17. Accepted after review (`09dfdd2`, `638dc73`; `docs/reviews/wp1-review.md`).** MSX_MiSTer `0aac8a5` vendored byte for byte (453 files, 3,229,197 bytes; `cores/msx/vendor/msx_mister/` 162, `app/data/msx_mister/` 291 with the 19 C-BIOS 0.34 ROMs and `createDev.py`), `MANIFEST.sha256`, `upstream-0aac8a5.objects` (git's raw commit and tree objects, 29 KB), `NOTICE`, `ESE-NOTICE`, `CBIOS-LICENSE`, root `PROVENANCE.md` and `LICENSING.md`. S1: `vendor_msx_mister.py verify --clone` green; `app/tests/test_vendor.cc` in `ci/lint.sh core:msx` chains every file's git blob id to the commit id offline, pins the file set, walks `cores/msx/` for ROMs and runs `make_notice.py --check` (licence coverage). Red on a copy for a changed byte with a matching manifest row, an added file and a removed file. Open: licence of `vdp_access_slots.sv` (header asked of upstream, needs Alex's OK); the ESE no-commercial-use terms against GPL-3.0 section 10/12 in one bitstream (decision for Alex, before WP3a).

**WP8 (machine table and pack writer), 2026-12-17, `c09115a`.** 252 machines, table 97,619 bytes. S5 compares 895 packs byte for byte against MSX_MiSTer's `createComp.py` / `createDev.py`: the 24 C-BIOS machines with the real ROMs, all 252 with stand-in ROMs in four variants, both firmware packs. Review `docs/reviews/wp8-review.md`: not accepted as is (B1, I1, I2, I5, text). **Accepted 2026-12-18** after the fix check and the final check (no re-review). B1 (a ROM that goes away while streaming, or whose size change changes the pack's size, is an error; a size change inside the last 16 KiB block gives the pack of the file as it now is; a stream ends at its measured size or fails), I1 (the pinned records of the Q2 strip, S5.6), I2 (a ROM file shorter than skip + size is an error naming the file; `short` variant), I5 (controls through the writer), I3 text (design 4.1 and open point 7), M1-M4. Fix check found one more hole (a ROM that grows with succeeding reads; closed, S5.7 has grow/shrink cases with capped and fixed-step readers; each end check and `lost()` red on its own) and a wrong comment in `msxscope.py` (fixed). Now 1,127 packs compared, 137 refused as the oracle refuses, 20 short-file machines refused. I4 and I6 are Alex's decisions, not touched.

**WP2 (trim, RAMs, shell), 2026-12-18, `a379bcc`, `c421978`, `2c57109`, `d8ef0b8`.** Review `docs/reviews/wp2-review.md`: accept after I1-I4 (fixed, below). `msx_top` synthesizes out of context on the builder (run 50212652166, entry `bit-msx-3f8c38eb9fa04fb3`, flat WNS +0.084; two red runs before it: Vivado refuses `package FDC` (a Xilinx primitive) and `$unit` names inside `package MSX`, both fixed by patched copies). OOC `msx_top` after the `dpram` fix (run 50217121780, entry `bit-msx-9a5f43ee2540ffcd`, flat WNS +0.084): **24,378 LUT, 14,848 FF, RAMB36 36, RAMB18 17, DSP 9.** Top blocks by LUT (parents include children): msx 16,427; devices 12,516; dev_FDC 5,247; memory_upload 4,117; dev_TC8566AF 3,721; msx_cpu 3,093 (TV80a 3,084); dev_v99 ~2.1k; dev_opll ~1.8k. The first green run (`bit-msx-3f8c38eb9fa04fb3`) showed **237,095 LUT: wrong**: `dpram` had both ports in one process, Vivado dissolved `track_dpram` (190k LUT) and nvram's buffer into registers ("RAM has multiple writes via different ports in same process"); the only two RAMs of the tree it did that to. Block RAM of OOC `msx_top` as built: 36 RAMB36 (VRAM 32, track buffer 2, `pc_rom` 2) + **17 RAMB18**: IKAOPLL `logsinrom` and `exprom` 2 + 2 per OPLL = 8, `jt49_exp` 1, `matsushita`, `rtc` `ram_v`, `kbd_ram`, `chr_ram`, the V99 FIFO and two sprite line buffers, nvram's buffer. With the host (17 RAMB36 + 15 RAMB18) and the shell (cache data 4 + writer 2 RAMB36, tags 1 RAMB18) that is 59 RAMB36 + 33 RAMB18 = **at least 76 tiles of 75, even if every RAMB18 pairs: over by one tile** (design 2.4; its earlier 4-9 RAMB18 and "one whole tile spare" were wrong). Lever not yet measured: `ROM_STYLE distributed` for the IKAOPLL and jt49 ROMs (9 RAMB18 = 4.5 tiles, ~250 LUT, a property in `build.tcl` or an XDC, no patch). `TV80_Reg` (811 LUT) and nvram's `fl_map` (256 FF), the V99 palette (148 FF) stay flip-flops by upstream's design.

**WP2 review fixes and the OOC half of WP4, 2026-12-18, `34ea086` (run 50223863251 green, pre-release `msx-34ea0865`, entry `bit-msx-54704fa4305b95bd`, flat WNS +0.084, flat 13,236 LUT as before).**
- Fixes: I1 `test_vendor.cc` S1.7 applies all 14 diffs in CI (six controls); I2 dated GPL-3.0 5(a) notice as the first line of each of the 14 changed copies, NOTICE generated from them; I3 `ddram.reset` is the core reset; I4 block RAM recorded (design 2.4); M1, M2 (`dpram_dif` removed), M4, M5, M7 fixed; M3 and M8 listed (M3: stubbed device types still count as one copy, the app strips them; M8: design 7, risk 2).
- **Measured, OOC `msx_top` alone (no shell, no `opt_design`), the `measure/variants.tcl` loop of `build.tcl`; each variant `N_OPLL = 1` except `full`:**

| Variant | LUT | FF | RAMB36 | RAMB18 | DSP | LUT over the 15,214 headroom (OOC only) |
|---|---|---|---|---|---|---|
| `full` (as built, `N_OPLL = 2`) | 24,381 | 14,840 | 36 | 17 | 9 | 9,167 |
| `msx1` (TMS, WD2793) | 16,630 | 9,988 | 20 | 8 | 9 | 1,416 |
| `msx2_wd` (V99, WD2793) | 19,613 | 12,132 | 36 | 13 | 9 | 4,399 |
| `msx2_tc` (V99, TC8566AF) | 21,918 | 12,746 | 36 | 13 | 9 | 6,704 |

  Top blocks, `full`: TV80a 3,084, `memory_upload` 4,120, TC8566AF 3,721, WD2793 1,523, `fdd` 1,250, V99 2,139, OPLL x2 1,842, SCC x2 919, `nvram` 1,613. Shell not in these numbers (design 2.4 estimates +2.0k..3.5k), nor the OOC-against-flat factor (review: 0.92-0.98).
  Tiles with host and shell, best case (every RAMB18 pairs, also across host and core): `full` 76, `msx1` 55, `msx2_wd` 74, `msx2_tc` 74 of 75. Usable whole tiles beside the host: 43 certain (the host's 15 RAMB18 alone), 50 if they pair. Without pairing between host and core, `msx2_*` need 81.
  Not matching the design: `msx1` has 20 RAMB36 (VRAM 16, not 32: the unused `vram_hi` is swept), so against the full set's 32 the 16 KiB patch (not built) saves 28 RAMB36, of which the measured `msx1` already shows 16 and the patch adds 12; stubbing the TMS makes the V99 452 LUT larger (2,139 to 2,591). Details design 6.2. No fit decision is drawn: Alex's.

**Lever run (2026-12-18, `bit-msx-a52f6a4a052852f6`, run 50237961125, commit `6c9b889`; green, flat WNS +0.084, bitstream unchanged in content).** First run 50231085861 (entry `bit-msx-eec52120e5577abf`) gave the same numbers except N3: Vivado takes no `foreach`/`puts` in an XDC, so N3 was re-run. OOC `msx_top`, Vivado's combined LUT count, delta against the base named:

| Variant | what | LUT | FF | RAMB36 | RAMB18 | DSP | base | dLUT | dRAMB36 | dRAMB18 |
|---|---|---|---|---|---|---|---|---|---|---|
| `full` | base | 24,381 | 14,840 | 36 | 17 | 9 | | | | |
| `msx1` | base | 16,630 | 9,988 | 20 | 8 | 9 | | | | |
| `msx2_wd` | base | 19,613 | 12,132 | 36 | 13 | 9 | | | | |
| `msx2_tc` | base | 21,918 | 12,746 | 36 | 13 | 9 | | | | |
| `msx2_wd_reg` | N1 TV80_Reg as RAM (as built: breaks the INI/OUTI flags) | 19,388 | 11,960 | 36 | 13 | 9 | `msx2_wd` | -225 | +0 | +0 |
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

Numbers differ from the plan of design 6.5.2: N1 -225 as built (not -700..780: `TV80_Reg` goes 807 -> 447-454 LUT + 32 LUTRAM, the rest stays); **N1 as built breaks the flags of INI/OUTI (after every INI/OUTI Z = 0, S = 1); its fixed form (a second RAM32M set) is an estimate of about -117, so every `_nl` base below rises by 108 (design 6.5.2, 6.5.4): `msx1_nl` 15,565, `msx2_wd_nl` 18,553, `msx2_tc_nl` 20,587, `full_nl` 22,713 (estimate, not measured); N3 by XDC does nothing (`get_cells` finds no cell, Common 17-55; use the attribute in rtl: RAMB18 -5, LUT +82); L5 -1,567 (not ~600: with `flash_bus.data_valid` constant 0 the logic behind it collapses too, so the stub overstates the flash engine); the TC lever forces `MF` = 1 and ties units 2-3 off, without the "FM answers no data" reply (a few LUT). The `*_nl` bases carry N3 as the rtl attribute.

| Host top (flat design, synthesis only, before `opt_design`; example layer2 as the MSX picture path) | LUT | FF | RAMB36 | RAMB18 | DSP | tiles | dLUT | dRAMB18 |
|---|---|---|---|---|---|---|---|---|
| as published (`features = "jtag"`) | 14,051 | 17,829 | 19 | 15 | 35 | 26.5 | | |
| no JTAG debug master (N6; `features = "none"`) | 12,990 | 16,624 | 19 | 11 | 35 | 24.5 | -1,061 | -4 |
| `NO_NET` (L3) | 13,364 | 16,842 | 19 | 11 | 34 | 24.5 | -687 | -4 |
| both | 12,287 | 15,684 | 19 | 7 | 34 | 22.5 | -1,764 | -8 |

The published flat design after `opt_design` and routing is 13,236 LUT (`report_utilization`, depth 4; the 14,051 above is the synthesis count of the same design: `opt_design` takes ~800 off). In it: `ultimate_sys` 4,750, `hdmi_out` 4,485, `ddr2_ctrl` 776, `jtag_dbg` 665, **`layer2` (the example's, which the shell replaces) 631**, `c64u_keyboard` 293, `mig_arb` 257, `trx_tone` 222, `rmii_transceiver` 137, `con_ring` 121 (+4 RAMB18). Without JTAG `con_ring` is 18 LUT and `layer2` 561 (its JTAG read sees constants).

**WP6 (machine bench, first mode), 2026-12-18.** `cores/msx/sim/machine/`: `machine.sh`, `tb_machine.cpp`, the Z80 test program's generator (`z80gen.py`, its model `z80model.py`, `z80asm.py`), `expected.txt` and `expected/*.png`; `app/tests/test_machine.cc` runs `machine.sh --quick` inside `ci/lint.sh core:msx`. `msx_top` of `core.toml`'s list in Verilator (167 files), ideal memory on ch1 to ch3 and on `ddram.sv`'s DDR2 side, the vendored `memory_upload` loading the packs of WP8's writer (the bench links `app/lib/msxpack.cc`); `-DMSX_UPSTREAM_LOADER` and `rtl/patched/memory_upload.sv` + `lib/crc32.sv` in the bench's own list as 9.2 says (the define does nothing before WP-R1). **S2 first mode: green.**
- Logo frames, SHA-1 over every pixel of every DE line, looked at once as PNG: MSX1 284x294 `8b05fcec4267275fdea6feebb8bd0adb3907a348` (static from frame 20 to past 130), MSX2 and MSX2+ 583x293 `391cddfc3b226b96bf25da6d2903d7450d329275` (animated until frame 88, then static; the MSX2 and MSX2+ ROMs draw the same picture, their packs, ROMs and start-up frames differ).
- Z80 test program (generated, 32 KiB ROM in C-BIOS's main ROM place, 72 groups, 2,331 vectors, 3.7 s of machine time): all documented instructions except HALT and RST 0, and no interrupts; the R register only as `LD R,A` then `LD A,R` (206 of 256 unprefixed opcodes in vector groups, the rest of the control flow in script groups; CB 176, ED 57, DD 84, FD 84, DDCB/FDCB 130 each), the undocumented IXH/IXL forms, SLL, the register copies of DDCB/FDCB, INI/IND/OUTI/OUTD and their repeating forms on the PSG (ports A0-A2) with their flags, expected values from an independent model; record `5a38305400481b096f5ad6c900000000`; equal on MSX1, MSX2, MSX2+. INI/OUTI/INIR/OTIR flags match the model in every vector.
- Controls (second model, one copy of a vendored CPU file changed): DAA +7 fails `daa`, INI/OUTI with H = 0 fail `ini_ind`, `inir_indr`, `outi_outd`, `otir_otdr`, nothing else; the same short program passes on the model as it is.
- Time: whole bench 114 s on 10 cores (750 s CPU), `--quick` (MSX1 logo, short program, controls) 50 s, `ci/lint.sh core:msx` 3 min with it. About 0.8 M clocks/s: C-BIOS needs 43 M clocks (2 s of machine time) to the MSX2 logo.
- **Found:** the vendored TV80 does not set F3/F5 for IN r,(C) (`tv80.sv` `I_INRC` sets S, Z, P/V, H, N only) and for LD A,I; a real Z80 and openMSX take them from the data. Masked in the program (group `in_r_(c)`, `ireg_iff_r`), not changed. For Alex/WP5 to decide.
- **Open:** the reset contract of 9.5 (Matsushita SRAM FFh after a load, control a hold of 2,047 clocks) needs CTRL b2 / `upload_reset` of WP3a and R1's `msx_system`; the vendored loader's own reset is not under the bench's control. The second mode (R1's tables, equal hashes) waits for WP-R1. The test program does not cover interrupts (IM 0/1/2, NMI, HALT): C-BIOS runs IM 1 with the VDP interrupt every frame to its logo.

**WP-R1 (loader by the app), 2026-12-18.** `cores/msx/rtl/own/msx_loader.sv` (tables behind WP3a's loader page, byte map in its header and `app/lib/msxload.h`; live: `upload_reset` = load hold, the firmware-switch gate), `rtl/patched/msx_system.sv` (loader in `memory_upload`'s place; the vendored one behind `MSX_UPSTREAM_LOADER`; every other `memory_upload` port tied as 9.5 lists), `msx_top.sv` (the bundle connected), `core.toml` (`msx_loader.sv` in; `memory_upload.sv`, `crc32.sv` out), `sim/lint.sh` (step 3b: the `MSX_UPSTREAM_LOADER` list elaborates, and not without the define), NOTICE "replaced by". App: `app/lib/msxload.{h,cc}` walks the packs as `memory_upload.sv`'s state machine does (same states and registers; bulk fills; ROM bytes by `ddr_write`, the power-on patterns, the FFh fills; firmware-pack ROM copies in one pass; CRC search of `vampier.db`; flash_area, machine_id, rom_crc, firmware switch for R2) and writes the tables; `load()` is the sequence of 4.2 under B. `app/tests/test_msxload.cc` (enum numbers against `msx_package.sv`, page map, small pack, sequence, limit). **Equivalence bench `sim/loader/` (`loader.sh`):** vendored `memory_upload` + real `ddram.sv` against `msx_loader` fed by `msxload`, per package (MSX1, MSX2/2+). Full run (before the throttle): every machine x cbios/s0 EN/s0 JP/s1/s2 = 1,027 loads per package, all outputs and the memory image equal; quick forms of the cartridge matrix, ROM-by-DB for all 42 firmware configurations, plain ROMs, no DB, no firmware pack, eject/reload, damaged and synthetic packs, an FDC cartridge in a machine with an FDC: equal. Controls 1-12 red. Quirks of `memory_upload` kept by the port (and compared): a fill of size 0 writes one byte; stale registers across loads. **Open:** R1's saving (OOC tables of this push against the one before) comes with the builder run; the full bench (all cartridge combinations, 16 MiB cases) runs overnight, not in CI; the app's window limit (31 MiB) is `Request.mem_limit`, the bench's 32 MiB; firmware-pack tables must fit 8 KiB (`ERR_BUFFER`; the real packs use 0x700).

**WP3a (clock, gate, registers, layer2), 2026-12-18.** `rtl/msx_clk.v` (the fifth MMCM at 21.477273 MHz, `msx_free`, the BUFGCE `msx_clk`, the gate `run`, STATUS b1 as the gate's acknowledge, the load counter for b3, the crossings of CTRL, KEY/RAWKEY and the status word, the frequency and held-clock counters), `rtl/msx_regs.v` (the whole map of design 9.5: CTRL b2, STATUS b0-b7, VARIANT, INVAL, KEY lo/hi, RAWKEY queue of 16, STATUS_WORD with commit, STATS, the loader page forwarded under CTRL b2; reserved offsets read 0), `layer2_msx.v` (`msx_top` instance and bundle behind `MSX_V_MEASURE`, `core.toml` `defs`), `msx.xdc`, `app/gateware.toml`, `build.tcl` (host-switch defines appended; fourth pass `NO_C64VIDEO`), `sim/l2/` (sections base, regs, gate, loader, load, sw, key, freq; 15 controls, each fails its section). RAWKEY events reach the machine as `ps2_key[9:0] = {~release, 00, code}`. Run, flat LUT and WNS: see the entry below once the builder run is green.

**Milestone 1, integrator, first act (branch `m1`, 2026-12-18; no builder run yet).** Merged `wp-r3` (keyboard R3, block 4; NOTICE regenerated, the "replaced by" line of `rtl/own/keyboard.sv` added). `app/gateware.toml` declares every range of 9.5 (mouse, rtc, tape, disk, nv, stats_ext, nv_page2; the owners replace the one `data` property with their fields). `core.toml` of `msx` is MSX1: `defs` `MSX_V_OPLL1 MSX_V_NO_TC MSX_V_VRAM16` (`MSX_V_MEASURE` gone), `rtl/stub/msx1/` (V99, RTC, S1985, Matsushita, Kanji12, rensha, mapper RAM; from `measure/stub/`), `rtl/stub/msx2/dev_tms.sv`, the vendored V99/TC/RTC files out of the MSX1 list (24 files: sim/lint.sh step 4 proves the list is the reachable set), N7 (`MSX::VRAM_AW` 14 under `MSX_V_VRAM16`, `vram_hi` only at 16; `msx_package.sv`, `rtl/patched/msx_system.sv` and their diffs). `layer2_msx.v`: `msx_top` in the flat flow (RTC through `msx_clk.v`, handshake onto `msx_free`), `msx_regs.v` forwards four buses (mouse, mm = tape + stats, dk, nv + page 2) to the blocks that own them, registered, read data two clocks after `re`; the JTAG read skips them. `measure/variants.tcl`: `msx2` (the MSX2/2+ list) and `msx2_nl`; `build.tcl` `msx_measure` 0 (OOC loop and host-switch passes off, the post-route hierarchical report stays). `sim/lint.sh` elaborates the integrated top `layer2_msx` (with `sim/l2/unisim.v`), both lists (msx, msx2). The ports of blocks 5-9 are tied idle in `layer2_msx.v` until their branches merge (no push before that); `docs/handover/integrator-plan.md` says where each lands.

**Way of working (Alex, 2026-12-17).**
- The session orchestrates. Agents by role: Architect Opus, Coder Sonnet, Reviewer Opus, Doku Sonnet.
- An agent at about 250k context commits its own paths, writes a hand-over, and a new agent continues.

**2026-12-27:** version 0.3.0 of both cores on branch `sdk-0.9.0`: SDK 0.9.0 (Reset and Restart Core are the base's, first rows of F1), the scripts and the pipeline from `trx64mc-cli` 0.3.0, `cores/<id>/stage.toml`, `parts` for the XC7A50T and the XC7A100T. No gateware change; `build.tcl` names the part in the line `tools/build_part.py` exchanges. The bitstream keys are new, because the build scripts are. Board open.

## 6. Later, and out

Out until decided otherwise:
- turbo R and the 1chipMSX (decided out, Q2);
- muhanpong's V9968, V9990 and MSX-AUDIO;
- the Sony features no source emulates (section 1.3);
- MIDI, OPL4/MoonSound, OPM (decided out, Q2): the Yamahas' FM unit (OPM) and its MIDI (YM2148) stay out, the machines run without them;
- tape recording.

Each line moves into scope only by a decision with Alex.

**WP5 (no-loss levers), 2026-12-18.** N1 (fixed: `rtl/patched/tv80_reg.sv`, a second RAM set with three read ports for TV80's M1 copy of BC, HL, IX/IY; `tv80.sv` follows), N2 (`msx_cpu.sv`), N3 (rom_style attribute in `IKAOPLL_op.v`, `jt49_exp.v`), N4 WD (`fdc.sv`) are patched copies in the `rtl` list, each with `.diff` and dated notice (19 changed copies; NOTICE, PROVENANCE, LICENSING, `test_vendor.cc`, `make_notice.py`, `sim/lint.sh` cover the `.v` ones). N4 TC and N5 stay WP-R4b's rules (plan 9); `measure/lever/` keeps only `tc8566af.sv` for `msx2_tc_nl` and `full_nl`. `tv80.sv` also sets F3/F5 of IN r,(C), LD A,I, LD A,R from the result as a Z80 does (WP6 review); `sim/machine/z80gen.py` masks removed, `expected.txt` `z80` record re-derived (full machine run outstanding). `sim/cpu/run.sh`: vendored against patched CPU on every clock (30 runs, sweep of all CB, ED, DDCB, FDCB and 250 of the base/DD/FD opcodes, directed block I/O, random WAIT/INT/NMI), 1,240+ block I/O instructions against a model of openMSX's `CPUCore`; controls (M1 copy tied to 0) fail both and the OUTI/JR NZ loop never ends. Run 50270386538 green (`bit-msx-d2b9d9ec7f2aa380`, flat WNS +0.084). OOC LUT of the bases: `msx1` 15,608, `msx2_wd` 18,594, `msx2_tc` 21,708, `full` 23,817 (RAMB18 3 / 8 / 8 / 8); with the TC lever `msx2_tc_nl` 20,629, `full_nl` 22,754. TV80_Reg 494 LUT.

**Milestone 1, integrator, turn 3 (branch `m1`, 2026-12-18).** Block 11 reverted (`2ca5a57`, merge `a58053e`; history keeps them); R4a/R4b faces without state words; `msx_vram` gone (N7 is `msx_system.sv`'s `spram` pair again). `build.tcl` measures N6, L3, L1 for `msx2` (each alone and together, LUT after `opt_design`); the flat flow has no lever. Details: `docs/handover/integrator-turn3.md`.

**Milestone 1, integrator, turn 4 (branch `m1`, prepared 2026-12-18, pushed 2026-12-19).** `msx2`'s REQP-1962: each 64K VRAM plane is two 32K banks (`msx_system.sv`); `msx_devram` keeps FLMAP and the FLASH readback in distributed RAM (estimate -0.5..0.8k LUT, both cores; `sim/nv` not run yet, night). Loader and the FDC faces unchanged (no cone to take without a contract change). `msx2` with N6 + L3 (decided 2026-12-19) and two SCCs: the routing trial; `build.tcl` measures L1 beside it and keeps the host's clock groups without `jtag_tck`. Details: `docs/handover/integrator-turn4.md`.

**Milestone 1, integrator, turn 4 result (run 50482510598, `m1` 18a2506, 2026-12-19): all jobs green incl. "Emulator: msx/msx2"; the first full build of both bitstreams (milestone 1's build goal reached).** `msx` `bit-msx-0653b687814da857`: 25,778 LUT (79.1 %), 36 / 75 BRAM tiles, WNS +0.217 ns, 0 routing errors. `msx2` `bit-msx2-3edab15a9e2e86e3` (N6 + L3, `N_SCC = 2`): 27,793 LUT (85.3 %; 29,158 after `opt_design`), 62.5 / 75 tiles, WNS +0.104 ns, 0 routing errors. L1 pass (`N_SCC = 1` on top): 28,601 after `opt_design`; not needed, L1 stays unused. Open: the devram slimming of `802b137` is unproven (`sim/nv`, night only); `sim/nv`, `sim/fdc`, `sim/l2`, `sim/machine` are on the night list. The board step (design 9.1 "The board") waits for the app (WP9a, in work).

**Milestone 1, integrator, turn 5 (branch `m1`, 2026-12-19): the files for the board test of design 9.1.** Merged WP9a (`m1-app`: machine list, ROM lookup, load, 576 x 576 = review R1) and the turn-4 review. Fixed: R2 (`msx_fbw` flips its line-buffer half only when a job takes it), R4 (the crossing comments: the margin is the receiving synchroniser's two clocks), R5 (`default_nettype none` in the layer2), R6 (a KEY_HI write in the clock the pending event leaves stays pending), R7 (`vinfo` removed: nothing reads it); `msx_devram`: a FLMAP window write no longer waits behind a pending mark (it lost the mark of a held flash write). `sim/nv` reaches R8's three paths (code only, night list). Record 8: `tools/pack_core.sh` packs `build/<id>/files` from core.toml `install_stage` (`make_files.py`: C-BIOS of the bitstream, `vampier.db`, `NOTICE`, `ESE-NOTICE`, `CBIOS-LICENSE`; a fork change of upstream's script). R3: no bus-skew constraint (MultiCore sets none). Details: `docs/handover/integrator-turn5.md`.

**Milestone 1, integrator, turn 6 (branch `m1`, 2026-12-19): core-example v0.1.6 merged, not pushed.** Turn 5's run 50536397438 was green (keys `msx-aa9d59cf95a80548`, `msx2-57b618463018fd22`). Merge 7639c18 (install keys #23, build keys #22, `[registry] listed`, SDK 0.6.7): `tools/pack_core.sh` is upstream's again (`check_ownership.py`: 0 upstream paths changed). Record 8 through upstream's `install_stage`: `cores/msx/install/make_files.py`, a generated copy in `cores/msx2/install/`; same paths as turn 5 (msx 10, msx2 17), every file byte-equal but `NOTICE` (it names the new path). `listed = "test"` (item 7 closed). Both bitstream keys move through upstream alone (`tools/build_core.sh`/`.tcl` and three new build values in `ci/keys.py`): `msx-42e46768edda0011`, `msx2-ced5c3d6e7445113`, no entries yet; Vivado's input for our cores is unchanged, so a push costs two builder runs for the same design (the orchestrator's / Alex's call). Details: `docs/handover/integrator-turn6.md`.

**Milestone 1, integrator #11 (branch `m1`, 2026-12-21): SDK 0.7.0 from `trx64-mc/sdk-foundation` (base API 4.5), not pushed.** `sdk.pin` by hand; `base_blocks` loses `partition` (gone from the SDK's `host.toml`); app tests, descrec, `app_build --dry-run`, `make_variant --check` green; keys unchanged (`msx-42e46768edda0011`, `msx2-ced5c3d6e7445113`). `docs/handover/integrator-turn6.md` section 9.

**First board test, 2026-12-21 (turn-5 files, m1 08e642c).** `msx`: Sony HB-75P boots MSX BASIC 1.0 (28815 bytes free), C64 keyboard typing and PLAY with sound work. Both cores show the picture 96 source pixels left of centre: `x0 = 576` in `app/desc.toml` against the SDK's centre 672 (`width_factor(4,3,1)` = 1). Fixed to `x0 = 672` (app only, keys unchanged). `msx2` test running; the board's `/SD/msx` holds games only (cartridges WP11, disks R4).

**Media work, integrator (branch `m1`, 2026-12-21): `.rom` cartridges, `.dsk` disks and the saves in both cores, not pushed.** Plan `docs/handover/media-plan.md` (Architect). Alex's media decisions D1-D9 (its section 5), each answered "Ja", one at a time: every recommendation stands. D1 a firmware cartridge whose ROM is missing is refused, naming file and SHA1. D2 a ROM not in `vampier.db` and over 64 KiB is guessed (Konami, Konami SCC, ASCII8, ASCII16) and said so, plus "Choose mapper" per cartridge. D3 Reset is the MSX reset without reload; the machine loads again only when machine, cartridge, slot type or mapper changed, or after Restart core. D4 own setting "Autosave battery RAM" (On): dirty saves written at menu open, and at Reset, eject, Return to host, power-off whatever it says, plus the task "Save battery RAM now". D5 names `saves/<ROM name>.sav`, `saves/<machine id>.nv`, `saves/FM-PAC.sav` / `GM2.sav`, `-B` for slot B when both slots hold the same. D6 write protect automatic for a read-only file plus a setting per drive (Off). D7 "Create blank disk" in the app (720 / 360 KB, MSX-DOS format). D8 cartridge endings `.rom .mx1 .mx2`. D9 not in this work, separate packages: `.cas` (WP13), MSX2 clock (WP17), SHA1 scan (WP9b), joystick / mouse (WP16), firmware switch, border, audio page (WP18). Order (Alex: "Ne leg einfach los. Bauen alles. Dann vivado. Dann Test. Keine benches vorher." [Just start. Build everything. Then Vivado. Then test. No benches before.]): M1-M5 at once, then `msx2` and the docs, one builder run of both cores, the board session (plan 3.3); the night benches (WP-N) after the board.
- Merged: `media-m5` (M1 `aac35d7`, M2 `a1357c4`, M3 `0813ab9`, M4 `407016f`, M5 `dd7e40a`, merge `f893211`; fast-forward) and `media-m1` `c3c26eb` (merge `83ef055`: `cart_slots` equals the XMLs' `<cart>` for all 252, the `ERR_NO_MEMORY` cases were a test artifact, stepped = one-shot for all 504 loads). No gateware change: both bitstreams build from `a97c5eb`'s RTL.
- Integrator: `test_machine_app` finds the states by name; a disk in a drive the loaded machine does not have (`msx_config.fdd[1:0]`, `msxapp::drives`: `msx` 124 machines none, 7 drive A only; `msx2` 47 none, 62 drive A only, 12 A and B) is mounted and the answer says it is not read, "and reset" also as a notice, a load that leaves a mounted disk without its drive says so in "Last load"; `cores/msx2` regenerated (app only).
- Tests: the 8 host tests green in both cores, `descrec.py compile`, `app_build.py --dry-run`, `make_variant.py msx2 --check`, `test_mkdsk.py`, `test_make_variant.py`. `ci/lint.sh` not run (it builds Verilator models). The blank disks' BPB, media byte and FAT start are byte-equal to real MSX disk images. Untried until the board: every disk, save and flash path through the gateware (`sim/fdc`, `sim/nv` never ran), the base's job stepping, autosave end to end. Details: `docs/handover/media-integration.md`.
- Review fixes (media review 2026-12-21, app only, no gateware; both cores): B1 a Reset no longer re-applies an unchanged "Slot 1/2" (chosen mapper and an inserted ROM stay; the setting follows insert/eject), B2 one more DISK +0 write per mount makes a disk swap under the freeze visible to the WD/TC faces, B3 `machine.sel` never stays open in the read cache, G1 a failed save or drain stops an action once and lets the repeat go on, G2 a save file that did not load is written only by "Save battery RAM now", G3 with the menu open `msx.poll` runs `media.poll` only while the disk needs it; 11 of 12 nits (nit 10's drive choice left, D7). Tests first, all green; gateware sticky disk-change flag noted for the next run. Details: `docs/handover/media-integration.md` section 8.
