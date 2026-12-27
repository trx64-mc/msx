#!/usr/bin/env python3
"""Test of make_variant.py on temporary copies of the core (the real tree is never touched; vendor/ is linked, not copied).
  python3 -I cores/msx/app/tools/test_make_variant.py
  T1  the master's `rtl` list is exactly the set the parser reaches from msx_top and the layer2 (the generator's closure is only as good as this)
  T2  msx2 from the tree as it is (every device real): identity (layer2, core.toml, the app's TOMLs), defs (NO_NET, L3) and features ("none", N6) while
      the master keeps jtag and the network, rtl (tms.sv and the VDP18 chain out,
      the stub of dev_tms and the TC face in), every listed file is in the output, no `../cores/msx/` left, files outside the list are not there
  T3  msx2 from an MSX1-shaped master (the devices of MSX1's stubs out of its list, rtl/stub/msx1/* in): the same list as T2, as a set
  T4  a file another block adds to the master's list reaches msx2; a file the generator knows nothing of (rtl/own/x.sv, instantiated by msx_top) too
  T5  --check: green on a fresh tree; red on a changed byte, on a missing file, on a file that is not generated, on an absent folder
  T6  failures: no stub for dev_tms, no TC face, an unmapped stub of MSX1, an app TOML that changed shape, an empty `features` in the table (build_core.tcl
      would build the default jtag); a table without `features` takes the master's
  T7  --rtl and --defs print what --write puts into core.toml
  T8  record 8 (core.toml install_stage, core-example v0.1.6): msx2 names its own install/make_files.py, a byte-equal copy of the master's; both copies,
      run from this tree, stage their bitstream's set (msx 10 files with 6 C-BIOS ROMs, msx2 17 with 13), each from cores/msx/app/
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CORE = os.path.dirname(os.path.dirname(HERE))
TOOL = os.path.join(HERE, "make_variant.py")
sys.path.insert(0, HERE)
import make_variant as mv  # noqa: E402

fails = 0


def check(name, ok, detail=""):
    global fails
    print("%s  %s" % ("pass" if ok else "FAIL", name))
    if not ok:
        fails += 1
        if detail:
            print("      " + str(detail)[:800].replace("\n", "\n      "))


def run(root, *args):
    r = subprocess.run([sys.executable, "-I", TOOL, "--root", root, *args], capture_output=True, text=True)
    return r.returncode, r.stdout, r.stderr


def make_root(tmp, name, with_stub=True, with_tc=True):
    """A repository root with cores/msx = a copy of this core (vendor/ linked), plus the files the integrator and coder R4b write."""
    root = os.path.join(tmp, name)
    dst = os.path.join(root, "cores", "msx")
    shutil.copytree(CORE, dst, ignore=shutil.ignore_patterns("vendor", "sim", "app"), symlinks=True)
    os.symlink(os.path.join(CORE, "vendor"), os.path.join(dst, "vendor"))
    shutil.copytree(os.path.join(CORE, "app"), os.path.join(dst, "app"), ignore=shutil.ignore_patterns("tests", "tools", "data"))
    os.makedirs(os.path.join(dst, "app", "data"))
    for f in ("NOTICE", "ESE-NOTICE", "CBIOS-LICENSE"):
        shutil.copy(os.path.join(CORE, "app", "data", f), os.path.join(dst, "app", "data", f))
    shutil.rmtree(os.path.join(dst, "rtl", "stub", "msx2"), ignore_errors=True)       # the tree has it now (the integrator's); a test makes its own, or none
    if with_stub:
        os.makedirs(os.path.join(dst, "rtl", "stub", "msx2"))
        shutil.copy(os.path.join(CORE, "rtl", "stub", "msx2", "dev_tms.sv"), os.path.join(dst, "rtl", "stub", "msx2", "dev_tms.sv"))
    if not with_tc:                                                                    # the tree has the real face (R4b); a test without one removes it
        os.remove(os.path.join(dst, "rtl", "own", "msx_tcface.sv"))
    return root, dst


def rtl_of(root):
    code, out, err = run(root, "--rtl")
    return out.split(), code, err


def msx1_shape(dst):
    """The master as the integrator left it: MSX1's idle stubs in rtl/stub/msx1/ instead of the devices (already so in the tree: the copy has them)."""
    return mv.toml_load(os.path.join(dst, "core.toml"))["rtl"]


