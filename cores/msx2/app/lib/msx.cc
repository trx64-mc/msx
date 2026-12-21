// SPDX-License-Identifier: GPL-3.0-or-later
// Made from the example core's file (cores/example/app/lib/example.cc). Owned by this core, yours to change; it is not part of the host contract.
// What this file fixes: a picture of W x H = 576 x 576 RGB565 pixels, rows of W x 2 bytes packed (the host's stride, the same numbers as app/desc.toml [video] w and h
// and the frame writer's COLS and ROWS).
//
// The code of the MSX core (the library `msx` of app/sdk.toml, the hooks desc.toml names). It owns every call of the SDK; the files below it (msxapp, msxload, msxnv, msxdisk) see
// only the function tables built here.
//   hooks     init / release hold and let the machine go (CTRL b0); release loads the machine and both cartridge slots when msxapp::needs_load says so, else it is a warm reset;
//             cold_start forces the next load; media_flush / media_pending write the disk queue and the dirty save images (a failure stops the first action, a repeat goes on: nv_flush);
//             freeze_start asks the poll for the autosave; slot_spec / slot_mount / slot_eject are the [mount] slots "Cartridge 1" / "Cartridge 2" (store only: the next reset loads them)
//   poll      msx.poll (5 ms, also while the menu freezes the machine): runs the base's media.poll (the disk mailbox, the USB keyboard's key events; with the menu open only while the
//             disk has a sector to write or a request waits), follows the disks' read-only bit, writes the save images dirty at the menu's opening ("Autosave battery RAM")
//   machine   msx.pick (F5 list), msx.save (picture as BMP), msx.set_system, msx.frames
//   cartridge msx.cart_insert (a job), msx.cart_eject, msx.cart_mapper_1 / _2 and msx.cart_mapper (the mapper list), msx.slot_type_1 / _2 (settings "Slot 1" / "Slot 2")
//   disk      msx.disk_mount, msx.disk_eject, msx.disk_wp_a / _b (settings "Write protect A" / "B"), msx.disk_create; a disk in a drive the loaded machine does not have is mounted and the
//             answer says so (msxapp::drive_missing), and so does the status of a load that leaves a mounted disk without its drive
//   saves     msx.nv_save (task), msx.nv_autosave (setting)
// The registers are named by the driver table the SDK generates from gateware.toml (DRV_<block>_<property>_ADDR), relative to the core window.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "libapi.h"
#include "libfmt.h"
#include "core_hooks.h"
#include "drvtab.h"
#include "bmp.h"
#include "msxapp.h"
#include "msxkbd.h"
#include "msxnv.h"
#include "msxdisk.h"
#if __has_include("libslots.h")
#include "libslot.h"
#include "libslots.h"
#endif

namespace {

const LibApi *g_api;

enum { W = 576, H = 576, ROW = W * 2, DDR_WINDOW = 0x01000000 };
uint8_t g_row[ROW];                          // the file is written a row at a time: a whole picture (663 KB) is not held
char g_frames[16];

uint32_t reg(uint32_t addr) { return addr - DRV_ident_ADDR; }

uint32_t rd32(uint32_t addr)
{
    uint32_t v = 0;
    for (int i = 3; i >= 0; i--) {
        v = (v << 8) | g_api->io->rd(reg(addr) + (uint32_t)i);
    }
    return v;
}

int fail(OpOut &o, const char *why)
{
    int p = 0;
    str_add(o.msg, o.msglen, &p, why);
    return OPE_FAILED;
}

int save(CoreCtx *, const OpArgs &, OpOut &o)
{
    if (!g_api->io || !g_api->ctx || !g_api->fs) {
        return fail(o, "No register window or file service");
    }
    const uint8_t latest = g_api->io->rd(reg(DRV_video_fb_latest_ADDR));
    if (!(latest & 0x80)) {
        return fail(o, "No complete frame yet");
    }
    const uint32_t base = rd32(DRV_video_fb_base_ADDR), stride = rd32(DRV_video_fb_stride_ADDR);
    if (base < DDR_WINDOW) {
        return fail(o, "The frame buffer lies below the DDR2 window");
    }
    const uint32_t off = base - DDR_WINDOW + (latest & 3u) * stride;
    uint8_t head[BMP565_HEADER];
    const uint32_t size = bmp565_header(head, W, H);
    char dir[200], path[240];
    if (!g_api->ctx->core_folder(nullptr, dir, sizeof dir)) {
        return fail(o, "Not started from a .cor: no core folder");
    }
    for (uint32_t n = 0; n < 1000; n++) {
        int p = 0;
        str_add(path, sizeof path, &p, dir);
        str_add(path, sizeof path, &p, "/shot_");
        str_num(path, sizeof path, &p, n, 3);
        str_add(path, sizeof path, &p, ".bmp");
        uint64_t sz;
        bool isdir;
        if (g_api->fs->stat(path, &sz, &isdir)) {
            continue;
        }
        if (!g_api->fs->save(path, head, BMP565_HEADER)) {
            return fail(o, "The medium refused the file");
        }
        SvcFile *f = g_api->fs->open(path, true);
        if (!f) {
            return fail(o, "The medium refused the file");
        }
        bool ok = true;
        for (int k = 0; k < H && ok; k++) {          // in the order of the file (a write goes to the end or inside it): the BMP's first row is the picture's last
            g_api->io->ddr_read(off + (uint32_t)(H - 1 - k) * ROW, g_row, ROW);
            ok = g_api->fs->write(f, BMP565_HEADER + (uint64_t)k * ROW, g_row, ROW);
        }
        ok = g_api->fs->sync(f) && ok;
        g_api->fs->close(f);
        if (!ok || size != BMP565_HEADER + (uint32_t)ROW * H) {
            return fail(o, "The medium refused the file");
        }
        int q = 0;
        str_add(o.msg, o.msglen, &q, "Saved ");
        str_add(o.msg, o.msglen, &q, path);
        return OPE_OK;
    }
    return fail(o, "shot_000.bmp to shot_999.bmp exist already");
}

// The System Mode of the host's outputs and the raster that goes with it (core-example #8, verified on the board with a Vectrex and an Intellivision
// core): board->video_set_system (the base's picture_set_system: the 50 or 60 Hz HDMI row, the System Mode the menu shows) and nothing else of the
// host. No io->video_format (C64_VIDEOFORMAT): that moves sys_clk, the reference of the HDMI synthesizer, and HDMI runs at 62 Hz (NTSC) or 52 Hz
// (PAL-60). Then VMODE b0, which the raster on pix_y follows (layer2_msx.v): the A/V port runs 60 Hz below 288 lines. VMODE is a register of its
// own: a reg_bind register is written whole from its settings at every commit, and a bit of another meaning in it would be cleared.
enum { SYS_PAL = 0, SYS_NTSC = 1, SYS_PAL60 = 2 };

void set_system(int sys)
{
    g_api->board->video_set_system(sys);
    g_api->io->wr(reg(DRV_machine_vmode_ADDR), sys == SYS_NTSC || sys == SYS_PAL60 ? 1 : 0);
}

int set_system_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!g_api->io || !g_api->board) {
        return fail(o, "No register window or board service");
    }
    const int v = a.i(0);
    set_system(v < SYS_PAL || v > SYS_PAL60 ? SYS_PAL : v);
    return OPE_OK;
}

