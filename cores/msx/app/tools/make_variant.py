#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""make_variant.py: generates cores/msx2/ (the MSX2/MSX2+ bitstream's core folder) from cores/msx/ (WP-V, docs/specs/msx-architecture.md 9.4).

  python3 -I cores/msx/app/tools/make_variant.py [msx2] --write        regenerate cores/msx2/ (the folder is emptied first)
  python3 -I cores/msx/app/tools/make_variant.py [msx2] --check        exit 1 unless cores/msx2/ is exactly what --write would make
  python3 -I cores/msx/app/tools/make_variant.py [msx2] --out DIR      write the tree to DIR instead
  python3 -I cores/msx/app/tools/make_variant.py [msx2] --rtl          the variant's `rtl` list, one entry per line (sim/lint.sh, sim/machine/)
  python3 -I cores/msx/app/tools/make_variant.py [msx2] --defs         the variant's `defs` (core.toml, TRX_DEFS)
  python3 -I cores/msx/app/tools/make_variant.py [msx2] --table        the variant table as JSON
  --root DIR   the repository root (default: this file's);   --src DIR   the master core folder under it (default cores/msx)

What is generated is driven by cores/msx/core.toml's `rtl` list, not by a file list of this script: whatever the other blocks add to that
list (rtl/own/*, rtl/patched/*, vendor files) is copied. The table VARIANTS below holds only what MSX2/MSX2+ does differently:
  identity     id, name, short (= the four ID characters), VARIANT, folder, store: layer2_<id>.v, core.toml, the app's three TOMLs, ue2emu.toml;
  defs         core.toml `defs` = the master's, minus defs_drop, plus defs_add (N_OPLL = 1 by MSX_V_OPLL1; N_TC8566AF stays 1: both disk faces; NO_NET, L3);
  features     core.toml `features` (the host blocks, tools/build_core.tcl) instead of the master's, when the table names it (msx2: "none", N6); never empty;
  rtl          1. the master's idle stubs of the devices MSX1 lacks (stub_drop, rtl/stub/msx1/*) go; the real modules come back (restored by module
                  name from the files of the master: rtl/patched/ first, then vendor/);
               2. the modules in `replace` (dev_tms) lose their real file; the stub dir (stub_add, rtl/stub/msx2/*) supplies them;
               3. the files in `pin` are added (the TC face) and never pruned;
               4. closure: the files the instantiations and package references of the layer2 and of msx_top reach are the list. A module that is
                  used and defined in no entry is taken from the master's files; an entry nothing reaches is dropped (sim/lint.sh asserts the
                  same of the master: every file of the list is elaborated). Every addition and every drop is printed.
Nothing is generated that the variant does not compile or pack: no measure/, no sim/, no vendored-tree test, no app/tools, no app/tests.
install/ is copied as it is: core.toml install_stage (record 8 of the .cor) may name only a script of the core's own folder (tools/trx64cfg.py).
"""
import argparse
import fnmatch
import json
import os
import re
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))

VARIANTS = {
    "msx2": {
        "id": "msx2",
        "name": "MSX2",                    # core.toml name, desc.toml name/title/short_title (its first word replaces the master's name)
        "short": "MSX2",                   # core.toml short and the four ID characters: "MSX2" = 32'h3258534D, byte 0 first (msx_regs.v ID)
        "variant": 2,                      # layer2's VARIANT literal: 1 MSX1, 2 MSX2/2+ (the app learns its bitstream from the variant register)
        "folder": "msx2",                  # desc.toml [core] folder: the core's folder on the stick (saves/, roms/)
        "store": "MSX2 Settings",          # desc.toml [core] store: the settings store's name
        "defs_drop": ["MSX_V_NO_TC", "MSX_V_VRAM16"],   # the master's MSX1 set has no TC8566AF and a VRAM of 16 KiB (N7: msx2 has 128 KiB)
        "defs_add": ["MSX_V_OPLL1", "NO_NET"],   # N_OPLL = 1 (rtl/msx_package.sv); NO_NET = L3, no wired Ethernet in the host (blocks/host/top.v; the WiFi UART stays)
        "features": "none",                # N6, no JTAG debug master: tools/build_core.tcl defines NO_JTAG_DBG for a `features` without jtag; an empty one is the default jtag
        "stub_drop": "rtl/stub/msx1/*",    # entries of the master's list that are idle stubs of what MSX1 lacks: the real devices return
        "replace": ["dev_tms"],            # modules whose real file goes: MSX2/2+ has the V99, no TMS99xx
        "stub_add": "rtl/stub/msx2/*.sv",  # files of the master that supply them (an idle stub with the ports and the idle values)
        "pin": ["rtl/own/msx_tcface.sv"],  # added whether or not anything reaches it, and never pruned (WP-R4b, N4 TC, N5): MSX2/2+ only
        "app_copy": ["app/lib/*", "app/*.toml", "app/data/NOTICE", "app/data/*-NOTICE", "app/data/*-LICENSE",
                     "app/data/msx_mister/LICENSE", "logo/icon.rgb565"],
        "root_copy": ["*.xdc", "build.tcl", "stage.toml", "rtl/gen/*", "install/*.py"],   # install/: core.toml install_stage names a script of the core's own folder
    },
}

TOP = "msx_top"                   # the shell the machine hangs under
LAYER2 = "layer2_msx.v"           # the module of the host's contract; it is not in the `rtl` list (tools/build_core.sh stages it as layer2)


class Fail(Exception):
    pass


# ---------------------------------------------------------------- reading
def toml_load(path):
    with open(path, "rb") as f:
        raw = f.read()
    try:
        import tomllib
        return tomllib.loads(raw.decode("utf-8"))
    except ImportError:                     # Python < 3.11 (the CI image has 3.10)
        pass
    # this repository's root, beside the script (not the root --root names: a test's temporary root has neither tools/ nor .sdk/)
    repo = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "..")
    # the pinned SDK's TOML subset reader (descrec.py: [table], [[array.of.tables]], inline tables, multi-line arrays: what desc.toml, gateware.toml and sdk.toml use),
    # where tools/sdk_pin.py --fetch unpacked it (.sdk/trx64-sdk-<sdk_version of sdk.pin>/); CI's lint lane fetches it before the host tests
    m = re.search(r"^sdk_version=(\S+)$", read(os.path.join(repo, "sdk.pin")).decode("utf-8"), re.M) if os.path.exists(os.path.join(repo, "sdk.pin")) else None
    sdk_tools = os.path.join(repo, ".sdk", "trx64-sdk-" + m.group(1), "tools") if m else ""
    if sdk_tools and os.path.exists(os.path.join(sdk_tools, "descrec.py")):
        sys.path.insert(0, sdk_tools)
        import descrec
        return descrec.toml_loads(raw.decode("utf-8"))
    # else the repository's own reader: [table] and key = value only (enough for core.toml, not for the app's TOML files)
    sys.path.insert(0, os.path.join(repo, "tools"))
    import trx64cfg
    return trx64cfg.toml_load(path)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def strip_code(text, defs=frozenset()):
    """SystemVerilog text without comments, string literals and the branches `ifdef/`ifndef/`elsif/`else leave out under `defs`."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    text = re.sub(r'"(?:[^"\\\n]|\\.)*"', '""', text)
    out, stack = [], []                 # stack: [this branch live, some branch of this ifdef already taken, enclosing live]
    for ln in text.split("\n"):
        m = re.match(r"\s*`(ifdef|ifndef|elsif|else|endif)\b\s*(\w+)?", ln)
        if not m:
            if all(fr[0] for fr in stack):
                out.append(ln)
            continue
        d, name = m.group(1), m.group(2)
        if d in ("ifdef", "ifndef"):
            live = (name in defs) == (d == "ifdef")
            stack.append([live, live])
        elif d == "elsif" and stack:
            live = (name in defs) and not stack[-1][1]
            stack[-1] = [live, stack[-1][1] or live]
        elif d == "else" and stack:
            stack[-1] = [not stack[-1][1], True]
        elif d == "endif" and stack:
            stack.pop()
    return "\n".join(out)


DEF_RE = re.compile(r"^\s*(?:extern\s+)?(?:macromodule|module|package|interface)\s+(?:automatic\s+|static\s+)?(\w+)", re.M)
PKG_RE = re.compile(r"^\s*(?:package|interface)\s+(?:automatic\s+|static\s+)?(\w+)", re.M)


def defines(text, defs=frozenset()):
    return DEF_RE.findall(strip_code(text, defs))


def package_names(text, defs=frozenset()):
    return PKG_RE.findall(strip_code(text, defs))


def references(text, names, own, defs=frozenset()):
    """The names of `names` this text instantiates, imports or uses as an interface (not `own`: what it defines itself)."""
    if not names:
        return set()
    alt = "|".join(sorted((re.escape(n) for n in names), key=len, reverse=True))
    t = strip_code(text, defs)
    pre = r"(?<![.\w$`])"
    pats = [
        pre + r"(" + alt + r")\s*#\s*\(",                                # M #(...) i (
        pre + r"(" + alt + r")\s+\w+\s*(?:\[[^\]]*\]\s*)*\(",           # M i ( / M i[3:0] (
        pre + r"(" + alt + r")\s*::",                                    # P::x, import P::*
        pre + r"(" + alt + r")\s*\.\s*\w+\s+\w+",                        # I.modport port
        pre + r"(" + alt + r")\s+\w+\s*(?:\[[^\]]*\]\s*)*[,);]",        # I port, / I port)
    ]
    found = set()
    for p in pats:
        found.update(m.group(1) for m in re.finditer(p, t))
    return found - set(own)


# ---------------------------------------------------------------- the rtl list
class Index:
    """The files of the master that can define a module, by module name; a file in the current list wins, then rtl/patched/, then the rest."""

    def __init__(self, src, defs):
        self.src = src
        self.defs = frozenset(defs)
        self.by_mod = {}
        self.cache = {}
        pool = []
        for base in ("rtl", "vendor"):
            for d, _, fs in os.walk(os.path.join(src, base)):
                for f in fs:
                    if f.endswith((".sv", ".v")):
                        pool.append(os.path.relpath(os.path.join(d, f), src))
        for rel in sorted(pool):
            for m in self.mods(rel):
                self.by_mod.setdefault(m, []).append(rel)

    def text(self, rel):
        if rel not in self.cache:
            self.cache[rel] = read(os.path.join(self.src, rel)).decode("utf-8", "replace")
        return self.cache[rel]

    def mods(self, rel):
        return defines(self.text(rel), self.defs)

    def pkgs(self, rel):
        return package_names(self.text(rel), self.defs)

    def pick(self, module, current, exclude=()):
        c = [f for f in self.by_mod.get(module, []) if f not in exclude]
        for f in c:
            if f in current:
                return f
        for pref in ("rtl/patched/", "rtl/own/", "rtl/"):
            for f in c:
                if f.startswith(pref) and not f.startswith("rtl/stub/"):
                    return f
        c = [f for f in c if not f.startswith("rtl/stub/")]
        return c[0] if c else None


def reachable(idx, entries, roots):
    """The entries (relative to the master) that the roots reach by instantiation, import or interface use, and the modules used but defined in no entry."""
    defd = {}
    for e in entries:
        for m in idx.mods(e):
            defd.setdefault(m, []).append(e)
    names = set(defd) | set(idx.by_mod)
    seen, todo, missing = set(), list(roots), set()
    while todo:
        f = todo.pop()
        if f in seen:
            continue
        seen.add(f)
        for m in references(idx.text(f), names, idx.mods(f), idx.defs):
            if m in defd:
                todo.extend(defd[m])
            else:
                missing.add(m)
    return seen, missing


def order_packages(idx, pkgs):
    """A package before the packages that import it; ties by path."""
    pkgs = sorted(pkgs)
    name_of = {p: set(idx.pkgs(p)) for p in pkgs}
    allnames = set().union(*name_of.values()) if pkgs else set()
    done, out = set(), []
    while pkgs:
        for p in pkgs:
            need = references(idx.text(p), allnames, name_of[p], idx.defs)
            if all(any(n in name_of[q] for q in done) for n in need):
                out.append(p)
                done.add(p)
                pkgs.remove(p)
                break
        else:
            raise Fail("packages that import each other: %s" % " ".join(pkgs))
    return out


def variant_defs(core, var):
    defs = [d for d in core.get("defs", "").split() if d not in var["defs_drop"]]
    return defs + [d for d in var["defs_add"] if d not in defs]


def derive_rtl(src, core, var, log):
    master = list(core["rtl"])
    idx = Index(src, variant_defs(core, var))
    idx.cache["@layer2"] = read(os.path.join(src, LAYER2)).decode("utf-8", "replace")   # the layer2 is a root: it reaches msx_regs.v, msx_clk.v, ...
    cur, dropped_mods = [], []
    for e in master:
        if fnmatch.fnmatch(e, var["stub_drop"]):
            dropped_mods += idx.mods(e)
            log("rtl: the master's stub %s goes" % e)
        else:
            cur.append(e)
    tops = [e for e in cur if TOP in idx.mods(e)]
    if len(tops) != 1:
        raise Fail("exactly one entry of the master's `rtl` must define %s, found %d" % (TOP, len(tops)))
    top = tops[0]

    def add(f, why):
        if f in cur:
            return
        if idx.pkgs(f):
            cur.insert((cur.index("rtl/msx_package.sv") + 1) if "rtl/msx_package.sv" in cur else 0, f)
        else:
            cur.insert(cur.index(top), f)
        log("rtl: %s added (%s)" % (f, why))

    # 2. the replaced modules: the file that defines one goes whole (one definition per module, sim/lint.sh), the stub dir supplies it
    for m in var["replace"]:
        for e in list(cur):
            if m in idx.mods(e):
                cur.remove(e)
                log("rtl: %s (the real %s) goes" % (e, m))
    stubs = sorted(h for h in (os.path.relpath(os.path.join(d, f), src) for d, _, fs in os.walk(os.path.join(src, "rtl")) for f in fs)
                   if fnmatch.fnmatch(h, var["stub_add"]))
    for m in var["replace"]:
        if not any(m in idx.mods(s) for s in stubs):
            raise Fail("no file matching %s in %s defines %s: the integrator writes it (9.1 row 2)" % (var["stub_add"], src, m))
    anchor = "rtl/patched/msx_system.sv"
    for s in stubs:
        if s not in cur:
            cur.insert(cur.index(anchor) if anchor in cur else cur.index(top), s)
            log("rtl: %s added (stub of %s)" % (s, ", ".join(idx.mods(s))))
    # 3. the pinned files
    pinned = []
    for p in var["pin"]:
        if not os.path.exists(os.path.join(src, p)):
            raise Fail("%s is not in %s: %s cannot be generated without it (9.1 row 9)" % (p, src, var["id"]))
        pinned.append(p)
        if p not in cur:
            own = [i for i, e in enumerate(cur) if e.startswith("rtl/own/")]
            cur.insert(own[-1] + 1 if own else cur.index(top), p)
            log("rtl: %s added (pinned)" % p)
    # 1. the real modules behind the master's stubs, then the closure: what the list uses and does not define is taken from the master's files
    stubdrop = [e for e in master if fnmatch.fnmatch(e, var["stub_drop"])]
    for m in dict.fromkeys(dropped_mods):
        if any(m in idx.mods(e) for e in cur):
            continue
        f = idx.pick(m, cur, exclude=stubdrop)
        if f is None:
            raise Fail("the master's stub of %s has no real module in rtl/ or vendor/" % m)
        add(f, "the real %s, which the master's stub replaces" % m)
    for _ in range(100):
        seen, missing = reachable(idx, cur + ["@layer2"], [top, "@layer2"] + pinned)
        grew = False
        for m in sorted(missing):
            f = idx.pick(m, cur, exclude=stubdrop)
            if f and f not in cur:
                add(f, "defines %s, which the list uses and does not define" % m)
                grew = True
        if not grew:
            break
    else:
        raise Fail("the closure of the rtl list did not settle")
    if missing:
        raise Fail("used but defined in no file of the master's rtl/ or vendor/: %s" % ", ".join(sorted(missing)))
    # 4. prune what nothing reaches (the master's own lint holds its list to the same rule)
    out = []
    for e in cur:
        if e in seen or e in pinned:
            out.append(e)
        else:
            log("rtl: %s dropped (nothing reaches it)" % e)
    return out


# ---------------------------------------------------------------- generated text
def id_word(chars):
    if len(chars) != 4 or not all(0x20 <= ord(c) < 0x7F for c in chars):
        raise Fail("the ID is four printable characters, not %r" % chars)
    b = chars.encode("ascii")                      # byte 0 first: msx_regs.v ID, layer2_msx.v
    return "32'h%02X%02X%02X%02X" % (b[3], b[2], b[1], b[0])


def sub_one(text, pat, repl, what, flags=re.M):
    new, n = re.subn(pat, repl, text, flags=flags)
    if n != 1:
        raise Fail("%s: expected exactly one match of /%s/, found %d (the master's file changed shape: adjust make_variant.py)" % (what, pat, n))
    return new


def toml_section_sub(text, section, key, old, new, what):
    """Replace `key = "old"` (value starting with old) inside [section] (None = top table), exactly once."""
    lines = text.split("\n")
    cur, hit = None, 0
    for i, ln in enumerate(lines):
        m = re.match(r"^\s*\[\[?([\w.]+)\]\]?\s*(#.*)?$", ln)
        if m:
            cur = m.group(1)
            continue
        if cur == section:
            m = re.match(r'^(\s*%s\s*=\s*)"([^"]*)"(.*)$' % re.escape(key), ln)
            if m:
                if not m.group(2).startswith(old):
                    raise Fail("%s: [%s] %s is %r, the table expects it to start with %r" % (what, section, key, m.group(2), old))
                lines[i] = '%s"%s%s"%s' % (m.group(1), new, m.group(2)[len(old):], m.group(3))
                hit += 1
    if hit != 1:
        raise Fail("%s: [%s] %s found %d times" % (what, section, key, hit))
    return "\n".join(lines)


def gen_layer2(text, core, var):
    old_id = id_word(core["short"])
    new_id = id_word(var["short"])
    t = re.sub(r"\blayer2_msx\b", "layer2_" + var["id"], text)
    t = sub_one(t, r"\.ID\(%s\)" % re.escape(old_id), ".ID(%s)" % new_id, "layer2 ID parameter")
    t = sub_one(t, r"(\.ID\(%s\)[^\n]*?)ID \"%s\"" % (re.escape(new_id), re.escape(core["short"])),
                r'\1ID "%s"' % var["short"], "layer2 ID comment on the msx_regs line")
    t = sub_one(t, r"(localparam \[7:0\] VARIANT\s*=\s*8')d\d+;", r"\g<1>d%d;" % var["variant"], "layer2 VARIANT")
    banner = ("// GENERATED by cores/msx/app/tools/make_variant.py from cores/msx/layer2_msx.v for core %s: module layer2_%s, ID \"%s\" (%s), VARIANT %d.\n"
              "// Do not edit: `make_variant.py --check` fails on a changed byte. Every other statement in the comments below describes cores/msx.\n"
              % (var["id"], var["id"], var["short"], new_id, var["variant"]))
    return banner + t


def variant_features(core, var):
    """core.toml `features` of the variant: the table's, else the master's. Empty is refused: tools/build_core.tcl reads it as the default (jtag)."""
    if "features" not in var:
        return core.get("features")
    f = var["features"]
    if not isinstance(f, str) or not f.split():
        raise Fail("the variant table's features for %s is empty: tools/build_core.tcl would build the default (jtag)" % var["id"])
    return f


def gen_core_toml(core, var, rtl):
    defs = variant_defs(core, var)
    feat = variant_features(core, var)
    out = ["# GENERATED by cores/msx/app/tools/make_variant.py from cores/msx/core.toml (WP-V, docs/specs/msx-architecture.md 9.4). Do not edit:",
           "# `make_variant.py --check` fails on a changed byte. Change cores/msx/ or the variant table of the generator.",
           "# MSX2/MSX2+ bitstream: V99, RTC, mapper RAM, S1985, Kanji and Kanji12, rensha, Matsushita; one OPLL; both disk faces (WD2793, TC face).",
           "# From the variant table: features %s; defs = cores/msx's minus %s, plus %s." % (
               json.dumps(feat), " ".join(d for d in var["defs_drop"] if d in core.get("defs", "").split()) or "nothing",
               " ".join(d for d in var["defs_add"] if d not in core.get("defs", "").split()) or "nothing"),
           ""]
    for k, v in core.items():
        if k in ("template", "rtl"):
            continue
        if k == "id":
            v = var["id"]
        elif k == "name":
            v = var["name"]
        elif k == "short":
            v = var["short"]
        elif k == "defs":
            v = " ".join(defs)
        elif k == "features":
            v = feat
        out.append("%-12s = %s" % (k, tom(v)))
    if "features" not in core and feat is not None:
        out.append("%-12s = %s" % ("features", tom(feat)))
    if "defs" not in core:
        out.append("%-12s = %s" % ("defs", tom(" ".join(defs))))
    out.append("rtl          = [")
    out += ['  "%s",' % e for e in rtl]
    out.append("]")
    return "\n".join(out) + "\n"


def tom(v):
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, str):
        return json.dumps(v)
    if isinstance(v, int):
        return str(v)
    if isinstance(v, list) and all(isinstance(x, str) for x in v):
        return "[" + ", ".join(json.dumps(x) for x in v) + "]"
    raise Fail("core.toml: a value the generator does not write: %r" % (v,))


def gen_app_text(rel, text, core, var):
    t = text
    n, s, i = core["name"], var["name"], var["id"]
    if rel == "app/desc.toml":
        t = toml_section_sub(t, "core", "id", core["short"], var["short"], rel)
        t = toml_section_sub(t, "core", "name", n, s, rel)
        t = toml_section_sub(t, "core", "title", n, s, rel)
        t = toml_section_sub(t, "core", "short_title", n, s, rel)
        t = toml_section_sub(t, "core", "folder", core["id"], i, rel)
        t = toml_section_sub(t, "core", "store", n, s, rel)
        t = "# GENERATED by cores/msx/app/tools/make_variant.py: identity of core %s. Do not edit; the app is cores/msx/app/.\n" % i + t
    elif rel == "app/gateware.toml":
        t = toml_section_sub(t, "identity", "id", core["short"], var["short"], rel)
        t = "# GENERATED by cores/msx/app/tools/make_variant.py: identity of core %s. Do not edit; the app is cores/msx/app/.\n" % i + t
    elif rel == "app/sdk.toml":
        t = toml_section_sub(t, "app", "name", core["id"], i, rel)
        t = "# GENERATED by cores/msx/app/tools/make_variant.py: the app's name of core %s. Do not edit; the app is cores/msx/app/.\n" % i + t
    elif rel == "app/ue2emu.toml":
        t = toml_section_sub(t, None, "name", core["id"], i, rel)
        t = toml_section_sub(t, None, "id", core["short"], var["short"], rel)
        t = toml_section_sub(t, "handover", "core", n, s, rel)
        t = toml_section_sub(t, "handover", "id", core["id"], i, rel)
        t = sub_one(t, r'^(path\s*=\s*"/Usb0/cores/)%s(\.cor")' % re.escape(core["id"]), r"\g<1>%s\g<2>" % i, rel + " path")
        t = "# GENERATED by cores/msx/app/tools/make_variant.py: identity of core %s. Do not edit; the app is cores/msx/app/.\n" % i + t
    t = t.replace("cores/msx/", "cores/%s/" % var["id"]).replace('"%s"' % core["short"], '"%s"' % var["short"])
    t = re.sub(r"\blayer2_msx\b", "layer2_" + var["id"], t)
    t = t.replace(id_word(core["short"]), id_word(var["short"]))
    return t


# ---------------------------------------------------------------- the tree
def listing(src, patterns):
    out = []
    for p in patterns:
        hits = sorted(os.path.relpath(os.path.join(d, f), src) for d, _, fs in os.walk(src) for f in fs)
        out += [h for h in hits if fnmatch.fnmatchcase(h, p) and not h.startswith(("vendor/", "sim/", "measure/"))]
    return list(dict.fromkeys(out))


def build_tree(root, src_rel, var_id, log=lambda m: None):
    if var_id not in VARIANTS:
        raise Fail("no variant %r (the table has: %s)" % (var_id, ", ".join(VARIANTS)))
    var = VARIANTS[var_id]
    src = os.path.join(root, src_rel)
    core = toml_load(os.path.join(src, "core.toml"))
    for k in ("id", "name", "short", "rtl"):
        if k not in core:
            raise Fail("%s/core.toml has no %s" % (src_rel, k))
    rtl = derive_rtl(src, core, var, log)
    files = {}                                              # relative path in the variant -> bytes
    files["core.toml"] = gen_core_toml(core, var, rtl).encode()
    l2 = read(os.path.join(src, LAYER2)).decode()
    files["layer2_%s.v" % var["id"]] = gen_layer2(l2, core, var).encode()
    for e in rtl:
        data = read(os.path.join(src, e))
        if not e.startswith("vendor/"):
            data = data.replace(b"../cores/%s/" % core["id"].encode(), b"../cores/%s/" % var["id"].encode())
        files[e] = data
    for rel in listing(src, var["root_copy"]):
        data = read(os.path.join(src, rel))
        if rel.endswith((".xdc", ".tcl")):
            data = data.replace(b"cores/%s/" % core["id"].encode(), b"cores/%s/" % var["id"].encode())
        elif rel.startswith("rtl/"):
            data = data.replace(b"../cores/%s/" % core["id"].encode(), b"../cores/%s/" % var["id"].encode())
        files.setdefault(rel, data)
    for rel in listing(src, var["app_copy"]):
        data = read(os.path.join(src, rel))
        if rel in ("app/desc.toml", "app/gateware.toml", "app/sdk.toml", "app/ue2emu.toml"):
            data = gen_app_text(rel, data.decode(), core, var).encode()
        elif rel.endswith(".toml"):
            data = data.decode().replace("cores/msx/", "cores/%s/" % var["id"]).encode()
        files[rel] = data
    for rel in ("app/desc.toml", "app/gateware.toml", "app/sdk.toml", "app/ue2emu.toml"):
        if rel not in files:
            raise Fail("%s/%s is missing" % (src_rel, rel))
    for rel, data in files.items():                        # nothing of the master's identity may stay in a functional place
        if b"../cores/%s/" % core["id"].encode() in data and not rel.startswith("vendor/"):
            raise Fail("%s still names ../cores/%s/" % (rel, core["id"]))
    if var["short"] != core["short"] and any(rel == "layer2_%s.v" % var["id"] and id_word(core["short"]).encode() in data for rel, data in files.items()):
        raise Fail("layer2 still holds the master's ID word")
    return files, rtl, var


def write_tree(files, dest):
    if os.path.lexists(dest):
        shutil.rmtree(dest)
    for rel, data in sorted(files.items()):
        p = os.path.join(dest, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(data)


def tree_files(dest):
    return sorted(os.path.relpath(os.path.join(d, f), dest) for d, _, fs in os.walk(dest) for f in fs)


def check_tree(files, dest):
    problems = []
    if not os.path.isdir(dest):
        return ["%s does not exist (make_variant.py --write makes it)" % dest]
    have = set(tree_files(dest))
    for rel in sorted(set(files) - have):
        problems.append("missing: %s" % rel)
    for rel in sorted(have - set(files)):
        problems.append("not generated (remove it): %s" % rel)
    for rel in sorted(set(files) & have):
        if read(os.path.join(dest, rel)) != files[rel]:
            problems.append("differs: %s" % rel)
    return problems


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("variant", nargs="?", default="msx2")
    ap.add_argument("--root", default=DEFAULT_ROOT)
    ap.add_argument("--src", default="cores/msx")
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--write", action="store_true")
    g.add_argument("--check", action="store_true")
    g.add_argument("--out")
    g.add_argument("--rtl", action="store_true")
    g.add_argument("--defs", action="store_true")
    g.add_argument("--table", action="store_true")
    a = ap.parse_args(argv)
    try:
        if a.table:
            json.dump(VARIANTS, sys.stdout, indent=1, sort_keys=True)
            print()
            return 0
        quiet = a.rtl or a.defs
        files, rtl, var = build_tree(a.root, a.src, a.variant, (lambda m: None) if quiet else (lambda m: print(m, file=sys.stderr)))
        if a.rtl:
            print("\n".join(rtl))
        elif a.defs:
            print(toml_load_text(files["core.toml"]).get("defs", ""))
        elif a.out:
            write_tree(files, a.out)
            print("make_variant: %d files -> %s" % (len(files), a.out))
        elif a.write:
            write_tree(files, os.path.join(a.root, "cores", var["id"]))
            print("make_variant: %d files -> cores/%s" % (len(files), var["id"]))
        else:
            dest = os.path.join(a.root, "cores", var["id"])
            problems = check_tree(files, dest)
            for p in problems:
                print("make_variant --check: " + p)
            if problems:
                return 1
            print("make_variant --check: cores/%s is what the generator makes (%d files)" % (var["id"], len(files)))
    except Fail as e:
        print("make_variant: %s" % e, file=sys.stderr)
        return 2
    return 0


def toml_load_text(data):
    fd, p = tempfile.mkstemp(suffix=".toml")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        return toml_load(p)
    finally:
        os.unlink(p)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
