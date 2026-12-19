#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make a fork's own core from the example (T279.1 P-6, S1, S10).

    python3 tools/new_core.py <id> [--name "My Core"] [--four-cc MYCR] [--repo owner/name]

- copies the files of cores/example/ that git tracks to cores/<id>/ (outside a git checkout every file but __pycache__ and override/), so a
  file of the person's own in cores/example/ that is not committed is not copied and cannot make the template mark of a fresh copy differ from
  the pushed one, and renames it (the example's own RTL, cores/example/rtl/, and its layer2 bench, cores/example/sim/l2/, are
  copied too: the new core owns them; example_video.v, example_pixw.v, example_dots.v, example_regs.v, example_clk_load.v, example_jrd.v become <id>_*.v, the
  modules and the files that name them follow, so a change of the new core's frame writer or registers touches nothing of the example's): layer2_example.v -> layer2_<id>.v (module layer2_<id>), core.toml (id, name, short),
  app/desc.toml ([core] id, name, title, folder, store), app/sdk.toml ([app] name), app/ue2emu.toml, the register block's ID parameter
  (the four characters, byte 0 first) and gateware.toml's identity;
- renames the core's library too (app/sdk.toml [[library]], desc.toml hooks and op, lib/example.cc -> lib/<id>.cc, its register function,
  operation and state names) and its host test (app/tests/test_example.cc -> app/tests/test_<id>.cc);
- writes core.toml `template`: the hash of the new folder (tools/trx64cfg.py template_hash). While the folder is still the example's content
  under a new name, lint warns and the pipeline's releases of the core say so (T321 S8, audit A30); the first change of the core ends it;
