// SPDX-License-Identifier: GPL-3.0-or-later
// The host test of the save images (lib/msxnv.cc), built by ci/lint.sh against the pinned SDK and the driver table of app/gateware.toml. The oracle is
// sim/nv/nv_app.cc (the bench's model of the app side, with heap): both drive the same fake of the NV window of rtl/own/msx_devram.sv and must leave the same files
// (save) and the same machine (load).
//   N1 save: byte-equal files for a 2 KiB and an 8 KiB SRAM cartridge, a machine with SRAM + RTC + Matsushita + S1985, a flash cartridge with marks, SRAM + flash
//   N2 load: the same machine as the oracle's, and the original back; the dirty bits clear
//   N3 only the DIRTY owners are written; a clean machine writes nothing
//   N4 a short, a truncated and a damaged file load as far as the oracle loads them; no file: nothing loaded, nothing created
//   N5 a write that fails midway leaves NAME as it was and no NAME.tmp; a failing rename; a window that does not answer is an error, not a hang
//   N6 the names (D5)
//   N7 (media review G2, nits 1 and 3) a file that is there and does not load (it does not open, its header does not match, the window fails) is named in `unloaded`;
//      NAME.tmp loads where NAME is gone; a device-RAM write lost to sram_init (LOST) is said and names the machine's owner
#include <stdio.h>
#include <string.h>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "msxnv.h"
#include "../../sim/nv/nv_app.cc"

static int fails;
#define CHECK(c) do { const bool ok_ = (c); printf("%s line %d: %s\n", ok_ ? "ok  " : "FAIL", __LINE__, #c); fails += !ok_; } while (0)

// ---- the fake machine: the window of msx_devram.sv (registers, devices, the dirty bits)
struct Model {
    std::vector<uint8_t> mem = std::vector<uint8_t>(8u << 20, 0);
    uint8_t rtc[64] = {}, matsu[2048] = {}, s1985[16] = {}, fa[64] = {}, flmap[32] = {};
    uint8_t dirty = 0, lost = 0, sel = 0, din = 0, dout = 0, we = 0;
    unsigned addr = 0;
    bool open = false, dead = false, init_high = false;   // init_high: sram_init is up, a device-RAM write is lost (msx_devram.sv LOST)
    int ready_cnt = 0, busy_cnt = 0;
    uint32_t clock = 0;
    int queue_busy = 0;
    unsigned writes = 0;    // register writes, to see that nothing is touched
    uint8_t rd(unsigned off) {
        clock++;
        switch (off) {
            case 0x00: return open;
            case 0x01: {
                if (ready_cnt > 0) ready_cnt--;
                if (busy_cnt > 0) busy_cnt--;
                const bool ready = open && !dead && ready_cnt == 0;
                return (uint8_t)((!open ? 0x80 : 0) | dirty << 4 | (busy_cnt ? 2 : 0) | (ready ? 1 : 0));
            }
            case 0x02: return sel;
            case 0x04: return addr & 0xFF;
            case 0x05: return (addr >> 8) & 7;
            case 0x06: return din;
            case 0x07: return dout;
            default: return 0;
        }
    }
    void wr(unsigned off, uint8_t v) {
        writes++;
        switch (off) {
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
                else if (addr >= 0x40 && addr < 0x80) { p = fa; lim = 64; addr -= 0x40; if (w) { fa[addr] = din; addr += 0x40; return; } dout = fa[addr]; addr += 0x40; return; }
                break;
        }
        if (!p || addr >= lim) { dout = 0xFF; return; }
        if (w && init_high && sel <= 2) { lost = 1; return; }
        if (w) { p[addr] = din; if (sel <= 2) dirty |= 1; } else dout = p[addr];
    }
    bool same_as(const Model &o) const {
        return mem == o.mem && !memcmp(rtc, o.rtc, 64) && !memcmp(matsu, o.matsu, 2048) && !memcmp(s1985, o.s1985, 16) && !memcmp(fa, o.fa, 64) &&
               !memcmp(flmap, o.flmap, 32) && dirty == o.dirty;
    }
};

