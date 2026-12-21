// SPDX-License-Identifier: GPL-3.0-or-later
// What the app does with a machine: see msxapp.h.
#include "msxapp.h"
#include <string.h>

namespace msxapp {

namespace {

// ---- bounded text
struct Sb {
    char *p;
    uint32_t cap, n;
    Sb(char *buf, uint32_t c) : p(buf), cap(c), n(0) { if (cap) p[0] = 0; }
    void add(const char *s) { while (s && *s && n + 1 < cap) p[n++] = *s++; if (cap) p[n] = 0; }
    void ch(char c) { if (n + 1 < cap) { p[n++] = c; p[n] = 0; } }
    void num(uint32_t v)
    {
        char t[12];
        int k = 0;
        do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (k) ch(t[--k]);
    }
    bool full() const { return n + 1 >= cap; }
};

void put_msg(char *msg, int msglen, const char *s)
{
    if (!msg || msglen <= 0) return;
    Sb b(msg, (uint32_t)msglen);
    b.add(s);
}

// "<home>/<a>/<b>", false when it does not fit
bool join(char *out, const char *dir, const char *a, const char *b)
{
    Sb s(out, MAX_PATH);
    s.add(dir);
    if (a) { s.ch('/'); s.add(a); }
    if (b) { s.ch('/'); s.add(b); }
    return !s.full();
}

// the answer to an index of a machine of the other bitstream (9.4)
void other_core_text(const msxpack::MachineInfo &mi, char *out, uint32_t cap)
{
    Sb s(out, cap);
    if (mi.vendor && *mi.vendor) { s.add(mi.vendor); s.ch(' '); }
    s.add(mi.name);
    s.add(" runs in the core ");
    s.add(core_name(mi.bitstream));
    s.add(". Return to the host menu and start that core.");
}

// ---- the ROM lookup (4.4, by name; the SHA1 is for the message and for WP9b's index)
int token_of(App *a, const char *path)
{
    for (uint32_t i = 0; i < a->ntok; i++) {
        if (strcmp(a->tok[i], path) == 0) return (int)i;
    }
    if (a->ntok >= MAX_TOKENS) { a->tok_full = true; return -1; }
    Sb s(a->tok[a->ntok], MAX_PATH);
    s.add(path);
    return (int)a->ntok++;
}

bool io_find(void *ctx, const char *name, const char *, uint32_t *size, uint32_t *token)
{
    App *a = (App *)ctx;
    if (!name || !*name || strcmp(name, "?") == 0) return false;
    const char *dirs[2] = { a->env.home, a->env.other };
    for (int d = 0; d < 2; d++) {
        if (!dirs[d] || !*dirs[d]) continue;
        char path[MAX_PATH];
        if (!join(path, dirs[d], "roms", name)) continue;
        uint64_t sz;
        if (!a->env.stat(a->env.ctx, path, &sz)) continue;
        if (sz > 0xFFFFFFFFull) continue;
        const int t = token_of(a, path);
        if (t < 0) return false;
        *size = (uint32_t)sz;
        *token = (uint32_t)t;
        return true;
    }
    return false;
}

uint32_t io_read(void *ctx, uint32_t token, uint32_t offset, uint8_t *dst, uint32_t len)
{
    App *a = (App *)ctx;
    if (token >= a->ntok) return 0;
    return a->env.read(a->env.ctx, a->tok[token], offset, dst, len);
}

// ---- the packs as msxload reads them
bool open_pack(PackCtx *p)
{
    App *a = p->app;
    const msxpack::Io io = { a, io_find, io_read };
    if (p->kind == 0) {
        const int r = msxpack::writer_machine(&a->mw, p->arg, &io, a->miss, MAX_MISSING, &a->nmiss);
        return r == msxpack::PACK_OK;
    }
    const int r = msxpack::writer_firmware(&a->fw, (int)p->arg, &io, a->fmiss, msxpack::MAX_FW_ROMS, &a->nfmiss);
    return r == msxpack::PACK_OK;
}
bool pk_rewind(void *c) { return open_pack((PackCtx *)c); }
uint32_t pk_read(void *c, uint8_t *dst, uint32_t cap)
{
    PackCtx *p = (PackCtx *)c;
    return msxpack::writer_read(p->kind == 0 ? &p->app->mw : &p->app->fw, dst, cap);
}

uint32_t db_read(void *c, uint32_t off, uint8_t *dst, uint32_t len)
{
    App *a = (App *)c;
    char path[MAX_PATH];
    if (!join(path, a->env.home, "vampier.db", nullptr)) return 0;
    return a->env.read(a->env.ctx, path, off, dst, len);
}


// ---- the cartridges
// cart_typ_t of rtl/msx_package.sv (test_msxload compares CART_TYP_ROM and CART_TYP_EMPTY with it)
enum { T_SCC = 0, T_SCC2 = 1, T_FM_PAC = 2, T_GM2 = 4, T_FDC = 5, T_MEGASCC1 = 6, T_MEGASCC2 = 7, T_MEGA_ASCII_8 = 8, T_MEGA_ASCII_16 = 9 };
// device_t numbers of rtl/msx_package.sv that the saves need
enum { DEV_RTC = 10, DEV_MATSUSHITA = 24, DEV_S1985 = 26 };
enum { STEP_BYTES = 64 * 1024 };

struct TypName { uint8_t typ; const char *name; };
const TypName k_typ_names[] = {
    { T_SCC, "SCC" }, { T_SCC2, "SCC+" }, { T_FM_PAC, "FM-PAC" }, { T_GM2, "GameMaster2" }, { T_FDC, "FDC" },
    { T_MEGASCC1, "MegaSCC+ 1MB" }, { T_MEGASCC2, "MegaSCC+ 2MB" }, { T_MEGA_ASCII_8, "MegaRAM ASCII-8K 1MB" }, { T_MEGA_ASCII_16, "MegaRAM ASCII-16K 2MB" },
};
const char *typ_name(uint8_t typ)
{
    for (const TypName &t : k_typ_names) if (t.typ == typ) return t.name;
    return typ == msxload::CART_TYP_ROM ? "cartridge file" : "empty";
}
// the types each slot offers (4.2, decision 1 of 2026-12-18)
bool typ_allowed(int s, uint8_t typ)
{
    if (typ == msxload::CART_TYP_ROM || typ == msxload::CART_TYP_EMPTY) return true;
    if (s == 0) return typ == T_FDC || typ == T_SCC || typ == T_SCC2 || typ == T_FM_PAC || typ == T_MEGASCC1 || typ == T_GM2;
    return typ == T_SCC || typ == T_SCC2 || typ == T_FM_PAC || typ == T_MEGASCC2 || typ == T_MEGA_ASCII_8 || typ == T_MEGA_ASCII_16;
}
// the ROM file a firmware cartridge needs (D1); null: none
const char *typ_rom(uint8_t typ)
{
    return typ == T_FM_PAC ? "FM_PAC_EN.ROM" : typ == T_GM2 ? "GM2.ROM" : typ == T_FDC ? "VY0010.ROM" : nullptr;
}
bool eq_ci(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return false;
    }
    return *a == *b;
}
const char *base_name(const char *path)
{
    const char *b = path;
    for (const char *p = path; *p; p++) if (*p == '/') b = p + 1;
    return b;
}
// what the slot is made of at a load: a ROM type with no file is empty
uint8_t eff_typ(const Slot &sl) { return (sl.typ == msxload::CART_TYP_ROM && !sl.path[0]) ? (uint8_t)msxload::CART_TYP_EMPTY : sl.typ; }
const char *cfg_name(uint8_t id)
{
    uint32_t n = 0;
    const msxload::RomCfg *c = msxload::rom_cfgs(&n);
    for (uint32_t i = 0; i < n; i++) if (c[i].id == id) return c[i].name;
    return nullptr;
}
bool cfg_valid(uint8_t id) { return id == msxload::CFG_AUTO || cfg_name(id) != nullptr; }
const char *how_name(uint8_t how)
{
    return how == msxload::HOW_DB ? "database" : how == msxload::HOW_HEADER ? "header" : how == msxload::HOW_GUESS ? "guessed" : how == msxload::HOW_CHOSEN ? "chosen" : "";
}

void make_fp(const App *a, uint32_t index, App::Fingerprint *f)
{
    memset(f, 0, sizeof *f);
    f->valid = true;
    f->index = index;
    for (int c = 0; c < 2; c++) {
        f->typ[c] = eff_typ(a->slot[c]);
        if (f->typ[c] == msxload::CART_TYP_ROM) {
            f->cfg[c] = a->slot[c].cfg;
            memcpy(f->path[c], a->slot[c].path, MAX_PATH);
        } else {
            f->cfg[c] = msxload::CFG_AUTO;
        }
    }
}

uint32_t rom_read(void *c, uint32_t off, uint8_t *dst, uint32_t len)
{
    App::SlotCtx *sc = (App::SlotCtx *)c;
    App *a = sc->app;
    return a->env.read(a->env.ctx, a->slot[sc->slot].path, off, dst, len);
}

// the Bus msxload gets: the caller's, with the app's after_reset (the saves) in it
void w_ld(void *c, uint32_t off, uint8_t v) { App *a = (App *)c; a->ubus.ld(a->ubus.ctx, off, v); }
uint8_t w_ctrl_get(void *c) { App *a = (App *)c; return a->ubus.ctrl_get(a->ubus.ctx); }
void w_ctrl_set(void *c, uint8_t v) { App *a = (App *)c; a->ubus.ctrl_set(a->ubus.ctx, v); }
uint8_t w_status(void *c) { App *a = (App *)c; return a->ubus.status(a->ubus.ctx); }
void w_inval(void *c) { App *a = (App *)c; a->ubus.inval(a->ubus.ctx); }
uint32_t w_now(void *c) { App *a = (App *)c; return a->ubus.now_ms(a->ubus.ctx); }
void w_delay(void *c, uint32_t ms) { App *a = (App *)c; a->ubus.delay_ms(a->ubus.ctx, ms); }

// the paths of the saves of the load that is starting (D5; slot B gets "-B" before ".sav" when both slots hold the same ROM)
void make_nv_paths(App *a, uint32_t index)
{
    msxpack::MachineInfo mi;
    for (int o = 0; o < 3; o++) a->nvpath[o][0] = 0;
    if (msxpack::machine_info(index, &mi)) msxnv::name_machine(mi.id, a->nvpath[0], MAX_PATH);
    const bool both_same = eff_typ(a->slot[0]) == eff_typ(a->slot[1]);
    for (int c = 0; c < 2; c++) {
        const uint8_t t = eff_typ(a->slot[c]);
        char *out = a->nvpath[1 + c];
        if (t == msxload::CART_TYP_ROM) {
            msxnv::name_rom(a->slot[c].path, out, MAX_PATH);
            const uint32_t n = (uint32_t)strlen(out);
            if (c == 1 && both_same && strcmp(a->slot[0].path, a->slot[1].path) == 0 && n >= 4 && strcmp(out + n - 4, ".sav") == 0 && n + 2 < MAX_PATH) {
                memcpy(out + n - 4, "-B.sav", 7);
            }
        } else if (t == T_FM_PAC || t == T_GM2) {
            msxnv::name_fw(t, c, both_same, out, MAX_PATH);
        }
    }
}

void make_nv_cfg(App *a)
{
    const msxload::Tables &t = a->result.t;
    msxnv::Cfg &c = a->nv;
    memset(&c, 0, sizeof c);
    for (int k = 0; k < 3; k++) {
        c.rtc |= t.dev[DEV_RTC][k].enable;
        c.matsu |= t.dev[DEV_MATSUSHITA][k].enable;
        c.s1985 |= t.dev[DEV_S1985][k].enable;
    }
    const int tbl[3] = { 3, 1, 2 };     // owner 0 = lookup_SRAM[3], 1 = [1], 2 = [2]
    for (int o = 0; o < 3; o++) {
        c.sram_addr[o] = t.sram[tbl[o]].addr;
        c.sram_bytes[o] = (uint32_t)t.sram[tbl[o]].size * 1024u;
    }
    for (int k = 0; k < 4; k++) {
        c.fa[k].en = a->result.flash[k].en;
        c.fa[k].addr = a->result.flash[k].addr;
        c.fa[k].lo = a->result.flash[k].lo;
        c.fa[k].size = a->result.flash[k].size;
    }
}

// msxload's hook: after STATUS b3 fell, before INVAL, the reset hold still set. A save file that is there and did not load is kept from being written over (nv_keep, media review G2):
// the machine's RAM then holds the loader's fill, and the game's first write into it would otherwise replace the person's save at the next autosave.
void after_reset(void *c)
{
    App *a = (App *)c;
    a->nvmsg[0] = 0;
    a->nv_keep = 0;
    if (a->env.nv && a->env.fs) {
        make_nv_cfg(a);
        const char *paths[3] = { a->nvpath[0], a->nvpath[1], a->nvpath[2] };
        char why[120];
        why[0] = 0;
        unsigned un = 0;
        const int rc = msxnv::load(*a->env.nv, *a->env.fs, a->nv, paths, why, (int)sizeof why, &un);
        a->nv_keep = un & 7u;
        Sb b(a->nvmsg, sizeof a->nvmsg);
        bool any = false;
        for (int o = 0; o < 3; o++) {
            if (!((a->nv_keep >> o) & 1)) continue;
            if (any) b.add(", ");
            b.add(base_name(a->nvpath[o]));
            any = true;
        }
        if (any) b.add(" not loaded, not overwritten (Save battery RAM now replaces it)");
        if (rc != 0) {
            if (any) b.add(": ");
            b.add(why[0] ? why : "the saves did not load");
        }
    }
    if (a->ubus.after_reset) a->ubus.after_reset(a->ubus.ctx);
}

// the text of a failed load (msxload's error, with what the app knows of the cartridges)
void load_error_text(App *a, const char *lab, int err, char *out, uint32_t cap)
{
    Sb s(out, cap);
    s.add(lab);
    s.add(": ");
    const char *we = msxpack::writer_error(&a->mw);
    if (err == msxload::ERR_NO_CRC_FOUND || err == msxload::ERR_NO_CRC_DB) {
        const int c = a->loader.r.cart_id ? 1 : 0;            // the cartridge the walk was at when the search failed (msxload.cc search_crc)
        s.add(base_name(a->slot[c].path));
        s.add(": the mapper is not known. Cartridge ");
        s.num((uint32_t)c + 1);
        s.add(" -> Choose mapper");
    } else if (err == msxload::ERR_ROM_TOO_BIG) {
        s.add("the cartridge file is too big");
    } else if (err == msxload::ERR_DEVICE_MISSING && (eff_typ(a->slot[0]) == T_FM_PAC || eff_typ(a->slot[1]) == T_FM_PAC)) {
        s.add("FM-PAC cannot run beside this machine's MSX-MUSIC");
    } else if (err == msxload::ERR_IO && we) {
        s.add(we);
    } else {
        s.add(msxload::error_text(err));
    }
}

void set_status(App *a, const char *s)
{
    Sb b(a->status, STATUS_BYTES);
    b.add(s);
}

}  // namespace