- the first run writes trx64.toml [fork] cores = ["<id>"] (cores/example stays: it is upstream's folder, a merge keeps it in step) and renders
  README.md, BUILD.md, CONTRIBUTING.md, PROVENANCE.md and LICENSING.md from docs/upstream/templates/<name>.in with the core's name, id and
  repository (@CORE_ID@, @CORE_NAME@, @REPO@, @UPSTREAM@); ci/lint.sh fails on any @NAME@ left;
- every run writes the registry's current name into trx64.toml [registry] and replaces the seed's old note (trx64cfg.registry_current, registry #26);
- a further run (cores already names a core other than example) ADDS the id to cores and leaves the five documents alone: they are the fork's
  now, one set for the whole repository. --repo is not used then. The pipeline builds every core of the list (ci/dispatch.py).
Refuses an id that exists. Commit the result and push: the pipeline builds <id>.cor (the bitstream key is new: docs/upstream/build-local.md).
"""
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import trx64cfg  # noqa: E402

EXAMPLE_BANNER = "EXAMPLE - owned by this core. Copy, rename and change it to what your core needs; it is not part of the host contract."
SEEDS = ["README.md", "BUILD.md", "CONTRIBUTING.md", "PROVENANCE.md", "LICENSING.md"]


def tracked(rel):
    """The files git tracks under ROOT/rel, relative to it; None outside a git checkout."""
    r = subprocess.run(["git", "-C", ROOT, "ls-files", "-z", "--", rel], capture_output=True)
    if r.returncode:
        return None
    return [p[len(rel) + 1:] for p in r.stdout.decode("utf-8", "surrogateescape").split("\0") if p.startswith(rel + "/")]


def copy_example(src, dst):
    """cores/example -> cores/<id>: the tracked files (T321: template_hash then hashes what the pushed tree holds), never __pycache__ or override/."""
    files = tracked(os.path.relpath(src, ROOT).replace(os.sep, "/"))
    if files is None:
        shutil.copytree(src, dst, ignore=shutil.ignore_patterns("__pycache__", "override"))
        return
    for rel in files:
        parts = rel.split("/")
        if "__pycache__" in parts or "override" in parts or not os.path.lexists(os.path.join(src, *parts)):
            continue
        os.makedirs(os.path.join(dst, *parts[:-1]), exist_ok=True)
        shutil.copy2(os.path.join(src, *parts), os.path.join(dst, *parts), follow_symlinks=False)


def sub_file(path, pairs):
    t = open(path, encoding="utf-8").read()
    for old, new in pairs:
        if old not in t:
            raise SystemExit("new_core: %r not found in %s" % (old, os.path.relpath(path, ROOT)))
        t = t.replace(old, new)
    open(path, "w", encoding="utf-8").write(t)


def repo_name():
    r = subprocess.run(["git", "-C", ROOT, "remote", "get-url", "origin"], capture_output=True, text=True).stdout.strip()
    m = re.search(r"[:/]([^/:]+/[^/]+?)(\.git)?$", r)
    return m.group(1) if m else "owner/repository"


def main(argv):
    if not argv or argv[0].startswith("-"):
        raise SystemExit(__doc__)
    cid, name, four, repo = argv[0], None, None, None
    i = 1
    while i < len(argv):
        if argv[i] in ("--name", "--four-cc", "--repo") and i + 1 < len(argv):
            if argv[i] == "--name":
                name = argv[i + 1]
            elif argv[i] == "--four-cc":
                four = argv[i + 1]
            else:
                repo = argv[i + 1]
            i += 2
        else:
            raise SystemExit(__doc__)
    if not re.match(r"^[a-z][a-z0-9_]{1,23}$", cid) or cid == "example":
        raise SystemExit("new_core: %r is no new core id (a-z, 0-9, _, 2-24 characters, a letter first, not example)" % cid)
    name = name or cid.replace("_", " ").title()
    four = (four or re.sub(r"[^A-Z0-9]", "", cid.upper())[:4]).ljust(4, "X")
    if not re.match(r"^[A-Z0-9]{4}$", four):
        raise SystemExit("new_core: --four-cc wants four characters A-Z, 0-9")
    repo = repo or repo_name()
    src, dst = os.path.join(ROOT, "cores", "example"), os.path.join(ROOT, "cores", cid)
    if os.path.exists(dst):
        raise SystemExit("new_core: cores/%s exists" % cid)
    copy_example(src, dst)
    os.rename(os.path.join(dst, "layer2_example.v"), os.path.join(dst, "layer2_%s.v" % cid))
    idhex = "32'h" + "".join("%02X" % ord(c) for c in reversed(four))
    sub_file(os.path.join(dst, "layer2_%s.v" % cid), [("module layer2_example (", "module layer2_%s (" % cid),
                                                     ("ID(32'h504D5845)", "ID(%s)" % idhex), ('// ID "EXMP"', '// ID "%s"' % four)])
    sub_file(os.path.join(dst, "core.toml"), [('id           = "example"', 'id           = "%s"' % cid),
                                              ('name         = "Example"', 'name         = "%s"' % name),
                                              ('short        = "EXMP"', 'short        = "%s"' % four)])
    t = open(os.path.join(dst, "core.toml"), encoding="utf-8").read()     # a new core starts at 0.1.0, whatever the example is at
    t, k = re.subn(r'(?m)^(version\s*=\s*)"[^"]*"', r'\g<1>"0.1.0"', t, count=1)
    if k != 1:
        raise SystemExit("new_core: no version line in %s" % os.path.relpath(os.path.join(dst, "core.toml"), ROOT))
    open(os.path.join(dst, "core.toml"), "w", encoding="utf-8").write(t)
    sub_file(os.path.join(dst, "app", "desc.toml"), [('id = "EXMP"', 'id = "%s"' % four), ('name = "Example"', 'name = "%s"' % name),
                                                     ('title = "Example core"', 'title = "%s"' % name),
                                                     ('short_title = "EXAMPLE"', 'short_title = "%s"' % cid.upper()[:12]),
                                                     ('folder = "example"', 'folder = "%s"' % cid),
                                                     ('store = "Example Settings"', 'store = "%s Settings"' % name)])
    sub_file(os.path.join(dst, "app", "sdk.toml"), [('[app]\nname = "example"', '[app]\nname = "%s"' % cid)])
    sub_file(os.path.join(dst, "app", "gateware.toml"), [('id = "EXMP"', 'id = "%s"' % four)])
    sub_file(os.path.join(dst, "app", "ue2emu.toml"), [('name = "example"', 'name = "%s"' % cid), ('id = "EXMP"', 'id = "%s"' % four),
                                                       ('core = "Example"', 'core = "%s"' % name), ('id = "example"', 'id = "%s"' % cid),
                                                       ("/Usb0/cores/example.cor", "/Usb0/cores/%s.cor" % cid)])
    # the core's library (its code, lib/): not "example" any more
    os.rename(os.path.join(dst, "app", "lib", "example.cc"), os.path.join(dst, "app", "lib", "%s.cc" % cid))
    sub_file(os.path.join(dst, "app", "lib", "%s.cc" % cid), [("example_register", "%s_register" % cid), ("example.save", "%s.save" % cid),
                                                              ("example.set_system", "%s.set_system" % cid),
                                                              ("example.frames", "%s.frames" % cid), ("library `example`", "library `%s`" % cid)])
    os.rename(os.path.join(dst, "app", "tests", "test_example.cc"), os.path.join(dst, "app", "tests", "test_%s.cc" % cid))
    sub_file(os.path.join(dst, "app", "tests", "test_%s.cc" % cid), [("example_register", "%s_register" % cid), ("example.save", "%s.save" % cid),
                                                                     ("example.set_system", "%s.set_system" % cid),
                                                                     ("example.frames", "%s.frames" % cid), ("test_example", "test_%s" % cid)])
    sub_file(os.path.join(dst, "app", "sdk.toml"), [('[[library]]\nname = "example"\nsources = ["example.cc"', '[[library]]\nname = "%s"\nsources = ["%s.cc"' % (cid, cid)),
                                                    ('register = "example_register"', 'register = "%s_register"' % cid),
                                                    ("the core's own library `example`", "the core's own library `%s`" % cid),
                                                    ("the operation example.save", "the operation %s.save" % cid),
                                                    ("the state example.frames", "the state %s.frames" % cid)])
    sub_file(os.path.join(dst, "app", "desc.toml"), [('hooks = "example"', 'hooks = "%s"' % cid), ('op = "example.save"', 'op = "%s.save"' % cid),
                                                     ("example.set_system", "%s.set_system" % cid),
                                                     ("the library example (lib/example.cc)", "the library %s (lib/%s.cc)" % (cid, cid))])
    sub_file(os.path.join(dst, "app", "gateware.toml"), [("example.set_system", "%s.set_system" % cid)])
    # the example's own RTL and bench: file names, module names and the ID follow the new core (nothing of it stays "example_")
    own = ("rtl", "sim")
    for sub in own:
        for dp, _, fs in os.walk(os.path.join(dst, sub)):
            for f in fs:
                if f.startswith("example_"):
                    os.rename(os.path.join(dp, f), os.path.join(dp, cid + f[len("example"):]))
    # every file the example owns says where its copy came from: the token @@SRC:<path in cores/example/, "example" upper case>@@ survives the renames
    # below and becomes the true path of the example's file at the end
    def source_of(rel):
        d, f = os.path.split(rel)
        if d in ("rtl", "sim/l2", "sim") and f.startswith(cid + "_"):
            f = "example_" + f[len(cid) + 1:]
        elif rel == "layer2_%s.v" % cid:
            f = "layer2_example.v"
        elif rel == "app/lib/%s.cc" % cid:
            f = "example.cc"
        elif rel == "app/tests/test_%s.cc" % cid:
            f = "test_example.cc"
        return (d + "/" if d else "") + f
    owned = ["layer2_%s.v" % cid, "app/sdk.toml", "app/desc.toml", "app/gateware.toml", "app/ue2emu.toml", "app/lib/%s.cc" % cid,
             "app/tests/test_%s.cc" % cid] + \
        [os.path.relpath(os.path.join(dp, f), dst) for sub in own for dp, _, fs in os.walk(os.path.join(dst, sub)) for f in fs]
    for rel in owned:
        pth = os.path.join(dst, rel)
        s = open(pth, encoding="utf-8").read()
        s = s.replace(EXAMPLE_BANNER, "Made from the example core's file (@@SRC:%s@@). Owned by this core, yours to change; it is not part of the host contract."
                      % source_of(rel).replace("example", "EXAMPLE"))
        open(pth, "w", encoding="utf-8").write(s)
    for rel in ["core.toml", "layer2_%s.v" % cid, "app/gateware.toml", "app/ue2emu.toml", "app/desc.toml", "app/lib/%s.cc" % cid] + \
            [os.path.relpath(os.path.join(dp, f), dst) for sub in own for dp, _, fs in os.walk(os.path.join(dst, sub)) for f in fs]:
        pth = os.path.join(dst, rel)
        s = open(pth, encoding="utf-8").read()
        s = re.sub(r"\bexample_(video|pixw|dots|regs|clk_load|jrd)", lambda m: "%s_%s" % (cid, m.group(1)), s)
        if rel.startswith(own):
            s = s.replace("layer2_example", "layer2_%s" % cid).replace("504D5845", idhex[4:]).replace('"EXMP"', '"%s"' % four).replace("cores/example/", "cores/%s/" % cid)
            s = s.replace("lib/example.cc", "lib/%s.cc" % cid)
            s = s.replace("The layer2 bench of the example core", "The layer2 bench of the %s core" % name).replace("of the example core", "of the %s core" % name)
        open(pth, "w", encoding="utf-8").write(s)
    # comments that name the module, the folder or the ID of the example
    for rel in ("core.toml", "app/gateware.toml", "app/ue2emu.toml", "layer2_%s.v" % cid, "app/sdk.toml", "app/desc.toml", "app/lib/%s.cc" % cid,
                "app/tests/test_%s.cc" % cid):
        pth = os.path.join(dst, rel)
        s = open(pth, encoding="utf-8").read()
        for old, new in (("cores/example/layer2_example.v", "cores/%s/layer2_%s.v" % (cid, cid)), ("layer2_example.v", "layer2_%s.v" % cid),
                         ("check example", "check %s" % cid), ('ID "EXMP"', 'ID "%s"' % four), ("504D5845", idhex[4:]),
                         ("example_register", "%s_register" % cid), ("cores/example/", "cores/%s/" % cid), ("lib/example.cc", "lib/%s.cc" % cid),
                         ("The host test of the example core's library", "The host test of the %s core's library" % name),
                         ("(the example: ", "(this core: "), ("The example core of core-example", "The %s core, made from the example core of core-example" % name),
                         ("The code of the example core", "The code of the %s core" % name), ("The example core", "The %s core" % name), ("of the example core", "of the %s core" % name)):
            s = s.replace(old, new)
        open(pth, "w", encoding="utf-8").write(s)
    for dp, _, fs in os.walk(dst):
        for f in fs:
            pth = os.path.join(dp, f)
            try:
                s = open(pth, encoding="utf-8").read()
            except UnicodeDecodeError:
                continue
            if "@@SRC:" in s:
                s = re.sub(r"@@SRC:(.*?)@@", lambda m: "cores/example/" + m.group(1).replace("EXAMPLE", "example"), s)
                open(pth, "w", encoding="utf-8").write(s)
    # the mark of an unchanged template: the hash of the folder as made, beside the version (it is not a build value: ci/keys.py leaves it out)
    t = open(os.path.join(dst, "core.toml"), encoding="utf-8").read()
    t, k = re.subn(r'(?m)^(version\s*=\s*"[^"]*".*\n)',
                   lambda m: m.group(1) + '# the hash of this folder as tools/new_core.py made it from the example: while it holds, lint warns and the releases say\n'
                   '# "unchanged example" (T321 S8). Delete the line, or change the core, and the mark is gone.\n'
                   'template     = "%s"\n' % trx64cfg.template_hash(cid), t, count=1)
    if k != 1:
        raise SystemExit("new_core: no version line in %s" % os.path.relpath(os.path.join(dst, "core.toml"), ROOT))
    open(os.path.join(dst, "core.toml"), "w", encoding="utf-8").write(t)
    # trx64.toml: the cores line (the first core replaces the example's list, a further one is added), the repository's name and the registry's
    tp = trx64cfg.path()
    t = open(tp).read()
    m = re.search(r'(?m)^cores\s*=\s*\[([^\]]*)\]', t)
    if not m:
        raise SystemExit("new_core: trx64.toml has no one-line `cores = [...]` in [fork]")
    have = re.findall(r'"([^"]+)"', m.group(1))
    first = have in ([], ["example"])
    cores = [cid] if first else have + [cid]
    t2 = t[:m.start()] + 'cores = [%s]' % ", ".join('"%s"' % c for c in cores) + t[m.end():]
    if first:
        # the seed may still carry the example's old name (trx64.toml is never changed by upstream, ci/upstream.toml)
        t2 = re.sub(r'(?m)^name\s*=\s*"(?:core-example|TRX64U-MC-CoreExample)"', 'name = "%s"' % repo.split("/")[-1], t2)
    open(tp, "w").write(trx64cfg.registry_current(t2))
    if not first:
        print("new_core: cores/%s (%s, ID %s), trx64.toml cores = [%s]; the five documents are the fork's and stay as they are" %
              (cid, name, four, ", ".join('"%s"' % c for c in cores)))
        print("next: python3 tools/layer2_ports.py check %s; git add cores/%s trx64.toml; commit; push" % (cid, cid))
        return 0
    up = trx64cfg.toml_load(os.path.join(ROOT, "ci", "upstream.toml"))["upstream"]["repository"]
    tdir = os.path.join(ROOT, "docs", "upstream", "templates")
    for s in SEEDS:
        p = os.path.join(tdir, s + ".in")
        if not os.path.exists(p):
            raise SystemExit("new_core: no template %s" % os.path.relpath(p, ROOT))
        t = open(p, encoding="utf-8").read()
        for k, v in (("@CORE_ID@", cid), ("@CORE_NAME@", name), ("@REPO@", repo), ("@UPSTREAM@", up), ("@FOUR_CC@", four)):
            t = t.replace(k, v)
        open(os.path.join(ROOT, s), "w", encoding="utf-8").write(t)
    print("new_core: cores/%s (%s, ID %s), trx64.toml cores = [\"%s\"], %s rendered for %s" % (cid, name, four, cid, ", ".join(SEEDS), repo))
    print("next: python3 tools/layer2_ports.py check %s; git add cores/%s trx64.toml %s; commit; push" % (cid, cid, " ".join(SEEDS)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