struct OracleIo : NvIo {
    Model &m;
    explicit OracleIo(Model &mm) : m(mm) {}
    void wr(unsigned off, uint8_t v) override { m.wr(off, v); }
    uint8_t rd(unsigned off) override { return m.rd(off); }
    void idle(int) override { m.clock++; }
    uint8_t mem_rd(uint32_t a) override { return m.mem[a]; }
    void mem_wr(uint32_t a, uint8_t v) override { m.mem[a] = v; }
    bool mem_queue_empty() override { return true; }
};

// ---- the fake files
struct FS {
    std::map<std::string, std::vector<uint8_t>> f;
    long fail_after = -1;       // bytes of write() that succeed in total, then every write fails; -1 = never
    bool fail_rename = false;
    unsigned creates = 0;
    std::vector<std::string> log;
    std::set<std::string> no_open;  // there, but open() fails
};
static void *f_open(void *c, const char *p, bool)
{
    FS *fs = (FS *)c;
    if (fs->no_open.count(p)) return nullptr;
    auto it = fs->f.find(p);
    return it == fs->f.end() ? nullptr : &*it;
}
static bool f_exists(void *c, const char *p) { return ((FS *)c)->f.count(p) != 0; }
typedef std::pair<const std::string, std::vector<uint8_t>> Node;
static bool f_read(void *, void *h, uint64_t off, void *p, uint32_t n)
{
    Node *nd = (Node *)h;
    if (off + n > nd->second.size()) return false;
    memcpy(p, &nd->second[off], n);
    return true;
}
static bool f_write(void *c, void *h, uint64_t off, const void *p, uint32_t n)
{
    FS *fs = (FS *)c;
    if (fs->fail_after >= 0) {
        if (fs->fail_after < (long)n) { fs->fail_after = 0; return false; }
        fs->fail_after -= n;
    }
    Node *nd = (Node *)h;
    if (nd->second.size() < off + n) nd->second.resize(off + n, 0);
    memcpy(&nd->second[off], p, n);
    return true;
}
static uint64_t f_size(void *, void *h) { return ((Node *)h)->second.size(); }
static bool f_sync(void *, void *) { return true; }
static void f_close(void *, void *) {}
static bool f_create(void *c, const char *p) { FS *fs = (FS *)c; fs->creates++; fs->f[p].clear(); fs->log.push_back(std::string("create ") + p); return true; }
static bool f_remove(void *c, const char *p) { FS *fs = (FS *)c; fs->log.push_back(std::string("remove ") + p); return fs->f.erase(p) != 0; }
static bool f_rename(void *c, const char *a, const char *b)
{
    FS *fs = (FS *)c;
    fs->log.push_back(std::string("rename ") + a + " " + b);
    if (fs->fail_rename || !fs->f.count(a) || fs->f.count(b)) return false;
    fs->f[b] = fs->f[a];
    fs->f.erase(a);
    return true;
}
static msxnv::Files files_of(FS &fs) { return {&fs, f_open, f_read, f_write, f_size, f_sync, f_close, f_create, f_remove, f_rename, f_exists}; }

static void r_wr(void *c, unsigned o, uint8_t v) { ((Model *)c)->wr(o, v); }
static uint8_t r_rd(void *c, unsigned o) { return ((Model *)c)->rd(o); }
static uint8_t r_st0(void *c) { (void)c; return 0x80; }
static void r_mrd(void *c, uint32_t a, uint8_t *p, uint32_t n) { memcpy(p, &((Model *)c)->mem[a], n); }
static void r_mwr(void *c, uint32_t a, const uint8_t *p, uint32_t n) { memcpy(&((Model *)c)->mem[a], p, n); }
static uint32_t r_now(void *c) { return ((Model *)c)->clock++; }
static msxnv::Regs regs_of(Model &m) { return {&m, r_wr, r_rd, r_st0, r_mrd, r_mwr, r_now}; }

