#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build time: the machine definitions (Computer/*/*.xml) and the cartridge firmware definitions (Extension/CART_FW_{EN,JP}.xml) of the vendored
MSX_MiSTer tree -> app/lib/machines.inc, the table the pack writer (app/lib/msxpack.cc) runs on.

  python3 -I cores/msx/app/tools/mkmachines.py            write app/lib/machines.inc
  python3 -I cores/msx/app/tools/mkmachines.py --check    fail when the file on disk is not what the vendored tree and msxscope.py give

The ROM-independent part of a pack is made by the vendored createComp.py's own functions (header, ID, every block that holds no ROM, devices,
keyboard), run through msxoracle.py; what depends on a ROM file's size (the ROM records and their data, the ROM of a device) becomes an
operation of the table that the writer carries out when the file is found. The firmware configurations are made by createDev.py's own parser.
S5 (app/tests/test_pack.cc) proves the pair, table + writer, equal to the two tools byte for byte.

Table format (all in machines.inc, read by msxpack.cc):
  machine operations   0x00 end | 0x01 n bytes: n raw bytes | 0x02 addr ref16: ROM block | 0x03 addr n ref16*n: several ROMs in one block
                       | 0x04 rec8 ref16: device record and the ROM behind it | 0x05 layout chars: keyboard tables (chars 0xFF: none)
  firmware operations  0x00 end | 0x01 n bytes: raw records (6 bytes each) | 0x02 addr ref16: the ROM record of a cartridge firmware
