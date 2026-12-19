#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The bitstream of one core (T279.1 P-4, D6): stage the blocks the core reads and the core, its overrides on top, then Vivado.
#
#   tools/build_core.sh <core id> [--stage-only] [--stop synth|place|route] [--out <dir>]
#
# Run it where `vivado` (2024.1) is on the PATH: inside your vivado-env image (tools/build_local.sh does that for you, as do the local and
# ephemeral runners). The stage is build/<id>/stage, MultiCore's tree shape (tools/sync_manifest.toml [stage]):
#   blocks/<b>/...                        -> stage/<stage path of b>/...      for every block of core.toml `blocks`
#   cores/<id>/ (without app/, sim/, override/) -> stage/cores/<id>/
#   cores/<id>/override/<b>/<path>       -> stage/<stage path of b>/<path>    the override wins (D6); each one is printed
# Vivado runs in stage/host with cores/<id>/build.tcl, else tools/build_core.tcl. Output in <out> (default build/<id>/out): <id>.bit,
# timing.rpt, utilization.rpt, route_status.rpt, vivado.log, wns.txt. Exit 1 when there is no bitstream or the setup slack is negative.
# core.toml may also set vhdl2008 (true: every .vhd of rtl is read with -vhdl2008), include_dirs (synth_design -include_dirs) and data_files (copied into
# Vivado's working directory: this script copies them into stage/host/ after the overrides and stops when a file of that name is there);
# build_core.tcl reads vhdl2008 and include_dirs from TRX_VHDL2008, TRX_INCLUDE_DIRS.
# --stage-only builds the stage and stops (no Vivado; what lint and the tests use).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
id="${1:?usage: tools/build_core.sh <core id> [--stage-only] [--stop synth|place|route] [--out <dir>]}"; shift
stage_only=0 stop=route out="$ROOT/build/$id/out"
while [ $# -gt 0 ]; do
  case "$1" in
    --stage-only) stage_only=1; shift ;;
    --stop) stop="$2"; shift 2 ;;
    --out) out="$2"; shift 2 ;;
    *) echo "build_core: unknown option $1" >&2; exit 2 ;;
  esac
done
cfg() { python3 -I - "$ROOT" "$id" "$1" <<'PY'
import sys
sys.path.insert(0, sys.argv[1] + "/tools")
import trx64cfg
c = trx64cfg.core(sys.argv[2])
v = c.get(sys.argv[3], "")
print(" ".join(v) if isinstance(v, list) else v)
PY
}
stagepath() { python3 -I - "$ROOT" "$1" <<'PY'
import sys
sys.path.insert(0, sys.argv[1] + "/tools")
import trx64cfg
m = trx64cfg.toml_load(sys.argv[1] + "/tools/sync_manifest.toml")["stage"]
if sys.argv[2] not in m:
    sys.exit("no block %s in tools/sync_manifest.toml [stage]" % sys.argv[2])
print(m[sys.argv[2]])
PY
}
[ -f "$ROOT/cores/$id/core.toml" ] || { echo "build_core: no cores/$id/core.toml" >&2; exit 1; }
[ -f "$ROOT/cores/$id/layer2_$id.v" ] || { echo "build_core: no cores/$id/layer2_$id.v" >&2; exit 1; }
blocks="$(cfg blocks)"
st="$ROOT/build/$id/stage"
rm -rf "$st"; mkdir -p "$st"
for b in $blocks; do
  [ -d "$ROOT/blocks/$b" ] || { echo "build_core: core.toml names the block $b, there is no blocks/$b" >&2; exit 1; }
  sp="$(stagepath "$b")"
  mkdir -p "$st/$sp"
  (cd "$ROOT/blocks/$b" && tar cf - --exclude=./FROM .) | (cd "$st/$sp" && tar xf -)
