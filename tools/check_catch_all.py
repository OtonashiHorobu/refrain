#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
#
# Guard every `catch (...)` site against silent exception swallowing.
#
# Each site must declare one category through its code or an explanatory
# comment:
#
#   rethrow       - propagates with `throw;` or `std::rethrow_exception`
#   boundary      - converts the failure into a typed error value
#   accounted     - records a bounded diagnostic through a logger or counter
#   cleanup-only  - `// cleanup-only: <reason>` explains why swallowing is
#                   required on a path that cannot propagate or log
#
# An explicit reviewed baseline covers the few intentional silences whose
# handler cannot emit a diagnostic. Every baseline entry must point at an
# existing `catch (...)` line so stale entries fail the check.

from __future__ import annotations

import argparse
import collections
import pathlib
import re
import sys
import tempfile

ROOTS = ("src", "include", "mods", "test")
EXTENSIONS = frozenset({".c", ".cc", ".cpp", ".cxx", ".h", ".hpp"})
CATCH_RE = re.compile(r"\bcatch\s*\(\s*\.\.\.\s*\)")
CLEANUP_RE = re.compile(r"//\s*cleanup-only\s*:\s*(\S.{19,})")

RETHROW_RE = re.compile(r"(?<![.\w])throw\s*;|std::rethrow_exception\s*\(")
BOUNDARY_RE = re.compile(
    r"std::unexpected|make_error\s*\(|\bfail\s*\(|set_error\s*\(|"
    r"set_status\s*\(|maintenance_exception\s*\(|record_callback_failure\s*\(|"
    r"callback_status\s*=|disposed\s*=|errors\s*\[|errors\.push_back|"
    r"return\s+(?:false|nullptr|\{\}|std::unexpected)"
)
ACCOUNT_RE = re.compile(
    r"log_[a-z_]+\.(?:trace|debug|info|warn|error|critical)\s*\(|"
    r"log::write\s*\(|\.record\s*\(|fetch_add\s*\(|"
    r"contained_exceptions_|failed_tasks|exception_diagnostic|"
    r"record_callback_failure\s*\(|disposal_report_\.errors"
)

# Reviewed intentional silences. Keys are (relative path, 1-based line).
# `src/data/content_segment.cpp` documents its rationale immediately above the
# try block and is outside this lane's ownership; its destructor removes an
# inert staging file and cannot report a failure to the caller.
REVIEWED_BASELINE: dict[tuple[str, int], str] = {
    ("src/data/content_segment.cpp", 221):
        "destructor removes an inert staging file; rationale documented above the try",
}


def mask_literals(text: str) -> str:
    """Replace string/char literals and comments with spaces, preserving layout."""
    out = list(text)
    i = 0
    n = len(text)
    while i < n:
        if text.startswith("//", i):
            end = text.find("\n", i)
            end = n if end < 0 else end
            for j in range(i, end):
                out[j] = " "
            i = end
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            for j in range(i, end):
                if out[j] != "\n":
                    out[j] = " "
            i = end
        elif text[i] in "\"'":
            quote = text[i]
            j = i + 1
            while j < n:
                if text[j] == "\\":
                    j += 2
                    continue
                if text[j] == quote:
                    j += 1
                    break
                if text[j] == "\n":
                    break
                j += 1
            for k in range(i, j):
                if out[k] != "\n":
                    out[k] = " "
            i = j
        else:
            i += 1
    return "".join(out)


def catch_block(lines: list[str], index: int) -> tuple[str, int]:
    """Return the catch body and the line index where it closes."""
    match = CATCH_RE.search(lines[index])
    assert match is not None
    tail = mask_literals(lines[index][match.end():])
    depth = 0
    opened = False
    for ch in tail:
        if ch == "{":
            depth += 1
            opened = True
        elif ch == "}":
            depth -= 1
    body = [lines[index]]
    if opened and depth <= 0:
        return "\n".join(body), index
    for j in range(index + 1, len(lines)):
        line = mask_literals(lines[j])
        for ch in line:
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
        body.append(lines[j])
        if depth <= 0:
            break
    return "\n".join(body), j


def classify(body: str, context: str) -> str:
    code = mask_literals(body)
    if RETHROW_RE.search(code):
        return "rethrow"
    if BOUNDARY_RE.search(code):
        return "boundary"
    if ACCOUNT_RE.search(code):
        return "accounted"
    if CLEANUP_RE.search(context):
        return "cleanup-only"
    return "silent"


