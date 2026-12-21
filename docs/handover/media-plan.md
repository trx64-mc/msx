# Media plan: `.rom` cartridges and `.dsk` disks in both MSX cores (Architect, 2026-12-21)

**State 2026-12-21:** M1-M5 merged into `m1`, G (`cores/msx2`) and D done, section 7 fixed; not yet built or tried on the board. `docs/handover/media-integration.md`.

Goal (Alex, 2026-12-21): "Bau mal die fehlenden Teile bitte ein auch. Also .rom und .dsk Support in der App." Done means: on the board, in `msx` and
`msx2`, a user picks a `.rom` or a `.dsk` in the browser and the game runs, with its saves (cartridge SRAM / flash, machine NV, disk write-back,
write protect), for every cartridge and disk type the cores support. Branch `m1` (b56f334), SDK 0.7.0. Everything below is read from the code; where
a doc says otherwise, section 7 names it.

## 1. What exists and what is missing (code-verified)

### 1.1 Gateware: complete for this plan, wired in both bitstreams, but never simulated

| Part | Where | State |
|---|---|---|
| Loader tables incl. cartridges (`cart_num`, firmware switch) | `rtl/own/msx_loader.sv`, `layer2` page 1 | built |
| Cartridge SRAM | system memory (`lookup_SRAM[1]`/`[2]` = slot A/B, `msxload.cc:754,764`); the app reaches it at `0x02000000 + sysaddr` | built |
| Flash writes (ASCII16X, KUC) | `msx_mem.v:42-48,98-113` ch2 into system memory; marks in `msx_devram.sv:283-288` (FLMAP) | built |
| Device RAMs, dirty bits per owner | `msx_devram.sv` (RTC, Matsushita, S1985 through the window; DIRTY b0 machine, b1/b2 slots: `:262-264`, same rule as `vendor/.../nvram.sv:272-279`) | built, wired `msx_system.sv:493-498` |
| Sector buffer + link to the app | `msx_secbuf.sv`: DISK regs 100-13F are the base's `[sector_media]` mailbox (`:22-35`, decode `:131-178`); geometry only 1440/1280/720/640 sectors (`:114-122`, = upstream `FDD/fdd.sv:63-66`); `+1` read-only bit (`:141,155`) that the base never writes | built, `layer2_msx.v:398`, `layer2_msx2.v` |
| WD279x face (both cores), TC8566AF face (`msx2`) | `msx_wdface.sv`, `msx_tcface.sv`, instanced in `rtl/patched/fdc.sv:59,98` | built |

`sim/fdc`, `sim/fdc/tc`, `sim/nv`, `sim/machine` S7 have **never run** (`m1-r4a.md` "the bench was not run", `m1-r2.md` "never built or run"). The first
`.dsk` / save on the board would be their first execution. **No gateware change is planned** (section 4); WP-N runs those benches first.

### 1.2 App: the loader can do cartridges, nothing feeds it

