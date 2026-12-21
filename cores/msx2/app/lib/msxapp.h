// SPDX-License-Identifier: GPL-3.0-or-later
// What the app does with a machine (docs/specs/msx-architecture.md 4.2 under B, 4.4, 9.4, 9.5): which machine, the list of all of them for F5, the ROM lookup by name, and the load
// through msxload from the pack writer (msxpack). Plain C++: no heap, no exceptions, no library of the SDK; the caller supplies the file system, the register bus and system memory
// (Env, msxload::Bus, msxload::Mem), so a host test runs every path (app/tests/test_machine_app.cc). lib/msx.cc binds the services of the base to them.
//
// The files, by name:
//   <home>/roms/<openMSX file name>      a ROM of the machine; then <other>/roms/<name> (the other MSX core's folder beside this one, 4.4: one ROM set serves both cores)
//   <home>/vampier.db                    the mapper database (record 8 installs it; the cartridges need it, a machine does not)
//   <home>/machine.sel                   the machine chosen, as its id ("Vendor/Name"): one line
// Also here (docs/handover/media-plan.md 3.1, 3.2 M4): the two cartridge slots (a ROM file or a firmware cartridge, the mapper chosen or guessed), what the load asks of msxload for
// them, the save images (msxnv) loaded under the reset hold and written back, and the decision whether a reset needs a load at all.
// The disks are msxdisk's and msx.cc's (the images, the DISK block, the base's sector server); this file only says which drives the loaded machine has (drives, drive_missing).
// Not here (later packages, see docs/handover/m1-app.md): the SHA1 index and "SHA1 differs" (WP9b: Io::find gets the SHA1 already), cassette (WP13).
#pragma once
#include <stdint.h>
#include "msxload.h"
#include "msxnv.h"
#include "msxpack.h"

namespace msxapp {

struct Env {
    void *ctx;
    bool (*stat)(void *ctx, const char *path, uint64_t *size);                                   // a file: its size; false for none, or a folder
    uint32_t (*read)(void *ctx, const char *path, uint64_t off, uint8_t *dst, uint32_t len);     // the bytes read; fewer only at the end, 0 for an error
    bool (*save)(void *ctx, const char *path, const uint8_t *p, uint32_t n);
    const char *home;                       // the core's folder ("<dir>/msx"), "" when the core was not started from a .cor
    const char *other;                      // the other MSX core's folder, "" when there is none
    int bitstream;                          // msxload::BS_MSX1 or BS_MSX2: what the VARIANT register says
    const msxnv::Files *fs = nullptr;               // the save images' files; null = no saves (a host test without them)
    const msxnv::Regs *nv = nullptr;               // the NV block and system memory for msxnv; null = no saves
};

enum { MAX_PATH = 200, MAX_TOKENS = 64, MAX_MISSING = 8, ROWS_BYTES = 28 * 1024, STATUS_BYTES = 240 };
// system memory in the app's DDR2 window (3.2): the machine's address 0 is DDR2 0x02000000, the window starts at 0x01000000; R1's limit is the hole below the hand-over page
enum { SYS_BASE = 0x01000000, SYS_LIMIT = 0x03EFF000 - 0x02000000 };

// A cartridge slot (A = 0, B = 1). typ is a cart_typ_t: CART_TYP_ROM = the file in path, CART_TYP_EMPTY, or a firmware cartridge. The path is kept while another type is chosen. cfg is
// msxload::CFG_AUTO or the mapper chosen (msxload::rom_cfgs ids); how is msxload::How of the last load (HOW_NONE before one).
struct Slot {
    uint8_t typ;
    char path[MAX_PATH];
    uint8_t cfg;
    uint8_t how;
};
enum { MAX_ROM_BYTES = 8 * 1024 * 1024, MAPPER_ROWS_BYTES = 2048 };

struct App;
struct PackCtx {
    App *app;
    int kind;                               // 0 machine pack, 1 firmware pack
    uint32_t arg;                           // the machine's index, or the firmware region
};

struct App {
    Env env;
    msxload::Loader loader;
    msxload::Result result;
    msxpack::Writer mw, fw;
    PackCtx mctx, fctx;
    msxpack::Missing miss[MAX_MISSING], fmiss[msxpack::MAX_FW_ROMS];
    uint32_t nmiss, nfmiss;
    char tok[MAX_TOKENS][MAX_PATH];         // the files the writers were offered: a token is a position here
    uint32_t ntok;
    bool tok_full;
    char rows[ROWS_BYTES];
    uint32_t rows_for;                      // the machine the rows were made for (0xFFFFFFFF: not made)
    char status[STATUS_BYTES];              // the last load's answer: "" before the first, "Loaded ..." or the reason it failed
    bool warn;                              // the status carries a sentence the person has to see (a cartridge not used, the saves, a disk without its drive): msx.cc gives it as a notice

