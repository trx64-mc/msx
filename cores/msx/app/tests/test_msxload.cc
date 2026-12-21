// SPDX-License-Identifier: GPL-3.0-or-later
// Host test of the loader's app side (app/lib/msxload.cc). The equivalence with memory_upload is the bench sim/loader/ (Verilator); this is what needs no simulator:
//   L1  the numbers msxload uses for devices, mappers, blocks, records are those of rtl/msx_package.sv (read from the file; run from the repository root)
//   L2  write_tables writes each byte of the loader page's tables exactly once, inside the map, and what it writes decodes to the table
//   L3  a small pack walks to the tables it should (4 blocks of RAM: ref, offset, mapper, the power-on bytes, the end of memory)
//   L4  the load sequence: hold first, tables, wait for STATUS b3, release b2, wait for b3 to fall, invalidate; a status that never comes is ERR_IO
//   L5  the limit: a fill over mem_limit is ERR_NO_MEMORY after the bytes that fit; every error code has a text
//   L6  the override: Request.cart_cfg gives the tables the database route gives for that id, beats a database entry, and is reported as HOW_CHOSEN; CFG_AUTO and zero search
//   L7  the guess (generated banked ROMs, no ROM files): Konami, Konami SCC, ASCII8, ASCII16 are found, also across the 16 KiB chunk edge; no evidence, guess = false: ERR_NO_CRC_FOUND
//   L8  a plain ROM goes by its header (HOW_HEADER), a database hit is HOW_DB; cart_slots, fdc_cart_dropped, rom_cfgs against cart_device.json
//   L9  the stepped load: the same writes, tables and result as the one-shot load for all 252 machines, empty and with ROM cartridges, with several budgets; progress, bound per call
//   L10 after_reset: once, after STATUS b3 fell, before the invalidate; not on an error
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "msxload.h"
#include "msxpack.h"

using namespace msxload;
static int fails;
#define CHECK(c) do { const bool ok_ = (c); if (!ok_) printf("FAIL line %d: %s\n", __LINE__, #c); else printf("ok   line %d: %s\n", __LINE__, #c); fails += !ok_; } while (0)

// the position of `name` in the enum `type` of rtl/msx_package.sv
static int enum_pos(const std::string &src, const char *type, const char *name)
{
    const size_t e = src.find(std::string("} ") + type + ";");
    if (e == std::string::npos) return -1;
    const size_t b = src.rfind("typedef enum", e);
    std::string body = src.substr(src.find('{', b) + 1, e - src.find('{', b) - 1);
    std::string clean;
    for (size_t i = 0; i < body.size(); i++) {
        if (body.compare(i, 2, "//") == 0) { while (i < body.size() && body[i] != '\n') i++; continue; }
        clean += body[i];
    }
    std::stringstream ss(clean);
    std::string tok;
    int n = 0;
    while (std::getline(ss, tok, ',')) {
        std::stringstream t(tok);
        std::string w;
        t >> w;
        if (w == name) return n;
        n++;
    }
    return -1;
}

struct Rec {
    std::map<uint32_t, int> count;
    std::map<uint32_t, uint8_t> val;
    std::vector<std::string> log;
    uint8_t ctrl = 0;
    int polls = 0, inval = 0;
    uint32_t ms = 0;
    bool never = false;
    int stage = 0;
};
static void r_ld(void *c, uint32_t off, uint8_t v) { Rec *r = (Rec *)c; r->count[off]++; r->val[off] = v; r->log.push_back("ld"); }
static uint8_t r_get(void *c) { return ((Rec *)c)->ctrl; }
static void r_set(void *c, uint8_t v) { Rec *r = (Rec *)c; r->ctrl = v; r->log.push_back(std::string("ctrl ") + std::to_string(v)); }
static uint8_t r_status(void *c)
{
    Rec *r = (Rec *)c;
    r->polls++;
    if (r->never) return 0;
    // b3 rises after the tables, and falls once b2 is clear
    return (r->ctrl & CTRL_LOAD_HOLD) && r->polls > 2 ? STATUS_LOAD_DONE : 0;
}
static void r_inval(void *c) { ((Rec *)c)->inval++; ((Rec *)c)->log.push_back("inval"); }
static uint32_t r_now(void *c) { return ((Rec *)c)->ms; }
static void r_delay(void *c, uint32_t ms) { ((Rec *)c)->ms += ms; }

struct MemT { std::map<uint32_t, uint8_t> m; };
static void m_write(void *c, uint32_t a, const uint8_t *p, uint32_t n) { MemT *m = (MemT *)c; for (uint32_t i = 0; i < n; i++) m->m[a + i] = p[i]; }
struct BP { std::vector<uint8_t> b; size_t pos = 0; };
static bool bp_rewind(void *c) { ((BP *)c)->pos = 0; return true; }
static uint32_t bp_read(void *c, uint8_t *d, uint32_t cap)
{
    BP *p = (BP *)c;
    uint32_t n = (uint32_t)std::min<size_t>(cap, p->b.size() - p->pos);
    memcpy(d, p->b.data() + p->pos, n);
    p->pos += n;
    return n;
}


// ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------
// L6..L10: the cartridge side of the loader, on the real machine and firmware packs of the pack writer with ROM files stood in for (every name exists, zeros, `size` bytes)
struct StandIn { uint32_t size = 2u << 20; };
static bool si_find(void *c, const char *name, const char *, uint32_t *size, uint32_t *token)
{
    if (!name || !*name || strcmp(name, "?") == 0) return false;
    *size = ((StandIn *)c)->size;
    *token = 0;
    return true;
}
static uint32_t si_read(void *, uint32_t, uint32_t, uint8_t *dst, uint32_t len) { memset(dst, 0, len); return len; }

