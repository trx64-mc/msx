#!/usr/bin/env python3
"""Write cores/msx/app/data/NOTICE and ESE-NOTICE from the vendored files (the licence texts are cut out of the files that carry them,
never typed). `make_notice.py` writes; `make_notice.py --check` fails if the two files on disk differ from what the vendored tree gives.
The groups and licences are the table of docs/specs/msx-architecture.md 1.1 as read from each file's header in WP1."""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.dirname(os.path.dirname(HERE))
RTL = os.path.join(CORE, "vendor/msx_mister/rtl")
DATA = os.path.join(CORE, "app/data")
COMMIT = "0aac8a51d36db9fb8ea3cf8cafa68131946982bb"


def lines(rel):
    with open(os.path.join(RTL, rel), encoding="utf-8") as f:
        return f.read().split("\n")


def cut(rel, start, end, prefix):
    """the lines from the first match of start to the first match of end (both inclusive), the comment prefix stripped"""
    ls, out, on = lines(rel), [], False
    for ln in ls:
        if not on and re.search(start, ln):
            on = True
        if on:
            out.append(re.sub(prefix, "", ln, count=1).rstrip())
            if re.search(end, ln):
                return out
    raise SystemExit("make_notice: no %r..%r in %s" % (start, end, rel))


def same_terms(files, start, end, prefix):
    """every file of the group carries the same terms as the first; returns that text"""
    ref = cut(files[0], start, end, prefix)
    for f in files[1:]:
        if cut(f, start, end, prefix) != ref:
            raise SystemExit("make_notice: %s differs from %s" % (f, files[0]))
    return ref


T80 = ["peripheral/CPU/" + n for n in ("tv80.sv", "tv80a.sv", "tv80_alu.sv", "tv80_mcode.sv", "tv80_reg.sv")]
VDP18 = ["peripheral/VIDEO/VDP18/vdp18_" + n for n in ("addr_mux", "col_mux", "core", "cpuio", "ctrl", "hor_vert", "pattern", "sprite")]
VDP18 = [f + ".sv" for f in VDP18]
OHNAKA = ["peripheral/VIDEO/VDP/vdp%s.sv" % n for n in ("", "_colordec", "_command", "_graphic123m", "_graphic4567", "_hvcounter", "_interrupt",
                                                          "_ntsc_pal", "_package", "_register", "_spinforam", "_sprite", "_ssg", "_text12")]
ESE_EN = ["msx/msx_slots/mappers/megaram.sv", "peripheral/SOUND/scc_wave.sv", "peripheral/rtc.sv"]


def coverage():
    """every vendored file of the manifest is in exactly one licence group of NOTICE; a file in none (a new one after a bump) turns this red.
    The group 'spdx' holds what NOTICE calls Molekula's and the others whose own header carries SPDX GPL-3.0-or-later; the check reads the header."""
    import fnmatch
    groups = [
        ("ese", OHNAKA + ESE_EN),
        ("t80", T80),
        ("laeuger", ["peripheral/VIDEO/VDP18/*"]),
        ("ikaopll", ["peripheral/SOUND/ikaopll/*"]),
        ("jt49", ["peripheral/SOUND/jt49/*"]),
        ("jt8255", ["peripheral/jt8255.v"]),
        ("tape", ["peripheral/tape.sv"]),
        ("ddram", ["peripheral/ddram.sv"]),
        ("fdc-gpl3only", ["peripheral/FDC/TC8566AF/*", "peripheral/FDC/modem/*"]),
        ("no-header", ["lib/crc32.sv", "peripheral/VIDEO/VDP/vdp_ram.sv", "peripheral/VIDEO/VDP/vdp_access_slots.sv", "peripheral/ps2mouse.sv",
                       "peripheral/kbd.mif", "peripheral/kbd_pc.mif"]),
    ]
    rows = [ln.split(" ", 2)[2] for ln in open(os.path.join(DATA, "MANIFEST.sha256"), encoding="utf-8").read().split("\n") if ln and not ln[0] == "#"]
    pre, bad = "vendor/msx_mister/rtl/", []
    for p in rows:
        if not p.startswith(pre):
            continue
        rel = p[len(pre):]
        hit = [n for n, gl in groups if any(fnmatch.fnmatchcase(rel, g) for g in gl)]
        if len(hit) > 1:
            bad.append("%s is in several groups: %s" % (rel, hit))
        elif not hit:
            text = open(os.path.join(CORE, p), encoding="utf-8", errors="replace").read(4000)
            if "SPDX-License-Identifier: GPL-3.0-or-later" not in text:
                bad.append("%s is in no licence group of make_notice.py and has no SPDX GPL-3.0-or-later header" % rel)
        elif hit[0] == "fdc-gpl3only":
            if "SPDX-License-Identifier: GPL-3.0-only" not in open(os.path.join(CORE, p), encoding="utf-8").read(4000):
                bad.append("%s: not GPL-3.0-only any more" % rel)
    if bad:
        raise SystemExit("make_notice: licence coverage RED:\n  " + "\n  ".join(bad))