// ---- configurations
static msxnv::Cfg cfg_zero() { msxnv::Cfg c; memset(&c, 0, sizeof c); return c; }
static NvCfg oracle_cfg(const msxnv::Cfg &c)
{
    NvCfg o;
    o.rtc = c.rtc; o.matsu = c.matsu; o.s1985 = c.s1985;
    for (int i = 0; i < 3; i++) { o.sram_addr[i] = c.sram_addr[i]; o.sram_kb[i] = c.sram_bytes[i] / 1024; }
    for (int i = 0; i < 4; i++) { o.fa[i].en = c.fa[i].en; o.fa[i].addr = c.fa[i].addr; o.fa[i].lo = c.fa[i].lo; o.fa[i].size = c.fa[i].size; }
    return o;
}
static void fill(Model &m, unsigned seed)
{
    uint32_t x = seed * 2654435761u + 1;
    auto rnd = [&]() { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return (uint8_t)(x >> 8); };
    for (auto &b : m.mem) b = rnd();
    for (auto &b : m.rtc) b = rnd();
    for (auto &b : m.matsu) b = rnd();
    for (auto &b : m.s1985) b = rnd();
}
static const char *PATHS[3] = {"saves/M.nv", "saves/A.sav", "saves/B.sav"};

struct Case { const char *name; msxnv::Cfg cfg; uint8_t marks[2][16]; };
static std::vector<Case> cases()
{
    std::vector<Case> v;
    { Case c = {"2 KiB SRAM cartridge", cfg_zero(), {}}; c.cfg.sram_addr[1] = 0x100000; c.cfg.sram_bytes[1] = 2048; v.push_back(c); }
    { Case c = {"8 KiB SRAM cartridge, slot B", cfg_zero(), {}}; c.cfg.sram_addr[2] = 0x108000; c.cfg.sram_bytes[2] = 8192; v.push_back(c); }
    { Case c = {"machine SRAM + RTC + Matsushita + S1985", cfg_zero(), {}};
      c.cfg.sram_addr[0] = 0x110000; c.cfg.sram_bytes[0] = 8192; c.cfg.rtc = c.cfg.matsu = c.cfg.s1985 = true; v.push_back(c); }
    { Case c = {"RTC only", cfg_zero(), {}}; c.cfg.rtc = true; v.push_back(c); }
    { Case c = {"flash cartridge with marks", cfg_zero(), {}};
      c.cfg.fa[0] = {true, 0x200000, 0x000000, 64}; c.cfg.fa[1] = {true, 0x280000, 0x080000, 64};
      c.marks[0][0] = 0x09; c.marks[0][1] = 0x02; c.marks[0][2] = 0x10; v.push_back(c); }   // blocks 0, 3, 9, 20 (20 is outside both areas: 0xFF)
    { Case c = {"SRAM + flash, slot B, and the machine", cfg_zero(), {}};
      c.cfg.sram_addr[2] = 0x120000; c.cfg.sram_bytes[2] = 2048; c.cfg.fa[2] = {true, 0x300000, 0x000000, 32}; c.cfg.fa[3] = {true, 0x340000, 0x040000, 8};
      c.cfg.sram_addr[0] = 0x130000; c.cfg.sram_bytes[0] = 1024; c.cfg.s1985 = true;
      c.marks[1][0] = 0x03; c.marks[1][1] = 0x80; v.push_back(c); }
    return v;
}
static void set_marks(Model &m, const Case &c) { for (int i = 0; i < 2; i++) memcpy(m.flmap + 16 * i, c.marks[i], 16); }

