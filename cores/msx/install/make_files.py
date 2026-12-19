#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Record 8 of a core's .cor (docs/specs/msx-architecture.md 4.3): the files the core installs into its folder on the stick.

  python3 -I cores/<core id>/install/make_files.py <core id> <out dir>      stage the files of core `msx` or `msx2` in <out dir>; give <out dir> to cor_pack.py --files

core.toml `install_stage = "install/make_files.py"` (core-example's install key): tools/pack_core.sh runs it from the repository's root with <out dir> =
build/<id>/files. cores/msx2/install/ holds a copy (cores/msx/app/tools/make_variant.py): a core names only a script in its own folder. Both copies read
the master's tree, cores/msx/app/ (msx2 has no data and no tools of its own).

  roms/<name>        the C-BIOS ROMs the machines of the core's bitstream name (mkmachines.py --cbios: the table's own references, not a list kept here), taken from the
                     vendored tree (cores/msx/app/data/msx_mister/tools/CreateMSXpack/ROM/cbios; the pack writer looks each one up by name and SHA1 and takes it by name)
  vampier.db         the mapper database (msxapp.cc reads <core folder>/vampier.db)
  NOTICE, ESE-NOTICE, CBIOS-LICENSE   the notices of the data (cores/msx/app/data)

The base writes a file only when it is missing (cor_pack.py: FILES_MAX 256 KiB a file), so a changed C-BIOS or database ships with --files-old (WP9b).
"""
import hashlib
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
MASTER = os.path.join(HERE, "..", "..", "msx", "app")    # cores/<id>/install/ -> cores/msx/app/, the same from cores/msx2/install/
DATA = os.path.join(MASTER, "data")
CBIOS = os.path.join(DATA, "msx_mister", "tools", "CreateMSXpack", "ROM", "cbios")
DB = os.path.join(DATA, "msx_mister", "tools", "CreateCRC", "vampier.db")
NOTICES = ("NOTICE", "ESE-NOTICE", "CBIOS-LICENSE")
BITSTREAM = {"msx": "1", "msx2": "2"}
FILES_MAX = 256 * 1024


def cbios_files(core):
    out = subprocess.run([sys.executable, "-I", os.path.join(MASTER, "tools", "mkmachines.py"), "--cbios"], check=True, capture_output=True, text=True).stdout
    names = sorted({line.split(" ", 1)[1] for line in out.splitlines() if line.split(" ", 1)[0] == BITSTREAM[core]})
    if not names:
        sys.exit("make_files: the table names no C-BIOS ROM for core %s" % core)
    return names


def stage(core, out):
    if core not in BITSTREAM:
        sys.exit("make_files: core id msx or msx2")
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(os.path.join(out, "roms"))
    files = [(os.path.join(CBIOS, n), os.path.join("roms", n)) for n in cbios_files(core)]
    files.append((DB, "vampier.db"))
    files += [(os.path.join(DATA, n), n) for n in NOTICES]
    for src, rel in files:
        if not os.path.isfile(src):
            sys.exit("make_files: %s is not in the tree" % src)
        if os.path.getsize(src) > FILES_MAX:
            sys.exit("make_files: %s is over %d bytes (record 8)" % (src, FILES_MAX))
        shutil.copyfile(src, os.path.join(out, rel))
    return [rel for _, rel in files]


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    names = stage(sys.argv[1], sys.argv[2])
    total = sum(os.path.getsize(os.path.join(sys.argv[2], n)) for n in names)
    print("make_files: %s: %d files, %d bytes in %s" % (sys.argv[1], len(names), total, sys.argv[2]))


if __name__ == "__main__":
    main()
