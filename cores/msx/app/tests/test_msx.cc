// SPDX-License-Identifier: GPL-3.0-or-later
// Made from the example core's file (cores/example/app/tests/test_example.cc). Owned by this core, yours to change; it is not part of the host contract.
//
// The host test of the MSX core's library (lib/msx.cc), built with the host's C++ compiler against the pinned SDK's include/ and the driver
// table of app/gateware.toml (the SDK's tools/descrec.py drivers). `ci/lint.sh core:<id>` builds and runs every app/tests/test_*.cc of a core where a
// host C++ compiler is installed; run it from the repository root (the C-BIOS ROMs are read from cores/msx/app/data). A fake LibApi stands in for the base:
// the core's register window as an array, the board's System Mode, the settings, the file system (in memory), the operations of the base (media.poll,
// sectors.mount / eject, machine.cold_reset) as recorders.
//   L1  the library registers: its operations and states, the poll (msx.poll, 5 ms, when_frozen), the export corehooks at major 1 reaching freeze_start
//   L2  init sets CTRL b0 (the hold) and release clears it, the other bits of CTRL stay; no file service: the machine is not released and says why
//   L3  msx.set_system: the System Mode goes to the board, VMODE b0 follows, the app never writes C64_VIDEOFORMAT
//   L4  start applies the stored "Video system" through the settings
//   L5  a base of another major is refused
//   L6  release: the first loads the machine (C-BIOS), a second one is a warm reset (no load), cold_start makes the next one load again
//   L7  the poll runs the base's media.poll (the disk mailbox, the USB keys) and asks again while there was work, bounded
//   L8  the disks: msx.disk_mount refuses a size no drive takes, sets the read-only bit before the base mounts, "and reset" resets after; eject drains first; the follower gives a disk the
//       base mounted by itself its read-only bit; the setting "Write protect" sets it on a writable file; msx.disk_create writes a 720 / 360 KB blank image and mounts it; a machine with no
//       drive takes the disk and says so (the answer, a notice after "and reset", the status of a load that leaves a disk without its drive)
//   L9  media_flush waits for the disk queue (and says so when it does not drain), media_pending sees it
//   L10 the cartridges: msx.cart_insert as a job (steps, progress, loaded, slot spec), the mount slots store a spec, eject empties and resets; freeze_start + autosave leave the poll running
//   The fake machine.cold_reset is the base's boot_cold_reset (boot.cc): the hook media_flush (flush_first), init, every reset-time setting ("Slot 1" / "Slot 2", changed or not:
//   regset_apply(all = false)), release. The fake sectors.mount writes DISK +0 = 0, the size, +0 = 1 as the base's sec_mount does (sectors.cc eject_unit, announce).
//   L11 (review B1) a Reset applies "Slot 1" / "Slot 2" again: an unchanged value changes nothing (a chosen mapper loads and stays, a ROM inserted over a firmware type stays),
//       the setting follows an insert and an eject, a new type tells the base that the slot's spec changed
//   L12 (review B3) after a Reset without a load, the machine chosen in F5 is the one loaded (machine.sel is read anew)
//   L13 (review G1) a battery save that fails stops the first action with the reason; a repeat goes on; the save is retried later
//   L14 (review G3) with the menu open the poll runs the base's media.poll (which also feeds the USB keys to the machine) only while the disk has sectors to write or a request
//       waits, and not in the poll right after freeze_start
//   L15 (review nits) "Choose mapper" on a slot without a ROM file, "Save battery RAM now" with nothing to save, a blank disk name with a dot, a mount that fails keeps the
//       old read-only bit, slot_spec of a slot that is half loaded
//   L8 also (review B2): a mount gives the disk controller an odd number of mount events, so a change made while the menu stops msx_clk is seen after it
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include "libapi.h"
#include "libfmt.h"
#include "core_hooks.h"
#include "drvtab.h"
#include "msxkbd.h"
#include "msxload.h"
#include "msxpack.h"

extern "C" int msx_register(const LibApi *api, LibRecord *out);
extern "C" void msx_test_set_kbd(const MsxkbdApi *k);

static int fails;
#define CHECK(c) do { const bool ok_ = (c); printf("%s line %d: %s\n", ok_ ? "ok  " : "FAIL", __LINE__, #c); fails += !ok_; } while (0)

// ---- the base, as far as the library uses it
struct SvcFile { std::string path; };
struct MemFile { std::vector<uint8_t> d; bool ro = false; };
static std::map<std::string, MemFile> files;
static uint8_t regs[0x10000];                // the core's window, offsets from 0x101A0000
static std::vector<uint8_t> ddr(0x03000000);
static int board_sys = -1, video_format_calls = 0;
static uint32_t now_ms_v = 1000;
static int ctrl_polls, inval_writes;
static int disk_busy;                        // polls of media.poll until DISK STATUS b0 falls; -1 never
static std::string notice_text;
static uint8_t nv_dirty;                     // NV STATUS b4..b6: the owners the machine wrote
static int disk_gen[2];                      // msx_secbuf's m_gen: every write of DISK +0 of a unit toggles it (msx_secbuf.sv, dk_we at 3'd0)
static uint32_t off(uint32_t addr) { return addr - DRV_ident_ADDR; }

