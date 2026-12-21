// SPDX-License-Identifier: GPL-3.0-or-later
// The loader of the MSX core, app side (docs/specs/msx-architecture.md 6.5.3 R1, 9.5): the app does what MSX_MiSTer's memory_upload did at run time. It walks the machine pack
// (and the firmware pack, vampier.db, the cartridge ROM files) the way memory_upload.sv's state machine does, writes every byte that module would copy into system memory (ROM
// data, the power-on patterns of the RAMs, the FFh fills of SRAM and flash) and writes the tables that module would hold into the loader page of the gateware
// (rtl/own/msx_loader.sv). Plain C++: no heap, no exceptions, no library of the SDK; the caller supplies the sources (Pack, File, Mem, Bus).
//
// The bench sim/loader/ runs the vendored memory_upload on the same packs and compares what msx_system sees (and the bytes in system memory) with what this file writes.
// The registers of memory_upload that a load does not clear (the RAM table entries it does not write, the header bytes of the last ROM, ...) are kept in `Loader` across
// loads, so that what a load leaves behind is what the vendored module leaves; a Loader is zero at the start, as the module's registers are.
//
// The loader page (page 1 of the register window, 0x101A1000-0x101A1FFF, write only; the same byte map is the header of rtl/own/msx_loader.sv):
//   LD_LAY     + 4 * layout_id           byte 0..2 of the 20 bit entry  {ref_ram[3:0], ref_sram[1:0], offset_ram[1:0], device_ref[2:0], mapper[5:0], mapper_param[1:0], cart_num}
//   LD_RAM     + 8 * ref                 byte 0..5 of the 45 bit entry  {addr[26:0], size[16:0], ro}
//   LD_FWBLK   + n                       byte n of the 64 bit word, bit k = fw_block[layout_id k]
//   LD_SRAM    + 8 * i                   bytes 0..3 addr[26:0], bytes 4..5 size[15:0]
//   LD_IOMEM   + 8 * i                   bytes 0..3 memory[26:0], byte 4 memory_size
//   LD_EXP     + 4 * i                   byte 0 {wo, en}, byte 1 init
//   LD_CONFIG  + n                       msx_config: byte 0 {cpu_clock_sel[2:0], wait_count[2:0], cpu[1:0]}, byte 1 {fdd[5:0], vdp_io_wait, cmos_z80}
//   LD_DEV     + 4 * (type * 4 + copy)   byte 0 port, byte 1 mask, byte 2 param, byte 3 {0, enable, device_ref[2:0], mem_ref[2:0]}
#pragma once
#include <stdint.h>

