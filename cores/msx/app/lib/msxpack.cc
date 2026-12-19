// SPDX-License-Identifier: GPL-3.0-or-later
// The pack writer (msxpack.h). What it reproduces, byte for byte (S5, app/tests/test_pack.cc, proves it against the vendored tools):
//   machine pack   createComp.py: header, ID, devices, the slots' blocks, keyboard tables; the ROM parts as that file computes them from each file's size
//   firmware pack  createDev.py: 16 byte header, 256-entry directory by fixed ID, the configurations, the ROM address table, the ROMs, the name table
// The ROM-independent records come from the table as bytes; the table operations are described at the top of app/tools/mkmachines.py.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "msxpack.h"

namespace msxpack {

namespace {

const uint32_t NONE32 = 0xFFFFFFFFu;
const uint32_t BLK = 16384;

struct RomRef {
    uint8_t sha1[20];
    uint16_t name;
    uint32_t skip, size;
    uint8_t mirror;
};
struct MachineRec {
    uint16_t name, vendor;
    uint8_t gen, video, kbd, builtin;
    uint32_t ops;
};
struct FwCfg {
    uint8_t id;
    uint32_t ops;
};

#include "machines.inc"

enum { OP_END = 0, OP_RAW = 1, OP_ROM = 2, OP_LIST = 3, OP_DEVROM = 4, OP_KBD = 5 };
enum { SEG_NONE = 0, SEG_BYTES = 1, SEG_ROM = 2 };

uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

void hex40(const uint8_t *sha1, char *out)
{
    static const char H[] = "0123456789abcdef";
    for (int i = 0; i < 20; i++) {
        out[2 * i] = H[sha1[i] >> 4];
        out[2 * i + 1] = H[sha1[i] & 15];
    }
    out[40] = 0;
}

bool fail(Writer *w, const char *why)
{
    if (!w->err) {
        w->err = 1;
        w->errmsg = why;
    }
    return false;
}

struct Msg {
    char *p;
    size_t n, cap;
    void s(const char *t) { while (*t && n + 1 < cap) p[n++] = *t++; p[n] = 0; }
    void u(uint64_t v)
    {
        char d[24];
        int k = 0;
        do { d[k++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (k && n + 1 < cap) p[n++] = d[--k];
        p[n] = 0;
    }
};

// a ROM file that is shorter than its definition needs
bool fail_short(Writer *w, uint32_t ref, uint32_t have, uint64_t need)
{
    if (w->err) return false;
    Msg m = {w->errbuf, 0, sizeof w->errbuf};
    m.s("ROM file ");
    m.s(k_pool + k_refs[ref].name);
    m.s(" has ");
    m.u(have);
    m.s(" bytes, its definition needs ");
    m.u(need);
    m.s(" (skip + size)");
    return fail(w, w->errbuf);
}

// What a ROM file makes of a reference (createComp.py: the size attribute or the file size, the bytes from `skip`, rounded to 16 KiB).
struct Calc {
    uint32_t token, fsz, file_size, skip, dlen;
    uint64_t size;     // data length rounded up to 16 KiB
    uint32_t reps;     // the data repeated this many times inside `size` (the rest is 0xFF)
};

bool note_missing(Writer *w, uint32_t ref)
{
    const RomRef &r = k_refs[ref];
    char hex[41];
    hex40(r.sha1, hex);
    const char *name = k_pool + r.name;
    for (uint32_t i = 0; i < w->mn && i < w->mcap; i++) {
        if (!strcmp(w->miss[i].sha1, hex) && !strcmp(w->miss[i].name, name)) return true;
    }
    if (w->mn < w->mcap) {
        w->miss[w->mn].name = name;
        memcpy(w->miss[w->mn].sha1, hex, 41);
    }
    w->mn++;
    return true;
}

bool lookup(Writer *w, uint32_t ref, Calc *c)
{
    const RomRef &r = k_refs[ref];
    char hex[41];
    hex40(r.sha1, hex);
    memset(c, 0, sizeof *c);
    if (!w->io.find(w->io.ctx, k_pool + r.name, hex, &c->fsz, &c->token)) return false;
    c->skip = r.skip;
    c->file_size = r.size != NONE32 ? r.size : c->fsz;
    if (r.size != NONE32 && (uint64_t)c->fsz < (uint64_t)r.skip + r.size) return fail_short(w, ref, c->fsz, (uint64_t)r.skip + r.size);
    return true;
}

// a ROM without a size in its definition, whose record (blocks of the whole file) would promise more than the data after `skip` holds
bool fail_promise(Writer *w, uint32_t ref, uint32_t have)
{
    if (w->err) return false;
    Msg m = {w->errbuf, 0, sizeof w->errbuf};
    m.s("ROM file ");
    m.s(k_pool + k_refs[ref].name);
    m.s(" has ");
    m.u(have);
    m.s(" bytes: after its skip of ");
    m.u(k_refs[ref].skip);
    m.s(" the data is shorter than the blocks its record would promise");
    return fail(w, w->errbuf);
}

// A lookup that fails. While measuring it is a missing ROM, to be named. While streaming the file was there when the pack was measured: that is an error.
bool lost(Writer *w, uint32_t ref)
{
    if (!w->dry) return fail(w, "a ROM file vanished after the pack was measured");
    return note_missing(w, ref);
}

// plain ROM / part of a list. `expand`: createComp.py's `(parts or mirror)` of a list part after the first, else the mirror flag alone.
bool rom_calc(Writer *w, uint32_t ref, bool list, bool expand, Calc *c)
{
    if (!lookup(w, ref, c)) return false;
    c->dlen = c->skip >= c->fsz ? 0 : (c->file_size < c->fsz - c->skip ? c->file_size : c->fsz - c->skip);
    c->size = ((uint64_t)c->dlen + BLK - 1) / BLK * BLK;
    c->reps = 1;
    if (expand || k_refs[ref].mirror) {
        if (c->dlen == 0) {
            if (list) fail(w, "an empty ROM in a list of ROMs (createComp.py divides by zero)");
        } else if (c->size % c->dlen == 0) {
            c->reps = (uint32_t)(c->size / c->dlen);
        }
    }
    return !w->err;
}

void seg_bytes(Writer *w, const uint8_t *p, uint32_t n)
{
    w->segk = SEG_BYTES;
    w->rp = p;
    w->rlen = n;
    w->rpos = 0;
    w->seglen = n;
}

void seg_rom(Writer *w, const Calc &c, uint64_t length)
{
    w->segk = SEG_ROM;
    w->tok = c.token;
    w->skip = c.skip;
    w->dlen = c.dlen;
    w->reps = c.reps;
    w->spos = 0;
    w->seglen = length;
}

void record8(Writer *w, uint8_t addr, uint8_t type, uint32_t p0, uint32_t p1)
{
    if (p0 > 255 || p1 > 255) { fail(w, "a block count over 8 bits"); return; }
    w->rec[0] = 0; w->rec[1] = addr; w->rec[2] = type; w->rec[3] = (uint8_t)p0; w->rec[4] = (uint8_t)p1;
    w->rec[5] = w->rec[6] = w->rec[7] = 0;
}

// the next piece of a machine pack; false at the end (or on an error)
bool next_machine(Writer *w)
{
    for (;;) {
        const uint8_t *o = w->ops + w->pc;
        switch (o[0]) {
        case OP_END:
            return false;
        case OP_RAW:
            seg_bytes(w, o + 2, o[1]);
            w->pc += 2u + o[1];
            return true;
        case OP_ROM: {
            const uint32_t ref = u16(o + 2);
            Calc c;
            if (w->sub == 0) {
                if (!rom_calc(w, ref, false, false, &c)) {
                    if (w->err || !lost(w, ref)) return false;
                    w->pc += 4;
                    continue;
                }
                const uint32_t blocks = (c.file_size + BLK - 1) / BLK;
                if ((uint64_t)blocks * BLK != c.size) return fail_promise(w, ref, c.fsz);
                record8(w, o[1], 1, blocks & 0xFF, blocks >> 8);
                if (w->err) return false;
                seg_bytes(w, w->rec, 8);
                w->sub = 1;
                return true;
            }
            w->sub = 0;
            w->pc += 4;
            if (!rom_calc(w, ref, false, false, &c)) return fail(w, "a ROM file vanished between the lookup and the read");
            if (!c.size) continue;
            seg_rom(w, c, c.size);
            return true;
        }
        case OP_LIST: {
            const uint32_t n = o[2];
            if (n > MAX_PARTS) return fail(w, "too many ROMs in a block");
            const uint32_t len = 3 + 2 * n;
            if (w->sub == 0) {
                uint64_t total = 0;
                bool missing = false;
                for (uint32_t i = 0; i < n; i++) {
                    Calc c;
                    const uint32_t ref = u16(o + 3 + 2 * i);
                    if (!rom_calc(w, ref, true, i > 0, &c)) {
                        if (w->err || !lost(w, ref)) return false;
                        missing = true;
                    } else {
                        total += c.size;
                    }
                }
                if (missing || n == 0) { w->pc += len; continue; }
                record8(w, o[1], 1, (uint32_t)((total / BLK) & 0xFF), (uint32_t)((total / BLK) >> 8));
                if (w->err) return false;
                seg_bytes(w, w->rec, 8);
                w->sub = 1;
                return true;
            }
            const uint32_t i = w->sub - 1;
            Calc c;
            if (!rom_calc(w, u16(o + 3 + 2 * i), true, i > 0, &c)) return fail(w, "a ROM file vanished between the lookup and the read");
            if (++w->sub > n) { w->sub = 0; w->pc += len; }
            if (!c.size) continue;
            seg_rom(w, c, c.size);
            return true;
        }
        case OP_DEVROM: {
            // rec8 = createComp's device record with size 0, ref16 behind it (create_msx_config_device)
            const uint32_t ref = u16(o + 9);
            Calc c;
            if (!lookup(w, ref, &c)) {
                if (w->err || !lost(w, ref)) return false;
                w->pc += 11;
                continue;
            }
            if (c.fsz < c.skip && k_refs[ref].size == NONE32) return fail(w, "device ROM smaller than its rom_skip");
            const uint64_t rsz = k_refs[ref].size != NONE32 ? k_refs[ref].size : (uint64_t)(c.fsz - c.skip);
            const uint64_t avail = c.skip >= c.fsz ? 0 : c.fsz - c.skip;
            c.dlen = (uint32_t)(rsz < avail ? rsz : avail);
            c.size = ((uint64_t)c.dlen + BLK - 1) / BLK * BLK;
            c.reps = 1;
            if (w->sub == 0) {
                const uint64_t units = (rsz + BLK - 1) / BLK;
                if (units > 255) return fail(w, "device ROM over 255 x 16 KiB");
                memcpy(w->rec, o + 1, 8);
                w->rec[5] = (uint8_t)units;
                seg_bytes(w, w->rec, 8);
                w->sub = 1;
                return true;
            }
            w->sub = 0;
            w->pc += 11;
            if (!c.size) continue;
            seg_rom(w, c, c.size);
            return true;
        }
        case OP_KBD: {
            const uint32_t li = o[1], ci = o[2];
            const uint32_t clen = ci == 0xFF ? 0 : k_kbd_chars_off[ci + 1] - k_kbd_chars_off[ci];
            const uint32_t parts = (clen + 511) / 512;
            const uint32_t s = w->sub;
            if (s >= 2 * parts + 2) { w->sub = 0; w->pc += 3; continue; }
            w->sub++;
            const bool header = (s & 1) == 0;
            const uint32_t part = s / 2;
            if (part < parts) {
                if (header) {
                    const uint8_t r[8] = {2, 1, (uint8_t)part, (uint8_t)parts, 0, 0, 0, 0};
                    memcpy(w->rec, r, 8);
                    seg_bytes(w, w->rec, 8);
                } else {
                    const uint32_t from = part * 512, n = clen - from < 512 ? clen - from : 512;
                    memcpy(w->kbuf, k_kbd_chars + k_kbd_chars_off[ci] + from, n);
                    memset(w->kbuf + n, 0, 512 - n);
                    seg_bytes(w, w->kbuf, 512);
                }
            } else if (header) {
                const uint8_t r[8] = {2, 0, 0, 0, 0, 0, 0, 0};
                memcpy(w->rec, r, 8);
                seg_bytes(w, w->rec, 8);
            } else {
                seg_bytes(w, k_kbd_layout[li], 512);
            }
            return true;
        }
        default:
            return fail(w, "table: unknown operation");
        }
    }
}

bool same_rom(uint32_t a, uint32_t b)
{
    return !memcmp(k_refs[a].sha1, k_refs[b].sha1, 20) && k_refs[a].skip == k_refs[b].skip && k_refs[a].size == k_refs[b].size;
}

int fw_slot(const Writer *w, uint32_t ref)
{
    for (uint32_t i = 0; i < w->nroms; i++) {
        if (same_rom(w->roms[i].ref, ref)) return (int)i;
    }
    return -1;
}

const FwCfg *fw_cfgs(int region) { return region == REGION_JP ? k_fw_jp : k_fw_en; }

// the next piece of the firmware pack: header, directory, END, configurations, ROM table, ROMs, names
bool next_firmware(Writer *w)
{
    const FwCfg *cfg = fw_cfgs(w->region);
    const uint32_t ncfg = k_fw_count[w->region];
    for (;;) {
        switch (w->fw_phase) {
        case 0:
            memset(w->rec, 0, 16);
            w->rec[0] = 'M'; w->rec[1] = 's'; w->rec[2] = 'X';
            put32(w->rec + 4, w->rom_start);
            put32(w->rec + 8, w->names_addr);
            seg_bytes(w, w->rec, 16);
            w->fw_phase = 1;
            return true;
        case 1:
            seg_bytes(w, w->fwtab, 1024);
            w->fw_phase = 2;
            return true;
        case 2: {
            static const uint8_t END[6] = {7, 0, 0, 0, 0, 0};
            seg_bytes(w, END, 6);
            w->fw_phase = 3;
            w->fw_cfg = 0;
            w->fw_pc = ncfg ? cfg[0].ops : 0;
            return true;
        }
        case 3: {
            if (w->fw_cfg >= ncfg) { w->fw_phase = 4; continue; }
            const uint8_t *o = k_fw_ops + w->fw_pc;
            if (o[0] == OP_END) {
                static const uint8_t END[6] = {7, 0, 0, 0, 0, 0};
                seg_bytes(w, END, 6);
                w->fw_cfg++;
                if (w->fw_cfg < ncfg) w->fw_pc = cfg[w->fw_cfg].ops;
                return true;
            }
            if (o[0] == OP_RAW) {
                seg_bytes(w, o + 2, o[1]);
                w->fw_pc += 2u + o[1];
                return true;
            }
            if (o[0] == OP_ROM) {
                const int s = fw_slot(w, u16(o + 2));
                w->fw_pc += 4;
                if (s < 0) continue;
                const uint32_t blocks = w->roms[s].blocks_bytes / BLK;
                w->rec[0] = 0; w->rec[1] = o[1]; w->rec[2] = 1; w->rec[3] = (uint8_t)s;
                w->rec[4] = (uint8_t)(blocks >> 8); w->rec[5] = (uint8_t)blocks;
                seg_bytes(w, w->rec, 6);
                return true;
            }
            return fail(w, "table: unknown firmware operation");
        }
        case 4:
            w->fw_phase = 5;
            w->fw_n = 0;
            if (!w->nroms) continue;
            seg_bytes(w, w->romtab, 4 * w->nroms);
            return true;
        case 5: {
            if (w->fw_n >= w->nroms) { w->fw_phase = 6; continue; }
            const RomSlot &r = w->roms[w->fw_n++];
            Calc c;
            memset(&c, 0, sizeof c);
            c.token = r.token; c.skip = r.skip; c.dlen = r.dlen; c.reps = 1;
            if (!r.padded) continue;
            seg_rom(w, c, r.padded);
            return true;
        }
        case 6:
            w->fw_phase = 7;
            seg_bytes(w, k_names, sizeof k_names);
            return true;
        default:
            return false;
        }
    }
}

bool next_seg(Writer *w) { return w->kind ? next_firmware(w) : next_machine(w); }

void reset_cursor(Writer *w)
{
    w->pc = w->sub = 0;
    w->segk = SEG_NONE;
    w->fw_phase = 0;
    w->given = 0;
    w->err = 0;
    w->errmsg = nullptr;
}

void init(Writer *w, int kind, const Io *io, Missing *miss, uint32_t cap)
{
    memset(w, 0, sizeof *w);
    w->io = *io;
    w->kind = kind;
    w->miss = miss;
    w->mcap = cap;
}

}  // namespace

uint32_t machine_count() { return k_machine_count; }

bool machine_info(uint32_t i, MachineInfo *out)
{
    if (i >= k_machine_count) return false;
    const MachineRec &m = k_machines[i];
    out->name = k_pool + m.name;
    out->vendor = k_pool + m.vendor;
    size_t n = 0;
    for (const char *s = out->vendor; *s && n < MAX_ID - 1; s++) out->id[n++] = *s;
    if (n < MAX_ID - 1) out->id[n++] = '/';
    for (const char *s = out->name; *s && n < MAX_ID - 1; s++) out->id[n++] = *s;
    out->id[n] = 0;
    out->generation = m.gen;
    out->video = m.video;
    out->keyboard = m.kbd;
    out->builtin = m.builtin != 0;
    out->bitstream = m.gen == 1 ? 1 : 2;
    return true;
}

bool machine_chars(uint32_t i, const uint8_t **chars, uint32_t *n)
{
    if (i >= k_machine_count) return false;
    for (const uint8_t *o = k_ops + k_machines[i].ops;;) {
        switch (o[0]) {
        case OP_END: return false;
        case OP_RAW: o += 2u + o[1]; break;
        case OP_ROM: o += 4; break;
        case OP_LIST: o += 3u + 2u * o[2]; break;
        case OP_DEVROM: o += 11; break;
        case OP_KBD:
            if (o[2] == 0xFF) return false;
            *chars = k_kbd_chars + k_kbd_chars_off[o[2]];
            *n = k_kbd_chars_off[o[2] + 1] - k_kbd_chars_off[o[2]];
            return *n != 0;
        default: return false;
        }
    }
}

int writer_machine(Writer *w, uint32_t index, const Io *io, Missing *miss, uint32_t miss_cap, uint32_t *miss_n)
{
    init(w, 0, io, miss, miss_cap);
    *miss_n = 0;
    if (index >= k_machine_count) { w->errmsg = "no such machine"; w->err = 1; return PACK_ERROR; }
    w->ops = k_ops + k_machines[index].ops;
    w->dry = true;
    uint64_t total = 0;
    while (next_machine(w)) {
        total += w->seglen;
        w->segk = SEG_NONE;
    }
    *miss_n = w->mn;
    if (w->err) return PACK_ERROR;
    if (w->mn) return PACK_MISSING;
    w->total = total;
    w->dry = false;
    w->ops = k_ops + k_machines[index].ops;
    reset_cursor(w);
    return PACK_OK;
}

int writer_firmware(Writer *w, int region, const Io *io, Missing *miss, uint32_t miss_cap, uint32_t *miss_n)
{
    init(w, 1, io, miss, miss_cap);
    *miss_n = 0;
    w->region = region == REGION_JP ? REGION_JP : REGION_EN;
    const FwCfg *cfg = fw_cfgs(w->region);
    const uint32_t ncfg = k_fw_count[w->region];
    for (uint32_t i = 0; i < 256; i++) put32(w->fwtab + 4 * i, 0x10 + 1024);
    uint32_t addr = 0x10 + 1024 + 6;
    for (uint32_t c = 0; c < ncfg; c++) {
        put32(w->fwtab + 4 * cfg[c].id, addr);
        uint32_t nrec = 0;
        for (const uint8_t *o = k_fw_ops + cfg[c].ops; o[0] != OP_END;) {
            if (o[0] == OP_RAW) {
                nrec += o[1] / 6u;
                o += 2 + o[1];
            } else if (o[0] == OP_ROM) {
                const uint32_t ref = u16(o + 2);
                Calc cc;
                if (!lookup(w, ref, &cc)) {
                    if (w->err) { *miss_n = w->mn; return PACK_ERROR; }
                    note_missing(w, ref);
                } else {
                    nrec++;
                    if (fw_slot(w, ref) < 0) {
                        if (w->nroms >= MAX_FW_ROMS) { *miss_n = w->mn; w->errmsg = "too many firmware ROMs"; w->err = 1; return PACK_ERROR; }
                        RomSlot &r = w->roms[w->nroms++];
                        r.ref = ref;
                        r.token = cc.token;
                        r.skip = cc.skip;
                        const uint32_t file_size = k_refs[ref].size != NONE32 ? k_refs[ref].size : cc.fsz;
                        const uint32_t avail = cc.skip >= cc.fsz ? 0 : cc.fsz - cc.skip;
                        r.dlen = file_size < avail ? file_size : avail;
                        r.padded = (r.dlen + BLK - 1) / BLK * BLK;
                        r.blocks_bytes = ((file_size + BLK - 1) / BLK) * BLK;
                    }
                }
                o += 4;
            } else {
                w->errmsg = "table: unknown firmware operation";
                w->err = 1;
                *miss_n = w->mn;
                return PACK_ERROR;
            }
        }
        addr += 6 * nrec + 6;
    }
    *miss_n = w->mn;
    w->rom_start = addr;
    uint32_t at = addr + 4 * w->nroms, start = 0;
    uint64_t data = 0;
    for (uint32_t i = 0; i < w->nroms; i++) {
        put32(w->romtab + 4 * i, at + start);
        start += w->roms[i].blocks_bytes;
        data += w->roms[i].padded;
    }
    w->names_addr = (uint32_t)(at + data);
    w->total = at + data + sizeof k_names;
    reset_cursor(w);
    return PACK_OK;
}

uint64_t writer_size(const Writer *w) { return w->total; }

const char *writer_error(const Writer *w) { return w->errmsg; }

uint32_t writer_read(Writer *w, uint8_t *dst, uint32_t cap)
{
    uint32_t n = 0;
    while (n < cap && !w->err) {
        if (w->segk == SEG_NONE) {
            if (!next_seg(w)) {
                if (!w->err && w->given + n != w->total) fail(w, "the pack ended at another size than it was measured");
                break;
            }
            continue;
        }
        if (w->segk == SEG_BYTES) {
            uint32_t k = w->rlen - w->rpos;
            if (k > cap - n) k = cap - n;
            memcpy(dst + n, w->rp + w->rpos, k);
            w->rpos += k;
            n += k;
            if (w->rpos == w->rlen) w->segk = SEG_NONE;
        } else {
            const uint64_t limit = (uint64_t)w->dlen * w->reps;       // below it: the file's bytes (repeated), above it up to seglen: 0xFF
            uint64_t k = w->seglen - w->spos;
            if (k > cap - n) k = cap - n;
            uint32_t done = 0;
            while (done < k) {
                const uint64_t p = w->spos + done;
                if (p >= limit) {
                    memset(dst + n + done, 0xFF, (size_t)(k - done));
                    done = (uint32_t)k;
                    break;
                }
                const uint32_t in = (uint32_t)(p % w->dlen);
                uint64_t chunk = w->dlen - in;
                if (chunk > k - done) chunk = k - done;
                if (chunk > limit - p) chunk = limit - p;
                const uint32_t got = w->io.read(w->io.ctx, w->tok, w->skip + in, dst + n + done, (uint32_t)chunk);
                if (got < chunk) {
                    fail(w, "a ROM file ended before its size");
                    break;
                }
                done += (uint32_t)chunk;
            }
            if (w->err) break;
            w->spos += k;
            n += (uint32_t)k;
            if (w->spos == w->seglen) w->segk = SEG_NONE;
        }
    }
    w->given += n;
    if (!w->err && w->given > w->total) fail(w, "the pack is longer than it was measured");
    // everything handed out: the table must be at its end too (a stream that is longer than measured is an error, not a silent cut)
    if (!w->err && w->given == w->total && (w->segk != SEG_NONE || next_seg(w))) fail(w, "the pack is longer than it was measured");
    return n;
}

}  // namespace msxpack
