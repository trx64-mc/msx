// SPDX-License-Identifier: GPL-3.0-or-later
// The equivalence bench of WP-R1 (docs/specs/msx-architecture.md 9.5): the vendored memory_upload in Verilator, fed the packs, against our msx_loader fed by app/lib/msxload.cc.
// Per case: the same inputs reach both. memory_upload gets the packs, the DB and the ROMs in a model of the DDR3 behind the real ddram.sv, and its events (ioctl download, eject,
// reload) as MiSTer's framework gives them; the app side walks the packs as streams (msxpack's writer) and writes the tables through the loader page. Then what msx_system reads is
// compared: for each of the 64 layout_id and both firmware_sw the slot's block and RAM, the SRAM lookup, the 96 io_device entries, the I/O memory windows, the slot expanders, msx_config
// and, from the app's result (they are not in the RTL), flash_area, machine_id, rom_crc, the firmware switch item, main_ram, the error code; and the system memory image: every byte memory_upload
// wrote against every byte the app wrote. The controls (--control N) change one thing on the app's side and must turn the bench red.
//   tb_loader --bitstream 1|2 --roms DIR [--dir DIR]... [--quick] [--control N] [--latency N]
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include <verilated.h>
#include "Vtb_loader.h"
#include "msxpack.h"
#include "msxload.h"

using namespace msxpack;
typedef std::vector<uint8_t> Bytes;

static FILE *g_out;
#define P(...) fprintf(g_out, __VA_ARGS__)
static int fails, checks;
static int g_control;            // 0: none; the controls change the app's side
static int g_latency = 2;
static int g_bs = 1;
static const uint32_t MEM_BYTES = 0x2400000;       // the images: 32 MiB of system memory and what a stray write may reach

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; P("FAIL: " __VA_ARGS__); P("\n"); } } while (0)

// ------------------------------------------------------------------------------------------------------------- the ROM files (index.txt of an oracle directory)
struct Files {
    struct F { std::string path; uint32_t size; };
    std::map<std::string, uint32_t> by_sha1;
    std::vector<F> list;
    std::map<uint32_t, FILE *> open_;
    ~Files() { for (auto &p : open_) fclose(p.second); }
    bool load(const std::string &dir)
    {
        std::ifstream f(dir + "/index.txt");
        if (!f) return false;
        std::string line;
        while (std::getline(f, line)) {
            const size_t a = line.find(' '), b = line.find(' ', a + 1);
            if (a == std::string::npos || b == std::string::npos) return false;
            by_sha1[line.substr(0, a)] = (uint32_t)list.size();
            list.push_back({line.substr(b + 1), (uint32_t)strtoul(line.substr(a + 1, b - a - 1).c_str(), nullptr, 10)});
        }
        return true;
    }
};
static bool io_find(void *ctx, const char *, const char *sha1, uint32_t *size, uint32_t *token)
{
    Files *f = (Files *)ctx;
    auto it = f->by_sha1.find(sha1);
    if (it == f->by_sha1.end()) return false;
    *token = it->second;
    *size = f->list[it->second].size;
    return true;
}
static uint32_t io_read(void *ctx, uint32_t token, uint32_t off, uint8_t *dst, uint32_t len)
{
    Files *f = (Files *)ctx;
    FILE *&fp = f->open_[token];
    if (!fp) fp = fopen(f->list[token].path.c_str(), "rb");
    if (!fp || fseek(fp, (long)off, SEEK_SET)) return 0;
    return (uint32_t)fread(dst, 1, len, fp);
}

// ------------------------------------------------------------------------------------------------------------- the pack writer as a Pack
struct WPack {
    Writer w;
    Io io;
    int kind = 0;          // 0 machine, 1 firmware
    uint32_t index = 0;
    int region = 0;
    Missing miss[64];
    uint32_t nmiss = 0;
};
static bool wp_open(WPack *p)
{
    const int r = p->kind == 0 ? writer_machine(&p->w, p->index, &p->io, p->miss, 64, &p->nmiss) : writer_firmware(&p->w, p->region, &p->io, p->miss, 64, &p->nmiss);
    return r == PACK_OK;
}
static bool wp_rewind(void *c) { return wp_open((WPack *)c); }
static uint32_t wp_read(void *c, uint8_t *dst, uint32_t cap) { return writer_read(&((WPack *)c)->w, dst, cap); }

struct BPack {            // a pack in memory (the synthetic ones)
    const Bytes *b;
    size_t pos = 0;
};
static bool bp_rewind(void *c) { ((BPack *)c)->pos = 0; return true; }
static uint32_t bp_read(void *c, uint8_t *dst, uint32_t cap)
{
    BPack *p = (BPack *)c;
    const size_t n = std::min<size_t>(cap, p->b->size() - p->pos);
    memcpy(dst, p->b->data() + p->pos, n);
    p->pos += n;
    return (uint32_t)n;
}
struct BFile {
    const Bytes *b;
};
static uint32_t bf_read(void *c, uint32_t off, uint8_t *dst, uint32_t len)
{
    const Bytes &b = *((BFile *)c)->b;
    if (off >= b.size()) return 0;
    const uint32_t n = std::min<uint32_t>(len, (uint32_t)b.size() - off);
    memcpy(dst, b.data() + off, n);
    return n;
}

