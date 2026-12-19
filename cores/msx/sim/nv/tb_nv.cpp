// SPDX-License-Identifier: GPL-3.0-or-later
// The equivalence bench of WP-R2, C++ side (tb_nv.sv, docs/specs/msx-architecture.md 4.5 and 9.2): the same machine run through nvram + nvram_hps (arm A, scripted Main_MiSTer and HPS, here) and through
// msx_devram + the app model nv_app.cc (arm B), then the images each wrote, byte by byte, and the state each load leaves. Heavy: run it in night mode (nv.sh).
//   tb_nv [--control N] [--scenario S] [--rounds R] [--seed X]
// Controls (each must turn the bench red): 1 the app reads system memory with the write queue not empty, 2 the app leaves an owner out of a save, 3 one byte of an image changed,
// 4 the window term of the gate tied 0 (the save never starts under halt), 5 the CPU hold not shown (the check "READY implies the CPU is held" fires), 6 a dirty owner masked out of a DIRTY save,
// 7 the FLASH readback expects one field byte one bit wider (byte 4: 0Fh), 8 the flash write ends before the window's FLMAP write instead of being held across it (the window's byte then
// overwrites the mark, the check of (b) must see the lost bit).
// Besides the images, three paths of msx_devram that no image reaches (review m1-turn4 R8), once per scenario after the first load: (a) the FLASH table read back, (b) a window write of FLMAP
// while a flash write's mark waits for FLMAP's port, (c) two flash areas that overlap (scenario "overlap": one write hits two entries, two marks wait at once).
#include "Vtb_nv.h"
#include "verilated.h"
#include "nv_app.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <deque>
#include <string>
#include <vector>

static Vtb_nv *t;
static uint64_t now_ps = 0, nx_cpu = 5000, nx_free = 23280, nx_a = 30000;
static bool cpu_lvl = false, free_lvl = false, a_lvl = false;
static uint64_t free_edges = 0;
static int fails = 0, control = 0;
static std::mt19937 rng(1);

#define CHECK(c, ...) do { if (!(c)) { printf("FAIL  "); printf(__VA_ARGS__); printf("\n"); fails++; } } while (0)

// ---- the memories: one per arm (the SRAM of the cartridges and of the machine, the flash areas). B's writes land late, as the DDR2 write queue's do (STATUS b7)
static const size_t MEM = 0x600000;
static std::vector<uint8_t> memA(MEM), memB(MEM);
struct QW { uint64_t due; uint32_t a; uint8_t v; };
static std::deque<QW> qB;
static const int QDELAY = 300;                                    // msx_free edges

static void setw(uint32_t *w, int pos, int len, uint64_t v)
{
    for (int i = 0; i < len; i++) {
        int b = pos + i;
        if ((v >> i) & 1) w[b >> 5] |= 1u << (b & 31); else w[b >> 5] &= ~(1u << (b & 31));
    }
}

// ---- A's backup channel: a request is taken at the edge after it is seen, a read answers behind that edge
static uint32_t a_rdaddr = 0;
static void a_mem_at_edge()
{
    if (t->a_ram_req) {
        if (t->a_ram_rnw) a_rdaddr = t->a_ram_addr; else memA[t->a_ram_addr % MEM] = t->a_ram_din;
    }
}

// ---- the clock engine: cpu_clk 100 MHz, msx_free 21.477 MHz, arm A's clock at the machine's rate with another phase; msx_clk = msx_free gated by `run` (BUFGCE)
static void toggle_one()
{
    uint64_t m = nx_cpu < nx_free ? nx_cpu : nx_free;
    if (nx_a < m) m = nx_a;
    now_ps = m;
    if (m == nx_cpu)  { cpu_lvl = !cpu_lvl; t->cpu_clk = cpu_lvl; nx_cpu += 5000; }
    if (m == nx_free) {
        free_lvl = !free_lvl;
        if (free_lvl) { bool r = t->run; t->msx_free = 1; t->clk_b = r; free_edges++; } else { t->msx_free = 0; t->clk_b = 0; }
        nx_free += 23280;
    }
    if (m == nx_a) {
        a_lvl = !a_lvl;
        if (a_lvl) { a_mem_at_edge(); }
        t->clk_a = a_lvl; nx_a += 23280;
    }
    t->eval();
    if (m == nx_a - 23280 && a_lvl) t->a_ram_dout = memA[a_rdaddr % MEM], t->eval();
    if (free_lvl && m == nx_free - 23280) {
        while (!qB.empty() && qB.front().due <= free_edges) { memB[qB.front().a % MEM] = qB.front().v; qB.pop_front(); }
    }
}
static void edge_cpu() { do toggle_one(); while (!(cpu_lvl && now_ps == nx_cpu - 5000)); }
static void edge_a()   { do toggle_one(); while (!(a_lvl && now_ps == nx_a - 23280)); }
static void edge_b()   { for (int guard = 0; guard < 100000; guard++) { toggle_one(); if (free_lvl && t->clk_b && now_ps == nx_free - 23280) return; } }