static uint8_t io_rd(uint32_t r)
{
    if (r == off(DRV_machine_status_ADDR)) {
        ctrl_polls++;
        return 0x80 | ((regs[off(DRV_machine_ctrl_ADDR)] & 4) && ctrl_polls > 2 ? 8 : 0);      // STATUS b7 no write in flight, b3 follows the load hold
    }
    if (r == off(DRV_disk_status_ADDR)) return disk_busy != 0 ? 1 : 0;
    if (r == off(DRV_nv_ADDR) + 1) return (regs[off(DRV_nv_ADDR)] & 1 ? 0x01 : 0x80) | (uint8_t)(nv_dirty << 4);      // the NV window: READY while open, CLOSED after; DIRTY
    return r < sizeof regs ? regs[r] : 0;
}
struct Write { uint32_t reg; uint8_t v; };
static std::vector<Write> writes;
static void io_wr(uint32_t r, uint8_t v)
{
    if (r == off(DRV_machine_ctrl_ADDR)) ctrl_polls = 0;
    if (r == off(DRV_machine_inval_ADDR)) inval_writes++;
    if (r == off(DRV_disk_unit0_present_ADDR)) disk_gen[0] ^= 1;
    if (r == off(DRV_disk_unit1_present_ADDR)) disk_gen[1] ^= 1;
    const uint32_t nv = off(DRV_nv_ADDR);
    if (r == nv + 8 && (v & 1) && regs[nv + 2] == 3 && regs[nv + 4] == 0x20 && regs[nv + 5] == 0) nv_dirty &= (uint8_t)~regs[nv + 6];   // GO: a write of DIRTY clears the bits
    writes.push_back({ r, v });
    if (r < sizeof regs) regs[r] = v;
}
static void io_video_format(uint8_t) { video_format_calls++; }
static void io_ddr_write(uint32_t o, const void *p, uint32_t n) { if ((uint64_t)o + n <= ddr.size()) memcpy(ddr.data() + o, p, n); }
static void io_ddr_read(uint32_t o, void *p, uint32_t n) { if ((uint64_t)o + n <= ddr.size()) memcpy(p, ddr.data() + o, n); else memset(p, 0, n); }
static void board_video_set_system(int sys) { board_sys = sys; }

static uint32_t sys_ms() { return now_ms_v += 1; }
static void sys_sleep(uint32_t) {}

static bool fs_stat(const char *path, uint64_t *size, bool *dir)
{
    auto it = files.find(path);
    if (it == files.end()) return false;
    *size = it->second.d.size();
    *dir = false;
    return true;
}
static SvcFile *fs_open(const char *path, bool rw)
{
    auto it = files.find(path);
    if (it == files.end()) return nullptr;
    (void)rw;
    return new SvcFile{ path };
}
static bool fs_read(SvcFile *f, uint64_t o, void *b, uint32_t n)
{
    const MemFile &m = files[f->path];
    if (o + n > m.d.size()) return false;
    memcpy(b, m.d.data() + o, n);
    return true;
}
static bool fs_write(SvcFile *f, uint64_t o, const void *b, uint32_t n)
{
    MemFile &m = files[f->path];
    if (m.ro) return false;
    if (o + n > m.d.size()) m.d.resize(o + n);
    memcpy(m.d.data() + o, b, n);
    return true;
}
static uint64_t fs_fsize(SvcFile *f) { return files[f->path].d.size(); }
static bool fs_writable(SvcFile *f) { return !files[f->path].ro; }
static bool fs_sync(SvcFile *) { return true; }
static void fs_close(SvcFile *f) { delete f; }
static bool fail_saves;                      // the medium refuses the files of saves/ (G1)
static bool fs_save(const char *path, const void *b, uint32_t n)
{
    if (fail_saves && strstr(path, "/saves/")) return false;
    MemFile &m = files[path];
    m.d.assign((const uint8_t *)b, (const uint8_t *)b + n);
    return true;
}
static bool fs_remove(const char *path) { return files.erase(path) != 0; }
static bool fs_mkdir(const char *) { return true; }
static bool fs_rename(const char *a, const char *b)
{
    auto it = files.find(a);
    if (it == files.end()) return false;
    files[b] = it->second;
    files.erase(a);
    return true;
}

// the operations of the base
static std::vector<std::string> calls;       // "name" or "name:path:unit" in order
static int media_polls, more_budget;         // media.poll answers `more` this many times
static bool mounted[2];
static std::string mount_spec[2];
static uint8_t ro_at_mount[2];
static int cold_resets;
static const CoreHooks *hooks;               // the library's table, once registered
static void apply_reset_settings();
static int ops_call(const char *name, const OpIn *in, int nin, OpResult *r)
{
    std::string c = name;
    memset(r->msg, 0, 8);
    r->more = false;
    if (strcmp(name, "media.poll") == 0) {
        media_polls++;
        if (disk_busy > 0) disk_busy--;
        if (more_budget > 0) { more_budget--; r->more = true; }
        return OPE_OK;
    }
    if (strcmp(name, "sectors.mount") == 0 && nin == 2) {
        const int u = in[1].i;
        if (strstr(in[0].s, "fail")) { snprintf(r->msg, sizeof r->msg, "cannot open the file"); return OPE_FAILED; }
        ro_at_mount[u] = regs[off(DRV_disk_unit0_ro_ADDR) + 8 * u];
        mounted[u] = true;
        mount_spec[u] = in[0].s;
        // the base: eject_unit writes +0 = 0, announce the size and +0 = 1 (sectors.cc)
        const uint32_t m = off(DRV_disk_unit0_present_ADDR) + 8 * (uint32_t)u;
        io_wr(m, 0);
        for (int i = 0; i < 4; i++) io_wr(m + 4 + (uint32_t)i, (uint8_t)((1440u >> (8 * i)) & 0xFF));
        io_wr(m, 1);
        c += std::string(":") + in[0].s + ":" + std::to_string(u);
    } else if (strcmp(name, "sectors.eject") == 0 && nin == 1) {
        mounted[in[0].i] = false;
        mount_spec[in[0].i].clear();
        io_wr(off(DRV_disk_unit0_present_ADDR) + 8 * (uint32_t)in[0].i, 0);
        c += ":" + std::to_string(in[0].i);
    } else if (strcmp(name, "machine.cold_reset") == 0) {
        cold_resets++;
        calls.push_back(c);
        // boot_cold_reset: flush_first (a failing write-back stops the reset), init, the reset-time settings, release (whose answer the base does not take: release_core)
        if (!hooks) return OPE_OK;
        if (hooks->media_flush(r->msg, (int)sizeof r->msg)) return OPE_FAILED;
        hooks->init(r->msg, (int)sizeof r->msg);
        apply_reset_settings();
        hooks->release(r->msg, (int)sizeof r->msg);
        return OPE_OK;
    }
    calls.push_back(c);
    return OPE_OK;
}

