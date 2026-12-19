#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The scripts of the local build, with fake vivado and docker on the PATH (T301, CoreExample issue 1). No Vivado, no docker, a few seconds.
#
#   tests/tools/test_build_scripts.sh
#
# Works in a git copy of the working tree (tracked and new files). Checks:
#   S1  build_core.sh: the directory of vivado's -log exists when vivado runs, and out/vivado.log is there after a failed build
#   S2  build_local.sh: `docker run --init` (before the image), and exit 124 of the build prints its own line and is passed on
#   S5  l2.sh runs the model with stage/host as its working directory
#   S6  tb_l2.cpp says its picture checks are the example's
#   S8  pack_core.sh: a relative --bit is passed to the container as an absolute path; --app-only without --bit reaches the container too
#   T321 S4  pack_core.sh: the app's objects are reused with the same SDK and built from scratch when VERSION's commit or base archive moved
#   T321 S9  ci/bits.py stage: the published log and reports keep Vivado's "# Running On", "# Current directory" and "| Host" labels, not their values
#   I6  pack_core.sh: cor_pack.py gets --files only when core.toml names install_dir (the folder) or install_stage (build/<id>/files, which the
#       script fills from the repository's root after the folder was emptied); a script that fails or writes nothing stops the pack
set -uo pipefail
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
fails=0
check() { if [ "$1" = 0 ]; then echo "ok   $2"; else echo "FAIL $2"; fails=$((fails + 1)); fi; }
w="$t/repo"; mkdir -p "$w" "$t/bin"
(cd "$SRC" && git ls-files --cached --others --exclude-standard -z | tar --null -T - -cf -) | (cd "$w" && tar xf -)
(cd "$w" && git init -q && git add -A && git -c user.name=t -c user.email=t@t commit -q -m t)

