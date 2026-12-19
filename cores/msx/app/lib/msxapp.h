// SPDX-License-Identifier: GPL-3.0-or-later
// What the app does with a machine (docs/specs/msx-architecture.md 4.2 under B, 4.4, 9.4, 9.5): which machine, the list of all of them for F5, the ROM lookup by name, and the load
// through msxload from the pack writer (msxpack). Plain C++: no heap, no exceptions, no library of the SDK; the caller supplies the file system, the register bus and system memory
// (Env, msxload::Bus, msxload::Mem), so a host test runs every path (app/tests/test_machine_app.cc). lib/msx.cc binds the services of the base to them.
//
// The files, by name:
//   <home>/roms/<openMSX file name>      a ROM of the machine; then <other>/roms/<name> (the other MSX core's folder beside this one, 4.4: one ROM set serves both cores)
//   <home>/vampier.db                    the mapper database (record 8 installs it; the cartridges need it, a machine does not)
//   <home>/machine.sel                   the machine chosen, as its id ("Vendor/Name"): one line
// Not here (later packages, see docs/handover/m1-app.md): the SHA1 index and "SHA1 differs" (WP9b: Io::find gets the SHA1 already), cartridges (WP11), disks (R4a/R4b), device
// RAM saves (R2), cassette (WP13).
#pragma once
#include <stdint.h>
#include "msxload.h"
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
};

enum { MAX_PATH = 200, MAX_TOKENS = 64, MAX_MISSING = 8, ROWS_BYTES = 28 * 1024, STATUS_BYTES = 240 };
// system memory in the app's DDR2 window (3.2): the machine's address 0 is DDR2 0x02000000, the window starts at 0x01000000; R1's limit is the hole below the hand-over page
enum { SYS_BASE = 0x01000000, SYS_LIMIT = 0x03EFF000 - 0x02000000 };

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
