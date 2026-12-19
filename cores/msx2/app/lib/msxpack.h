// SPDX-License-Identifier: GPL-3.0-or-later
// The pack writer of the MSX core (docs/specs/msx-architecture.md 4.1): from the machine table (machines.inc, made by app/tools/mkmachines.py) and the ROM
// files the user has, it writes the machine pack (what MSX_MiSTer's createComp.py writes) and the cartridge firmware pack (createDev.py) as a stream of bytes
// for the staging area. Plain C++: no heap, no exceptions, no library of the SDK; the caller supplies the files (Io) and takes the bytes (writer_read).
//
//   open:   writer_machine / writer_firmware look up every ROM the pack needs and measure the pack. A machine pack with a missing ROM is not written:
//           PACK_MISSING and the list of the ROMs that were not found, each with its openMSX file name and its SHA1. The firmware pack is written without the
//           cartridge ROMs that are missing (createDev.py's behaviour); those are listed, the result is PACK_OK.
//   stream: writer_read(dst, cap) gives the next bytes of the pack, 0 at its end. It can be called with any cap, between any two other things the caller does.
//           A ROM that is gone at streaming time, or whose size change changes the pack's size, is an error (writer_error), never a short pack: the stream
//           ends at exactly writer_size bytes or fails. A size change inside the ROM's last 16 KiB block gives the pack of the file as it now is (same size). A ROM file shorter than its definition's skip + size is an error at open (PACK_ERROR) that names the file.
#pragma once
#include <stdint.h>

namespace msxpack {

enum Result { PACK_OK = 0, PACK_MISSING = 1, PACK_ERROR = 2 };
enum Region { REGION_EN = 0, REGION_JP = 1 };
enum { MAX_ID = 80, MAX_FW_ROMS = 16, MAX_PARTS = 8 };

// The caller's files. find(): is there a ROM file for this openMSX name and SHA1 (40 lower-case hex digits)? Then its size and a token that read() takes.
// The ROM is looked up by name and SHA1 as the caller's index sees fit (Io::find); the name and SHA1 go into the message when it is missing. A file shorter than
// its definition needs (skip + size) makes the pack an error that names the file (writer_error). read(): `len` bytes at `offset` of the file; fewer only at its end.
struct Io {
    void *ctx;
    bool (*find)(void *ctx, const char *name, const char *sha1, uint32_t *size, uint32_t *token);
    uint32_t (*read)(void *ctx, uint32_t token, uint32_t offset, uint8_t *dst, uint32_t len);
};

struct Missing {
    const char *name;     // openMSX file name as the definition gives it ("?" when it gives none; "<DEVICE> ROM" for the ROM of a device)
    char sha1[41];
};

struct MachineInfo {
    char id[MAX_ID];      // "Vendor/Name", the path of the definition without ".xml" (createComp.py's output name)
    const char *name;
    const char *vendor;
    uint8_t generation;   // 1 MSX1 (TMS99xx), 2 MSX2 (V9938), 3 MSX2+ (V9958)
    uint8_t video;        // 0 not given, 1 NTSC, 2 PAL (the TMS99xx definition's MODE)
    uint8_t keyboard;     // 0 not given, 1 "50on", 2 "JIS" (the PSG definition's keyboardlayout)
    bool builtin;         // every ROM it needs is a C-BIOS ROM of the core's own record 8: no file of the user
    uint8_t bitstream;    // the core that runs it (9.4): 1 `msx` (MSX1), 2 `msx2` (MSX2 and MSX2+); the rule is the generation, checked against the loader's device sets (test_machine_app)
};

uint32_t machine_count();
bool machine_info(uint32_t index, MachineInfo *out);
// The machine's character table for the keyboard (what its pack's keyboard record sends; words of 16 bits, low byte first). false: the machine has none.
bool machine_chars(uint32_t index, const uint8_t **chars, uint32_t *nbytes);

struct RomSlot {
    uint32_t ref, token, skip, dlen, padded, blocks_bytes;
};

struct Writer {
    Io io;
    int kind;                      // 0 machine, 1 firmware
    bool dry;                      // measuring: nothing is read
    int err;
    const char *errmsg;
    char errbuf[240];              // the message of an error that names a file
    uint64_t total, given;         // the measured size; what writer_read has handed out

    // the table position
    const uint8_t *ops;
    uint32_t pc, sub;
    // the segment being delivered
    int segk;                      // 0 none, 1 bytes at rp, 2 ROM data
    const uint8_t *rp;
    uint8_t rec[16];
    uint32_t rlen, rpos;
    uint32_t tok, skip, dlen, reps, spos;
    uint64_t seglen;
    uint8_t kbuf[512];
    // open: the list of what was not found
    Missing *miss;
    uint32_t mcap, mn;
    // firmware
    int region;
    uint32_t fw_cfg, fw_phase, fw_pc, fw_n;
    uint32_t rom_start, names_addr, nroms;
    uint8_t fwtab[1024];
    uint8_t romtab[MAX_FW_ROMS * 4];
    RomSlot roms[MAX_FW_ROMS];
};

int writer_machine(Writer *w, uint32_t index, const Io *io, Missing *miss, uint32_t miss_cap, uint32_t *miss_n);
int writer_firmware(Writer *w, int region, const Io *io, Missing *miss, uint32_t miss_cap, uint32_t *miss_n);
uint64_t writer_size(const Writer *w);
uint32_t writer_read(Writer *w, uint8_t *dst, uint32_t cap);
const char *writer_error(const Writer *w);

}  // namespace msxpack
