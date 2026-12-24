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
#   boundary      - converts the failure into a typed error value, or carries
#                   a `// boundary: <reason>` comment for a fallback sentinel
#   accounted     - records a bounded diagnostic through a logger or counter
#   cleanup-only  - `// cleanup-only: <reason>` explains why swallowing is
#                   required on a path that cannot propagate or log
#
# An explicit reviewed baseline covers the few intentional silences whose
# handler cannot emit a diagnostic. Baseline entries are anchored to stable
# source text (path and enclosing function), never to line numbers, so they
# survive unrelated edits elsewhere in the file.

from __future__ import annotations

import argparse
import collections
from dataclasses import dataclass
import pathlib
import re
import sys
import tempfile

ROOTS = ("src", "include", "mods", "test")
EXTENSIONS = frozenset({".c", ".cc", ".cpp", ".cxx", ".h", ".hpp"})
CATCH_RE = re.compile(r"\bcatch\s*\(\s*\.\.\.\s*\)")
CATEGORY_COMMENT_RE = re.compile(r"//\s*(cleanup-only|boundary)\s*:\s*(\S.{19,})")

RETHROW_RE = re.compile(r"(?<![.\w])throw\s*;|std::rethrow_exception\s*\(")
BOUNDARY_RE = re.compile(
    r"std::unexpected|make_error\s*\(|\bfail\s*\(|set_error\s*\(|"
    r"set_status\s*\(|maintenance_exception\s*\(|record_callback_failure\s*\(|"
    r"callback_status\s*=|disposed\s*=|errors\s*\[|errors\.push_back"
)
ACCOUNT_RE = re.compile(
    r"log_[a-z_]+\.(?:trace|debug|info|warn|error|critical)\s*\(|"
    r"log::write\s*\(|\.record\s*\(|fetch_add\s*\(|"
    r"contained_exceptions_|failed_tasks|exception_diagnostic|"
    r"record_callback_failure\s*\(|disposal_report_\.errors"
)


@dataclass(frozen=True)
class ReviewedSilence:
    path: str
    anchor: str
    reason: str


# Reviewed intentional silences. `src/data/content_segment.cpp` documents why
# swallowing is required immediately above the try: its destructor removes an
# inert staging file and cannot report a failure to the caller.
REVIEWED_BASELINE: tuple[ReviewedSilence, ...] = (
    ReviewedSilence(
        "src/data/content_segment.cpp",
        "void remove_part(const std::string &path) noexcept",
        "destructor removes an inert staging file; rationale above the try",
    ),
)


def mask_file(text: str) -> str:
    """Replace comments and literals with spaces, preserving line structure.

    The masked copy has the same line count as the input, so catches are only
    found in real code and brace matching cannot be confused by braces inside
    comments, string literals, character literals or C++ raw strings.
    """
    out = list(text)
    i = 0
    n = len(text)

    def blank(start: int, end: int) -> None:
        for j in range(start, end):
            if out[j] != "\n":
                out[j] = " "

    while i < n:
        if text.startswith("//", i):
            end = text.find("\n", i)
            blank(i, n if end < 0 else end)
            i = n if end < 0 else end
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            end = n if end < 0 else end + 2
            blank(i, end)
            i = end
        elif (text[i] == "R" and i + 1 < n and text[i + 1] == '"' and
              (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == "_"))):
            open_paren = text.find("(", i + 2)
            if open_paren < 0 or open_paren - (i + 2) > 16:
                i += 2
                continue
            delimiter = text[i + 2:open_paren]
            close = text.find(")" + delimiter + '"', open_paren + 1)
            end = n if close < 0 else close + len(delimiter) + 3
            blank(i, end)
            i = end
        elif text[i] in "\"'":
            quote = text[i]
            # A single quote after a digit or identifier character is a C++14
            # digit separator (`1'000`), not the start of a character literal.
            if quote == "'" and i > 0 and (
                text[i - 1].isalnum() or text[i - 1] == "_"
            ):
                i += 1
                continue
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
            blank(i, j)
            i = j
        else:
            i += 1
    return "".join(out)


def catch_block(masked_lines: list[str], index: int) -> tuple[str, int]:
    """Return the masked catch body and the line index where it closes."""
    match = CATCH_RE.search(masked_lines[index])
    assert match is not None
    tail = masked_lines[index][match.end():]
    depth = 0
    opened = False
    for ch in tail:
        if ch == "{":
            depth += 1
            opened = True
        elif ch == "}":
            depth -= 1
    body = [masked_lines[index]]
    if opened and depth <= 0:
        return "\n".join(body), index
    for j in range(index + 1, len(masked_lines)):
        line = masked_lines[j]
        for ch in line:
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
        body.append(line)
        if depth <= 0:
            break
    return "\n".join(body), j


def classify(code: str, context: str) -> str:
    if RETHROW_RE.search(code):
        return "rethrow"
    if BOUNDARY_RE.search(code):
        return "boundary"
    if ACCOUNT_RE.search(code):
        return "accounted"
    match = CATEGORY_COMMENT_RE.search(context)
    if match:
        return "cleanup-only" if match.group(1) == "cleanup-only" else "boundary"
    return "silent"