// ---- arm B's outside: the app model's NvIo over the register window
struct BIo : NvIo {
    bool closing = false;                                          // CTRL b0 was cleared: READY lags the machine side by its two flops, the check is off until the next OPEN
    void wr(unsigned off, uint8_t v) override { if (off == NV_CTRL) closing = !(v & 1); t->nv_we = 1; t->nv_off = off; t->nv_wdata = v; edge_cpu(); t->nv_we = 0; }
    uint8_t rd(unsigned off) override {
        t->nv_off = off; t->nv_re = 1; edge_cpu(); t->nv_re = 0;
        uint8_t v = t->nv_rdata;
        if (off == NV_STATUS && (v & NVS_READY) && !closing) CHECK(t->b_pause, "the window reads READY while the CPU is not held");
        return v;
    }
    void idle(int n) override { for (int i = 0; i < n; i++) edge_cpu(); }
    uint8_t mem_rd(uint32_t a) override { return memB[a % MEM]; }
    void mem_wr(uint32_t a, uint8_t v) override { memB[a % MEM] = v; }
    bool mem_queue_empty() override { return qB.empty(); }
} bio;

// ---- the CPU's I/O cycles and write notices, to both arms (each at its own clock)
static void io_cycle(uint16_t addr, uint8_t data)
{
    t->a_iorq = 1; t->a_wr = 1; t->a_addr = addr; t->a_data = data; edge_a();
    t->a_iorq = 0; t->a_wr = 0; edge_a();
    t->b_iorq = 1; t->b_wr = 1; t->b_addr = addr; t->b_data = data; edge_b();
    t->b_iorq = 0; t->b_wr = 0; edge_b();
}
static void notice(int ownerbit, uint32_t a, uint8_t v, bool flash)
{
    memA[a % MEM] = v;
    qB.push_back({free_edges + QDELAY, a, v});
    if (flash) { t->a_fl_we = 1; t->a_fl_addr = a; t->b_fl_we = 1; t->b_fl_addr = a; }
    else       { t->a_sram_wr = 1 << ownerbit; t->b_sram_wr = 1 << ownerbit; }
    edge_a(); edge_a(); edge_a();
    edge_b(); edge_b(); edge_b();
    t->a_fl_we = t->b_fl_we = 0; t->a_sram_wr = t->b_sram_wr = 0;
    edge_a(); edge_a(); edge_b(); edge_b();
}

static void stimulate(const NvCfg &c, int n, bool last_sram)
{
    for (int i = 0; i < n; i++) {
        int k = rng() % 7;
        if (k == 0 && c.matsu) {
            io_cycle(0x40, 0x08); io_cycle(0x47, rng() & 0xFF); io_cycle(0x48, (rng() & 3) ? 0x00 : 0x08);   // address in 0-7FF mostly
            int m = 1 + rng() % 4; for (int j = 0; j < m; j++) io_cycle(0x49, rng() & 0xFF);
        } else if (k == 1 && c.s1985) {
            io_cycle(0x40, 0xFE); io_cycle(0x41, rng() & 15); io_cycle(0x42, rng() & 0xFF);
        } else if (k == 2 && c.rtc) {
            io_cycle(0xB4, 13); io_cycle(0xB5, 2 + (rng() & 1));
            int m = 1 + rng() % 3; for (int j = 0; j < m; j++) { io_cycle(0xB4, rng() % 13); io_cycle(0xB5, rng() & 0xFF); }
            io_cycle(0xB4, 13); io_cycle(0xB5, 0);
        } else if (k == 3 || k == 4) {
            int o = rng() % 3;
            if (c.sram_kb[o]) notice(o == 0 ? 3 : o, c.sram_addr[o] + rng() % (c.sram_kb[o] * 1024), rng() & 0xFF, false);
        } else if (k == 5) {
            int a = rng() % 4;
            if (c.fa[a].en) { uint32_t off = (rng() % (c.fa[a].size << 13)); notice(0, c.fa[a].addr + off, rng() & 0xFF, true); }
        }
    }
    if (last_sram) for (int o = 0; o < 3; o++) if (c.sram_kb[o]) { notice(o == 0 ? 3 : o, c.sram_addr[o] + 5, rng() & 0xFF, false); break; }
}