| What | Code | State |
|---|---|---|
| Cartridge ROM into system memory, CRC32 search in `vampier.db`, plain ROM by header (<= 64 KiB), firmware cartridges via the firmware pack, FDC cartridge restart | `msxload.cc:729-770` (BLOCK_CART), `:354-417` (`search_crc`), `:24` `ROM_MAX` | done (R1, memory_upload-equivalent) |
| `vampier.db` = CRC32 + configuration id only, no SHA1 | `msxload.cc:387-393` | - |
| Slots always empty | `msxapp.cc:324` `cart_typ = CART_TYP_EMPTY`, `Sources.rom[]` never set | **missing** |
| Unknown ROM > 64 KiB | `msxload.cc:412` `ERR_NO_CRC_FOUND`, no override, no guess | **missing** |
| Every Reset reloads the whole machine (and `sram_init` wipes the device RAMs) | `msx.cc:341-376` -> `msxapp::load` -> `msxload::load` sets CTRL b2 (`msxload.cc:1104-1105`) | behaviour to decide (D3) |
| Save images in / out | no `msxnv`; seed `sim/nv/nv_app.{h,cc}` (std::vector, heap) | **missing** |
| No load step for saves between "b3 fell" and INVAL | `msxload.cc:1115-1121` | **missing** (hook) |
| `.dsk`: no `[sector_media]`, no `[[media]]`, no file actions, ro bit never written | `desc.toml` (none), `msx.cc` (none) | **missing** |
| **The base's media engine never runs.** The disk mailbox (`sec_service`), USB key events (`rawkeys_pace`) and idle sync are served only by `engines_poll`, reached only through the op `media.poll` (MultiCore `coreapp/src/engines.cc:99-113,183`; "the core's service is its own, so the base's media.poll does not run", `cores/c128/app/lib/c128.cc:1363`). Our `service_op = "msxkbd.poll"` (`desc.toml:23`) never calls it (`msxkbd.cc:442-457`) | | **bug today**: also explains a USB keyboard that does not type (board-check it) |
| One open file in the app (`msx.cc:155,175-189`): pack ROMs and cartridge reads would reopen per chunk | | to fix |
| CoreHooks table ends at `menu_closed` (`msx.cc:393`): no `cold_start`, `media_flush`, `media_pending`, `slot_*`, `freeze_start` | | to extend |

### 1.3 Prior art used (SDK 0.7.0 base, MultiCore)

- `[sector_media]` + ops `sectors.mount` / `sectors.eject` (base: `engines.cc:174-175`, SDK `sectors.cc:115-160`): mount, eject with write-back, idle sync 1 s,
  "Persist medium mounts", "Saving media". Amiga HD0-2: `cores/amiga/app/desc.toml:295-323,524-536`. Our state for a unit: `ctx.media_source("DSK0")`
  (`svc_ctx.h:59-67`). `sec_mount` learns `writable()` but writes no ro bit (`sectors.cc:127,158`).
- `[mount]` + `slot_spec/slot_mount/slot_eject` (`core_hooks.h`, api.md 9.7.11): the cartridge slots, persisted by the base. CPC/NES desc.toml are the pattern.
- `[[filetype.action]] job = true` (api.md 6.8.7): a load in steps with "Loading <file> nn%" and cancel.
- `media_flush` / `media_pending` hooks, called by `media_writeback` at reset, eject, core change, power-off (`engines.cc:35-60`).
- `freeze_start` hook (base 4.5, api.md 9.7.15): the moment for autosave at menu open.
- Library poll with `when_frozen` (`libapi.h:151-155`): our media poll.
- NOT usable: `svc_wb` (one medium per core, `svc_wb.h:6-9`; MSX has up to three owners); `disk.create` (formats apple2_dsk, adf, atr, cpc_dsk only, `newdisk.h:30`).

## 2. The user flow

### 2.1 `.rom`
1. F3 Library -> `game.rom` (`.rom .mx1 .mx2`, D8) -> "Insert in slot 1 and reset" / "Insert in slot 2 and reset" (also the "Cartridge 1/2" rows of the media tab).
2. A job (`job = true`): the dirty saves of what leaves are written; CTRL b0+b2; the machine and both slots load in steps ("Loading game.rom nn%");
   tables; b3 handshake; **the save images load** (`saves/game.sav`, machine `.nv`, D5); INVAL; release; the menu closes. The slot holds the path only
   after the last chunk (api.md 6.8.7). Cancel: the slot is emptied and the machine loads without it.
3. Mapper: DB hit, else header (<= 64 KiB), else guess (D2), else a message naming "Cartridge 1 -> Choose mapper". The row says
   `game.rom (KonamiSCC, database|header|guessed|chosen)`. "Choose mapper" (ask_list of the ROM configurations) reloads; a new insert resets it to Auto;
   the spec keeps it (`KonamiSCC /usb0/msx/game.rom`).
4. Slot type settings "Slot 1" / "Slot 2" (when = reset): upstream's lists (`msx_config.sv:20-25`) minus the out types (decision 1, 2026-12-18):
   Slot 1: Cartridge file, FDC, SCC, SCC+, FM-PAC, MegaSCC+ 1MB, GameMaster2, Empty; Slot 2: Cartridge file, SCC, SCC+, FM-PAC, MegaSCC+ 2MB,
   MegaRAM ASCII-8K 1MB, MegaRAM ASCII-16K 2MB, Empty. A firmware type whose ROM (`FM_PAC_EN.ROM`, `GM2.ROM`, `VY0010.ROM`) is missing: D1.