void init(App *a, const Env &env)
{
    memset(a, 0, sizeof *a);
    a->env = env;
    msxload::init(&a->loader);
    a->rows_for = 0xFFFFFFFFu;
    for (int c = 0; c < 2; c++) {
        a->slot[c].typ = msxload::CART_TYP_EMPTY;
        a->slot[c].cfg = msxload::CFG_AUTO;
        a->slot[c].how = msxload::HOW_NONE;
        a->sctx[c] = App::SlotCtx{ a, c };
    }
}

const char *core_name(int bitstream) { return bitstream == msxload::BS_MSX2 ? "MSX2" : "MSX"; }

void label(uint32_t index, char *out, int cap)
{
    msxpack::MachineInfo mi;
    if (cap <= 0) return;
    out[0] = 0;
    if (!msxpack::machine_info(index, &mi)) return;
    Sb s(out, (uint32_t)cap);
    if (mi.vendor && *mi.vendor) { s.add(mi.vendor); s.ch(' '); }
    s.add(mi.name);
}

uint32_t default_index(const App *a)
{
    for (uint32_t i = 0; i < msxpack::machine_count(); i++) {
        msxpack::MachineInfo mi;
        if (msxpack::machine_info(i, &mi) && mi.builtin && mi.bitstream == a->env.bitstream) return i;
    }
    return 0;
}