// ---- arm A's outside: Main_MiSTer on EXT_BUS and the HPS' sector service
static std::vector<uint8_t> fileA[3];
static bool existA[3];
static void ext_begin() { t->a_ext_enable = 1; }
static void ext_word(uint16_t w) { t->a_ext_din = w; t->a_ext_strobe = 1; edge_a(); t->a_ext_strobe = 0; }
static void ext_end() { t->a_ext_enable = 0; edge_a(); edge_a(); }
static void main_hello() { ext_begin(); ext_word(0x72); ext_end(); }
static void main_ack(uint8_t gen) { ext_begin(); ext_word(0x71); ext_word(gen); ext_end(); }
static uint8_t main_info(uint16_t kind[3])
{
    uint16_t w[64];
    ext_begin(); ext_word(0x70);
    for (int n = 1; n <= 62; n++) { ext_word(0); w[n] = t->a_ext_dout; }
    ext_end();
    CHECK(w[1] == 0x4E56, "EXT: 'NV' expected, got %04x", w[1]);
    kind[0] = w[3] & 3; kind[1] = w[23] & 3; kind[2] = w[43] & 3;
    return w[2] >> 8;
}
static void hps_sector()
{
    for (int o = 0; o < 3; o++) {
        if (t->a_wr_o & (1 << o)) {
            uint32_t lba = t->a_lba;
            t->a_ack = 1 << o; edge_a();
            if (fileA[o].size() < (size_t)(lba + 1) * 512) fileA[o].resize((size_t)(lba + 1) * 512, 0);
            for (int i = 0; i < 512; i++) { t->a_buff_addr = i; edge_a(); fileA[o][(size_t)lba * 512 + i] = t->a_buff_din; }
            t->a_ack = 0; edge_a();
        } else if (t->a_rd & (1 << o)) {
            uint32_t lba = t->a_lba;
            t->a_ack = 1 << o; t->a_buff_wr = 1;
            for (int i = 0; i < 512; i++) { t->a_buff_addr = i; t->a_buff_dout = (size_t)lba * 512 + i < fileA[o].size() ? fileA[o][(size_t)lba * 512 + i] : 0; edge_a(); }
            t->a_buff_wr = 0; t->a_ack = 0; edge_a();
        }
    }
}
static bool a_run_until_idle(int limit = 3000000)
{
    for (int i = 0; i < 40; i++) edge_a();                         // let a request be taken
    for (int i = 0; i < limit; i++) {
        hps_sector();
        if (!t->a_busy) { for (int j = 0; j < 8; j++) edge_a(); if (!t->a_busy) return true; }
        edge_a();
    }
    return false;
}
static void a_load()
{
    t->a_load_sram = 1; edge_a(); edge_a(); t->a_load_sram = 0; edge_a();
    uint16_t kind[3];
    uint8_t gen = main_info(kind);
    CHECK(gen == t->a_gen, "EXT gen %u against nvram's %u", gen, t->a_gen);
    for (int o = 0; o < 3; o++) {
        if (!kind[o]) continue;
        t->a_img_size = existA[o] ? fileA[o].size() : 0; t->a_img_ro = 0; t->a_img_mounted = 1 << o;
        for (int i = 0; i < 4; i++) edge_a();
        t->a_img_mounted = 0; edge_a();
    }
    main_ack(gen);
    CHECK(a_run_until_idle(), "arm A: the load does not end");
}
static void a_save(bool all)
{
    if (all) { t->a_save_all = 1; edge_a(); edge_a(); t->a_save_all = 0; }
    else     { t->a_save_dirty = 1; edge_a(); edge_a(); t->a_save_dirty = 0; }
    CHECK(a_run_until_idle(), "arm A: the save does not end");
}

