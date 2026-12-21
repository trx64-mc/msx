#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Step 1 of the matrix, one leg per group of ci/dispatch.py (T279.1 D4). Runs on a laptop as well: `ci/lint.sh tree`, `ci/lint.sh core:example`.
#
#   tree        trx64.toml (tools/trx64cfg.py check), path ownership (tools/check_ownership.py: upstream red for a changed fork path; a fork
#               lists the upstream paths it changed since the merge-base with upstream's main, and the overrides whose upstream file moved;
#               tests/tools/test_check_ownership.py, tests/tools/test_trx64cfg.py; the build and install keys of core.toml: tests/tools/test_build_keys.py,
#               tests/tools/test_install_keys.py), no @NAME@ left in the seeds, the workflow
#               rules (ci/check_workflows.py), every FROM names files that exist, tools/new_core.py makes a core that owns its copies of the
#               example's RTL and bench (tests/tools/test_new_core.py), the local build scripts with fake vivado and docker
#               (tests/tools/test_build_scripts.sh), the SDK that deliver.json names (tests/tools/test_sdk_built.py), the deliver folders ci/release.py finds (tests/tools/test_release_dirs.py), the registration at the registry (tests/tools/test_registry_register.py), the PLLE2_BASE model of the example's unisim.v where verilator and iverilog are installed
#               (tests/sim/pll_model.sh), the syntax of every Python and shell file (shellcheck and actionlint too where they are installed)
#   core:<id>   core.toml, the ports of layer2_<id> against the contract, the stage of tools/build_core.sh, and the app against the pinned SDK:
#               the menu record (descrec.py compile) and the TOML A and B (app_build.py build --dry-run), the app's host tests
#               (cores/<id>/app/tests/test_*.cc, where a host C++ compiler is installed), the layer2 bench of the core (cores/<id>/sim/l2/l2.sh:
#               layer2_<id>.v against the host's side, with its controls) where verilator is installed; and two warnings: the icon is the
#               example's, the core is the example's content unchanged under a new name (core.toml `template`, tools/new_core.py)
set -euo pipefail
# shellcheck source=lib.sh
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
group="${1:?usage: ci/lint.sh tree | core:<id>}"
red=0
step() { echo "--- $*"; }
bad() { echo "LINT RED: $*"; red=1; }
# a warning: the run stays green; on GitHub it is an annotation of the run too
warn() { echo "LINT WARNING: $*"; [ -z "${GITHUB_ACTIONS:-}" ] || echo "::warning::$*"; }
# T321 P5: in a fork, the upstream paths it changed and the overrides whose upstream file moved are a list for the author, never a gate (lint runs
# check_ownership.py without --strict): one warning, an annotation of the run on GitHub, and the whole list in the run's summary
ownership_warn() {
  local list n
  list="$(printf '%s\n' "$1" | grep -E '^upstream path changed by this fork: |^override .* - (UPSTREAM MOVED|no such upstream file)' || true)"
  [ -n "$list" ] || return 0
  n="$(printf '%s\n' "$list" | wc -l | tr -d ' ')"
  warn "path ownership: $n upstream path(s) or override(s) of this fork can conflict at the next upstream merge (the list: the run summary, the lint log; docs/upstream/layout.md)"
  [ -z "${GITHUB_STEP_SUMMARY:-}" ] || {
    echo "### Path ownership"
    echo
    echo "What this fork changed of upstream's paths, and the overrides whose upstream file moved: the next merge of an upstream release can conflict here. A list, not a gate."
    echo
    printf '%s\n' "$list" | sed 's/^/- /'
  } >> "$GITHUB_STEP_SUMMARY"
}
cd "$ROOT"

