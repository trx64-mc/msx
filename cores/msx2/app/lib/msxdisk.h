// SPDX-License-Identifier: GPL-3.0-or-later
// Disk helpers of the MSX core (docs/handover/media-plan.md 3.1, 3.2 M3): which .DSK sizes the core takes, the blank MSX-DOS image of "Create blank disk",
// and the DISK register helpers (read-only bit, the wait for queued writes). Plain C++: no heap, no exceptions, no library of the SDK.
// The registers are those of rtl/own/msx_secbuf.sv (DISK block, off = offset - 0x100): per unit u at 8 * u, +1 b0 read only; STATUS at 0x20, b0 = a page is
// dirty or its write-back runs.
#pragma once
#include <stdint.h>

namespace msxdisk {

enum Geo { GEO_NONE, GEO_720, GEO_640, GEO_360, GEO_320 };       // 1440 / 1280 / 720 / 640 sectors: msx_secbuf.sv geo()

// Geometry of an image of `bytes` bytes: 737,280 GEO_720, 655,360 GEO_640, 368,640 GEO_360, 327,680 GEO_320, anything else GEO_NONE.
int  geometry(uint64_t bytes);
// The message for a refused size: names the size and the four that are accepted. Always NUL terminated, never past cap.
void refuse_text(uint64_t bytes, char *out, int cap);
// Size in bytes of a blank image of that geometry; 0 where there is no blank image (only GEO_720 and GEO_360: MSX-DOS format, media F9 / F8).
uint32_t blank_bytes(int geo);
// Sector `lba` (0-based, 512 bytes) of the blank image: boot sector with the BPB (our own code, no disk-ROM code), both FATs, the empty root directory,
// the data area. False (out untouched) for a geometry without a blank image or an lba past its end.
bool blank_sector(int geo, uint32_t lba, uint8_t out[512]);

struct Regs { void *ctx; void (*wr)(void *, unsigned off, uint8_t v); uint8_t (*rd)(void *, unsigned off); };   // DISK block, off = offset - 0x100
// Writes the read-only bit of unit 0 or 1 (+1 b0). Any other unit: nothing.
void set_ro(const Regs &, int unit, bool ro);
// STATUS b0: a sector is not yet in the image.
bool dirty(const Regs &);
// Reads STATUS; while b0 is set it calls poll(pctx) (null: no call; its result is not used) and reads again. True as soon as b0 = 0 (even at limit 0);
// false when b0 is still set after limit_ms by now_ms(pctx).
bool drain(const Regs &, bool (*poll)(void *), void *pctx, uint32_t (*now_ms)(void *), uint32_t limit_ms);

}  // namespace msxdisk