// ---- the scenarios
static void configure(const NvCfg &c)
{
    t->rtc_en = c.rtc; t->matsu_en = c.matsu; t->s1985_en = c.s1985;
    for (int i = 0; i < 4; i++) { t->sr_addr.data()[i] = 0; }
    t->sr_size = 0;
    const int map[4] = {-1, 1, 2, 0};                              // lookup_SRAM[n] -> owner: [3] machine, [1] slot A, [2] slot B
    for (int n = 0; n < 4; n++) {
        int o = map[n];
        if (o < 0) continue;
        setw(t->sr_addr.data(), 27 * n, 27, c.sram_addr[o]);
        t->sr_size |= (uint64_t)c.sram_kb[o] << (16 * n);
    }
    for (int i = 0; i < 9; i++) t->fl_area.data()[i] = 0;
    for (int n = 0; n < 4; n++) {
        setw(t->fl_area.data(), 68 * n, 17, c.fa[n].size);
        setw(t->fl_area.data(), 68 * n + 17, 23, c.fa[n].lo);
        setw(t->fl_area.data(), 68 * n + 40, 27, c.fa[n].addr);
        setw(t->fl_area.data(), 68 * n + 67, 1, c.fa[n].en);
    }
}
static unsigned present_mask(const NvCfg &c) { return (c.present(0) ? 1 : 0) | (c.present(1) ? 2 : 0) | (c.present(2) ? 4 : 0); }
static void compare_files(const char *what, std::vector<uint8_t> a[3], std::vector<uint8_t> b[3])
{
    for (int o = 0; o < 3; o++) {
        CHECK(a[o].size() == b[o].size(), "%s: image %d is %zu bytes on A, %zu on B", what, o, a[o].size(), b[o].size());
        if (a[o].size() == b[o].size()) {
            size_t d = 0, n = 0;
            for (size_t i = 0; i < a[o].size(); i++) if (a[o][i] != b[o][i]) { if (!n++) d = i; }
            CHECK(n == 0, "%s: image %d differs in %zu bytes, first at %zu (A %02x, B %02x)", what, o, n, d, n ? a[o][d] : 0, n ? b[o][d] : 0);
        }
    }
}
static void compare_mem(const char *what)
{
    size_t n = 0, d = 0;
    for (size_t i = 0; i < MEM; i++) if (memA[i] != memB[i]) { if (!n++) d = i; }
    CHECK(n == 0, "%s: system memory differs in %zu bytes, first at %zx (A %02x, B %02x)", what, n, d, n ? memA[d] : 0, n ? memB[d] : 0);
}
static void freeze() { t->halt = 1; for (int i = 0; i < 30; i++) edge_cpu(); CHECK(!t->run, "the gate is open under halt before the window"); }
static void thaw()   { t->halt = 0; for (int i = 0; i < 30; i++) edge_cpu(); }

// ---- (a) the FLASH table (own space 0040-007F) read back. Expected from flash_area_t's fields, not from msx_devram: entry byte 0 en (1 bit), 1..4 addr (27), 5..7 lo (23),
//      8..10 size (17), the rest of the 16 bytes nothing; a byte reads the bits its field holds, the others 0. Two passes (all ones, random), then the scenario's table again.
static uint8_t fa_keep(int k)
{
    static const struct { int byte0, bits; } f[4] = {{0, 1}, {1, 27}, {5, 23}, {8, 17}};
    for (const auto &x : f) {
        int b = (k - x.byte0) * 8;                                 // the field's bit that byte k starts with
        if (b >= 0 && b < x.bits) return x.bits - b >= 8 ? 0xFF : (uint8_t)((1u << (x.bits - b)) - 1);
    }
    return 0;
}
static void check_fa_readback(const NvCfg &c)
{
    freeze();
    CHECK(nv_open(bio), "FLASH readback: the window does not open");
    for (int pass = 0; pass < 2; pass++) {
        uint8_t w[64];
        for (int i = 0; i < 64; i++) w[i] = pass ? (uint8_t)(rng() & 0xFF) : 0xFF;
        for (int i = 0; i < 64; i++) CHECK(nv_dev_wr(bio, 3, 0x40 + i, w[i]), "FLASH readback: the write of %02x does not end", 0x40 + i);
        for (int i = 0; i < 64; i++) {
            uint8_t v = 0, keep = fa_keep(i & 15);
            if (control == 7 && (i & 15) == 4) keep = 0x0F;
            CHECK(nv_dev_rd(bio, 3, 0x40 + i, v), "FLASH readback: the read of %02x does not end", 0x40 + i);
            CHECK(v == (w[i] & keep), "FLASH readback: byte %02x reads %02x, %02x expected (written %02x)", 0x40 + i, v, w[i] & keep, w[i]);
        }
    }
    CHECK(nv_set_tables(bio, c), "FLASH readback: the scenario's table is not written back");   // FLMAP cleared too: no flash write has come since the load
    CHECK(nv_close(bio), "FLASH readback: the window does not close");
    thaw();
}