case "$group" in
  tree)
    step "trx64.toml"
    python3 -I tools/trx64cfg.py check || bad "trx64.toml"
    for c in $(cfg fork.cores); do [ -f "cores/$c/core.toml" ] || bad "trx64.toml names the core $c, there is no cores/$c/core.toml"; done
    step "path ownership (ci/upstream.toml)"
    own="$(python3 -I tools/check_ownership.py 2>&1)" && own_rc=0 || own_rc=$?
    printf '%s\n' "$own"
    [ "$own_rc" = 0 ] || bad "path ownership"
    ownership_warn "$own"
    python3 -I tests/tools/test_check_ownership.py || bad "tests/tools/test_check_ownership.py"
    python3 -I tests/tools/test_trx64cfg.py || bad "tests/tools/test_trx64cfg.py"
    python3 -I tests/tools/test_build_keys.py || bad "tests/tools/test_build_keys.py"
    python3 -I tests/tools/test_install_keys.py || bad "tests/tools/test_install_keys.py"
    step "the seeds carry no placeholder"
    for s in README.md BUILD.md CONTRIBUTING.md PROVENANCE.md LICENSING.md; do
      [ -f "$s" ] || { bad "no $s (tools/new_core.py writes it)"; continue; }
      ! grep -n -E '@[A-Z][A-Z0-9_]*@' "$s" || bad "$s holds a placeholder: render it with tools/new_core.py"
    done
    step "workflows"
    python3 -I ci/check_workflows.py || bad "workflow rules"
    step "every FROM names files that exist"
    while IFS= read -r f; do
      dir="$(dirname "$f")"
      python3 -I - "$f" "$dir" <<'PY' || bad "$f"
import os, re, sys
sys.path.insert(0, "tools")
import trx64cfg
t = trx64cfg.toml_load(sys.argv[1])
miss = [x for x in (re.sub(r" \(from .*\)$", "", f) for f in t.get("files", [])) if not os.path.exists(os.path.join(sys.argv[2], x))]
if miss:
    sys.exit("%s names files that are not there: %s" % (sys.argv[1], ", ".join(miss[:5])))
PY
    done < <(git ls-files '*FROM' | grep -E '(^|/)FROM$')
    step "tools/new_core.py (the new core owns its copies of the example's RTL and bench)"
    python3 -I tests/tools/test_new_core.py || bad "tools/new_core.py"
    step "deliver.json names the SDK that was built (T279.1 D19)"
    python3 -I tests/tools/test_sdk_built.py || bad "tests/tools/test_sdk_built.py"
    step "ci/release.py finds the deliver folders of one core and of several"
    python3 -I tests/tools/test_release_dirs.py || bad "tests/tools/test_release_dirs.py"
    step "the registration at the registry (fake GitHub)"
    python3 -I tests/tools/test_registry_register.py || bad "tests/tools/test_registry_register.py"
    step "the local build scripts (fake vivado and docker)"
    bash tests/tools/test_build_scripts.sh || bad "tests/tools/test_build_scripts.sh"
    if command -v verilator > /dev/null && command -v iverilog > /dev/null; then
      step "the PLLE2_BASE model of unisim.v"
      bash tests/sim/pll_model.sh || bad "tests/sim/pll_model.sh"
    else echo "(no verilator and iverilog here: the PLLE2_BASE model is not checked)"; fi
    step "syntax"
    while IFS= read -r f; do python3 -m py_compile "$f" 2>&1 || bad "$f"; done < <(git ls-files '*.py')
    while IFS= read -r f; do bash -n "$f" || bad "$f"; done < <(git ls-files '*.sh')
    if command -v shellcheck > /dev/null; then
      git ls-files 'ci/*.sh' 'tools/*.sh' 'runners/*.sh' 'vivado/*.sh' 'ci/ephemeral/*.sh' | xargs shellcheck -x -S warning || bad "shellcheck"
    else echo "(no shellcheck here)"; fi
    if command -v actionlint > /dev/null; then actionlint || bad "actionlint"; else echo "(no actionlint here)"; fi ;;
  core:*)
    id="${group#core:}"
    step "core.toml of $id"
    python3 -I - "$ROOT" "$id" <<'PY' || bad "cores/$id/core.toml"
import os, sys
sys.path.insert(0, os.path.join(sys.argv[1], "tools"))
import trx64cfg
c = trx64cfg.core(sys.argv[2])
for k in ("rtl", "icon"):
    for f in (c.get(k) or []) if isinstance(c.get(k), list) else [c.get(k)] if c.get(k) else []:
        if not os.path.exists(os.path.join(sys.argv[1], "cores", sys.argv[2], f)):
            sys.exit("core.toml %s names %s, which is not there" % (k, f))
print("core %s: %s %s, blocks %s" % (c["id"], c["name"], c["version"], " ".join(c["blocks"])))
PY
    # the two marks of a core that is still the example (T321 S8, GameBoy fork audit A30, A35): warnings, so a fresh fork's first run stays green
    if [ "$id" != example ]; then
      ic="$(python3 -I - "$ROOT" "$id" <<'PY'