const char *frames(CoreCtx *)
{
    int p = 0;
    str_num(g_frames, sizeof g_frames, &p, g_api && g_api->io ? rd32(DRV_machine_frames_ADDR) : 0, 1);
    return g_frames;
}

// ---- the machine: the services of the base behind msxapp.h's Env, msxload's Bus and Mem
msxapp::App g_app;
bool g_app_ready;
uint32_t g_sel = 0xFFFFFFFFu;               // the machine chosen (msxapp::selected), 0xFFFFFFFF: not read yet
char g_home[200], g_other[200];
char g_machine[100];
bool g_sw_done;

// Three files stay open: the pack ROM being walked and the ROM files of the two cartridge slots are read in pieces, interleaved (the next piece is the next call)
struct OpenRom {
    SvcFile *f;
    char path[240];
    uint64_t size;
};
OpenRom g_rom[3];
unsigned g_rom_next;

void rom_close()
{
    for (OpenRom &r : g_rom) {
        if (r.f) g_api->fs->close(r.f);
        r.f = nullptr;
        r.path[0] = 0;
    }
}

bool env_stat(void *, const char *path, uint64_t *size)
{
    bool dir = false;
    uint64_t sz = 0;
    if (!g_api->fs->stat(path, &sz, &dir) || dir) return false;
    *size = sz;
    return true;
}

OpenRom *rom_handle(const char *path)
{
    for (OpenRom &r : g_rom) {
        if (r.f && strcmp(r.path, path) == 0) return &r;
    }
    if (strlen(path) >= sizeof g_rom[0].path) return nullptr;
    OpenRom *v = nullptr;
    for (OpenRom &r : g_rom) {
        if (!r.f) { v = &r; break; }
    }
    if (!v) {
        v = &g_rom[g_rom_next++ % 3];
        g_api->fs->close(v->f);
        v->f = nullptr;
    }
    v->f = g_api->fs->open(path, false);
    if (!v->f) {
        v->path[0] = 0;
        return nullptr;
    }
    strcpy(v->path, path);
    v->size = g_api->fs->fsize(v->f);
    return v;
}

uint32_t env_read(void *, const char *path, uint64_t off, uint8_t *dst, uint32_t len)
{
    OpenRom *r = rom_handle(path);
    if (!r || off >= r->size) return 0;
    const uint64_t left = r->size - off;
    const uint32_t n = left < len ? (uint32_t)left : len;
    return n && g_api->fs->read(r->f, off, dst, n) ? n : 0;
}

bool env_save(void *, const char *path, const uint8_t *p, uint32_t n) { return g_api->fs->save(path, p, n); }

// the folder of the other MSX core is the folder of this one with a "2" more or less (the core ids are msx and msx2: desc.toml folder)
void other_folder(const char *home, char *out, size_t cap)
{
    const size_t n = strlen(home);
    out[0] = 0;
    if (n + 2 > cap) return;
    memcpy(out, home, n + 1);
    if (n >= 1 && home[n - 1] == '2') out[n - 1] = 0;
    else { out[n] = '2'; out[n + 1] = 0; }
}

// ---- the save images (msxnv): the NV block of the window, system memory, and the files under the core's folder ("saves/<name>")
void nv_wr(void *, unsigned off, uint8_t v) { g_api->io->wr(reg(DRV_nv_ADDR) + off, v); }
uint8_t nv_rd(void *, unsigned off) { return g_api->io->rd(reg(DRV_nv_ADDR) + off); }
uint8_t nv_status0(void *) { return g_api->io->rd(reg(DRV_machine_status_ADDR)); }
void nv_mem_rd(void *, uint32_t sysaddr, uint8_t *p, uint32_t n) { g_api->io->ddr_read(msxapp::SYS_BASE + sysaddr, p, n); }
void nv_mem_wr(void *, uint32_t sysaddr, const uint8_t *p, uint32_t n) { g_api->io->ddr_write(msxapp::SYS_BASE + sysaddr, p, n); }
uint32_t nv_now(void *) { return g_api->sys->ms(); }
const msxnv::Regs g_nvregs = { nullptr, nv_wr, nv_rd, nv_status0, nv_mem_rd, nv_mem_wr, nv_now };

bool abs_path(const char *rel, char *out, size_t cap)
{
    const size_t a = strlen(g_home), b = strlen(rel);
    if (!g_home[0] || a + 1 + b + 1 > cap) return false;
    memcpy(out, g_home, a);
    out[a] = '/';
    memcpy(out + a + 1, rel, b + 1);
    return true;
}

void *nvf_open(void *, const char *path, bool rw)
{
    char p[240];
    return abs_path(path, p, sizeof p) ? g_api->fs->open(p, rw) : nullptr;
}
bool nvf_read(void *, void *h, uint64_t off, void *p, uint32_t n) { return g_api->fs->read((SvcFile *)h, off, p, n); }
bool nvf_write(void *, void *h, uint64_t off, const void *p, uint32_t n) { return g_api->fs->write((SvcFile *)h, off, p, n); }
uint64_t nvf_size(void *, void *h) { return g_api->fs->fsize((SvcFile *)h); }
bool nvf_sync(void *, void *h) { return g_api->fs->sync((SvcFile *)h); }
void nvf_close(void *, void *h) { g_api->fs->close((SvcFile *)h); }
bool nvf_create(void *, const char *path)
{
    char p[240], dir[240];
    if (!abs_path(path, p, sizeof p)) return false;
    if (abs_path("saves", dir, sizeof dir)) g_api->fs->mkdir(dir);       // false when it is there already; a missing folder shows as the create failing
    uint8_t none = 0;
    return g_api->fs->save(p, &none, 0);
}
bool nvf_remove(void *, const char *path)
{
    char p[240];
    return abs_path(path, p, sizeof p) && g_api->fs->remove(p);
}
bool nvf_rename(void *, const char *from, const char *to)
{
    char a[240], b[240];
    return abs_path(from, a, sizeof a) && abs_path(to, b, sizeof b) && g_api->fs->rename(a, b);
}
bool nvf_exists(void *, const char *path)
{
    char p[240];
    uint64_t sz = 0;
    bool dir = false;
    return abs_path(path, p, sizeof p) && g_api->fs->stat(p, &sz, &dir) && !dir;
}
const msxnv::Files g_nvfiles = { nullptr, nvf_open, nvf_read, nvf_write, nvf_size, nvf_sync, nvf_close, nvf_create, nvf_remove, nvf_rename, nvf_exists };

// ---- the disks (msxdisk): the DISK block
void dk_wr(void *, unsigned off, uint8_t v) { g_api->io->wr(reg(DRV_disk_ADDR) + off, v); }
uint8_t dk_rd(void *, unsigned off) { return g_api->io->rd(reg(DRV_disk_ADDR) + off); }
const msxdisk::Regs g_dkregs = { nullptr, dk_wr, dk_rd };

bool ensure_app()
{
    if (g_app_ready) return true;
    if (!g_api || !g_api->io || !g_api->fs || !g_api->ctx) return false;
    g_home[0] = g_other[0] = 0;
    if (g_api->ctx->core_folder(nullptr, g_home, sizeof g_home)) other_folder(g_home, g_other, sizeof g_other);
    msxapp::Env env;
    env.ctx = nullptr;
    env.stat = env_stat;
    env.read = env_read;
    env.save = env_save;
    env.home = g_home;
    env.other = g_other;
    env.bitstream = g_api->io->rd(reg(DRV_machine_variant_ADDR)) == 2 ? msxload::BS_MSX2 : msxload::BS_MSX1;
    env.fs = g_home[0] ? &g_nvfiles : nullptr;          // no core folder (not started from a .cor): no saves
    env.nv = g_home[0] ? &g_nvregs : nullptr;
    msxapp::init(&g_app, env);
    g_app_ready = true;
    return true;
}