uint32_t selected(App *a)
{
    char path[MAX_PATH], id[msxpack::MAX_ID + 2];
    if (a->env.home && *a->env.home && join(path, a->env.home, "machine.sel", nullptr)) {
        const uint32_t n = a->env.read(a->env.ctx, path, 0, (uint8_t *)id, msxpack::MAX_ID);
        if (n) {
            id[n] = 0;
            for (uint32_t k = 0; k < n; k++) {
                if (id[k] == '\n' || id[k] == '\r') { id[k] = 0; break; }
            }
            for (uint32_t i = 0; i < msxpack::machine_count(); i++) {
                msxpack::MachineInfo mi;
                if (msxpack::machine_info(i, &mi) && strcmp(mi.id, id) == 0 && mi.bitstream == a->env.bitstream) return i;
            }
        }
    }
    return default_index(a);
}

bool select(App *a, uint32_t index, char *msg, int msglen)
{
    msxpack::MachineInfo mi;
    if (!msxpack::machine_info(index, &mi)) {
        put_msg(msg, msglen, "No such machine");
        return false;
    }
    if (mi.bitstream != a->env.bitstream) {
        char t[160];
        other_core_text(mi, t, sizeof t);
        put_msg(msg, msglen, t);
        return false;
    }
    char path[MAX_PATH], line[msxpack::MAX_ID + 2];
    if (!a->env.home || !*a->env.home || !join(path, a->env.home, "machine.sel", nullptr)) {
        put_msg(msg, msglen, "Not started from a .cor: no folder to keep the choice in");
        return false;
    }
    Sb s(line, sizeof line);
    s.add(mi.id);
    s.ch('\n');
    if (!a->env.save(a->env.ctx, path, (const uint8_t *)line, s.n)) {
        put_msg(msg, msglen, "The medium refused machine.sel");
        return false;
    }
    a->rows_for = 0xFFFFFFFFu;
    return true;
}

