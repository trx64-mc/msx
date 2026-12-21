#!/usr/bin/env python3
"""Test of mkdsk.py (media plan 3.2 M3):  python3 -I cores/msx/app/tools/test_mkdsk.py
  K1 blank 720 / 360: CRC32 (the constants of tests/test_msxdisk.cc), size, BPB, FATs, root, parsed back by an independent FAT12 reader
  K2 add: files read back byte-equal (small, empty, one cluster exactly, multi-cluster, fragmented after a gap), both FATs equal, names 8.3 upper case
  K3 refusals: bad names, duplicate, disk full, root full, an image that is not MSX-DOS; the image is untouched after a refusal
  K4 the command line: blank, add, ls, exit codes"""
import importlib.util
import os
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "mkdsk.py")
spec = importlib.util.spec_from_file_location("mkdsk", TOOL)
mk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mk)

CRC = {720: 0x875a929f, 360: 0x3f966c74}   # the same constants in tests/test_msxdisk.cc
fails = 0


def check(cond, what):
    global fails
    print("%s %s" % ("ok  " if cond else "FAIL", what))
    fails += not cond


def reader(img):
    """A small FAT12 reader written from the format, not from mkdsk's class: returns (bpb, {name: bytes})."""
    bps, spc, res, nfat, rootent, total, media, spf, spt, heads = struct.unpack_from("<HBHBHHBHHH", img, 0x0B)
    fat = img[res * 512:(res + spf) * 512]
    def nxt(c):
        o = c * 3 // 2
        v = fat[o] | fat[o + 1] << 8
        return v >> 4 if c & 1 else v & 0xFFF
    root0 = res + nfat * spf
    data0 = root0 + rootent * 32 // 512
    files = {}
    for i in range(rootent):
        e = img[root0 * 512 + i * 32:root0 * 512 + i * 32 + 32]
        if e[0] == 0:
            break
        if e[0] == 0xE5:
            continue
        name = e[0:8].decode().rstrip() + ("." + e[8:11].decode().rstrip() if e[8:11].strip() else "")
        c, size = struct.unpack_from("<H", e, 26)[0], struct.unpack_from("<I", e, 28)[0]
        data = b""
        while 2 <= c < 0xFF0:
            data += img[(data0 + (c - 2) * spc) * 512:(data0 + (c - 1) * spc) * 512]
            c = nxt(c)
        assert c >= 0xFF8 or size == 0, "chain ends with %x" % c
        files[name] = data[:size]
    return dict(bps=bps, spc=spc, res=res, nfat=nfat, rootent=rootent, total=total, media=media, spf=spf, spt=spt, heads=heads, data0=data0), files