// machine.sel is read anew and not kept open: msxapp::select rewrites it (fs->save), and a handle of the read cache keeps the old size and FatFs buffer (media review B3)
uint32_t chosen()
{
    if (g_sel == 0xFFFFFFFFu) {
        g_sel = msxapp::selected(&g_app);
        rom_close();
    }
    return g_sel;
}

void bus_ld(void *, uint32_t off, uint8_t v) { g_api->io->wr(reg(DRV_loader_data_ADDR) + off, v); }
uint8_t bus_ctrl_get(void *) { return g_api->io->rd(reg(DRV_machine_ctrl_ADDR)); }
void bus_ctrl_set(void *, uint8_t v) { g_api->io->wr(reg(DRV_machine_ctrl_ADDR), v); }
uint8_t bus_status(void *) { return g_api->io->rd(reg(DRV_machine_status_ADDR)); }
void bus_inval(void *) { g_api->io->wr(reg(DRV_machine_inval_ADDR), 1); }
uint32_t bus_now(void *) { return g_api->sys->ms(); }
void bus_delay(void *, uint32_t ms) { g_api->sys->sleep_ms(ms); }
void mem_write(void *, uint32_t sysaddr, const uint8_t *p, uint32_t n) { g_api->io->ddr_write(msxapp::SYS_BASE + sysaddr, p, n); }

// the keyboard library takes the machine's layout and character table (the export msxkbd, lib/msxkbd.h)
#ifdef LIBSLOT_msxkbd
const MsxkbdApi *kbd_api()
{
    uint32_t sz = 0;
    const MsxkbdApi *k = (const MsxkbdApi *)lib_slot(LIBSLOT_msxkbd, &sz);
    return k && sz >= sizeof(MsxkbdApi) ? k : nullptr;
}
#else
const MsxkbdApi *g_test_kbd;                // a host test hands the table over (msx_test_set_kbd)
const MsxkbdApi *kbd_api() { return g_test_kbd; }
#endif

void kbd_machine(uint32_t index)
{
    const MsxkbdApi *k = kbd_api();
    msxpack::MachineInfo mi;
    if (!k || !k->set_machine || !msxpack::machine_info(index, &mi)) return;
    const uint8_t *chars = nullptr;
    uint32_t n = 0;
    if (!msxpack::machine_chars(index, &chars, &n)) { chars = nullptr; n = 0; }
    k->set_machine(mi.keyboard, chars, n);
}

// The status word, MiSTer's OSD status (9.5): every bit starts at 0 (upstream's values). Written once per start of the app with the machine held; the settings that own bits of it (the kana
// layout, [94:93]) are applied after the init hook at every start, and a Reset applies none of them again, so the word is not written again then.
void status_word_defaults()
{
    if (g_sw_done) return;
    g_sw_done = true;
    for (uint32_t i = 0; i < 16; i++) g_api->io->wr(reg(DRV_status_word_w0_ADDR) + i, 0);
    g_api->io->wr(reg(DRV_status_word_commit_ADDR), 1);
}

int pick_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!ensure_app()) return fail(o, "No register window or file service");
    uint32_t v = 0;
    const char *s = a.s(1);
    bool digits = false;
    for (; s && *s >= '0' && *s <= '9'; s++) { v = v * 10 + (uint32_t)(*s - '0'); digits = true; }
    if (!digits) v = (uint32_t)a.i(0);
    if (!msxapp::select(&g_app, v, o.msg, o.msglen)) return OPE_FAILED;
    g_sel = v;
    OpResult r;
    memset(&r, 0, sizeof r);
    if (g_api->ops->call("machine.cold_reset", nullptr, 0, &r) != OPE_OK) {
        int p = 0;
        str_add(o.msg, o.msglen, &p, r.msg);
        return OPE_FAILED;
    }
    int p = 0;
    str_add(o.msg, o.msglen, &p, g_app.status);
    return OPE_OK;
}

const char *machine_state(CoreCtx *)
{
    if (!ensure_app()) return "";
    char lab[64];
    msxapp::label(chosen(), lab, sizeof lab);
    int p = 0;
    str_add(g_machine, sizeof g_machine, &p, lab);
    str_add(g_machine, sizeof g_machine, &p, " (core ");
    str_add(g_machine, sizeof g_machine, &p, msxapp::core_name(g_app.env.bitstream));
    str_add(g_machine, sizeof g_machine, &p, ")");
    return g_machine;
}
const char *machines_state(CoreCtx *) { return ensure_app() ? msxapp::list_rows(&g_app, chosen()) : ""; }
const char *status_state(CoreCtx *) { return ensure_app() ? g_app.status : ""; }

// ---- the hooks and the work they share
// init holds the machine, release lets it go. The base's Reset (the task "Reset", machine.cold_reset) is flush_first (media_flush below), init, the reset-time settings, reset_ms of desc.toml,
// release. Restart Core (machine.restart) is flush_first, cold_start, init, the ROMs, every setting, reset_ms, release (MultiCore coreapp/src/boot.cc, boot_cold_reset, boot_restart and reload).
// A start is init, every setting, release, then start. The hold is CTRL b0, which holds the picture's raster and frame counter in reset (msx_video.v) and is the machine's reset itself (no
// sram_init: the RAMs stay); the other bits of CTRL stay as they are.
int ctrl_hold(bool on, char *msg, int msglen)
{
    if (!g_api->io) {
        int p = 0;
        str_add(msg, msglen, &p, "No register window");
        return 1;
    }
    const uint32_t r = reg(DRV_machine_ctrl_ADDR);
    const uint8_t v = g_api->io->rd(r);
    g_api->io->wr(r, on ? (uint8_t)(v | 1u) : (uint8_t)(v & ~1u));
    return 0;
}
int hook_init(char *msg, int msglen)
{
    const int r = ctrl_hold(true, msg, msglen);
    if (!r) status_word_defaults();
    return r;
}

msxload::Bus g_bus;                         // the load in steps keeps both until msxapp::load_end
msxload::Mem g_mem;

void bus_setup()
{
    memset(&g_bus, 0, sizeof g_bus);
    g_bus.ld = bus_ld;
    g_bus.ctrl_get = bus_ctrl_get;
    g_bus.ctrl_set = bus_ctrl_set;
    g_bus.status = bus_status;
    g_bus.inval = bus_inval;
    g_bus.now_ms = bus_now;
    g_bus.delay_ms = bus_delay;
    g_mem.ctx = nullptr;
    g_mem.write = mem_write;
}

// The machine runs again: the keyboard library takes the machine's layout, then CTRL b0 falls.
int release_machine(uint32_t ix, char *msg, int msglen)
{
    const MsxkbdApi *k = kbd_api();
    if (k && k->release_all) k->release_all();
    kbd_machine(ix);
    return ctrl_hold(false, msg, msglen);
}

// Nothing runs after a failed load: b0 stays set (msxload sets it; the failures before it touch nothing), and the reason goes to the person.
int load_failed(char *msg, int msglen)
{
    char keep[200];
    int p = 0;
    str_add(keep, sizeof keep, &p, msg);
    ctrl_hold(true, msg, msglen);
    p = 0;
    str_add(msg, msglen, &p, keep);
    g_api->ctx->notice(msg, false);
    return 1;
}

