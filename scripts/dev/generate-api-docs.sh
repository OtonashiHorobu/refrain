#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
#
# Generate the public C++ API reference from the headers under include/ with
# Doxygen, into a build directory that git ignores.
#
# The committed configuration is docs/api/Doxyfile. This script is the supported
# entry point because it passes absolute paths through a temporary overlay: a
# bare doxygen run resolves its output directory, warning log and strip root
# against the current working directory, and doxygen ignores `TAG=value`
# arguments on the command line, so the overlay is the only way to run the
# configuration from outside the repository root.
#
#   scripts/dev/generate-api-docs.sh
#       Generate into build/api-docs and report the page count and warnings.
#   scripts/dev/generate-api-docs.sh --out DIR
#       Generate into DIR instead.
#   scripts/dev/generate-api-docs.sh --check
#       Generate twice into temporary directories, compare the trees and report
#       any difference. Two runs over one tree must be byte-identical, otherwise
#       the artifact carries machine state. Never writes into the build tree.
#
# Environment:
#   DOXYGEN   doxygen executable to use, default: doxygen on PATH.
#
# Warnings go to the log file beside the HTML and are normalised to
# repository-relative paths, so a published log does not describe one machine.
# The reference build treats them as a report, not as an error: an upstream
# change in the comment parser must not break the whole documentation job.

set -euo pipefail

# Sorting and byte comparison decide the reproducibility check, so the locale
# must not change them.
export LC_ALL=C

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
DOXYFILE="$ROOT/docs/api/Doxyfile"

say() { printf '%s\n' "$*"; }
die() { printf 'generate-api-docs: %s\n' "$*" >&2; exit 1; }

usage() {
    cat <<'EOF'
usage: scripts/dev/generate-api-docs.sh [--out DIR] [--check] [--help]

  --out DIR   write the reference into DIR (default: build/api-docs)
  --check     generate twice and compare, to prove the output is reproducible
  --help      show this text
EOF
}

OUT=""
MODE=generate
while [ $# -gt 0 ]; do
    case "$1" in
        --out)
            [ $# -ge 2 ] || die "--out needs a directory"
            OUT="$2"
            shift 2
            ;;
        --check)
            MODE=check
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            printf 'generate-api-docs: unknown argument: %s\n' "$1" >&2
            usage >&2
            exit 1
            ;;
    esac
done

DOXYGEN="${DOXYGEN:-doxygen}"
command -v "$DOXYGEN" >/dev/null 2>&1 || die "doxygen not found: install it or set DOXYGEN"
[ -f "$DOXYFILE" ] || die "missing configuration: docs/api/Doxyfile"
[ -d "$ROOT/include/refrain" ] || die "public headers not found under include/"

DOXYGEN_VERSION="$("$DOXYGEN" --version 2>/dev/null | head -1)"

# One run of the reference into $1, which is created fresh so a previous run
# cannot leave a page behind and make the tree look reproducible.
run_doxygen() {
    local dest="$1" overlay rc
    mkdir -p "$dest"
    overlay="$(mktemp "${TMPDIR:-/tmp}/refrain-api-docs.XXXXXX.conf")"
    # A bare relative WARN_LOGFILE is not resolved against OUTPUT_DIRECTORY by
    # every supported version, so both paths are absolute here.
    # INPUT and USE_MDFILE_AS_MAINPAGE are repeated as absolute paths because
    # doxygen resolves them against the current directory, and the script may be
    # invoked from anywhere in the tree or outside it.
    cat > "$overlay" <<EOF
@INCLUDE = $DOXYFILE
INPUT = $ROOT/docs/api/README.md $ROOT/include
USE_MDFILE_AS_MAINPAGE = $ROOT/docs/api/README.md
OUTPUT_DIRECTORY = $dest
GENERATE_TAGFILE = $dest/refrain.tag
WARN_LOGFILE = $dest/warnings.log
STRIP_FROM_PATH = $ROOT
EOF
    # doxygen writes warnings before it exits and exits 0 for a warning-only
    # run, so the exit status here only reports a real failure.
    rc=0
    "$DOXYGEN" "$overlay" >/dev/null 2>&1 || rc=$?
    rm -f "$overlay"
    [ "$rc" -eq 0 ] || die "doxygen failed with status $rc; run it directly for its output"
    normalize_warnings "$dest/warnings.log"
    [ -f "$dest/html/index.html" ] || die "no index page produced in $dest/html"
}

# Replace the machine-specific prefix with nothing so a warning line names a
# repository path. Lines that do not start under the repository are left alone.
normalize_warnings() {
    local log="$1"
    [ -f "$log" ] || : > "$log"
    local tmp
    tmp="$(mktemp "${TMPDIR:-/tmp}/refrain-warnings.XXXXXX")"
    sed "s#^$ROOT/##" "$log" > "$tmp" && mv "$tmp" "$log"
}

count_warnings() {
    awk 'NF { n++ } END { print n + 0 }' "$1"
}

# Report a path inside the repository relative to its root, so the generation log
# published beside the artifact describes the tree rather than one checkout.
display_path() {
    case "$1" in
        "$ROOT"/*) printf '%s\n' "${1#"$ROOT"/}" ;;
        *) printf '%s\n' "$1" ;;
    esac
}

case "$MODE" in
    generate)
        OUT="${OUT:-$ROOT/build/api-docs}"
        case "$OUT" in
            /*) ;;
            *) OUT="$PWD/$OUT" ;;
        esac
        rm -rf "$OUT"
        run_doxygen "$OUT"
        pages="$(find "$OUT/html" -name '*.html' | wc -l | tr -d ' ')"
        warnings="$(count_warnings "$OUT/warnings.log")"
        say "API reference: $DOXYGEN_VERSION"
        say "  output    $(display_path "$OUT/html") ($pages pages)"
        say "  tag file  $(display_path "$OUT/refrain.tag")"
        say "  warnings  $warnings, in $(display_path "$OUT/warnings.log")"
        if [ "$warnings" -ne 0 ]; then
            say "  first warning: $(head -1 "$OUT/warnings.log")"
        fi
        ;;
    check)
        work="$(mktemp -d "${TMPDIR:-/tmp}/refrain-api-docs-check.XXXXXX")"
        # The second run goes through a different absolute path on purpose: an
        # output location that leaks into the pages fails the comparison.
        run_doxygen "$work/a/html-root"
        run_doxygen "$work/b/html-root"
        if diff -r -q "$work/a" "$work/b" > "$work/drift" 2>&1; then
            say "reproducible: $DOXYGEN_VERSION produced identical trees for two runs"
            rm -rf "$work"
        else
            say "not reproducible: the two trees differ"
            sed 's/^/  /' "$work/drift" | head -20
            say "  kept for inspection: $work"
            exit 1
        fi
        ;;
esac