"""
import argparse
import base64
import hashlib
import io
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import msxoracle  # noqa: E402
import msxscope  # noqa: E402

OUT = os.path.join(os.path.dirname(HERE), "lib", "machines.inc")
NONE32 = 0xFFFFFFFF
OP_END, OP_RAW, OP_ROM, OP_LIST, OP_DEVROM, OP_KBD = 0, 1, 2, 3, 4, 5
GEN = {"TMS99xx": 1, "V9938": 2, "V9958": 3}
KBD = {None: 0, "50on": 1, "JIS": 2}
VIDEO = {None: 0, "NTSC": 1, "PAL": 2}


class Gen:
    def __init__(self, tools):
        self.t = tools
        self.pool = bytearray()
        self.pool_at = {}
        self.refs = []
        self.ref_at = {}
        self.layouts = []
        self.chars = []

    def string(self, s):
        if s not in self.pool_at:
            self.pool_at[s] = len(self.pool)
            self.pool += s.encode("ascii") + b"\0"
        return self.pool_at[s]

    def ref(self, sha1, label, skip, size, mirror):
        key = (sha1, label, skip, size, mirror)
        if key not in self.ref_at:
            self.ref_at[key] = len(self.refs)
            self.refs.append(key)
            self.string(label)
        return self.ref_at[key]

    def table(self, lst, item):
        if item not in lst:
            lst.append(item)
        return lst.index(item)


def int_attr(attrs, name, cc):
    """an attribute that createComp reads with convert_to_int; anything it would not turn into an integer is not representable"""
    v = cc["convert_to_int"](attrs[name])
    if not isinstance(v, int):
        raise SystemExit("mkmachines: attribute %s=%r is not an integer" % (name, attrs[name]))
    return v


def rom_ref(g, attrs, mirror_attr=True):
    cc = g.t.cc
    if "exactFilename" in attrs:
        raise SystemExit("mkmachines: exactFilename is not carried by the table")
    if "SHA1" not in attrs:
        raise SystemExit("mkmachines: a ROM without SHA1: the pack could never be written")
    sha1 = attrs["SHA1"].lower()
    if len(sha1) != 40 or int(sha1, 16) < 0:
        raise SystemExit("mkmachines: SHA1 %r" % attrs["SHA1"])
    skip = int_attr(attrs, "skip", cc) if "skip" in attrs else 0
    size = int_attr(attrs, "size", cc) if "size" in attrs else NONE32
    mirror = 1 if attrs.get("mirror") == "1" else 0
    return g.ref(sha1, attrs.get("filename", "?"), skip, size, mirror)


class Machine:
    def __init__(self, g, mid, root):
        self.g, self.cc, self.consts = g, g.t.cc, g.t.constants
        self.ops = bytearray()
        self.rec = io.BytesIO()
        self.refs = set()
        cc = self.cc
        cc["dev_blocks"].clear()
        config = cc["parse_msx_config"](root)
        self.config = config
        cc["create_msx_config_header"](config, self.rec)
        cc["create_msx_config_id"](config.get("id", (mid.split("/")[-1], {}))[0], self.rec, self.consts)
        devices = config.get("devices", [])
        self.devices([d for d in devices if "shared_slot" not in d[1]])
        for slot, slot_data in config.get("primary", {}).items():
            if "block" in slot_data:
                self.blocks(slot, 0, slot_data["block"])
            elif "secondary" in slot_data:
                for subslot, sub in slot_data["secondary"].items():
                    if "block" in sub:
                        self.blocks(slot, subslot, sub["block"])
        self.devices([d for d in devices if "shared_slot" in d[1]])
        self.keyboard(config)
        self.flush()
        self.ops.append(OP_END)

    def flush(self):
        data = self.rec.getvalue()
        self.rec.seek(0)
        self.rec.truncate()
        for i in range(0, len(data), 255):
            chunk = data[i:i + 255]
            self.ops += bytes([OP_RAW, len(chunk)]) + chunk

    def use(self, r):
        self.refs.add(r)
        return struct.pack("<H", r)

    def blocks(self, slot, subslot, blocks):
        cc = self.cc
        for block in blocks:
            if "expander" not in block and "memory" in block:
                memory = block["memory"]
                address = ((slot & 3) << 6) | ((subslot & 3) << 4) | ((block["block_start"] & 3) << 2) | ((block["block_count"] - 1) & 3)
                if isinstance(memory, list):
                    del block["memory"]
                    self.flush()
                    if any(t != "ROM" for t, _ in memory):
                        cc["warn"]("Only ROM may be combined in one block (not carried: nothing is written)")
                    else:
                        refs = [rom_ref(self.g, a) for _, a in memory]
                        if len(refs) > 8:
                            raise SystemExit("mkmachines: more than 8 ROMs in one block")
                        self.ops += bytes([OP_LIST, address, len(refs)]) + b"".join(self.use(r) for r in refs)
                elif memory[0] == "ROM":
                    del block["memory"]
                    self.flush()
                    self.ops += bytes([OP_ROM, address]) + self.use(rom_ref(self.g, memory[1]))
            # the rest of the block (RAM, shared memory, mapper, SRAM, cart, device, refs) is createComp's own function
            cc["create_msx_config_block"](slot, subslot, [block], self.rec, {}, self.consts)
            if "block_start" in block:
                break                    # createComp returned early out of this slot's list (a shared_memory without its attributes)

    def devices(self, devs):
        cc = self.cc
        for dev in devs:
            name, params = dev
            if "ROM_SHA1" in params:
                if "shared_slot" in params:
                    raise SystemExit("mkmachines: a device with a ROM and a shared window")
                attrs = dict(params)
                sha1 = attrs.pop("ROM_SHA1").lower()
                skip = int_attr(attrs, "rom_skip", cc) if "rom_skip" in attrs else 0
                size = int_attr(attrs, "rom_size", cc) if "rom_size" in attrs else NONE32
                attrs.pop("rom_skip", None)
                attrs.pop("rom_size", None)
                self.flush()
                cc["create_msx_config_device"]([(name, attrs)], self.rec, {}, self.consts)
                data = self.rec.getvalue()
                self.rec.seek(0)
                self.rec.truncate()
                if len(data) != 8:
                    raise SystemExit("mkmachines: device %s with a ROM gave %d record bytes" % (name, len(data)))
                r = self.g.ref(sha1, name + " ROM", skip, size, 0)
                self.ops += bytes([OP_DEVROM]) + data + self.use(r)
            else:
                cc["create_msx_config_device"]([dev], self.rec, {}, self.consts)

    def keyboard(self, config):
        cc = self.cc
        layout, chars = config.get("kbd_layout"), config.get("kbd_chars")
        check = io.BytesIO()
        cc["create_msx_config_keyboard"](layout, chars, check, self.consts)
        if not (layout and layout[0]):
            return
        self.flush()
        pos = base64.b64decode(layout[0])
        data = base64.b64decode(chars[0]) if chars and chars[0] else None
        li = self.g.table(self.g.layouts, pos)
        ci = 0xFF if data is None else self.g.table(self.g.chars, data)
        self.ops += bytes([OP_KBD, li, ci])
        want = check.getvalue()
        got = bytearray()
        rec = self.consts["conf"]["KEYBOARD_LAYOUT"]
        if data is not None:
            parts = (len(data) + 511) // 512
            for i in range(parts):
                got += struct.pack("BBBBBBBB", rec, 1, i, parts, 0, 0, 0, 0) + data[i * 512:(i + 1) * 512].ljust(512, b"\0")
        got += struct.pack("BBBBBBBB", rec, 0, 0, 0, 0, 0, 0, 0) + pos
        if bytes(got) != want:
            raise SystemExit("mkmachines: the keyboard expansion differs from createComp's")


def meta(root):
    """code, not comments: the VDP, the video mode of a TMS, the keyboard layout of the PSG definition"""
    gen = vdp = video = kbd = None
    for d in root.iter("device"):
        t = (d.text or "").strip()
        if t == "TMS99xx":
            gen, video = "TMS99xx", d.attrib.get("MODE")
        elif t == "V99xx":
            gen = d.attrib.get("VDP_ID")
        elif t == "PSG":
            kbd = d.attrib.get("keyboardlayout")
    if gen not in GEN or kbd not in KBD or video not in VIDEO:
        raise SystemExit("mkmachines: VDP %r keyboard %r mode %r" % (gen, kbd, video))
    return GEN[gen], VIDEO[video], KBD[kbd]


class AllSha1(dict):
    def __contains__(self, k):
        return True


def firmware(g, region, path):
    """createDev.py's parser over the definition (the out configurations removed); every ROM taken as present"""
    import xml.etree.ElementTree as ET
    root = msxoracle.strip_firmware_out(ET.parse(path).getroot())
    names = {}
    for blk in root.iter("block"):
        f, s = blk.find("filename"), blk.find("SHA1")
        if f is not None and s is not None:
            names[s.text.strip()] = f.text.strip()
    with g.t.cwd():
        config = g.t.cd["parse_fw_config"](root, AllSha1(), g.t.constants)
    out = []
    for name, entries in config.items():
        ops = bytearray()
        raw = bytearray()
        for e in entries:
            if e["typ"] == g.t.constants["conf"]["BLOCK"] and e["block_typ"] == g.t.constants["block"]["ROM"] and "SHA1" in e:
                if raw:
                    ops += bytes([OP_RAW, len(raw)]) + raw
                    raw = bytearray()
                r = g.ref(e["SHA1"].lower(), names[e["SHA1"]], e["file_skip_bytes"], e["file_size"] if e["file_size"] else NONE32, 0)
                ops += bytes([OP_ROM, e["address"]]) + struct.pack("<H", r)
            else:
                raw += struct.pack("BBBBBB", e["typ"], e["address"], e["block_typ"], e.get("param1", 0), e.get("param2", 0), e.get("param3", 0))
        if raw:
            if len(raw) > 255:
                raise SystemExit("mkmachines: firmware %s: raw run over 255 bytes" % name)
            ops += bytes([OP_RAW, len(raw)]) + raw
        ops.append(OP_END)
        out.append((g.t.constants["cart_dev"][name], bytes(ops)))
    return out