const char *list_rows(App *a, uint32_t current)
{
    if (a->rows_for == current) return a->rows;
    Sb s(a->rows, ROWS_BYTES);
    for (uint32_t i = 0; i < msxpack::machine_count(); i++) {
        msxpack::MachineInfo mi;
        if (!msxpack::machine_info(i, &mi)) continue;
        const bool other = mi.bitstream != a->env.bitstream;
        char lab[64];
        label(i, lab, sizeof lab);
        s.num(i);
        s.ch('\t');
        s.add(lab);
        s.ch('\t');
        s.add(mi.generation == 1 ? "MSX1" : mi.generation == 2 ? "MSX2" : "MSX2+");
        if (mi.builtin) s.add(", C-BIOS");
        if (other) { s.add(", core "); s.add(core_name(mi.bitstream)); }
        s.ch('\t');
        s.add(other ? "disabled" : i == current ? "cyan" : "");
        if (other) {
            s.ch('\t');
            s.add("Runs in the core ");
            s.add(core_name(mi.bitstream));
            s.add(". Return to the host menu and start that core.");
        } else if (mi.builtin) {
            s.ch('\t');
            s.add("C-BIOS: needs no ROM file of yours.");
        }
        s.ch('\n');
        if (s.full()) break;
    }
    a->rows_for = current;
    return a->rows;
}

