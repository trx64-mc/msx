// SPDX-License-Identifier: GPL-3.0-or-later
// See msxnv.h. The layout is nvram.sv's, read from its instructions: segments 0 header, 1 SRAM, 2 RTC, 3 Matsushita, 4 S1985, 5 flash header, 6 flash blocks
// (the states of nvram.sv:169-173), seg_on as nvram.sv:195-197, the flash address as nvram.sv:203-212. The register protocol is the window of rtl/own/msx_devram.sv; the sequence of this file is that of
// sim/nv/nv_app.cc, which the test uses as the oracle (it compares files and machines, not the order of the accesses), with three differences: the window opens before the wait for the
// machine's writes (the oracle waits first), load clears LOST before its writes and reads it after them, and load takes NAME.tmp where NAME is gone. No heap: one sector on the stack, the
// files are streamed.
#include "msxnv.h"
#include <string.h>

namespace msxnv {

namespace {

enum { NV_CTRL = 0x00, NV_STATUS = 0x01, NV_SEL = 0x02, NV_ADDR = 0x04, NV_DIN = 0x06, NV_DOUT = 0x07, NV_GO = 0x08 };
enum { NVS_READY = 1, NVS_BUSY = 2, NVS_CLOSED = 128 };
enum { DEV_RTC = 0, DEV_MATSU = 1, DEV_S1985 = 2, DEV_CTL = 3 };
enum { SEG_HEADER = 0, SEG_SRAM, SEG_RTC, SEG_MATSU, SEG_S1985, SEG_FLHDR, SEG_FLASH };
enum { WAIT_MS = 500, WAIT_TRIES = 4000000, SECTOR = 512, MAX_PATH_TMP = 264 };

struct Win {
    const Regs &r;
    char *msg;
    int msglen;
};

void setmsg(char *msg, int len, const char *a, const char *b = "")
{
    if (!msg || len <= 0) return;
    int n = 0;
    for (const char *s = a; *s && n < len - 1; s++) msg[n++] = *s;
    for (const char *s = b; *s && n < len - 1; s++) msg[n++] = *s;
    msg[n] = 0;
}

bool wait_status(const Regs &r, uint8_t mask, uint8_t want)
{
    const uint32_t t0 = r.now_ms(r.ctx);
    for (int i = 0; i < WAIT_TRIES; i++) {
        if ((r.rd(r.ctx, NV_STATUS) & mask) == want) return true;
        if ((uint32_t)(r.now_ms(r.ctx) - t0) > WAIT_MS) break;
    }
    return (r.rd(r.ctx, NV_STATUS) & mask) == want;
}

bool queue_empty(const Regs &r)
{
    const uint32_t t0 = r.now_ms(r.ctx);
    for (int i = 0; i < WAIT_TRIES; i++) {
        if (r.status0(r.ctx) & 0x80) return true;
        if ((uint32_t)(r.now_ms(r.ctx) - t0) > WAIT_MS) break;
    }
    return (r.status0(r.ctx) & 0x80) != 0;
}

bool nv_open(const Regs &r)
{
    r.wr(r.ctx, NV_CTRL, 1);
    return wait_status(r, NVS_READY, NVS_READY);
}
bool nv_close(const Regs &r)
{
    r.wr(r.ctx, NV_CTRL, 0);
    return wait_status(r, NVS_CLOSED, NVS_CLOSED);
}

bool go(const Regs &r, int sel, unsigned addr, bool write, uint8_t v)
{
    if (!wait_status(r, NVS_BUSY, 0)) return false;
    r.wr(r.ctx, NV_SEL, (uint8_t)sel);
    r.wr(r.ctx, NV_ADDR, addr & 0xFF);
    r.wr(r.ctx, NV_ADDR + 1, (addr >> 8) & 7);
    r.wr(r.ctx, NV_DIN, v);
    r.wr(r.ctx, NV_GO, write ? 1 : 0);
    return wait_status(r, NVS_BUSY, 0);
}
bool dev_rd(const Regs &r, int sel, unsigned addr, uint8_t &v)
{
    if (!go(r, sel, addr, false, 0)) return false;
    v = r.rd(r.ctx, NV_DOUT);
    return true;
}
bool dev_wr(const Regs &r, int sel, unsigned addr, uint8_t v) { return go(r, sel, addr, true, v); }
bool clear_dirty(const Regs &r, unsigned mask) { return dev_wr(r, DEV_CTL, 0x20, (uint8_t)(mask & 7)); }

bool set_tables(const Regs &r, const Cfg &c)
{
    for (int n = 0; n < 4; n++) {
        uint8_t b[11];
        b[0] = c.fa[n].en;
        for (int k = 0; k < 4; k++) b[1 + k] = (uint8_t)(c.fa[n].addr >> (8 * k));
        for (int k = 0; k < 3; k++) b[5 + k] = (uint8_t)(c.fa[n].lo >> (8 * k));
        for (int k = 0; k < 3; k++) b[8 + k] = (uint8_t)(c.fa[n].size >> (8 * k));
        for (int k = 0; k < 11; k++)
            if (!dev_wr(r, DEV_CTL, 0x40 + 16 * n + k, b[k])) return false;
    }
    for (unsigned k = 0; k < 32; k++)   // FLMAP is cleared (nvram clears fl_map at load_rise)
        if (!dev_wr(r, DEV_CTL, k, 0)) return false;
    return true;
}

// ---- the layout
void header(const Cfg &c, uint8_t *h)
{
    memset(h, 0, SECTOR);
    memcpy(h, "MSXNVRAM", 8);
    const uint32_t kb = c.sram_bytes[0] / 1024;
    h[8] = 1;
    h[9] = (uint8_t)kb;
    h[10] = (uint8_t)(kb >> 8);
    h[11] = c.rtc;
    h[12] = c.matsu;
    h[13] = c.s1985;
}
bool fl_on(const Cfg &c, int cart) { return c.fa[2 * cart].en || c.fa[2 * cart + 1].en; }
bool seg_on(const Cfg &c, int o, int seg)
{
    switch (seg) {
        case SEG_HEADER: return o == 0;
        case SEG_SRAM: return c.sram_bytes[o] != 0;
        case SEG_RTC: return o == 0 && c.rtc;
        case SEG_MATSU: return o == 0 && c.matsu;
        case SEG_S1985: return o == 0 && c.s1985;
        default: return o != 0 && fl_on(c, o - 1);
    }
}
unsigned seg_len(const Cfg &c, int o, int seg) { return seg == SEG_SRAM ? c.sram_bytes[o] / SECTOR : seg == SEG_MATSU ? 4 : 1; }
// chip address of a flash block's byte -> the memory of the cartridge, as nvram.sv:fhit / fsys
bool fhit(const Cfg &c, int o, uint32_t chip, uint32_t &sys)
{
    for (int k = 0; k < 2; k++) {
        const Flash &a = c.fa[2 * (o - 1) + k];
        if (a.en && chip >= a.lo && chip - a.lo < (a.size << 13)) {
            sys = a.addr + (chip - a.lo);
            return true;
        }
    }
    return false;
}
// the 512 bytes of a flash sector (hits from memory in runs, the rest 0xFF) / the hits of a sector into memory
void flash_sector_rd(const Regs &r, const Cfg &c, int o, uint32_t chip, uint8_t *s)
{
    for (int i = 0; i < SECTOR;) {
        uint32_t sys, s2;
        if (!fhit(c, o, chip + i, sys)) { s[i++] = 0xFF; continue; }
        int j = i + 1;
        while (j < SECTOR && fhit(c, o, chip + j, s2) && s2 == sys + (uint32_t)(j - i)) j++;
        r.mem_rd(r.ctx, sys, s + i, (uint32_t)(j - i));
        i = j;
    }
}
void flash_sector_wr(const Regs &r, const Cfg &c, int o, uint32_t chip, const uint8_t *s)
{
    for (int i = 0; i < SECTOR;) {
        uint32_t sys, s2;
        if (!fhit(c, o, chip + i, sys)) { i++; continue; }
        int j = i + 1;
        while (j < SECTOR && fhit(c, o, chip + j, s2) && s2 == sys + (uint32_t)(j - i)) j++;
        r.mem_wr(r.ctx, sys, s + i, (uint32_t)(j - i));
        i = j;
    }
}

bool tmp_name(const char *path, char *out)
{
    const size_t n = strlen(path);
    if (n + 5 > MAX_PATH_TMP) return false;
    memcpy(out, path, n);
    memcpy(out + n, ".tmp", 5);
    return true;
}

// one owner's image, rebuilt whole into the open file `h`. Returns 0, 1 = the window failed, 2 = the file failed
int build_image(const Regs &r, const Files &f, void *h, const Cfg &c, int o)
{
    uint8_t map[16] = {};
    if (o != 0 && fl_on(c, o - 1))
        for (int k = 0; k < 16; k++)
            if (!dev_rd(r, DEV_CTL, (o - 1) * 16 + k, map[k])) return 1;
    uint32_t lba = 0;
    uint8_t s[SECTOR];
    for (int seg = SEG_HEADER; seg <= SEG_FLASH; seg++) {
        if (!seg_on(c, o, seg)) continue;
        if (seg == SEG_FLASH) {
            for (int blk = 0; blk < 128; blk++) {
                if (!(map[blk >> 3] >> (blk & 7) & 1)) continue;
                for (unsigned sec = 0; sec < 128; sec++, lba++) {
                    flash_sector_rd(r, c, o, (uint32_t)blk << 16 | sec << 9, s);
                    if (!f.write(f.ctx, h, (uint64_t)lba * SECTOR, s, SECTOR)) return 2;
                }
            }
            break;
        }
        const unsigned n = seg_len(c, o, seg);
        for (unsigned sec = 0; sec < n; sec++, lba++) {
            memset(s, 0, SECTOR);
            if (seg == SEG_HEADER) {
                header(c, s);
            } else if (seg == SEG_SRAM) {
                r.mem_rd(r.ctx, c.sram_addr[o] + sec * SECTOR, s, SECTOR);
            } else if (seg == SEG_RTC) {
                for (int i = 0; i < 64; i++) if (!dev_rd(r, DEV_RTC, i, s[i])) return 1;
            } else if (seg == SEG_MATSU) {
                for (int i = 0; i < SECTOR; i++) if (!dev_rd(r, DEV_MATSU, sec * SECTOR + i, s[i])) return 1;
            } else if (seg == SEG_S1985) {
                for (int i = 0; i < 16; i++) if (!dev_rd(r, DEV_S1985, i, s[i])) return 1;
            } else {   // SEG_FLHDR
                memcpy(s, "MSXFLASH", 8);
                s[8] = 1;
                memcpy(s + 16, map, 16);
            }
            if (!f.write(f.ctx, h, (uint64_t)lba * SECTOR, s, SECTOR)) return 2;
        }
    }
    return 0;
}

bool commit(const Files &f, const char *path)
{
    char tmp[MAX_PATH_TMP];
    if (!tmp_name(path, tmp)) return false;
    f.remove(f.ctx, path);   // false when there is no such file: the rename tells
    return f.rename(f.ctx, tmp, path);
}

// The image of an owner: NAME, else NAME.tmp (commit removed NAME and the rename did not happen: the finished image is only there). The handle, or null;
// *there: a file is there, also when it does not open (Files::exists; without it a file that does not open counts as none).
void *open_image(const Files &f, const char *path, bool *there)
{
    char tmp[MAX_PATH_TMP];
    *there = false;
    void *h = f.open(f.ctx, path, false);
    if (h) { *there = true; return h; }
    if (f.exists && f.exists(f.ctx, path)) { *there = true; return nullptr; }
    if (!tmp_name(path, tmp)) return nullptr;
    h = f.open(f.ctx, tmp, false);
    if (h) { *there = true; return h; }
    if (f.exists && f.exists(f.ctx, tmp)) *there = true;
    return nullptr;
}

// the present owners from `from` on whose image is there: what a load that stopped there did not load
unsigned images_there(const Files &f, const Cfg &c, const char *const path[3], int from)
{
    unsigned m = 0;
    for (int o = from; o < 3; o++) {
        if (!c.present(o) || !path[o] || !path[o][0]) continue;
        bool there = false;
        void *h = open_image(f, path[o], &there);
        if (h) f.close(f.ctx, h);
        if (there) m |= 1u << o;
    }
    return m;
}

}  // namespace

unsigned dirty(const Regs &r) { return (r.rd(r.ctx, NV_STATUS) >> 4) & 7; }

int save(const Regs &r, const Files &f, const Cfg &c, const char *const path[3], unsigned which, char *msg, int msglen)
{
    unsigned todo = 0;
    for (int o = 0; o < 3; o++)
        if ((which >> o & 1) && c.present(o) && path[o] && path[o][0]) todo |= 1u << o;
    if (!todo) return 0;
    for (int o = 0; o < 3; o++) {
        char tmp[MAX_PATH_TMP];
        if ((todo >> o & 1) && !tmp_name(path[o], tmp)) { setmsg(msg, msglen, "save path too long: ", path[o]); return -1; }
    }
    // the window first: it holds the CPU, so no write starts after the wait below (a write between the wait and the hold would have its DIRTY bit cleared by
    // clear_dirty while it is still on its way to memory)
    if (!nv_open(r)) { nv_close(r); setmsg(msg, msglen, "save: the NV window does not open"); return -1; }
    if (!queue_empty(r)) { nv_close(r); setmsg(msg, msglen, "save: the machine's writes do not settle"); return -1; }
    unsigned done = 0;
    int fail = 0;                // 1 window, 2 file, 3 create
    const char *failpath = "";
    for (int o = 0; o < 3 && !fail; o++) {
        if (!(todo >> o & 1)) continue;
        char tmp[MAX_PATH_TMP];
        tmp_name(path[o], tmp);
        failpath = path[o];
        if (!clear_dirty(r, 1u << o)) { fail = 1; break; }
        if (!f.create(f.ctx, tmp)) { fail = 3; break; }
        void *h = f.open(f.ctx, tmp, true);
        if (!h) { fail = 3; break; }
        int e = build_image(r, f, h, c, o);
        if (e == 0 && !f.sync(f.ctx, h)) e = 2;
        f.close(f.ctx, h);
        if (e) { fail = e; f.remove(f.ctx, tmp); break; }
        done |= 1u << o;
    }
    const bool closed = nv_close(r);
    for (int o = 0; o < 3; o++) {
        if (!(done >> o & 1)) continue;
        if (!commit(f, path[o])) {
            setmsg(msg, msglen, "save: cannot replace ", path[o]);
            return -1;
        }
    }
    if (fail == 1) { setmsg(msg, msglen, "save: the NV window does not answer"); return -1; }
    if (fail == 3) { setmsg(msg, msglen, "save: cannot create ", failpath); return -1; }
    if (fail == 2) { setmsg(msg, msglen, "save: cannot write ", failpath); return -1; }
    if (!closed) { setmsg(msg, msglen, "save: the NV window does not close"); return -1; }
    return 0;
}

int load(const Regs &r, const Files &f, const Cfg &c, const char *const path[3], char *msg, int msglen, unsigned *unloaded)
{
    unsigned un = 0;
    if (unloaded) *unloaded = 0;
    if (!nv_open(r)) {
        nv_close(r);
        if (unloaded) *unloaded = images_there(f, c, path, 0);
        setmsg(msg, msglen, "load: the NV window does not open");
        return -1;
    }
    if (!queue_empty(r)) {                                         // what the machine wrote is not to land over the image
        nv_close(r);
        if (unloaded) *unloaded = images_there(f, c, path, 0);
        setmsg(msg, msglen, "load: the machine's writes do not settle");
        return -1;
    }
    bool ok = dev_wr(r, DEV_CTL, 0x21, 0) && set_tables(r, c);   // LOST cleared (only this load's writes count), then table and marks
    int at = 0;                                                   // the owner the load is at (the window failing there: it and the ones after it did not load)
    for (int o = 0; o < 3 && ok; o++) {
        at = o;
        if (!c.present(o) || !path[o] || !path[o][0]) continue;
        bool there = false;
        void *h = open_image(f, path[o], &there);
        if (!h) {
            if (there) un |= 1u << o;                             // there, and not read: not to be written over
            continue;
        }
        const uint64_t fsize = f.size(f.ctx, h);
        uint32_t lba = 0;
        bool stop = fsize == 0, flbad = false;
        uint8_t map[16] = {};
        uint8_t s[SECTOR];
        // a sector is there when the file holds all of it
        auto sector = [&](uint32_t l) { return (uint64_t)(l + 1) * SECTOR <= fsize && f.read(f.ctx, h, (uint64_t)l * SECTOR, s, SECTOR); };
        for (int seg = SEG_HEADER; seg <= SEG_FLASH && !stop && ok; seg++) {
            if (!seg_on(c, o, seg)) continue;
            if (seg == SEG_FLASH) {
                if (flbad) break;
                for (int blk = 0; blk < 128 && !stop; blk++) {
                    if (!(map[blk >> 3] >> (blk & 7) & 1)) continue;
                    for (unsigned sec = 0; sec < 128 && !stop; sec++, lba++) {
                        if (!sector(lba)) { stop = true; break; }
                        flash_sector_wr(r, c, o, (uint32_t)blk << 16 | sec << 9, s);
                    }
                }
                break;
            }
            const unsigned n = seg_len(c, o, seg);
            for (unsigned sec = 0; sec < n && !stop && ok; sec++, lba++) {
                if (!sector(lba)) { stop = true; break; }
                if (seg == SEG_HEADER) {
                    uint8_t hd[SECTOR];
                    header(c, hd);
                    if (memcmp(s, hd, 16) != 0) { stop = true; un |= 1u << o; break; }   // nvram.sv: hdr_bad on the first 16 bytes, the owner ends
                } else if (seg == SEG_SRAM) {
                    r.mem_wr(r.ctx, c.sram_addr[o] + sec * SECTOR, s, SECTOR);
                } else if (seg == SEG_RTC) {
                    for (int i = 0; i < 64 && ok; i++) ok = dev_wr(r, DEV_RTC, i, s[i]);
                } else if (seg == SEG_MATSU) {
                    for (int i = 0; i < SECTOR && ok; i++) ok = dev_wr(r, DEV_MATSU, sec * SECTOR + i, s[i]);
                } else if (seg == SEG_S1985) {
                    for (int i = 0; i < 16 && ok; i++) ok = dev_wr(r, DEV_S1985, i, s[i]);
                } else {   // SEG_FLHDR
                    static const uint8_t fh[16] = {'M', 'S', 'X', 'F', 'L', 'A', 'S', 'H', 1};
                    if (memcmp(s, fh, 16) != 0) { flbad = true; stop = true; un |= 1u << o; break; }
                    memcpy(map, s + 16, 16);
                    for (int k = 0; k < 16 && ok; k++) ok = dev_wr(r, DEV_CTL, (o - 1) * 16 + k, map[k]);
                }
            }
        }
        f.close(f.ctx, h);
    }
    if (!ok) un |= images_there(f, c, path, at);
    if (ok) ok = clear_dirty(r, 7);   // loaded: nothing is dirty
    // LOST (msx_devram.sv): a write of this load reached a device RAM while sram_init was up, which wiped it: the machine's image did not load whole
    uint8_t lost = 0;
    if (ok && !dev_rd(r, DEV_CTL, 0x21, lost)) ok = false;
    if (ok && (lost & 1)) {
        dev_wr(r, DEV_CTL, 0x21, 0);
        un |= images_there(f, c, path, 0) & 1u;
    }
    const bool closed = nv_close(r);
    if (unloaded) *unloaded = un;
    if (!ok) { setmsg(msg, msglen, "load: the NV window does not answer"); return -1; }
    if (lost & 1) { setmsg(msg, msglen, "load: a write into the machine's clock / backup RAM was lost (the RAMs were still being filled)"); return -1; }
    if (!closed) { setmsg(msg, msglen, "load: the NV window does not close"); return -1; }
    return 0;
}

// ---- names
namespace {
struct Out {
    char *p;
    int cap, n;
    void put(char ch) { if (n < cap - 1) p[n++] = ch; }
    void str(const char *s) { for (; *s; s++) put(*s); }
    void fin() { if (cap > 0) p[n] = 0; }
};
char safe(char ch)
{
    if ((unsigned char)ch < 0x20 || ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') return '_';
    return ch;
}
// `tail` always fits: the stem is cut short for it
void named(char *out, int cap, const char *stem, int stemlen, const char *tail)
{
    Out o = {out, cap, 0};
    if (cap <= 0) return;
    o.str("saves/");
    const int room = cap - 1 - o.n - (int)strlen(tail);
    for (int i = 0; i < stemlen && i < room; i++) o.put(safe(stem[i]));
    o.str(tail);
    o.fin();
}
}  // namespace

void name_machine(const char *machine_id, char *out, int cap) { named(out, cap, machine_id, (int)strlen(machine_id), ".nv"); }

void name_rom(const char *rom_path, char *out, int cap)
{
    const char *base = rom_path;
    for (const char *s = rom_path; *s; s++)
        if (*s == '/' || *s == '\\') base = s + 1;
    int len = (int)strlen(base);
    for (int i = len - 1; i > 0; i--)
        if (base[i] == '.') { len = i; break; }
    if (len == 0) { base = "rom"; len = 3; }
    named(out, cap, base, len, ".sav");
}

void name_fw(int cart_typ, int slot, bool both_same, char *out, int cap)
{
    if (cap <= 0) return;
    const char *n = cart_typ == 2 ? "FM-PAC" : cart_typ == 4 ? "GM2" : nullptr;   // cart_typ_t CART_TYP_FM_PAC, CART_TYP_GM2 (msx_package.sv:27)
    if (!n) { out[0] = 0; return; }
    named(out, cap, n, (int)strlen(n), slot == 1 && both_same ? "-B.sav" : ".sav");
}

}  // namespace msxnv