static void run_case(const Case &c)
{
    printf("-- %s\n", c.name);
    const NvCfg oc = oracle_cfg(c.cfg);
    Model src;
    fill(src, 7);
    set_marks(src, c);

    // N1: save, owners all
    Model mo = src, mn = src;
    mo.dirty = mn.dirty = 7;
    std::vector<uint8_t> of[3];
    OracleIo io(mo);
    NvControls ctl;
    CHECK(nv_save(io, oc, 7, of, ctl));
    FS fs;
    char msg[160] = "";
    const msxnv::Files F = files_of(fs);
    const msxnv::Regs R = regs_of(mn);
    CHECK(msxnv::save(R, F, c.cfg, PATHS, 7, msg, sizeof msg) == 0);
    for (int o = 0; o < 3; o++) {
        const bool pres = c.cfg.present(o);
        CHECK(pres == !of[o].empty());
        CHECK(fs.f.count(PATHS[o]) == (pres ? 1u : 0u));
        if (pres && fs.f.count(PATHS[o])) CHECK(fs.f[PATHS[o]] == of[o]);
        CHECK(!fs.f.count(std::string(PATHS[o]) + ".tmp"));
    }
    CHECK(mo.dirty == mn.dirty);

    // N2: load into a blank machine: the same as the oracle's, and the source back
    Model lo, ln;
    fill(lo, 99);
    ln = lo;
    lo.dirty = ln.dirty = 7;
    bool ex[3] = {!of[0].empty(), !of[1].empty(), !of[2].empty()};
    OracleIo io2(lo);
    CHECK(nv_load(io2, oc, of, ex));
    const msxnv::Regs R2 = regs_of(ln);
    CHECK(msxnv::load(R2, F, c.cfg, PATHS, msg, sizeof msg) == 0);
    CHECK(lo.same_as(ln));
    CHECK(ln.dirty == 0);
    CHECK(!memcmp(ln.flmap, src.flmap, 32));   // the marks are back (all-zero where there is no flash)
    for (int i = 0; i < 4; i++) CHECK(ln.fa[16 * i] == (uint8_t)c.cfg.fa[i].en);   // the table is written
    if (c.cfg.sram_bytes[1]) CHECK(!memcmp(&ln.mem[c.cfg.sram_addr[1]], &src.mem[c.cfg.sram_addr[1]], c.cfg.sram_bytes[1]));
    if (c.cfg.sram_bytes[2]) CHECK(!memcmp(&ln.mem[c.cfg.sram_addr[2]], &src.mem[c.cfg.sram_addr[2]], c.cfg.sram_bytes[2]));
    if (c.cfg.sram_bytes[0]) CHECK(!memcmp(&ln.mem[c.cfg.sram_addr[0]], &src.mem[c.cfg.sram_addr[0]], c.cfg.sram_bytes[0]));
    if (c.cfg.rtc) CHECK(!memcmp(ln.rtc, src.rtc, 64));
    if (c.cfg.matsu) CHECK(!memcmp(ln.matsu, src.matsu, 2048));
    if (c.cfg.s1985) CHECK(!memcmp(ln.s1985, src.s1985, 16));
    if (c.cfg.fa[0].en) {
        // the marked blocks inside the areas are back, byte for byte
        for (int blk = 0; blk < 128; blk++) {
            if (!(c.marks[0][blk >> 3] >> (blk & 7) & 1)) continue;
            for (uint32_t i = 0; i < 65536; i += 97) {
                const uint32_t chip = (uint32_t)blk << 16 | i;
                for (int k = 0; k < 2; k++) {
                    const msxnv::Flash &a = c.cfg.fa[k];
                    if (a.en && chip >= a.lo && chip - a.lo < (a.size << 13)) CHECK(ln.mem[a.addr + chip - a.lo] == src.mem[a.addr + chip - a.lo]);
                }
            }
        }
    }

    // N3: only the dirty owners
    Model md = src;
    md.dirty = 0;
    FS fs3;
    const msxnv::Files F3 = files_of(fs3);
    const msxnv::Regs R3 = regs_of(md);
    CHECK(msxnv::dirty(R3) == 0);
    CHECK(msxnv::save(R3, F3, c.cfg, PATHS, msxnv::dirty(R3), msg, sizeof msg) == 0);
    CHECK(fs3.f.empty() && fs3.creates == 0 && md.writes == 0);
    for (int o = 0; o < 3; o++) {
        if (!c.cfg.present(o)) continue;
        Model me = src;
        me.dirty = 1u << o;
        FS fs4;
        const msxnv::Files F4 = files_of(fs4);
        const msxnv::Regs R4 = regs_of(me);
        CHECK(msxnv::dirty(R4) == (1u << o));
        CHECK(msxnv::save(R4, F4, c.cfg, PATHS, msxnv::dirty(R4), msg, sizeof msg) == 0);
        CHECK(fs4.f.size() == 1 && fs4.f.count(PATHS[o]) == 1 && fs4.f[PATHS[o]] == of[o]);
        CHECK(me.dirty == 0);
    }
}