done
mkdir -p "$st/cores/$id"
(cd "$ROOT/cores/$id" && tar cf - --exclude=./app --exclude=./override --exclude=./sim .) | (cd "$st/cores/$id" && tar xf -)
n=0
if [ -d "$ROOT/cores/$id/override" ]; then
  while IFS= read -r f; do
    rel="${f#./}"; b="${rel%%/*}"; p="${rel#*/}"
    case " $blocks " in *" $b "*) ;; *) echo "build_core: the override $rel is for the block $b, which core.toml does not read" >&2; exit 1 ;; esac
    [ -f "$ROOT/blocks/$b/$p" ] || echo "build_core: NOTE the override $rel replaces no file of blocks/$b (it adds one)"
    sp="$(stagepath "$b")"
    mkdir -p "$(dirname "$st/$sp/$p")"
    cp "$ROOT/cores/$id/override/$rel" "$st/$sp/$p"
    echo "build_core: override cores/$id/override/$rel -> $sp/$p"
    n=$((n + 1))
  done < <(cd "$ROOT/cores/$id/override" && find . -type f | sort)
fi
for f in $(cfg data_files); do
  [ ! -e "$st/host/$(basename "$f")" ] || { echo "build_core: data file $f would replace the existing host/$(basename "$f")" >&2; exit 1; }
  cp "$ROOT/cores/$id/$f" "$st/host/"
done
echo "build_core: stage $st (blocks: $blocks; $n overrides)"
[ "$stage_only" = 0 ] || exit 0

command -v vivado >/dev/null 2>&1 || { echo "build_core: no vivado on the PATH (run it in your vivado-env image: tools/build_local.sh)" >&2; exit 1; }
tcl="../tools/build_core.tcl"
[ ! -f "$ROOT/cores/$id/build.tcl" ] || tcl="../cores/$id/build.tcl"
[ -f "$st/tools/build_core.tcl" ] || cp "$ROOT/tools/build_core.tcl" "$st/tools/build_core.tcl"
bd="build_$id"
export HOME="${HOME_VIVADO:-${TMPDIR:-/tmp}/vivado-home}"; mkdir -p "$HOME"
rc=0
mkdir -p "$st/host/$bd"   # Vivado opens -log before build_core.tcl makes the directory
(cd "$st/host" && env TRX_CORE="$id" TRX_BUILD="$bd" TRX_STOP="$stop" TRX_RTL="$(cfg rtl)" TRX_FEATURES="$(cfg features)" TRX_DEFS="$(cfg defs)" \
   TRX_VHDL2008="$(cfg vhdl2008)" TRX_INCLUDE_DIRS="$(cfg include_dirs)" \
   TRX_CACHE="${TRX_CACHE:-$ROOT/.cache}" vivado -mode batch -nojournal -log "$bd/vivado.log" -source "$tcl") || rc=$?
b="$st/host/$bd"
mkdir -p "$out"
for f in vivado.log timing.rpt utilization.rpt utilization_synth.rpt route_status.rpt "$id.bit"; do [ ! -f "$b/$f" ] || cp "$b/$f" "$out/"; done
[ "$rc" = 0 ] || { echo "build_core: Vivado exited $rc; see $out/vivado.log" >&2; exit 1; }
[ "$stop" = route ] || exit 0
[ -s "$out/$id.bit" ] && [ -f "$out/timing.rpt" ] || { echo "build_core: no bitstream; see $out/vivado.log" >&2; exit 1; }
wns="$({ grep -A2 'WNS(ns)' "$out/timing.rpt" || true; } | sed -n 3p | awk '{print $1}')"
echo "$id ${wns:-none}" > "$out/wns.txt"
echo "WNS ${wns:-?} ns"
awk -v w="${wns:-0}" 'BEGIN { exit !(w < 0) }' && { echo "build_core: timing failed (WNS $wns ns)" >&2; exit 1; }
echo "$out/$id.bit $(wc -c < "$out/$id.bit" | tr -d ' ') bytes"