def cbios_sha1s(pack_dir):
    d = os.path.join(pack_dir, "ROM", "cbios")
    return {hashlib.sha1(open(os.path.join(d, f), "rb").read()).hexdigest() for f in os.listdir(d) if f.endswith(".rom")}


def build(pack_dir, workdir):
    t = msxoracle.Tools(workdir, pack_dir)
    g = Gen(t)
    cbios = cbios_sha1s(pack_dir)
    machines, out_ids = [], []
    ops_all = bytearray()
    for mid, path in msxoracle.machine_files(pack_dir):
        root = msxoracle.load_machine(path)
        if msxoracle.machine_is_out(root):
            out_ids.append(mid)
            continue
        msxoracle.strip_devices_out(root)
        with t.cwd():
            m = Machine(g, mid, root)
        gen, video, kbd = meta(root)
        vendor, _, stem = mid.rpartition("/")
        builtin = all(g.refs[r][0] in cbios for r in m.refs)
        at = len(ops_all)
        ops_all += m.ops
        machines.append(dict(id=mid, name=g.string(stem), vendor=g.string(vendor), gen=gen, video=video, kbd=kbd, builtin=int(builtin), at=at,
                             files=sorted({g.refs[r][1] for r in m.refs}) if builtin else []))
    fws = {}
    for region, path in msxoracle.fw_files(pack_dir).items():
        fws[region] = firmware(g, region, path)
    with t.cwd():
        names = t.cd["build_names"](t.constants)
    return g, machines, out_ids, bytes(ops_all), fws, names


def c_bytes(data, indent="    "):
    lines = []
    for i in range(0, len(data), 24):
        lines.append(indent + ",".join("0x%02x" % b for b in data[i:i + 24]) + ",")
    return "\n".join(lines) if lines else indent + "0,"