int prepare(App *a, uint32_t index, const msxload::Mem &mem, msxload::Sources *srcp, char *msg, int msglen)
{
    msxpack::MachineInfo mi;
    char lab[80], t[MAX_PATH + 120];
    if (!msxpack::machine_info(index, &mi)) {
        put_msg(msg, msglen, "No such machine");
        set_status(a, "No such machine");
        return 1;
    }
    label(index, lab, sizeof lab);
    if (mi.bitstream != a->env.bitstream) {
        other_core_text(mi, t, sizeof t);
        put_msg(msg, msglen, t);
        set_status(a, t);
        return 1;
    }
    if (!a->env.home || !*a->env.home) {
        put_msg(msg, msglen, "Not started from a .cor: no ROM folder");
        set_status(a, "Not started from a .cor: no ROM folder");
        return 1;
    }
    a->ntok = 0;
    a->tok_full = false;

    // the machine pack: a missing ROM is named by its file name and SHA1 (4.4), the machine is not loaded
    a->mctx = PackCtx{ a, 0, index };
    const msxpack::Io io = { a, io_find, io_read };
    const int pr = msxpack::writer_machine(&a->mw, index, &io, a->miss, MAX_MISSING, &a->nmiss);
    if (pr != msxpack::PACK_OK) {
        Sb s(t, sizeof t);
        if (pr == msxpack::PACK_MISSING && a->nmiss) {
            s.add(lab);
            s.add(": missing ");
            s.add(a->miss[0].name);
            s.add(" (SHA1 ");
            s.add(a->miss[0].sha1);
            s.add(")");
            if (a->nmiss > 1) { s.add(" and "); s.num(a->nmiss - 1); s.add(" more"); }
        } else if (a->tok_full) {
            s.add(lab);
            s.add(": more ROM files than the app can hold");
        } else {
            s.add(lab);
            s.add(": ");
            const char *e = msxpack::writer_error(&a->mw);
            s.add(e ? e : "the machine pack cannot be written");
        }
        put_msg(msg, msglen, t);
        set_status(a, t);
        return 1;
    }

    // the firmware pack (the firmware cartridges and the ROM mapper configurations): the region by the machine's keyboard, ROMs that are not there are left out as createDev.py does
    // (load_begin refuses a slot type whose ROM is missing, D1); a pack that cannot be written is not offered, and load_begin refuses a firmware slot type then, saying so
    a->fctx = PackCtx{ a, 1, mi.keyboard == 2 ? (uint32_t)msxpack::REGION_JP : (uint32_t)msxpack::REGION_EN };
    const bool fw_ok = open_pack(&a->fctx);

    msxload::Sources &src = *srcp;
    memset(&src, 0, sizeof src);
    src.machine = msxload::Pack{ &a->mctx, (uint32_t)msxpack::writer_size(&a->mw), pk_rewind, pk_read };
    if (fw_ok) src.firmware = msxload::Pack{ &a->fctx, (uint32_t)msxpack::writer_size(&a->fw), pk_rewind, pk_read };
    {
        uint64_t dbsz = 0;
        char path[MAX_PATH];
        if (join(path, a->env.home, "vampier.db", nullptr) && a->env.stat(a->env.ctx, path, &dbsz) && dbsz <= 0xFFFFFFFFull) {
            src.db = msxload::File{ a, (uint32_t)dbsz, db_read };
        }
    }
    src.mem = mem;
    return 0;
}

// ---- the cartridge slots
bool set_slot_type(App *a, int s, uint8_t typ)
{
    if (s < 0 || s > 1 || !typ_allowed(s, typ)) return false;
    if (a->slot[s].typ == typ) return true;         // the base applies "Slot 1" / "Slot 2" at every Reset: the type it has already leaves the mapper chosen and the row as they are (media review B1)
    a->slot[s].typ = typ;
    a->slot[s].how = msxload::HOW_NONE;             // cfg belongs to the file in path, which is kept: set_cart resets it with another file
    return true;
}

bool set_cart(App *a, int s, const char *path, char *msg, int msglen)
{
    if (s < 0 || s > 1) { put_msg(msg, msglen, "No such cartridge slot"); return false; }
    Slot &sl = a->slot[s];
    if (!path || !*path) {
        sl.typ = msxload::CART_TYP_EMPTY;
        sl.path[0] = 0;
        sl.cfg = msxload::CFG_AUTO;
        sl.how = msxload::HOW_NONE;
        return true;
    }
    char t[MAX_PATH + 80];
    Sb b(t, sizeof t);
    uint64_t sz = 0;
    if (strlen(path) >= MAX_PATH) {
        put_msg(msg, msglen, "The path of the cartridge file is too long");
        return false;
    }
    if (!a->env.stat(a->env.ctx, path, &sz)) {
        b.add(base_name(path));
        b.add(": no such file");
        put_msg(msg, msglen, t);
        return false;
    }
    if (sz == 0) {
        b.add(base_name(path));
        b.add(": the file is empty");
        put_msg(msg, msglen, t);
        return false;
    }
    if (sz > (uint64_t)MAX_ROM_BYTES) {
        b.add(base_name(path));
        b.add(": more than 8 MiB, no cartridge is that big");
        put_msg(msg, msglen, t);
        return false;
    }
    sl.typ = msxload::CART_TYP_ROM;
    Sb p(sl.path, MAX_PATH);
    p.add(path);
    sl.cfg = msxload::CFG_AUTO;
    sl.how = msxload::HOW_NONE;
    return true;
}