    // the cartridges
    Slot slot[2];
    char maprows[MAPPER_ROWS_BYTES];
    // the saves of the last good load: what msxnv was told then, and the paths (owner 0 machine, 1 slot A, 2 slot B; "" = none)
    msxnv::Cfg nv;
    char nvpath[3][MAX_PATH];
    bool nv_valid;
    unsigned nv_failed;                     // owners (bit o) whose save failed: msxnv cleared their DIRTY bit, so the app remembers them and retries
    unsigned nv_keep;                       // owners whose file is there and did not load (msxnv::load's `unloaded`): written only by the task (nv_save, user), never over by the RAM
    char nvlost[160];                       // what the save before the reload said when it failed ("" = fine): load_end keeps it in the status
    // D3: what the last good load was made of
    struct Fingerprint {
        bool valid;
        uint32_t index;
        uint8_t typ[2], cfg[2];
        char path[2][MAX_PATH];
    } fp, pending;
    bool force;
    // the stepped load (load_begin .. load_end)
    struct SlotCtx { App *app; int slot; } sctx[2];
    msxload::Bus ubus, wbus;                // the caller's bus; the one msxload gets (the app's after_reset in it)
    msxload::Sources lsrc;
    msxload::Request lrq;
    bool loading;
    uint32_t load_index;
    char nvmsg[160];                        // what the saves said at after_reset ("" = fine)
};

void init(App *a, const Env &env);

// ---- which machine
// The machine of the first picture: the first one of this bitstream that needs no file of the user (C-BIOS MSX1 or MSX2 of the table's order).
uint32_t default_index(const App *a);
// The machine chosen (machine.sel), else default_index; a stale id, or a machine of the other bitstream, gives the default.
uint32_t selected(App *a);
// Choose a machine: false (with the reason in msg) for an index that is none, or a machine of the other bitstream (9.4: "<machine> runs in the core MSX2. ..."); nothing is stored then.
bool select(App *a, uint32_t index, char *msg, int msglen);
// The label of a machine, "Vendor Name", cut to cap - 1
void label(uint32_t index, char *out, int cap);
const char *core_name(int bitstream);       // "MSX" / "MSX2": the name of the core id that runs the bitstream

// ---- F5: the rows of the list node (api.md 6.19.2): value TAB label TAB right TAB tone TAB lines; one row for every machine of the table, the current one marked
const char *list_rows(App *a, uint32_t current);

// ---- load
// The packs of machine `index` opened over the ROM files (the first half of load): *src is what msxload reads, with `mem` as its system memory. 0, or the reason in msg (the missing ROM with its
// file name and SHA1, a ROM file too short, more ROM files than the app holds, the other core's machine). Nothing of the machine is touched.
int prepare(App *a, uint32_t index, const msxload::Mem &mem, msxload::Sources *src, char *msg, int msglen);
// The load sequence of 4.2 under B for machine `index`: the packs from the writer (ROMs by name), the load of msxload, errors as text. 0: loaded, CTRL b0 is still set (the release
// is the caller's). Not 0: nothing of the machine runs; the reason is in msg (and a.status); CTRL b2 is clear again and b0 stays set. A machine of the other bitstream is refused before
// the machine is touched.
int load(App *a, uint32_t index, const msxload::Bus &bus, const msxload::Mem &mem, char *msg, int msglen);

}  // namespace msxapp