static msxpack::Writer g_mw, g_fw;
static StandIn g_si;
struct PCtx { msxpack::Writer *w; bool fw; uint32_t index; };
static msxpack::Missing g_miss[64];
static uint32_t g_nmiss;
static bool pc_rewind(void *c)
{
    PCtx *p = (PCtx *)c;
    const msxpack::Io io = { &g_si, si_find, si_read };
    const int r = p->fw ? msxpack::writer_firmware(p->w, msxpack::REGION_EN, &io, g_miss, 64, &g_nmiss) : msxpack::writer_machine(p->w, p->index, &io, g_miss, 64, &g_nmiss);
    return r == msxpack::PACK_OK;
}
static uint32_t pc_read(void *c, uint8_t *dst, uint32_t cap) { return msxpack::writer_read(((PCtx *)c)->w, dst, cap); }

struct Blob { std::vector<uint8_t> b; };
static uint32_t blob_read(void *c, uint32_t off, uint8_t *dst, uint32_t len)
{
    const Blob *f = (const Blob *)c;
    if (off >= f->b.size()) return 0;
    const uint32_t n = (uint32_t)std::min<size_t>(len, f->b.size() - off);
    memcpy(dst, f->b.data() + off, n);
    return n;
}

// what a load wrote into system memory: a hash of the write stream (the writes of a stepped load are those of the one-shot load, in the same order), the count, the largest write
struct MemH {
    uint64_t h = 1469598103934665603ull, bytes = 0, calls = 0;
};
static void mh_write(void *c, uint32_t a, const uint8_t *p, uint32_t n)
{
    MemH *m = (MemH *)c;
    auto mix = [&](uint8_t v) { m->h = (m->h ^ v) * 1099511628211ull; };
    for (int i = 0; i < 4; i++) mix((uint8_t)(a >> (8 * i)));
    for (int i = 0; i < 4; i++) mix((uint8_t)(n >> (8 * i)));
    for (uint32_t i = 0; i < n; i++) mix(p[i]);
    m->bytes += n;
    m->calls++;
}

static uint32_t crc32_of(const std::vector<uint8_t> &v)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : v) {
        crc ^= b;
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xFFFFFFFFu;
}
static std::vector<uint8_t> make_db(const std::vector<std::pair<uint32_t, uint8_t>> &e)
{
    std::vector<uint8_t> d;
    for (auto &x : e) {
        for (int i = 0; i < 4; i++) d.push_back((uint8_t)(x.first >> (8 * i)));
        d.push_back(x.second);
        d.push_back(0); d.push_back(0); d.push_back(0);
    }
    return d;
}
// a ROM of zeros with `LD (addr),A` (32h lo hi) at the given file offsets
static std::vector<uint8_t> make_rom(uint32_t size, const std::vector<std::pair<uint32_t, uint16_t>> &stores)
{
    std::vector<uint8_t> r(size, 0);
    for (auto &s : stores) { r[s.first] = 0x32; r[s.first + 1] = (uint8_t)s.second; r[s.first + 2] = (uint8_t)(s.second >> 8); }
    return r;
}
// n stores to each address, spread out, starting at `at`
static std::vector<std::pair<uint32_t, uint16_t>> stores_to(std::initializer_list<uint16_t> addrs, int n, uint32_t at = 0x100)
{
    std::vector<std::pair<uint32_t, uint16_t>> v;
    for (int k = 0; k < n; k++)
        for (uint16_t a : addrs) { v.push_back({at, a}); at += 0x40; }
    return v;
}

struct Run {
    int err = 0, steps = 0;
    Result r{};
    MemH mem;
    std::string tab;                 // the loader page as write_tables wrote it
    uint8_t pct_last = 0;
    bool pct_mono = true;
    uint64_t worst_call = 0;
};
struct Setup {
    uint32_t index = 0;
    int bs = BS_MSX1;
    uint8_t typ[2] = {CART_TYP_EMPTY, CART_TYP_EMPTY};
    Blob rom[2], db;
    bool have_fw = true;
    uint8_t cfg[2] = {CFG_AUTO, CFG_AUTO};
    bool guess = false;
    bool zeroed = false;             // a Request that is all zero (what an older caller builds)
};
static void rec_ld(void *c, uint32_t off, uint8_t v) { ((std::map<uint32_t, uint8_t> *)c)->operator[](off) = v; }

