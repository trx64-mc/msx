#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# WP-R2's equivalence bench (docs/specs/msx-architecture.md 4.5, 9.2):  nv.sh [--quick]
# The vendored nvram + nvram_hps (the copy as compiled until R2, rtl/patched/nvram.sv) with a scripted Main_MiSTer and HPS against msx_devram + the app model (nv_app.cc), both on the real device
# modules (RTC, Matsushita, S1985): the same machine run, DIRTY and ALL saves, loads; the images byte for byte, the dirty bits, system memory after a load, a second save equal to the first, the reset contract
# (LOST), the gate shut again after the window; msx_devram's FLASH readback, a FLMAP write behind a waiting mark, overlapping flash areas. Six scenarios (machine RAMs only, flash cartridges,
# SRAM cartridges, SRAM only, flash on B, overlapping areas). Controls 1-8 each must turn it red (tb_nv.cpp header).
# Night mode only (a Verilator model build). Needs verilator, a C++ compiler.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
quick=""; [ "${1:-}" = "--quick" ] && quick="--rounds 2"
W="$(mktemp -d "${TMPDIR:-/tmp}/msx-nv.XXXXXX")"; trap 'rm -rf "$W"' EXIT
"$HERE/build.sh" "$W/m" || { echo "FAIL  build"; exit 1; }
fails=0
if "$W/m/tb_nv" $quick > "$W/run.log" 2>&1; then echo "pass  equivalence: $(tail -1 "$W/run.log")"; else grep -E '^FAIL' "$W/run.log" | head -20; echo "FAIL  equivalence"; fails=$((fails + 1)); fi
for c in 1 2 3 4 5 6 7 8; do
  if "$W/m/tb_nv" --control "$c" $quick > /dev/null 2>&1; then echo "FAIL  control $c does not turn the bench red"; fails=$((fails + 1)); else echo "pass  control $c is red"; fi
done
[ "$fails" = 0 ] || { echo "nv.sh: $fails check(s) FAILED"; exit 1; }
echo "nv.sh: green"