bool set_mapper(App *a, int s, uint8_t cfg)
{
    if (s < 0 || s > 1 || a->slot[s].typ != msxload::CART_TYP_ROM || !a->slot[s].path[0] || !cfg_valid(cfg)) return false;
    a->slot[s].cfg = cfg;
    a->slot[s].how = msxload::HOW_NONE;
    return true;
}

int slot_label(const App *a, int s, char *buf, int n)
{
    if (n <= 0) return 0;
    Sb b(buf, (uint32_t)n);
    if (s < 0 || s > 1) return 0;
    const Slot &sl = a->slot[s];
    const uint8_t t = eff_typ(sl);
    if (t == msxload::CART_TYP_ROM) {
        b.add(base_name(sl.path));
        const uint8_t id = sl.how != msxload::HOW_NONE ? a->result.cart_cfg[s] : sl.cfg;
        const char *mn = id == msxload::CFG_AUTO ? nullptr : cfg_name(id);
        if (mn || sl.how != msxload::HOW_NONE) {
            b.add(" (");
            if (mn) b.add(mn);
            if (mn && sl.how != msxload::HOW_NONE) b.add(", ");
            b.add(how_name(sl.how));
            b.ch(')');
        }
    } else {
        b.add(typ_name(t));
    }
    return (int)b.n;
}

int slot_spec(const App *a, int s, char *buf, int n)
{
    if (n <= 0) return 0;
    Sb b(buf, (uint32_t)n);
    if (s < 0 || s > 1) return 0;
    const Slot &sl = a->slot[s];
    if (eff_typ(sl) != msxload::CART_TYP_ROM) return 0;
    const char *mn = sl.cfg == msxload::CFG_AUTO ? nullptr : cfg_name(sl.cfg);
    if ((mn ? strlen(mn) + 1 : 0) + strlen(sl.path) + 1 > (size_t)n) { buf[0] = 0; return -1; }    // a cut path would be stored and fail at the next start
    if (mn) { b.add(mn); b.ch(' '); }
    b.add(sl.path);
    return (int)b.n;
}

int slot_parse(App *a, int s, const char *spec, char *msg, int msglen)
{
    if (s < 0 || s > 1) { put_msg(msg, msglen, "No such cartridge slot"); return -1; }
    if (!spec || !*spec) return set_cart(a, s, "", msg, msglen) ? 0 : -1;
    uint8_t cfg = msxload::CFG_AUTO;
    const char *path = spec;
    const char *sp = strchr(spec, ' ');
    if (sp && sp != spec) {
        char word[40];
        const uint32_t wl = (uint32_t)(sp - spec);
        if (wl < sizeof word) {
            memcpy(word, spec, wl);
            word[wl] = 0;
            uint32_t n = 0;
            const msxload::RomCfg *c = msxload::rom_cfgs(&n);
            for (uint32_t i = 0; i < n; i++) {
                if (strcmp(c[i].name, word) == 0) { cfg = c[i].id; path = sp + 1; break; }
            }
        }
    }
    if (!set_cart(a, s, path, msg, msglen)) return -1;
    if (cfg != msxload::CFG_AUTO) set_mapper(a, s, cfg);
    return 0;
}

const char *mapper_rows(App *a, int s)
{
    Sb b(a->maprows, MAPPER_ROWS_BYTES);
    if (s < 0 || s > 1 || a->slot[s].typ != msxload::CART_TYP_ROM || !a->slot[s].path[0]) return a->maprows;
    b.num(msxload::CFG_AUTO);
    b.add("\tAuto\n");
    uint32_t n = 0;
    const msxload::RomCfg *c = msxload::rom_cfgs(&n);
    for (uint32_t i = 0; i < n; i++) {
        b.num(c[i].id);
        b.ch('\t');
        b.add(c[i].name);
        b.ch('\n');
    }
    return a->maprows;
}

// ---- D3
bool needs_load(App *a, uint32_t index)
{
    if (a->force || !a->fp.valid) return true;
    App::Fingerprint f;
    make_fp(a, index, &f);
    return f.index != a->fp.index || memcmp(f.typ, a->fp.typ, 2) != 0 || memcmp(f.cfg, a->fp.cfg, 2) != 0 ||
           strcmp(f.path[0], a->fp.path[0]) != 0 || strcmp(f.path[1], a->fp.path[1]) != 0;
}

void force_reload(App *a) { a->force = true; }