static void test_loads_partial()
{
    printf("-- short, truncated, damaged, absent\n");
    Case c = {"", cfg_zero(), {}};
    c.cfg.sram_addr[0] = 0x110000; c.cfg.sram_bytes[0] = 8192; c.cfg.rtc = c.cfg.matsu = c.cfg.s1985 = true;
    Model src;
    fill(src, 3);
    src.dirty = 7;
    FS fs;
    char msg[160];
    const msxnv::Files F = files_of(fs);
    const msxnv::Regs R = regs_of(src);
    CHECK(msxnv::save(R, F, c.cfg, PATHS, 1, msg, sizeof msg) == 0);
    const std::vector<uint8_t> whole = fs.f[PATHS[0]];
    CHECK(whole.size() == 512 * (1 + 16 + 1 + 4 + 1));
    const NvCfg oc = oracle_cfg(c.cfg);
    struct V { const char *n; std::vector<uint8_t> img; };
    std::vector<V> vs;
    for (size_t secs : {1u, 5u, 17u, 19u, 22u}) vs.push_back({"truncated", std::vector<uint8_t>(whole.begin(), whole.begin() + 512 * secs)});
    { std::vector<uint8_t> d = whole; d[3] ^= 0x55; vs.push_back({"damaged header", d}); }
    { std::vector<uint8_t> d = whole; d[10] ^= 1; vs.push_back({"other SRAM size", d}); }
    vs.push_back({"empty", {}});
    for (const V &v : vs) {
        Model a, b;
        fill(a, 55);
        b = a;
        std::vector<uint8_t> of[3] = {v.img, {}, {}};
        const bool ex[3] = {true, false, false};
        OracleIo io(a);
        CHECK(nv_load(io, oc, of, ex));
        FS f2;
        f2.f[PATHS[0]] = v.img;
        const msxnv::Files F2 = files_of(f2);
        const msxnv::Regs R2 = regs_of(b);
        CHECK(msxnv::load(R2, F2, c.cfg, PATHS, msg, sizeof msg) == 0);
        CHECK(a.same_as(b));
    }
    // no file: nothing loaded and nothing created
    Model a, b;
    fill(a, 55);
    b = a;
    FS f3;
    const msxnv::Files F3 = files_of(f3);
    const msxnv::Regs R3 = regs_of(b);
    CHECK(msxnv::load(R3, F3, c.cfg, PATHS, msg, sizeof msg) == 0);
    CHECK(f3.f.empty() && f3.creates == 0);
    CHECK(a.mem == b.mem && !memcmp(a.rtc, b.rtc, 64) && !memcmp(a.matsu, b.matsu, 2048) && !memcmp(a.s1985, b.s1985, 16));
    // a flash file whose header is wrong loads no block
    Case fc = {"", cfg_zero(), {}};
    fc.cfg.fa[0] = {true, 0x200000, 0, 64};
    fc.marks[0][0] = 1;
    Model s2;
    fill(s2, 9);
    set_marks(s2, fc);
    s2.dirty = 2;
    FS f4;
    const msxnv::Files F4 = files_of(f4);
    const msxnv::Regs R4 = regs_of(s2);
    CHECK(msxnv::save(R4, F4, fc.cfg, PATHS, 2, msg, sizeof msg) == 0);
    CHECK(f4.f[PATHS[1]].size() == 512 * (1 + 128));
    f4.f[PATHS[1]][2] ^= 0xFF;
    Model u, w;
    fill(u, 1);
    w = u;
    std::vector<uint8_t> of[3] = {{}, f4.f[PATHS[1]], {}};
    const bool ex[3] = {false, true, false};
    OracleIo io(u);
    CHECK(nv_load(io, oracle_cfg(fc.cfg), of, ex));
    const msxnv::Regs R5 = regs_of(w);
    CHECK(msxnv::load(R5, F4, fc.cfg, PATHS, msg, sizeof msg) == 0);
    CHECK(u.same_as(w));
}