5. Saves: ASCII8/16-SRAM, FM-PAC, GM2, flash: written when dirty at menu open ("Autosave battery RAM" On, D4), at Reset, eject, Return to host,
   power-off (`media_flush`), and by the task "Save battery RAM now". Only owners whose DIRTY bit is set; flash: header + marked 64 KiB blocks.
6. Eject: save that owner, empty the slot, reload. "Persist medium mounts" restores the slots at start (stored only; the release loads).

### 2.2 `.dsk`
1. A disk needs a drive: a machine with one (WD2793 in 73, TC8566AF in 10 of the 256 definitions, msx.md Q2) or Slot 1 = FDC (`VY0010.ROM`). Mounting into a machine with no
   drive works and says so.
2. F3 -> `game.dsk` -> "Insert in drive A and reset" / "Insert in drive A" / same for B. Our op: size must be 737,280 / 655,360 / 368,640 / 327,680 bytes
   (else refused with the size: what `msx_secbuf` and upstream `fdd` accept), opens it to learn `writable`, writes DISK `+1` ro = read-only file OR the
   drive's "Write protect" setting, then `sectors.mount` (ops->call); "and reset" then `machine.cold_reset` (a warm reset boots the disk).
3. The machine reads through the face -> `msx_secbuf` -> mailbox -> our poll calls `media.poll` -> `sec_service` -> file.
4. Writes: face -> page -> background write-back through the same mailbox; idle sync 1 s; eject drains DISK STATUS b0 first; `media_flush` drains too.
5. Swap disks (multi-disk games): insert another `.dsk` into A without reset (each mount toggles the disk-change latch, `msx_secbuf.sv:134-140`).
6. "Create blank disk" (empty row task, D7): name + folder -> a 720 KB MSX-DOS-formatted image.
7. Restored mounts (Persist, REST) bypass our op: the poll follows `media_source("DSK0/1")` and rewrites the ro bit on every change.

## 3. Work packages

Interfaces in 3.1 are frozen by this plan: a coder changes one only with the Architect. Each coder works in a worktree from `m1`, writes only the paths
of its package, commits its header first, and runs host tests one at a time under `nice -n 20`:

```
SDK=.sdk/trx64-sdk-0.7.0; A=cores/msx/app; T=$SCRATCH/t
python3 -I $SDK/tools/descrec.py drivers $A/gateware.toml $T/drv --maps $SDK/maps
nice -n 20 c++ -std=gnu++11 -Wall -I$SDK/include -I$T/drv -I$A/lib $A/tests/test_X.cc $A/lib/*.cc -o $T/test_X && $T/test_X
```
-std=gnu++11 is the standard the SDK builds the app with (mk/app.mk:28), so the host tests catch what the target rejects (a default member initializer makes a struct a non-aggregate); test_pack and test_vendor use std::filesystem and stay on gnu++17.
Every test links every `lib/*.cc` (`ci/lint.sh:147-152`): new files must compile on the host, no heap (`heap_peak = 0`), symbols in the file's namespace.
Never run `test_machine.cc` by day (Verilator).

