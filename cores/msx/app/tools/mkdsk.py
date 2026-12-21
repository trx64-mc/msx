#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""MSX-DOS .DSK images: a blank one (the bytes lib/msxdisk.cc blank_sector gives) and files added to an image.
  mkdsk.py blank --size 720|360 OUT          a formatted empty disk (720 KB: media F9, 2 sides; 360 KB: media F8, 1 side)
  mkdsk.py add IMAGE FILE...                 copy files into the root directory (8.3 names, upper-cased; FAT12 chains)
  mkdsk.py ls IMAGE                          list the root directory
FAT12, 512 byte sectors; the geometry is read from the boot sector's BPB. Python 3 standard library only."""
import argparse
import os
import struct
import sys
import time

SEC = 512
SPT, SPC, RESERVED, NFAT, ROOT_ENTRIES, FILL = 9, 2, 1, 2, 112, 0xE5
FORMATS = {720: dict(total=1440, media=0xF9, heads=2, spf=3), 360: dict(total=720, media=0xF8, heads=1, spf=2)}
NAME_OK = set("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!#$%&'()-@^_`{}~")


def blank(kb):
    f = FORMATS[kb]
    root0 = RESERVED + NFAT * f["spf"]
    data0 = root0 + ROOT_ENTRIES * 32 // SEC
    img = bytearray(f["total"] * SEC)
    boot = bytearray(SEC)
    boot[0:3] = b"\xEB\x3C\x90"
    boot[3:11] = b"TRX64MSX"
    struct.pack_into("<HBHBHHBHHHH", boot, 0x0B, SEC, SPC, RESERVED, NFAT, ROOT_ENTRIES, f["total"], f["media"], f["spf"], SPT, f["heads"], 0)
    boot[0x1E] = 0xC9
    img[0:SEC] = boot
    for n in range(NFAT):
        o = (RESERVED + n * f["spf"]) * SEC
        img[o:o + 3] = bytes([f["media"], 0xFF, 0xFF])
    img[data0 * SEC:] = bytes([FILL]) * (len(img) - data0 * SEC)
    return img


class Fat12:
    def __init__(self, img):
        self.img = img
        if len(img) < SEC:
            raise ValueError("image too short")
        (bps, self.spc, self.res, self.nfat, self.rootent, self.total, self.media, self.spf, self.spt, self.heads, _) = \
            struct.unpack_from("<HBHBHHBHHHH", img, 0x0B)
        if bps != SEC or self.spc == 0 or self.nfat == 0 or self.total * SEC != len(img):
            raise ValueError("not an MSX-DOS image (BPB does not fit the file)")
        self.root0 = self.res + self.nfat * self.spf
        self.data0 = self.root0 + (self.rootent * 32 + SEC - 1) // SEC
        self.nclus = (self.total - self.data0) // self.spc

    def get(self, c):
        o = self.res * SEC + c * 3 // 2
        v = self.img[o] | self.img[o + 1] << 8
        return v >> 4 if c & 1 else v & 0xFFF

    def put(self, c, val):
        for n in range(self.nfat):
            o = (self.res + n * self.spf) * SEC + c * 3 // 2
            v = self.img[o] | self.img[o + 1] << 8
            v = (v & 0x000F) | val << 4 if c & 1 else (v & 0xF000) | val
            self.img[o], self.img[o + 1] = v & 0xFF, v >> 8

    def chain(self, c):
        out = []
        while 2 <= c < 0xFF0:
            if c in out or len(out) > self.nclus:
                raise ValueError("FAT loop")
            out.append(c)
            c = self.get(c)
        return out

    def cluster_off(self, c):
        return (self.data0 + (c - 2) * self.spc) * SEC

    def entries(self):
        for i in range(self.rootent):
            o = self.root0 * SEC + i * 32
            yield i, o, self.img[o:o + 32]

    def read(self, ent):
        name = ent[0:8].decode("latin-1").rstrip()
        ext = ent[8:11].decode("latin-1").rstrip()
        size, = struct.unpack_from("<I", ent, 28)
        data = b"".join(bytes(self.img[self.cluster_off(c):self.cluster_off(c) + self.spc * SEC]) for c in self.chain(struct.unpack_from("<H", ent, 26)[0]))
        return (name + "." + ext if ext else name), data[:size]

    def listing(self):
        out = []
        for _, _, e in self.entries():
            if e[0] == 0:
                break
            if e[0] != 0xE5 and not e[11] & 0x08:
                out.append(self.read(e))
        return out

    def add(self, name, data, stamp=None):
        n83 = name83(name)
        free_ent = None
        for i, o, e in self.entries():
            if e[0] == 0 or e[0] == 0xE5:
                if free_ent is None:
                    free_ent = o
                if e[0] == 0:
                    break
            elif bytes(e[0:11]) == n83 and not e[11] & 0x08:
                raise ValueError("%s exists" % name)
        if free_ent is None:
            raise ValueError("root directory full (%d entries)" % self.rootent)
        csize = self.spc * SEC
        need = (len(data) + csize - 1) // csize
        free = [c for c in range(2, self.nclus + 2) if self.get(c) == 0][:need]
        if len(free) < need:
            raise ValueError("disk full: %s needs %d clusters" % (name, need))
        for k, c in enumerate(free):
            self.put(c, free[k + 1] if k + 1 < need else 0xFFF)
            chunk = data[k * csize:(k + 1) * csize]
            o = self.cluster_off(c)
            self.img[o:o + csize] = chunk + bytes(csize - len(chunk))
        t = time.localtime(stamp if stamp is not None else time.time())
        dos_time = t.tm_hour << 11 | t.tm_min << 5 | t.tm_sec // 2
        dos_date = max(t.tm_year - 1980, 0) << 9 | t.tm_mon << 5 | t.tm_mday
        ent = bytearray(32)
        ent[0:11] = n83
        ent[11] = 0x20
        struct.pack_into("<HHHI", ent, 22, dos_time, dos_date, free[0] if need else 0, len(data))
        self.img[free_ent:free_ent + 32] = ent


def name83(path):
    base = os.path.basename(path).upper()
    stem, dot, ext = base.partition(".")
    if "." in ext or not 1 <= len(stem) <= 8 or len(ext) > 3 or not (set(stem + ext) <= NAME_OK):
        raise ValueError("%s is not an 8.3 name" % os.path.basename(path))
    return (stem.ljust(8) + ext.ljust(3)).encode("ascii")


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("blank")
    b.add_argument("--size", type=int, choices=sorted(FORMATS), required=True)
    b.add_argument("out")
    a = sub.add_parser("add")
    a.add_argument("image")
    a.add_argument("files", nargs="+")
    l = sub.add_parser("ls")
    l.add_argument("image")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "blank":
            with open(args.out, "wb") as f:
                f.write(blank(args.size))
        elif args.cmd == "add":
            with open(args.image, "rb") as f:
                fs = Fat12(bytearray(f.read()))
            for p in args.files:
                with open(p, "rb") as f:
                    fs.add(p, f.read(), os.path.getmtime(p))
            tmp = args.image + ".tmp"
            with open(tmp, "wb") as f:
                f.write(fs.img)
            os.replace(tmp, args.image)
        else:
            with open(args.image, "rb") as f:
                for n, d in Fat12(bytearray(f.read())).listing():
                    print("%-12s %8d" % (n, len(d)))
    except (ValueError, OSError) as e:
        print("mkdsk: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