// ---- the saves
int nv_save(App *a, unsigned which, char *msg, int msglen, bool user, unsigned *written)
{
    if (msg && msglen > 0) msg[0] = 0;
    if (written) *written = 0;
    if (!a->nv_valid || !a->env.nv || !a->env.fs) return 0;
    const char *paths[3] = { a->nvpath[0], a->nvpath[1], a->nvpath[2] };
    which = (which | a->nv_failed) & 7u;
    if (!user) which &= ~a->nv_keep;
    int rc = 0;
    for (int o = 0; o < 3; o++) {
        if (!((which >> o) & 1)) continue;
        if (!a->nv.present(o) || !paths[o][0]) continue;        // nothing of this owner to write (msxnv leaves it out too)
        char m[160];
        m[0] = 0;
        // one owner at a time: msxnv clears an owner's DIRTY bit before it reads the data, so a failure has to be remembered here
        if (msxnv::save(*a->env.nv, *a->env.fs, a->nv, paths, 1u << o, m, (int)sizeof m) != 0) {
            a->nv_failed |= 1u << o;
            if (rc == 0) put_msg(msg, msglen, m[0] ? m : "the save did not write");
            rc = -1;
        } else {
            a->nv_failed &= ~(1u << o);
            a->nv_keep &= ~(1u << o);
            if (written) *written |= 1u << o;
        }
    }
    return rc;
}

bool nv_pending(App *a)
{
    return a->nv_valid && ((((a->env.nv ? msxnv::dirty(*a->env.nv) : 0u) | a->nv_failed) & ~a->nv_keep & 7u) != 0);
}

// ---- the drives
int drives(const App *a) { return a->fp.valid ? (a->result.t.config >> 10) & 3 : -1; }

bool drive_missing(const App *a, int unit, char *out, int cap)
{
    if (cap > 0) out[0] = 0;
    const int d = drives(a);
    if (d < 0 || unit < 0 || unit > 1 || ((d >> unit) & 1)) return false;
    if (cap <= 0) return true;
    Sb b(out, (uint32_t)cap);
    if (d == 0) {
        b.add("The machine has no disk drive: ");
        b.add((a->result.cart_slots & 1) ? "set Slot 1 to FDC, or choose a machine with one" : "choose a machine with one");
    } else {
        b.add("The machine has only drive A");
    }
    return true;
}

void status_note(App *a, const char *text)
{
    const uint32_t n = (uint32_t)strlen(a->status);
    if (n + 1 >= STATUS_BYTES) return;
    Sb b(a->status + n, STATUS_BYTES - n);  // the tail only: Sb starts its buffer empty
    b.add("; ");
    b.add(text);
    a->warn = true;
}

// ---- the load in steps
int load_begin(App *a, uint32_t index, const msxload::Bus &bus, const msxload::Mem &mem, char *msg, int msglen)
{
    char lab[80], t[MAX_PATH + 160];
    a->loading = false;
    a->fp.valid = false;                    // a load that does not end well leaves nothing to trust
    a->force = true;
    a->warn = false;
    a->nvlost[0] = 0;
    // what leaves is saved first: the reload wipes the RAMs (the paths and the config are those of the last good load). Every door to a load writes them first and stops once when that
    // fails (msx.cc nv_flush); what still fails here is lost with the reload, and load_end says so in the status
    if (nv_pending(a)) {
        char sm[140];
        if (nv_save(a, a->env.nv ? msxnv::dirty(*a->env.nv) : 0u, sm, sizeof sm) != 0) {
            Sb b(a->nvlost, sizeof a->nvlost);
            b.add("Battery RAM not saved: ");
            b.add(sm);
        }
    }
    a->nv_valid = false;
    a->nv_failed = 0;
    a->nv_keep = 0;
    if (prepare(a, index, mem, &a->lsrc, msg, msglen)) return 1;
    label(index, lab, sizeof lab);
    memset(&a->lrq, 0, sizeof a->lrq);
    a->lrq.bitstream = a->env.bitstream;
    a->lrq.mem_limit = SYS_LIMIT;
    a->lrq.guess = true;
    a->lrq.cart_cfg[0] = a->lrq.cart_cfg[1] = msxload::CFG_AUTO;
    for (int c = 0; c < 2; c++) {
        Slot &sl = a->slot[c];
        const uint8_t typ = eff_typ(sl);
        sl.how = msxload::HOW_NONE;
        a->lrq.cart_typ[c] = typ;
        if (typ == msxload::CART_TYP_ROM) {
            uint64_t sz = 0;
            if (!a->env.stat(a->env.ctx, sl.path, &sz) || sz == 0 || sz > (uint64_t)MAX_ROM_BYTES) {
                Sb b(t, sizeof t);
                b.add(lab);
                b.add(": cartridge file ");
                b.add(base_name(sl.path));
                b.add(sz > (uint64_t)MAX_ROM_BYTES ? " is more than 8 MiB" : " is not there");
                put_msg(msg, msglen, t);
                set_status(a, t);
                return 1;
            }
            a->lsrc.rom[c] = msxload::File{ &a->sctx[c], (uint32_t)sz, rom_read };
            a->lrq.cart_cfg[c] = sl.cfg;
        } else if (typ != msxload::CART_TYP_EMPTY) {
            // D1: a firmware cartridge whose ROM is not there is refused, naming the file and its SHA1
            const char *need = typ_rom(typ);
            Sb b(t, sizeof t);
            if (a->lsrc.firmware.size == 0) {
                b.add(lab);
                b.add(": ");
                b.add(typ_name(typ));
                b.add(" needs the cartridge firmware pack, which cannot be written");
                put_msg(msg, msglen, t);
                set_status(a, t);
                return 1;
            }
            for (uint32_t i = 0; need && i < a->nfmiss && i < msxpack::MAX_FW_ROMS; i++) {
                if (!a->fmiss[i].name || !eq_ci(a->fmiss[i].name, need)) continue;
                b.add(typ_name(typ));
                b.add(" needs ");
                b.add(need);
                b.add(" (SHA1 ");
                b.add(a->fmiss[i].sha1);
                b.add(") in roms/");
                put_msg(msg, msglen, t);
                set_status(a, t);
                return 1;
            }
        }
    }
    a->ubus = bus;
    a->wbus = msxload::Bus{ a, w_ld, w_ctrl_get, w_ctrl_set, w_status, bus.inval ? w_inval : nullptr, w_now, w_delay, after_reset };
    make_fp(a, index, &a->pending);
    make_nv_paths(a, index);
    a->load_index = index;
    const int err = msxload::load_begin(&a->loader, a->wbus, a->lrq, a->lsrc, &a->result);
    if (err != msxload::ERR_NONE) {
        bus.ctrl_set(bus.ctx, (uint8_t)(bus.ctrl_get(bus.ctx) & ~msxload::CTRL_LOAD_HOLD));
        load_error_text(a, lab, err, t, sizeof t);
        put_msg(msg, msglen, t);
        set_status(a, t);
        return 1;
    }
    a->loading = true;
    return 0;
}