def block(title, ls):
    return ["", "-" * 78, title, "-" * 78] + ls + [""]


def ese():
    jp_en = same_terms(OHNAKA, r"^//  本ソフトウェア", r"POSSIBILITY OF SUCH DAMAGE", r"^// {0,2}")
    en = same_terms(ESE_EN, r"^// Redistribution and use of this source code", r"ADVISED OF THE POSSIBILITY OF SUCH DAMAGE", r"^// ?")
    o = ["ESE terms of use (carried by 17 vendored files)", "=" * 50, "",
         "These are the terms in the headers of the files below, reproduced from them. Both texts forbid sale and any commercial",
         "product or activity without specific prior written permission of the copyright holder; a .cor that holds these parts may",
         "therefore not be sold or used commercially without that permission (LICENSING.md). Decision Q1 of docs/specs/msx.md: the ESE parts",
         "are taken, with this notice.", "",
         "A. Kunihiko Ohnaka's ESE-VDP (Copyright (C) 2000-2006; rtl/peripheral/VIDEO/VDP/):"]
    o += ["   " + f for f in OHNAKA]
    groups = {}
    for f in OHNAKA:
        ls = lines(f)
        k = next(i for i, ln in enumerate(ls) if "Copyright (C)" in ln)
        groups.setdefault((re.sub(r"^//\s*", "", ls[k]).rstrip(), re.sub(r"^//\s*", "", ls[k + 1]).rstrip()), []).append(f)
    o += ["", "The copyright notices as the files state them:"]
    for (c1, c2), fl in sorted(groups.items()):
        o += ["   " + c1, "   " + c2, "      in: " + ", ".join(os.path.basename(x) for x in fl)]
    o += ["", "The Japanese text is the formal document; the English translation is for reference only (as the files say).", ""] + jp_en
    o += ["", "", "B. The same terms in the English wording of the files that carry only that:",
          "   msx/msx_slots/mappers/megaram.sv  Copyright (c) 2006 Kazuhiro Tsujikawa (ESE Artists' factory)",
          "   peripheral/SOUND/scc_wave.sv      Copyright (c) 2006 Kazuhiro Tsujikawa (ESE Artists' factory)",
          "   peripheral/rtc.sv                 Copyright (c) 2008 Takayuki Hara",
          "   (each file also has the line 'All rights reserved.' after its copyright line)", ""] + en
    return "\n".join(o) + "\n"