// ---- (b) a window write of FLMAP while a mark waits for FLMAP's port. The flash engine holds its request until done (flash.sv:220-232); here arm B's request is raised
//      before GO and held 24 machine clocks, so the window's write meets marks that are set again in every clock. The byte written is the map as it stands with the block's
//      bit cleared: the mark must land after it (the block marked, as arm A, which gets the same flash write, has it), and the access must end inside the hold.
static void check_map_behind_mark(const NvCfg &c)
{
    int n = -1;
    for (int i = 0; i < 4 && n < 0; i++) if (c.fa[i].en) n = i;
    if (n < 0) return;
    uint32_t off = 0x2345u % (c.fa[n].size << 13);
    uint32_t a = c.fa[n].addr + off, chip = c.fa[n].lo + off;
    unsigned blk = chip >> 16, mk = (n / 2) * 16 + (blk >> 3);
    uint8_t bit = (uint8_t)(1u << (blk & 7)), m0 = 0, v = 0, d = (uint8_t)(rng() & 0xFF);
    freeze();
    CHECK(nv_open(bio), "FLMAP behind a mark: the window does not open");
    CHECK(nv_dev_rd(bio, 3, mk, m0), "FLMAP behind a mark: the first read does not end");
    for (int i = 0; i < 4000 && (bio.rd(NV_STATUS) & NVS_BUSY); i++) bio.idle(1);
    bio.wr(NV_SEL, 3); bio.wr(NV_ADDR, mk & 0xFF); bio.wr(NV_ADDR + 1, 0); bio.wr(NV_DIN, m0 & ~bit);
    memA[a % MEM] = d; qB.push_back({free_edges + QDELAY, a, d});
    t->b_fl_we = 1; t->b_fl_addr = a;
    if (control == 8) { edge_b(); edge_b(); edge_b(); t->b_fl_we = 0; for (int i = 0; i < 8; i++) edge_b(); }
    else for (int i = 0; i < 4; i++) edge_b();
    bio.wr(NV_GO, 1);
    for (int i = 0; i < 24; i++) edge_b();
    bool in_hold = !(bio.rd(NV_STATUS) & NVS_BUSY);
    t->b_fl_we = 0;
    for (int i = 0; i < 4; i++) edge_b();
    if (control != 8) CHECK(in_hold, "FLMAP behind a mark: the window write did not end while the flash write was held");
    CHECK(nv_dev_rd(bio, 3, mk, v), "FLMAP behind a mark: the read back does not end");
    CHECK(v == (m0 | bit), "FLMAP behind a mark: byte %02x reads %02x, %02x expected (the window wrote %02x, the flash write marks block %u)", mk, v, m0 | bit, m0 & ~bit, blk);
    CHECK(nv_close(bio), "FLMAP behind a mark: the window does not close");
    thaw();
    t->a_fl_we = 1; t->a_fl_addr = a; edge_a(); edge_a(); edge_a(); t->a_fl_we = 0; edge_a(); edge_a();
}