# K1
for kb, (total, media, spf, heads) in {720: (1440, 0xF9, 3, 2), 360: (720, 0xF8, 2, 1)}.items():
    img = bytes(mk.blank(kb))
    check(len(img) == total * 512 and len(img) == kb * 1024, "K1 %d KB: size" % kb)
    check(zlib.crc32(img) == CRC[kb], "K1 %d KB: CRC32 %08x" % (kb, zlib.crc32(img)))
    b, files = reader(img)
    check((b["bps"], b["spc"], b["res"], b["nfat"], b["rootent"], b["total"], b["media"], b["spf"], b["spt"], b["heads"]) ==
          (512, 2, 1, 2, 112, total, media, spf, 9, heads), "K1 %d KB: BPB" % kb)
    check(files == {}, "K1 %d KB: empty root" % kb)
    check(img[512 * 1:512 * 1 + 3] == bytes([media, 255, 255]) and img[512 * (1 + spf):512 * (1 + spf) + 3] == bytes([media, 255, 255]), "K1 %d KB: FAT heads" % kb)
    check(img[512 * 1 + 3:512 * (1 + spf)] == bytes(spf * 512 - 3) and img[512 * (1 + spf) + 3:512 * (1 + 2 * spf)] == bytes(spf * 512 - 3), "K1 %d KB: all clusters free" % kb)
    check(img[b["data0"] * 512:] == b"\xE5" * (len(img) - b["data0"] * 512), "K1 %d KB: data area" % kb)
    check((b["total"] - b["data0"]) // 2 + 2 <= spf * 512 * 2 // 3, "K1 %d KB: FAT holds every cluster" % kb)
    fs = mk.Fat12(bytearray(img))
    check(fs.listing() == [], "K1 %d KB: class parses it" % kb)

# K2
def pat(n, seed):
    return bytes((i * 7 + seed) & 0xFF for i in range(n))

with tempfile.TemporaryDirectory() as d:
    sizes = {"hello.txt": 13, "EMPTY": 0, "one.bin": 1024, "big.rom": 100000, "a1.b": 1, "x.ba": 1025}
    for kb in (720, 360):
        fs = mk.Fat12(bytearray(mk.blank(kb)))
        want = {}
        for n, sz in sizes.items():
            fs.add(n, pat(sz, sz % 251), 0)
            want[n.upper()] = pat(sz, sz % 251)
        b, got = reader(bytes(fs.img))
        check(got == want, "K2 %d KB: %d files read back" % (kb, len(want)))
        spf = b["spf"]
        check(fs.img[512:512 + spf * 512] == fs.img[512 + spf * 512:512 + 2 * spf * 512], "K2 %d KB: FATs equal" % kb)
        # fragmentation: delete one in the middle (mark E5, free its chain), then a bigger file reuses the gap and continues behind
        name, _ = fs.listing()[2]
        for i, o, e in fs.entries():
            if bytes(e[0:11]) == mk.name83("one.bin"):
                for c in fs.chain(struct.unpack_from("<H", e, 26)[0]):
                    fs.put(c, 0)
                fs.img[o] = 0xE5
        fs.add("frag.dat", pat(5000, 9), 0)
        want["FRAG.DAT"] = pat(5000, 9)
        del want["ONE.BIN"]
        b, got = reader(bytes(fs.img))
        check(got == want, "K2 %d KB: after a delete, the gap is reused" % kb)
        check(len(fs.chain(struct.unpack_from("<H", [e for _, _, e in fs.entries() if bytes(e[0:11]) == mk.name83("frag.dat")][0], 26)[0])) == 5, "K2 %d KB: 5000 bytes = 5 clusters" % kb)

# K3
fs = mk.Fat12(bytearray(mk.blank(360)))
snap = bytes(fs.img)
def refuses(fn, text):
    try:
        fn()
    except ValueError as e:
        return text in str(e)
    return False
for bad in ("toolongname.txt", "a.toolong", "", "a b.txt", "a.b.c", ".x", "ä.txt", "a*.b"):
    check(refuses(lambda: mk.name83(bad), "8.3"), "K3 name %r refused" % bad)
check(mk.name83("a/b/Name.Ext") == b"NAME    EXT", "K3 path stripped, upper-cased")
fs.add("dup.txt", b"x", 0)
snap = bytes(fs.img)
check(refuses(lambda: fs.add("DUP.TXT", b"y", 0), "exists") and bytes(fs.img) == snap, "K3 duplicate refused, image untouched")
free = sum(1 for c in range(2, fs.nclus + 2) if fs.get(c) == 0)
check(refuses(lambda: fs.add("huge.bin", bytes((free + 1) * 1024), 0), "disk full") and bytes(fs.img) == snap, "K3 disk full refused, image untouched")
fs.add("fill.bin", bytes(free * 1024 - 1024), 0)
check(all(fs.get(c) != 0 for c in range(2, fs.nclus + 2)) and refuses(lambda: fs.add("one.x", b"z", 0), "disk full"), "K3 full disk takes nothing more")
fs2 = mk.Fat12(bytearray(mk.blank(360)))
for i in range(112):
    fs2.add("f%d.x" % i, b"", 0)
check(refuses(lambda: fs2.add("one_more.x", b"", 0), "root directory full"), "K3 root full refused")
check(len(reader(bytes(fs2.img))[1]) == 112, "K3 112 entries read back")
try:
    mk.Fat12(bytearray(b"\x00" * 368640))
    check(False, "K3 not an MSX-DOS image")
except ValueError:
    check(True, "K3 not an MSX-DOS image refused")
try:
    mk.Fat12(bytearray(mk.blank(360)[:-512]))
    check(False, "K3 truncated image")
except ValueError:
    check(True, "K3 truncated image refused")

# K4
def run(*a):
    return subprocess.run([sys.executable, "-I", TOOL] + list(a), capture_output=True, text=True)
with tempfile.TemporaryDirectory() as d:
    out = os.path.join(d, "b.dsk")
    r = run("blank", "--size", "720", out)
    check(r.returncode == 0 and zlib.crc32(open(out, "rb").read()) == CRC[720], "K4 blank --size 720")
    check(run("blank", "--size", "500", out).returncode != 0, "K4 blank --size 500 refused")
    src = os.path.join(d, "hello.txt")
    open(src, "wb").write(b"hello MSX\r\n")
    r = run("add", out, src)
    check(r.returncode == 0 and reader(open(out, "rb").read())[1] == {"HELLO.TXT": b"hello MSX\r\n"}, "K4 add")
    r = run("ls", out)
    check(r.returncode == 0 and "HELLO.TXT" in r.stdout and "11" in r.stdout, "K4 ls")
    before = open(out, "rb").read()
    r = run("add", out, src)
    check(r.returncode == 1 and "exists" in r.stderr and open(out, "rb").read() == before and not os.path.exists(out + ".tmp"), "K4 duplicate: exit 1, image untouched")
    check(run("add", out, os.path.join(d, "missing.bin")).returncode == 1, "K4 missing file: exit 1")

print("FAILED: %d" % fails if fails else "mkdsk: all ok")
sys.exit(1 if fails else 0)
