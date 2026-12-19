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

    // the firmware pack (cartridge firmware; the first picture has no cartridge): the region by the machine's keyboard, ROMs that are not there are left out as createDev.py does; a pack
    // that cannot be written is not offered (WP11 says why when a cartridge needs it)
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

int load(App *a, uint32_t index, const msxload::Bus &bus, const msxload::Mem &mem, char *msg, int msglen)
{
    msxload::Sources src;
    char lab[80], t[MAX_PATH + 120];
    if (prepare(a, index, mem, &src, msg, msglen)) return 1;
    label(index, lab, sizeof lab);
    msxload::Request rq;
    memset(&rq, 0, sizeof rq);
    rq.bitstream = a->env.bitstream;
    rq.cart_typ[0] = rq.cart_typ[1] = msxload::CART_TYP_EMPTY;
    rq.mem_limit = SYS_LIMIT;

    const int err = msxload::load(&a->loader, bus, rq, src, &a->result);
    if (err != msxload::ERR_NONE) {
        // msxload leaves the load hold set on an error: take it off, the reset hold stays (nothing of this machine runs)
        bus.ctrl_set(bus.ctx, (uint8_t)(bus.ctrl_get(bus.ctx) & ~msxload::CTRL_LOAD_HOLD));
        Sb s(t, sizeof t);
        s.add(lab);
        s.add(": ");
        const char *we = msxpack::writer_error(&a->mw);
        if (err == msxload::ERR_IO && we) s.add(we);
        else s.add(msxload::error_text(err));
        put_msg(msg, msglen, t);
        set_status(a, t);
        return 1;
    }
    Sb s(t, sizeof t);
    s.add("Loaded ");
    s.add(lab);
    set_status(a, t);
    return 0;
}

}  // namespace msxapp