int load_step(App *a, uint8_t *pct, char *msg, int msglen)
{
    char lab[80], t[MAX_PATH + 160];
    if (!a->loading) { put_msg(msg, msglen, "No load is running"); return 1; }
    const int err = msxload::load_step(&a->loader, STEP_BYTES, pct);
    if (err == msxload::LOAD_MORE) return msxload::LOAD_MORE;
    if (err == msxload::ERR_NONE) return 0;
    a->loading = false;
    a->ubus.ctrl_set(a->ubus.ctx, (uint8_t)(a->ubus.ctrl_get(a->ubus.ctx) & ~msxload::CTRL_LOAD_HOLD));
    label(a->load_index, lab, sizeof lab);
    load_error_text(a, lab, err, t, sizeof t);
    put_msg(msg, msglen, t);
    set_status(a, t);
    return 1;
}

int load_end(App *a, char *msg, int msglen)
{
    char lab[80], t[MAX_PATH + 240];
    if (!a->loading) { put_msg(msg, msglen, "No load is running"); return 1; }
    a->loading = false;
    label(a->load_index, lab, sizeof lab);
    a->nvmsg[0] = 0;
    const int err = msxload::load_end(&a->loader, a->wbus, &a->result);
    if (err != msxload::ERR_NONE) {
        a->ubus.ctrl_set(a->ubus.ctx, (uint8_t)(a->ubus.ctrl_get(a->ubus.ctx) & ~msxload::CTRL_LOAD_HOLD));
        load_error_text(a, lab, err, t, sizeof t);
        put_msg(msg, msglen, t);
        set_status(a, t);
        return 1;
    }
    for (int c = 0; c < 2; c++) {
        a->slot[c].how = eff_typ(a->slot[c]) == msxload::CART_TYP_ROM ? a->result.cart_how[c] : (uint8_t)msxload::HOW_NONE;
    }
    a->fp = a->pending;
    a->force = false;
    a->nv_valid = a->env.nv && a->env.fs;
    Sb s(t, sizeof t);
    s.add("Loaded ");
    s.add(lab);
    for (int c = 0; c < 2; c++) {
        const uint8_t typ = eff_typ(a->slot[c]);
        if (typ == msxload::CART_TYP_EMPTY) continue;
        char sl[MAX_PATH + 60];
        slot_label(a, c, sl, sizeof sl);
        s.add("; cartridge ");
        s.num((uint32_t)c + 1);
        s.add(": ");
        s.add(sl);
        const bool fdc_gone = c == 0 && a->result.fdc_cart_dropped && typ == T_FDC;
        if (fdc_gone || !((a->result.cart_slots >> c) & 1)) {
            s.add(" (not used: ");
            s.add(fdc_gone ? "the machine has its own drive" : "this machine has no such slot");
            s.ch(')');
            a->warn = true;
        }
    }
    if (a->nvmsg[0]) { s.add("; saves: "); s.add(a->nvmsg); a->warn = true; }
    if (a->nvlost[0]) { s.add("; "); s.add(a->nvlost); a->warn = true; }
    set_status(a, t);
    return 0;
}

int load(App *a, uint32_t index, const msxload::Bus &bus, const msxload::Mem &mem, char *msg, int msglen)
{
    if (load_begin(a, index, bus, mem, msg, msglen)) return 1;
    uint8_t pct = 0;
    int r;
    while ((r = load_step(a, &pct, msg, msglen)) == msxload::LOAD_MORE) {}
    if (r) return 1;
    return load_end(a, msg, msglen);
}

}  // namespace msxapp