def notice():
    t80 = same_terms(T80, r"^// All rights reserved", r"POSSIBILITY OF SUCH DAMAGE", r"^// ?")
    lae = same_terms(VDP18, r"^// All rights reserved", r"POSSIBILITY OF SUCH DAMAGE", r"^// ?")
    with open(os.path.join(RTL, "peripheral/SOUND/ikaopll/LICENSE"), encoding="utf-8") as f:
        ika = f.read().rstrip().split("\n")
    jt49 = cut("peripheral/SOUND/jt49/hdl/jt49.v", r"This file is part of JT49", r"Author: Jose Tejada", r"^\s*(/\*)?\s{0,2}")
    jt8255 = cut("peripheral/jt8255.v", r"This file is part of JT8255", r"Date: 28-3-2021", r"^\s*(/\*)?\s{0,2}")
    with open(os.path.join(DATA, "CBIOS-LICENSE"), encoding="utf-8") as f:
        cb = f.read().rstrip().split("\n")
    o = """NOTICE: the third-party code and data in the MSX core of TRX64U MultiCore
========================================================================

This core is built on MiSTer-devel/MSX_MiSTer (https://github.com/MiSTer-devel/MSX_MiSTer), commit
%s, by Molekula and the authors named below. The files are vendored byte for byte
(cores/msx/vendor/msx_mister/ for the RTL, cores/msx/app/data/msx_mister/ for the data); app/data/MANIFEST.sha256 lists every file with its
SHA-256 and the commit, and app/tools/vendor_msx_mister.py proves the tree equals the commit. The repository's own LICENSE (GPL-3.0) is
app/data/msx_mister/LICENSE. This tree is MSX_MiSTer's combination: its GPL-licensed and ESE-licensed files are built into one bitstream there too.
The ESE terms forbid commercial use; GPL-3.0 section 10 forbids further restrictions and section 12 says a work that cannot meet the GPL and another
obligation at once may not be conveyed. Decided 2026-12-18: this core is distributed as upstream (MiSTer) distributes it, free and non-commercial, the conflict stated openly here; no author is contacted, and a part is removed if its author objects (D4). This file is not legal advice. The licence of each file is the one in its own header; a header IS the licence text, this list only groups them.

Files and their licences (rtl/ = vendor/msx_mister/rtl/)
--------------------------------------------------------
Molekula's machine, slots, mappers, devices, nvram, memory_upload, FDD, WD279x, keyboard, flash, uart_rx,
  msx_system, package, ... (everything with a "Copyright (c) ... Molekula" header and SPDX GPL-3.0-or-later; 85 files)
                                                         GPL-3.0-or-later
Floppy: peripheral/FDC/TC8566AF/*, peripheral/FDC/modem/* (12 files; ports of PC88_MiSTer / X68000_MiSTer VHDL; sftfrac.sv is a port of
  GPL-2.0-or-later code by Yoshiaki Okuyama, used under GPL-3.0)
                                                         GPL-3.0-only (SPDX in each file)
peripheral/tape.sv (MSX CAS Player, Copyright (C) 2022 molekula)   GPL-2.0-or-later (its header)
peripheral/ddram.sv (Copyright (c) 2017 Sorgelig)                   GPL-3.0-or-later (its header)
peripheral/SOUND/jt49/ (Jose Tejada Gomez, JT49)                     GPL-3.0-or-later (its headers and LICENSE)
peripheral/jt8255.v (Jose Tejada Gomez, JT8255)                      MIT (its header; text below)
peripheral/CPU/tv80*.sv (5 files; Daniel Wallner's T80 as ported to TV80; the core is TV80a)
                                                         Daniel Wallner's T80 licence, BSD-style, text below.
                                                         tv80n.sv (Guy Hutchison, MIT) is not vendored.
peripheral/VIDEO/VDP18/ (Arnim Laeuger, TMS9918 core)                BSD-style, text below (8 files carry it)
peripheral/SOUND/ikaopll/ (Raki, IKAOPLL)                            BSD-2-Clause (its LICENSE, below)
ESE parts, 17 files: peripheral/VIDEO/VDP/ (14 files, Kunihiko Ohnaka), msx/msx_slots/mappers/megaram.sv and peripheral/SOUND/scc_wave.sv
  (Kazuhiro Tsujikawa), peripheral/rtc.sv (Takayuki Hara)
                                                         the ESE terms in ESE-NOTICE: NO SALE, NO COMMERCIAL USE without written permission
C-BIOS 0.34 ROMs (app/data/msx_mister/tools/CreateMSXpack/ROM/cbios/, 19 files)   BSD-2-Clause style, text below
tools/CreateMSXpack/ (machine XMLs, createComp.py, createDev.py, tools.py, *.json) and tools/CreateCRC/ (createDB.py, romtypes.json, mappersOverride.txt)
                                                         Molekula / MiSTer-devel, repository LICENSE (GPL-3.0); no header of their own
tools/CreateCRC/vampier.db                                 no licence found for the data (see below)

Files without a licence text of their own
-----------------------------------------
rtl/lib/crc32.sv, rtl/peripheral/VIDEO/VDP/vdp_ram.sv: no header; read as the repository's GPL-3.0-or-later.
rtl/peripheral/VIDEO/VDP18/vdp18_clk_gen.sv, vdp18_pack-p.sv: no header; vdp18_col_pack-p.sv has only "Copyright (c) 2006, Arnim Laeuger" and
  "All rights reserved". All three are read as part of Arnim Laeuger's TMS9918 core (BSD-style text below): the VHDL originals say so (vdp18_clk_gen.vhd carries the full
  text; vdp18_pack-p.vhd and vdp18_col_pack-p.vhd only the copyright line; read by the reviewer in TI-99_4A_MiSTer), the SystemVerilog files do not.
rtl/peripheral/SOUND/ikaopll/src/ (9 files): no header; the directory's LICENSE (BSD-2-Clause, Raki) applies.
rtl/peripheral/ps2mouse.sv: its header says "after MSX-old_MiSTer ps2mouse.v" (MiSTer-devel/MSX-old_MiSTer, rtl/peripheral/ps2mouse.v, by Sorgelig
  per git history, repository commit 2b093a7f). Neither file has a header. That repository's MSX.sv (Sorgelig) states GPL-2.0-or-later; read
  ps2mouse.sv as GPL-2.0-or-later (which combines under GPL-3.0). The reading is ours.
rtl/peripheral/VIDEO/VDP/vdp_access_slots.sv: no header. Its author is Molekula (upstream commits 2e648963, 91299361), as of the other files
  whose SPDX line says GPL-3.0-or-later. It models the VRAM access timing "after openMSX" (VDPAccessSlots.cc, VDPCmdEngine.cc, VDP.cc). Its slot
  tables are generated by upstream's rtl/peripheral/VIDEO/VDP/gen_access_slots.py from the cycle lists of openMSX's VDPAccessSlots.cc, which are
  measurements of a real V9938; the arbiter and token logic around them is Molekula's own. openMSX declares itself GPL-2.0-only (README: GPL,
  copy in doc/GPL.txt, version 2); 44 of Molekula's SPDX GPL-3.0-or-later files cite openMSX as their model. No openMSX source text is in this
  file as far as read. Read as GPL-3.0-or-later like the repository's other files; the question for a header goes to MSX_MiSTer upstream
  (needs Alex's OK). Open, and it does not change the combination.
rtl/peripheral/kbd.mif, kbd_pc.mif: keyboard tables generated by upstream's CreateKeyMap (no ROM content); read as the repository's GPL-3.0-or-later.
rtl/peripheral/SOUND/jt49/hdl/jt49.yaml: a description file of JT49; part of JT49 (GPL-3.0-or-later).

Data
----
tools/CreateCRC/vampier.db (65,208 bytes): a ROM identification database taken from MSX_MiSTer as it is tracked there. No licence for the data
  was found. The dump it was made from holds personal data and is not in the repository (tools/CreateCRC/README.md there). It is removed on request
  of the author (decision D4 of docs/specs/msx.md).
No other ROM, disk image or firmware image is in this tree. The 19 C-BIOS ROMs are the only ROM files; every other .rom/.bin/.dsk/.cas/.mx1/.mx2/.rbf
of MSX_MiSTer is left out (app/tools/vendor_msx_mister.py refuses them).
What a .cor of this core carries of these data: record 8, the files the core installs into its folder on the stick when they are missing
(app/tools/make_files.py): roms/ with the C-BIOS ROMs its bitstream's machines name (msx: 6, msx2: 13), vampier.db, and beside them this NOTICE,
ESE-NOTICE and CBIOS-LICENSE (the C-BIOS licence text goes with every copy of the ROMs, as its clause 2 asks). No other ROM is in a .cor.

Left out of the vendored copy
-----------------------------
sys/ (MiSTer framework), MSX.sv and the Quartus files, pll, sdram.sv, bram.vhd, led_overlay, midi_port, spi_divmmc, every *.qip and test bench;
jt51, opl4 and the OPM, YM2148, MIDI, OCM, S1990, turbo R PCM/pause, system timer devices and the mfrsd, yamanooto, ocm_ipl, turbor_fdc, dram,
eseRam mappers (out of scope, decision Q2; they are replaced by stubs of ours); tv80n.sv; ocm_iplrom.rom and every other ROM.

Changed copies
--------------
@@CHANGED@@

Derived from vendored code in the app (WP-R3)
---------------------------------------------
app/lib/msxkbd.cc: the state machine that types a character (the machine's table, held together, modifiers leading and trailing the key) is derived
  from peripheral/keyboard.sv (GPL-3.0-or-later, Copyright (c) 2024 Molekula); rtl/own/keyboard.sv, its replacement in the gateware, is listed below.

""" % COMMIT
    o = o.replace("@@CHANGED@@", changed_copies())
    o = o.rstrip("\n").split("\n")
    o += block("Daniel Wallner's T80 licence (peripheral/CPU/tv80.sv, tv80a.sv, tv80_alu.sv, tv80_mcode.sv, tv80_reg.sv)",
               ["Copyright (c) 2001-2002 Daniel Wallner (jesus@opencores.org)", ""] + t80)
    o += block("Arnim Laeuger's licence (peripheral/VIDEO/VDP18/vdp18_*.sv)", ["Copyright (c) 2006, Arnim Laeuger (arnim.laeuger@gmx.net)", ""] + lae)
    o += block("IKAOPLL (peripheral/SOUND/ikaopll/LICENSE)", ika)
    o += block("JT8255 (peripheral/jt8255.v): the file gives the MIT licence by name and by link; the standard text follows, added by us",
               jt8255 + ["", "MIT License", "", "(copyright holder: the author named above; the file gives no year and no copyright line)", "",
                         "Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated",
                         "documentation files (the \"Software\"), to deal in the Software without restriction, including without limitation the",
                         "rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit",
                         "persons to whom the Software is furnished to do so, subject to the following conditions:", "",
                         "The above copyright notice and this permission notice shall be included in all copies or substantial portions of the",
                         "Software.", "",
                         "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE",
                         "WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR",
                         "COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR",
                         "OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE."])
    o += block("JT49 (peripheral/SOUND/jt49/hdl/jt49.v header; the full GPL-3.0 is in jt49/LICENSE and msx_mister/LICENSE)", jt49)
    o += block("C-BIOS 0.34 (app/data/CBIOS-LICENSE: doc/cbios.txt of https://github.com/cbios/cbios, tag v0.34, commit "
               "dc19880fe699ba3047a5ce55e1909c263e7766dc; MSX_MiSTer ships the ROMs without a licence file)", cb)
    o += ["", "The ESE terms are in ESE-NOTICE."]
    return "\n".join(o) + "\n"