// the settings: 7 "Video system" (live), 8 "Slot 1" and 9 "Slot 2" (when = reset)
static int settings_find(const char *key)
{
    return strcmp(key, "Video system") == 0 ? 7 : strcmp(key, "Slot 1") == 0 ? 8 : strcmp(key, "Slot 2") == 0 ? 9 : -1;
}
static int stored_system = 0;
static int stored_slot[2];                   // 0 = "Cartridge file" (desc.toml's default)
static LibRecord rec;
static int settings_value(int ix) { return ix == 7 ? stored_system : ix == 8 || ix == 9 ? stored_slot[ix - 8] : -1; }
static bool settings_set(int ix, int v)      // stores, does not apply (svc_settings.h)
{
    if (ix == 7) stored_system = v;
    else if (ix == 8 || ix == 9) stored_slot[ix - 8] = v;
    else return false;
    return true;
}
static void apply_op(const char *name, int v)
{
    for (int i = 0; i < rec.nops; i++) {
        if (strcmp(rec.ops[i].name, name) == 0) {
            OpArgs a;
            OpOut o;
            char msg[80] = "";
            memset(&a, 0, sizeof a);
            memset(&o, 0, sizeof o);
            a.n = 1;
            a.iv[0] = v;
            o.msg = msg;
            o.msglen = sizeof msg;
            rec.ops[i].fn(0, a, o);
        }
    }
}
static void settings_apply(int ix)           // the base: the setting's apply operation with the value in force
{
    if (ix == 7) apply_op("msx.set_system", stored_system);
    if (ix == 8) apply_op("msx.slot_type_1", stored_slot[0]);
    if (ix == 9) apply_op("msx.slot_type_2", stored_slot[1]);
}
static void apply_reset_settings() { settings_apply(8); settings_apply(9); }     // regset_apply(all = false): every when = "reset" setting, changed or not

// the context
static bool ctx_core_folder(const char *sub, char *out, int n)
{
    const std::string p = std::string("/h/msx") + (sub ? std::string("/") + sub : "");
    if ((int)p.size() >= n) return false;
    strcpy(out, p.c_str());
    return true;
}
static bool ctx_notice(const char *t, bool) { notice_text = t; return true; }
static uint32_t ctx_state_v = 0x01;          // CTX_STARTED
static uint32_t ctx_state() { return ctx_state_v; }
static std::string unit_spec[2];             // what the base says is in the units
static bool ctx_media_source(const char *slot, char *buf, int len)
{
    std::string s;
    if (!strcmp(slot, "DSK0")) s = unit_spec[0];
    else if (!strcmp(slot, "DSK1")) s = unit_spec[1];
    else return false;
    if (s.empty()) { buf[0] = 0; return false; }
    snprintf(buf, len, "%s", s.c_str());
    return true;
}
static std::vector<std::string> notified;
static void ctx_mount_notify(const char *slot) { notified.push_back(slot); }
static bool job_step_v;
static bool job_cancel_v;
static int job_pct_v = -1;
static bool ctx_job_step() { return job_step_v; }
static bool ctx_job_cancelled() { bool c = job_cancel_v; job_cancel_v = false; return c; }
static void ctx_job_progress(int pct, const char *) { job_pct_v = pct; }
static const char *ctx_media_dir() { return "/m"; }
static std::string ask_op, ask_src;
static int ask_phase = -1;
static void ctx_ask_list(const char *op, int phase, const char *, const char *src) { ask_op = op; ask_phase = phase; ask_src = src; }

static int kbd_released;
static void kbd_rel() { kbd_released++; }
static void kbd_set(uint8_t, const uint8_t *, uint32_t) {}

static int op_index(const char *name)
{
    for (int i = 0; i < rec.nops; i++) if (strcmp(rec.ops[i].name, name) == 0) return i;
    return -1;
}
static std::string out_text;
static int run_op(const char *name, std::initializer_list<int> ints = {}, const char *s0 = nullptr, const char *s1 = nullptr)
{
    const int ix = op_index(name);
    if (ix < 0) return -1000;
    OpArgs a;
    OpOut o;
    static char msg[240];
    memset(&a, 0, sizeof a);
    memset(&o, 0, sizeof o);
    msg[0] = 0;
    o.msg = msg;
    o.msglen = sizeof msg;
    // arguments in the order the operation declares them: the strings first where it has one (path / name / answer), the ints after, as the tests below use them
    int k = 0;
    const ArgSpec *spec = rec.ops[ix].args;
    const char *strs[2] = { s0, s1 };
    int si = 0;
    auto it = ints.begin();
    for (int i = 0; i < rec.ops[ix].nargs; i++, k++) {
        if (spec[i].type == AT_PATH || spec[i].type == AT_STRING) a.sv[i] = strs[si++] ? strs[si - 1] : "";
        else a.iv[i] = it != ints.end() ? *it++ : 0;
    }
    a.n = k;
    const int rc = rec.ops[ix].fn(0, a, o);
    out_text = msg;
    return rc | (o.more ? 0x10000 : 0);
}
static const char *state_of(const char *name)
{
    for (int i = 0; i < rec.nstates; i++) if (strcmp(rec.states[i].name, name) == 0) return rec.states[i].get(nullptr);
    return (const char *)-1;
}
static int count_calls(const char *prefix)
{
    int n = 0;
    for (const std::string &c : calls) n += c.compare(0, strlen(prefix), prefix) == 0;
    return n;
}

static int set_system(int v)
{
    char msg[80] = "";
    OpArgs a;
    OpOut o;
    memset(&a, 0, sizeof a);
    memset(&o, 0, sizeof o);
    a.n = 1;
    a.iv[0] = v;
    o.msg = msg;
    o.msglen = sizeof msg;
    for (int i = 0; i < rec.nops; i++) {
        if (strcmp(rec.ops[i].name, "msx.set_system") == 0) {
            return rec.ops[i].fn(0, a, o);
        }
    }
    return -1000;
}

static std::vector<uint8_t> read_host(const std::string &p)
{
    std::vector<uint8_t> v;
    FILE *f = fopen(p.c_str(), "rb");
    if (!f) return v;
    uint8_t buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) v.insert(v.end(), buf, buf + n);
    fclose(f);
    return v;
}