// budget: 0 = build(); n>0 = load_begin, load_step(n) to the end (the bus is a fake that answers at once), load_end
static Run do_load(const Setup &st, uint32_t budget, bool via_load = false)
{
    static PCtx mp, fp;
    mp = PCtx{ &g_mw, false, st.index };
    fp = PCtx{ &g_fw, true, 0 };
    Run run;
    Request rq{};
    if (!st.zeroed) {
        rq.cart_cfg[0] = st.cfg[0];
        rq.cart_cfg[1] = st.cfg[1];
        rq.guess = st.guess;
    }
    rq.bitstream = st.bs;
    rq.cart_typ[0] = st.typ[0];
    rq.cart_typ[1] = st.typ[1];
    rq.mem_limit = 0x03EFF000 - 0x02000000;      // msxapp's SYS_LIMIT
    Sources src{};
    for (g_si.size = 512u << 10; g_si.size < (4u << 20) && !pc_rewind(&mp); g_si.size *= 2) {}      // the stand-in ROM the definition needs, as test_machine_app tries
    src.machine = { &mp, (uint32_t)msxpack::writer_size(&g_mw), [](void *c) { return pc_rewind(c); }, pc_read };
    if (st.have_fw) {
        pc_rewind(&fp);
        src.firmware = { &fp, (uint32_t)msxpack::writer_size(&g_fw), [](void *c) { return pc_rewind(c); }, pc_read };
    }
    Blob rom0 = st.rom[0], rom1 = st.rom[1], db = st.db;
    src.rom[0] = { &rom0, (uint32_t)rom0.b.size(), blob_read };
    src.rom[1] = { &rom1, (uint32_t)rom1.b.size(), blob_read };
    src.db = { &db, (uint32_t)db.b.size(), blob_read };
    src.mem = { &run.mem, mh_write };
    Loader l;
    init(&l);
    std::map<uint32_t, uint8_t> tab;
    if (budget == 0 && !via_load) {
        build(&l, rq, src, &run.r);
        run.err = run.r.error;
        Bus bus{};
        bus.ctx = &tab;
        bus.ld = rec_ld;
        write_tables(bus, run.r);
    } else {
        Rec rec;
        Bus bus{};
        bus.ctx = &rec;
        bus.ld = [](void *c, uint32_t off, uint8_t v) { ((Rec *)c)->val[off] = v; };
        bus.ctrl_get = r_get; bus.ctrl_set = r_set; bus.status = r_status; bus.inval = r_inval; bus.now_ms = r_now; bus.delay_ms = r_delay;
        if (via_load) {
            run.err = load(&l, bus, rq, src, &run.r);
        } else {
            run.err = load_begin(&l, bus, rq, src, &run.r);
            while (run.err == ERR_NONE) {
                const uint64_t before = run.mem.bytes;
                uint8_t pct = 0;
                const int e = load_step(&l, budget, &pct);
                run.worst_call = std::max<uint64_t>(run.worst_call, run.mem.bytes - before);
                run.steps++;
                if (e == LOAD_MORE) {
                    if (pct < run.pct_last || pct > 99) run.pct_mono = false;
                    run.pct_last = pct;
                    continue;
                }
                run.err = e;
                if (e == ERR_NONE && pct != 100) run.pct_mono = false;
                break;
            }
            run.err = load_end(&l, bus, &run.r);
        }
        tab = rec.val;
    }
    for (auto &kv : tab) { run.tab += std::to_string(kv.first); run.tab += ':'; run.tab += (char)kv.second; }
    return run;
}
static bool same(const Run &a, const Run &b)
{
    return a.err == b.err && (a.err != ERR_NONE || a.tab == b.tab) && a.mem.h == b.mem.h && a.mem.bytes == b.mem.bytes && a.r.fw_switch == b.r.fw_switch && memcmp(a.r.machine_id, b.r.machine_id, 32) == 0 &&
           a.r.rom_crc[0] == b.r.rom_crc[0] && a.r.rom_crc[1] == b.r.rom_crc[1] && a.r.ram_end == b.r.ram_end && a.r.main_ram_en == b.r.main_ram_en &&
           memcmp(a.r.cart_cfg, b.r.cart_cfg, 2) == 0 && memcmp(a.r.cart_how, b.r.cart_how, 2) == 0 && a.r.cart_slots == b.r.cart_slots && a.r.fdc_cart_dropped == b.r.fdc_cart_dropped &&
           memcmp(a.r.flash, b.r.flash, sizeof a.r.flash) == 0;
}