namespace msxload {

enum { LD_LAY = 0x000, LD_RAM = 0x100, LD_FWBLK = 0x180, LD_CONFIG = 0x190, LD_SRAM = 0x1A0, LD_IOMEM = 0x1C0, LD_EXP = 0x200, LD_DEV = 0x400, LD_PAGE_BYTES = 0x1000 };

// error_t of MSX_TYPES (rtl/msx_package.sv), then the codes of the app's own
enum Error {
    ERR_NONE = 0, ERR_BAD_MSX_CONF, ERR_NOT_SUPPORTED_CONF, ERR_NOT_SUPPORTED_BLOCK, ERR_BAD_MSX_FW_CONF, ERR_NOT_FW_CONF, ERR_DEVICE_MISSING, ERR_MISSING_SOURCE,
    ERR_NO_CRC_DB, ERR_NO_CRC_FOUND, ERR_NO_MEMORY, ERR_FDC_PRESENT, ERR_ROM_TOO_BIG,
    ERR_IO = 13,        // a source could not be read (not a code of memory_upload)
    ERR_BUFFER = 14     // a table of the firmware pack, or the list of its ROM copies, does not fit the app's buffer (not a code of memory_upload)
};
const char *error_text(int err);

// The bitstreams: the device copies (MSX::dev_slots of the build's package) differ.
// BS_MSX1: MSX_V_OPLL1 MSX_V_NO_TC (one OPLL, no TC8566AF); BS_MSX2: MSX_V_OPLL1 (one OPLL, the TC8566AF at position 0).
enum Bitstream { BS_MSX1 = 1, BS_MSX2 = 2 };

// the numbers memory_upload's record kinds, blocks, devices and mappers have in rtl/msx_package.sv (app/tests/test_msxload.cc compares them with it)
namespace id {
enum { CONF_BLOCK = 0, CONF_DEVICE = 1, CONF_LAYOUT = 2, CONF_ID = 5, CONF_END = 7 };
enum { BLOCK_RAM = 0, BLOCK_ROM, BLOCK_SRAM, BLOCK_DEVICE, BLOCK_MAPPER, BLOCK_CART, BLOCK_REF_MEM, BLOCK_REF_DEV, BLOCK_IO_DEVICE, BLOCK_EXPANDER, BLOCK_REF_SHARED_MEM, BLOCK_FLASH };
enum { DEV_NONE = 0, DEV_OPLL = 1, DEV_SCC = 2, DEV_WD2793 = 3, DEV_MSX2_RAM = 4, DEV_LATCH_PORT = 5, DEV_PSG = 11, DEV_RESET_STATUS = 13, DEV_TC8566AF = 14, DEV_OPM = 15, DEV_DAC = 17,
       DEV_OPL4 = 22 };
enum { MAPPER_NONE = 0, MAPPER_OFFSET = 1, MAPPER_ASCII16X = 39, MAPPER_KUC = 44, MAPPER_YAMANOOTO = 45, MAPPER_MFRSD3 = 20, MAPPER_MFRSD1 = 22, MAPPER_FSA1FM1 = 52, MAPPER_PANASONIC_RAM = 37 };
}

enum { CART_TYP_ROM = 11, CART_TYP_EMPTY = 12 };      // cart_typ_t: the others name a firmware cartridge

// The mapper of a cartridge ROM is a configuration of the firmware pack (its id: cart_device.json). CFG_AUTO: the loader finds it (database, header, guess).
enum { CFG_AUTO = 0xFF };
// How a ROM cartridge's configuration was found (Result::cart_how)
enum How { HOW_NONE, HOW_DB, HOW_HEADER, HOW_GUESS, HOW_CHOSEN };
// A ROM mapper configuration the user may choose: id as in the firmware pack, name as in cart_device.json
struct RomCfg { uint8_t id; const char *name; };
// The ROM mapper configurations of cart_device.json (ids >= 20) without the types that are out of scope (Yamanooto); *n = how many.
const RomCfg *rom_cfgs(uint32_t *n);

// A byte stream read from its start: a pack. size 0 = there is none. rewind() starts again at byte 0.
struct Pack {
    void *ctx;
    uint32_t size;
    bool (*rewind)(void *ctx);
    uint32_t (*read)(void *ctx, uint8_t *dst, uint32_t cap);     // the next bytes; fewer only at the end
};
// A file with random access (vampier.db, a cartridge ROM). size 0 = none.
struct File {
    void *ctx;
    uint32_t size;
    uint32_t (*read)(void *ctx, uint32_t offset, uint8_t *dst, uint32_t len);
};
// System memory as the app reaches it: sysaddr is the machine's address (0 up); the window's base is the caller's.
struct Mem {
    void *ctx;
    void (*write)(void *ctx, uint32_t sysaddr, const uint8_t *p, uint32_t n);
};
// The registers: the loader page (an offset inside the page) and the load sequence's control.
struct Bus {
    void *ctx;
    void (*ld)(void *ctx, uint32_t offset, uint8_t value);
    uint8_t (*ctrl_get)(void *ctx);
    void (*ctrl_set)(void *ctx, uint8_t value);
    uint8_t (*status)(void *ctx);
    void (*inval)(void *ctx);                  // may be null: the cache is not there yet
    uint32_t (*now_ms)(void *ctx);
    void (*delay_ms)(void *ctx, uint32_t ms);
    void (*after_reset)(void *ctx);            // may be null: called once after STATUS b3 has fallen, before the invalidate (the reset is held: the saves go in here)
};
enum { CTRL_RESET_HOLD = 1, CTRL_HALT = 2, CTRL_LOAD_HOLD = 4, STATUS_LOAD_DONE = 8 };

struct Device { uint8_t port, mask, param, mem_ref, device_ref; bool enable; };
struct Tables {
    uint32_t lay[64];                          // 20 bits
    uint64_t ram[16];                          // 45 bits
    uint64_t fw_block;
    struct { uint32_t addr; uint16_t size; } sram[4];
    struct { uint32_t memory; uint8_t size; } iomem[8];
    struct { bool en, wo; uint8_t init; } exp[4];
    uint16_t config;                           // cpu [1:0], wait_count [4:2], cpu_clock_sel [7:5], cmos_z80 [8], vdp_io_wait [9], fdd [15:10]
    Device dev[32][3];
};
struct FlashArea { bool en; uint32_t addr; uint32_t lo; uint32_t size; };

struct Request {
    int bitstream;                             // Bitstream
    uint8_t cart_typ[2];                       // cart_typ_t of the slots A and B (CART_TYP_ROM: the ROM files)
    uint32_t mem_limit;                        // bytes of system memory the load may use, 0 = no limit (memory_upload with sdram_sz 1: 0x2000000)
    // A ROM cartridge's configuration id used instead of the database search. CFG_AUTO, and any value below 20 (not a ROM configuration: so a zeroed Request too), = search.
    uint8_t cart_cfg[2];
    bool guess;                                // no database hit and more than 64 KiB: guess the mapper from the code; false = ERR_NO_CRC_FOUND as memory_upload
};
struct Sources {
    Pack machine;                              // the machine pack (size 0: none)
    Pack firmware;                             // the firmware pack (size 0: none)
    File db;                                   // vampier.db (size 0: none)
    File rom[2];                               // the cartridge ROM files of A and B (size 0: none)
    Mem mem;
};

struct Result {
    int error;
    Tables t;                                  // written into the loader page by write_tables
    bool fw_switch;                            // a block behind the firmware switch (the OSD item)
    uint8_t machine_id[32];
    uint32_t rom_crc[2];
    FlashArea flash[4];
    bool main_ram_en;                          // a mapper PANASONIC_RAM (the turbo R: out of scope; the loader does not drive main_ram)
    uint32_t ram_end;                          // ram_addr at the end: system memory is used below it
    uint8_t cart_cfg[2];                       // per slot, a ROM cartridge: the configuration id used (CFG_AUTO: no ROM cartridge walked)
    uint8_t cart_how[2];                       // How that id was found (HOW_NONE: no ROM cartridge walked)
    uint8_t cart_slots;                        // bit c: the machine pack has a BLOCK_CART for slot c
    bool fdc_cart_dropped;                     // the machine has its own FDC: the FDC cartridge in slot A was left out
};

// What memory_upload keeps between loads (private to msxload.cc; here so that a caller can hold one).
struct Regs {
    uint8_t state, next_state, conf[8], head_addr, read_cnt, block_num;
    uint32_t data_size, save_addr, save_addr2;
    bool ref_add, ref_sram_add, ref_dev_block, ref_dev_mem, set_offset, fix_offset, mapper_fw;
    uint8_t size, offset, ref_sram, mapper_param, mapper, device, last_device, last_device_num, current_io_ref_mapper, ref_ram;
    uint16_t rom_fw_table;
    uint8_t io_ref_mem, io_ref_mapper;
    bool crc_en, cart_id, fw_space, fw_mem;
    uint8_t slot, subslot, block;
    uint32_t ram_addr, ddr3_addr;
    bool ddr3_rd, restart, fdc_cart_off, fdc_cart_used, fill_ddr;
    uint8_t dout, fill_byte, error, temp[8];
    uint16_t fill_mask, fill_base;
    uint8_t hdr0[4], hdr4[4];
    uint32_t crc_value;
    uint8_t cpu, wait_count, cpu_clock_sel, cmos_z80, vdp_io_wait, fdd;
    uint16_t kb_left;
    bool fw_mapper;
    uint8_t fl_en, fl_mf, fl_ref[4];
};
struct Loader {
    Regs r;
    Tables t;
    uint8_t machine_id[32];
    uint32_t rom_crc[2];
    bool main_ram_en;
};

void init(Loader *l);
// Walk the packs as memory_upload does, write the bytes into system memory, fill *out (the tables are in *out; write_tables puts them into the loader page).
void build(Loader *l, const Request &rq, const Sources &src, Result *out);
// Write every byte of every table of r into the loader page.
void write_tables(const Bus &bus, const Result &r);
// The load sequence of 4.2 under B: hold (CTRL b0 and b2), build, write the tables, wait for STATUS b3, clear b2, wait for b3 to fall, bus.after_reset, invalidate. CTRL b0 stays set: the release is
// the caller's. Returns the error of the build (ERR_NONE), or ERR_IO when STATUS b3 did not come or go (in `timeout_ms`).
int load(Loader *l, const Bus &bus, const Request &rq, const Sources &src, Result *out, uint32_t timeout_ms = 2000);

// The same load in steps (a job with a progress bar): load_begin is the hold and the set-up, load_step walks until about `max_bytes` bytes went into system memory (0 = to the end;
// the unit is a 16 KiB chunk) and says how far it is in *pct (0..100), load_end writes the tables and does the sequence from "wait for b3" on, and calls bus.after_reset.
// The walk lives in the file (one load at a time); `rq`, `src` are copied at load_begin, the callbacks and their contexts must stay valid until load_end. After an error from
// any of the three the load is over (CTRL stays as load() leaves it); LOAD_MORE is no error. load() = load_begin, load_step(0), load_end: the same result as always.
enum { LOAD_MORE = 0x4D4F5245 };
int load_begin(Loader *l, const Bus &bus, const Request &rq, const Sources &src, Result *out);
int load_step(Loader *l, uint32_t max_bytes, uint8_t *pct);
int load_end(Loader *l, const Bus &bus, Result *out, uint32_t timeout_ms = 2000);

// Packs from the pack writer (msxpack.h): a Pack whose rewind opens the writer again.
}  // namespace msxload