def audit(root: pathlib.Path,
          baseline: dict[tuple[str, int], str] = REVIEWED_BASELINE
          ) -> tuple[dict[str, int], list[str], set[tuple[str, int]]]:
    counts: collections.Counter[str] = collections.Counter()
    errors: list[str] = []
    seen: set[tuple[str, int]] = set()
    for folder in ROOTS:
        base = root / folder
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix not in EXTENSIONS:
                continue
            rel = path.relative_to(root).as_posix()
            lines = path.read_text(encoding="utf-8").splitlines()
            for index, line in enumerate(lines):
                if not CATCH_RE.search(line):
                    continue
                lineno = index + 1
                key = (rel, lineno)
                seen.add(key)
                body, end = catch_block(lines, index)
                above: list[str] = []
                for k in range(index - 1, max(-1, index - 7), -1):
                    stripped = lines[k].strip()
                    if not stripped or stripped.startswith("}") or ";" in stripped:
                        break
                    above.append(lines[k])
                context = "\n".join(reversed(above)) + "\n" + body
                category = classify(body, context)
                if category == "silent" and key not in baseline:
                    errors.append(f"{rel}:{lineno}: silent catch-all site")
                    continue
                if category == "silent":
                    counts["reviewed-silence"] += 1
                else:
                    counts[category] += 1
    for (rel, lineno), _reason in baseline.items():
        if (rel, lineno) not in seen:
            errors.append(f"{rel}:{lineno}: stale baseline entry")
    return dict(counts), errors, seen


def self_test() -> int:
    fixture = """void a() {
    try { f(); } catch (...) { throw; }
}
void b() {
    try { f(); } catch (...) { return std::unexpected{make_error(error_code::unknown, "x")}; }
}
void c() {
    try { f(); } catch (...) { log_x.error("contained an unexpected exception"); }
}
void d() {
    try { f(); } catch (...) {
        // cleanup-only: deallocation must never escape a noexcept destructor
    }
}
void e() {
    try { f(); } catch (...) {
    }
}
"""
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        src = root / "src"
        src.mkdir()
        (src / "sample.cpp").write_text(fixture, encoding="utf-8")
        counts, errors, seen = audit(root, {})
        if errors != ["src/sample.cpp:16: silent catch-all site"]:
            raise AssertionError(f"self-test silent detection failed: {errors}")
        if counts != {"rethrow": 1, "boundary": 1, "accounted": 1,
                      "cleanup-only": 1}:
            raise AssertionError(f"self-test classification failed: {counts}")
        key = ("src/sample.cpp", 16)
        counts, errors, _ = audit(root, {key: "reviewed intentional silence"})
        if errors or counts.get("reviewed-silence") != 1:
            raise AssertionError(f"self-test baseline failed: {counts}, {errors}")
        counts, errors, _ = audit(root, {key: "reviewed",
                                         ("src/sample.cpp", 99): "stale"})
        if errors != ["src/sample.cpp:99: stale baseline entry"]:
            raise AssertionError(f"self-test stale baseline failed: {errors}")
        # A `}` inside a string literal or comment must not end the catch body.
        tricky = """void f() {
    try { g(); } catch (...) {
        set_error("} still inside the handler");
    }
}
"""
        (src / "tricky.cpp").write_text(tricky, encoding="utf-8")
        counts, errors, _ = audit(root, {key: "reviewed"})
        if errors or counts.get("boundary") != 2:
            raise AssertionError(f"self-test masking failed: {counts}, {errors}")
    print("check_catch_all self-test OK")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=pathlib.Path,
                        default=pathlib.Path(__file__).resolve().parent.parent)
    parser.add_argument("--self-test", action="store_true",
                        help="run synthetic classifier and baseline checks")
    args = parser.parse_args()
    if args.self_test:
        return self_test()

    counts, errors, seen = audit(args.root)
    if errors:
        for error in errors:
            print(f"check_catch_all: {error}", file=sys.stderr)
        print(f"check_catch_all: {len(errors)} silent or stale catch-all site(s)",
              file=sys.stderr)
        return 1
    summary = ", ".join(f"{name}={counts.get(name, 0)}"
                        for name in ("boundary", "accounted", "cleanup-only",
                                     "rethrow", "reviewed-silence"))
    print(f"check_catch_all: {len(seen)} sites classified ({summary})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