static void run_media_tests()
{
    const uint32_t NM = msxpack::machine_count();
    CHECK(NM == 252);
    // the machines of the msx bitstream: which have one cartridge slot, which two
    std::vector<uint32_t> own, own2;
    uint32_t two = NM, one = NM;
    for (uint32_t i = 0; i < NM; i++) {
        msxpack::MachineInfo mi;
        msxpack::machine_info(i, &mi);
        if (mi.bitstream == 2) own2.push_back(i);
        if (mi.bitstream != 1) continue;
        own.push_back(i);
        Setup st;
        st.index = i;
        const Run r = do_load(st, 0);
        if (r.err != ERR_NONE) continue;
        if (r.r.cart_slots == 3 && two == NM) two = i;
        if (r.r.cart_slots == 1 && one == NM) one = i;
    }
    CHECK(own.size() == 131 && own2.size() == 121);
    CHECK(two != NM);
    printf("     msx machine with both slots: %u, with slot A only: %u\n", two, one);

    // L6 the override. Baseline: the database names the id.
    const std::vector<uint8_t> romA = make_rom(128 << 10, stores_to({0x6000, 0x7000, 0x77FF}, 3));          // ASCII16 code
    const std::vector<uint8_t> romB = make_rom(256 << 10, stores_to({0x5000, 0x7000, 0x9000, 0xB000}, 3));  // Konami SCC code
    Setup base;
    base.index = two;
    base.typ[0] = base.typ[1] = CART_TYP_ROM;
    base.rom[0].b = romA;
    base.rom[1].b = romB;
    Setup viadb = base;
    viadb.db.b = make_db({{crc32_of(romA), 57}, {crc32_of(romB), 29}});
    const Run rdb = do_load(viadb, 0);
    CHECK(rdb.err == ERR_NONE && rdb.r.cart_cfg[0] == 57 && rdb.r.cart_cfg[1] == 29 && rdb.r.cart_how[0] == HOW_DB && rdb.r.cart_how[1] == HOW_DB);
    CHECK(rdb.r.rom_crc[0] == crc32_of(romA) && rdb.r.rom_crc[1] == crc32_of(romB));
    Setup ovr = base;                       // no database at all, the user chose
    ovr.cfg[0] = 57;
    ovr.cfg[1] = 29;
    const Run rov = do_load(ovr, 0);
    CHECK(rov.err == ERR_NONE && rov.r.cart_cfg[0] == 57 && rov.r.cart_cfg[1] == 29 && rov.r.cart_how[0] == HOW_CHOSEN && rov.r.cart_how[1] == HOW_CHOSEN);
    CHECK(rov.tab == rdb.tab && rov.mem.h == rdb.mem.h);           // the tables and the memory of the database route
    Setup ovr2 = viadb;                     // the choice beats a database entry, one slot at a time
    ovr2.cfg[0] = 50;
    const Run r2 = do_load(ovr2, 0);
    CHECK(r2.err == ERR_NONE && r2.r.cart_cfg[0] == 50 && r2.r.cart_how[0] == HOW_CHOSEN && r2.r.cart_cfg[1] == 29 && r2.r.cart_how[1] == HOW_DB);
    CHECK(r2.tab != rdb.tab);
    Setup ovr3 = base;
    ovr3.cfg[0] = 50;
    ovr3.cfg[1] = 52;
    const Run r3 = do_load(ovr3, 0);
    CHECK(r3.err == ERR_NONE && r3.r.cart_cfg[0] == 50 && r3.r.cart_cfg[1] == 52 && r3.tab != rov.tab);
    // CFG_AUTO, a zeroed request (cart_cfg 0 is no ROM configuration) and the id of a firmware cartridge search as before: no database, > 64 KiB, no guess
    Setup au = base;
    for (int k = 0; k < 3; k++) {
        au.zeroed = k == 1;
        au.cfg[0] = au.cfg[1] = k == 2 ? 5 : CFG_AUTO;
        const Run ra = do_load(au, 0);
        CHECK(ra.err == ERR_NO_CRC_DB);
    }
    // a chosen id with no firmware pack
    Setup nofw = ovr;
    nofw.have_fw = false;
    CHECK(do_load(nofw, 0).err == ERR_NOT_FW_CONF);

    // L7 the guess
    struct G { const char *name; std::vector<uint8_t> rom; uint8_t id; };
    const G gs[] = {
        {"Konami", make_rom(128 << 10, stores_to({0x6000, 0x8000, 0xA000}, 3)), 52},
        {"Konami SCC", make_rom(128 << 10, stores_to({0x5000, 0x7000, 0x9000, 0xB000}, 3)), 56},
        {"ASCII8", make_rom(128 << 10, stores_to({0x6000, 0x6800, 0x7000, 0x7800}, 3)), 50},
        {"ASCII16", make_rom(128 << 10, stores_to({0x6000, 0x7000, 0x77FF}, 3)), 51},
        {"ASCII16 with 6000 and 7000 only", make_rom(128 << 10, stores_to({0x6000, 0x7000}, 4)), 51},
        {"ASCII8 with the stores across the chunk edges", make_rom(64 << 10 | 0x8000, [] { auto v = stores_to({0x6000}, 1); v.push_back({16383, 0x6800}); v.push_back({32767, 0x7800}); v.push_back({49151, 0x6800}); return v; }()), 50},
    };
    for (const G &g : gs) {
        Setup s = base;
        s.rom[0].b = g.rom;
        s.rom[1].b.clear();
        s.guess = true;
        const Run rg = do_load(s, 0);
        printf("     guess %s: %s id %u\n", g.name, error_text(rg.err), rg.r.cart_cfg[0]);
        CHECK(rg.err == ERR_NONE && rg.r.cart_cfg[0] == g.id && rg.r.cart_how[0] == HOW_GUESS && rg.r.cart_how[1] == HOW_NONE);
        Setup d = s;                        // the database route with that id gives the same tables and memory
        d.guess = false;
        d.db.b = make_db({{crc32_of(g.rom), g.id}});
        const Run rd = do_load(d, 0);
        CHECK(rd.err == ERR_NONE && rd.tab == rg.tab && rd.mem.h == rg.mem.h && rd.r.cart_how[0] == HOW_DB);
        Setup n = s;                        // guess = false: as memory_upload (a database that lacks the ROM)
        n.guess = false;
        n.db.b = make_db({{0x12345678u, 50}});
        CHECK(do_load(n, 0).err == ERR_NO_CRC_FOUND);
        n.db.b.clear();
        CHECK(do_load(n, 0).err == ERR_NO_CRC_DB);
        // the guess steps over a database that lacks the ROM too
        s.db.b = make_db({{0x12345678u, 50}});
        const Run rs = do_load(s, 0);
        CHECK(rs.err == ERR_NONE && rs.r.cart_cfg[0] == g.id && rs.r.cart_how[0] == HOW_GUESS);
    }
    {
        Setup s = base;                     // no evidence: nothing to guess from
        s.rom[0].b = make_rom(128 << 10, {});
        s.rom[1].b.clear();
        s.guess = true;
        CHECK(do_load(s, 0).err == ERR_NO_CRC_DB);
        s.db.b = make_db({{0x12345678u, 50}});
        CHECK(do_load(s, 0).err == ERR_NO_CRC_FOUND);
        s.rom[0].b = make_rom(128 << 10, stores_to({0x6000}, 1));          // one shared store is not enough
        CHECK(do_load(s, 0).err == ERR_NO_CRC_FOUND);
        s.rom[0].b = make_rom(128 << 10, stores_to({0x1234, 0x4000, 0xC000}, 8));
        CHECK(do_load(s, 0).err == ERR_NO_CRC_FOUND);
        s.have_fw = false;                  // a guess with no firmware pack: no configuration to take
        s.rom[0].b = gs[0].rom;
        CHECK(do_load(s, 0).err == ERR_NOT_FW_CONF);
    }

    // L8 header and database; the plain ROM never guesses
    {
        std::vector<uint8_t> plain = make_rom(32 << 10, {});
        plain[0] = 'A'; plain[1] = 'B'; plain[2] = 0x10; plain[3] = 0x40;
        Setup s = base;
        s.rom[0].b = plain;
        s.rom[1].b.clear();
        for (int g = 0; g < 2; g++) {
            s.guess = g;
            const Run rp = do_load(s, 0);
            CHECK(rp.err == ERR_NONE && rp.r.cart_cfg[0] == 21 && rp.r.cart_how[0] == HOW_HEADER);
        }
        std::vector<uint8_t> p0 = plain;    // an 8000h header: init in page 2
        p0[3] = 0x80;
        s.rom[0].b = p0;
        const Run r8 = do_load(s, 0);
        CHECK(r8.err == ERR_NONE && r8.r.cart_cfg[0] == 22 && r8.r.cart_how[0] == HOW_HEADER);
        s.db.b = make_db({{crc32_of(p0), 33}});
        const Run rh = do_load(s, 0);
        CHECK(rh.err == ERR_NONE && rh.r.cart_cfg[0] == 33 && rh.r.cart_how[0] == HOW_DB);
        // a firmware cartridge or an empty slot: no ROM walked
        Setup f = base;
        f.typ[0] = 2;                       // FM-PAC
        f.typ[1] = CART_TYP_EMPTY;
        const Run rf = do_load(f, 0);
        CHECK(rf.r.cart_cfg[0] == CFG_AUTO && rf.r.cart_how[0] == HOW_NONE && rf.r.cart_how[1] == HOW_NONE && rf.r.cart_slots == 3);
    }
    // cart_slots and the slot a one-slot machine lacks
    if (one != NM) {
        Setup s = ovr;
        s.index = one;
        const Run r1 = do_load(s, 0);
        CHECK(r1.err == ERR_NONE && r1.r.cart_slots == 1 && r1.r.cart_how[1] == HOW_NONE && r1.r.rom_crc[1] == 0 && r1.r.rom_crc[0] != 0);
    }
    uint32_t dropped = 0, with_how = 0, bad_how = 0;
    for (uint32_t i : own) {
        Setup s;
        s.index = i;
        s.typ[0] = 5;                       // VY0010, the FDC cartridge
        const Run rf = do_load(s, 0);
        dropped += rf.r.fdc_cart_dropped;
        if (rf.r.fdc_cart_dropped && (rf.r.cart_how[0] != HOW_NONE || rf.err != ERR_NONE)) bad_how++;
        s = Setup();
        s.index = i;
        s.typ[0] = s.typ[1] = CART_TYP_ROM;
        s.rom[0].b = gs[3].rom;
        s.rom[1].b = gs[1].rom;
        s.guess = true;
        const Run rr = do_load(s, 0);
        for (int c = 0; c < 2; c++) {
            if (rr.err == ERR_NONE && rr.r.cart_how[c] != HOW_NONE) { with_how++; bad_how += !(rr.r.cart_slots >> c & 1); }
            if (rr.err == ERR_NONE && !(rr.r.cart_slots >> c & 1)) bad_how += rr.r.cart_how[c] != HOW_NONE;
        }
    }
    printf("     machines whose own FDC dropped the FDC cartridge: %u, ROM cartridges walked: %u\n", dropped, with_how);
    CHECK(dropped > 0 && with_how > 100 && bad_how == 0);

    // cart_slots against the machine definitions: the slots whose XML names a <cart>A</cart> / <cart>B</cart> (every machine of both bitstreams)
    {
        uint32_t checked = 0, bad = 0, a_only = 0, none = 0;
        for (uint32_t i = 0; i < NM; i++) {
            msxpack::MachineInfo mi;
            msxpack::machine_info(i, &mi);
            std::ifstream xf(std::string("cores/msx/app/data/msx_mister/tools/CreateMSXpack/Computer/") + mi.id + ".xml");
            std::stringstream xs;
            xs << xf.rdbuf();
            const std::string x = xs.str();
            const uint8_t want = (x.find("<cart>A</cart>") != std::string::npos ? 1 : 0) | (x.find("<cart>B</cart>") != std::string::npos ? 2 : 0);
            Setup st;
            st.index = i;
            st.bs = mi.bitstream;
            const Run r = do_load(st, 0);
            checked++;
            bad += x.empty() || r.err != ERR_NONE || r.r.cart_slots != want;
            a_only += want == 1;
            none += want == 0;
        }
        printf("     cart_slots equal to the XML for %u machines (%u with slot A only, %u without a slot)\n", checked, a_only, none);
        CHECK(checked == 252 && bad == 0 && a_only == 25 && none == 2);
    }
    // the largest machines with two 8 MiB cartridges (the most the app accepts) fit the system memory below the hand-over page
    {
        uint32_t worst = 0, worst_i = 0;
        for (uint32_t i = 0; i < NM; i++) {
            msxpack::MachineInfo mi;
            msxpack::machine_info(i, &mi);
            Setup st;
            st.index = i;
            st.bs = mi.bitstream;
            const Run r = do_load(st, 0);
            if (r.r.ram_end > worst) { worst = r.r.ram_end; worst_i = i; }
        }
        Setup st;
        st.index = worst_i;
        st.bs = 2;
        st.typ[0] = st.typ[1] = CART_TYP_ROM;
        st.rom[0].b.assign(8u << 20, 0);
        st.rom[1].b.assign(8u << 20, 0);
        st.cfg[0] = st.cfg[1] = 50;
        const Run r = do_load(st, 0);
        printf("     largest machine %u: %u bytes; with two 8 MiB cartridges: %s, memory used %u\n", worst_i, worst, error_text(r.err), r.r.ram_end);
        CHECK(r.err == ERR_NONE && r.r.ram_end < 0x03EFF000 - 0x02000000);
        st.rom[0].b.assign(16u << 20, 0);                                // 16 MiB each (the loader's own limit) does not fit, and says so
        st.rom[1].b.assign(16u << 20, 0);
        CHECK(do_load(st, 0).err == ERR_NO_MEMORY);
    }

    // rom_cfgs against cart_device.json (ids >= 20, without Yamanooto)
    {
        std::ifstream jf("cores/msx/app/data/msx_mister/tools/CreateMSXpack/cart_device.json");
        std::stringstream js;
        js << jf.rdbuf();
        const std::string j = js.str();
        std::map<int, std::string> want;
        for (size_t p = j.find('"'); p != std::string::npos;) {
            const size_t q = j.find('"', p + 1);
            const size_t c = j.find(':', q);
            if (q == std::string::npos || c == std::string::npos) break;
            const int id = atoi(j.c_str() + c + 1);
            if (id >= 20 && id != 37) want[id] = j.substr(p + 1, q - p - 1);
            p = j.find('"', c);
        }
        uint32_t n = 0;
        const RomCfg *rc = rom_cfgs(&n);
        bool eq = n == want.size();
        for (uint32_t k = 0; k < n && eq; k++) eq = want.count(rc[k].id) && want[rc[k].id] == rc[k].name;
        CHECK(want.size() == 32 && eq);
        CHECK(rom_cfgs(nullptr) == rc);
    }

    // L9 stepped = one-shot
    {
        uint32_t checked = 0, bad = 0, not_one = 0, errs = 0;
        for (int variant = 0; variant < 4; variant++) {           // 0, 1: the msx machines empty / with ROMs; 2, 3: the msx2 machines
            for (uint32_t i : variant >= 2 ? own2 : own) {
                Setup s;
                s.index = i;
                s.bs = variant >= 2 ? BS_MSX2 : BS_MSX1;
                if (variant & 1) {
                    s.typ[0] = s.typ[1] = CART_TYP_ROM;
                    s.rom[0].b = gs[3].rom;
                    s.rom[1].b = gs[0].rom;
                    s.guess = true;
                }
                const Run a = do_load(s, 0);
                const Run b = do_load(s, 20000);
                checked++;
                errs += a.err != ERR_NONE;
                if (!same(a, b) || !b.pct_mono) { bad++; printf("  machine %u variant %d: one-shot err %d, stepped err %d, mem %d, tab %d, pct %d\n", i, variant, a.err, b.err, a.mem.h == b.mem.h, a.tab == b.tab, b.pct_mono); }
                not_one += b.steps > 1;
            }
        }
        printf("     %u loads compared, %u with an error, %u took more than one step\n", checked, errs, not_one);
        CHECK(bad == 0 && checked == 2 * (own.size() + own2.size()) && errs == 0 && not_one == checked);
        // budgets, on a machine with two cartridges and bigger ROMs
        Setup s = base;
        s.rom[0].b = make_rom(1 << 20, stores_to({0x6000, 0x7000, 0x77FF}, 3));
        s.rom[1].b = make_rom(512 << 10, stores_to({0x6000, 0x8000, 0xA000}, 3));
        s.guess = true;
        const Run one_shot = do_load(s, 0);
        CHECK(one_shot.err == ERR_NONE && one_shot.r.cart_cfg[0] == 51 && one_shot.r.cart_cfg[1] == 52);
        const Run viaload = do_load(s, 0, true);
        CHECK(same(one_shot, viaload));                                  // load() = begin, step to the end, end
        const uint32_t budgets[] = {1, 4096, 16384, 100000, 1 << 20, 0x7FFFFFFF};
        for (uint32_t bu : budgets) {
            const Run st = do_load(s, bu);
            printf("     budget %u: %d calls, largest %llu bytes\n", bu, st.steps, (unsigned long long)st.worst_call);
            CHECK(same(one_shot, st) && st.pct_mono);
            CHECK(st.worst_call <= (uint64_t)bu + 16384);
            if (bu <= 100000) CHECK(st.steps > 10);
            if (bu == 0x7FFFFFFF) CHECK(st.steps == 1);
        }
        // the firmware cartridge copies (FM-PAC out of the firmware pack) are steps too
        Setup f = base;
        f.typ[0] = 2;
        f.typ[1] = CART_TYP_EMPTY;
        const Run f0 = do_load(f, 0), f1 = do_load(f, 1);
        CHECK(f0.err == ERR_NONE && same(f0, f1) && f1.steps > 5);
        // an error ends the steps: the same code, and load_end repeats it
        Setup e = base;
        e.rom[0].b = make_rom(64 << 10 | 0x4000, {});
        e.rom[1].b.clear();
        const Run e0 = do_load(e, 0), e1 = do_load(e, 4096);
        CHECK(e0.err == ERR_NO_CRC_DB && e1.err == ERR_NO_CRC_DB);
        // load_step before load_begin, load_end before the walk is over
        Loader l;
        init(&l);
        uint8_t pct;
        CHECK(load_step(&l, 0, &pct) == ERR_IO);
        Rec rec;
        Bus bus{};
        bus.ctx = &rec; bus.ld = r_ld; bus.ctrl_get = r_get; bus.ctrl_set = r_set; bus.status = r_status; bus.inval = r_inval; bus.now_ms = r_now; bus.delay_ms = r_delay;
        Result res;
        CHECK(load_end(&l, bus, &res) == ERR_IO && rec.inval == 0);
    }

    // the defaults: a zeroed Request, CFG_AUTO and guess = false search as memory_upload (same result on all machines, with ROMs that have a database entry)
    {
        uint32_t bad = 0;
        for (uint32_t i : own) {
            Setup s;
            s.index = i;
            s.typ[0] = s.typ[1] = CART_TYP_ROM;
            s.rom[0].b = gs[2].rom;
            s.rom[1].b = gs[3].rom;
            s.db.b = make_db({{crc32_of(gs[2].rom), 50}, {crc32_of(gs[3].rom), 51}});
            Setup z = s;
            z.zeroed = true;
            const Run a = do_load(s, 0), b = do_load(z, 0);
            bad += !same(a, b);
        }
        CHECK(bad == 0);
    }

    // L10 after_reset
    {
        struct Ord {
            Rec rec;
            std::vector<std::string> log;
            int polls_at_after = -1;
            uint8_t status_at_after = 0xFF;
        };
        static Ord o;
        o = Ord();
        Bus bus{};
        bus.ctx = &o;
        bus.ld = [](void *c, uint32_t, uint8_t) { ((Ord *)c)->log.push_back("ld"); };
        bus.ctrl_get = [](void *c) { return ((Ord *)c)->rec.ctrl; };
        bus.ctrl_set = [](void *c, uint8_t v) { Ord *x = (Ord *)c; x->rec.ctrl = v; x->log.push_back("ctrl " + std::to_string(v)); };
        bus.status = [](void *c) { return r_status(&((Ord *)c)->rec); };
        bus.inval = [](void *c) { ((Ord *)c)->log.push_back("inval"); };
        bus.now_ms = [](void *c) { return r_now(&((Ord *)c)->rec); };
        bus.delay_ms = [](void *c, uint32_t ms) { r_delay(&((Ord *)c)->rec, ms); };
        bus.after_reset = [](void *c) { Ord *x = (Ord *)c; x->status_at_after = r_status(&x->rec); x->log.push_back("after"); };
        Setup s = base;
        s.rom[0].b = gs[0].rom;
        s.rom[1].b.clear();
        s.guess = true;
        static PCtx mp, fp;
        mp = PCtx{ &g_mw, false, s.index };
        fp = PCtx{ &g_fw, true, 0 };
        pc_rewind(&mp);
        pc_rewind(&fp);
        Request rq{};
        rq.bitstream = BS_MSX1;
        rq.cart_typ[0] = CART_TYP_ROM;
        rq.cart_typ[1] = CART_TYP_EMPTY;
        rq.cart_cfg[0] = rq.cart_cfg[1] = CFG_AUTO;
        rq.guess = true;
        rq.mem_limit = 0x03EFF000 - 0x02000000;      // msxapp's SYS_LIMIT
        Blob rom = s.rom[0], none;
        MemH mh;
        Sources src{};
        src.machine = { &mp, (uint32_t)msxpack::writer_size(&g_mw), [](void *c) { return pc_rewind(c); }, pc_read };
        src.firmware = { &fp, (uint32_t)msxpack::writer_size(&g_fw), [](void *c) { return pc_rewind(c); }, pc_read };
        src.rom[0] = { &rom, (uint32_t)rom.b.size(), blob_read };
        src.mem = { &mh, mh_write };
        Loader l;
        init(&l);
        Result res;
        CHECK(load_begin(&l, bus, rq, src, &res) == ERR_NONE);
        uint8_t pct;
        int e;
        while ((e = load_step(&l, 50000, &pct)) == LOAD_MORE) {}
        CHECK(e == ERR_NONE && std::count(o.log.begin(), o.log.end(), "after") == 0);       // not before the end
        CHECK(load_end(&l, bus, &res) == ERR_NONE);
        CHECK(std::count(o.log.begin(), o.log.end(), "after") == 1 && o.log.back() == "inval" && o.log[o.log.size() - 2] == "after");
        CHECK(o.status_at_after == 0 && (o.rec.ctrl & CTRL_LOAD_HOLD) == 0 && (o.rec.ctrl & CTRL_RESET_HOLD));        // b3 had fallen, b2 clear, the reset still held
        size_t last_ld = 0, rel = 0;
        for (size_t i = 0; i < o.log.size(); i++) { if (o.log[i] == "ld") last_ld = i; if (o.log[i] == "ctrl 1") rel = i; }
        CHECK(o.log[0] == "ctrl 5" && rel > last_ld && rel < o.log.size() - 2);
        // the same through load(), and with a status that never falls or comes: no after_reset
        o = Ord();
        init(&l);
        CHECK(load(&l, bus, rq, src, &res) == ERR_NONE && std::count(o.log.begin(), o.log.end(), "after") == 1);
        o = Ord();
        o.rec.never = true;
        init(&l);
        CHECK(load(&l, bus, rq, src, &res) == ERR_IO && std::count(o.log.begin(), o.log.end(), "after") == 0);
        o = Ord();
        rq.guess = false;
        init(&l);
        CHECK(load(&l, bus, rq, src, &res) == ERR_NO_CRC_DB && std::count(o.log.begin(), o.log.end(), "after") == 0 && std::count(o.log.begin(), o.log.end(), "inval") == 0);
    }
}

