#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/new_core.py makes a core that owns its copies of the example's RTL and bench (T279.1; the frame-buffer rules of docs/upstream/core-guide.md).

    python3 -I tests/tools/test_new_core.py [--bench]

Copies the working tree (tracked and new files, not build/) into a temporary folder, commits it there as a git repository (the machine's git
configuration left out), puts a file that is not committed into cores/example/, runs tools/new_core.py there for a core `tcore`, and checks:
  - cores/tcore/rtl/ has tcore_{video,pixw,dots,regs,clk_load,jrd}.v and FROM, cores/tcore/sim/l2/ its bench, app/tests/ its host test
    test_tcore.cc (with the renamed register function and operations); no file of cores/tcore is called example_*;
  - no text of cores/tcore (RTL, bench, layer2, TOMLs) names example_ (the modules, the files) or layer2_example, the banner says the core owns the file;
  - core.toml's `rtl` names the renamed files, every one is there, `blocks` has no ddt; FROM names files that exist;
  - the ID parameter of the register block and of layer2 is the new core's four characters;
  - tools/layer2_ports.py check and tools/build_core.sh --stage-only pass for the new core;
  - the example's own files are as they were (a copy, not a move);
  - core.toml `template` is the hash of the new folder (tools/trx64cfg.py template_unchanged), and a change of the core ends the mark (T321 S8);
  - only the files git tracks are copied: the uncommitted file of cores/example/ is not in cores/tcore/, the mark holds without it (T321 review);
  - a second core is made from the example too (it does not copy the first);
  - trx64.toml: the seed's old registry name becomes trx64-mc/registry, another name stays, the seed's stale note is gone (registry #26 item 5).
--bench also runs the new core's layer2 bench (cores/tcore/sim/l2/l2.sh, needs verilator; about a minute).
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
fails = 0


def check(ok, what):
    global fails
    print("%s %s" % ("ok  " if ok else "FAIL", what))
    if not ok:
        fails += 1


def run(args, cwd):
    return subprocess.run(args, cwd=cwd, capture_output=True, text=True)


def files(top):
    for dp, _, fs in os.walk(top):
        for f in fs:
            yield os.path.join(dp, f)


def main():
    listed = subprocess.run(["git", "-C", ROOT, "ls-files", "--cached", "--others", "--exclude-standard"], capture_output=True, text=True).stdout.split("\n")
    with tempfile.TemporaryDirectory() as td:
        for rel in listed:
            if rel and os.path.isfile(os.path.join(ROOT, rel)):
                os.makedirs(os.path.dirname(os.path.join(td, rel)) or td, exist_ok=True)
                shutil.copy2(os.path.join(ROOT, rel), os.path.join(td, rel))
        genv = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        genv.update({"GIT_CONFIG_GLOBAL": "/dev/null", "GIT_CONFIG_NOSYSTEM": "1", "GIT_AUTHOR_NAME": "t", "GIT_AUTHOR_EMAIL": "t@t",
                     "GIT_COMMITTER_NAME": "t", "GIT_COMMITTER_EMAIL": "t@t"})
        for a in (["init", "-q", "-b", "main"], ["add", "-A"], ["commit", "-q", "-m", "the tree"]):
            subprocess.run(["git", "-C", td] + a, capture_output=True, check=True, env=genv)
        with open(os.path.join(td, "cores", "example", "notes-of-mine.txt"), "w") as f:
            f.write("not committed\n")
        before = {os.path.relpath(f, td): open(f, "rb").read() for f in files(os.path.join(td, "cores", "example"))}
        tseed = open(os.path.join(td, "trx64.toml")).read()
        seed_name = (re.search(r'(?m)^name\s*=\s*"([^"]*)"', tseed) or [None, None])[1]
        seed_cores = re.findall(r'"([^"]+)"', re.search(r'(?m)^cores\s*=\s*\[([^\]]*)\]', tseed).group(1))
        r = run([sys.executable, "-I", "tools/new_core.py", "tcore", "--name", "Test Core", "--four-cc", "TCOR", "--repo", "owner/tcore"], td)
        check(r.returncode == 0, "new_core.py tcore runs" + ("" if r.returncode == 0 else ": " + (r.stderr or r.stdout).strip()[-300:]))
        if r.returncode:
            return 1
        core = os.path.join(td, "cores", "tcore")
        for n in ("video", "pixw", "dots", "regs", "clk_load", "jrd"):
            check(os.path.isfile(os.path.join(core, "rtl", "tcore_%s.v" % n)), "cores/tcore/rtl/tcore_%s.v" % n)
        check(os.path.isfile(os.path.join(core, "rtl", "FROM")), "cores/tcore/rtl/FROM")
        for n in ("l2.sh", "tb_l2.cpp", "unisim.v"):
            check(os.path.isfile(os.path.join(core, "sim", "l2", n)), "cores/tcore/sim/l2/%s" % n)
        tt = os.path.join(core, "app", "tests", "test_tcore.cc")
        ttx = open(tt, encoding="utf-8").read() if os.path.isfile(tt) else ""
        check(ttx and "tcore_register" in ttx and '"tcore.set_system"' in ttx and '"tcore.save"' in ttx and '"tcore.frames"' in ttx and "example" not in
              "\n".join(l for l in ttx.split("\n") if "Made from the example core's file" not in l), "cores/tcore/app/tests/test_tcore.cc names the new core's library")
        check(not [f for f in files(core) if os.path.basename(f).startswith("example_")], "no file of cores/tcore is called example_*")
        bad = []
        for f in files(core):
            try:
                s = open(f, encoding="utf-8").read()
            except UnicodeDecodeError:
                continue
            rel = os.path.relpath(f, core)
            s = "\n".join(l for l in s.split("\n") if "Made from the example core's file" not in l)   # the provenance names the source on purpose
            if re.search(r"example_(video|pixw|dots|regs|clk_load|jrd)|layer2_example|cores/example/|lib/example\.cc|example\.set_system|EXAMPLE - owned", s):
                bad.append(rel)
        check(not bad, "no text of cores/tcore names the example's files or modules or keeps the example's banner" + ("" if not bad else ": " + ", ".join(bad)))
        prov = {"rtl/tcore_pixw.v": "cores/example/rtl/example_pixw.v", "rtl/tcore_regs.v": "cores/example/rtl/example_regs.v",
                "app/lib/tcore.cc": "cores/example/app/lib/example.cc", "app/desc.toml": "cores/example/app/desc.toml",
                "layer2_tcore.v": "cores/example/layer2_example.v", "sim/l2/tb_l2.cpp": "cores/example/sim/l2/tb_l2.cpp",
                "rtl/tcore_jrd.v": "cores/example/rtl/example_jrd.v", "app/tests/test_tcore.cc": "cores/example/app/tests/test_example.cc"}
        wrong = [k for k, v in prov.items() if "Made from the example core's file (%s)" % v not in open(os.path.join(core, k), encoding="utf-8").read()]
        check(not wrong, "the banner of a copy names the example's file it came from, not the copy" + ("" if not wrong else ": " + ", ".join(wrong)))
        banner = [f for f in files(os.path.join(core, "rtl")) if f.endswith(".v") and "Owned by this core" not in open(f).read()]
        check(not banner, "every RTL file of the new core says it is owned by the core" + ("" if not banner else ": " + ", ".join(banner)))
        toml = open(os.path.join(core, "core.toml"), encoding="utf-8").read()
        m = re.search(r"(?m)^rtl\s*=\s*\[([^\]]*)\]", toml)
        rtl = re.findall(r'"([^"]+)"', m.group(1)) if m else []
        check(len(rtl) == 6 and all(x.startswith("rtl/tcore_") and os.path.isfile(os.path.join(core, x)) for x in rtl), "core.toml rtl names the six renamed files: %s" % rtl)
        check('"ddt"' not in toml, "core.toml blocks has no ddt")
        from_t = open(os.path.join(core, "rtl", "FROM"), encoding="utf-8").read()
        names = re.findall(r'"(tcore_[a-z_]+\.v)(?: \(from [^"]*\))?"', from_t)   # a file that came later says where from, as lint reads it
        check(len(names) == 5 and all(os.path.isfile(os.path.join(core, "rtl", n)) for n in names), "rtl/FROM names files that exist: %s" % names)
        regs = open(os.path.join(core, "rtl", "tcore_regs.v"), encoding="utf-8").read()
        l2 = open(os.path.join(core, "layer2_tcore.v"), encoding="utf-8").read()
        check("32'h524F4354" in regs and "32'h524F4354" in l2, "the ID parameter is TCOR (byte 0 first) in the register block and in layer2")
        r = run([sys.executable, "-I", "tools/layer2_ports.py", "check", "tcore"], td)
        check(r.returncode == 0, "layer2_ports.py check tcore" + ("" if r.returncode == 0 else ": " + r.stdout.strip()[-200:]))
        r = run(["tools/build_core.sh", "tcore", "--stage-only"], td)
        check(r.returncode == 0 and os.path.isfile(os.path.join(td, "build", "tcore", "stage", "cores", "tcore", "rtl", "tcore_pixw.v")),
              "build_core.sh tcore --stage-only stages the core's own rtl" + ("" if r.returncode == 0 else ": " + (r.stderr or r.stdout).strip()[-200:]))
        # the mark of an unchanged template (audit A30): set as made, gone with the first change
        tm = [sys.executable, "-I", "-c", "import sys; sys.path.insert(0, 'tools'); import trx64cfg; print(trx64cfg.template_unchanged('tcore'))"]
        r1 = run(tm, td)
        check(not os.path.exists(os.path.join(core, "notes-of-mine.txt")), "only the files git tracks are copied: the uncommitted cores/example/notes-of-mine.txt is not")
        with open(os.path.join(core, "logo", "icon.rgb565"), "r+b") as f:
            f.write(b"\x12\x34")
        r2 = run(tm, td)
        check(re.search(r'(?m)^template\s*=\s*"[0-9a-f]{64}"', toml) and r1.stdout.strip() == "True" and r2.stdout.strip() == "False",
              "core.toml template marks the unchanged copy (%s) and a changed icon ends the mark (%s)" % (r1.stdout.strip() or r1.stderr[-200:], r2.stdout.strip()))
        after = {os.path.relpath(f, td): open(f, "rb").read() for f in files(os.path.join(td, "cores", "example"))}
        check(before == after, "cores/example is as it was (a copy, not a move)")
        # the first core of a repository whose trx64.toml is upstream's seed (cores = ["example"]) names the repository and replaces the list; in a fork
        # (its own cores and name already there) a further core is added and the name stays: the test holds in both (T321 S5, core-example #10)
        tnew = open(os.path.join(td, "trx64.toml")).read()
        fn = re.search(r'(?m)^name\s*=\s*"([^"]*)"', tnew)
        cn = re.search(r'(?m)^cores\s*=\s*\[([^\]]*)\]', tnew)
        cores_now = re.findall(r'"([^"]+)"', cn.group(1)) if cn else None
        if seed_cores in ([], ["example"]):
            check(fn is not None and fn.group(1) == "tcore" and cores_now == ["tcore"],
                  "trx64.toml of the seed: [fork] name is the repository's (%r), cores = [\"tcore\"] (%r)" % (fn and fn.group(1), cores_now))
        else:
            check(fn is not None and fn.group(1) == seed_name and cores_now == seed_cores + ["tcore"],
                  "trx64.toml of a fork: [fork] name stays %r (%r), tcore is added to %r (%r)" % (seed_name, fn and fn.group(1), seed_cores, cores_now))
        # the registry line: the seed's old name becomes the new one, any other value stays; the seed's stale note is gone (registry #26 item 5)
        def reg_repo(text):   # the repository line of the [registry] table ([releases] has one too)
            sec = re.search(r'(?ms)^\[registry\][^\n]*\n(.*?)(?=^\[|\Z)', text)
            return sec and re.search(r'(?m)^repository\s*=\s*"([^"]*)"', sec.group(1))
        rs, rn = reg_repo(tseed), reg_repo(tnew)
        want = None if rs is None else ("trx64-mc/registry" if rs.group(1) == "Jondalar/TRX64U-MC-CoreRegistry" else rs.group(1))
        check((rn and rn.group(1)) == want and "Off until the registry repository exists" not in tnew,
              "trx64.toml [registry] repository %r -> %r (want %r), no stale note (registry #26 item 5)" % (rs and rs.group(1), rn and rn.group(1), want))
        r = run([sys.executable, "-I", "tools/new_core.py", "second", "--four-cc", "SECD"], td)
        sec = os.path.join(td, "cores", "second", "rtl")
        check(r.returncode == 0 and os.path.isfile(os.path.join(sec, "second_pixw.v")) and not [f for f in os.listdir(sec) if f.startswith("tcore")],
              "a second core is made from the example, not from the first")
        if "--bench" in sys.argv:
            r = run(["bash", "cores/tcore/sim/l2/l2.sh"], td)
            print("\n".join("  " + l for l in r.stdout.strip().splitlines()[-8:]))
            check(r.returncode == 0 and "FAIL" not in r.stdout, "the new core's layer2 bench passes and its controls fail")
    print("test_new_core: %s" % ("FAILED (%d)" % fails if fails else "ok"))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