// ------------------------------------------------------------------------------------------------------------- the simulation
struct Sim {
    Vtb_loader *m;
    Bytes ddr;                   // the DDR3 of memory_upload: 0 machine pack, 0x800000 firmware pack, 0x1600000 DB, 0x2000000 ROM A, 0x3000000 ROM B
    Bytes up_data, up_flag;      // what memory_upload wrote into system memory
    uint64_t cyc = 0;
    int resp_wait = -1;
    uint64_t resp_word = 0;
    uint32_t lcg = 1;
    Sim()
    {
        m = new Vtb_loader;
        ddr.assign(0x4001000, 0);
        up_data.assign(MEM_BYTES, 0);
        up_flag.assign(MEM_BYTES, 0);
        m->clk = 0; m->ld_we = 0; m->ld_addr = 0; m->ld_wdata = 0; m->load_hold = 0; m->layout_id = 0; m->firmware_sw = 0;
        m->ioctl_download = 0; m->ioctl_index = 0; m->ioctl_addr = 0; m->rom_eject = 0; m->reload = 0; m->cart_a = 12; m->cart_b = 12; m->sdram_sz = 0x8001;
        m->DDRAM_DOUT = 0; m->DDRAM_DOUT_READY = 0;
        m->eval();
    }
    ~Sim() { m->final(); delete m; }
    void tick()
    {
        m->clk = 0;
        m->DDRAM_DOUT_READY = 0;
        if (resp_wait == 0) { m->DDRAM_DOUT_READY = 1; m->DDRAM_DOUT = resp_word; resp_wait = -1; }
        else if (resp_wait > 0) resp_wait--;
        m->eval();
        if (m->mem_cs) {
            const uint32_t a = m->mem_addr;
            if (a < MEM_BYTES) { up_data[a] = (uint8_t)m->mem_data; up_flag[a] = 1; }
        }
        if (m->DDRAM_RD && resp_wait < 0) {
            const uint64_t byte = (uint64_t)(m->DDRAM_ADDR & 0x1FFFFFF) * 8;
            uint64_t w = 0;
            for (int i = 7; i >= 0; i--) w = (w << 8) | (byte + i < ddr.size() ? ddr[byte + i] : 0);
            resp_word = w;
            lcg = lcg * 1664525u + 1013904223u;
            resp_wait = g_latency < 0 ? (int)((lcg >> 16) % 6) : g_latency;
        }
        m->clk = 1;
        m->eval();
        cyc++;
    }
    void download(int idx, uint32_t size)
    {
        m->ioctl_index = idx; m->ioctl_addr = size; m->ioctl_download = 1;
        tick(); tick();
        m->ioctl_download = 0;
        tick(); tick();
    }
    void pulse_eject() { m->rom_eject = 1; tick(); m->rom_eject = 0; tick(); }
    void pulse_reload() { m->reload = 1; tick(); m->reload = 0; tick(); }
    bool wait_done()
    {
        int stable = 0;
        for (uint64_t i = 0; i < 300000000ull; i++) {
            tick();
            if (m->up_done) { if (++stable >= 64) return true; } else stable = 0;
        }
        return false;
    }
    void ld(uint32_t off, uint8_t v)
    {
        m->ld_we = 1; m->ld_addr = off; m->ld_wdata = v;
        tick();
        m->ld_we = 0;
    }
};

// ------------------------------------------------------------------------------------------------------------- the comparison helpers
template <size_t N> static bool eq_w(const VlWide<N> &a, const VlWide<N> &b)
{
    for (size_t i = 0; i < N; i++) if (a[i] != b[i]) return false;
    return true;
}
static bool eq_w(uint64_t a, uint64_t b) { return a == b; }
template <size_t N> static uint64_t bits_at(const VlWide<N> &w, int lo, int n)
{
    uint64_t v = 0;
    for (int i = n - 1; i >= 0; i--) { const int b = lo + i; v = (v << 1) | ((w[b >> 5] >> (b & 31)) & 1); }
    return v;
}
static uint64_t bits_at(uint64_t w, int lo, int n) { return (w >> lo) & (n >= 64 ? ~0ull : ((1ull << n) - 1)); }