namespace msxapp {

// ---- the cartridge slots (3.1). s is 0 (slot A, "Slot 1" / "Cartridge 1") or 1 (slot B). Nothing here loads: the next load takes them.
// The firmware types a slot offers (4.2, decision 1 of 2026-12-18): A: file, FDC, SCC, SCC+, FM-PAC, MegaSCC+ 1MB, GameMaster2, empty; B: file, SCC, SCC+, FM-PAC, MegaSCC+ 2MB, MegaRAM ASCII-8K
// 1MB, MegaRAM ASCII-16K 2MB, empty. A type the slot does not offer: false. The type the slot has already changes nothing (the mapper chosen, the last load's how stay); another type keeps
// the path and its mapper (they come back with "Cartridge file") and clears how.
bool set_slot_type(App *a, int s, uint8_t typ);
// A ROM file in the slot (typ becomes CART_TYP_ROM, cfg CFG_AUTO); "" = the slot is emptied (CART_TYP_EMPTY). Refused, with the reason in msg: no such file, an empty file, more than MAX_ROM_BYTES.
bool set_cart(App *a, int s, const char *path, char *msg, int msglen);
// The mapper of the file in the slot: CFG_AUTO or an id of msxload::rom_cfgs. false for another id, or a slot with no ROM file.
bool set_mapper(App *a, int s, uint8_t cfg);
// The row of the slot for the menu: "game.rom (KonamiSCC, database)", "FM-PAC", "empty"; cut to n - 1; returns the length.
int slot_label(const App *a, int s, char *buf, int n);
// The spec the base stores for a mounted cartridge: "<mapper name> <path>" when the mapper was chosen, else "<path>"; "" (0) for a slot without a ROM file, -1 when it does not fit in n - 1
// bytes (core_hooks.h slot_spec). slot_parse reads it back (store only: it stats the file for the size limit like set_cart) and returns 0, or -1 with the reason in msg.
int slot_spec(const App *a, int s, char *buf, int n);
int slot_parse(App *a, int s, const char *spec, char *msg, int msglen);
// ask_list rows "id TAB name LF" of the mappers of the file in slot s, "Auto" first (id 255); the current one is not marked here.
const char *mapper_rows(App *a, int s);

// ---- D3: Reset is the machine's own unless one of these changed
// false when machine `index` and the slots equal the last good load (and force_reload was not called): a reset needs no load.
bool needs_load(App *a, uint32_t index);
void force_reload(App *a);                  // "Restart core"; also what a failed load leaves behind

// ---- the load in steps (the walk of msxload::load_step, the saves after the reset under load_end)
// The same sequence as load(), for machine `index` and the slots. begin: prepare, the request from the slots (a missing firmware ROM is refused naming file and SHA1, D1), msxload::load_begin.
// 0 on success; the bus and the memory must stay valid until load_end. step: msxload::LOAD_MORE while there is more, 0 when the walk is done, else an error (text in msg, CTRL b2 cleared). end:
// tables, handshake, the saves (msxnv::load from after_reset), INVAL; 0 = loaded (CTRL b0 still set, the release is the caller's); the saves' trouble (a file that did not load: kept from being
// written over, nv_keep), the save before the reload that failed, and a cartridge that is not used go into the status text (and set warn) but do not fail the load. After an error the next
// needs_load answers true.
int load_begin(App *a, uint32_t index, const msxload::Bus &bus, const msxload::Mem &mem, char *msg, int msglen);
int load_step(App *a, uint8_t *pct, char *msg, int msglen);
int load_end(App *a, char *msg, int msglen);

// ---- the saves of the last good load
// Writes the owners of `which` (bit 0 machine, 1 slot A, 2 slot B) that are present; 0 also when there is nothing to do (no load yet, no file system). which = msxnv::dirty() for the autosave and
// media_flush, 7 for the task. Owners whose save failed earlier are retried with it. An owner of nv_keep (its file did not load) is left out unless `user` (the task "Save battery RAM now"):
// what the machine holds then did not come from that file. -1 with a text in msg (one owner failing does not stop the others). *written (may be null): the owners whose file was written.
int nv_save(App *a, unsigned which, char *msg, int msglen, bool user = false, unsigned *written = nullptr);
bool nv_pending(App *a);                    // some owner (not in nv_keep) is dirty or a save failed and waits for its retry

// ---- the drives of the last good load
// msx_config.fdd[1:0] of the tables (msxload.h LD_CONFIG byte 1): bit u = the machine has drive u (A = 0, B = 1), from its own controller or from the FDC cartridge in slot A. msx_secbuf.sv
// shows a mounted image to the controller only where that bit is set (fdd_en). -1: no good load since the last load_begin, nothing is known.
int drives(const App *a);
// A disk in drive `unit` that the loaded machine does not have is mounted but never read. true with the sentence for the person in out ("The machine has no disk drive: set Slot 1 to FDC, or choose
// a machine with one" / "The machine has only drive A"); false when the drive is there or nothing is known (out is then "").
bool drive_missing(const App *a, int unit, char *out, int cap);
// "; <text>" appended to the status of the last load (msx.status), cut at STATUS_BYTES; sets warn
void status_note(App *a, const char *text);

}  // namespace msxapp