def set_rtl(dst, rtl):
    p = os.path.join(dst, "core.toml")
    t = open(p).read()
    a = t.index("rtl          = [")
    b = t.index("\n]\n", a) + 3
    t = t[:a] + "rtl          = [\n" + "".join('  "%s",\n' % e for e in rtl) + "]\n" + t[b:]
    open(p, "w").write(t)


tmp = tempfile.mkdtemp(prefix="make_variant_test.")
try:
    # ---- T1
    core = mv.toml_load(os.path.join(CORE, "core.toml"))
    idx = mv.Index(CORE, core["defs"].split())
    idx.cache["@layer2"] = mv.read(os.path.join(CORE, "layer2_msx.v")).decode()
    seen, missing = mv.reachable(idx, core["rtl"] + ["@layer2"], ["rtl/msx_top.sv", "@layer2"])
    # the master is MSX1-shaped: vdp_package.sv is listed for the packages the V99 (msx2) and the TMS share, and msx_tcface is instantiated under `N_TC8566AF > 0` (MSX_V_NO_TC makes it 0: the
    # parser does not fold the constant); msx2 reaches both
    unreached = [e for e in core["rtl"] if e not in seen]
    check("T1 the master's list is the set the parser reaches (unreached: %s, used but not in the list: %s)" % (unreached, sorted(missing)),
          all(e.endswith("VDP/vdp_package.sv") for e in unreached) and set(missing) <= {"msx_tcface"})

    # ---- T2
    root, dst = make_root(tmp, "t2")
    code, out, err = run(root, "--write")
    check("T2 --write succeeds", code == 0, err)
    o = os.path.join(root, "cores", "msx2")
    rtl2, _, _ = rtl_of(root)
    t = open(os.path.join(o, "layer2_msx2.v")).read()
    check("T2 layer2: module layer2_msx2, ID 32'h3258534D, VARIANT 2, no layer2_msx",
          "module layer2_msx2 (" in t and ".ID(32'h3258534D)" in t and re.search(r"VARIANT = 8'd2;", t) and not re.search(r"\blayer2_msx\b", t.replace("cores/msx/layer2_msx.v", "")) and "4358534D" not in t)
    c2 = mv.toml_load(os.path.join(o, "core.toml"))
    check("T2 core.toml: id msx2, name MSX2, short MSX2, no template, defs", c2["id"] == "msx2" and c2["name"] == "MSX2" and c2["short"] == "MSX2" and "template" not in c2
          and c2["defs"].split() == ["MSX_V_OPLL1", "NO_NET"], c2.get("defs"))
    # N6 and L3 (Alex 2026-12-19) in msx2 only: features non-empty without jtag (build_core.tcl: empty = the default jtag), NO_NET in defs; msx keeps both
    f2 = c2.get("features", "")
    check("T2 core.toml: features 'none' (N6: no JTAG debug master), the master keeps jtag and has no NO_NET",
          f2 == "none" and f2.split() and "jtag" not in re.split(r"[ ,]+", f2) and "jtag" in re.split(r"[ ,]+", core.get("features", ""))
          and "NO_NET" not in core["defs"].split(), (f2, core.get("features"), core["defs"]))
    check("T2 core.toml rtl == --rtl", c2["rtl"] == rtl2)
    d = open(os.path.join(o, "app", "desc.toml")).read()
    g = open(os.path.join(o, "app", "gateware.toml")).read()
    u = open(os.path.join(o, "app", "ue2emu.toml")).read()
    s = open(os.path.join(o, "app", "sdk.toml")).read()
    dd, gg, uu, ss = (mv.toml_load(os.path.join(o, "app", f)) for f in ("desc.toml", "gateware.toml", "ue2emu.toml", "sdk.toml"))
    check("T2 desc.toml [core]: id MSX2, name/title/short_title MSX2, folder msx2, store 'MSX2 Settings'; hooks still msx",
          dd["core"]["id"] == "MSX2" and dd["core"]["name"] == dd["core"]["title"] == dd["core"]["short_title"] == "MSX2" and dd["core"]["folder"] == "msx2"
          and dd["core"]["store"] == "MSX2 Settings" and dd["core"]["hooks"] == "msx", dd["core"])
    check("T2 gateware.toml [identity] id == desc.toml [core] id == layer2's ID characters", gg["identity"]["id"] == dd["core"]["id"] == "MSX2")
    check("T2 ue2emu.toml and sdk.toml", uu["id"] == "MSX2" and uu["name"] == "msx2" and uu["handover"]["id"] == "msx2" and uu["handover"]["core"] == "MSX2"
          and uu["handover"]["path"] == "/Usb0/cores/msx2.cor" and ss["app"]["name"] == "msx2" and ss["library"][0]["name"] == "msx")
    check("T2 no MSXC left in the app", "MSXC" not in d + g + u + s)
    ids = {"vendor/msx_mister/rtl/msx/devices/tms.sv", "vendor/msx_mister/rtl/peripheral/VIDEO/VDP18/vdp18_core.sv", "vendor/msx_mister/rtl/peripheral/VIDEO/VDP18/vdp18_pack-p.sv"}
    check("T2 rtl: the real tms.sv and the VDP18 chain are out, stub and TC face in",
          not ids & set(rtl2) and "rtl/stub/msx2/dev_tms.sv" in rtl2 and "rtl/own/msx_tcface.sv" in rtl2
          and "vendor/msx_mister/rtl/msx/devices/v99.sv" in rtl2 and "rtl/own/msx_wdface.sv" in rtl2
          and "vendor/msx_mister/rtl/msx/devices/tc8566af.sv" not in rtl2, [e for e in ids if e in rtl2])
    check("T2 every listed file is in the folder; the vendored ones are byte-equal", all(os.path.exists(os.path.join(o, e)) for e in rtl2)
          and all(mv.read(os.path.join(o, e)) == mv.read(os.path.join(CORE, e)) for e in rtl2 if e.startswith("vendor/")))
    check("T2 msx_ram.sv reads rtl/gen/ of its own folder", b'"../cores/msx2/rtl/gen/kbd.mem"' in mv.read(os.path.join(o, "rtl", "msx_ram.sv"))
          and os.path.exists(os.path.join(o, "rtl", "gen", "kbd.mem")))
    left = [r for r in mv.tree_files(o) if b"../cores/msx/" in mv.read(os.path.join(o, r)) and not r.startswith("vendor/")]
    check("T2 no `../cores/msx/` anywhere outside vendor/", not left, left)
    allf = mv.tree_files(o)
    listed = set(rtl2)
    extra = [f for f in allf if f not in listed and not f.startswith(("app/", "logo/", "install/")) and f not in ("core.toml", "layer2_msx2.v", "build.tcl", "stage.toml", "msx.xdc") and not f.startswith("rtl/gen/")]
    check("T2 nothing in the folder that is not listed, generated or the app's (%d files)" % len(allf), not extra, extra)
    check("T2 no sim/, measure/, app/tools, app/tests", not any(f.startswith(("sim/", "measure/", "app/tools/", "app/tests/")) for f in allf))

    # ---- T8 (on T2's tree: T5 and T6 change it)
    st = core.get("install_stage")
    check("T8 master: install_stage = install/make_files.py, a script of its own folder", st == "install/make_files.py" and os.path.isfile(os.path.join(CORE, st)), st)
    check("T8 msx2: core.toml names the same relative script, install/ holds a byte-equal copy and nothing else",
          c2.get("install_stage") == st and [f for f in allf if f.startswith("install/")] == [st]
          and mv.read(os.path.join(o, st)) == mv.read(os.path.join(CORE, st)), (c2.get("install_stage"), [f for f in allf if f.startswith("install/")]))
    repo = os.path.dirname(os.path.dirname(CORE))
    for cid, n_files, n_roms in (("msx", 10, 6), ("msx2", 17, 13)):
        script = os.path.join(repo, "cores", cid, st)
        out_dir = os.path.join(tmp, "files-" + cid)
        r = subprocess.run([sys.executable, "-I", script, cid, out_dir], capture_output=True, text=True) if os.path.isfile(script) else None
        got = mv.tree_files(out_dir) if r is not None and r.returncode == 0 else []
        roms = [f for f in got if f.startswith("roms/") and f.endswith(".rom")]
        check("T8 cores/%s/%s stages %d files, %d of them C-BIOS ROMs, vampier.db and the three notices" % (cid, st, n_files, n_roms),
              len(got) == n_files and len(roms) == n_roms and {"vampier.db", "NOTICE", "ESE-NOTICE", "CBIOS-LICENSE"} <= set(got),
              (r.stderr if r is not None else "%s missing" % script, got))

    # ---- T3
    root3, dst3 = make_root(tmp, "t3")
    m1 = msx1_shape(dst3)
    rtl3, code, err = rtl_of(root3)
    check("T3 from an MSX1-shaped master: generates", code == 0 and rtl3, err)
    check("T3 the msx2 list is the same set as from the untrimmed master", set(rtl3) == set(rtl2), (sorted(set(rtl3) ^ set(rtl2))))
    pk = [e for e in rtl3 if mv.package_names(open(os.path.join(dst3, e)).read())] if rtl3 else []
    check("T3 packages come before everything that imports them (vdp_package before vdp.sv)", rtl3 and rtl3.index("vendor/msx_mister/rtl/peripheral/VIDEO/VDP/vdp_package.sv")
          < rtl3.index("vendor/msx_mister/rtl/peripheral/VIDEO/VDP/vdp.sv"))
    check("T3 no stub of MSX1 in the msx2 list", not [e for e in rtl3 if e.startswith("rtl/stub/msx1/")])

    # ---- T4
    root4, dst4 = make_root(tmp, "t4")
    with open(os.path.join(dst4, "rtl", "own", "x_new.sv"), "w") as f:
        f.write("module x_new (input logic a, output logic b);\nassign b = a;\nendmodule\n")
    top = open(os.path.join(dst4, "rtl", "msx_top.sv")).read()
    open(os.path.join(dst4, "rtl", "msx_top.sv"), "w").write(top.replace("\nendmodule", "\n    x_new u_x_new (.a(1'b0), .b());\nendmodule", 1) if "\nendmodule" in top else top)
    c = mv.toml_load(os.path.join(dst4, "core.toml"))
    set_rtl(dst4, [e for e in c["rtl"][:-1]] + ["rtl/own/x_new.sv", c["rtl"][-1]])
    open(os.path.join(dst4, "rtl", "own", "patched_loose.sv"), "w").write("module patched_loose;\nendmodule\n")
    rtl4, code, err = rtl_of(root4)
    check("T4 a new rtl/own file in the master's list is in msx2's list", code == 0 and "rtl/own/x_new.sv" in rtl4, err)
    check("T4 a new file that is NOT in the master's list (and nothing reaches) is not added", "rtl/own/patched_loose.sv" not in rtl4)
    set_rtl(dst4, [e for e in c["rtl"][:-1]] + ["rtl/own/x_new.sv", "rtl/own/unreached.sv", c["rtl"][-1]])
    open(os.path.join(dst4, "rtl", "own", "unreached.sv"), "w").write("module unreached;\nendmodule\n")
    rtl4b, code, err = rtl_of(root4)
    check("T4 an entry nothing reaches is pruned (the master's lint holds its list to the same rule)", code == 0 and "rtl/own/unreached.sv" not in rtl4b, err)

    # ---- T5
    code, out, err = run(root, "--check")
    check("T5 --check green on a fresh tree", code == 0, out + err)
    p = os.path.join(o, "rtl", "msx_clk.v")
    b = bytearray(mv.read(p))
    b[len(b) // 2] ^= 1
    open(p, "wb").write(bytes(b))
    code, out, err = run(root, "--check")
    check("T5 control: one byte changed in the copy: red, names the file", code == 1 and "differs: rtl/msx_clk.v" in out, out + err)
    run(root, "--write")
    os.remove(os.path.join(o, "rtl", "msx_clk.v"))
    code, out, err = run(root, "--check")
    check("T5 control: a file missing: red", code == 1 and "missing: rtl/msx_clk.v" in out, out + err)
    run(root, "--write")
    open(os.path.join(o, "rtl", "extra.sv"), "w").write("x")
    code, out, err = run(root, "--check")
    check("T5 control: a file that is not generated: red", code == 1 and "not generated" in out, out + err)
    run(root, "--write")
    open(os.path.join(dst, "rtl", "msx_clk.v"), "ab").write(b"\n// the master moved\n")
    code, out, err = run(root, "--check")
    check("T5 control: the master changed, the copy did not: red", code == 1 and "differs: rtl/msx_clk.v" in out, out + err)
    shutil.rmtree(o)
    code, out, err = run(root, "--check")
    check("T5 control: no cores/msx2: red", code == 1, out + err)

    # ---- T6
    r6, d6 = make_root(tmp, "t6a", with_stub=False)
    code, out, err = run(r6, "--rtl")
    check("T6 no rtl/stub/msx2/dev_tms.sv: refused, names the stub", code == 2 and "dev_tms" in err, err)
    r6, d6 = make_root(tmp, "t6b", with_tc=False)
    code, out, err = run(r6, "--rtl")
    check("T6 no rtl/own/msx_tcface.sv: refused", code == 2 and "msx_tcface" in err, err)
    r6, d6 = make_root(tmp, "t6c")
    msx1_shape(d6)
    open(os.path.join(d6, "rtl", "stub", "msx1", "dev_nothing.sv"), "w").write("module dev_nothing;\nendmodule\n")
    c = mv.toml_load(os.path.join(d6, "core.toml"))
    set_rtl(d6, c["rtl"][:-1] + ["rtl/stub/msx1/dev_nothing.sv", c["rtl"][-1]])
    code, out, err = run(r6, "--rtl")
    check("T6 a stub of MSX1 with no real module behind it: refused", code == 2 and "dev_nothing" in err, err)
    r6, d6 = make_root(tmp, "t6d")
    p = os.path.join(d6, "app", "desc.toml")
    txt = open(p).read()
    open(p, "w").write(txt.replace('folder = "msx"', 'folder = "elsewhere"'))
    code, out, err = run(r6, "--write")
    check("T6 desc.toml whose folder is not the master's id: refused", code == 2 and "folder" in err, err)
    r6, d6 = make_root(tmp, "t6e")
    p = os.path.join(d6, "layer2_msx.v")
    txt = open(p).read()
    open(p, "w").write(re.sub(r"VARIANT\s*=\s*8'd1", "VARIANT = 8'd1 + 0", txt))
    code, out, err = run(r6, "--write")
    check("T6 layer2 whose VARIANT changed shape: refused", code == 2 and "VARIANT" in err, err)
    r6, d6 = make_root(tmp, "t6f")
    saved = dict(mv.VARIANTS["msx2"])
    try:
        mv.VARIANTS["msx2"]["features"] = ""
        try:
            mv.build_tree(r6, "cores/msx", "msx2")
            refused = ""
        except mv.Fail as e:
            refused = str(e)
        check("T6 an empty features in the table: refused (it would build the default jtag)", "features" in refused, refused)
        del mv.VARIANTS["msx2"]["features"]
        files, _, _ = mv.build_tree(r6, "cores/msx", "msx2")
        c6 = mv.toml_load_text(files["core.toml"])
        check("T6 a table without features: the master's (%s)" % c6.get("features"), c6.get("features") == core.get("features"), c6.get("features"))
    finally:
        mv.VARIANTS["msx2"].clear()
        mv.VARIANTS["msx2"].update(saved)

    # ---- T7
    code, out, err = run(root, "--defs")
    check("T7 --defs", code == 0 and out.split() == ["MSX_V_OPLL1", "NO_NET"], out + err)
    code, out, err = run(root, "--table")
    check("T7 --table is JSON naming msx2 with VARIANT 2", code == 0 and '"variant": 2' in out)

finally:
    shutil.rmtree(tmp, ignore_errors=True)
print("%s" % ("all green" if not fails else "%d FAILED" % fails))
sys.exit(1 if fails else 0)
