// SPDX-License-Identifier: GPL-3.0-or-later
// Disk helpers of the MSX core: see msxdisk.h. The blank images are the MSX-DOS 1 formats (FAT12, 512 byte sectors, 2 sectors a cluster, 112 root entries,
// one reserved sector): 720 KB = 80 tracks, 2 sides, 9 sectors, media F9, 3 sectors a FAT; 360 KB = 1 side, media F8, 2 sectors a FAT.
// tools/mkdsk.py builds the same bytes; test_msxdisk.cc and test_mkdsk.py hold one CRC32 each of them.
// Checked 2026-12-21 against real MSX disk images (formatted by NO$MSX, DSKTOOL, DiskMgr, fMSX, RuMSX, Sony, Canon and Melco disk ROMs): the BPB (0x0B-0x1D) of both formats,
// the media byte and FAT bytes 0-2 are byte-equal; 0x1E = RET with zeros after it is what NO$MSX's blank disks carry (the other formatters write D0 = RET NC and a loader
// there); the jump at 0 is EB 3C 90 where those formatters write EB FE 90. Whether a disk ROM boots it to Disk BASIC is the board's check (media plan 3.3).
#include "msxdisk.h"

namespace msxdisk {

namespace {

enum { SEC = 512, ST_OFF = 0x20, UNIT_STEP = 8, RO_OFF = 1 };

struct Fmt {
    uint16_t total;   // sectors
    uint8_t media, heads, spf;
};
const Fmt FMT720 = {1440, 0xF9, 2, 3};
const Fmt FMT360 = {720, 0xF8, 1, 2};
enum { SPT = 9, SPC = 2, RESERVED = 1, NFAT = 2, ROOT_ENTRIES = 112, ROOT_SECTORS = ROOT_ENTRIES * 32 / SEC, FILL = 0xE5 };

const Fmt *fmt_of(int geo)
{
    return geo == GEO_720 ? &FMT720 : geo == GEO_360 ? &FMT360 : nullptr;
}

void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

void add(char *out, int cap, int *pos, const char *t)
{
    while (*t && *pos < cap - 1) out[(*pos)++] = *t++;
    out[*pos] = 0;
}

void add_num(char *out, int cap, int *pos, uint64_t v)
{
    char d[24];
    int n = 0;
    do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) { if (*pos < cap - 1) out[(*pos)++] = d[--n]; else --n; }
    out[*pos] = 0;
}

}  // namespace

int geometry(uint64_t bytes)
{
    switch (bytes) {
    case 737280: return GEO_720;
    case 655360: return GEO_640;
    case 368640: return GEO_360;
    case 327680: return GEO_320;
    default: return GEO_NONE;
    }
}

void refuse_text(uint64_t bytes, char *out, int cap)
{
    if (cap <= 0) return;
    int pos = 0;
    out[0] = 0;
    add(out, cap, &pos, "Disk image is ");
    add_num(out, cap, &pos, bytes);
    add(out, cap, &pos, " bytes; need 737280, 655360, 368640 or 327680");
}

uint32_t blank_bytes(int geo)
{
    const Fmt *f = fmt_of(geo);
    return f ? (uint32_t)f->total * SEC : 0;
}

bool blank_sector(int geo, uint32_t lba, uint8_t out[512])
{
    const Fmt *f = fmt_of(geo);
    if (!f || lba >= f->total) return false;
    const uint32_t fat0 = RESERVED, root0 = RESERVED + NFAT * f->spf, data0 = root0 + ROOT_SECTORS;
    for (int i = 0; i < SEC; i++) out[i] = 0;
    if (lba == 0) {
        out[0] = 0xEB; out[1] = 0x3C; out[2] = 0x90;          // short jump over the BPB
        const char *oem = "TRX64MSX";
        for (int i = 0; i < 8; i++) out[3 + i] = (uint8_t)oem[i];
        put16(out + 0x0B, SEC);
        out[0x0D] = SPC;
        put16(out + 0x0E, RESERVED);
        out[0x10] = NFAT;
        put16(out + 0x11, ROOT_ENTRIES);
        put16(out + 0x13, f->total);
        out[0x15] = f->media;
        put16(out + 0x16, f->spf);
        put16(out + 0x18, SPT);
        put16(out + 0x1A, f->heads);
        put16(out + 0x1C, 0);                                  // hidden sectors
        out[0x1E] = 0xC9;                                      // boot entry of the disk ROM ($C01E): RET, the disk ROM goes on as without boot code
    } else if (lba >= data0) {
        for (int i = 0; i < SEC; i++) out[i] = FILL;
    } else if (lba >= fat0 && lba < root0) {
        const uint32_t k = (lba - fat0) % f->spf;              // first sector of either FAT: media byte, then FF FF
        if (k == 0) { out[0] = f->media; out[1] = 0xFF; out[2] = 0xFF; }
    }
    return true;
}

void set_ro(const Regs &r, int unit, bool ro)
{
    if (unit < 0 || unit > 1) return;
    r.wr(r.ctx, (unsigned)unit * UNIT_STEP + RO_OFF, ro ? 1 : 0);
}

bool dirty(const Regs &r)
{
    return (r.rd(r.ctx, ST_OFF) & 1) != 0;
}

bool drain(const Regs &r, bool (*poll)(void *), void *pctx, uint32_t (*now_ms)(void *), uint32_t limit_ms)
{
    const uint32_t t0 = now_ms(pctx);
    for (;;) {
        if (!dirty(r)) return true;
        if ((uint32_t)(now_ms(pctx) - t0) >= limit_ms) return false;
        if (poll) poll(pctx);
    }
}

}  // namespace msxdisk