def audit(
    root: pathlib.Path,
    baseline: tuple[ReviewedSilence, ...] = REVIEWED_BASELINE,
) -> tuple[dict[str, int], list[str], int]:
    counts: collections.Counter[str] = collections.Counter()
    errors: list[str] = []
    total = 0
    silent_sites: list[tuple[str, int, str]] = []
    for folder in ROOTS:
        base = root / folder
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if not path.is_file() or path.suffix not in EXTENSIONS:
                continue
            rel = path.relative_to(root).as_posix()
            text = path.read_text(encoding="utf-8")
            raw_lines = text.splitlines()
            masked_lines = mask_file(text).splitlines()
            for index, line in enumerate(masked_lines):
                if not CATCH_RE.search(line):
                    continue
                total += 1
                lineno = index + 1
                body, end = catch_block(masked_lines, index)
                try_index = index
                for k in range(index - 1, max(-1, index - 4), -1):
                    if re.search(r"\btry\b", masked_lines[k]):
                        try_index = k
                        break
                above: list[str] = []
                for k in range(try_index - 1, max(-1, try_index - 10), -1):
                    stripped = raw_lines[k].strip()
                    if not stripped or stripped.startswith("}") or ";" in stripped:
                        break
                    above.append(raw_lines[k])
                context = "\n".join(reversed(above)) + "\n" + "\n".join(
                    raw_lines[try_index:end + 1]
                )
                category = classify(body, context)
                if category == "silent":
                    silent_sites.append((rel, lineno, context))
                else:
                    counts[category] += 1

    reviewed_sites: set[tuple[str, int]] = set()
    for entry in baseline:
        matches = [
            (rel, lineno)
            for rel, lineno, context in silent_sites
            if rel == entry.path and entry.anchor in context
        ]
        if len(matches) != 1:
            errors.append(
                f"{entry.path}: stale or ambiguous baseline entry for "
                f"'{entry.anchor}' ({len(matches)} matching silent sites)"
            )
            continue
        reviewed_sites.update(matches)
        counts["reviewed-silence"] += 1

    for rel, lineno, _ in silent_sites:
        if (rel, lineno) not in reviewed_sites:
            errors.append(f"{rel}:{lineno}: silent catch-all site")
    return dict(counts), errors, total


def synthetic_case(name: str, source: str,
                   baseline: tuple[ReviewedSilence, ...] = ()) -> tuple[dict[str, int], list[str], int]:
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        src = root / "src"
        src.mkdir()
        (src / f"{name}.cpp").write_text(source, encoding="utf-8")
        return audit(root, baseline)


def self_test() -> int:
    fixture = """namespace sample {
void a() {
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
        // boundary: return the documented fallback resource on allocation failure
        return nullptr;
    }
}
void f() {
    try { f(); } catch (...) {
    }
}
void g() {
    // catch (...) { } in a comment must not be counted
    const char *text = "catch (...) { } inside a string";
    const char *raw = R"delim(catch (...) { })delim";
    const auto count = 1'000;
    (void)text;
    (void)raw;
    (void)count;
}
}
"""
    counts, errors, total = synthetic_case("sample", fixture)
    if errors != ["src/sample.cpp:23: silent catch-all site"]:
        raise AssertionError(f"self-test silent detection failed: {errors}")
    if total != 6 or counts != {"rethrow": 1, "boundary": 2, "accounted": 1,
                                "cleanup-only": 1}:
        raise AssertionError(f"self-test classification failed: {total}, {counts}")

    baseline = (ReviewedSilence("src/sample.cpp", "void f()", "reviewed"),)
    counts, errors, _ = synthetic_case("sample", fixture, baseline)
    if errors or counts.get("reviewed-silence") != 1:
        raise AssertionError(f"self-test baseline failed: {counts}, {errors}")

    stale = (baseline[0],
             ReviewedSilence("src/sample.cpp", "void missing()", "stale"))
    counts, errors, _ = synthetic_case("sample", fixture, stale)
    if errors != ["src/sample.cpp: stale or ambiguous baseline entry for 'void missing()' (0 matching silent sites)"]:
        raise AssertionError(f"self-test stale baseline failed: {errors}")

    # A baseline entry whose site stops being silent is stale, not silently
    # promoted to a reviewed silence.
    accounted = fixture.replace(
        "void f() {\n    try { f(); } catch (...) {\n    }\n}",
        "void f() {\n    try { f(); } catch (...) { log_x.error(\"contained\"); }\n}",
    )
    counts, errors, _ = synthetic_case("sample", accounted, baseline)
    if errors != ["src/sample.cpp: stale or ambiguous baseline entry for 'void f()' (0 matching silent sites)"]:
        raise AssertionError(f"self-test resolved baseline failed: {errors}")

    # A default-return catch without an explanatory comment is still silent.
    default_return = """void f() {
    try { f(); } catch (...) { return false; }
}
"""
    counts, errors, _ = synthetic_case("default", default_return)
    if errors != ["src/default.cpp:2: silent catch-all site"]:
        raise AssertionError(f"self-test default return failed: {errors}")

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

    counts, errors, total = audit(args.root)
    if errors:
        for error in errors:
            print(f"check_catch_all: {error}", file=sys.stderr)
        print(f"check_catch_all: {len(errors)} silent or stale catch-all issue(s)",
              file=sys.stderr)
        return 1
    summary = ", ".join(f"{name}={counts.get(name, 0)}"
                        for name in ("boundary", "accounted", "cleanup-only",
                                     "rethrow", "reviewed-silence"))
    print(f"check_catch_all: {total} sites classified ({summary})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