// The whole load in one call: begin, every step, end.
int load_all(uint32_t ix, char *msg, int msglen)
{
    bus_setup();
    int r = msxapp::load_begin(&g_app, ix, g_bus, g_mem, msg, msglen);
    while (!r) {
        uint8_t pct = 0;
        r = msxapp::load_step(&g_app, &pct, msg, msglen);
        if (r == msxload::LOAD_MORE) r = 0;
        else break;
    }
    if (!r) r = msxapp::load_end(&g_app, msg, msglen);
    rom_close();
    return r;
}

void drive_status_note();

// After a load: a sentence of the status the person has to see (a cartridge the machine does not use, a save that did not load or was not written, a disk without its drive) waits as a
// notice: Reset and the insert close the menu, so the answer alone is never read (media review nit 7). The notice holds 199 bytes (ctx.h CoreCtx::notice) and the sentences are at the end of the
// status: a longer status is given by its tail.
void load_notice()
{
    if (!g_app.warn || !g_api->ctx) return;
    const char *st = g_app.status;
    const size_t n = strlen(st), room = 199;
    if (n <= room) {
        g_api->ctx->notice(st, false);
        return;
    }
    char t[200];
    int p = 0;
    str_add(t, sizeof t, &p, "...");
    str_add(t, sizeof t, &p, st + n - (room - 3));
    g_api->ctx->notice(t, false);
}

// release: when the machine or a cartridge slot differs from the last good load (msxapp::needs_load, D3) the machine and both slots are loaded while it is held; else the hold falls and the
// machine resets as it is (its RAM, SRAM and RTC stay, as MiSTer's Reset). A load that fails does not release: the reason is the hook's message (the base shows it) and the state msx.status,
// and the machine stays held until another one is chosen (msx.pick) or the core is reset. After a load the status names a disk in a drive the new machine does not have.
int hook_release(char *msg, int msglen)
{
    if (!ensure_app()) {
        int p = 0;
        str_add(msg, msglen, &p, "No file service: the machine cannot be loaded");
        return 1;
    }
    g_sel = 0xFFFFFFFFu;                    // the choice is read again: a reset after msx.pick, or a changed machine.sel
    const uint32_t ix = chosen();
    if (msxapp::needs_load(&g_app, ix)) {
        if (load_all(ix, msg, msglen)) return load_failed(msg, msglen);
        drive_status_note();
        load_notice();
    }
    return release_machine(ix, msg, msglen);
}

// Restart Core: the next release loads again whatever the slots hold
int hook_cold_start(char *, int)
{
    if (g_app_ready) msxapp::force_reload(&g_app);
    return 0;
}

// start runs once, after the groups of the api exist and after the base applied every setting at the start (MultiCore coreapp/src/boot.cc
// boot_apply_settings, run.cc hooks_start), so msx.set_system has run by then and this call finds both already in force. It is the place
// for what a core sets once at its start: a core whose machine has one system and no such setting makes its video_set_system call and sets its
// raster bit here.
int hook_start(char *, int)
{
    const int ix = g_api->settings ? g_api->settings->find("Video system") : -1;
    if (ix >= 0) {
        g_api->settings->apply(ix);           // the operation msx.set_system with the value in force
    }
    return 0;
}

// ---- the base's media engine
// media.poll serves the disk mailbox, the dirty log, the idle sync, the USB keyboard's key events and the mouse (MultiCore coreapp/src/engines.cc engines_poll). The core's own service_op is
// msxkbd.poll, which does not call it, so this library calls it: from its poll, and in a wait that needs the mailbox served. Every caller holds the core lock, so one result serves all.
OpResult g_pr;

bool poll_once()
{
    if (!g_api->ops) return false;
    g_pr.more = false;
    return g_api->ops->call("media.poll", nullptr, 0, &g_pr) == OPE_OK && g_pr.more;
}
bool poll_cb(void *) { return poll_once(); }
uint32_t drain_now(void *) { return g_api->sys->ms(); }

// The sectors the machine wrote are all in the image file: the buffer of msx_secbuf empty (DISK STATUS b0 = 0)
bool disk_drain(uint32_t limit_ms) { return msxdisk::drain(g_dkregs, poll_cb, nullptr, drain_now, limit_ms); }

// A write that fails (a save image, the disk's queue) stops the first action that needs it, with the reason and how to go on; the same failure again lets the action go on with a notice,
// and the write is tried again at every later flush. Nothing keeps the person in the core or blocks Reset, the machine choice or a cartridge (media review G1); nothing is lost unsaid either
// (Return to host leaves the core, where no notice would be read). The mark ends when the write works or nothing is waiting any more.
bool g_drain_told, g_nv_told;

bool tell_once(bool *told, char *msg, int msglen, const char *what, const char *why)
{
    char t[200];
    int p = 0;
    str_add(t, sizeof t, &p, what);
    if (why && why[0]) {
        str_add(t, sizeof t, &p, ": ");
        str_add(t, sizeof t, &p, why);
    }
    if (*told) {
        if (g_api->ctx) g_api->ctx->notice(t, false);
        if (msg && msglen > 0) msg[0] = 0;
        return false;                       // goes on
    }
    *told = true;
    p = 0;
    str_add(msg, msglen, &p, t);
    str_add(msg, msglen, &p, ". Do it again to go on without it");
    return true;                            // stops
}

// 0: the disk's queue is empty (or the person goes on without it after being told), 1 with the text in msg
int disk_drain_or_tell(char *msg, int msglen)
{
    if (disk_drain(3000)) {
        g_drain_told = false;
        return 0;
    }
    return tell_once(&g_drain_told, msg, msglen, "The disk still has sectors to write", nullptr) ? 1 : 0;
}

// ---- the save images
bool g_autosave = true;                     // the setting "Autosave battery RAM" (msx.nv_autosave)
volatile bool g_freeze;                     // freeze_start has run: the poll saves once

// The images of the owners that are dirty (and the ones msxapp kept from a save that failed). 0, or 1 with the text in msg (tell_once: a repeat goes on).
int nv_flush(char *msg, int msglen)
{
    if (msg && msglen > 0) msg[0] = 0;
    if (!g_app_ready || !g_api->io || !msxapp::nv_pending(&g_app)) {
        g_nv_told = false;
        return 0;
    }
    char why[160];
    if (msxapp::nv_save(&g_app, msxnv::dirty(g_nvregs), why, sizeof why) == 0) {
        g_nv_told = false;
        return 0;
    }
    return tell_once(&g_nv_told, msg, msglen, "Battery RAM not saved", why) ? 1 : 0;
}

int hook_media_flush(char *msg, int msglen)
{
    if (!g_api->io) return 0;
    if (disk_drain_or_tell(msg, msglen)) return 1;
    return nv_flush(msg, msglen);
}

bool hook_media_pending() { return (g_app_ready && msxapp::nv_pending(&g_app)) || (g_api->io && msxdisk::dirty(g_dkregs)); }

// the menu opens: the poll saves what is dirty (when the setting says so); the poll holds the core lock, this hook does not
void hook_freeze_start() { g_freeze = true; }

// ---- the cartridge slots
const char *const slot_names[2] = { "Cart 1", "Cart 2" };

bool g_loading;                             // a cartridge job is between its calls
struct CartJob {
    bool active, cancelled;
    int slot;
} g_job;