| WP | Package | Files (only these) | Needs | Model |
|---|---|---|---|---|
| M1 | Loader: override, guess, stepped load, save hook | `lib/msxload.{h,cc}`, `tests/test_msxload.cc`, `sim/loader/tb_loader.cpp` (new Request fields at their defaults only) | - | Sonnet |
| M2 | Save images (`msxnv`, R2 app half) | `lib/msxnv.{h,cc}`, `tests/test_msxnv.cc` | D4, D5 | Sonnet |
| M3 | Disk helpers + `.DSK` builder | `lib/msxdisk.{h,cc}`, `tests/test_msxdisk.cc`, `tools/mkdsk.py`, `tools/test_mkdsk.py` | D7 | Sonnet |
| M4 | Media model in `msxapp` | `lib/msxapp.{h,cc}`, `tests/test_machine_app.cc` | M1, M2 headers; D1, D2, D3 | Sonnet |
| M5 | SDK glue, menu | `lib/msx.cc`, `desc.toml`, `sdk.toml`, `menu.toml`, `tests/test_msx.cc` | M3, M4 headers; D4, D6, D8 | Sonnet |
| N | Night benches before the board | runs `sim/nv/nv.sh`, `sim/fdc/run.sh`, `sim/fdc/tc`, `sim/loader/loader.sh`, `sim/machine` S7 (a `.DSK` from `mkdsk.py`) | M3's `mkdsk.py` | integrator / bench coder, night |
| G | `cores/msx2` regenerated (`make_variant.py msx2 --write`, `--check`) | `cores/msx2/**` | M1-M5 merged | integrator |
| D | Docs in step | `docs/specs/msx.md` progress (integrator), `msx-architecture.md` 4.2/4.5/9.2, `docs/handover/m1-r4a.md` 4, `m1-app.md` | each WP | Doku (Sonnet) |
| B | Board session | section 3.3 | all, a pushed build | Alex |

M1, M2, M3 run in parallel; M4 starts when the M1 and M2 headers are committed; M5 when M3 and M4 headers are. No file is in two packages.

### 3.1 Interfaces

