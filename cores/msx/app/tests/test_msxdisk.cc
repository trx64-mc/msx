// SPDX-License-Identifier: GPL-3.0-or-later
// The host test of lib/msxdisk.cc (docs/handover/media-plan.md 3.2 M3), built by ci/lint.sh with every lib/*.cc:
//   D1 geometry and the refusal text
//   D2 the blank images: CRC32 (the same constants as tools/test_mkdsk.py), parsed back as MSX-DOS formats, refusals
//   D3 set_ro writes DISK +1 of the unit, nothing for another unit
//   D4 drain: STATUS b0 clearing after n polls, never clearing (the limit), clean at once, the clock wrapping
#include <stdio.h>
#include <string.h>
#include "msxdisk.h"

static int fails;
#define CHECK(c) do { const bool ok_ = (c); printf("%s line %d: %s\n", ok_ ? "ok  " : "FAIL", __LINE__, #c); fails += !ok_; } while (0)

static uint32_t crc32_of(const uint8_t *p, uint32_t n, uint32_t crc = 0)
{
    crc = ~crc;
    while (n--) { crc ^= *p++; for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1)); }
    return ~crc;
}

static uint32_t image_crc(int geo)
{
    uint32_t crc = 0;
    uint8_t s[512];
    const uint32_t n = msxdisk::blank_bytes(geo) / 512;
    for (uint32_t i = 0; i < n; i++) { if (!msxdisk::blank_sector(geo, i, s)) return 0; crc = crc32_of(s, 512, crc); }
    return crc;
}

static unsigned rd16(const uint8_t *p) { return p[0] | p[1] << 8; }

// ---- a fake DISK block
struct Fake {
    uint8_t reg[0x40];
    unsigned wr_off[8]; uint8_t wr_val[8]; int nwr;
    int status_reads, polls, clear_after;   // STATUS reads b0 = 1 until `polls` reaches clear_after (< 0: never)
    uint32_t now, step;
};
static void f_wr(void *c, unsigned off, uint8_t v)
{
    Fake *f = (Fake *)c;
    if (f->nwr < 8) { f->wr_off[f->nwr] = off; f->wr_val[f->nwr] = v; }
    f->nwr++;
}
static uint8_t f_rd(void *c, unsigned off)
{
    Fake *f = (Fake *)c;
    if (off != 0x20) return 0xAA;
    f->status_reads++;
    return (f->clear_after >= 0 && f->polls >= f->clear_after) ? 0x06 : 0x07;   // b1, b2 set as noise: only b0 counts
}
static bool f_poll(void *c) { ((Fake *)c)->polls++; return true; }
static uint32_t f_now(void *c) { Fake *f = (Fake *)c; const uint32_t t = f->now; f->now += f->step; return t; }