// "Slot 1" / "Slot 2" (when = reset): index of the setting's values -> cart_typ_t (vendor/msx_mister/rtl/package.sv: SCC 0, SCC+ 1, FM-PAC 2, GM2 4, FDC 5, MegaSCC+ 1MB 6, 2MB 7, MegaRAM
// ASCII-8K 8, ASCII-16K 9)
const uint8_t slot_typ[2][8] = { { msxload::CART_TYP_ROM, 5, 0, 1, 2, 6, 4, msxload::CART_TYP_EMPTY },
                                 { msxload::CART_TYP_ROM, 0, 1, 2, 7, 8, 9, msxload::CART_TYP_EMPTY } };
// The value of "Slot N" that last went into the slot (-1: none yet). The base applies every reset-time setting at every Reset, changed or not (regset_apply(all = false), boot_cold_reset):
// only a value that differs from this one changes the slot, so a mapper chosen and a ROM inserted over another type outlive the Reset (media review B1).
int g_slot_set[2] = { -1, -1 };

// The setting follows the slot when a cartridge goes in or out by another door (insert, eject, the mount slots), so that the next start puts back what is there now: a ROM file is "Cartridge
// file", an emptied firmware cartridge "Empty" ("Cartridge file" with its file gone is empty already and stays). Without the base's settings the slot is right until the next start.
void slot_setting_follow(int s)
{
    const uint8_t typ = g_app.slot[s].typ;
    int v = -1;
    for (int k = 0; k < 8 && v < 0; k++) if (slot_typ[s][k] == typ) v = k;
    if (v < 0) return;
    const SvcSettings *st = g_api->settings;
    const int ix = SVC_HAS(st, find) && SVC_HAS(st, value) && SVC_HAS(st, set) ? st->find(s ? "Slot 2" : "Slot 1") : -1;
    const int cur = ix >= 0 ? st->value(ix) : -1;
    if (typ == msxload::CART_TYP_EMPTY && cur >= 0 && cur < 8 && slot_typ[s][cur] == msxload::CART_TYP_ROM) v = cur;
    if (ix >= 0 && cur != v) st->set(ix, v);
    g_slot_set[s] = v;
}

// A load in steps that is half in is no medium yet (core_hooks.h slot_spec): the slot answers 0 until the job's last chunk is in
int hook_slot_spec(int slot, char *buf, int n)
{
    if (n > 0) buf[0] = 0;
    if (slot < 0 || slot > 1 || !ensure_app() || g_job.active) return 0;
    return msxapp::slot_spec(&g_app, slot, buf, n);
}

// The base mounts what a start, a media set or a config stores. The slot only keeps it: the next release loads it (needs_load sees the slot changed); nothing here resets or releases the machine.
int hook_slot_mount(int slot, const char *spec, char *msg, int msglen)
{
    if (slot < 0 || slot > 1 || !ensure_app()) return 1;
    if (msxapp::slot_parse(&g_app, slot, spec, msg, msglen) < 0) return 1;
    slot_setting_follow(slot);
    return 0;
}

int hook_slot_eject(int slot, char *msg, int msglen)
{
    if (slot < 0 || slot > 1 || !ensure_app()) return 1;
    if (nv_flush(msg, msglen)) return 1;
    msxapp::set_cart(&g_app, slot, "", msg, msglen);
    slot_setting_follow(slot);
    return 0;
}

int again(OpOut &o, const char *why, int code)
{
    int p = 0;
    str_add(o.msg, o.msglen, &p, why);
    return code;
}

// the machine's reset through the base: it writes what is dirty first, holds, applies the reset-time settings, and release loads when something changed
int reset_machine(OpOut &o)
{
    OpResult r;
    memset(&r, 0, sizeof r);
    if (g_api->ops->call("machine.cold_reset", nullptr, 0, &r) != OPE_OK) return again(o, r.msg, OPE_FAILED);
    int p = 0;
    str_add(o.msg, o.msglen, &p, g_app.status);
    return OPE_OK;
}

void job_end(bool ok, OpOut &o)
{
    g_job.active = false;
    g_job.cancelled = false;
    g_loading = false;
    rom_close();
    if (ok) {
        release_machine(chosen(), o.msg, o.msglen);
    } else {
        char keep[200];
        int p = 0;
        str_add(keep, sizeof keep, &p, o.msg);
        ctrl_hold(true, o.msg, o.msglen);
        p = 0;
        str_add(o.msg, o.msglen, &p, keep);
        g_api->ctx->notice(o.msg, false);
    }
}

// msx.cart_insert: the file in the slot, then the machine and both slots load in steps ("Loading <file> nn%", <- cancels). The saves of what leaves are written first; the slot holds the file
// from the first call, and slot_spec answers 0 until the last chunk is in (hook_slot_spec). A cancel empties the slot and the machine loads without it.
int cart_insert_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!ensure_app()) return again(o, "No register window or file service", OPE_FAILED);
    const bool step = g_api->ctx->job_step();
    int slot = a.i(1);
    if (!g_job.active) {
        slot = a.i(1);
        if (nv_flush(o.msg, o.msglen)) return OPE_FAILED;
        if (!msxapp::set_cart(&g_app, slot, a.s(0), o.msg, o.msglen)) return OPE_FAILED;
        slot_setting_follow(slot);
        g_api->ctx->mount_notify(slot_names[slot]);
        bus_setup();
        g_sel = 0xFFFFFFFFu;
        if (msxapp::load_begin(&g_app, chosen(), g_bus, g_mem, o.msg, o.msglen)) {
            job_end(false, o);
            return OPE_FAILED;
        }
        g_job.active = true;
        g_job.slot = slot;
        g_loading = true;
    }
    for (;;) {
        if (g_api->ctx->job_cancelled() && !g_job.cancelled) {
            g_job.cancelled = true;
            msxapp::set_cart(&g_app, g_job.slot, "", o.msg, o.msglen);
            slot_setting_follow(g_job.slot);
            g_api->ctx->mount_notify(slot_names[g_job.slot]);
            if (msxapp::load_begin(&g_app, chosen(), g_bus, g_mem, o.msg, o.msglen)) {
                job_end(false, o);
                return OPE_FAILED;
            }
        }
        uint8_t pct = 0;
        const int r = msxapp::load_step(&g_app, &pct, o.msg, o.msglen);
        if (r == msxload::LOAD_MORE) {
            if (step) {
                g_api->ctx->job_progress(pct, a.s(0));
                o.more = true;
                return OPE_OK;
            }
            continue;
        }
        if (r || msxapp::load_end(&g_app, o.msg, o.msglen)) {
            job_end(false, o);
            return OPE_FAILED;
        }
        const bool was_cancelled = g_job.cancelled;
        const int js = g_job.slot;
        job_end(true, o);
        g_api->ctx->mount_notify(slot_names[js]);      // the spec is whole now (hook_slot_spec answered 0 during the job); the base stores it at its next pass
        drive_status_note();
        load_notice();
        int p = 0;
        str_add(o.msg, o.msglen, &p, was_cancelled ? "Cancelled: loaded without the cartridge" : g_app.status);
        g_api->ctx->job_progress(100, a.s(0));
        return OPE_OK;
    }
}

int cart_eject_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!ensure_app()) return again(o, "No register window or file service", OPE_FAILED);
    const int slot = a.i(0);
    if (nv_flush(o.msg, o.msglen)) return OPE_FAILED;
    if (!msxapp::set_cart(&g_app, slot, "", o.msg, o.msglen)) return OPE_FAILED;
    slot_setting_follow(slot);
    g_api->ctx->mount_notify(slot_names[slot]);
    return reset_machine(o);
}