int main()
{
    SvcIo io;
    SvcBoard board;
    SvcSettings settings;
    SvcSys sys;
    SvcOps ops;
    SvcFs fs;
    SvcCtx ctx;
    LibApi api;
    memset(&io, 0, sizeof io);
    memset(&board, 0, sizeof board);
    memset(&settings, 0, sizeof settings);
    memset(&sys, 0, sizeof sys);
    memset(&ops, 0, sizeof ops);
    memset(&fs, 0, sizeof fs);
    memset(&ctx, 0, sizeof ctx);
    memset(&api, 0, sizeof api);
    memset(&rec, 0, sizeof rec);
    io.size = sizeof io;
    io.rd = io_rd;
    io.wr = io_wr;
    io.video_format = io_video_format;
    io.ddr_read = io_ddr_read;
    io.ddr_write = io_ddr_write;
    board.size = sizeof board;
    board.video_set_system = board_video_set_system;
    settings.size = sizeof settings;
    settings.find = settings_find;
    settings.value = settings_value;
    settings.set = settings_set;
    settings.apply = settings_apply;
    sys.size = sizeof sys;
    sys.ms = sys_ms;
    sys.sleep_ms = sys_sleep;
    ops.size = sizeof ops;
    ops.call = ops_call;
    fs.size = sizeof fs;
    fs.stat = fs_stat;
    fs.open = fs_open;
    fs.read = fs_read;
    fs.write = fs_write;
    fs.fsize = fs_fsize;
    fs.writable = fs_writable;
    fs.sync = fs_sync;
    fs.close = fs_close;
    fs.save = fs_save;
    fs.remove = fs_remove;
    fs.mkdir = fs_mkdir;
    fs.rename = fs_rename;
    ctx.size = sizeof ctx;
    ctx.state = ctx_state;
    ctx.notice = ctx_notice;
    ctx.core_folder = ctx_core_folder;
    ctx.media_source = ctx_media_source;
    ctx.mount_notify = ctx_mount_notify;
    ctx.job_step = ctx_job_step;
    ctx.job_cancelled = ctx_job_cancelled;
    ctx.job_progress = ctx_job_progress;
    ctx.media_dir = ctx_media_dir;
    ctx.ask_list = ctx_ask_list;
    api.struct_size = sizeof api;
    api.abi_major = U2A_ABI_MAJOR;
    api.abi_minor = U2A_BASE_MINOR;
    api.io = &io;
    api.board = &board;
    api.settings = &settings;
    api.sys = &sys;
    api.ops = &ops;

    // L1
    CHECK(msx_register(&api, &rec) == 0);
    const char *want_ops[] = { "msx.save", "msx.set_system", "msx.pick", "msx.cart_insert", "msx.cart_eject", "msx.cart_mapper_1", "msx.cart_mapper_2", "msx.cart_mapper", "msx.slot_type_1",
                               "msx.slot_type_2", "msx.disk_mount", "msx.disk_eject", "msx.disk_wp_a", "msx.disk_wp_b", "msx.disk_create", "msx.nv_save", "msx.nv_autosave", "msx.poll" };
    bool all_ops = true;
    for (const char *n : want_ops) all_ops = all_ops && op_index(n) >= 0;
    CHECK(all_ops && rec.nops == (int)(sizeof want_ops / sizeof want_ops[0]));
    CHECK(rec.ops[op_index("msx.set_system")].nargs == 1 && rec.ops[op_index("msx.pick")].nargs == 2 && rec.ops[op_index("msx.disk_mount")].nargs == 3);
    const char *want_states[] = { "msx.frames", "msx.machine", "msx.machines", "msx.status", "msx.cart1", "msx.cart2", "msx.mapper1", "msx.mapper2", "msx.disk_a", "msx.disk_b", "msx.disk_suggest" };
    bool all_states = rec.nstates == (int)(sizeof want_states / sizeof want_states[0]);
    for (int i = 0; all_states && i < rec.nstates; i++) all_states = strcmp(rec.states[i].name, want_states[i]) == 0;
    CHECK(all_states);
    CHECK(rec.poll.op && strcmp(rec.poll.op, "msx.poll") == 0 && rec.poll.period_ms == 5 && rec.poll.when_frozen && op_index(rec.poll.op) >= 0 && rec.ops[op_index(rec.poll.op)].nargs == 0);
    CHECK(rec.nexport_list == 1 && strcmp(rec.export_list[0].name, "corehooks") == 0 && rec.export_list[0].major == 1);
    const CoreHooks *h = (const CoreHooks *)rec.export_list[0].table;
    hooks = h;
    const uint32_t hsize = offsetof(CoreHooks, freeze_start) + sizeof(void (*)(void));
    CHECK(h && h->size == rec.export_list[0].size && h->size == hsize);
    CHECK(h && h->init && h->release && h->start && h->cold_start && h->media_flush && h->media_pending && h->freeze_start && !h->warm_reset && !h->menu_closed);
    CHECK(h && h->slot_spec && h->slot_mount && h->slot_eject && !h->slot_steps);
    if (!h || !h->init || !h->release || !h->start || !h->freeze_start) {
        printf("test_msx: FAILED\n");
        return 1;
    }

    // L2
    char msg[240] = "";
    const uint32_t ctrl = off(DRV_machine_ctrl_ADDR), vmode = off(DRV_machine_vmode_ADDR);
    regs[ctrl] = 0x02;
    CHECK(h->init(msg, sizeof msg) == 0 && regs[ctrl] == 0x03);
    // no file service in this fake base: the machine cannot be loaded, so it is not released and says why
    CHECK(h->release(msg, sizeof msg) != 0 && regs[ctrl] == 0x03 && strstr(msg, "No file service") != nullptr);

    // L3
    CHECK(set_system(1) == OPE_OK && board_sys == 1 && regs[vmode] == 1);
    CHECK(set_system(0) == OPE_OK && board_sys == 0 && regs[vmode] == 0);
    CHECK(set_system(2) == OPE_OK && board_sys == 2 && regs[vmode] == 1);
    CHECK(video_format_calls == 0);

    // L4
    set_system(0);
    stored_system = 1;
    CHECK(h->start(msg, sizeof msg) == 0 && board_sys == 1 && regs[vmode] == 1 && video_format_calls == 0);

    // L5
    api.abi_major = U2A_ABI_MAJOR + 1;
    LibRecord other;
    memset(&other, 0, sizeof other);
    CHECK(msx_register(&api, &other) != 0);
    api.abi_major = U2A_ABI_MAJOR;

    // ---- from here the base has a file service, a context and the C-BIOS ROMs of the core's data
    api.fs = &fs;
    api.ctx = &ctx;
    MsxkbdApi kbd;
    memset(&kbd, 0, sizeof kbd);
    kbd.size = sizeof kbd;
    kbd.set_machine = kbd_set;
    kbd.release_all = kbd_rel;
    msx_test_set_kbd(&kbd);
    const std::string src = "cores/msx/app/data/msx_mister/tools/CreateMSXpack/ROM/cbios/";
    for (const char *n : { "cbios_main_msx1.rom", "cbios_logo_msx1.rom", "cbios_main_msx1_eu.rom" }) {
        const std::vector<uint8_t> d = read_host(src + n);
        files[std::string("/h/msx/roms/") + n].d = d;
        CHECK(d.size() >= 16384);
    }
    regs[off(DRV_machine_variant_ADDR)] = 1;

    // L6: the start is init, every setting, release
    CHECK(h->init(msg, sizeof msg) == 0);
    apply_reset_settings();
    int rr = h->release(msg, sizeof msg);
    CHECK(rr == 0 && (regs[ctrl] & 5) == 0 && inval_writes == 1);
    CHECK(strstr(state_of("msx.status"), "Loaded C-BIOS") != nullptr);
    CHECK(h->init(msg, sizeof msg) == 0 && (regs[ctrl] & 1));
    const int inval_before = inval_writes, rel_before = kbd_released;
    CHECK(h->release(msg, sizeof msg) == 0 && (regs[ctrl] & 5) == 0 && inval_writes == inval_before && kbd_released == rel_before + 1);   // warm: the machine resets as it is
    CHECK(h->cold_start(msg, sizeof msg) == 0 && h->init(msg, sizeof msg) == 0);
    CHECK(h->release(msg, sizeof msg) == 0 && inval_writes == inval_before + 1);                                                       // cold: loaded again

    // L7: the poll
    media_polls = 0;
    more_budget = 0;
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 1);
    more_budget = 3;
    media_polls = 0;
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 4 && more_budget == 0);                          // asked again while there was work, then stopped
    more_budget = 100;
    media_polls = 0;
    const int pr = run_op("msx.poll");
    CHECK(pr == (OPE_OK | 0x10000) && media_polls == 8);                                                  // bounded: the base is asked to call again
    more_budget = 0;

    // L8: the disks
    files["/d/small.dsk"].d.assign(1000, 0);
    files["/d/a.dsk"].d.assign(737280, 0);
    files["/d/b.dsk"].d.assign(368640, 0);
    files["/d/b.dsk"].ro = true;
    calls.clear();
    CHECK(run_op("msx.disk_mount", { 0, 0 }, "/d/small.dsk") == OPE_FAILED && strstr(out_text.c_str(), "737280") != nullptr && count_calls("sectors.mount") == 0);
    CHECK(run_op("msx.disk_mount", { 0, 0 }, "/d/none.dsk") == OPE_FAILED && count_calls("sectors.mount") == 0);
    int gen_was = disk_gen[0];
    CHECK(run_op("msx.disk_mount", { 0, 0 }, "/d/a.dsk") == OPE_OK && mount_spec[0] == "/d/a.dsk" && ro_at_mount[0] == 0 && count_calls("machine.cold_reset") == 0);
    // B2: the base writes +0 twice (0, then 1); msx_clk stands while the menu is open, so the faces would see no change: the mount ends on an odd count
    CHECK(disk_gen[0] != gen_was && regs[off(DRV_disk_unit0_present_ADDR)] == 1);
    // C-BIOS MSX1 (loaded in L6) has no disk drive: the disk is mounted, and the answer says it is not read
    printf("     %s\n", out_text.c_str());
    CHECK(out_text == "a.dsk in drive A. The machine has no disk drive: set Slot 1 to FDC, or choose a machine with one");
    gen_was = disk_gen[1];
    CHECK(run_op("msx.disk_mount", { 1, 0 }, "/d/b.dsk") == OPE_OK && mount_spec[1] == "/d/b.dsk" && ro_at_mount[1] == 1);              // a read-only file: the bit is set before the base mounts
    CHECK(disk_gen[1] != gen_was);
    CHECK(regs[off(DRV_disk_unit1_ro_ADDR)] == 1 && regs[off(DRV_disk_unit0_ro_ADDR)] == 0);
    unit_spec[0] = "/d/a.dsk";
    unit_spec[1] = "/d/b.dsk";
    CHECK(strcmp(state_of("msx.disk_a"), "a.dsk") == 0 && strstr(state_of("msx.disk_b"), "b.dsk (write protected)") != nullptr);
    calls.clear();
    cold_resets = 0;
    // "and reset": the base's reset follows the mount
    notice_text.clear();
    CHECK(run_op("msx.disk_mount", { 0, 1 }, "/d/a.dsk") == OPE_OK && count_calls("sectors.mount") == 1 && calls.back() == "machine.cold_reset" && strstr(out_text.c_str(), "reset") != nullptr);
    // the action closes the menu: the sentence waits for its next opening too
    CHECK(strstr(out_text.c_str(), "a.dsk in drive A, reset. The machine has no disk drive") == out_text.c_str() && notice_text == out_text);
    // a load that leaves the mounted disks without their drives names them in its status (msx.status, the answer of msx.pick)
    CHECK(h->cold_start(msg, sizeof msg) == 0 && h->init(msg, sizeof msg) == 0 && h->release(msg, sizeof msg) == 0);
    printf("     status: %s\n", state_of("msx.status"));
    CHECK(strstr(state_of("msx.status"), "Loaded C-BIOS") == state_of("msx.status") &&
          strstr(state_of("msx.status"), "; drive A (a.dsk), drive B (b.dsk) not read. The machine has no disk drive: set Slot 1 to FDC") != nullptr);
    // the setting "Write protect A" protects a writable file
    CHECK(run_op("msx.disk_wp_a", { 1 }) == OPE_OK && regs[off(DRV_disk_unit0_ro_ADDR)] == 1);
    CHECK(run_op("msx.disk_wp_a", { 0 }) == OPE_OK && regs[off(DRV_disk_unit0_ro_ADDR)] == 0);
    // the follower: a disk the base mounted by itself (Persist) gets the bit of its file, within 50 ms of the poll
    unit_spec[0] = "/d/b.dsk";
    now_ms_v += 100;
    run_op("msx.poll");
    CHECK(regs[off(DRV_disk_unit0_ro_ADDR)] == 1);
    unit_spec[0] = "/d/a.dsk";
    now_ms_v += 100;
    run_op("msx.poll");
    CHECK(regs[off(DRV_disk_unit0_ro_ADDR)] == 0);
    unit_spec[0] = "";
    now_ms_v += 100;
    run_op("msx.poll");
    CHECK(state_of("msx.disk_a") == nullptr);
    // eject drains first: a queue that does not empty refuses and leaves the disk
    unit_spec[0] = "/d/a.dsk";
    mounted[0] = true;
    disk_busy = -1;
    calls.clear();
    CHECK(run_op("msx.disk_eject", { 0 }) == OPE_FAILED && strstr(out_text.c_str(), "still has sectors") != nullptr && count_calls("sectors.eject") == 0 && mounted[0]);
    disk_busy = 3;
    media_polls = 0;
    CHECK(run_op("msx.disk_eject", { 0 }) == OPE_OK && media_polls == 3 && count_calls("sectors.eject:0") == 1 && !mounted[0]);
    // create: a 720 KB blank, 1440 sectors, mounted in drive A
    calls.clear();
    CHECK(run_op("msx.disk_create", { 720 }, "new") == OPE_OK && files["/m/new.dsk"].d.size() == 737280 && mount_spec[0] == "/m/new.dsk");
    CHECK(files["/m/new.dsk"].d[0] == 0xEB && files["/m/new.dsk"].d[21] == 0xF9);
    CHECK(run_op("msx.disk_create", { 360 }, "small.dsk") == OPE_OK && files["/m/small.dsk"].d.size() == 368640);
    CHECK(run_op("msx.disk_create", { 720 }, "new") == OPE_FAILED && strstr(out_text.c_str(), "exists") != nullptr);
    CHECK(run_op("msx.disk_create", { 720 }, "a/b") == OPE_ARG);

    // L9: media_flush / media_pending
    disk_busy = 0;
    CHECK(!h->media_pending());
    disk_busy = 2;
    CHECK(h->media_pending());
    media_polls = 0;
    CHECK(h->media_flush(msg, sizeof msg) == 0 && media_polls == 2 && !h->media_pending());
    disk_busy = -1;
    CHECK(h->media_pending() && h->media_flush(msg, sizeof msg) != 0 && strstr(msg, "sectors") != nullptr);
    disk_busy = 0;

    // L10: the cartridges. A 16 KiB plain ROM: "AB", the init address
    std::vector<uint8_t> rom(16384, 0);
    rom[0] = 'A';
    rom[1] = 'B';
    rom[2] = 0x10;
    rom[3] = 0x40;
    files["/u/game.rom"].d = rom;
    CHECK(h->slot_spec(0, msg, sizeof msg) == 0 && msg[0] == 0 && state_of("msx.cart1") == nullptr);
    job_step_v = true;
    notified.clear();
    int steps = 0;
    int rc = run_op("msx.cart_insert", { 0 }, "/u/game.rom", nullptr);
    CHECK(rc == (OPE_OK | 0x10000) || rc == OPE_OK);
    while (rc == (OPE_OK | 0x10000) && steps < 1000) { steps++; rc = run_op("msx.cart_insert", { 0 }, "/u/game.rom", nullptr); }
    printf("     insert: rc %d after %d steps: \"%s\"\n", rc, steps, out_text.c_str());
    CHECK(rc == OPE_OK && (regs[ctrl] & 5) == 0 && job_pct_v == 100 && out_text.find("saves:") == std::string::npos);
    CHECK(h->slot_spec(0, msg, sizeof msg) > 0 && strstr(msg, "game.rom") != nullptr);
    CHECK(state_of("msx.cart1") != nullptr && strstr(state_of("msx.cart1"), "game.rom (") != nullptr);
    CHECK(!notified.empty() && notified[0] == "Cart 1");
    // <- during the load: the slot is emptied and the machine loads without it
    job_step_v = true;
    files["/u/g2.rom"].d = rom;
    rc = run_op("msx.cart_insert", { 1 }, "/u/g2.rom", nullptr);
    CHECK(rc == (OPE_OK | 0x10000) && (regs[ctrl] & 5) != 0);
    job_cancel_v = true;
    for (steps = 0; rc == (OPE_OK | 0x10000) && steps < 1000; steps++) rc = run_op("msx.cart_insert", { 1 }, "/u/g2.rom", nullptr);
    CHECK(rc == OPE_OK && strstr(out_text.c_str(), "Cancelled") != nullptr && state_of("msx.cart2") == nullptr && (regs[ctrl] & 5) == 0);
    // the same in one call (a door that does not step)
    job_step_v = false;
    CHECK(run_op("msx.cart_insert", { 1 }, "/u/game.rom", nullptr) == OPE_OK && strstr(state_of("msx.cart2"), "game.rom") != nullptr);
    // a file that is not there leaves the slot as it was and the machine running
    CHECK(run_op("msx.cart_insert", { 0 }, "/u/none.rom", nullptr) == OPE_FAILED && (regs[ctrl] & 5) == 0);
    // the mount slots store a spec and do not reset
    char spec[240];
    h->slot_spec(1, spec, sizeof spec);
    cold_resets = 0;
    CHECK(h->slot_eject(1, msg, sizeof msg) == 0 && h->slot_spec(1, msg, sizeof msg) == 0);
    CHECK(h->slot_mount(1, spec, msg, sizeof msg) == 0 && h->slot_spec(1, msg, sizeof msg) > 0 && cold_resets == 0);
    CHECK(h->slot_mount(1, "/u/none.rom", msg, sizeof msg) != 0);
    // the mapper list: the menu's row asks for the rows of the state, the answer chooses and resets
    CHECK(run_op("msx.cart_mapper_1") == OPE_OK && ask_op == "msx.cart_mapper" && ask_src == "msx.mapper1" && ask_phase == 0);
    CHECK(strstr(state_of("msx.mapper1"), "255\tAuto") != nullptr);
    CHECK(run_op("msx.cart_mapper", { 0 }, "255", nullptr) == OPE_OK);
    CHECK(run_op("msx.cart_mapper", { 0 }, "x", nullptr) == OPE_ARG);
    // eject: the slot is emptied and the machine reset through the base
    cold_resets = 0;
    CHECK(run_op("msx.cart_eject", { 0 }) == OPE_OK && cold_resets == 1 && state_of("msx.cart1") == nullptr);
    // slot types
    CHECK(run_op("msx.slot_type_1", { 4 }) == OPE_OK && strstr(state_of("msx.cart1"), "FM-PAC") != nullptr);
    CHECK(run_op("msx.slot_type_2", { 7 }) == OPE_OK && state_of("msx.cart2") == nullptr);
    CHECK(run_op("msx.slot_type_1", { 99 }) != OPE_OK);
    // the menu opens: freeze_start only marks; the autosave setting is taken, the poll runs on
    h->freeze_start();
    ctx_state_v |= CTX_FROZEN;
    CHECK(run_op("msx.nv_autosave", { 0 }) == OPE_OK && run_op("msx.poll") == OPE_OK);
    h->freeze_start();
    CHECK(run_op("msx.nv_autosave", { 1 }) == OPE_OK && run_op("msx.poll") == OPE_OK && notice_text.find("save") == std::string::npos);
    ctx_state_v &= ~CTX_FROZEN;

    // L11 (B1): the base applies "Slot 1" / "Slot 2" at every Reset, changed or not; only a value that differs from the last one changes the slot
    OpResult rres;
    auto reset = [&]() { memset(&rres, 0, sizeof rres); return ops_call("machine.cold_reset", nullptr, 0, &rres); };
    stored_slot[0] = stored_slot[1] = 0;                       // the person sets both back to "Cartridge file"
    CHECK(reset() == OPE_OK && state_of("msx.cart1") == nullptr);
    job_step_v = false;
    CHECK(run_op("msx.cart_insert", { 0 }, "/u/game.rom", nullptr) == OPE_OK && strstr(state_of("msx.cart1"), "game.rom") != nullptr && stored_slot[0] == 0);
    // Choose mapper: the chosen configuration loads, and the Reset after it keeps it
    uint32_t ncfg = 0;
    const msxload::RomCfg *cfgs = msxload::rom_cfgs(&ncfg);
    CHECK(ncfg > 1);
    const msxload::RomCfg *chosen = nullptr;
    for (uint32_t i = 0; i < ncfg && !chosen; i++) if (strstr(cfgs[i].name, "SRAM") == nullptr && strstr(cfgs[i].name, "lash") == nullptr) chosen = &cfgs[i];
    CHECK(chosen != nullptr);
    char idtxt[12];
    snprintf(idtxt, sizeof idtxt, "%u", chosen ? chosen->id : 0u);
    int inv = inval_writes;
    CHECK(run_op("msx.cart_mapper", { 0 }, idtxt, nullptr) == OPE_OK && inval_writes == inv + 1);
    printf("     mapper chosen: %s\n", state_of("msx.cart1") ? state_of("msx.cart1") : "(empty)");
    CHECK(chosen && state_of("msx.cart1") && strstr(state_of("msx.cart1"), chosen->name) != nullptr && strstr(state_of("msx.cart1"), "chosen") != nullptr);
    CHECK(chosen && h->slot_spec(0, msg, sizeof msg) > 0 && strstr(msg, chosen->name) == msg);
    inv = inval_writes;
    CHECK(reset() == OPE_OK && inval_writes == inv);
    CHECK(chosen && state_of("msx.cart1") && strstr(state_of("msx.cart1"), chosen->name) != nullptr && strstr(state_of("msx.cart1"), "chosen") != nullptr);
    // a ROM inserted over a firmware type: the setting follows the insert, the next Reset keeps the ROM. The new type tells the base that the slot's spec changed (now "")
    stored_slot[0] = 2;                                        // "SCC", value 2 of "Slot 1"
    notified.clear();
    reset();
    CHECK(state_of("msx.cart1") && strcmp(state_of("msx.cart1"), "SCC") == 0);
    CHECK(notified.size() == 1 && notified[0] == "Cart 1" && h->slot_spec(0, msg, sizeof msg) == 0);
    notified.clear();
    reset();
    CHECK(notified.empty());
    CHECK(run_op("msx.cart_insert", { 0 }, "/u/game.rom", nullptr) == OPE_OK && strstr(state_of("msx.cart1"), "game.rom") != nullptr);
    CHECK(stored_slot[0] == 0);
    inv = inval_writes;
    CHECK(reset() == OPE_OK && inval_writes == inv && state_of("msx.cart1") && strstr(state_of("msx.cart1"), "game.rom") != nullptr);
    // eject of a firmware type: the slot and the setting say empty, and stay so after the Reset
    stored_slot[0] = 2;
    reset();
    CHECK(run_op("msx.cart_eject", { 0 }) == OPE_OK && state_of("msx.cart1") == nullptr && stored_slot[0] == 7);
    CHECK(reset() == OPE_OK && state_of("msx.cart1") == nullptr);
    // a ROM ejected from "Cartridge file": the setting stays (a cartridge file without a file is empty)
    stored_slot[0] = 0;
    reset();
    CHECK(run_op("msx.cart_insert", { 0 }, "/u/game.rom", nullptr) == OPE_OK);
    CHECK(run_op("msx.cart_eject", { 0 }) == OPE_OK && state_of("msx.cart1") == nullptr && stored_slot[0] == 0);

    // L12 (B3): a Reset without a load keeps no handle on machine.sel: the machine chosen next in F5 is read whole
    int cb = -1, eu = -1;
    for (uint32_t i = 0; i < msxpack::machine_count(); i++) {
        msxpack::MachineInfo mi;
        if (!msxpack::machine_info(i, &mi)) continue;
        if (!strcmp(mi.id, "C-BIOS/MSX - C-BIOS")) cb = (int)i;
        if (!strcmp(mi.id, "C-BIOS/MSX - C-BIOS EU")) eu = (int)i;
    }
    CHECK(cb >= 0 && eu >= 0);
    CHECK(run_op("msx.pick", { cb }) == OPE_OK && files.count("/h/msx/machine.sel") == 1);
    inv = inval_writes;
    CHECK(reset() == OPE_OK && inval_writes == inv);          // the same machine: no load
    CHECK(run_op("msx.pick", { eu }) == OPE_OK);
    printf("     picked: %s / %s\n", state_of("msx.machine"), state_of("msx.status"));
    CHECK(strstr(state_of("msx.machine"), "EU") != nullptr && strstr(state_of("msx.status"), "EU") != nullptr);
    CHECK(run_op("msx.pick", { cb }) == OPE_OK && strstr(state_of("msx.machine"), "EU") == nullptr);

    // L13 (G1): a battery save that fails stops the first action with the reason, the same action again goes on, the save is retried until it works
    int sram_cfg = -1;
    for (uint32_t i = 0; i < ncfg && sram_cfg < 0; i++) if (strstr(cfgs[i].name, "SRAM")) sram_cfg = cfgs[i].id;
    CHECK(sram_cfg >= 0);
    std::vector<uint8_t> big(128 * 1024, 0);
    big[0] = 'A';
    big[1] = 'B';
    files["/u/sram.rom"].d = big;
    // a ROM whose mapper is not known: the insert says so, and "Choose mapper" loads it (B1: the Reset of the choice kept the choice)
    CHECK(run_op("msx.cart_insert", { 0 }, "/u/sram.rom", nullptr) == OPE_FAILED && strstr(out_text.c_str(), "Cartridge 1 -> Choose mapper") != nullptr);
    snprintf(idtxt, sizeof idtxt, "%d", sram_cfg);
    CHECK(run_op("msx.cart_mapper", { 0 }, idtxt, nullptr) == OPE_OK);
    printf("     SRAM cartridge: %s\n", state_of("msx.status"));
    CHECK(strstr(state_of("msx.status"), "Loaded") == state_of("msx.status") && strstr(state_of("msx.status"), "sram.rom") != nullptr);
    nv_dirty = 2;
    CHECK(h->media_pending());
    fail_saves = true;
    notice_text.clear();
    int rc1 = reset();
    printf("     a save that fails: %d \"%s\"\n", rc1, rres.msg);
    CHECK(rc1 == OPE_FAILED && strstr(rres.msg, "not saved") != nullptr && strstr(rres.msg, "again") != nullptr);
    CHECK(reset() == OPE_OK && strstr(notice_text.c_str(), "not saved") != nullptr);     // the repeat goes on, and says what it left
    CHECK(h->media_pending());                                 // the save waits for its retry
    fail_saves = false;
    CHECK(h->media_flush(msg, sizeof msg) == 0 && files.count("/h/msx/saves/sram.sav") == 1 && !h->media_pending());
    // after a save that worked, the next failure stops once again
    nv_dirty = 2;
    fail_saves = true;
    CHECK(run_op("msx.cart_eject", { 0 }) == OPE_FAILED && strstr(out_text.c_str(), "again") != nullptr && state_of("msx.cart1") != nullptr);
    CHECK(run_op("msx.cart_eject", { 0 }) == OPE_OK && state_of("msx.cart1") == nullptr);
    printf("     ejected unsaved: %s\n", state_of("msx.status"));
    CHECK(strstr(state_of("msx.status"), "not saved") != nullptr);      // the load after it keeps the sentence (nit 4)
    fail_saves = false;
    nv_dirty = 0;

    // L14 (G3): the menu open: media.poll only while the disk has a sector to write or a request waits, never in the poll right after freeze_start
    disk_busy = 0;
    regs[off(DRV_disk_mbox_ADDR)] = 0;
    ctx_state_v |= CTX_FROZEN | CTX_MENU_OPEN;
    h->freeze_start();
    media_polls = 0;
    disk_busy = 2;
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 0);   // beside the base's rawkeys_menu(open), which runs without the core lock
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 1);
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 2 && disk_busy == 0);
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 2);   // drained: the key engine stays off
    regs[off(DRV_disk_mbox_ADDR)] = 1;
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 3);   // a request waits
    regs[off(DRV_disk_mbox_ADDR)] = 0;
    ctx_state_v &= ~(CTX_FROZEN | CTX_MENU_OPEN);
    CHECK(run_op("msx.poll") == OPE_OK && media_polls == 4);   // running: every poll

    // L15: the nits
    ask_op.clear();
    CHECK(state_of("msx.cart1") == nullptr && run_op("msx.cart_mapper_1") == OPE_FAILED && strstr(out_text.c_str(), "Cartridge 1 holds no ROM file") != nullptr && ask_op.empty());
    CHECK(run_op("msx.nv_save") == OPE_OK && out_text.find("saved") == std::string::npos);
    printf("     nothing to save: %s\n", out_text.c_str());
    CHECK(run_op("msx.disk_create", { 720 }, "my.disk") == OPE_OK && files.count("/m/my.disk.dsk") == 1);
    CHECK(run_op("msx.disk_create", { 720 }, "Two.DSK") == OPE_OK && files.count("/m/Two.DSK") == 1 && files.count("/m/Two.DSK.dsk") == 0);
    files["/d/fail.dsk"].d.assign(737280, 0);
    files["/d/fail.dsk"].ro = true;
    CHECK(regs[off(DRV_disk_unit0_ro_ADDR)] == 0);
    CHECK(run_op("msx.disk_mount", { 0, 0 }, "/d/fail.dsk") == OPE_FAILED && regs[off(DRV_disk_unit0_ro_ADDR)] == 0);
    job_step_v = true;
    rc = run_op("msx.cart_insert", { 1 }, "/u/game.rom", nullptr);
    CHECK(rc == (OPE_OK | 0x10000) && h->slot_spec(1, msg, sizeof msg) == 0);
    for (steps = 0; rc == (OPE_OK | 0x10000) && steps < 1000; steps++) rc = run_op("msx.cart_insert", { 1 }, "/u/game.rom", nullptr);
    CHECK(rc == OPE_OK && h->slot_spec(1, msg, sizeof msg) > 0);
    job_step_v = false;

    printf(fails ? "test_msx: FAILED\n" : "test_msx: ok\n");
    return fails ? 1 : 0;
}
