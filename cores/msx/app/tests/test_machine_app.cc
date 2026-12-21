// SPDX-License-Identifier: GPL-3.0-or-later
// Host test of what the app does with a machine (app/lib/msxapp.cc and the hooks of app/lib/msx.cc; docs/specs/msx-architecture.md 4.2 under B, 4.4, 9.4, 9.5). Run from the repository root
// (ci/lint.sh does): the C-BIOS ROMs are read from cores/msx/app/data. No simulator: the equivalence of the load with memory_upload is the bench sim/loader/.
//   M1  every one of the 252 machines loads in its own bitstream (ROM files stood in for): no ERR_DEVICE_MISSING, no other error; the bitstream of a machine is its generation's
//   M2  every machine of the other core is refused by the app with the sentence of 9.4 before anything of the machine is touched; no machine of msx1 has a TC8566AF (the one device the
//       bitstreams' copies differ in, msxload.cc dev_slots)
//   M3  ROM lookup by name: the core's roms/ first, then the other core's (4.4); a missing ROM is named with its file name and SHA1 and nothing is loaded
//   M4  the choice: kept in machine.sel, read back; a stale id or a machine of the other core gives the default; a machine of the other core cannot be chosen
//   M5  the F5 list: one row for each of the 252, the other core's marked, the chosen one marked, nothing cut
//   M6  the hooks on a real folder: init holds and writes the status word (zeros, committed) once; release loads C-BIOS MSX1 (its bytes are in system memory above 0x01000000, the keyboard
//       library has the machine's layout and character table, CTRL b0 and b2 clear) and a machine whose ROM is missing stays held with the reason
//   M7  msx.pick refuses the other core's machine with the sentence and stores nothing
//   M8  cartridges (media plan 3.2 M4): a generated ROM with its CRC in a test database (database hit), the override, the guess, a firmware ROM that is missing refused naming file and
//       SHA1, more than 8 MiB refused, the spec round trip, D3 (same: no load; machine / cartridge / type / mapper changed: load; force), the saves (paths, order inside the load, a failed
//       save retried), a slot the machine does not have, stepped = one-shot. Media review: the slot's own type again changes nothing (B1), a spec that does not fit is refused (nit 5),
//       the unknown mapper of slot 2 is named for slot 2 (nit 6), a save that is there and did not load is written over only by the task (G2)
//   M9  the drives of the loaded machine (msxapp::drives = msx_config.fdd[1:0]): known after every good load of the 252 and not 0 exactly when the machine has a controller, never drive B
//       alone; C-BIOS has none and says "set Slot 1 to FDC", Slot 1 = FDC gives it drive A, a one-drive machine lacks drive B; nothing is known before a load or after a failed one
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "libapi.h"
#include "libfmt.h"
#include "core_hooks.h"
#include "drvtab.h"
#include "msxapp.h"
#include "msxkbd.h"

extern "C" int msx_register(const LibApi *api, LibRecord *out);
extern "C" void msx_test_set_kbd(const MsxkbdApi *k);

static int fails;
#define CHECK(c) do { const bool ok_ = (c); if (!ok_) printf("FAIL line %d: %s\n", __LINE__, #c); fails += !ok_; } while (0)
#define SHOW(c) do { const bool ok_ = (c); printf("%s line %d: %s\n", ok_ ? "ok  " : "FAIL", __LINE__, #c); fails += !ok_; } while (0)

using namespace msxload;

// ---- the register bus as msxload sees it, with the status the gateware gives: b3 rises while the load hold is set (after a few reads) and falls when it is cleared
struct Rec {
    uint8_t ctrl = 0;
    int polls = 0, touched = 0, inval = 0;
    uint32_t ms = 0;
    uint64_t written = 0;
};
static void r_ld(void *c, uint32_t, uint8_t) { ((Rec *)c)->touched++; }
static uint8_t r_get(void *c) { return ((Rec *)c)->ctrl; }
static void r_set(void *c, uint8_t v) { Rec *r = (Rec *)c; r->ctrl = v; r->touched++; r->polls = 0; }
static uint8_t r_status(void *c)
{
    Rec *r = (Rec *)c;
    r->polls++;
    return (r->ctrl & CTRL_LOAD_HOLD) && r->polls > 2 ? STATUS_LOAD_DONE : 0;
}
static void r_inval(void *c) { ((Rec *)c)->inval++; }
static uint32_t r_now(void *c) { return ((Rec *)c)->ms; }
static void r_delay(void *c, uint32_t ms) { ((Rec *)c)->ms += ms; }
static void m_write(void *c, uint32_t, const uint8_t *, uint32_t n) { ((Rec *)c)->written += n; }
static Bus bus_of(Rec *r) { return Bus{ r, r_ld, r_get, r_set, r_status, r_inval, r_now, r_delay }; }

// ---- files: stood in (every <home>/roms/<name> exists, 512 KiB of zeros), or the host's
struct Fake {
    std::map<std::string, std::string> saved;
    std::vector<std::string> real;              // files that exist in the other mode
    bool stand_in = true;
    uint32_t size = 512u << 10;                 // the stand-in ROM: a machine whose definition needs a bigger file is tried again with a bigger one
    std::string home = "/h/msx", other = "/h/msx2";
    std::set<std::string> hide;                 // ROM file names (in roms/) that are not there although the stand-in is on
};
static bool hidden(const Fake *f, const std::string &p)
{
    for (const std::string &h : f->hide) if (p.size() >= h.size() && p.compare(p.size() - h.size(), h.size(), h) == 0 && p[p.size() - h.size() - 1] == '/') return true;
    return false;
}
static bool f_stat(void *c, const char *path, uint64_t *size)
{
    Fake *f = (Fake *)c;
    const std::string p = path;
    if (f->saved.count(p)) { *size = f->saved[p].size(); return true; }
    if (f->stand_in && p.find("/roms/") != std::string::npos && !hidden(f, p)) { *size = f->size; return true; }
    return false;
}
static uint32_t f_read(void *c, const char *path, uint64_t off, uint8_t *dst, uint32_t len)
{
    Fake *f = (Fake *)c;
    const std::string p = path;
    if (f->saved.count(p)) {
        const std::string &s = f->saved[p];
        if (off >= s.size()) return 0;
        const uint32_t n = (uint32_t)std::min<uint64_t>(len, s.size() - off);
        memcpy(dst, s.data() + off, n);
        return n;
    }
    if (f->stand_in && p.find("/roms/") != std::string::npos) { memset(dst, 0, len); return len; }
    return 0;
}
static bool f_save(void *c, const char *path, const uint8_t *p, uint32_t n) { ((Fake *)c)->saved[path] = std::string((const char *)p, n); return true; }

static const char *cfg_name_of(const RomCfg *c, uint32_t n, uint8_t id)
{
    for (uint32_t i = 0; i < n; i++) if (c[i].id == id) return c[i].name;
    return "?";
}
static msxapp::App app;
static msxapp::Env env_of(Fake *f, int bs) { return msxapp::Env{ f, f_stat, f_read, f_save, f->home.c_str(), f->other.c_str(), bs }; }

