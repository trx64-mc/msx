// SPDX-License-Identifier: GPL-3.0-or-later
// The save images of the MSX core, app side (docs/specs/msx-architecture.md 4.5, 9.2 WP-R2; docs/handover/media-plan.md 3.1, 3.2 M2). The gateware half is
// rtl/own/msx_devram.sv: the NV block of the register window (offset 0x140, off = offset - 0x140) opens a window into the RAMs of the machine while the
// machine runs on a stopped gate; this file drives it and moves the bytes between the machine and image files. Plain C++: no heap, no library of the SDK;
// the caller supplies the registers, the files and the clock (Regs, Files).
//
// The register block (msx_devram.sv:17-30):
//   0x00 CTRL b0 OPEN        0x01 STATUS b0 READY, b1 BUSY, b2 LOST, b3 INIT, b4..b6 DIRTY of owner 0..2, b7 CLOSED
//   0x02 SEL (device)        0x04/0x05 ADDR lo / hi[2:0]      0x06 DIN      0x07 DOUT      0x08 GO b0 = write
//   devices: SEL 0 RTC (64 bytes), 1 Matsushita (2 KiB), 2 S1985 (16 bytes), 3 the control page (FLASH table 0x40 + 16 n, FLMAP 0x00-0x0F, DIRTY 0x20, LOST 0x21)
//
// Owners: 0 = the machine (lookup_SRAM[3], RTC, Matsushita, S1985), 1 = cartridge slot A, 2 = slot B (SRAM and/or flash). One file per owner.
// The images are those of nvram.sv: a 512-byte header sector (owner 0 only: "MSXNVRAM", version 1, SRAM KiB u16 LE, RTC, Matsushita, S1985 flags), the SRAM, the
// RTC (1 sector), the Matsushita RAM (4), the S1985 (1); for a flash cartridge a header sector ("MSXFLASH", version 1, 16 mark bytes at 16) and the marked
// 64 KiB blocks. The bytes are the bytes of sim/nv/nv_app.cc; the test compares them.
#pragma once
#include <stdint.h>

namespace msxnv {

// The NV block of the register window. A window that does not answer within a limit (of now_ms) is an error with a text, never a wait without end.
struct Regs {
    void *ctx;
    void (*wr)(void *, unsigned off, uint8_t v);
    uint8_t (*rd)(void *, unsigned off);
    uint8_t (*status0)(void *);                                    // page-0 STATUS: b7 = no machine write in flight (the queue is empty)
    void (*mem_rd)(void *, uint32_t sysaddr, uint8_t *p, uint32_t n);   // system memory (SRAM and flash areas of the cartridges, the machine's SRAM)
    void (*mem_wr)(void *, uint32_t sysaddr, const uint8_t *p, uint32_t n);
    uint32_t (*now_ms)(void *);
};

// The files, by path. A handle is the implementation's; open() returns null when it cannot. The paths of this file are relative to the core's folder
// ("saves/<name>"); the implementation resolves them and creates the folder "saves" with the first create(). rw = false: read only. write() beyond the end
// extends. create() makes (or empties) the file. rename() replaces nothing: the caller removes the target first. exists() (may be null) tells a file that is
// there from none when open() fails; without it such a file counts as none.
struct Files {
    void *ctx;
    void *(*open)(void *, const char *path, bool rw);
    bool (*read)(void *, void *h, uint64_t off, void *p, uint32_t n);    // false when fewer than n bytes are there
    bool (*write)(void *, void *h, uint64_t off, const void *p, uint32_t n);
    uint64_t (*size)(void *, void *h);
    bool (*sync)(void *, void *h);
    void (*close)(void *, void *h);
    bool (*create)(void *, const char *path);
    bool (*remove)(void *, const char *path);
    bool (*rename)(void *, const char *from, const char *to);
    bool (*exists)(void *, const char *path) = nullptr;
};

struct Flash { bool en; uint32_t addr, lo, size; };   // flash_area_t: system address, chip address of its first byte, size in 8 KiB units
struct Cfg {
    bool rtc, matsu, s1985;
    uint32_t sram_addr[3], sram_bytes[3];   // owner 0 = lookup_SRAM[3], 1 = [1], 2 = [2]; a multiple of 1024
    Flash fa[4];                            // [{cartridge, k}], cartridge 0 = slot A (owner 1), 1 = slot B (owner 2)
    bool present(int o) const {
        return o == 0 ? (sram_bytes[0] != 0 || rtc || matsu || s1985)
                      : (sram_bytes[o] != 0 || fa[2 * (o - 1)].en || fa[2 * (o - 1) + 1].en);
    }
};

// Called under the reset hold, after STATUS b3 has fallen: opens the window, waits for the machine's writes to settle, writes the FLASH table, clears FLMAP,
// loads every owner whose file exists and whose header matches (as far as nvram.sv loads it; NAME.tmp when NAME is gone: a replace that removed NAME and
// did not rename), clears DIRTY, reads LOST. path[o] is the file of owner o (null or "" = none). No file: nothing is loaded and nothing is created.
// Returns 0, or -1 with a text in msg. *unloaded (may be null): the present owners whose file is there and did not load - it does not open, its header
// (or a flash cartridge's) does not match, the window failed before or while it loaded, a device-RAM write was LOST (owner 0). The caller must not write
// over those files with what the machine holds instead (media review G2).
int load(const Regs &, const Files &, const Cfg &, const char *const path[3], char *msg, int msglen, unsigned *unloaded = nullptr);
// Writes the images of the owners in `which` (bit o) that are present: each rebuilt whole into NAME.tmp, then NAME removed and NAME.tmp renamed to NAME;
// a failure leaves NAME as it was. The window is opened (the CPU held) before the wait for the machine's writes to settle, and the owner's DIRTY bit is
// cleared before its data is read. Returns 0, or -1 with a text in msg (the owners before the failing one are saved).
int save(const Regs &, const Files &, const Cfg &, const char *const path[3], unsigned which, char *msg, int msglen);
unsigned dirty(const Regs &);   // NV STATUS b4..b6 as bit 0..2

// The names (D5, media-plan 5), relative to the core's folder, cut to fit `cap` (terminated); characters a file name cannot have become '_'.
void name_machine(const char *machine_id, char *out, int cap);   // "Vendor/Model" -> "saves/Vendor_Model.nv"
void name_rom(const char *rom_path, char *out, int cap);         // ".../game.rom" -> "saves/game.sav"
void name_fw(int cart_typ, int slot, bool both_same, char *out, int cap);   // FM-PAC (2) "saves/FM-PAC.sav", GM2 (4) "saves/GM2.sav"; slot 1 with both_same: "-B"; others ""

}  // namespace msxnv
