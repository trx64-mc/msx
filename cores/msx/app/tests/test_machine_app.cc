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
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <map>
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
};
static bool f_stat(void *c, const char *path, uint64_t *size)
{
    Fake *f = (Fake *)c;
    const std::string p = path;
    if (f->saved.count(p)) { *size = f->saved[p].size(); return true; }
    if (f->stand_in && p.find("/roms/") != std::string::npos) { *size = f->size; return true; }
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
        SHOW(rec.nstates == 4);
        const char *st = nullptr;
        for (int i = 0; i < rec.nstates; i++) if (!strcmp(rec.states[i].name, "msx.status")) st = rec.states[i].get(nullptr);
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

    printf(fails ? "test_machine_app: FAILED\n" : "test_machine_app: ok\n");
    return fails ? 1 : 0;
}