// ---- the base, as far as the library uses it (M6, M7)
struct SvcFile { FILE *f; uint64_t size; };
static uint8_t regs[0x10000];
static std::vector<uint8_t> ddr(0x03000000);
static int sw_commits, ctrl_polls;
static std::string notice_text;
static uint32_t off(uint32_t addr) { return addr - DRV_ident_ADDR; }
static uint8_t io_rd(uint32_t r)
{
    if (r == off(DRV_machine_status_ADDR)) {
        ctrl_polls++;
        return (regs[off(DRV_machine_ctrl_ADDR)] & 4) && ctrl_polls > 2 ? 8 : 0;      // STATUS b3 follows the load hold
    }
    return r < sizeof regs ? regs[r] : 0;
}
static std::vector<std::pair<uint32_t, uint8_t>> sw_writes;
static void io_wr(uint32_t r, uint8_t v)
{
    if (r == off(DRV_machine_ctrl_ADDR)) ctrl_polls = 0;
    if (r >= off(DRV_status_word_w0_ADDR) && r < off(DRV_status_word_w0_ADDR) + 16) sw_writes.push_back({ r - off(DRV_status_word_w0_ADDR), v });
    if (r == off(DRV_status_word_commit_ADDR)) sw_commits++;
    if (r < sizeof regs) regs[r] = v;
}
static void io_ddr_write(uint32_t o, const void *p, uint32_t n)
{
    if ((uint64_t)o + n <= ddr.size()) memcpy(ddr.data() + o, p, n);
}
static std::string tmp_root;
static bool ctx_core_folder(const char *sub, char *out, int n)
{
    const std::string p = tmp_root + "/msx" + (sub ? std::string("/") + sub : "");
    if ((int)p.size() >= n) return false;
    strcpy(out, p.c_str());
    return true;
}
static bool ctx_notice(const char *t, bool) { notice_text = t; return true; }
static bool fs_stat(const char *path, uint64_t *size, bool *dir)
{
    struct stat st;
    if (::stat(path, &st) != 0) return false;
    *size = (uint64_t)st.st_size;
    *dir = S_ISDIR(st.st_mode);
    return true;
}
static SvcFile *fs_open(const char *path, bool) { FILE *f = fopen(path, "rb"); if (!f) return nullptr; fseek(f, 0, SEEK_END); SvcFile *s = new SvcFile{ f, (uint64_t)ftell(f) }; return s; }
static bool fs_read(SvcFile *s, uint64_t o, void *buf, uint32_t len) { return fseek(s->f, (long)o, SEEK_SET) == 0 && fread(buf, 1, len, s->f) == len; }
static uint64_t fs_fsize(SvcFile *s) { return s->size; }
static void fs_close(SvcFile *s) { fclose(s->f); delete s; }
static bool fs_save(const char *path, const void *buf, uint32_t len) { FILE *f = fopen(path, "wb"); if (!f) return false; fwrite(buf, 1, len, f); fclose(f); return true; }
static uint32_t sys_ms() { static uint32_t t; return t += 1; }
static void sys_sleep(uint32_t) {}
static int ops_calls;
static int ops_call(const char *, const OpIn *, int, OpResult *r) { ops_calls++; r->code = 0; return 0; }

static int kbd_layout = -1;
static uint32_t kbd_n;
static const uint8_t *kbd_chars;
static int kbd_released;
static void kbd_set(uint8_t layout, const uint8_t *chars, uint32_t n) { kbd_layout = layout; kbd_chars = chars; kbd_n = n; }
static void kbd_rel() { kbd_released++; }

static void mkdirs(const std::string &p) { std::string cmd = "mkdir -p '" + p + "'"; if (system(cmd.c_str())) printf("mkdir failed\n"); }
static bool contains(const std::vector<uint8_t> &mem, uint32_t from, uint32_t to, const uint8_t *pat, uint32_t n)
{
    for (uint32_t i = from; i + n <= to; i++) if (memcmp(mem.data() + i, pat, n) == 0) return true;
    return false;
}