int main()
{
    // L1
    std::ifstream f("cores/msx/rtl/msx_package.sv");
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string pkg = ss.str();
    CHECK(!pkg.empty());
    CHECK(enum_pos(pkg, "device_t", "DEV_NONE") == id::DEV_NONE);
    CHECK(enum_pos(pkg, "device_t", "DEV_OPLL") == id::DEV_OPLL);
    CHECK(enum_pos(pkg, "device_t", "DEV_SCC") == id::DEV_SCC);
    CHECK(enum_pos(pkg, "device_t", "DEV_WD2793") == id::DEV_WD2793);
    CHECK(enum_pos(pkg, "device_t", "DEV_MSX2_RAM") == id::DEV_MSX2_RAM);
    CHECK(enum_pos(pkg, "device_t", "DEV_LATCH_PORT") == id::DEV_LATCH_PORT);
    CHECK(enum_pos(pkg, "device_t", "DEV_PSG") == id::DEV_PSG);
    CHECK(enum_pos(pkg, "device_t", "DEV_RESET_STATUS") == id::DEV_RESET_STATUS);
    CHECK(enum_pos(pkg, "device_t", "DEV_TC8566AF") == id::DEV_TC8566AF);
    CHECK(enum_pos(pkg, "device_t", "DEV_OPM") == id::DEV_OPM);
    CHECK(enum_pos(pkg, "device_t", "DEV_DAC") == id::DEV_DAC);
    CHECK(enum_pos(pkg, "device_t", "DEV_OPL4") == id::DEV_OPL4);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_OFFSET") == id::MAPPER_OFFSET);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_ASCII16X") == id::MAPPER_ASCII16X);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_KUC") == id::MAPPER_KUC);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_YAMANOOTO") == id::MAPPER_YAMANOOTO);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_MFRSD3") == id::MAPPER_MFRSD3);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_MFRSD1") == id::MAPPER_MFRSD1);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_FSA1FM1") == id::MAPPER_FSA1FM1);
    CHECK(enum_pos(pkg, "mapper_typ_t", "MAPPER_PANASONIC_RAM") == id::MAPPER_PANASONIC_RAM);
    CHECK(enum_pos(pkg, "block_t", "BLOCK_RAM") == id::BLOCK_RAM);
    CHECK(enum_pos(pkg, "block_t", "BLOCK_FLASH") == id::BLOCK_FLASH);
    CHECK(enum_pos(pkg, "block_t", "BLOCK_REF_SHARED_MEM") == id::BLOCK_REF_SHARED_MEM);
    CHECK(enum_pos(pkg, "block_t", "BLOCK_EXPANDER") == id::BLOCK_EXPANDER);
    CHECK(enum_pos(pkg, "conf_t", "CONF_END") == id::CONF_END);
    CHECK(enum_pos(pkg, "conf_t", "CONF_ID") == id::CONF_ID);
    CHECK(enum_pos(pkg, "cart_typ_t", "CART_TYP_ROM") == CART_TYP_ROM);
    CHECK(enum_pos(pkg, "cart_typ_t", "CART_TYP_EMPTY") == CART_TYP_EMPTY);
    CHECK(enum_pos(pkg, "error_t", "ERR_ROM_TOO_BIG") == ERR_ROM_TOO_BIG);
    CHECK(enum_pos(pkg, "error_t", "ERR_NO_MEMORY") == ERR_NO_MEMORY);
    CHECK(enum_pos(pkg, "error_t", "ERR_NOT_FW_CONF") == ERR_NOT_FW_CONF);

    // L2: every table byte once, decoding back
    Result r;
    memset(&r, 0, sizeof r);
    for (int i = 0; i < 64; i++) r.t.lay[i] = 0x91234u + (uint32_t)i * 0x1111u & 0xFFFFF;
    for (int i = 0; i < 16; i++) r.t.ram[i] = 0x123456789ABCull * (i + 1) & ((1ull << 45) - 1);
    r.t.fw_block = 0x8000000000000201ull;
    for (int i = 0; i < 4; i++) { r.t.sram[i].addr = 0x7654321u + i; r.t.sram[i].size = (uint16_t)(0xA5A0 + i); r.t.exp[i].en = i & 1; r.t.exp[i].wo = i & 2; r.t.exp[i].init = (uint8_t)(0x10 + i); }
    for (int i = 0; i < 8; i++) { r.t.iomem[i].memory = 0x1234567u + i; r.t.iomem[i].size = (uint8_t)(0x40 + i); }
    r.t.config = 0xABCD;
    for (int g = 0; g < 32; g++) for (int k = 0; k < 3; k++) r.t.dev[g][k] = Device{(uint8_t)(g * 3 + k), (uint8_t)(g ^ k), (uint8_t)(g + 7 * k), (uint8_t)(k + 1), (uint8_t)(g & 7), (bool)((g + k) & 1)};
    Rec rec;
    Bus bus{};
    bus.ctx = &rec;
    bus.ld = r_ld;
    write_tables(bus, r);
    bool once = true, inside = true;
    for (auto &kv : rec.count) { once = once && kv.second == 1; inside = inside && kv.first < LD_PAGE_BYTES; }
    CHECK(once && inside);
    CHECK(rec.count.size() == 64 * 3 + 16 * 6 + 8 + 4 * 6 + 8 * 5 + 4 * 2 + 2 + 96 * 4);
    uint32_t lay5 = rec.val[LD_LAY + 4 * 5] | rec.val[LD_LAY + 4 * 5 + 1] << 8 | rec.val[LD_LAY + 4 * 5 + 2] << 16;
    CHECK(lay5 == r.t.lay[5]);
    uint64_t ram7 = 0;
    for (int b = 5; b >= 0; b--) ram7 = ram7 << 8 | rec.val[LD_RAM + 8 * 7 + b];
    CHECK(ram7 == r.t.ram[7]);
    CHECK(rec.val[LD_FWBLK] == 0x01 && rec.val[LD_FWBLK + 7] == 0x80 && rec.val[LD_FWBLK + 1] == 0x02);
    CHECK(rec.val[LD_CONFIG] == 0xCD && rec.val[LD_CONFIG + 1] == 0xAB);
    CHECK(rec.val[LD_DEV + 4 * (5 * 4 + 2) + 3] == (uint8_t)((((5 + 2) & 1) ? 0x40 : 0) | (5 & 7) << 3 | 3));

    // L3: a pack of one RAM block of four pages, the end record
    BP mp;
    mp.b = {'M', 'S', 'x', 0, 0, 0, 0, 0,
            0x00, 0x03, 0x00, 4, 0, 0, 0, 0,          // CONF_BLOCK slot 0, pages 0-3, BLOCK_RAM, 4 x 16 KiB, pattern 0 (FFh)
            0x07, 0, 0, 0, 0, 0, 0, 0};               // CONF_END
    Loader l;
    init(&l);
    MemT mem;
    Request rq{};
    rq.bitstream = BS_MSX1;
    rq.cart_typ[0] = rq.cart_typ[1] = CART_TYP_EMPTY;
    Sources src{};
    src.machine = {&mp, (uint32_t)mp.b.size(), bp_rewind, bp_read};
    src.mem = {&mem, m_write};
    Result out;
    build(&l, rq, src, &out);
    CHECK(out.error == ERR_NONE);
    CHECK(out.ram_end == 65536 && mem.m.size() == 65536 && mem.m[0] == 0xFF && mem.m[65535] == 0xFF);
    CHECK(((out.t.lay[0] >> 3) & 63) == (uint32_t)id::MAPPER_OFFSET && ((out.t.lay[2] >> 12) & 3) == 2 && ((out.t.lay[3] >> 16) & 15) == 0);
    CHECK((out.t.ram[0] >> 18) == 0 && ((out.t.ram[0] >> 1) & 0x1FFFF) == 8 && !(out.t.ram[0] & 1));

    // L4
    Rec seq;
    Bus b2{};
    b2.ctx = &seq; b2.ld = r_ld; b2.ctrl_get = r_get; b2.ctrl_set = r_set; b2.status = r_status; b2.inval = r_inval; b2.now_ms = r_now; b2.delay_ms = r_delay;
    mp.pos = 0;
    Loader l2;
    init(&l2);
    Result o2;
    CHECK(load(&l2, b2, rq, src, &o2) == ERR_NONE);
    CHECK(seq.log.size() > 10 && seq.log[0] == "ctrl 5");                       // b0 and b2 first
    size_t last_ld = 0;
    for (size_t i = 0; i < seq.log.size(); i++) if (seq.log[i] == "ld") last_ld = i;
    CHECK(seq.log[last_ld + 1] == "ctrl 1");                                    // b2 released after the tables and the wait
    CHECK(seq.log.back() == "inval" && seq.ctrl == 1);
    Rec never;
    never.never = true;
    Bus b3 = b2;
    b3.ctx = &never;
    mp.pos = 0;
    init(&l2);
    CHECK(load(&l2, b3, rq, src, &o2) == ERR_IO);

    // L5
    rq.mem_limit = 40000;
    mp.pos = 0;
    mem.m.clear();
    init(&l);
    build(&l, rq, src, &out);
    CHECK(out.error == ERR_NO_MEMORY && mem.m.size() == 40000);
    for (int e = 0; e <= ERR_BUFFER; e++) CHECK(error_text(e) && error_text(e)[0]);

    run_media_tests();
    printf(fails ? "FAILED\n" : "PASS\n");
    return fails != 0;
}
