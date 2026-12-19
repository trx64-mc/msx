// SPDX-License-Identifier: GPL-3.0-or-later
// Made from the example core's file (cores/example/app/lib/example.cc). Owned by this core, yours to change; it is not part of the host contract.
// What this file fixes: a picture of W x H = 576 x 576 RGB565 pixels, rows of W x 2 bytes packed (the host's stride, the same numbers as app/desc.toml [video] w and h
// and the frame writer's COLS and ROWS).
//
// The code of the MSX core (the library `msx` of app/sdk.toml, the hooks desc.toml names): the core hooks, four operations and three states.
//   init, release    hold the machine and let it go (CTRL b0): the base's Reset and Restart Core hold and release with these two calls. release loads the machine
//                    chosen (lib/msxapp.cc: ROMs by name, the packs, msxload) while the machine is held, then lets it go; a machine that cannot be loaded stays held
//                    and the reason is the hook's message and the state msx.status
//   msx.pick         a row of the F5 list of all 252 machines (menu.toml, state msx.machines): choose it and reset the machine; one of the other core's is refused
//                    with the sentence of 9.4 and changes nothing
//   start            the "Video system" in force once more at the start (the hooks below say why)
//   msx.save     the picture on the screen as a BMP file shot_NNN.bmp in the core's folder (cores/msx/ beside the .cor, on the USB stick
//                    or the SD card it was started from): file access through the base (svc fs), the frame buffer through the DDR2 window (svc io)
//   msx.set_system  the setting "Video system": the System Mode of the host's outputs and the 60 Hz raster (VMODE b0)
//   msx.frames   the frame counter of the gateware (INFO, 0x0A8): it rises while the picture runs and stands while the menu has it frozen
// Both are reachable over the network as every operation of the app is (the base's REST service: GET /v1/state, POST /v1/ops).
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

// one file stays open: a ROM is read in pieces, the next piece is the next call
SvcFile *g_rom;
char g_rom_path[240];
uint64_t g_rom_size;

void rom_close()
{
    if (g_rom) g_api->fs->close(g_rom);
    g_rom = nullptr;
    g_rom_path[0] = 0;
}

bool env_stat(void *, const char *path, uint64_t *size)
{
    bool dir = false;
    uint64_t sz = 0;
    if (!g_api->fs->stat(path, &sz, &dir) || dir) return false;
    *size = sz;
    return true;
}

uint32_t env_read(void *, const char *path, uint64_t off, uint8_t *dst, uint32_t len)
{
    if (!g_rom || strcmp(g_rom_path, path) != 0) {
        rom_close();
        if (strlen(path) >= sizeof g_rom_path) return 0;
        g_rom = g_api->fs->open(path, false);
        if (!g_rom) return 0;
        strcpy(g_rom_path, path);
        g_rom_size = g_api->fs->fsize(g_rom);
    }
    if (off >= g_rom_size) return 0;
    const uint64_t left = g_rom_size - off;
    const uint32_t n = left < len ? (uint32_t)left : len;
    return n && g_api->fs->read(g_rom, off, dst, n) ? n : 0;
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
    msxapp::init(&g_app, env);
    g_app_ready = true;
    return true;
}

uint32_t chosen()
{
    if (g_sel == 0xFFFFFFFFu) g_sel = msxapp::selected(&g_app);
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

const ArgSpec system_arg[] = { ARG_INT("value", SYS_PAL, SYS_PAL60) };
const ArgSpec pick_args[] = { ARG_INT("index", 0, 100000), ARG_STRING("answer", 12) };
const LibOpDecl ops[] = { { "msx.save", nullptr, 0, save }, { "msx.set_system", system_arg, 1, set_system_op }, { "msx.pick", pick_args, 2, pick_op } };
const LibStateDecl states[] = { { "msx.frames", frames }, { "msx.machine", machine_state }, { "msx.machines", machines_state }, { "msx.status", status_state } };

// ---- the core hooks (core_hooks.h; their meaning is MultiCore's coreapp/src/desc.h, CoreDesc::init and release)
// init holds the machine, release lets it go. The base's Reset (the task "Reset", machine.cold_reset) is init, the reset-time settings, reset_ms of
// desc.toml, release. Restart Core (machine.restart) is the cold_start hook when a core has one (this one has none), then init, the ROMs, every
// setting, reset_ms, release (MultiCore coreapp/src/boot.cc, boot_restart and reload). A start is init, every setting, release, then start. With
// hooks that do nothing neither entry resets the machine (audit A34). The hold is CTRL b0, which holds the picture's raster and frame counter in
// reset (msx_video.v); the other bits of CTRL stay as they are.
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

// release: load the machine that was chosen while the machine is held (CTRL b0), then let it go. A machine that cannot be loaded is not released: the reason is the hook's message (the
// base shows it) and the state msx.status, and the machine stays held until another one is chosen (msx.pick) or the core is reset.
int hook_release(char *msg, int msglen)
{
    if (!ensure_app()) {
        int p = 0;
        str_add(msg, msglen, &p, "No file service: the machine cannot be loaded");
        return 1;
    }
    g_sel = 0xFFFFFFFFu;                    // the choice is read again: a reset after msx.pick, or a changed machine.sel
    const uint32_t ix = chosen();
    msxload::Bus bus;
    memset(&bus, 0, sizeof bus);
    bus.ld = bus_ld;
    bus.ctrl_get = bus_ctrl_get;
    bus.ctrl_set = bus_ctrl_set;
    bus.status = bus_status;
    bus.inval = bus_inval;
    bus.now_ms = bus_now;
    bus.delay_ms = bus_delay;
    msxload::Mem mem = { nullptr, mem_write };
    const int r = msxapp::load(&g_app, ix, bus, mem, msg, msglen);
    rom_close();
    if (r) {
        char keep[200];
        int p = 0;
        str_add(keep, sizeof keep, &p, msg);
        ctrl_hold(true, msg, msglen);       // whatever failed, nothing runs: b0 stays set (msxload sets it; the failures before it touch nothing)
        p = 0;
        str_add(msg, msglen, &p, keep);
        g_api->ctx->notice(msg, false);
        return 1;
    }
    const MsxkbdApi *k = kbd_api();
    if (k && k->release_all) k->release_all();
    kbd_machine(ix);
    return ctrl_hold(false, msg, msglen);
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

// The table reaches the member start (`size` and the size of the export end before menu_closed): the base calls init, release and start and no
// member after them.
const CoreHooks hooks = { offsetof(CoreHooks, menu_closed), hook_init, hook_release, 0, 0, 0, 0, hook_start };
const LibExportDecl exports[] = { { "corehooks", 1, &hooks, (uint32_t)offsetof(CoreHooks, menu_closed) } };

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
    out->nops = 3;
    out->states = states;
    out->nstates = 4;
    out->export_list = exports;
    out->nexport_list = 1;
    return 0;
}