int main()
{
    const uint32_t NM = msxpack::machine_count();
    SHOW(NM == 252);

    // M1, M2
    uint32_t own[3] = { 0, 0, 0 }, tc[3] = { 0, 0, 0 }, refused_in_other = 0, bad = 0, wrong_gen = 0;
    uint32_t drv[3][4] = {};                    // M9: machines of each bitstream by their drive mask (msxapp::drives)
    uint32_t one_drive[3] = { NM, NM, NM }, two_drives[3] = { NM, NM, NM };
    for (int bs = BS_MSX1; bs <= BS_MSX2; bs++) {
        Fake f;
        msxapp::init(&app, env_of(&f, bs));
        for (uint32_t i = 0; i < NM; i++) {
            msxpack::MachineInfo mi;
            msxpack::machine_info(i, &mi);
            wrong_gen += mi.bitstream != (mi.generation == 1 ? 1 : 2);
            Rec r;
            const Bus bus = bus_of(&r);
            const Mem mem = { &r, m_write };
            char msg[240] = "";
            int rc = 1;
            for (f.size = 512u << 10; f.size <= (2u << 20); f.size *= 2) {
                r = Rec();
                rc = msxapp::load(&app, i, bus, mem, msg, sizeof msg);
                if (rc == 0 || !strstr(msg, "its definition needs")) break;
            }
            if (mi.bitstream == bs) {
                own[bs]++;
                if (rc != 0) { bad++; printf("  machine %u (%s) in bitstream %d: %s\n", i, mi.id, bs, msg); }
                else if ((r.ctrl & 1) == 0 || (r.ctrl & 4) != 0 || r.inval != 1) { bad++; printf("  machine %u: ctrl %02x inval %d\n", i, r.ctrl, r.inval); }
                for (int k = 0; k < 3; k++) {
                    const bool tcd = app.result.t.dev[id::DEV_TC8566AF][k].enable;
                    tc[bs] += tcd;
                    if (tcd && bs == BS_MSX1) { bad++; printf("  machine %u of msx1 has a TC8566AF\n", i); }
                }
                // M9: the drive mask is there after a good load, and it is not 0 exactly when the machine has a controller at the one FDC position (msxload.cc fdc_pos)
                const int d = msxapp::drives(&app);
                const bool fdc = app.result.t.dev[id::DEV_WD2793][0].enable || app.result.t.dev[id::DEV_TC8566AF][0].enable;
                if (rc == 0 && (d < 0 || (d != 0) != fdc)) { bad++; printf("  machine %u (%s): drives %d, controller %d\n", i, mi.id, d, fdc); }
                if (rc == 0 && d >= 0) {
                    drv[bs][d]++;
                    if (d == 1 && one_drive[bs] == NM) one_drive[bs] = i;
                    if (d == 3 && two_drives[bs] == NM) two_drives[bs] = i;
                }
            } else {
                const bool ok = rc != 0 && strstr(msg, "runs in the core") != nullptr && r.touched == 0;
                if (!ok) { bad++; printf("  machine %u of the other core: rc %d \"%s\" touched %d\n", i, rc, msg, r.touched); }
                refused_in_other += ok;
            }
        }
    }
    SHOW(bad == 0 && wrong_gen == 0);
    SHOW(own[1] == 131 && own[2] == 121 && refused_in_other == 131 + 121);
    printf("     machines with a TC8566AF copy: msx1 %u, msx2 %u (the two bitstreams' device copies differ in that device only)\n", tc[1], tc[2]);
    printf("     drives (none / A only / B only / A and B): msx1 %u %u %u %u, msx2 %u %u %u %u\n", drv[1][0], drv[1][1], drv[1][2], drv[1][3], drv[2][0], drv[2][1], drv[2][2], drv[2][3]);
    SHOW(drv[1][2] == 0 && drv[2][2] == 0 && drv[1][0] + drv[1][1] + drv[1][3] == 131 && drv[2][0] + drv[2][1] + drv[2][3] == 121);

    // keyboards: a machine with a keyboard layout hands the library its character table
    {
        uint32_t with_layout = 0, with_chars = 0;
        for (uint32_t i = 0; i < NM; i++) {
            msxpack::MachineInfo mi;
            msxpack::machine_info(i, &mi);
            const uint8_t *ch = nullptr;
            uint32_t n = 0;
            const bool has = msxpack::machine_chars(i, &ch, &n);
            with_layout += mi.keyboard != 0;
            with_chars += has && ch && n >= 2 && n % 2 == 0;
        }
        printf("     keyboard layout given: %u machines, character table: %u\n", with_layout, with_chars);
        SHOW(with_layout > 0 && with_chars > 0);
    }

    // M3 lookup by name, the other core's folder, the missing file named with its SHA1
    {
        Fake f;
        f.stand_in = false;
        f.saved["/h/msx/roms/cbios_main_msx1.rom"] = std::string(32768, 'a');
        f.saved["/h/msx2/roms/cbios_logo_msx1.rom"] = std::string(16384, 'b');
        msxapp::init(&app, env_of(&f, BS_MSX1));
        const uint32_t def = msxapp::default_index(&app);
        msxpack::MachineInfo mi;
        msxpack::machine_info(def, &mi);
        SHOW(mi.builtin && mi.bitstream == 1 && !strcmp(mi.id, "C-BIOS/MSX - C-BIOS"));
        Rec r;
        char msg[240] = "";
        int rc = msxapp::load(&app, def, bus_of(&r), Mem{ &r, m_write }, msg, sizeof msg);
        printf("     %s\n", msg);
        SHOW(rc == 0 || strstr(msg, "missing") != nullptr);
        // the Sony HB-10's BIOS is in no folder: named with its openMSX file name and its SHA1, nothing touched
        uint32_t hb = NM;
        for (uint32_t i = 0; i < NM; i++) { msxpack::MachineInfo m; msxpack::machine_info(i, &m); if (!strcmp(m.id, "Sony/Sony_HB-10")) hb = i; }
        SHOW(hb < NM);
        Rec r2;
        msg[0] = 0;
        rc = msxapp::load(&app, hb, bus_of(&r2), Mem{ &r2, m_write }, msg, sizeof msg);
        printf("     %s\n", msg);
        SHOW(rc != 0 && strstr(msg, "missing") && strstr(msg, "SHA1 ") && r2.touched == 0 && r2.written == 0);
        // the file of the other core's folder is found: the same ROM set serves both cores
        f.saved["/h/msx2/roms/cbios_main_msx1.rom"] = std::string(32768, 'c');
        f.saved.erase("/h/msx/roms/cbios_main_msx1.rom");
        msxapp::init(&app, env_of(&f, BS_MSX1));
        msg[0] = 0;
        Rec r3;
        rc = msxapp::load(&app, def, bus_of(&r3), Mem{ &r3, m_write }, msg, sizeof msg);
        printf("     %s\n", msg);
        SHOW(strstr(msg, "cbios_main_msx1.rom") == nullptr);
    }

    // M4 the choice
    {
        Fake f;
        msxapp::init(&app, env_of(&f, BS_MSX2));
        const uint32_t d2 = msxapp::default_index(&app);
        msxpack::MachineInfo mi;
        msxpack::machine_info(d2, &mi);
        SHOW(mi.builtin && mi.bitstream == 2);
        char msg[240] = "";
        SHOW(msxapp::selected(&app) == d2);
        uint32_t other1 = 0, mine = d2;
        for (uint32_t i = 0; i < NM; i++) { msxpack::MachineInfo m; msxpack::machine_info(i, &m); if (m.bitstream == 1 && !other1) other1 = i; if (m.bitstream == 2 && i != d2 && mine == d2 && !m.builtin) mine = i; }
        SHOW(!msxapp::select(&app, other1, msg, sizeof msg) && strstr(msg, "runs in the core MSX. Return to the host menu and start that core."));
        SHOW(f.saved.empty());
        SHOW(!msxapp::select(&app, NM, msg, sizeof msg));
        SHOW(msxapp::select(&app, mine, msg, sizeof msg) && msxapp::selected(&app) == mine);
        f.saved["/h/msx/machine.sel"] = "Nobody/Nothing\n";
        SHOW(msxapp::selected(&app) == d2);
        msxpack::MachineInfo m1;
        msxpack::machine_info(other1, &m1);
        f.saved["/h/msx/machine.sel"] = std::string(m1.id) + "\n";
        SHOW(msxapp::selected(&app) == d2);
    }

    // M5 the list
    {
        Fake f;
        msxapp::init(&app, env_of(&f, BS_MSX1));
        const uint32_t cur = msxapp::default_index(&app);
        const char *rows = msxapp::list_rows(&app, cur);
        uint32_t n = 0, other = 0, cyan = 0, disabled_lines = 0;
        bool order = true;
        for (const char *p = rows; *p;) {
            const char *e = strchr(p, '\n');
            if (!e) { order = false; break; }
            std::string line(p, e - p);
            order = order && strtoul(line.c_str(), nullptr, 10) == n;
            n++;
            other += line.find("core MSX2") != std::string::npos;
            cyan += line.find("\tcyan") != std::string::npos;
            disabled_lines += line.find("\tdisabled\tRuns in the core MSX2.") != std::string::npos;
            p = e + 1;
        }
        SHOW(n == NM && order && other == 121 && disabled_lines == 121 && cyan == 1);
        printf("     rows %zu bytes of %d\n", strlen(rows), msxapp::ROWS_BYTES);
    }

    // M6, M7: the hooks on a real folder
    {
        char tpl[] = "/tmp/msxapp_XXXXXX";
        if (!mkdtemp(tpl)) { printf("FAIL mkdtemp\n"); return 1; }
        tmp_root = tpl;
        mkdirs(tmp_root + "/msx/roms");
        mkdirs(tmp_root + "/msx2");
        const std::string src = "cores/msx/app/data/msx_mister/tools/CreateMSXpack/ROM/cbios/";
        for (const char *n : { "cbios_main_msx1.rom", "cbios_logo_msx1.rom" }) {
            const std::string cmd = "cp '" + src + n + "' '" + tmp_root + "/msx/roms/" + n + "'";
            if (system(cmd.c_str())) { printf("FAIL cp %s\n", n); return 1; }
        }
        SvcIo io;
        SvcSys sys;
        SvcFs fs;
        SvcCtx ctx;
        SvcOps ops;
        LibApi api;
        memset(&io, 0, sizeof io); memset(&sys, 0, sizeof sys); memset(&fs, 0, sizeof fs); memset(&ctx, 0, sizeof ctx); memset(&ops, 0, sizeof ops); memset(&api, 0, sizeof api);
        io.size = sizeof io; io.rd = io_rd; io.wr = io_wr; io.ddr_write = io_ddr_write;
        sys.size = sizeof sys; sys.ms = sys_ms; sys.sleep_ms = sys_sleep;
        fs.size = sizeof fs; fs.stat = fs_stat; fs.open = fs_open; fs.read = fs_read; fs.fsize = fs_fsize; fs.close = fs_close; fs.save = fs_save;
        ctx.size = sizeof ctx; ctx.core_folder = ctx_core_folder; ctx.notice = ctx_notice;
        ops.size = sizeof ops; ops.call = ops_call;
        api.struct_size = sizeof api; api.abi_major = U2A_ABI_MAJOR; api.abi_minor = U2A_BASE_MINOR;
        api.io = &io; api.sys = &sys; api.fs = &fs; api.ctx = &ctx; api.ops = &ops;
        regs[off(DRV_machine_variant_ADDR)] = 1;
        static LibRecord rec;
        SHOW(msx_register(&api, &rec) == 0);
        static MsxkbdApi kapi = { sizeof(MsxkbdApi), kbd_set, kbd_rel };
        msx_test_set_kbd(&kapi);
        const CoreHooks *h = (const CoreHooks *)rec.export_list[0].table;
        char msg[240] = "";
        const uint32_t ctrl = off(DRV_machine_ctrl_ADDR);
        SHOW(h->init(msg, sizeof msg) == 0 && regs[ctrl] == 1);
        SHOW(sw_commits == 1 && sw_writes.size() == 16);
        bool zeros = true;
        for (auto &w : sw_writes) zeros = zeros && w.second == 0;
        SHOW(zeros);
        SHOW(h->init(msg, sizeof msg) == 0 && sw_commits == 1);               // once per start of the app

        // C-BIOS MSX1: loaded from the folder, then released
        const int rr = h->release(msg, sizeof msg);
        printf("     release: %d \"%s\"\n", rr, msg);
        SHOW(rr == 0 && (regs[ctrl] & 5) == 0);
        std::vector<uint8_t> bios(32768);
        FILE *bf = fopen((src + "cbios_main_msx1.rom").c_str(), "rb");
        const size_t got = bf ? fread(bios.data(), 1, 32768, bf) : 0;
        if (bf) fclose(bf);
        SHOW(got == 32768 && contains(ddr, 0x01000000, 0x01000000 + 0x01000000, bios.data() + 0x4000, 64));   // the BIOS's second half is in system memory
        SHOW(kbd_released == 1 && kbd_layout != -1);
        const char *st = nullptr;
        bool has_machine = false, has_machines = false;
        for (int i = 0; i < rec.nstates; i++) {                                // by name: test_msx.cc L1 owns the whole list
            if (!strcmp(rec.states[i].name, "msx.status")) st = rec.states[i].get(nullptr);
            has_machine = has_machine || !strcmp(rec.states[i].name, "msx.machine");
            has_machines = has_machines || !strcmp(rec.states[i].name, "msx.machines");
        }
        SHOW(has_machine && has_machines);
        SHOW(st && strstr(st, "Loaded C-BIOS"));

        // a machine whose ROM is not there: stays held with the reason (M7: the pick of the other core's machine says so and stores nothing)
        uint32_t hb = NM, other = NM;
        for (uint32_t i = 0; i < NM; i++) {
            msxpack::MachineInfo m;
            msxpack::machine_info(i, &m);
            if (!strcmp(m.id, "Sony/Sony_HB-10")) hb = i;
            if (m.bitstream == 2 && other == NM) other = i;
        }
        const LibOpDecl *pick = nullptr;
        for (int i = 0; i < rec.nops; i++) if (!strcmp(rec.ops[i].name, "msx.pick")) pick = &rec.ops[i];
        SHOW(pick != nullptr);
        auto call_pick = [&](uint32_t ix, char *m, int ml) {
            OpArgs a;
            OpOut o;
            memset(&a, 0, sizeof a);
            memset(&o, 0, sizeof o);
            char dec[16];
            snprintf(dec, sizeof dec, "%u", ix);
            a.n = 2; a.iv[0] = (int32_t)ix; a.sv[1] = dec;
            o.msg = m; o.msglen = ml;
            return pick->fn(nullptr, a, o);
        };
        char pm[240] = "";
        ops_calls = 0;
        SHOW(call_pick(other, pm, sizeof pm) == OPE_FAILED && strstr(pm, "runs in the core MSX2. Return to the host menu and start that core.") && ops_calls == 0);
        struct stat stt;
        SHOW(::stat((tmp_root + "/msx/machine.sel").c_str(), &stt) != 0);
        SHOW(call_pick(hb, pm, sizeof pm) == OPE_OK && ops_calls == 1);       // chosen, and the machine is reset (machine.cold_reset)
        const int r2 = h->release(msg, sizeof msg);
        printf("     release: %d \"%s\"\n", r2, msg);
        SHOW(r2 != 0 && strstr(msg, "missing") && (regs[ctrl] & 1) == 1 && (regs[ctrl] & 4) == 0 && notice_text == msg);
        std::string cmd = "rm -rf '" + tmp_root + "'";
        if (system(cmd.c_str())) printf("rm failed\n");
    }

    // M8: cartridges
    {
        static std::vector<uint8_t> cap(0x04000000), cap2(0x04000000);
        struct Cap { std::vector<uint8_t> *v; };
        auto cw = [](void *c, uint32_t a, const uint8_t *p, uint32_t n) { std::vector<uint8_t> *v = (std::vector<uint8_t> *)c; if ((uint64_t)a + n <= v->size()) memcpy(v->data() + a, p, n); };
        static void (*cwp)(void *, uint32_t, const uint8_t *, uint32_t);
        cwp = cw;
        auto crc32 = [](const std::string &d) {
            uint32_t c = 0xFFFFFFFFu;
            for (unsigned char b : d) { c ^= b; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
            return ~c;
        };
        // the fake NV window: the registers of msx_devram.sv as far as msxnv uses them (the same model as test_msxnv.cc)
        struct NvModel {
            std::vector<uint8_t> mem = std::vector<uint8_t>(0x04000000, 0);
            uint8_t rtc[64] = {}, matsu[2048] = {}, s1985[16] = {}, fa[64] = {}, flmap[32] = {};
            uint8_t dirty = 0, lost = 0, sel = 0, din = 0, dout = 0;
            unsigned addr = 0, writes = 0;
            bool open = false;
            int ready_cnt = 0, busy_cnt = 0;
            uint32_t clock = 0;
            Rec *rec = nullptr;
            int first_ctrl = -1, first_inval = -1;
            uint8_t rd(unsigned o) {
                clock++;
                switch (o) {
                    case 0x00: return open;
                    case 0x01: { if (ready_cnt > 0) ready_cnt--; if (busy_cnt > 0) busy_cnt--; return (uint8_t)((!open ? 0x80 : 0) | dirty << 4 | (busy_cnt ? 2 : 0) | (open && ready_cnt == 0 ? 1 : 0)); }
                    case 0x02: return sel;
                    case 0x04: return addr & 0xFF;
                    case 0x05: return (addr >> 8) & 7;
                    case 0x06: return din;
                    case 0x07: return dout;
                    default: return 0;
                }
            }
            void wr(unsigned o, uint8_t v) {
                if (first_ctrl < 0 && rec) { first_ctrl = rec->ctrl; first_inval = rec->inval; }
                writes++;
                switch (o) {
                    case 0x00: open = v & 1; if (open) ready_cnt = 3; break;
                    case 0x02: sel = v & 3; break;
                    case 0x04: addr = (addr & 0x700) | v; break;
                    case 0x05: addr = (addr & 0xFF) | (v & 7) << 8; break;
                    case 0x06: din = v; break;
                    case 0x08: access(v & 1); busy_cnt = 2; break;
                }
            }
            void access(bool w) {
                uint8_t *p = nullptr;
                unsigned lim = 0;
                switch (sel) {
                    case 0: p = rtc; lim = 64; break;
                    case 1: p = matsu; lim = 2048; break;
                    case 2: p = s1985; lim = 16; break;
                    default:
                        if (addr < 32) { p = flmap; lim = 32; }
                        else if (addr == 0x20) { if (w) dirty &= ~din; else dout = dirty; return; }
                        else if (addr == 0x21) { if (w) lost = 0; else dout = lost; return; }
                        else if (addr >= 0x40 && addr < 0x80) { const unsigned i = addr - 0x40; if (w) fa[i] = din; else dout = fa[i]; return; }
                        break;
                }
                if (!p || addr >= lim) { dout = 0xFF; return; }
                if (w) { p[addr] = din; if (sel <= 2) dirty |= 1; } else dout = p[addr];
            }
        };
        struct NvFs {
            std::map<std::string, std::vector<uint8_t>> f;
            bool fail = false;
            std::set<std::string> no_open;      // there, but open() fails
        };
        typedef std::pair<const std::string, std::vector<uint8_t>> Node;
        static NvModel *nm;
        static NvFs *nfs;
        static msxnv::Files files;
        static msxnv::Regs nregs;
        files = msxnv::Files{ nullptr,
            [](void *, const char *p, bool) -> void * { if (nfs->no_open.count(p)) return nullptr; auto it = nfs->f.find(p); return it == nfs->f.end() ? nullptr : &*it; },
            [](void *, void *h, uint64_t o, void *p, uint32_t n) -> bool { Node *nd = (Node *)h; if (o + n > nd->second.size()) return false; memcpy(p, &nd->second[o], n); return true; },
            [](void *, void *h, uint64_t o, const void *p, uint32_t n) -> bool { if (nfs->fail) return false; Node *nd = (Node *)h; if (nd->second.size() < o + n) nd->second.resize(o + n); memcpy(&nd->second[o], p, n); return true; },
            [](void *, void *h) -> uint64_t { return ((Node *)h)->second.size(); },
            [](void *, void *) -> bool { return true; },
            [](void *, void *) {},
            [](void *, const char *p) -> bool { if (nfs->fail) return false; nfs->f[p].clear(); return true; },
            [](void *, const char *p) -> bool { return nfs->f.erase(p) != 0; },
            [](void *, const char *a, const char *b) -> bool { if (!nfs->f.count(a) || nfs->f.count(b)) return false; nfs->f[b] = nfs->f[a]; nfs->f.erase(a); return true; },
            [](void *, const char *p) -> bool { return nfs->f.count(p) != 0; } };
        nregs = msxnv::Regs{ nullptr,
            [](void *, unsigned o, uint8_t v) { nm->wr(o, v); },
            [](void *, unsigned o) -> uint8_t { return nm->rd(o); },
            [](void *) -> uint8_t { return 0x80; },
            [](void *, uint32_t a, uint8_t *p, uint32_t n) { memcpy(p, &nm->mem[a], n); },
            [](void *, uint32_t a, const uint8_t *p, uint32_t n) { memcpy(&nm->mem[a], p, n); },
            [](void *) -> uint32_t { return nm->clock++; } };
        static NvModel model;
        static NvFs nvfs;
        nm = &model;
        nfs = &nvfs;

        // the cartridge: 128 KiB, a pattern of its own; the database has its CRC and the first ROM configuration whose name says SRAM (else the first)
        std::string rom(128 * 1024, 0);
        for (size_t i = 0; i < rom.size(); i++) rom[i] = (char)(i * 7 + (i >> 8));
        rom[0] = 'A'; rom[1] = 'B';
        uint32_t ncfg = 0;
        const RomCfg *cfgs = rom_cfgs(&ncfg);
        SHOW(ncfg > 4);
        uint8_t sram_id = ncfg ? cfgs[0].id : 0, other_id = ncfg > 1 ? cfgs[1].id : 0;
        for (uint32_t i = 0; i < ncfg; i++) if (strstr(cfgs[i].name, "SRAM") && sram_id == cfgs[0].id) sram_id = cfgs[i].id;
        for (uint32_t i = 0; i < ncfg; i++) if (cfgs[i].id != sram_id) { other_id = cfgs[i].id; break; }
        auto db_of = [&](uint32_t crc, uint8_t id) {
            std::string d(8, 0);
            for (int i = 0; i < 4; i++) d[i] = (char)(crc >> (8 * i));
            d[4] = (char)id;
            return d;
        };
        auto fresh = [&](Fake &f, bool nv) {
            f.saved["/h/msx/vampier.db"] = db_of(crc32(rom), sram_id);
            f.saved["/u/game.rom"] = rom;
            msxapp::Env e = env_of(&f, BS_MSX1);
            if (nv) { e.fs = &files; e.nv = &nregs; }
            msxapp::init(&app, e);
        };
        Fake f;
        char msg[300] = "";
        fresh(f, true);
        const uint32_t def = msxapp::default_index(&app);
        Rec r;
        model.rec = &r;
        Mem mem = { &cap, cwp };

        // the slots: set_cart limits, spec round trip, types
        SHOW(msxapp::set_cart(&app, 0, "/u/game.rom", msg, sizeof msg) && app.slot[0].typ == CART_TYP_ROM && app.slot[0].cfg == CFG_AUTO);
        f.saved["/u/big.rom"] = std::string((8u << 20) + 1, 'x');
        SHOW(!msxapp::set_cart(&app, 1, "/u/big.rom", msg, sizeof msg) && strstr(msg, "8 MiB") && app.slot[1].typ == CART_TYP_EMPTY);
        SHOW(!msxapp::set_cart(&app, 1, "/u/none.rom", msg, sizeof msg) && strstr(msg, "no such file"));
        SHOW(!msxapp::set_slot_type(&app, 0, 8) && !msxapp::set_slot_type(&app, 1, 5) && msxapp::set_slot_type(&app, 1, 8));
        SHOW(msxapp::set_slot_type(&app, 1, CART_TYP_EMPTY));
        SHOW(msxapp::set_mapper(&app, 0, other_id) && !msxapp::set_mapper(&app, 0, 3) && !msxapp::set_mapper(&app, 1, other_id));
        // media review B1: the type the slot has already changes nothing (the base applies "Slot 1" at every Reset); another type keeps the file's mapper for its return
        SHOW(msxapp::set_slot_type(&app, 0, CART_TYP_ROM) && app.slot[0].cfg == other_id);
        SHOW(msxapp::set_slot_type(&app, 0, 0) && app.slot[0].cfg == other_id && msxapp::set_slot_type(&app, 0, CART_TYP_ROM) && app.slot[0].cfg == other_id);
        char spec[300];
        SHOW(msxapp::slot_spec(&app, 0, spec, sizeof spec) > 0 && strstr(spec, cfg_name_of(cfgs, ncfg, other_id)) == spec && strstr(spec, " /u/game.rom"));
        {
            char small[8];
            SHOW(msxapp::slot_spec(&app, 0, small, sizeof small) == -1);   // review nit 5: a spec that does not fit is refused (core_hooks.h), never cut
        }
        {
            const std::string keep = spec;
            SHOW(msxapp::set_cart(&app, 0, "", msg, sizeof msg) && msxapp::slot_spec(&app, 0, spec, sizeof spec) == 0);
            SHOW(msxapp::slot_parse(&app, 0, keep.c_str(), msg, sizeof msg) == 0 && app.slot[0].cfg == other_id && !strcmp(app.slot[0].path, "/u/game.rom"));
            SHOW(msxapp::slot_parse(&app, 1, "/u/game.rom", msg, sizeof msg) == 0 && app.slot[1].cfg == CFG_AUTO);
            SHOW(msxapp::slot_parse(&app, 1, "", msg, sizeof msg) == 0 && app.slot[1].typ == CART_TYP_EMPTY);
            SHOW(msxapp::slot_parse(&app, 1, "/u/none.rom", msg, sizeof msg) == -1);
        }
        {
            const char *rows = msxapp::mapper_rows(&app, 0);
            SHOW(strncmp(rows, "255\tAuto\n", 8) == 0);
            uint32_t n = 0;
            for (const char *p = rows; *p; p++) n += *p == '\n';
            SHOW(n == ncfg + 1 && *msxapp::mapper_rows(&app, 1) == 0);
        }

        // the database hit, then D3
        SHOW(msxapp::set_mapper(&app, 0, CFG_AUTO));
        SHOW(msxapp::needs_load(&app, def));
        r = Rec();
        int rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
        printf("     %s\n", app.status);
        SHOW(rc == 0 && app.slot[0].how == HOW_DB && app.result.cart_cfg[0] == sram_id);
        SHOW(msxapp::set_slot_type(&app, 0, CART_TYP_ROM) && app.slot[0].how == HOW_DB);   // B1: the row keeps "(..., database)"
        char lab[120];
        msxapp::slot_label(&app, 0, lab, sizeof lab);
        SHOW(strstr(lab, "game.rom (") && strstr(lab, "database"));
        SHOW(!msxapp::needs_load(&app, def));
        msxapp::force_reload(&app);
        SHOW(msxapp::needs_load(&app, def));
        r = Rec();
        SHOW(msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg) == 0 && !msxapp::needs_load(&app, def));
        SHOW(msxapp::needs_load(&app, def == 0 ? 1 : 0));
        SHOW(msxapp::set_slot_type(&app, 1, 0) && msxapp::needs_load(&app, def));       // a firmware cartridge in slot B
        SHOW(msxapp::set_slot_type(&app, 1, CART_TYP_EMPTY) && !msxapp::needs_load(&app, def));
        SHOW(msxapp::set_mapper(&app, 0, other_id) && msxapp::needs_load(&app, def));
        SHOW(msxapp::set_mapper(&app, 0, CFG_AUTO) && !msxapp::needs_load(&app, def));
        f.saved["/u/g2.rom"] = rom;
        SHOW(msxapp::set_cart(&app, 0, "/u/g2.rom", msg, sizeof msg) && msxapp::needs_load(&app, def));
        SHOW(msxapp::set_cart(&app, 0, "/u/game.rom", msg, sizeof msg) && !msxapp::needs_load(&app, def));   // the file of the last good load again: nothing differs

        // the override: the chosen configuration is used, how = chosen
        SHOW(msxapp::set_mapper(&app, 0, other_id));
        r = Rec();
        rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
        SHOW(rc == 0 && app.slot[0].how == HOW_CHOSEN && app.result.cart_cfg[0] == other_id);

        // the guess: a ROM the database does not know, 64 KiB + with Konami bank writes; a ROM no guess fits is refused with the hint
        {
            std::string g(128 * 1024, 0);
            g[0] = 'A'; g[1] = 'B';
            for (size_t i = 0x4000; i + 3 < 0x8000; i += 8) { g[i] = 0x32; g[i + 1] = 0x00; g[i + 2] = 0x60; }     // LD (6000h),A
            for (size_t i = 0x4004; i + 3 < 0x8000; i += 8) { g[i] = 0x32; g[i + 1] = 0x00; g[i + 2] = (char)0x80; } // LD (8000h),A
            f.saved["/u/guess.rom"] = g;
            SHOW(msxapp::set_cart(&app, 0, "/u/guess.rom", msg, sizeof msg));
            r = Rec();
            rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
            printf("     guess: %s\n", rc ? msg : app.status);
            SHOW(rc == 0 && app.slot[0].how == HOW_GUESS);
            f.saved["/u/blank.rom"] = std::string(128 * 1024, 0);
            SHOW(msxapp::set_cart(&app, 0, "/u/blank.rom", msg, sizeof msg));
            r = Rec();
            rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
            printf("     blank: %s\n", rc ? msg : app.status);
            SHOW(rc == 0 || strstr(msg, "Cartridge 1 -> Choose mapper") != nullptr);
            SHOW(rc != 0 ? (msxapp::needs_load(&app, def) && (r.ctrl & CTRL_LOAD_HOLD) == 0) : true);
            // review nit 6: the same ROM in slot 2 beside a known one in slot 1: the text names slot 2
            SHOW(msxapp::set_cart(&app, 0, "/u/game.rom", msg, sizeof msg) && msxapp::set_cart(&app, 1, "/u/blank.rom", msg, sizeof msg));
            r = Rec();
            rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
            printf("     blank in slot 2: %s\n", rc ? msg : app.status);
            SHOW(rc == 0 || strstr(msg, "Cartridge 2 -> Choose mapper") != nullptr);
            SHOW(msxapp::set_cart(&app, 1, "", msg, sizeof msg));
        }

        // D1: FM-PAC without its ROM is refused naming the file and its SHA1; with it, the slot loads
        {
            Fake f2;
            fresh(f2, false);
            SHOW(msxapp::set_slot_type(&app, 0, 2));
            r = Rec();
            rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
            printf("     FM-PAC: %s\n", rc ? msg : app.status);
            SHOW(rc == 0 || strstr(msg, "MSX-MUSIC") != nullptr);
            Fake f3;
            f3.hide.insert("FM_PAC_EN.ROM");
            fresh(f3, false);
            SHOW(msxapp::set_slot_type(&app, 0, 2));
            r = Rec();
            rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
            printf("     FM-PAC without ROM: %s\n", msg);
            SHOW(rc != 0 && strstr(msg, "FM_PAC_EN.ROM") && strstr(msg, "SHA1 ") && r.touched == 0 && msxapp::needs_load(&app, def));
        }

        // the saves: the paths, the order inside the load, the failed save kept for a retry
        {
            Fake f4;
            fresh(f4, true);
            nvfs.f.clear();
            model = NvModel();
            model.rec = &r;
            SHOW(msxapp::set_cart(&app, 0, "/u/game.rom", msg, sizeof msg));
            r = Rec();
            rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
            SHOW(rc == 0 && app.nv.sram_bytes[1] != 0 && !strcmp(app.nvpath[0], "saves/C-BIOS_MSX_-_C-BIOS.nv") == false);
            printf("     paths: \"%s\" \"%s\" \"%s\"  sram A %u bytes at 0x%x\n", app.nvpath[0], app.nvpath[1], app.nvpath[2], app.nv.sram_bytes[1], app.nv.sram_addr[1]);
            SHOW(!strcmp(app.nvpath[1], "saves/game.sav") && app.nvpath[2][0] == 0 && strstr(app.nvpath[0], "saves/") == app.nvpath[0]);
            SHOW(model.first_ctrl >= 0 && (model.first_ctrl & CTRL_RESET_HOLD) && !(model.first_ctrl & CTRL_LOAD_HOLD) && model.first_inval == 0 && r.inval == 1);
            SHOW(!msxapp::nv_pending(&app));
            // the cartridge writes its SRAM: a change in the window marks the owner dirty
            const uint32_t sa = app.nv.sram_addr[1];
            for (uint32_t i = 0; i < 2048; i++) model.mem[sa + i] = (uint8_t)(i * 3 + 1);
            model.dirty |= 2;
            SHOW(msxapp::nv_pending(&app));
            nvfs.fail = true;
            SHOW(msxapp::nv_save(&app, msxnv::dirty(nregs), msg, sizeof msg) == -1 && msg[0]);
            nvfs.fail = false;
            SHOW(msxapp::nv_pending(&app));                         // the bit was cleared by msxnv, the app remembers
            SHOW(msxapp::nv_save(&app, 0, msg, sizeof msg) == 0 && !msxapp::nv_pending(&app));
            SHOW(nvfs.f.count("saves/game.sav") == 1 && nvfs.f["saves/game.sav"].size() >= 2048);
            // the reload brings the RAM back from the file (D5)
            std::vector<uint8_t> keep(model.mem.begin() + sa, model.mem.begin() + sa + 2048);
            for (uint32_t i = 0; i < 2048; i++) model.mem[sa + i] = 0;
            msxapp::force_reload(&app);
            r = Rec();
            SHOW(msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg) == 0);
            SHOW(memcmp(&model.mem[sa], keep.data(), 2048) == 0);
            // a dirty cartridge is saved before the reload takes it away
            nvfs.f.clear();
            model.dirty |= 2;
            msxapp::force_reload(&app);
            r = Rec();
            SHOW(msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg) == 0 && nvfs.f.count("saves/game.sav") == 1);
            // the same ROM in both slots: slot B's save has the "-B" name
            SHOW(msxapp::set_cart(&app, 1, "/u/game.rom", msg, sizeof msg));
            r = Rec();
            rc = msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg);
            printf("     both slots: %d %s\n", rc, rc ? msg : app.status);
            if (rc == 0 && (app.result.cart_slots & 2)) SHOW(!strcmp(app.nvpath[1], "saves/game.sav") && !strcmp(app.nvpath[2], "saves/game-B.sav"));
            SHOW(msxapp::set_cart(&app, 1, "", msg, sizeof msg));
            // media review G2: a save that is there and does not load is never written over by the autosave, media_flush or a reload, only by the task
            SHOW(msxapp::set_cart(&app, 0, "/u/game.rom", msg, sizeof msg));
            r = Rec();
            SHOW(msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg) == 0);
            for (uint32_t i = 0; i < 2048; i++) model.mem[sa + i] = (uint8_t)(i * 5 + 3);
            model.dirty |= 2;
            SHOW(msxapp::nv_save(&app, msxnv::dirty(nregs), msg, sizeof msg) == 0);
            const std::vector<uint8_t> good = nvfs.f["saves/game.sav"];
            nvfs.no_open.insert("saves/game.sav");
            msxapp::force_reload(&app);
            r = Rec();
            SHOW(msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg) == 0);
            printf("     a save that did not load: %s\n", app.status);
            SHOW(strstr(app.status, "game.sav not loaded") != nullptr && app.nv_keep == 2 && app.warn);
            model.dirty |= 2;                                       // the game writes its SRAM, which did not come from the file
            SHOW(!msxapp::nv_pending(&app));
            SHOW(msxapp::nv_save(&app, msxnv::dirty(nregs), msg, sizeof msg) == 0 && nvfs.f["saves/game.sav"] == good);
            msxapp::force_reload(&app);
            r = Rec();
            SHOW(msxapp::load(&app, def, bus_of(&r), mem, msg, sizeof msg) == 0 && nvfs.f["saves/game.sav"] == good && app.nv_keep == 2);
            for (uint32_t i = 0; i < 2048; i++) model.mem[sa + i] = 0xEE;       // what the person played since
            unsigned written = 0;
            SHOW(msxapp::nv_save(&app, 7, msg, sizeof msg, true, &written) == 0 && (written & 2) && app.nv_keep == 0 && nvfs.f["saves/game.sav"] != good);
            nvfs.no_open.clear();
            SHOW(msxapp::set_cart(&app, 0, "", msg, sizeof msg));
        }

        // a machine with one cartridge slot: the cartridge in slot B is said not to be used
        {
            Fake f5;
            fresh(f5, false);
            uint32_t one = NM, tried = 0;
            for (uint32_t i = 0; i < NM && one == NM; i++) {
                msxpack::MachineInfo mi;
                msxpack::machine_info(i, &mi);
                if (mi.bitstream != BS_MSX1) continue;
                tried++;
                SHOW(msxapp::set_cart(&app, 1, "/u/game.rom", msg, sizeof msg));
                SHOW(msxapp::set_cart(&app, 0, "", msg, sizeof msg));
                r = Rec();
                if (msxapp::load(&app, i, bus_of(&r), mem, msg, sizeof msg) == 0 && !(app.result.cart_slots & 2)) one = i;
            }
            printf("     a machine without slot B: %s (%u tried)\n", one == NM ? "none" : app.status, tried);
            SHOW(one == NM || strstr(app.status, "no such slot") != nullptr);
        }

        // stepped = one-shot: the same tables, memory image and result
        {
            Fake fa, fb;
            fresh(fa, false);
            SHOW(msxapp::set_cart(&app, 0, "/u/game.rom", msg, sizeof msg));
            memset(cap.data(), 0, cap.size());
            Rec ra;
            SHOW(msxapp::load(&app, def, bus_of(&ra), Mem{ &cap, cwp }, msg, sizeof msg) == 0);
            static msxapp::App app2;
            msxapp::Env e2 = env_of(&fa, BS_MSX1);
            msxapp::init(&app2, e2);
            SHOW(msxapp::set_cart(&app2, 0, "/u/game.rom", msg, sizeof msg));
            memset(cap2.data(), 0, cap2.size());
            Rec rb;
            Mem m2 = { &cap2, cwp };
            SHOW(msxapp::load_begin(&app2, def, bus_of(&rb), m2, msg, sizeof msg) == 0);
            uint8_t pct = 0, last = 0;
            int steps = 0, rr;
            bool mono = true;
            while ((rr = msxapp::load_step(&app2, &pct, msg, sizeof msg)) == LOAD_MORE) { steps++; mono = mono && pct >= last && pct <= 100; last = pct; }
            SHOW(rr == 0 && steps > 1 && mono);
            SHOW(msxapp::load_end(&app2, msg, sizeof msg) == 0);
            printf("     stepped: %d steps\n", steps);
            SHOW(memcmp(&app.result.t, &app2.result.t, sizeof app.result.t) == 0 && cap == cap2);
            SHOW(app.result.cart_cfg[0] == app2.result.cart_cfg[0] && app.result.cart_how[0] == app2.result.cart_how[0] && rb.ctrl == ra.ctrl && rb.inval == ra.inval);
        }
    }

    // M9: the drives of the loaded machine (msx.cc names a disk in a drive the machine does not have: drive_note, drive_status_note)
    {
        Fake f;
        msxapp::init(&app, env_of(&f, BS_MSX1));
        const uint32_t def = msxapp::default_index(&app);
        char msg[240] = "", t[160] = "x";
        auto load_any = [&](uint32_t ix, Rec &r) {
            int rc = 1;
            for (f.size = 512u << 10; f.size <= (2u << 20); f.size *= 2) {
                r = Rec();
                rc = msxapp::load(&app, ix, bus_of(&r), Mem{ &r, m_write }, msg, sizeof msg);
                if (rc == 0 || !strstr(msg, "its definition needs")) break;
            }
            return rc;
        };
        Rec r;
        SHOW(msxapp::drives(&app) == -1 && !msxapp::drive_missing(&app, 0, t, sizeof t) && t[0] == 0);       // nothing loaded: nothing known, nothing said
        SHOW(load_any(def, r) == 0 && msxapp::drives(&app) == 0);
        SHOW(msxapp::drive_missing(&app, 0, t, sizeof t) && strstr(t, "no disk drive") && strstr(t, "set Slot 1 to FDC"));
        printf("     C-BIOS, drive A: \"%s\"\n", t);
        SHOW(msxapp::drive_missing(&app, 1, t, sizeof t) && strstr(t, "no disk drive"));
        // Slot 1 = FDC gives the machine its drive
        SHOW(msxapp::set_slot_type(&app, 0, 5));
        int rc = load_any(def, r);
        printf("     C-BIOS + FDC cartridge: %s, drives %d\n", rc ? msg : app.status, msxapp::drives(&app));
        SHOW(rc == 0 && (msxapp::drives(&app) & 1) && !msxapp::drive_missing(&app, 0, t, sizeof t) && t[0] == 0);
        SHOW(msxapp::set_slot_type(&app, 0, CART_TYP_EMPTY));
        // a machine with drive A only: drive B is said to be missing, drive A is not; one with both: neither
        for (int bs = BS_MSX1; bs <= BS_MSX2; bs++) {
            msxapp::init(&app, env_of(&f, bs));
            if (one_drive[bs] < NM) {
                SHOW(load_any(one_drive[bs], r) == 0 && msxapp::drives(&app) == 1 && !msxapp::drive_missing(&app, 0, t, sizeof t));
                SHOW(msxapp::drive_missing(&app, 1, t, sizeof t) && !strcmp(t, "The machine has only drive A"));
            }
            if (two_drives[bs] < NM) {
                SHOW(load_any(two_drives[bs], r) == 0 && msxapp::drives(&app) == 3);
                SHOW(!msxapp::drive_missing(&app, 0, t, sizeof t) && !msxapp::drive_missing(&app, 1, t, sizeof t));
            }
        }
        // the note goes after the status of the load
        msxapp::init(&app, env_of(&f, BS_MSX1));
        SHOW(load_any(def, r) == 0);
        const std::string before = app.status;
        msxapp::status_note(&app, "drive A: x.dsk is not read");
        SHOW(std::string(app.status) == before + "; drive A: x.dsk is not read");
        // a load that fails leaves nothing known (the FDC cartridge's ROM is not there: refused before the machine is touched)
        Fake g;
        g.hide.insert("VY0010.ROM");
        msxapp::init(&app, env_of(&g, BS_MSX1));
        r = Rec();
        SHOW(msxapp::load(&app, def, bus_of(&r), Mem{ &r, m_write }, msg, sizeof msg) == 0 && msxapp::drives(&app) == 0);
        SHOW(msxapp::set_slot_type(&app, 0, 5));
        r = Rec();
        SHOW(msxapp::load(&app, def, bus_of(&r), Mem{ &r, m_write }, msg, sizeof msg) != 0 && strstr(msg, "VY0010.ROM") && msxapp::drives(&app) == -1);
    }

    printf(fails ? "test_machine_app: FAILED\n" : "test_machine_app: ok\n");
    return fails ? 1 : 0;
}
