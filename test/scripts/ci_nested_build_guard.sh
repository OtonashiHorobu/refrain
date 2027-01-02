#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
#
# Shell regression coverage for the nested-build guard in scripts/ci.sh.
# Uses only bash, a temporary PATH of stub executables and a temporary Conan
# home with the expected profile; no build tree or Conan cache is needed.
# Run directly or through scripts/ci.sh --policy-only.

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
CI="$ROOT/scripts/ci.sh"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
SHIM_DIR="$TMP/shims"
SHIM_LOG="$TMP/calls.log"
mkdir -p "$SHIM_DIR"
: >"$SHIM_LOG"
# Isolate profile lookup so the bootstrap branch never runs before conan.
CONAN_HOME="$TMP/conan2"
export CONAN_HOME
mkdir -p "$CONAN_HOME/profiles"
: >"$CONAN_HOME/profiles/${REFRAIN_CONAN_PROFILE:-gcc-release}"
export SHIM_EXIT=77
export PATH="$SHIM_DIR:$PATH"
export REFRAIN_CI_NESTED_GUARD_TEST=1

# Record every policy or build tool call and stop it immediately. A guarded
# refusal produces an empty log, so the test fails if any tool ran first.
for tool in conan cmake cc c++ gcc g++ clang clang++ ninja make gmake ctest \
            clang-format python3; do
    if [[ "$tool" == python3 ]]; then
        status=0
    else
        status="$SHIM_EXIT"
    fi
    cat >"$SHIM_DIR/$tool" <<EOF
#!/bin/sh
printf '%s %s\n' '$tool' "\$*" >>'$SHIM_LOG'
exit $status
EOF
    chmod 755 "$SHIM_DIR/$tool"
done

fail() { printf 'ci_nested_build_guard: %s\n' "$*" >&2; exit 1; }
reset_log() { : >"$SHIM_LOG"; }
build_tools='^(conan|cmake|cc|c\+\+|gcc|g\+\+|clang|clang\+\+|ninja|make|gmake|ctest|clang-format) '

# A supervised job without an opt-out is refused before any tool runs.
reset_log
set +e
REFRAIN_WORK_SLOT_HELD=1 bash "$CI" >"$TMP/out" 2>"$TMP/err"
STATUS=$?
set -e
[[ "$STATUS" -ne 0 ]] || fail "nested build without an opt-out was accepted"
if [[ -s "$SHIM_LOG" ]]; then
    echo "tools invoked before refusal:" >&2
    cat "$SHIM_LOG" >&2
    fail "nested build invoked a tool before refusing"
fi
grep -q 'REFRAIN_WORK_SLOT_HELD' "$TMP/err" \
    || fail "refusal did not name REFRAIN_WORK_SLOT_HELD"

# --policy-only is allowed inside a supervised job and starts no build tool.
reset_log
set +e
REFRAIN_WORK_SLOT_HELD=1 bash "$CI" --policy-only >"$TMP/out" 2>"$TMP/err"
STATUS=$?
set -e
[[ "$STATUS" -eq 0 ]] || fail "--policy-only was refused (exit $STATUS)"
grep -q 'policy gates OK' "$TMP/out" \
    || fail "--policy-only did not reach the policy gate summary"
if grep -Eq "$build_tools" "$SHIM_LOG"; then
    cat "$SHIM_LOG" >&2
    fail "--policy-only invoked a build tool"
fi

# --skip-build is allowed inside a supervised job: it reaches the Conan step,
# where the stub stops the run before any compiler starts.
reset_log
set +e
REFRAIN_WORK_SLOT_HELD=1 bash "$CI" --offline --skip-build >"$TMP/out" 2>"$TMP/err"
STATUS=$?
set -e
[[ "$STATUS" -eq 77 ]] || fail "--skip-build did not reach the stubbed Conan step (exit $STATUS)"
grep -q '^conan ' "$SHIM_LOG" || fail "--skip-build was refused before Conan"
if grep -Eq '^(cmake|cc|c\+\+|gcc|g\+\+|clang|clang\+\+|ninja|make|gmake|ctest|clang-format) ' "$SHIM_LOG"; then
    cat "$SHIM_LOG" >&2
    fail "--skip-build invoked CMake or a compiler"
fi

# Direct usage without REFRAIN_WORK_SLOT_HELD still reaches the Conan step.
reset_log
set +e
env -u REFRAIN_WORK_SLOT_HELD bash "$CI" --offline >"$TMP/out" 2>"$TMP/err"
STATUS=$?
set -e
[[ "$STATUS" -eq 77 ]] || fail "direct CI invocation did not reach Conan (exit $STATUS)"
grep -q '^conan ' "$SHIM_LOG" || fail "direct CI invocation did not reach Conan"
if grep -q 'REFRAIN_WORK_SLOT_HELD' "$TMP/err"; then
    fail "direct CI invocation emitted the nested-build refusal"
fi

echo "ci_nested_build_guard: 4 case(s) OK"