static uint32_t crc32_of(const Bytes &b)
{
    uint32_t c = 0xFFFFFFFFu;
    for (uint8_t x : b) {
        c ^= x;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static std::map<int, int> g_errs;       // error code -> number of loads that ended with it
static int g_loads;

// ------------------------------------------------------------------------------------------------------------- one world: both sides, their inputs
struct AppMem {
    Bytes data, flag;
    AppMem() { data.assign(MEM_BYTES, 0); flag.assign(MEM_BYTES, 0); }
};
static void mem_write(void *c, uint32_t a, const uint8_t *p, uint32_t n)
{
    AppMem *m = (AppMem *)c;
    for (uint32_t i = 0; i < n && a + i < MEM_BYTES; i++) { m->data[a + i] = p[i]; m->flag[a + i] = 1; }
}
static void bus_ld(void *c, uint32_t off, uint8_t v) { ((Sim *)c)->ld(off, v); }

struct World {
    Sim sim;
    msxload::Loader loader;
    AppMem app;
    msxload::Result res;
    Files *files = nullptr;
    WPack mp_w, fw_w;
    BPack mp_b, fw_b;
    int mp_kind = 0, fw_kind = 0;          // 0 none, 1 writer, 2 bytes
    Bytes mp_bytes, fw_bytes, db, rom[2];
    BFile db_f, rom_f[2];
    uint8_t typ[2] = {12, 12};
    int app_bs = 1;
    int app_machine_shift = 0;             // control 9
    std::string label;
    World() { msxload::init(&loader); app_bs = g_bs; }

    void set_files(Files *f) { files = f; mp_w.io = Io{f, io_find, io_read}; fw_w.io = Io{f, io_find, io_read}; }
    static void put(Bytes &ddr, uint32_t at, const Bytes &b) { memcpy(ddr.data() + at, b.data(), b.size()); }

    static bool drain(WPack &p, Bytes &out)
    {
        out.clear();
        if (!wp_open(&p)) return false;
        Bytes buf(65536);
        for (;;) {
            const uint32_t n = writer_read(&p.w, buf.data(), (uint32_t)buf.size());
            if (!n) break;
            out.insert(out.end(), buf.begin(), buf.begin() + n);
        }
        return !writer_error(&p.w) && out.size() == writer_size(&p.w);
    }

    // ---- the app's walk, for what is in force now
    void app_build()
    {
        msxload::Request rq{};
        rq.bitstream = app_bs;
        rq.cart_typ[0] = typ[0];
        rq.cart_typ[1] = typ[1];
        rq.mem_limit = 0x2000000;
        rq.cart_cfg[0] = rq.cart_cfg[1] = msxload::CFG_AUTO;     // memory_upload searches the database
        rq.guess = false;
        msxload::Sources src{};
        if (mp_kind == 1) {
            if (app_machine_shift) { mp_w.index = (mp_w.index + app_machine_shift) % machine_count(); }
            wp_open(&mp_w);
            src.machine = {&mp_w, (uint32_t)writer_size(&mp_w.w), wp_rewind, wp_read};
        } else if (mp_kind == 2) {
            mp_b = BPack{&mp_bytes, 0};
            src.machine = {&mp_b, (uint32_t)mp_bytes.size(), bp_rewind, bp_read};
        }
        if (fw_kind == 1) {
            wp_open(&fw_w);
            src.firmware = {&fw_w, (uint32_t)writer_size(&fw_w.w), wp_rewind, wp_read};
        } else if (fw_kind == 2) {
            fw_b = BPack{&fw_bytes, 0};
            src.firmware = {&fw_b, (uint32_t)fw_bytes.size(), bp_rewind, bp_read};
        }
        Bytes dbc = db;
        if (g_control == 10 && dbc.size() >= 8) dbc.erase(dbc.begin(), dbc.begin() + 8);          // a stale DB
        db_f.b = &dbc;
        src.db = {&db_f, (uint32_t)dbc.size(), bf_read};
        for (int i = 0; i < 2; i++) { rom_f[i].b = &rom[i]; src.rom[i] = {&rom_f[i], (uint32_t)rom[i].size(), bf_read}; }
        app = AppMem();
        src.mem = {&app, mem_write};
        msxload::build(&loader, rq, src, &res);
        if (g_control == 12 && res.ram_end > 0x40) { app.data[0x30] ^= 0x40; }
        if (app_machine_shift) mp_w.index = (mp_w.index + machine_count() - app_machine_shift) % machine_count();
    }

    // ---- the comparison
    void compare(const std::string &tag, bool mem)
    {
        Vtb_loader *m = sim.m;
        const std::string what = label + " " + tag;
        const int up_err = m->up_error;
        g_loads++;
        g_errs[up_err]++;
        CHECK(up_err == res.error, "%s: error code: memory_upload %d, app %d", what.c_str(), up_err, res.error);
        if (up_err != 0 || res.error != 0) return;      // a failed load: the code is what is compared
        msxload::Result rr = res;
        if (g_control == 1) rr.t.lay[17] ^= 1u << 4;
        if (g_control == 2) rr.t.ram[0] ^= 1ull << 20;
        if (g_control == 3) rr.t.dev[11][0].port ^= 1;
        if (g_control == 4) rr.t.fw_block ^= 1ull << 0;
        if (g_control == 5) rr.t.sram[3].size ^= 1;
        if (g_control == 6) rr.t.config ^= 1u << 5;
        if (g_control == 7) rr.t.iomem[2].size ^= 1;
        if (g_control == 8) rr.t.exp[1].init ^= 1;
        m->load_hold = 1;
        msxload::Bus bus{};
        bus.ctx = &sim;
        bus.ld = bus_ld;
        msxload::write_tables(bus, rr);
        sim.tick();
        m->load_hold = 0;
        sim.tick();
        CHECK(eq_w(m->up_sram, m->ld_sram), "%s: lookup_SRAM differs", what.c_str());
        CHECK(eq_w(m->up_iodev, m->ld_iodev), "%s: io_device differs", what.c_str());
        CHECK(eq_w(m->up_iomem, m->ld_iomem), "%s: io_memory differs", what.c_str());
        CHECK(eq_w(m->up_exp, m->ld_exp), "%s: slot_expander differs", what.c_str());
        CHECK(m->up_cfg == m->ld_cfg, "%s: msx_config differs", what.c_str());
        int slot_bad = 0;
        for (int sw = 0; sw < 2; sw++)
            for (int id = 0; id < 64; id++) {
                m->firmware_sw = sw; m->layout_id = id;
                m->eval();
                if (!eq_w(m->up_slot, m->ld_slot) && slot_bad++ < 2)
                    P("  layout_id %d firmware_sw %d: memory_upload %05llx%08llx loader %05llx%08llx\n", id, sw, (unsigned long long)bits_at(m->up_slot, 32, 34), (unsigned long long)bits_at(m->up_slot, 0, 32), (unsigned long long)bits_at(m->ld_slot, 32, 34), (unsigned long long)bits_at(m->ld_slot, 0, 32));
            }
        m->firmware_sw = 0; m->layout_id = 0; m->eval();
        CHECK(slot_bad == 0, "%s: %d of 128 (layout_id, firmware_sw) slot entries differ", what.c_str(), slot_bad);
        CHECK((bool)m->up_fw_switch == res.fw_switch, "%s: fw_switch %d vs %d", what.c_str(), (int)m->up_fw_switch, (int)res.fw_switch);
        bool id_ok = true;
        for (int i = 0; i < 32; i++) id_ok = id_ok && (uint8_t)bits_at(m->up_machine_id, 8 * i, 8) == res.machine_id[i];
        CHECK(id_ok, "%s: machine_id differs", what.c_str());
        CHECK(bits_at(m->up_rom_crc, 0, 32) == res.rom_crc[0] && bits_at(m->up_rom_crc, 32, 32) == res.rom_crc[1], "%s: rom_crc %08llx/%08llx vs %08x/%08x", what.c_str(), (unsigned long long)bits_at(m->up_rom_crc, 0, 32), (unsigned long long)bits_at(m->up_rom_crc, 32, 32), res.rom_crc[0], res.rom_crc[1]);
        CHECK(bits_at(m->up_main_ram, 4, 1) == 0 && !res.main_ram_en, "%s: main_ram.en is set (a PANASONIC_RAM mapper: out of scope)", what.c_str());
        for (int k = 0; k < 4; k++) {
            const bool en = bits_at(m->up_flash, 68 * k + 67, 1);
            const uint32_t addr = (uint32_t)bits_at(m->up_flash, 68 * k + 40, 27), lo = (uint32_t)bits_at(m->up_flash, 68 * k + 17, 23), size = (uint32_t)bits_at(m->up_flash, 68 * k, 17);
            const msxload::FlashArea &f = res.flash[k];
            CHECK(en == f.en && (!en || (addr == f.addr && lo == f.lo && size == f.size)), "%s: flash_area[%d] en %d addr %x lo %x size %x vs en %d addr %x lo %x size %x", what.c_str(), k, en, addr, lo, size, f.en, f.addr, f.lo, f.size);
        }
        if (mem) {
            uint32_t end = 0;
            for (uint32_t a = 0; a < MEM_BYTES; a++) if (sim.up_flag[a] || app.flag[a]) end = a + 1;
            uint32_t bad = 0, first = 0;
            for (uint32_t a = 0; a < end; a++) {
                const bool d = sim.up_flag[a] != app.flag[a] || (sim.up_flag[a] && sim.up_data[a] != app.data[a]);
                if (d && !bad++) first = a;
            }
            CHECK(bad == 0, "%s: system memory differs in %u of %u bytes, first at %08x (memory_upload %d:%02x, app %d:%02x)", what.c_str(), bad, end, first, sim.up_flag[first], sim.up_data[first], app.flag[first], app.data[first]);
            // a load that restarts without cartridge A leaves what its first pass wrote behind its end: both sides leave the same bytes (checked above)
            CHECK(end >= res.ram_end, "%s: the image ends at %x, below the app's ram_end %x", what.c_str(), end, res.ram_end);
        }
    }

    // run one event: the capture is cleared, the event sent, both sides finish, the app builds; compare if asked
    template <class F> void event(const char *tag, bool cmp, F ev)
    {
        std::fill(sim.up_flag.begin(), sim.up_flag.end(), 0);
        ev();
        if (!sim.wait_done()) { CHECK(false, "%s %s: memory_upload does not finish", label.c_str(), tag); return; }
        app_build();
        if (cmp) compare(tag, true);
    }

    // ---- the contents (no event)
    bool fill_machine(uint32_t idx)
    {
        mp_w.kind = 0; mp_w.index = idx;
        if (!drain(mp_w, mp_bytes)) return false;
        mp_kind = 1;
        put(sim.ddr, 0, mp_bytes);
        return true;
    }
    bool fill_firmware(int region)
    {
        fw_w.kind = 1; fw_w.region = region;
        if (!drain(fw_w, fw_bytes)) return false;
        fw_kind = 1;
        put(sim.ddr, 0x800000, fw_bytes);
        return true;
    }
    // ---- the events
    bool ev_machine(const char *tag, uint32_t idx, bool cmp = true)
    {
        if (!fill_machine(idx)) return false;
        event(tag, cmp, [&] { sim.download(1, (uint32_t)mp_bytes.size()); });
        return true;
    }
    void ev_machine_bytes(const char *tag, const Bytes &b, bool cmp = true)
    {
        mp_bytes = b; mp_kind = 2;
        put(sim.ddr, 0, mp_bytes);
        event(tag, cmp, [&] { sim.download(1, (uint32_t)mp_bytes.size()); });
    }
    bool ev_firmware(const char *tag, int region, bool cmp = false)
    {
        if (!fill_firmware(region)) return false;
        event(tag, cmp, [&] { sim.download(2, (uint32_t)fw_bytes.size()); });
        return true;
    }
    void ev_firmware_bytes(const char *tag, const Bytes &b, bool cmp = false)
    {
        fw_bytes = b; fw_kind = 2;
        put(sim.ddr, 0x800000, fw_bytes);
        event(tag, cmp, [&] { sim.download(2, (uint32_t)fw_bytes.size()); });
    }
    void ev_nofirmware(const char *tag, bool cmp = false)
    {
        fw_kind = 0; fw_bytes.clear();
        event(tag, cmp, [&] { sim.download(2, 0); });
    }
    void set_db(const Bytes &b)
    {
        db = b;
        if (!b.empty()) put(sim.ddr, 0x1600000, db);
        sim.download(6, (uint32_t)db.size());          // no load is started by the DB
    }
    void ev_rom(const char *tag, int slot, const Bytes &b, bool cmp = true)
    {
        rom[slot] = b;
        if (!b.empty()) memcpy(sim.ddr.data() + (slot ? 0x3000000 : 0x2000000), b.data(), std::min<size_t>(b.size(), 0x1000000 + 1));
        event(tag, cmp, [&] { sim.download(3 + slot, (uint32_t)b.size()); });
    }
    void set_typ(int slot, uint8_t t)
    {
        typ[slot] = t;
        if (slot) sim.m->cart_b = t; else sim.m->cart_a = t;
    }
    void no_machine_event()
    {
        mp_kind = 0; mp_bytes.clear();
        event("no machine pack", true, [&] { sim.download(1, 0); });
    }
    void ev_reload(const char *tag, bool cmp = true) { event(tag, cmp, [&] { sim.pulse_reload(); }); }
    void ev_eject(const char *tag, bool cmp = true)
    {
        rom[0].clear(); rom[1].clear();
        event(tag, cmp, [&] { sim.pulse_eject(); });
    }
};

// ------------------------------------------------------------------------------------------------------------- the cases
static uint32_t lcg_state = 12345;
static uint32_t rnd() { lcg_state = lcg_state * 1664525u + 1013904223u; return lcg_state >> 8; }

static Bytes read_file(const std::string &p)
{
    std::ifstream f(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static Bytes make_rom(uint32_t size, int header)       // header: 0 none, 1 'AB' at 0 (INIT page 1), 2 'AB' at 0 (INIT page 2), 3 'AB' at 0 (INIT page 0), 4 'AB' at 4000h only, 5 'AB' at 0 with INIT 0
{
    Bytes b(size);
    for (uint32_t i = 0; i < size; i++) b[i] = (uint8_t)rnd();
    auto ab = [&](uint32_t at, uint16_t init) {
        if (at + 4 <= size) { b[at] = 0x41; b[at + 1] = 0x42; b[at + 2] = (uint8_t)init; b[at + 3] = (uint8_t)(init >> 8); }
    };
    if (header == 1) ab(0, 0x4010);
    if (header == 2) ab(0, 0x8010);
    if (header == 3) ab(0, 0x0110);
    if (header == 4) ab(0x4000, 0x4010);
    if (header == 5) ab(0, 0x0000);
    if (header == 0 && size >= 2) { b[0] = 0; b[1] = 0; }
    return b;
}

static Bytes db_entry_set(const std::vector<std::pair<uint32_t, uint8_t>> &e)
{
    Bytes d;
    for (auto &x : e) {
        for (int i = 0; i < 4; i++) d.push_back((uint8_t)(x.first >> (8 * i)));
        d.push_back(x.second);
        d.push_back(0); d.push_back(0); d.push_back(0);
    }
    return d;
}

// the distinct cartridge configurations of a firmware pack: the first ID of each directory address
static std::vector<int> fw_ids(const Bytes &fw)
{
    std::vector<int> ids;
    std::map<uint32_t, int> seen;
    for (int id = 0; id < 256; id++) {
        const uint32_t off = 0x10 + 4 * id;
        if (off + 4 > fw.size()) break;
        const uint32_t a = fw[off] | fw[off + 1] << 8 | fw[off + 2] << 16 | (uint32_t)fw[off + 3] << 24;
        if (!seen.count(a)) { seen[a] = id; ids.push_back(id); }
    }
    return ids;
}

static bool g_quick;
static const uint8_t CART_ROM_TYP = 11;

// the machines: every machine of the table with the ROMs of a variant, firmware pack and DB as the app has them
static void group_machines(const std::string &dir, const char *name, int region)
{
    Files files;
    if (!files.load(dir)) { P("no index.txt in %s\n", dir.c_str()); fails++; return; }
    World *w = new World;
    w->set_files(&files);
    w->label = std::string(name) + (region ? "/JP" : "/EN");
    w->ev_firmware("firmware", region);
    w->set_db(read_file(std::string(getenv("MSX_DB") ? getenv("MSX_DB") : "") ));
    int done = 0, skipped = 0;
    for (uint32_t i = 0; i < machine_count(); i++) {
        if (g_quick && i % 9 != 0) continue;
        MachineInfo mi;
        machine_info(i, &mi);
        if (!w->ev_machine(mi.id, i)) { skipped++; continue; }
        done++;
        if (g_control == 9) w->app_machine_shift = 1;
    }
    P("%s: %d machines loaded, %d without a pack\n", w->label.c_str(), done, skipped);
    delete w;
}


static uint32_t find_machine(const char *id)
{
    for (uint32_t i = 0; i < machine_count(); i++) {
        MachineInfo mi;
        machine_info(i, &mi);
        if (!strcmp(mi.id, id)) return i;
    }
    return 0;
}

// the records of a machine pack: offsets of each 8 byte record (header excluded), and what is inline behind it
struct Rec { uint32_t at; };
static std::vector<Rec> records(const Bytes &p)
{
    std::vector<Rec> r;
    uint32_t at = 8;
    while (at + 8 <= p.size()) {
        r.push_back({at});
        const uint8_t *c = &p[at];
        uint32_t data = 0;
        switch (c[0] & 7) {
        case 0: if ((c[2] & 15) == 1) data = ((uint32_t)(c[4] & 7) << 8 | c[3]) << 14; break;
        case 1: if (c[5] != 0 && !(c[6] & 0x80)) data = (uint32_t)c[5] << 14; break;
        case 2: data = 512; break;
        case 7: return r;
        default: break;
        }
        at += 8 + data;
    }
    return r;
}

static const char *TYPN[16] = {"SCC", "SCC2", "FM-PAC", "MFRSD", "GM2", "FDC", "MEGASCC1", "MEGASCC2", "MEGA8", "MEGA16", "UNUSED10", "ROM", "EMPTY", "MOONSOUND", "MIDI", "T15"};

static void new_world(World *&w, Files &files, const char *label)
{
    delete w;
    w = new World;
    w->set_files(&files);
    w->label = label;
}

// every machine with an FDC cartridge in slot A, and the cartridge matrix of two slots on small machines
static void group_cart(const std::string &dir)
{
    Files files;
    if (!files.load(dir)) { P("no index.txt in %s\n", dir.c_str()); fails++; return; }
    World *w = nullptr;
    new_world(w, files, "cart/EN");
    w->ev_firmware("firmware", 0);
    w->set_db(read_file(getenv("MSX_DB")));
    const char *small[] = {"C-BIOS/MSX - C-BIOS", "C-BIOS/MSX2 - C-BIOS", "C-BIOS/MSX2+ - C-BIOS", "C-BIOS/MSX - C-BIOS Disk", "C-BIOS/MSX2 - C-BIOS Disk"};
    for (const char *name : small) {
        const uint32_t mi = find_machine(name);
        w->set_typ(0, 12); w->set_typ(1, 12);
        if (!w->ev_machine(name, mi)) { P("no pack for %s\n", name); continue; }
        for (int a = 0; a < 16; a++)
            for (int b = 0; b < 16; b++) {
                if (g_quick && ((a + b) % 5)) continue;
                w->set_typ(0, (uint8_t)a); w->set_typ(1, (uint8_t)b);
                std::string tag = std::string(name) + " A=" + TYPN[a] + " B=" + TYPN[b];
                w->ev_reload(tag.c_str());
            }
    }
    // an FDC cartridge in every machine
    w->set_typ(0, 5); w->set_typ(1, 12);
    int n = 0;
    for (uint32_t i = 0; i < machine_count(); i++) {
        if (g_quick && i % 7) continue;
        MachineInfo mi;
        machine_info(i, &mi);
        std::string tag = std::string(mi.id) + " A=FDC";
        if (w->ev_machine(tag.c_str(), i)) n++;
    }
    P("cart: %d machines with an FDC cartridge\n", n);
    delete w;
}

// ROM cartridges: by CRC in the DB (every firmware configuration), plain ROMs by their header, without a DB, without a firmware pack, too big, no memory
static void group_rom(const std::string &dir)
{
    Files files;
    if (!files.load(dir)) { P("no index.txt in %s\n", dir.c_str()); fails++; return; }
    World *w = nullptr;
    new_world(w, files, "rom/EN");
    w->ev_firmware("firmware", 0);
    const Bytes realdb = read_file(getenv("MSX_DB"));
    const std::vector<int> ids = fw_ids(w->fw_bytes);
    P("rom: %zu distinct firmware configurations\n", ids.size());
    const uint32_t sizes[] = {8192, 16384, 32768, 49152, 65536, 131072, 262144, 524288, 1048576, 4096, 100, 12345};
    struct R { Bytes b; int id; };
    std::vector<R> roms;
    std::vector<std::pair<uint32_t, uint8_t>> ents;
    for (size_t k = 0; k < ids.size(); k++) {
        R r;
        r.b = make_rom(sizes[k % 12], (int)(k % 6));
        r.id = ids[k];
        ents.push_back({crc32_of(r.b), (uint8_t)ids[k]});
        roms.push_back(r);
    }
    // a second entry with the same CRC and another id: the first one wins
    if (!roms.empty()) ents.push_back({ents[0].first, (uint8_t)ids.back()});
    const Bytes mydb = db_entry_set(ents);
    const char *small[] = {"C-BIOS/MSX - C-BIOS", "C-BIOS/MSX2 - C-BIOS", "C-BIOS/MSX - C-BIOS Disk"};
    for (const char *name : small) {
        const uint32_t mi = find_machine(name);
        w->set_typ(0, 12); w->set_typ(1, 12);
        w->ev_rom("clear A", 0, Bytes(), false); w->ev_rom("clear B", 1, Bytes(), false);
        w->set_db(mydb);
        if (!w->ev_machine(name, mi)) continue;
        for (int slot = 0; slot < 2; slot++) {
            w->set_typ(slot, CART_ROM_TYP);
            for (size_t k = 0; k < roms.size(); k++) {
                if (g_quick && k % 4) continue;
                std::string tag = std::string(name) + " ROM in " + (slot ? "B" : "A") + " id " + std::to_string(roms[k].id) + " size " + std::to_string(roms[k].b.size());
                w->ev_rom(tag.c_str(), slot, roms[k].b);
            }
            // both slots, then ejected
            w->set_typ(0, CART_ROM_TYP); w->set_typ(1, CART_ROM_TYP);
            w->ev_rom("both A", 0, roms[0].b);
            w->ev_rom("both B", 1, roms[roms.size() > 1 ? 1 : 0].b);
            w->ev_eject("eject");
            w->ev_reload("reload after eject");
            w->set_typ(0, 12); w->set_typ(1, 12);
        }
        // plain ROMs: no entry in this DB; sizes and headers
        w->set_db(realdb);
        w->set_typ(0, CART_ROM_TYP);
        const uint32_t psz[] = {1, 2, 3, 4, 5, 100, 4096, 8192, 16384, 16385, 0x4002, 0x4004, 32768, 49152, 65536, 65537, 131072, 524288};
        for (uint32_t sz : psz)
            for (int h = 0; h < 6; h++) {
                if (g_quick && (sz + h) % 3) continue;
                std::string tag = std::string(name) + " plain ROM size " + std::to_string(sz) + " header " + std::to_string(h);
                w->ev_rom(tag.c_str(), 0, make_rom(sz, h));
            }
        // no DB at all
        w->set_db(Bytes());
        for (uint32_t sz : {8192u, 65536u, 65537u, 262144u}) {
            std::string tag = std::string(name) + " no DB, ROM size " + std::to_string(sz);
            w->ev_rom(tag.c_str(), 0, make_rom(sz, 1));
        }
        // no firmware pack
        w->set_db(mydb);
        w->ev_nofirmware("no firmware", false);
        w->ev_rom("ROM without firmware pack (in DB)", 0, roms[0].b);
        w->ev_rom("ROM without firmware pack (plain)", 0, make_rom(16384, 1));
        w->set_typ(0, 2);
        w->ev_reload("FM-PAC without a firmware pack");
        w->ev_firmware("firmware", 0);
        w->set_typ(0, 12);
        w->ev_rom("clear A", 0, Bytes(), false);
    }
    // too big
    w->set_typ(0, CART_ROM_TYP);
    w->set_db(mydb);
    w->ev_machine("C-BIOS MSX again", find_machine("C-BIOS/MSX - C-BIOS"));
    w->ev_rom("ROM of 16 MiB", 0, make_rom(0x1000000, 1));
    w->ev_rom("ROM of 16 MiB + 1", 0, make_rom(0x1000001, 1));
    if (!g_quick) {
        w->set_typ(1, CART_ROM_TYP);
        w->ev_rom("ROM A 16 MiB again", 0, make_rom(0x1000000, 2));
        w->ev_rom("ROM B 16 MiB: no memory", 1, make_rom(0x1000000, 3));
    }
    delete w;
}

// events: firmware pack replaced, machines changed under a cartridge, the pack of a newer core, damaged packs
static void group_events(const std::string &dir)
{
    Files files;
    if (!files.load(dir)) { P("no index.txt in %s\n", dir.c_str()); fails++; return; }
    World *w = nullptr;
    new_world(w, files, "events");
    w->ev_firmware("firmware EN", 0);
    w->set_db(read_file(getenv("MSX_DB")));
    const uint32_t m1 = find_machine("C-BIOS/MSX - C-BIOS"), m2 = find_machine("C-BIOS/MSX2 - C-BIOS"), mdisk = find_machine("C-BIOS/MSX - C-BIOS Disk");
    w->set_typ(0, 2);                                              // FM-PAC
    w->ev_machine("FM-PAC in MSX", m1);
    w->ev_firmware("firmware JP", 1, true);
    w->ev_nofirmware("firmware gone", true);
    w->ev_firmware("firmware EN again", 0, true);
    w->ev_machine("FM-PAC in MSX2", m2);
    w->ev_machine("FM-PAC in MSX with FDC", mdisk);
    w->set_typ(0, 5);                                              // FDC cartridge into a machine with an FDC: restart without cartridge A
    w->ev_machine("FDC cartridge in a machine with an FDC", mdisk);
    w->ev_reload("FDC cartridge reload");
    w->ev_machine("FDC cartridge in MSX", m1);
    w->set_typ(0, 12);
    w->no_machine_event();
    // damaged and synthetic packs
    w->ev_machine("MSX", m1);
    Bytes good = w->mp_bytes;
    {
        Bytes b = good; b[0] = 'X';
        w->ev_machine_bytes("bad header", b);
        b = good; b[5] = 1;
        w->ev_machine_bytes("a pack of a newer core", b);
        b = good; b[8] = 3;                                         // an unknown kind of record
        w->ev_machine_bytes("unknown record kind", b);
        b = good; b.insert(b.begin() + 8, {0x00, 0x00, 0x0C, 0, 0, 0, 0, 0});
        w->ev_machine_bytes("unknown block kind", b);
        for (int t = 0; t < 16; t += 3) {
            b = good; b.insert(b.begin() + 8, {0x00, (uint8_t)(t << 2), 0x00, 0, 0, 0, 0, 0});
            w->ev_machine_bytes(("RAM block " + std::to_string(t)).c_str(), b);
        }
        b = good;
        for (int k = 0; k < 9; k++) b.insert(b.begin() + 8, {0x00, 0x00, 0x00, 0x00, 0, 0, 0, 0});          // nine times 4 MiB of RAM
        w->ev_machine_bytes("9 x 4 MiB of RAM: no memory", b);
        b = good; b.resize(b.size() - 3);
        w->ev_machine_bytes("a pack that ends in a record", b);
        b = good; b.resize(20);
        w->ev_machine_bytes("a pack of two records", b);
    }
    // a second FDC block in a machine that has one
    w->ev_machine("MSX with FDC", mdisk);
    {
        const auto recs = records(w->mp_bytes);
        for (const Rec &r : recs) {
            const uint8_t *c = &w->mp_bytes[r.at];
            if ((c[0] & 7) == 0 && (c[2] & 15) == 3 && (c[3] == 3 || c[3] == 14)) {
                Bytes b = w->mp_bytes;
                b.insert(b.begin() + r.at + 8, c, c + 8);
                w->ev_machine_bytes("a second FDC block: ERR_FDC_PRESENT", b);
                break;
            }
        }
    }
    // damaged firmware packs
    w->ev_machine("MSX", m1);
    {
        Bytes f = w->fw_bytes;
        f[0] = 'X';
        w->ev_firmware_bytes("firmware header damaged", f, true);
        f = w->fw_bytes; f[0] = 'X'; f[5] = 7;
        w->ev_firmware("firmware EN", 0);
    }
    delete w;
}

int main(int argc, char **argv)
{
    Verilated::commandArgs(argc, argv);
    g_out = fdopen(dup(1), "w");
    setvbuf(g_out, nullptr, _IOLBF, 0);
    if (!freopen("/dev/null", "w", stdout)) return 2;          // memory_upload's $display
    std::string roms_dir;
    std::string group = "all";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--bitstream") && i + 1 < argc) g_bs = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--roms") && i + 1 < argc) roms_dir = argv[++i];
        else if (!strcmp(argv[i], "--quick")) g_quick = true;
        else if (!strcmp(argv[i], "--control") && i + 1 < argc) g_control = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--latency") && i + 1 < argc) g_latency = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--group") && i + 1 < argc) group = argv[++i];
    }
    const std::string db_path = roms_dir + "/vampier.db";
    setenv("MSX_DB", db_path.c_str(), 1);
    if (group == "all" || group == "machines") {
        group_machines(roms_dir + "/cbios", "cbios", 0);
        group_machines(roms_dir + "/s0", "s0", 0);
        group_machines(roms_dir + "/s0", "s0", 1);
        group_machines(roms_dir + "/s1", "s1", 0);
        group_machines(roms_dir + "/s2", "s2", 0);
    }
    if (group == "smoke") group_machines(roms_dir + "/cbios", "cbios", 0);
    if (group == "all" || group == "cart") group_cart(roms_dir + "/s0");
    if (group == "all" || group == "rom") group_rom(roms_dir + "/s0");
    if (group == "all" || group == "events") group_events(roms_dir + "/s0");
    P("%d loads, %d checks, %d failed\n", g_loads, checks, fails);
    for (auto &e : g_errs) P("  error %d: %d loads\n", e.first, e.second);
    return fails ? 1 : 0;
}