def render(g, machines, out_ids, ops, fws, names):
    if len(g.pool) > 0xFFFF or len(g.refs) > 0xFFFF:
        raise SystemExit("mkmachines: string pool or reference list over 16 bits")
    chars_blob = b"".join(g.chars)
    chars_off, o = [], 0
    for c in g.chars:
        chars_off.append(o)
        o += len(c)
    chars_off.append(o)
    L = []
    L.append("// Generated by cores/msx/app/tools/mkmachines.py from the vendored MSX_MiSTer tree and msxscope.py. Do not edit; `mkmachines.py --check` fails when it is stale.")
    L.append("// %d machines (out of scope, not in the table: %s), %d ROM references, %d keyboard layouts, %d character tables." % (
        len(machines), ", ".join(out_ids), len(g.refs), len(g.layouts), len(g.chars)))
    L.append("// Firmware out (decision 1, open): %s. Devices out (Q2): %s." % (", ".join(msxscope.FIRMWARE_OUT), ", ".join(msxscope.DEVICES_OUT)))
    L.append("// Included once, by msxpack.cc, inside namespace msxpack.")
    L.append("static const uint32_t k_machine_count = %d;" % len(machines))
    L.append("static const char k_pool[] = {\n%s\n};" % c_bytes(bytes(g.pool)))
    L.append("static const RomRef k_refs[] = {")
    for sha1, label, skip, size, mirror in g.refs:
        L.append("    {{%s}, %d, 0x%08x, 0x%08x, %d}," % (",".join("0x" + sha1[i:i + 2] for i in range(0, 40, 2)), g.string(label), skip, size, mirror))
    L.append("};")
    L.append("static const MachineRec k_machines[] = {")
    for m in machines:
        L.append("    {%d, %d, %d, %d, %d, %d, %d}, // %s" % (m["name"], m["vendor"], m["gen"], m["video"], m["kbd"], m["builtin"], m["at"], m["id"]))
    L.append("};")
    L.append("static const uint8_t k_ops[] = {\n%s\n};" % c_bytes(ops))
    L.append("static const uint8_t k_kbd_layout[][512] = {")
    for lay in g.layouts:
        L.append("    {\n%s\n    }," % c_bytes(lay, "        "))
    L.append("};")
    L.append("static const uint8_t k_kbd_chars[] = {\n%s\n};" % c_bytes(chars_blob))
    L.append("static const uint32_t k_kbd_chars_off[] = {%s};" % ", ".join(str(x) for x in chars_off))
    fw_ops = bytearray()
    for region in ("EN", "JP"):
        cfgs = []
        for fid, ops_ in fws[region]:
            cfgs.append((fid, len(fw_ops)))
            fw_ops += ops_
        L.append("static const FwCfg k_fw_%s[] = {%s};" % (region.lower(), ", ".join("{%d, %d}" % c for c in cfgs)))
    L.append("static const uint32_t k_fw_count[2] = {%d, %d};" % (len(fws["EN"]), len(fws["JP"])))
    L.append("static const uint8_t k_fw_ops[] = {\n%s\n};" % c_bytes(bytes(fw_ops)))
    L.append("static const uint8_t k_names[] = {\n%s\n};" % c_bytes(names))
    return "\n".join(L) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default=OUT)
    ap.add_argument("--pack-dir", default=msxoracle.PACK_DIR)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--cbios", action="store_true", help="print, per bitstream (1 msx, 2 msx2), the C-BIOS ROM files its machines name: `<bitstream> <file>` a line (make_files.py: record 8)")
    a = ap.parse_args()
    import tempfile
    with tempfile.TemporaryDirectory(prefix="mkmachines-") as work:
        g, machines, out_ids, ops, fws, names = build(a.pack_dir, work)
        text = render(g, machines, out_ids, ops, fws, names)
    if a.cbios:
        seen = sorted({(1 if m["gen"] == 1 else 2, f) for m in machines for f in m["files"]})
        for bs, f in seen:
            print(bs, f)
        return
    stat = "%d machines, %d out, ops %d bytes, refs %d, pool %d, layouts %d, chars %d, fw EN %d JP %d" % (
        len(machines), len(out_ids), len(ops), len(g.refs), len(g.pool), len(g.layouts), len(g.chars), len(fws["EN"]), len(fws["JP"]))
    if a.check:
        cur = open(a.out, encoding="utf-8").read() if os.path.exists(a.out) else None
        if cur != text:
            sys.exit("mkmachines --check RED: %s is not what the vendored tree gives (%s)" % (a.out, stat))
        print("mkmachines --check: %s current (%s)" % (os.path.basename(a.out), stat))
    else:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("mkmachines: wrote %s (%s, %d bytes)" % (a.out, stat, len(text)))


if __name__ == "__main__":
    main()