// the mapper list: the menu shows the rows of the state msx.mapper1 / 2 and calls msx.cart_mapper with the slot as the phase and the row's id as the answer
template <int S> int mapper_ask_op(CoreCtx *, const OpArgs &, OpOut &o)
{
    if (!ensure_app()) return again(o, "No register window or file service", OPE_FAILED);
    if (!SVC_HAS(g_api->ctx, ask_list)) return again(o, "This base has no list of choices", OPE_UNSUPPORTED);
    if (g_app.slot[S].typ != msxload::CART_TYP_ROM || !g_app.slot[S].path[0]) return again(o, S ? "Cartridge 2 holds no ROM file" : "Cartridge 1 holds no ROM file", OPE_FAILED);
    g_api->ctx->ask_list("msx.cart_mapper", S, S ? "Mapper of cartridge 2" : "Mapper of cartridge 1", S ? "msx.mapper2" : "msx.mapper1");
    return OPE_OK;
}

int mapper_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!ensure_app()) return again(o, "No register window or file service", OPE_FAILED);
    const int slot = a.i(0);
    uint32_t id = 0;
    const char *t = a.s(1);
    bool digits = false;
    for (; t && *t >= '0' && *t <= '9'; t++) { id = id * 10 + (uint32_t)(*t - '0'); digits = true; }
    if (!digits || id > 255) return again(o, "Not a mapper", OPE_ARG);
    if (!msxapp::set_mapper(&g_app, slot, (uint8_t)id)) return again(o, "That slot holds no ROM file, or the mapper is not one of the list", OPE_FAILED);
    g_api->ctx->mount_notify(slot_names[slot]);
    return reset_machine(o);
}

// "Slot 1" / "Slot 2" (table slot_typ above): applied at every start and every Reset; a value equal to the last one changes nothing (g_slot_set). A new type tells the base the slot's
// spec changed (it is "" for any type but "Cartridge file"), so that the next start does not put back the ROM file over the type chosen here (slot_setting_follow would then turn the
// setting back to "Cartridge file").
template <int S> int slot_type_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!ensure_app()) return again(o, "No register window or file service", OPE_FAILED);
    const int v = a.i(0);
    if (v == g_slot_set[S]) return OPE_OK;
    const uint8_t was = g_app.slot[S].typ;
    if (v < 0 || v > 7 || !msxapp::set_slot_type(&g_app, S, slot_typ[S][v])) return again(o, "This slot does not take that type", OPE_FAILED);
    g_slot_set[S] = v;
    if (g_app.slot[S].typ != was) g_api->ctx->mount_notify(slot_names[S]);
    return OPE_OK;
}

template <int S> const char *cart_state(CoreCtx *)
{
    static char text[2][160];
    if (!ensure_app()) return nullptr;
    msxapp::slot_label(&g_app, S, text[S], sizeof text[S]);
    return strcmp(text[S], "empty") == 0 ? nullptr : text[S];
}
template <int S> const char *mapper_state(CoreCtx *) { return ensure_app() ? msxapp::mapper_rows(&g_app, S) : ""; }

// ---- the disks
bool g_file_ro[2];                          // the file cannot be written
bool g_wp[2];                               // the setting "Write protect A" / "B"
char g_dspec[2][200];                       // what the base says is in the unit (ctx.media_source), as the read-only bit was last made for
uint32_t g_ro_t;

void apply_ro(int u) { msxdisk::set_ro(g_dkregs, u, g_file_ro[u] || g_wp[u]); }

bool file_is_ro(const char *path)
{
    SvcFile *f = g_api->fs->open(path, true);
    if (!f) return true;
    const bool ro = !g_api->fs->writable(f);
    g_api->fs->close(f);
    return ro;
}

// A disk the base mounted by itself (Persist medium mounts, a media set) did not go through msx.disk_mount: the poll follows what the base says is in each unit and gives the machine the
// read-only bit of it
void follow_ro()
{
    const uint32_t now = g_api->sys->ms();
    if (now - g_ro_t < 50) return;
    g_ro_t = now;
    for (int u = 0; u < 2; u++) {
        char spec[sizeof g_dspec[0]];
        if (!g_api->ctx->media_source(u ? "DSK1" : "DSK0", spec, sizeof spec)) spec[0] = 0;
        if (strcmp(spec, g_dspec[u]) == 0) continue;
        strcpy(g_dspec[u], spec);
        g_file_ro[u] = spec[0] && file_is_ro(spec);
        apply_ro(u);
    }
}

const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

// A .DSK of one of the four sizes in unit u (drive A = 0, B = 1): the read-only bit first (the file is read only, or the drive's setting; the old one back when the mount fails), then the base's
// sectors.mount, then one more mount event. Each write of DISK +0 toggles msx_secbuf's m_gen (cpu_clk), which the faces see through two flops on msx_clk as a disk change (msx_wdface.sv,
// msx_tcface.sv: gen_q != d_gen sets dskchg). The base writes +0 twice per mount (eject_unit 0, announce 1: sectors.cc), and the menu that mounts has msx_clk stopped (msx_clk.v: halt without
// hold or dev_win), so the faces would find d_gen as it was and keep the old disk's FAT: the third write (+0 = 1 again, present stays 1) leaves an odd count, which they see as one change once the
// clock runs, and as one more change when it ran all along (dskchg is a latch). msx_secbuf's engine drops the unit's pages at each event; they were drained before (media review B2).
int mount_disk(const char *path, int u, char *msg, int msglen)
{
    uint64_t size = 0;
    bool dir = false;
    if (!g_api->fs->stat(path, &size, &dir) || dir) {
        int p = 0;
        str_add(msg, msglen, &p, base_name(path));
        str_add(msg, msglen, &p, ": no such file");
        return 1;
    }
    if (msxdisk::geometry(size) == msxdisk::GEO_NONE) {
        msxdisk::refuse_text(size, msg, msglen);
        return 1;
    }
    if (g_dspec[u][0] && disk_drain_or_tell(msg, msglen)) return 1;
    const bool ro = file_is_ro(path), was_ro = g_file_ro[u];
    g_file_ro[u] = ro;
    apply_ro(u);
    OpIn in[2] = { in_str("path", path), in_int("unit", u) };
    OpResult r;
    memset(&r, 0, sizeof r);
    if (g_api->ops->call("sectors.mount", in, 2, &r) != OPE_OK) {
        g_file_ro[u] = was_ro;              // the disk that stays keeps its own bit
        apply_ro(u);
        int p = 0;
        str_add(msg, msglen, &p, r.msg);
        return 1;
    }
    g_dkregs.wr(g_dkregs.ctx, (unsigned)u * 8, 1);         // the third mount event (see above)
    if (strlen(path) < sizeof g_dspec[u]) strcpy(g_dspec[u], path);
    int p = 0;
    str_add(msg, msglen, &p, base_name(path));
    str_add(msg, msglen, &p, u ? " in drive B" : " in drive A");
    str_add(msg, msglen, &p, ro || g_wp[u] ? ", write protected" : "");
    return 0;
}