static void run_scenario(const char *name, const NvCfg &c, int rounds, uint32_t overlap)
{
    printf("scenario %s\n", name);
    for (size_t i = 0; i < MEM; i++) memA[i] = memB[i] = rng() & 0xFF;
    qB.clear();
    for (int o = 0; o < 3; o++) { fileA[o].clear(); existA[o] = false; }
    std::vector<uint8_t> fileB[3];
    configure(c);
    // reset and the pack load's fill (the reset contract: STATUS b3 of the loader, here only the fill), then both arms start empty
    t->reset = 1; for (int i = 0; i < 4; i++) { edge_a(); edge_b(); } t->reset = 0;
    t->sram_init = 1; for (int i = 0; i < 2300; i++) { edge_a(); edge_b(); } t->sram_init = 0; for (int i = 0; i < 4; i++) { edge_a(); edge_b(); }
    main_hello();
    a_load();
    bool ex[3] = {false, false, false};
    CHECK(nv_load(bio, c, fileB, ex), "arm B: the first load (no images) does not end");
    check_fa_readback(c);                                          // (a)
    check_map_behind_mark(c);                                      // (b)
    if (overlap) notice(0, overlap, rng() & 0xFF, true);           // (c): this address lies in two areas, both entries hit and wait at once; the stimulus adds random ones
    for (int r = 0; r < rounds && !fails; r++) {
        bool all = (r % 3) == 0;
        bool tail = control == 1;
        stimulate(c, 12, tail);
        for (int i = 0; i < 30; i++) edge_cpu();
        uint8_t st = bio.rd(NV_STATUS);
        unsigned dirtyB = (st >> 4) & 7, pm = present_mask(c);
        printf("  round %d: %s, dirty B %x, A %s\n", r, all ? "ALL" : "DIRTY", dirtyB, t->a_dirty ? "yes" : "no");
        CHECK((dirtyB & pm) ? t->a_dirty : !t->a_dirty, "round %d: nv_dirty of A is %d, the dirty bits of B are %x", r, t->a_dirty, dirtyB & pm);
        unsigned which = all ? pm : (dirtyB & pm);
        if (control == 6 && !all && which) which &= which - 1;
        // A saves (its machine runs on); B under the freeze
        if (all || t->a_dirty) a_save(all);
        for (int o = 0; o < 3; o++) existA[o] = !fileA[o].empty();
        freeze();
        NvControls ctl; ctl.skip_queue_wait = control == 1; ctl.skip_one_owner = control == 2;
        bool ok = nv_save(bio, c, which, fileB, ctl);
        CHECK(ok, "round %d: the window does not answer (save on B)", r);
        if (!ok) { thaw(); return; }
        for (int i = 0; i < 400; i++) edge_cpu();
        CHECK(!t->run, "the gate did not shut again after the window");
        thaw();
        if (control == 3 && !fileB[0].empty()) fileB[0][fileB[0].size() / 2] ^= 1;
        compare_files("save", fileA, fileB);
        uint8_t d2 = bio.rd(NV_STATUS);
        CHECK(((d2 >> 4) & 7 & which) == 0, "round %d: dirty bits of the saved owners stay set (%x)", r, (d2 >> 4) & 7);
        if (r % 2 == 1) {
            // a load: change everything the images hold, then restore from the files, then a save of all must give the same images
            std::vector<uint8_t> keepA[3], keepB[3];
            if (!all) { freeze(); nv_save(bio, c, pm, fileB, NvControls()); thaw(); a_save(true); }
            for (int o = 0; o < 3; o++) { keepA[o] = fileA[o]; keepB[o] = fileB[o]; }
            stimulate(c, 20, false);
            for (int i = 0; i < 400; i++) edge_cpu();
            a_load();
            freeze(); bool lok = nv_load(bio, c, fileB, existA); thaw();
            CHECK(lok, "round %d: the window does not answer (load on B)", r);
            compare_mem("after the load");
            if (t->a_dirty) { CHECK(0, "round %d: A is dirty after a load", r); }
            uint8_t d3 = bio.rd(NV_STATUS);
            CHECK(((d3 >> 4) & 7) == 0, "round %d: B is dirty after a load (%x)", r, (d3 >> 4) & 7);
            a_save(true); freeze(); nv_save(bio, c, pm, fileB, NvControls()); thaw();
            compare_files("save after the load", fileA, fileB);
            for (int o = 0; o < 3; o++) {
                CHECK(fileA[o] == keepA[o], "round %d: A's image %d is not what it was before the load", r, o);
                CHECK(fileB[o] == keepB[o], "round %d: B's image %d is not what it was before the load", r, o);
            }
        }
    }
    // the reset contract: a write that reaches a RAM while sram_init runs is wiped by the fill and says so (LOST); the counters need 2,048 clocks to sweep it all
    if (c.matsu || c.rtc || c.s1985) {
        int sel = c.matsu ? 1 : c.rtc ? 0 : 2;
        unsigned a = c.matsu ? 0x400 : c.rtc ? 0x20 : 7;
        freeze();
        CHECK(nv_open(bio), "reset contract: the window does not open");
        t->sram_init = 1; for (int i = 0; i < 20; i++) edge_b();
        CHECK(nv_dev_wr(bio, sel, a, 0x12), "reset contract: the write does not end");
        for (int i = 0; i < 2300; i++) edge_b();
        t->sram_init = 0; for (int i = 0; i < 20; i++) edge_b();
        uint8_t lost = 0, v = 0; nv_read_lost(bio, lost); nv_dev_rd(bio, sel, a, v);
        CHECK(lost == 1 && v == 0xFF, "a write under sram_init: LOST %u, byte %02x (1 and FFh expected)", lost, v);
        nv_dev_wr(bio, 3, 0x21, 0); nv_read_lost(bio, lost);
        CHECK(lost == 0, "LOST is not cleared by its write");
        nv_close(bio); thaw();
    }
}