**M1 `msxload.h`** (additions; defaults keep memory_upload's behaviour, so `sim/loader` stays comparable):
```cpp
enum { CFG_AUTO = 0xFF };
enum How { HOW_NONE, HOW_DB, HOW_HEADER, HOW_GUESS, HOW_CHOSEN };
struct Request { ...; uint8_t cart_cfg[2];   // firmware-pack configuration id used instead of the CRC search; CFG_AUTO = search
                      bool guess; };         // no DB hit and > 64 KiB: guess (D2); false = ERR_NO_CRC_FOUND as today
struct Result  { ...; uint8_t cart_cfg[2]; uint8_t cart_how[2];
                      uint8_t cart_slots;    // bit c: the machine pack has a BLOCK_CART for slot c
                      bool fdc_cart_dropped; };
struct Bus     { ...; void (*after_reset)(void *ctx); };   // may be null: called once after STATUS b3 has fallen, before INVAL (9.5 reset contract)
struct RomCfg  { uint8_t id; const char *name; };
const RomCfg *rom_cfgs(uint32_t *n);         // the ROM mapper configurations of cart_device.json (ids >= 20, without the out ones)
enum { LOAD_MORE = 0x4D4F5245 };
int load_begin(Loader *l, const Bus &bus, const Request &rq, const Sources &src, Result *out);   // CTRL b0|b2, firmware tables
int load_step(Loader *l, uint32_t max_bytes, uint8_t *pct);   // LOAD_MORE, ERR_NONE (walk done) or an error
int load_end(Loader *l, const Bus &bus, Result *out, uint32_t timeout_ms = 2000);   // tables, b3 in/out, after_reset, INVAL
// load() = begin + steps to the end + end; same result as today
```
Guess: write it from the published idea (count `LD (nnnn),A` to each mapper's bank registers: Konami, Konami SCC, ASCII8, ASCII16) in our own code;
no openMSX source is copied.

**M2 `msxnv.h`** (no include of msxload.h; msxapp converts):
```cpp
namespace msxnv {
struct Regs  { void *ctx; void (*wr)(void *, unsigned off, uint8_t v); uint8_t (*rd)(void *, unsigned off);   // NV block, off = offset - 0x140
               uint8_t (*status0)(void *);                                                                     // page-0 STATUS (b7 queue empty)
               void (*mem_rd)(void *, uint32_t sysaddr, uint8_t *p, uint32_t n); void (*mem_wr)(void *, uint32_t sysaddr, const uint8_t *p, uint32_t n);
               uint32_t (*now_ms)(void *); };
struct Files { void *ctx; void *(*open)(void *, const char *path, bool rw); bool (*read)(void *, void *h, uint64_t off, void *p, uint32_t n);
               bool (*write)(void *, void *h, uint64_t off, const void *p, uint32_t n); uint64_t (*size)(void *, void *h);
               bool (*sync)(void *, void *h); void (*close)(void *, void *h); bool (*create)(void *, const char *path);
               bool (*remove)(void *, const char *path); bool (*rename)(void *, const char *from, const char *to); };
struct Flash { bool en; uint32_t addr, lo, size; };
struct Cfg   { bool rtc, matsu, s1985; uint32_t sram_addr[3], sram_bytes[3]; Flash fa[4]; bool present(int o) const; };   // owner 0 = lookup_SRAM[3], 1 = [1], 2 = [2]
int  load(const Regs &, const Files &, const Cfg &, const char *const path[3], char *msg, int msglen);   // under the reset hold after b3 fell; writes FLASH, FLMAP, clears DIRTY
int  save(const Regs &, const Files &, const Cfg &, const char *const path[3], unsigned which, char *msg, int msglen);   // which: bit o; NAME.tmp then NAME
unsigned dirty(const Regs &);                // NV STATUS b4..b6
void name_machine(const char *machine_id, char *out, int cap);   // D5
void name_rom(const char *rom_path, char *out, int cap);
void name_fw(int cart_typ, int slot, bool both_same, char *out, int cap);
}
```
Images byte-equal to `nvram.sv`'s as `sim/nv/nv_app.cc` writes them (header sector, SRAM, RTC 1, Matsushita 4, S1985 1; flash header + marked blocks),
streamed a sector at a time (a flash image can be 8 MiB + 1 sector).

**M3 `msxdisk.h`**:
```cpp
namespace msxdisk {
enum Geo { GEO_NONE, GEO_720, GEO_640, GEO_360, GEO_320 };
int  geometry(uint64_t bytes);                                   // msx_secbuf.sv:114-122 in bytes
void refuse_text(uint64_t bytes, char *out, int cap);
uint32_t blank_bytes(int geo);
bool blank_sector(int geo, uint32_t lba, uint8_t out[512]);      // MSX-DOS 1 FAT12, our own boot sector (no disk-ROM code)
struct Regs { void *ctx; void (*wr)(void *, unsigned off, uint8_t v); uint8_t (*rd)(void *, unsigned off); };   // DISK block, off = offset - 0x100
void set_ro(const Regs &, int unit, bool ro);
bool dirty(const Regs &);                                        // STATUS b0
bool drain(const Regs &, bool (*poll)(void *), void *pctx, uint32_t (*now_ms)(void *), uint32_t limit_ms);   // poll until b0 = 0
}
```

**M4 `msxapp.h`** (additions):
```cpp
struct Slot { uint8_t typ; char path[MAX_PATH]; uint8_t cfg; uint8_t how; };   // typ: cart_typ_t (CART_TYP_ROM = file), cfg: CFG_AUTO or chosen
// in App: Slot slot[2]; msxnv::Cfg nv; fingerprint of the last good load; bool force;  Env gains `const msxnv::Files *fs; const msxnv::Regs *nv;`
bool set_slot_type(App *, int s, uint8_t typ);
bool set_cart(App *, int s, const char *path, char *msg, int msglen);   // "" = empty; cfg back to CFG_AUTO; > 8 MiB refused
bool set_mapper(App *, int s, uint8_t cfg);
int  slot_spec(const App *, int s, char *buf, int n);  int slot_parse(App *, int s, const char *spec, char *msg, int msglen);
const char *mapper_rows(App *, int s);
bool needs_load(App *, uint32_t index);                 // D3: false when machine and slots equal the last good load and !force
void force_reload(App *);
int  load_begin(App *, uint32_t index, const msxload::Bus &, const msxload::Mem &, char *msg, int msglen);
int  load_step(App *, uint8_t *pct, char *msg, int msglen);   // msxload::LOAD_MORE while more
int  load_end(App *, char *msg, int msglen);
int  nv_save(App *, unsigned which, char *msg, int msglen);   // which = msxnv::dirty() for autosave / media_flush, 7 for the task
bool nv_pending(App *);
```

**M5** binds them: `msx.cc` owns the SDK calls; nothing below `msx.cc` sees `LibApi`.

### 3.2 Package contents, tests, done

**M1 Loader.** `Request.cart_cfg` replaces the DB search in `search_crc` (the id goes to `ST_READ_CONF` as a DB hit does); `guess`; `Result` fields;
`rom_cfgs`; the walk as a file-static so `load_step` resumes it (progress = bytes written / expected: pack sizes + cartridge sizes); `after_reset`.
Tests: override per slot gives that configuration's mapper in `t.lay`; guess on generated Konami / Konami SCC / ASCII8 / ASCII16 ROMs, a plain ROM,
and `guess = false` still `ERR_NO_CRC_FOUND`; stepped equals one-shot (tables, memory image, result) for all 252 machines, empty and with cartridges;
`after_reset` once, after b3 falls, before INVAL (fake bus records the order); `rom_cfgs` against `app/data/.../cart_device.json`; `cart_slots` of a
one-slot machine. Done: `test_msxload`, `test_machine_app`, `test_msx` green; defaults change no result (the existing tests are the proof).

**M2 Saves.** Port `sim/nv/nv_app.cc` to static buffers and streaming `Files`; safe write (NAME.tmp, remove NAME, rename); names (D5); a window that
does not answer is an error text, never a hang. Tests: `nv_app.cc` is the oracle (the test `#include`s `../../sim/nv/nv_app.cc` over the same fake RAM
model): byte-equal files for a 2 KiB and an 8 KiB SRAM cartridge, a machine with SRAM + RTC + Matsushita + S1985, a flash cartridge with marks; a load
restores the same RAM; only DIRTY owners written; a short or damaged file loads as far as the oracle does; no file -> nothing loaded and nothing
created; a write failing midway leaves NAME as it was. Done: test green; `grep -n 'new \|malloc\|std::' lib/msxnv.cc` empty.

**M3 Disk.** Geometry and refusal; blank images sector by sector (BPB, media F9/F8, FATs, root dir); DISK helpers. `mkdsk.py blank --size 720|360 OUT`,
`mkdsk.py add IMAGE FILE...` (8.3 names, FAT12 chains; for S7 and for users). Tests: CRC32 of the blank 720 and 360 KB images equal in
`test_msxdisk.cc` and `test_mkdsk.py` (one constant each side); `add` read back by a small FAT12 reader in `test_mkdsk.py`; `drain` with a fake
status that clears after n polls, and one that never clears (limit). Done: both tests green; images listed by Disk BASIC `FILES` on the board (B).

**M4 msxapp.** Request from the slots (ROM file -> `CART_TYP_ROM` + `Sources.rom[c]`; type without file -> empty); D1 against the firmware writer's
missing list (`a->fmiss`, name + SHA1); messages: unknown mapper with the hint, `ERR_DEVICE_MISSING` FM-PAC beside MSX-MUSIC, slot B on a
one-slot machine (`cart_slots`), FDC cartridge dropped; `after_reset` -> `msxnv::load` with D5 paths and `Cfg` from the Result (devices
`DEV_RTC` 10, `DEV_MATSUSHITA` 24, `DEV_S1985` 26 of `msx_package.sv:28`); D3 fingerprint; stepped load; spec words. Tests: all 252 machines
still load; a generated ROM with its CRC in a test DB, override, guess, missing firmware ROM refused naming the file, > 8 MiB refused, spec round
trip, D3 (same -> no load; machine / cartridge / type / mapper change -> load; force), NV paths and order, stepped equals one-shot.

**M5 Glue.** CoreHooks through `freeze_start` (`cold_start` = force reload; `release` = warm release or load; `media_flush` = drain disk + save
DIRTY owners; `media_pending` = NV dirty OR DISK b0; `slot_*` for "Cartridge 1/2", store only under `CTX_MEDIA_RESTORING`; `freeze_start` sets a
flag). Library poll `msx.poll` (5 ms, `when_frozen`): `ops->call("media.poll")` while it answers more (bounded), the ro follower, the autosave flag.
Ops: `msx.cart_insert(path, slot)` (job), `msx.cart_eject`, `msx.cart_mapper` (ask_list), `msx.slot_type_1/2`, `msx.disk_mount(path, unit, reset)`,
`msx.disk_eject`, `msx.disk_wp_a/b`, `msx.disk_create` (ask + pick_dir), `msx.nv_save`, `msx.nv_autosave`; states `msx.cart1/2`, `msx.disk_a/b`.
`desc.toml`: `[mount] names = ["Cartridge 1", "Cartridge 2"]`; `[sector_media]` prefix "DSK", nunits 2, mount_reg 0x100, mount_step 8, feat_reg
0x110, feat_sectors 1, mbox_status 0x114, mbox_lba 0x118, mbox_done 0x11C, stage_off 0x00B10000, idle_sync_ms 1000, done_tag_mask 0xF0 (checked
against `msx_secbuf.sv:22-35`); four `[[media]]`; `[[filetype]]` `.rom .mx1 .mx2 .dsk`; settings Slot 1/2, Write protect A/B, Autosave battery RAM;
tasks; `caps` and its comment. `env_read` keeps three handles (pack ROM, slot A, slot B). `sdk.toml`: `msxnv.cc`, `msxdisk.cc`. Fix the stale
comments of section 7 in these files. Tests (`test_msx`): hooks size, warm/cold release, ops on the fake LibApi, `media_flush` drain, ro follower.
Done: `descrec.py compile`, `app_build.py build --dry-run`, `make_variant.py msx2 --check` (after G) green; CI's `ue2emu core_round` green.

### 3.3 Board session (B), per core

C-BIOS + an own machine; per item a note in `msx.md`: a 32 KB and a MegaROM (Konami SCC) by DB; a ROM not in the DB (guess / choose); ASCII8-SRAM game
saved, Reset, restart of the core, still there; FM-PAC SRAM (BASIC CALL FMPAC save); missing `FM_PAC_EN.ROM` refused; a flash ROM written and kept;
`.dsk` boot on a drive machine (`msx`: e.g. HB-F700P is `msx2`; `msx`: Philips VG8020 + Slot 1 FDC) and on a TC8566AF machine (`msx2`); a file saved
from MSX-DOS, ejected, read back on the Mac (`mkdsk.py` reader); read-only file -> "Write protect error"; setting WP On -> same; disk swap; blank disk
formatted by us listed by `FILES`; Persist medium mounts; Return to host right after a disk write: file intact; USB keyboard types.

## 4. Gateware

None in this plan: every register and path the app needs exists (1.1). Conditional: what WP-N or the board finds in `msx_secbuf`, `msx_wdface`,
`msx_tcface`, `msx_devram`, `msx_mem` ch2 goes to their owners and into **one** builder run with every fix (skill 1a). Note: the next push of `m1`
builds both bitstreams anyway (keys `42e46768edda0011` / `ced5c3d6e7445113` have no entry since turn 6).

**SDK 0.7.0 on the board's host:** runs, no host update. A large core carries its own base in its app; the host only reads the container and
IPROGs. 0.6.6 -> 0.7.0: same container (`cor_pack.py` MAGIC `TRXCOR01`, `LARGE_FORMAT = 2`, `RECORDS_FORMAT = 1`, `LIBS_VERSION = 2`, same manifest
keys; the diff only drops dead partial-core code), same hand-over page (`handover.h`: version 1, later fields appended and optional), and the blocks
the app's base drivers name (`cart_regs`, `icap_*`, `audio_master`) are equal in both `host.toml` (only `partition` is gone). Nothing to ask Alex;
the first 0.7.0 `.cor` on the board confirms it.

## 5. Decisions for Alex (ranked; ask one at a time)

**Decided 2026-12-21: Alex answered "Ja" to each of 1-9, one at a time; every recommendation below is the decision.** (D1-D9 in section 3.)

**Order decided 2026-12-21 (Alex: "Ne leg einfach los. Bauen alles. Dann vivado. Dann Test. Keine benches vorher."):** M1-M5 at once, then G, D,
the push and one builder run of both cores, then the board session B. WP-N (the night benches) is no gate before the board: it runs afterwards.

1. Firmware cartridge with its ROM missing (FM-PAC, GM2, FDC): refuse that slot type, naming the file and SHA1 — rec: today the slot silently maps the BIOS (msx.md 5 item 6).
2. ROM not in `vampier.db` and > 64 KiB: guess the mapper and say so, plus "Choose mapper" per cartridge — rec: translations, hacks and homebrew carry CRCs the DB lacks.
3. Reset = MSX reset without reload (RAM, SRAM, RTC stay, as MiSTer's); reload only on a changed machine/cartridge/type/mapper or "Restart core" — rec: instant Reset; today every Reset reloads.
4. Battery saves: own setting "Autosave battery RAM" (default On, upstream's), saved at menu open when changed and at Reset/eject/Return to host/power-off, plus a task — rec: the base's "Save Changed Cartridge" holds one medium per core, MSX has three.
5. Save names: `saves/<ROM name>.sav`, `saves/<Vendor>_<Model>.nv`, `saves/FM-PAC.sav` / `GM2.sav` (`-B` when both slots), per core folder — rec: readable, MiSTer-like.
6. Disk write protect: automatic for read-only files plus a per-drive setting, default Off — rec.
7. "Create blank disk" in the app (720 KB, MSX-DOS format) — rec: the base's `disk.create` has no MSX format.
8. Cartridge file endings `.rom .mx1 .mx2` — rec.
9. Not in this plan, confirm as separate packages: tape `.cas` (WP13), MSX2 clock time (WP17), SHA1 scan of machine ROMs (WP9b), joystick/mouse (WP16), firmware switch, border, audio page (WP18).

## 6. Risks

1. Unproven gateware (1.1): the board would be the first run of the faces, the sector buffer and the device-RAM window. WP-N first.
2. Base order: `media_writeback` syncs the disk files (`sec_sync_all`) before the core's `media_flush` (`engines.cc:51-57`); a sector still queued in
   `msx_secbuf` at Return to host / power-off is written after the sync. Mitigated by the `when_frozen` poll draining at menu open and `media_flush`
   draining; the rest needs MultiCore to call `media_flush` first (outward: Alex's).
3. Load time: a persisted big cartridge loads inside the start's release hook in one call (no progress); the base's SD read rate on this core is
   unmeasured (4.2 cites ~240 KB/s from another fork). Insertions are jobs with progress; measure at B.
4. `vampier.db` coverage of Alex's 967 ROMs is unknown; the guess is a heuristic.
5. Flash saves up to 8 MiB: long SD writes at menu open; only DIRTY owners and only marked blocks are written.
6. Coder order: M4/M5 depend on frozen headers; a header change mid-way stalls two packages.
7. MultiCore main merged an SDK 0.7.1 sync (#473); re-pinning is the integrator's call, this plan needs nothing past 0.7.0.

## 7. Where docs and comments are wrong

- `msx.cc:6` "four operations and three states": three ops, four states (`msx.cc:311-312`).
- `desc.toml:22` `caps = []` "no drive, no cartridge, no medium": wrong once M5 lands.
- `msx-architecture.md` 4.2, last line: "a menu override sets the cartridge type through the status bits": under B the bits [17:20]/[29:32] reach
  nothing (R1 drops `cart_conf`, 9.5); the slot type is `msxload::Request.cart_typ` (`msxapp.cc:324`).
- `msx-architecture.md` 9.2 WP-R4a "weighs `[sector_media]` before coding": decided, `msx_secbuf.sv:22-24` is that link.
- `msx-architecture.md` 4.5 file names (`<ROM file stem>-<CRC32>.sav`): a pre-B proposal (D5).
- `m1-r4a.md` 4 "`media_slot: sectors`": the record keys are `[sector_media]` + `[[media]]` with `eject_op` (SDK `descrec.py:50,990-1001`).
- "Mapper by CRC/SHA1": `vampier.db` has CRC32 and a configuration id only (`msxload.cc:387-393`).