int main()
{
    using namespace msxdisk;
    // D1
    CHECK(geometry(737280) == GEO_720 && geometry(655360) == GEO_640 && geometry(368640) == GEO_360 && geometry(327680) == GEO_320);
    CHECK(geometry(0) == GEO_NONE && geometry(737279) == GEO_NONE && geometry(737281) == GEO_NONE && geometry(1474560) == GEO_NONE && geometry(184320) == GEO_NONE);
    CHECK(geometry(737280ull + (1ull << 32)) == GEO_NONE);
    {
        char t[200];
        refuse_text(1474560, t, sizeof t);
        CHECK(strstr(t, "1474560") && strstr(t, "737280") && strstr(t, "655360") && strstr(t, "368640") && strstr(t, "327680"));
        char s[12];
        refuse_text(1474560, s, sizeof s);
        CHECK(strlen(s) == 11);
        char z[1] = {'x'};
        refuse_text(5, z, 1);
        CHECK(z[0] == 0);
        refuse_text(5, z, 0);
        CHECK(z[0] == 0);
    }
    // D2
    CHECK(blank_bytes(GEO_720) == 737280 && blank_bytes(GEO_360) == 368640);
    CHECK(blank_bytes(GEO_640) == 0 && blank_bytes(GEO_320) == 0 && blank_bytes(GEO_NONE) == 0 && blank_bytes(99) == 0);
    CHECK(geometry(blank_bytes(GEO_720)) == GEO_720 && geometry(blank_bytes(GEO_360)) == GEO_360);
    CHECK(image_crc(GEO_720) == 0x875a929fu);   // same constant in tools/test_mkdsk.py
    CHECK(image_crc(GEO_360) == 0x3f966c74u);
    for (int g = GEO_720; g <= GEO_360; g += GEO_360 - GEO_720) {
        const uint32_t total = blank_bytes(g) / 512;
        uint8_t b[512], s[512];
        CHECK(blank_sector(g, 0, b));
        const unsigned media = g == GEO_720 ? 0xF9 : 0xF8, spf = g == GEO_720 ? 3 : 2, heads = g == GEO_720 ? 2 : 1;
        CHECK(rd16(b + 0x0B) == 512 && b[0x0D] == 2 && rd16(b + 0x0E) == 1 && b[0x10] == 2 && rd16(b + 0x11) == 112);
        CHECK(rd16(b + 0x13) == total && b[0x15] == media && rd16(b + 0x16) == spf && rd16(b + 0x18) == 9 && rd16(b + 0x1A) == heads);
        CHECK(b[0] == 0xEB || b[0] == 0xE9);
        // the FAT covers every cluster of the data area; both FATs equal, first entries media FF FF, the rest free
        const unsigned root0 = 1 + 2 * spf, data0 = root0 + 7, nclus = (total - data0) / 2;
        CHECK((nclus + 2) * 3 / 2 <= spf * 512);
        bool fat_ok = true;
        for (unsigned n = 0; n < 2; n++) for (unsigned k = 0; k < spf; k++) {
            blank_sector(g, 1 + n * spf + k, s);
            for (int i = 0; i < 512; i++) {
                const uint8_t want = k == 0 && i == 0 ? media : (k == 0 && (i == 1 || i == 2)) ? 0xFF : 0;
                fat_ok = fat_ok && s[i] == want;
            }
        }
        CHECK(fat_ok);
        bool root_ok = true, data_ok = true;
        for (unsigned l = root0; l < data0; l++) { blank_sector(g, l, s); for (int i = 0; i < 512; i++) root_ok = root_ok && s[i] == 0; }
        for (unsigned l = data0; l < total; l++) { blank_sector(g, l, s); for (int i = 0; i < 512; i++) data_ok = data_ok && s[i] == 0xE5; }
        CHECK(root_ok && data_ok);
        CHECK(!blank_sector(g, total, s) && !blank_sector(g, 0xFFFFFFFFu, s));
    }
    {
        uint8_t s[512];
        memset(s, 0x77, sizeof s);
        CHECK(!blank_sector(GEO_640, 0, s) && !blank_sector(GEO_320, 0, s) && !blank_sector(GEO_NONE, 0, s));
        CHECK(s[0] == 0x77 && s[511] == 0x77);
    }
    // D3
    {
        Fake f; memset(&f, 0, sizeof f);
        const Regs r = {&f, f_wr, f_rd};
        set_ro(r, 0, true); set_ro(r, 1, true); set_ro(r, 1, false); set_ro(r, 2, true); set_ro(r, -1, true);
        CHECK(f.nwr == 3);
        CHECK(f.wr_off[0] == 0x01 && f.wr_val[0] == 1 && f.wr_off[1] == 0x09 && f.wr_val[1] == 1 && f.wr_off[2] == 0x09 && f.wr_val[2] == 0);
    }
    // D4
    {
        Fake f; memset(&f, 0, sizeof f);
        const Regs r = {&f, f_wr, f_rd};
        f.clear_after = 0;
        CHECK(!dirty(r));
        CHECK(drain(r, f_poll, &f, f_now, 0) && f.polls == 0);
        memset(&f, 0, sizeof f); f.clear_after = 3; f.step = 1;
        CHECK(dirty(r));
        CHECK(drain(r, f_poll, &f, f_now, 1000) && f.polls == 3);
        CHECK(!dirty(r));
        memset(&f, 0, sizeof f); f.clear_after = -1; f.step = 1;
        CHECK(!drain(r, f_poll, &f, f_now, 50));
        CHECK(f.polls >= 40 && f.polls <= 51);
        memset(&f, 0, sizeof f); f.clear_after = -1; f.step = 1;
        CHECK(!drain(r, nullptr, &f, f_now, 5) && f.polls == 0);
        memset(&f, 0, sizeof f); f.clear_after = -1; f.step = 1;
        CHECK(!drain(r, f_poll, &f, f_now, 0));
        memset(&f, 0, sizeof f); f.clear_after = 4; f.step = 7; f.now = 0xFFFFFFF0u;   // the ms clock wraps inside the wait
        CHECK(drain(r, f_poll, &f, f_now, 1000) && f.polls == 4);
        memset(&f, 0, sizeof f); f.clear_after = -1; f.step = 7; f.now = 0xFFFFFFF0u;
        CHECK(!drain(r, f_poll, &f, f_now, 100));
    }
    printf(fails ? "FAILED: %d\n" : "msxdisk: all ok\n", fails);
    return fails != 0;
}