def changed_copies():
    """one entry per modified copy (cores/msx/rtl/msx_package.sv and rtl/patched/*.sv, *.v): read from the copy and its .diff, never typed here. The text
    is the copy's own first line, the modification notice (GPL-3.0 section 5(a), or Wallner's licence for the tv80 files, BSD-2-Clause for IKAOPLL): `// Modified <date> for TRX64U-MC-MSX (GPL-3.0 section 5(a)): <what>; see <x>.diff`"""
    import glob
    rtl = os.path.join(CORE, "rtl")
    copies = sorted([os.path.join(rtl, "msx_package.sv")] + glob.glob(os.path.join(rtl, "patched", "*.sv")) + glob.glob(os.path.join(rtl, "patched", "*.v")), key=lambda p: os.path.basename(p))
    out = ["%d copies of vendored files are changed. Each is a file of ours in cores/msx/rtl/ with its .diff (applied to the vendored original, which stays" % len(copies),
           "unchanged, it gives the copy byte for byte: app/tests/test_vendor.cc checks it). The first line of each copy is its modification notice (GPL-3.0 section 5(a) for the GPL copies),",
           "with the date; the diff carries it. Each copy keeps the licence of its original.", ""]
    pat = re.compile(r"^// Modified (\d{4}-\d\d-\d\d) for TRX64U-MC-MSX \((?:GPL-3\.0 section 5\(a\)|modification notice, Wallner's licence|modification notice, BSD-2-Clause licence of IKAOPLL)\): (.+); see (\S+)\.diff$")
    for c in copies:
        txt = open(c, encoding="utf-8").read()
        m = pat.match(txt.split("\n", 1)[0])
        if not m:
            raise SystemExit("make_notice: %s has no modification notice as its first line" % c)
        if m.group(3) != os.path.basename(c):
            raise SystemExit("make_notice: the notice of %s names %s.diff" % (c, m.group(3)))
        with open(c + ".diff", encoding="utf-8") as f:
            orig = f.readline().rstrip("\n")
        if not orig.startswith("--- a/"):
            raise SystemExit("make_notice: %s.diff has no '--- a/<path>' line" % c)
        lic = "GPL-3.0-only" if "SPDX-License-Identifier: GPL-3.0-only" in txt else "Wallner's T80 licence" if "Daniel Wallner" in txt else "BSD-2-Clause (IKAOPLL)" if "IKAOPLL" in os.path.basename(c) else "GPL-3.0-or-later"
        out.append("%s  <-  vendor rtl/%s" % (os.path.relpath(c, CORE), orig[len("--- a/"):]))
        out.append("    %s, %s, %s; diff: %s.diff" % (m.group(2), m.group(1), lic, os.path.relpath(c, CORE)))
    own = sorted(glob.glob(os.path.join(rtl, "own", "*.sv")), key=lambda p: os.path.basename(p))
    if own:
        out += ["", "%d files of ours replace a vendored module. The vendored file stays unchanged in vendor/ and is not compiled; the file of ours has its own header and licence:" % len(own), ""]
        for c in own:
            txt = open(c, encoding="utf-8").read()
            m2 = re.search(r"^// Replaces vendor rtl/(\S+) ", txt, re.M)
            if not m2:
                raise SystemExit("make_notice: %s has no '// Replaces vendor rtl/<file> ' line" % c)
            lic = "GPL-3.0-only" if "SPDX-License-Identifier: GPL-3.0-only" in txt else "GPL-3.0-or-later"
            out.append("%s  replaces  vendor rtl/%s  (%s)" % (os.path.relpath(c, CORE), m2.group(1), lic))
    return "\n".join(out) + "\n"

def main():
    coverage()
    want = {"NOTICE": notice(), "ESE-NOTICE": ese()}
    bad = 0
    for n, text in want.items():
        p = os.path.join(DATA, n)
        if "--check" in sys.argv:
            have = open(p, encoding="utf-8").read() if os.path.exists(p) else None
            if have != text:
                print("make_notice: %s is not what the vendored files give" % n); bad += 1
        else:
            with open(p, "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
    if bad:
        sys.exit(1)
    print("make_notice: %s" % ("ok" if "--check" in sys.argv else "written"))


if __name__ == "__main__":
    main()