// A drive the loaded machine does not have (msxapp::drives: msx_config.fdd of the last good load) takes the image, but msx_secbuf never shows it to the controller: the sentence goes after the
// message (". The machine has no disk drive: ..."). True when it was added; nothing when the drive is there or no machine is loaded.
bool drive_note(int u, char *msg, int msglen)
{
    char t[120];
    if (!g_app_ready || !msxapp::drive_missing(&g_app, u, t, sizeof t)) return false;
    int p = (int)strlen(msg);
    str_add(msg, msglen, &p, ". ");
    str_add(msg, msglen, &p, t);
    return true;
}

// After a load: the disks that sit in a drive the new machine does not have are named in the status of the load (msx.status, the answer of msx.pick), with one sentence (it depends only on
// the drives the machine has): "drive A (a.dsk), drive B (b.dsk) not read. The machine has no disk drive: ..."
void drive_status_note()
{
    if (!g_app_ready || !SVC_HAS(g_api->ctx, media_source)) return;
    char line[200], t[120];
    int p = 0;
    bool any = false;
    line[0] = 0;
    for (int u = 0; u < 2; u++) {
        char spec[200], tu[sizeof t];
        if (!g_api->ctx->media_source(u ? "DSK1" : "DSK0", spec, sizeof spec) || !spec[0]) continue;
        if (!msxapp::drive_missing(&g_app, u, tu, sizeof tu)) continue;
        memcpy(t, tu, sizeof t);
        str_add(line, sizeof line, &p, any ? ", " : "");
        str_add(line, sizeof line, &p, u ? "drive B (" : "drive A (");
        str_add(line, sizeof line, &p, base_name(spec));
        str_add(line, sizeof line, &p, ")");
        any = true;
    }
    if (!any) return;
    str_add(line, sizeof line, &p, " not read. ");
    str_add(line, sizeof line, &p, t);
    msxapp::status_note(&g_app, line);
}

int disk_mount_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!g_api->io || !g_api->ops || !g_api->fs || !g_api->ctx) return again(o, "No register window or file service", OPE_FAILED);
    const int u = a.i(1);
    if (mount_disk(a.s(0), u, o.msg, o.msglen)) return OPE_FAILED;
    if (a.i(2)) {
        char keep[120];
        int p = 0;
        str_add(keep, sizeof keep, &p, o.msg);
        const int r = ensure_app() ? reset_machine(o) : OPE_FAILED;
        if (r != OPE_OK) return r;
        p = 0;
        str_add(o.msg, o.msglen, &p, keep);
        str_add(o.msg, o.msglen, &p, ", reset");
        // the drives of the machine the reset left (a Slot 1 = FDC applied by this reset gives one); the action closes the menu, so the sentence also waits for its next opening
        if (drive_note(u, o.msg, o.msglen)) g_api->ctx->notice(o.msg, false);
        return OPE_OK;
    }
    drive_note(u, o.msg, o.msglen);
    return OPE_OK;
}

int disk_eject_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!g_api->io || !g_api->ops) return again(o, "No register window", OPE_FAILED);
    const int u = a.i(0);
    if (disk_drain_or_tell(o.msg, o.msglen)) return OPE_FAILED;
    OpIn in[1] = { in_int("unit", u) };
    OpResult r;
    memset(&r, 0, sizeof r);
    if (g_api->ops->call("sectors.eject", in, 1, &r) != OPE_OK) return again(o, r.msg, OPE_FAILED);
    g_dspec[u][0] = 0;
    g_file_ro[u] = false;
    apply_ro(u);
    return OPE_OK;
}

template <int U> int disk_wp_op(CoreCtx *, const OpArgs &a, OpOut &)
{
    g_wp[U] = a.i(0) != 0;
    if (g_api->io) apply_ro(U);
    return OPE_OK;
}

// "Create blank disk": a 720 or 360 KB MSX-DOS image in the folder the menu was on, put into drive A at once
uint8_t g_blk[4096];
int disk_create_op(CoreCtx *, const OpArgs &a, OpOut &o)
{
    if (!g_api->io || !g_api->fs || !g_api->ctx || !g_api->ops) return again(o, "No register window or file service", OPE_FAILED);
    const int geo = a.i(1) == 360 ? msxdisk::GEO_360 : msxdisk::GEO_720;
    const char *dir = g_api->ctx->media_dir();
    const char *name = a.s(0);
    if (!dir[0]) return again(o, "Choose a folder first", OPE_FAILED);
    if (!name[0] || strchr(name, '/')) return again(o, "Not a file name", OPE_ARG);
    char path[240];
    int p = 0;
    str_add(path, sizeof path, &p, dir);
    str_add(path, sizeof path, &p, "/");
    str_add(path, sizeof path, &p, name);
    const size_t nl = strlen(name);
    const char *tail = nl >= 4 ? name + nl - 4 : "";
    const bool dsk = tail[0] == '.' && (tail[1] | 0x20) == 'd' && (tail[2] | 0x20) == 's' && (tail[3] | 0x20) == 'k';
    if (!dsk) str_add(path, sizeof path, &p, ".dsk");          // the browser lists .dsk only: "my.disk" becomes "my.disk.dsk"
    uint64_t sz;
    bool isdir;
    if (g_api->fs->stat(path, &sz, &isdir)) return again(o, "That file exists already", OPE_FAILED);
    const uint32_t sectors = msxdisk::blank_bytes(geo) / 512;
    bool ok = sectors != 0 && g_api->fs->save(path, "", 0);
    SvcFile *f = ok ? g_api->fs->open(path, true) : nullptr;
    ok = ok && f;
    for (uint32_t lba = 0; ok && lba < sectors; lba += 8) {
        uint32_t n = sectors - lba < 8 ? sectors - lba : 8;
        for (uint32_t k = 0; ok && k < n; k++) ok = msxdisk::blank_sector(geo, lba + k, g_blk + 512 * k);
        ok = ok && g_api->fs->write(f, (uint64_t)lba * 512, g_blk, n * 512);
    }
    if (f) {
        ok = g_api->fs->sync(f) && ok;
        g_api->fs->close(f);
    }
    if (!ok) {
        g_api->fs->remove(path);
        return again(o, "The medium refused the file", OPE_FAILED);
    }
    if (mount_disk(path, 0, o.msg, o.msglen)) return OPE_FAILED;
    drive_note(0, o.msg, o.msglen);
    return OPE_OK;
}

const char *disk_suggest(CoreCtx *) { return "blank.dsk"; }

template <int U> const char *disk_state(CoreCtx *)
{
    static char text[80];
    char spec[200];
    if (!g_api->ctx || !g_api->ctx->media_source(U ? "DSK1" : "DSK0", spec, sizeof spec)) return nullptr;
    int p = 0;
    text[0] = 0;
    str_add(text, sizeof text, &p, base_name(spec));
    if (g_file_ro[U] || g_wp[U]) str_add(text, sizeof text, &p, " (write protected)");
    return text;
}

// ---- saves
// "Save battery RAM now": every owner that is there, a save that did not load too (msxapp nv_keep: the person chose it); the answer says when there was nothing to write
int nv_save_op(CoreCtx *, const OpArgs &, OpOut &o)
{
    if (!ensure_app()) return again(o, "No register window or file service", OPE_FAILED);
    unsigned written = 0;
    if (msxapp::nv_save(&g_app, 7, o.msg, o.msglen, true, &written)) return OPE_FAILED;
    g_nv_told = false;
    int p = 0;
    str_add(o.msg, o.msglen, &p, written ? "Battery RAM saved"
                                 : !g_home[0] ? "Not started from a .cor: no folder for the saves"
                                 : !g_app.nv_valid ? "Nothing to save yet: no machine is loaded"
                                 : "Nothing to save: this machine and its cartridges have no battery RAM");
    return OPE_OK;
}
int nv_autosave_op(CoreCtx *, const OpArgs &a, OpOut &) { g_autosave = a.i(0) != 0; return OPE_OK; }