# fake vivado: appends to the file of -log, as Vivado does, and fails when it cannot
cat > "$t/bin/vivado" <<'FAKE'
#!/bin/sh
while [ $# -gt 0 ]; do [ "$1" = -log ] && log="$2"; shift; done
echo "fake vivado in $PWD" >> "$log" || exit 3
env | grep "^TRX_" | sort >> "$log"
for f in "$PWD"/*.uc; do [ ! -f "$f" ] || echo "data file $(basename "$f") in $PWD" >> "$log"; done
exit 0
FAKE
# fake docker: `image inspect` succeeds, `run` records its arguments and exits with $FAKE_RC
cat > "$t/bin/docker" <<'FAKE'
#!/bin/sh
[ "$1" = image ] && exit 0
echo "$*" > "$FAKE_LOG"
exit "${FAKE_RC:-0}"
FAKE
chmod +x "$t/bin/vivado" "$t/bin/docker"

# S1
(cd "$w" && PATH="$t/bin:$PATH" HOME_VIVADO="$t/home" tools/build_core.sh example > "$t/s1.out" 2>&1); rc=$?
[ "$rc" = 1 ] && [ -s "$w/build/example/out/vivado.log" ] && grep -q "fake vivado in .*/stage/host" "$w/build/example/out/vivado.log"
check $? "S1 build_core.sh: vivado wrote its log (exit $rc, no bitstream), out/vivado.log exists"

# T329 S3: the build keys reach Vivado: vhdl2008 as true, include_dirs in the environment, the data file in stage/host before Vivado runs
mkdir -p "$w/cores/kt/rtl/inc"; cp -r "$w/cores/example/." "$w/cores/kt/"; mv "$w/cores/kt/layer2_example.v" "$w/cores/kt/layer2_kt.v"
echo 0 > "$w/cores/kt/rtl/inc/k.uc"
sed -e 's/^id .*/id = "kt"/' "$w/cores/example/core.toml" > "$w/cores/kt/core.toml"
printf 'vhdl2008 = true\ninclude_dirs = ["rtl/inc"]\ndata_files = ["rtl/inc/k.uc"]\n' >> "$w/cores/kt/core.toml"
(cd "$w" && PATH="$t/bin:$PATH" HOME_VIVADO="$t/home" tools/build_core.sh kt > "$t/s3.out" 2>&1)
l3="$w/build/kt/out/vivado.log"
grep -qx 'TRX_VHDL2008=True' "$l3" && grep -qx 'TRX_INCLUDE_DIRS=rtl/inc' "$l3" && grep -q 'data file k.uc in .*/stage/host' "$l3" && ! grep -q TRX_DATA_FILES "$l3"
check $? "T329 S3 build_core.sh: vhdl2008 and include_dirs reach Vivado, the data file is in stage/host"
mkdir -p "$w/cores/kt/rtl/dup"; echo 0 > "$w/cores/kt/rtl/dup/top.v"; mv "$w/cores/kt/rtl/dup/top.v" "$w/cores/kt/rtl/top.v"
sed -i.bak 's#^data_files = .*#data_files = ["rtl/top.v"]#' "$w/cores/kt/core.toml"
(cd "$w" && PATH="$t/bin:$PATH" HOME_VIVADO="$t/home" tools/build_core.sh kt --stage-only > "$t/s3b.out" 2>&1); rc=$?
[ "$rc" = 1 ] && grep -q "would replace the existing host/top.v" "$t/s3b.out"
check $? "T329 S3 build_core.sh: a data file named like a host file stops the build (exit $rc)"
rm -rf "$w/cores/kt" "$w/build/kt"

# S2
(cd "$w" && PATH="$t/bin:$PATH" FAKE_LOG="$t/s2.args" FAKE_RC=124 tools/build_local.sh example > "$t/s2.out" 2>&1); rc=$?
[ "$rc" = 124 ] && grep -q "exit 124" "$t/s2.out"
check $? "S2 build_local.sh: exit 124 is said and passed on (exit $rc)"
grep -Eq '^run --rm --init ' "$t/s2.args" 2>/dev/null
check $? "S2 build_local.sh: docker run --init"

# S5, S6
grep -Eq 'cd "\$stage/host" && nice -n 15 "\$cache/obj/Vlayer2_\$id"' "$w/cores/example/sim/l2/l2.sh" \
  && grep -Eq 'cd "\$stage/host" && nice -n 15 "\$d/obj/Vlayer2_\$id"' "$w/cores/example/sim/l2/l2.sh"
check $? "S5 l2.sh runs the bench and the controls in stage/host"
grep -q "picture checks below .* are the example's" "$w/cores/example/sim/l2/tb_l2.cpp"
check $? "S6 tb_l2.cpp header: the picture checks are the example's"

# S8: a relative --bit, from a subdirectory. The PATH holds only what the docker branch needs and the fake docker, so the branch runs also where
# riscv32-unknown-elf-g++ is installed (the build image of the lint job, a Mac with the compiler)
s8="$t/s8bin"; mkdir -p "$s8"; ln -s "$t/bin/docker" "$s8/docker"
for c in bash dirname basename id; do ln -s "$(command -v "$c")" "$s8/$c"; done
mkdir -p "$w/build/example/out"; : > "$w/build/example/out/example.bit"
(cd "$w/build" && PATH="$s8" FAKE_LOG="$t/s8.args" ../tools/pack_core.sh example --bit example/out/example.bit > "$t/s8.out" 2>&1); rc=$?
[ "$rc" = 0 ] && grep -q -- "--bit $w/build/example/out/example.bit" "$t/s8.args" && ! grep -q "must lie inside" "$t/s8.out"
check $? "S8 pack_core.sh: a relative --bit reaches the container as an absolute path (exit $rc)"
(cd "$w" && PATH="$s8" FAKE_LOG="$t/s8b.args" tools/pack_core.sh example --app-only > "$t/s8b.out" 2>&1); rc=$?
[ "$rc" = 0 ] && grep -q -- "pack_core.sh example --app-only" "$t/s8b.args"
check $? "S8 pack_core.sh: --app-only without --bit reaches the container (exit $rc)"
# T321 S4: a fake SDK (VERSION, descrec.py, app_build.py) and a compiler on the PATH, so the script runs here. The fake app_build.py says whether
# the object of the last link is still in --out ("reused") or not ("fresh"), then links.
sdk="$t/sdk"; mkdir -p "$sdk/tools" "$sdk/maps" "$w/.sdk"
printf 'sdk 9.9.9\nbase_api 4.2\nabi_major 4\ncommit aaaaaaaa\nbase_archive_sha256 %064d\n' 1 > "$sdk/VERSION"
cat > "$sdk/tools/descrec.py" <<'FAKE'
import sys
open(sys.argv[3], "wb").write(b"record")
FAKE
cat > "$sdk/tools/app_build.py" <<'FAKE'
import os, sys
out = sys.argv[sys.argv.index("--out") + 1]
os.makedirs(out, exist_ok=True)
seen = os.path.exists(os.path.join(out, "obj.o"))
open(os.environ["FAKE_LOG"], "a").write("reused\n" if seen else "fresh\n")
for f in ("obj.o", "app.bin", "app.elf"):
    open(os.path.join(out, f), "w").write("x")
FAKE
printf '#!/bin/sh\nexit 0\n' > "$t/bin/riscv32-unknown-elf-g++"; chmod +x "$t/bin/riscv32-unknown-elf-g++"
rel="$(sed -n 's/^sdk_release=//p' "$w/sdk.pin")"
printf '{"sdk_release": "%s"}\n' "$rel" > "$w/.sdk/BUILT.json"; echo "$sdk" > "$w/.sdk/CURRENT"
s4() { (cd "$w" && PATH="$t/bin:$PATH" FAKE_LOG="$t/s4.log" tools/pack_core.sh example --app-only > "$t/s4.out" 2>&1); }
: > "$t/s4.log"
s4 && s4; rc=$?
[ "$rc" = 0 ] && [ "$(tr '\n' ' ' < "$t/s4.log")" = "fresh reused " ]
check $? "T321 S4 pack_core.sh: the same SDK reuses the app's objects (exit $rc, $(tr '\n' ' ' < "$t/s4.log"))"
sed -i.bak 's/^commit aaaaaaaa$/commit bbbbbbbb/' "$sdk/VERSION"
: > "$t/s4.log"; s4; rc=$?
[ "$rc" = 0 ] && [ "$(cat "$t/s4.log")" = fresh ] && grep -q "built from scratch" "$t/s4.out"
check $? "T321 S4 pack_core.sh: another VERSION commit builds the app from scratch (exit $rc, $(cat "$t/s4.log"))"
sed -i.bak "s/^base_archive_sha256 .*/base_archive_sha256 $(printf '%064d' 2)/" "$sdk/VERSION"
: > "$t/s4.log"; s4 && s4; rc=$?
[ "$rc" = 0 ] && [ "$(tr '\n' ' ' < "$t/s4.log")" = "fresh reused " ]
check $? "T321 S4 pack_core.sh: another base archive builds from scratch once, then reuses (exit $rc, $(tr '\n' ' ' < "$t/s4.log"))"
# I6: the fake SDK of T321 S4 with a fake cor_pack.py that writes its pack-large arguments to $FAKE_COR, and a bitstream that is not empty
cat > "$sdk/tools/cor_pack.py" <<'FAKE'
import os, sys
if sys.argv[1] == "pack-large":
    open(os.environ["FAKE_COR"], "w").write(" ".join(sys.argv[1:]) + " \n")
    open(sys.argv[sys.argv.index("-o") + 1], "wb").write(b"cor")
FAKE
printf 'bit' > "$w/build/example/out/example.bit"
p6() { (cd "$w" && PATH="$t/bin:$PATH" FAKE_LOG="$t/p6.log" FAKE_COR="$t/p6.args" tools/pack_core.sh "$1" --bit "$w/build/example/out/example.bit" > "$t/p6.out" 2>&1); }
p6 example; rc=$?
[ "$rc" = 0 ] && grep -q "^pack-large -o $w/build/example/example.cor --id example " "$t/p6.args" && ! grep -q -- "--files" "$t/p6.args"
check $? "I6 pack_core.sh: a core without install keys packs without --files (exit $rc)"
mkdir -p "$w/cores/ik/inst" "$w/cores/ik/gen"; cp -r "$w/cores/example/." "$w/cores/ik/"; echo n > "$w/cores/ik/inst/NOTICE"
sed -e 's/^id .*/id = "ik"/' "$w/cores/example/core.toml" > "$w/cores/ik/core.toml"; echo 'install_dir = "inst"' >> "$w/cores/ik/core.toml"
p6 ik; rc=$?
[ "$rc" = 0 ] && grep -q -- " --files $w/cores/ik/inst " "$t/p6.args"
check $? "I6 pack_core.sh: install_dir goes to --files as the committed folder (exit $rc)"
printf 'import os, sys\nopen(os.path.join(sys.argv[2], "NOTICE"), "w").write(" ".join(sys.argv[1:] + [os.getcwd()]))\n' > "$w/cores/ik/gen/make.py"
sed -i.bak 's#^install_dir = .*#install_stage = "gen/make.py"#' "$w/cores/ik/core.toml"
mkdir -p "$w/build/ik/files"; echo old > "$w/build/ik/files/stale"
p6 ik; rc=$?
[ "$rc" = 0 ] && grep -q -- " --files $w/build/ik/files " "$t/p6.args" && [ ! -e "$w/build/ik/files/stale" ] \
  && [ "$(cat "$w/build/ik/files/NOTICE" 2>/dev/null)" = "ik build/ik/files $(cd "$w" && pwd -P)" ]
check $? "I6 pack_core.sh: install_stage fills the emptied build/<id>/files from the root, which goes to --files (exit $rc)"
printf 'import sys\n' > "$w/cores/ik/gen/make.py"
p6 ik; rc=$?
[ "$rc" = 1 ] && grep -q "wrote no file into build/ik/files" "$t/p6.out"
check $? "I6 pack_core.sh: an install_stage that writes no file stops the pack (exit $rc)"
printf 'import sys\nsys.exit(3)\n' > "$w/cores/ik/gen/make.py"
p6 ik; rc=$?
[ "$rc" = 1 ] && grep -q "install_stage cores/ik/gen/make.py failed" "$t/p6.out"
check $? "I6 pack_core.sh: an install_stage that fails stops the pack (exit $rc)"
rm -rf "$w/cores/ik" "$w/build/ik"
# T321 S9 (review): what a green build publishes names neither the machine nor the folder Vivado ran in
b9="$t/s9/out"; mkdir -p "$b9"
printf 'bit' > "$b9/example.bit"
printf '#-----\n# Running On        : buildhost-7\n# Current directory: /cache/gameboy/work/src/build\nPhase 1 Build\n' > "$b9/vivado.log"
printf '| Tool Version : Vivado v.2024.1\n| Host         : 3f2a running 64-bit Ubuntu\n| Block RAM Tile | 10 |\n' > "$b9/utilization.rpt"
(cd "$w" && python3 -I ci/bits.py stage example --build "$b9" --to "$t/s9/to" --entry example-0123456789abcdef > "$t/s9.out" 2>&1); rc=$?
e9="$t/s9/to/example-0123456789abcdef"
[ "$rc" = 0 ] && ! gzip -dc "$e9/vivado.log.gz" | grep -q -e buildhost -e /cache/gameboy && gzip -dc "$e9/vivado.log.gz" | grep -qx '# Running On: <redacted>' \
  && grep -qx '| Host: <redacted>' "$e9/utilization.rpt" && ! grep -q 3f2a "$e9/utilization.rpt" && grep -q 'Block RAM Tile' "$e9/utilization.rpt" \
  && gzip -dc "$e9/vivado.log.gz" | grep -qx 'Phase 1 Build'
check $? "T321 S9 bits.py stage: the log and the report keep the header labels, not the machine and the folder (exit $rc)"
[ "$fails" = 0 ] && echo "test_build_scripts: PASS" || { echo "test_build_scripts: $fails FAIL"; exit 1; }