static void test_failures()
{
    printf("-- failures\n");
    char msg[160];
    Case c = {"", cfg_zero(), {}};
    c.cfg.sram_addr[1] = 0x100000; c.cfg.sram_bytes[1] = 8192;
    Model m;
    fill(m, 4);
    m.dirty = 2;
    FS fs;
    const msxnv::Files F = files_of(fs);
    const msxnv::Regs R = regs_of(m);
    fs.f[PATHS[1]] = std::vector<uint8_t>(100, 0xAB);
    const std::vector<uint8_t> old = fs.f[PATHS[1]];
    fs.fail_after = 3000;
    msg[0] = 0;
    CHECK(msxnv::save(R, F, c.cfg, PATHS, 2, msg, sizeof msg) == -1);
    CHECK(msg[0] != 0);
    CHECK(fs.f.size() == 1 && fs.f[PATHS[1]] == old);
    CHECK(!m.open);   // the window is closed again
    fs.fail_after = -1;
    fs.fail_rename = true;
    msg[0] = 0;
    CHECK(msxnv::save(R, F, c.cfg, PATHS, 2, msg, sizeof msg) == -1 && msg[0] != 0);
    CHECK(fs.f.count(std::string(PATHS[1]) + ".tmp") == 1);   // the finished image is kept for the next try
    fs.fail_rename = false;
    fs.f.erase(std::string(PATHS[1]) + ".tmp");
    CHECK(msxnv::save(R, F, c.cfg, PATHS, 2, msg, sizeof msg) == 0);
    CHECK(fs.f[PATHS[1]].size() == 8192 && fs.f.size() == 1);
    // the order of the safe write: create tmp, remove NAME, rename
    {
        size_t ic = 0, ir = 0, in = 0;
        for (size_t i = 0; i < fs.log.size(); i++) {
            if (fs.log[i].rfind("create ", 0) == 0) ic = i;
        }
        for (size_t i = ic; i < fs.log.size(); i++) {
            if (fs.log[i] == std::string("remove ") + PATHS[1]) ir = i;
            if (fs.log[i].rfind("rename ", 0) == 0) in = i;
        }
        CHECK(ic < ir && ir < in && fs.log[ic] == std::string("create ") + PATHS[1] + ".tmp");
    }
    // a window that does not answer
    Model dead;
    dead.dead = true;
    dead.dirty = 2;
    FS f2;
    const msxnv::Files F2 = files_of(f2);
    const msxnv::Regs R2 = regs_of(dead);
    msg[0] = 0;
    CHECK(msxnv::save(R2, F2, c.cfg, PATHS, 2, msg, sizeof msg) == -1 && msg[0] != 0);
    CHECK(f2.f.empty());
    msg[0] = 0;
    f2.f[PATHS[1]] = std::vector<uint8_t>(8192, 1);
    CHECK(msxnv::load(R2, F2, c.cfg, PATHS, msg, sizeof msg) == -1 && msg[0] != 0);
}

static void test_unloaded()
{
    printf("-- files that are there and did not load, NAME.tmp, LOST\n");
    char msg[160];
    Case c = {"", cfg_zero(), {}};
    c.cfg.sram_addr[1] = 0x100000; c.cfg.sram_bytes[1] = 8192;
    c.cfg.sram_addr[0] = 0x110000; c.cfg.sram_bytes[0] = 1024; c.cfg.rtc = true;
    Model src;
    fill(src, 5);
    src.dirty = 7;
    FS fs;
    const msxnv::Files F = files_of(fs);
    CHECK(msxnv::save(regs_of(src), F, c.cfg, PATHS, 3, msg, sizeof msg) == 0);
    unsigned un = 99;
    {   // all there and good: none named
        Model a;
        fill(a, 6);
        CHECK(msxnv::load(regs_of(a), F, c.cfg, PATHS, msg, sizeof msg, &un) == 0 && un == 0);
    }
    {   // the cartridge's file is there and does not open: owner 1 is named, owner 0 loads
        fs.no_open.insert(PATHS[1]);
        Model b;
        fill(b, 6);
        CHECK(msxnv::load(regs_of(b), F, c.cfg, PATHS, msg, sizeof msg, &un) == 0 && un == 2);
        CHECK(!memcmp(&b.mem[0x110000], &src.mem[0x110000], 1024) && memcmp(&b.mem[0x100000], &src.mem[0x100000], 8192) != 0);
        msxnv::Files F0 = F;                // without `exists` the same file counts as absent
        F0.exists = nullptr;
        Model d;
        fill(d, 6);
        CHECK(msxnv::load(regs_of(d), F0, c.cfg, PATHS, msg, sizeof msg, &un) == 0 && un == 0);
        fs.no_open.clear();
    }
    {   // the machine's header does not match: owner 0 is named
        const std::vector<uint8_t> keep = fs.f[PATHS[0]];
        fs.f[PATHS[0]][3] ^= 0x55;
        Model d;
        fill(d, 6);
        CHECK(msxnv::load(regs_of(d), F, c.cfg, PATHS, msg, sizeof msg, &un) == 0 && un == 1);
        fs.f[PATHS[0]] = keep;
    }
    {   // a window that does not answer: every owner with a file is named
        Model dead;
        dead.dead = true;
        CHECK(msxnv::load(regs_of(dead), F, c.cfg, PATHS, msg, sizeof msg, &un) == -1 && un == 3);
    }
    {   // NAME is gone, NAME.tmp holds the image (a replace removed NAME and did not rename): NAME.tmp loads, and the next save puts NAME back
        const std::string tmp = std::string(PATHS[1]) + ".tmp";
        fs.f[tmp] = fs.f[PATHS[1]];
        fs.f.erase(PATHS[1]);
        Model e;
        fill(e, 6);
        CHECK(msxnv::load(regs_of(e), F, c.cfg, PATHS, msg, sizeof msg, &un) == 0 && un == 0);
        CHECK(!memcmp(&e.mem[0x100000], &src.mem[0x100000], 8192));
        e.dirty = 2;
        CHECK(msxnv::save(regs_of(e), F, c.cfg, PATHS, 2, msg, sizeof msg) == 0 && fs.f.count(PATHS[1]) == 1 && fs.f.count(tmp) == 0);
    }
    {   // LOST: a device-RAM write while sram_init is up is said, the machine's owner is named, the bit is cleared
        Model g;
        fill(g, 6);
        g.init_high = true;
        msg[0] = 0;
        CHECK(msxnv::load(regs_of(g), F, c.cfg, PATHS, msg, sizeof msg, &un) == -1 && (un & 1) && strstr(msg, "lost") != nullptr && g.lost == 0);
        printf("     LOST: %s\n", msg);
    }
}