int main(int argc, char **argv)
{
    Verilated::commandArgs(argc, argv);
    int rounds = 6; std::string only; unsigned seed = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--control") && i + 1 < argc) control = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scenario") && i + 1 < argc) only = argv[++i];
        else if (!strcmp(argv[i], "--rounds") && i + 1 < argc) rounds = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = atoi(argv[++i]);
    }
    rng.seed(seed);
    t = new Vtb_nv;
    t->force_win0 = control == 4; t->force_pause0 = control == 5;
    t->halt = 0; t->hold = 0;
    t->eval();
    // the version byte is the app's presence test
    CHECK(bio.rd(NV_VERSION) == 1, "NV VERSION");

    NvCfg s1; s1.rtc = s1.matsu = s1.s1985 = true; s1.sram_kb[0] = 8; s1.sram_addr[0] = 0x100000;
    NvCfg s2; s2.rtc = true; s2.sram_kb[1] = 8; s2.sram_addr[1] = 0x110000;
    s2.fa[0] = {true, 0x200000, 0x00000, 0x10}; s2.fa[1] = {true, 0x300000, 0x40000, 0x10};
    s2.fa[2] = {true, 0x400000, 0x10000, 0x08};
    NvCfg s3; s3.matsu = s3.s1985 = true; s3.sram_kb[1] = 2; s3.sram_addr[1] = 0x120000; s3.sram_kb[2] = 32; s3.sram_addr[2] = 0x130000;
    NvCfg s4; s4.sram_kb[0] = 2; s4.sram_addr[0] = 0x140000;
    NvCfg s5; s5.matsu = true; s5.sram_kb[0] = 2; s5.sram_addr[0] = 0x150000;
    s5.fa[2] = {true, 0x500000, 0x00000, 0x10}; s5.fa[3] = {true, 0x580000, 0x20000, 0x10};   // a cartridge B with flash only, the second area behind the first
    // (c) cartridge A's two areas overlap in system memory 0x210000-0x21FFFF: entry 0 maps it to chip blocks 1, entry 1 to block 4 (both bits of FLMAP byte 0), so a write there
    // marks two blocks in one clock; each chip block still has one system address (block 1 only through entry 0, 4 only through entry 1), so both arms' images are defined
    NvCfg s6; s6.sram_kb[2] = 8; s6.sram_addr[2] = 0x160000;
    s6.fa[0] = {true, 0x200000, 0x00000, 0x10}; s6.fa[1] = {true, 0x210000, 0x40000, 0x10};
    struct { const char *n; NvCfg c; uint32_t ov; } sc[] = { {"machine: SRAM, RTC, Matsushita, S1985", s1, 0}, {"RTC, cartridge A: SRAM and two flash areas, B: flash", s2, 0},
        {"Matsushita, S1985, cartridges with SRAM", s3, 0}, {"SRAM only", s4, 0}, {"Matsushita, flash on B only", s5, 0},
        {"overlap: cartridge A with two flash areas over each other, B: SRAM", s6, 0x218000} };
    for (auto &s : sc) if (only.empty() || only == s.n || only == std::string(1, s.n[0])) run_scenario(s.n, s.c, rounds, s.ov);
    t->final(); delete t;
    if (fails) { printf("tb_nv: %d check(s) FAILED\n", fails); return 1; }
    printf("tb_nv: all checks passed\n");
    return 0;
}