import os, sys
sys.path.insert(0, os.path.join(sys.argv[1], "tools"))
import trx64cfg
c, e = trx64cfg.core(sys.argv[2]), trx64cfg.core("example") if os.path.exists(os.path.join(sys.argv[1], "cores", "example", "core.toml")) else {}
mine = os.path.join(sys.argv[1], "cores", sys.argv[2], c.get("icon") or "-")
theirs = os.path.join(sys.argv[1], "cores", "example", e.get("icon") or "-")
same = os.path.isfile(mine) and os.path.isfile(theirs) and open(mine, "rb").read() == open(theirs, "rb").read()
print(("icon " if same else "") + ("template" if trx64cfg.template_unchanged(sys.argv[2]) else ""))
PY
)" || bad "cores/$id: the icon and template check"
      case "$ic" in *icon*) warn "cores/$id: the icon is the example's (cores/example/logo/icon.rgb565): draw the core's own (logo/, docs/upstream/example-core.md)";; esac
      case "$ic" in *template*) warn "cores/$id is the example unchanged under a new name (core.toml template): the releases of $id say so until the core is changed";; esac
    fi
    step "the ports of layer2_$id"
    python3 -I tools/layer2_ports.py check "$id" || bad "layer2_$id ports"
    step "the stage (tools/build_core.sh --stage-only)"
    tools/build_core.sh "$id" --stage-only || bad "stage"
    step "the app against the pinned SDK"
    if sdk_ready; then
      A="cores/$id/app" T="$HANDOFF/lint-$id"; rm -rf "$T"; mkdir -p "$T"
      maps=(--maps "$SDK/maps"); [ -z "$(ls "$A"/*.map.toml 2>/dev/null)" ] || maps+=(--maps "$A")
      python3 -I "$SDK_TOOLS/descrec.py" compile "$A/desc.toml" "$T/desc.bin" "${maps[@]}" --sizes "$A/sdk.toml" > /dev/null || bad "desc.toml"
      [ ! -s "$T/desc.bin" ] || python3 -I "$SDK_TOOLS/app_build.py" build --sdk "$SDK" --toml-b "$A/sdk.toml" --out "$T/app" --src "$A/lib" \
        --record "$T/desc.bin" --dry-run || bad "the TOML A and B against the SDK"
      # the app's host tests (app/tests/test_*.cc): the core's library compiled natively against the SDK's include/ and the driver table of its TOML A
      tests=(); for f in "$A"/tests/test_*.cc; do [ ! -f "$f" ] || tests+=("$f"); done
      cxx="${CXX_HOST:-$(command -v c++ || command -v g++ || true)}"
      if [ "${#tests[@]}" -gt 0 ] && [ -z "$cxx" ]; then echo "(no host C++ compiler here: the app's host tests of $id did not run)"
      elif [ "${#tests[@]}" -gt 0 ]; then
        step "the app's host tests of $id ($A/tests)"
        mkdir -p "$T/drv"
        if python3 -I "$SDK_TOOLS/descrec.py" drivers "$A/gateware.toml" "$T/drv" "${maps[@]}" > /dev/null; then
          for f in "${tests[@]}"; do
            n="$(basename "$f" .cc)"
            std=gnu++11; grep -q "<filesystem>" "$f" && std=gnu++17   # the target builds the app as gnu++11 (SDK mk/app.mk)
            if "$cxx" -std=$std -Wall -I"$SDK/include" -I"$T/drv" -I"$A/lib" "$f" "$A"/lib/*.cc -o "$T/$n" > "$T/$n.log" 2>&1; then
              "$T/$n" || bad "$f"
            else tail -20 "$T/$n.log"; bad "$f does not build"; fi
          done
        else bad "the driver table of $A/gateware.toml (descrec.py drivers)"; fi
      fi
    else bad "no SDK (tools/sdk_pin.py --fetch)"; fi
    if [ -x "cores/$id/sim/l2/l2.sh" ]; then
      step "the layer2 bench of $id (cores/$id/sim/l2/l2.sh)"
      if command -v verilator > /dev/null; then "cores/$id/sim/l2/l2.sh" || bad "the layer2 bench of $id"
      else echo "(no verilator here: the layer2 bench of $id did not run)"; fi
    fi ;;
  *) echo "usage: ci/lint.sh tree | core:<id>"; exit 2 ;;
esac
[ "$red" = 0 ] || { echo "LINT RED: $group"; exit 1; }
echo "lint $group: green"