static void test_names()
{
    printf("-- names\n");
    char o[80];
    msxnv::name_machine("Philips/VG_8020", o, sizeof o);
    CHECK(!strcmp(o, "saves/Philips_VG_8020.nv"));
    msxnv::name_rom("/usb0/msx/Nemesis 2.rom", o, sizeof o);
    CHECK(!strcmp(o, "saves/Nemesis 2.sav"));
    msxnv::name_rom("game.tar.mx2", o, sizeof o);
    CHECK(!strcmp(o, "saves/game.tar.sav"));
    msxnv::name_rom("noext", o, sizeof o);
    CHECK(!strcmp(o, "saves/noext.sav"));
    msxnv::name_rom("/a/b/.rom", o, sizeof o);
    CHECK(!strcmp(o, "saves/.rom.sav"));
    msxnv::name_rom("/a/b/a:b*c.rom", o, sizeof o);
    CHECK(!strcmp(o, "saves/a_b_c.sav"));
    msxnv::name_fw(2, 0, false, o, sizeof o);
    CHECK(!strcmp(o, "saves/FM-PAC.sav"));
    msxnv::name_fw(2, 1, false, o, sizeof o);
    CHECK(!strcmp(o, "saves/FM-PAC.sav"));
    msxnv::name_fw(2, 0, true, o, sizeof o);
    CHECK(!strcmp(o, "saves/FM-PAC.sav"));
    msxnv::name_fw(2, 1, true, o, sizeof o);
    CHECK(!strcmp(o, "saves/FM-PAC-B.sav"));
    msxnv::name_fw(4, 1, true, o, sizeof o);
    CHECK(!strcmp(o, "saves/GM2-B.sav"));
    msxnv::name_fw(4, 0, false, o, sizeof o);
    CHECK(!strcmp(o, "saves/GM2.sav"));
    msxnv::name_fw(0, 0, false, o, sizeof o);
    CHECK(o[0] == 0);
    char s[16];   // too small: cut, terminated, the ending kept
    msxnv::name_rom("a_very_long_rom_name.rom", s, sizeof s);
    CHECK(strlen(s) == 15 && !strcmp(s + 11, ".sav") && !strncmp(s, "saves/", 6));
    msxnv::name_machine("x", s, 1);
    CHECK(s[0] == 0);
}

int main()
{
    for (const Case &c : cases()) run_case(c);
    test_loads_partial();
    test_failures();
    test_unloaded();
    test_names();
    printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