// The autosave at the menu's opening: a failure is a notice (the person did not ask for an action that could stop); it does not count as told (nv_flush) and is retried at the next flush
void autosave()
{
    if (!g_app_ready || !msxapp::nv_pending(&g_app)) return;
    char why[160];
    if (msxapp::nv_save(&g_app, msxnv::dirty(g_nvregs), why, sizeof why) == 0) {
        g_nv_told = false;
        return;
    }
    char t[200];
    int p = 0;
    str_add(t, sizeof t, &p, "Battery RAM not saved: ");
    str_add(t, sizeof t, &p, why);
    g_api->ctx->notice(t, false);
}

// ---- the poll (5 ms, also while the menu freezes the machine): the base's media engine, the read-only follower, the autosave at the menu's opening.
// media.poll is the base's whole engine (engines.cc engines_poll): the sector mailbox, the idle sync, the mouse, and the USB keyboard's key events (rawkeys_pace), which go into the machine.
// The base runs it from its service poll, which stops while the menu is open (run.cc open_menu: ctx.frozen first); this poll runs on (when_frozen) because msx_secbuf writes its pages back
// through the mailbox on msx_free, frozen or not. So with the menu open (CTX_FROZEN or CTX_MENU_OPEN) it calls media.poll only while DISK STATUS b0 (a sector still to write) or MBOX b0 (a
// request waits) is set, and not in the poll that takes freeze_start's mark: the base calls rawkeys_menu(open) right after that hook, without the core lock, and at the close rawkeys_menu(close)
// runs while ctx.frozen is still set (media review G3). The drain can still turn a key pressed in the menu meanwhile into a key of the machine: the base has no operation for the mailbox alone.
bool disk_wants_poll() { return msxdisk::dirty(g_dkregs) || (g_dkregs.rd(g_dkregs.ctx, DRV_disk_mbox_ADDR - DRV_disk_ADDR) & 1); }

int poll_op(CoreCtx *, const OpArgs &, OpOut &o)
{
    if (!g_api->io || !g_api->ops || !g_api->ctx) return OPE_OK;
    const bool menu = (g_api->ctx->state() & (CTX_FROZEN | CTX_MENU_OPEN)) != 0;
    const bool fresh = g_freeze;                   // freeze_start ran since the last poll
    bool more = false;
    for (int i = 0; i < 8 && !(menu && (fresh || !disk_wants_poll())); i++) {   // a disk is read sector after sector: ask again while there was work, a few times
        more = poll_once();
        if (!more) break;
    }
    o.more = more;
    follow_ro();
    if (fresh) {
        g_freeze = false;
        if (g_autosave && !g_loading && (g_api->ctx->state() & CTX_FROZEN)) autosave();
    }
    return OPE_OK;
}

const ArgSpec system_arg[] = { ARG_INT("value", SYS_PAL, SYS_PAL60) };
const ArgSpec pick_args[] = { ARG_INT("index", 0, 100000), ARG_STRING("answer", 12) };
const ArgSpec cart_insert_args[] = { ARG_PATH("path"), ARG_INT("slot", 0, 1) };
const ArgSpec slot_arg[] = { ARG_INT("slot", 0, 1) };
const ArgSpec mapper_args[] = { ARG_INT("phase", 0, 1), ARG_STRING("answer", 12) };
const ArgSpec value_arg[] = { ARG_INT("value", 0, 7) };
const ArgSpec disk_mount_args[] = { ARG_PATH("path"), ARG_INT("unit", 0, 1), ARG_INT("reset", 0, 1) };
const ArgSpec unit_arg[] = { ARG_INT("unit", 0, 1) };
const ArgSpec disk_create_args[] = { ARG_STRING("name", 64), ARG_INT("kb", 360, 720) };
const LibOpDecl ops[] = {
    { "msx.save", nullptr, 0, save },
    { "msx.set_system", system_arg, 1, set_system_op },
    { "msx.pick", pick_args, 2, pick_op },
    { "msx.cart_insert", cart_insert_args, 2, cart_insert_op },
    { "msx.cart_eject", slot_arg, 1, cart_eject_op },
    { "msx.cart_mapper_1", nullptr, 0, mapper_ask_op<0> },
    { "msx.cart_mapper_2", nullptr, 0, mapper_ask_op<1> },
    { "msx.cart_mapper", mapper_args, 2, mapper_op },
    { "msx.slot_type_1", value_arg, 1, slot_type_op<0> },
    { "msx.slot_type_2", value_arg, 1, slot_type_op<1> },
    { "msx.disk_mount", disk_mount_args, 3, disk_mount_op },
    { "msx.disk_eject", unit_arg, 1, disk_eject_op },
    { "msx.disk_wp_a", value_arg, 1, disk_wp_op<0> },
    { "msx.disk_wp_b", value_arg, 1, disk_wp_op<1> },
    { "msx.disk_create", disk_create_args, 2, disk_create_op },
    { "msx.nv_save", nullptr, 0, nv_save_op },
    { "msx.nv_autosave", value_arg, 1, nv_autosave_op },
    { "msx.poll", nullptr, 0, poll_op },
};
const LibStateDecl states[] = {
    { "msx.frames", frames }, { "msx.machine", machine_state }, { "msx.machines", machines_state }, { "msx.status", status_state },
    { "msx.cart1", cart_state<0> }, { "msx.cart2", cart_state<1> }, { "msx.mapper1", mapper_state<0> }, { "msx.mapper2", mapper_state<1> },
    { "msx.disk_a", disk_state<0> }, { "msx.disk_b", disk_state<1> }, { "msx.disk_suggest", disk_suggest },
};

// The table reaches the member freeze_start; the base calls what it finds set (hookhost.cc reaches()). No warm_reset (the base's Reset is the hold and release above), no menu_closed.
const CoreHooks hooks = { offsetof(CoreHooks, freeze_start) + sizeof(void (*)(void)), hook_init, hook_release, 0, hook_cold_start, hook_media_flush, hook_media_pending, hook_start,
                          0, 0, hook_slot_spec, hook_slot_mount, hook_slot_eject, 0, 0, hook_freeze_start };
const LibExportDecl exports[] = { { "corehooks", 1, &hooks, (uint32_t)(offsetof(CoreHooks, freeze_start) + sizeof(void (*)(void))) } };

}  // namespace

#ifndef LIBSLOT_msxkbd
extern "C" void msx_test_set_kbd(const MsxkbdApi *k) { g_test_kbd = k; }     // host tests only: the build of the app has the slot of the export
#endif

extern "C" int msx_register(const LibApi *api, LibRecord *out)
{
    if (api->abi_major != U2A_ABI_MAJOR) {
        return 1;
    }
    g_api = api;
    out->ops = ops;
    out->nops = (int)(sizeof ops / sizeof ops[0]);
    out->states = states;
    out->nstates = (int)(sizeof states / sizeof states[0]);
    out->export_list = exports;
    out->nexport_list = 1;
    out->poll.op = "msx.poll";
    out->poll.period_ms = 5;
    out->poll.when_frozen = true;
    return 0;
}
