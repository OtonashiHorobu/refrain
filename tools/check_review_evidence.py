#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Require formal current-head reviewer evidence on a pull request.

The gate reads formal pull-request reviews, never issue comments. The
configured reviewer (default refrain-reviewer[bot], override with
REFRAIN_REVIEWER_LOGIN or --reviewer) must have an APPROVED review whose
commit_id equals the current pull-request head and whose body contains:

    Reviewed-head: <40-character head SHA>
    Acceptance: <per-criterion verdicts>
    Findings: none  (or each finding with a severity and file:line)
    Evidence: <what was inspected and run>
    Origin: none  (or historical-origin details)
    Decision: MERGE

Any unresolved CHANGES_REQUESTED review from the reviewer, an approval on an
older commit, a comment-only verdict, a malformed section, or a non-MERGE
decision fails the gate.

Usage:
    python3 tools/check_review_evidence.py --input snapshot.json
    python3 tools/check_review_evidence.py --pr 123 --repo owner/name

Exit code 0 = evidence passes, 1 = violations were found, 2 = the snapshot or
configuration could not be read.
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path
from typing import Any

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from review_gate_common import (  # noqa: E402
    CEILING_GUARD_PATH,
    FILE_SIZE_TIER,
    GateInputError,
    REVIEW_FIELDS,
    SHA_RE,
    Snapshot,
    add_gate_arguments,
    ceiling_changes,
    extract_ceilings,
    is_placeholder,
    load_snapshot,
    locate_file_size_block,
    parse_file_size_block,
    parse_review_fields,
    print_failures,
    read_blob,
    reviewer_login,
    reviewer_status,
    short_sha,
)

CEILING_BASE_ENV = "REFRAIN_CEILING_BASE_FILE"
CEILING_HEAD_ENV = "REFRAIN_CEILING_HEAD_FILE"

SEVERITY_RE = re.compile(
    r"\b(?:blocker|blocking|critical|high|major|medium|minor|low|nit)\b",
    re.IGNORECASE,
)
FILE_LINE_RE = re.compile(
    r"(?<![\w.-])"
    r"(?:"
    r"[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)+"
    r"|\.[A-Za-z0-9_.-]+"
    r"|[A-Za-z0-9_-][A-Za-z0-9_.-]*\.[A-Za-z0-9]+"
    r"|(?i:LICENSE|LICENCE|COPYING|NOTICE|README|CHANGELOG|AUTHORS|CONTRIBUTORS|CODEOWNERS|OWNERS|Makefile|Dockerfile|Containerfile|Justfile|Rakefile|Gemfile|Vagrantfile|Procfile|Brewfile|Pipfile|Podfile|Caddyfile|Taskfile)"
    r"|[A-Z][A-Z0-9_]*"
    r")"
    r":\d+(?:-\d+)?"
    r"(?![\w])"
)
BULLET_RE = re.compile(r"^(?:[-*+]|\d+[.)])\s+")


def _normalize_none(text: str) -> bool:
    stripped = text.strip().strip("`*.").strip()
    return stripped.lower() == "none"


def validate_findings(content: str) -> list[str]:
    text = content.strip()
    if not text:
        return ["Findings must be 'none' or list severity with file:line"]
    if _normalize_none(text):
        return []
    lines = [raw.strip() for raw in text.splitlines() if raw.strip()]
    entries: list[str] = []
    if any(BULLET_RE.match(line) for line in lines):
        for raw in text.splitlines():
            line = raw.strip()
            if not line:
                continue
            if BULLET_RE.match(line) or not entries:
                entries.append(line)
            else:
                entries[-1] = f"{entries[-1]} {line}"
    else:
        entries = [" ".join(lines)]
    failures: list[str] = []
    for entry in entries:
        has_severity = bool(SEVERITY_RE.search(entry))
        has_location = bool(FILE_LINE_RE.search(entry))
        if not (has_severity and has_location):
            failures.append(
                f"Findings entry lacks severity and file:line: {entry!r}"
            )
    if not failures:
        return []
    return failures


def validate_review_body(snapshot: Snapshot, review_body: str) -> list[str]:
    failures: list[str] = []
    fields, field_errors = parse_review_fields(review_body)
    failures.extend(field_errors)
    if not review_body.strip():
        failures.append("formal review body is empty")
    for name in REVIEW_FIELDS:
        if name not in fields:
            failures.append(f"formal review body is missing '{name}:'")
        elif not fields[name].strip():
            failures.append(f"formal review field '{name}' is empty")

    reviewed_head = fields.get("Reviewed-head")
    if reviewed_head is not None and reviewed_head.strip():
        value = reviewed_head.strip().strip("`").strip()
        if not SHA_RE.fullmatch(value):
            failures.append(
                f"Reviewed-head must be a full 40-character commit SHA "
                f"(found {reviewed_head.strip()!r})"
            )
        elif value.lower() != snapshot.head_sha.lower():
            failures.append(
                f"Reviewed-head {short_sha(value.lower())} does not match the "
                f"current pull request head {short_sha(snapshot.head_sha)}"
            )

    acceptance = fields.get("Acceptance")
    if acceptance is not None:
        if not acceptance.strip() or is_placeholder(acceptance):
            failures.append("Acceptance must list the per-criterion verdicts")

    findings = fields.get("Findings")
    if findings is not None:
        failures.extend(validate_findings(findings))

    evidence = fields.get("Evidence")
    if evidence is not None:
        if not evidence.strip() or is_placeholder(evidence):
            failures.append("Evidence must state what was inspected and run")

    origin = fields.get("Origin")
    if origin is not None:
        if not origin.strip():
            pass
        elif not _normalize_none(origin) and is_placeholder(origin):
            failures.append(
                "Origin must be none or describe historical-origin details"
            )

    decision = fields.get("Decision")
    if decision is not None and decision.strip():
        normalized = decision.strip().strip(".`* ").lower()
        if normalized != "merge":
            failures.append(
                f"Decision must be MERGE (found {decision.strip()!r})"
            )
    return failures


def read_ceiling_source(source: str, path_hint: str) -> str:
    """Read a ceiling-map source from a file override or a git blob."""
    override = os.environ.get(source)
    if override:
        try:
            with open(override, encoding="utf-8") as handle:
                return handle.read()
        except OSError as error:
            raise GateInputError(f"cannot read {source} file {override}: {error}") from error
    return read_blob(path_hint, CEILING_GUARD_PATH)


def ceiling_changes_for(snapshot: Snapshot) -> tuple[dict, dict]:
    """Merge-result view of the ceiling map: base head vs head head."""
    base_source = read_ceiling_source(CEILING_BASE_ENV, snapshot.base_sha)
    head_source = read_ceiling_source(CEILING_HEAD_ENV, snapshot.head_sha)
    return ceiling_changes(extract_ceilings(base_source), extract_ceilings(head_source))


def validate_ceiling_evidence(
    snapshot: Snapshot, review_body: str, raises: dict, additions: dict
) -> list[str]:
    """Require the File-size justification block for every ceiling change."""
    changes = {
        **{path: f"{old} -> {new}" for path, (old, new) in raises.items()},
        **{path: "new ceiling" for path in additions},
    }
    if not changes:
        return []
    failures: list[str] = []
    block = locate_file_size_block(review_body)
    if block is None:
        summary = "; ".join(f"{path} ({kind})" for path, kind in sorted(changes.items()))
        return [
            f"ceiling changes need the File-size justification block in the "
            f"formal review: {summary}"
        ]
    fields, block_errors = parse_file_size_block(block)
    failures.extend(block_errors)
    tier = fields.get("Tier", "").strip().strip("`")
    if tier and tier.upper() != FILE_SIZE_TIER.upper():
        failures.append(
            f"File-size block Tier must be {FILE_SIZE_TIER} for a ceiling "
            f"raise (found {tier!r})"
        )
    paths = fields.get("Paths", "")
    for path in changes:
        if path not in paths:
            failures.append(
                f"File-size block Paths does not name the changed ceiling "
                f"'{path}'"
            )
    return failures


def validate_review_evidence(
    snapshot: Snapshot, reviewer: str
) -> list[str]:
    status = reviewer_status(snapshot.reviews, reviewer, snapshot.head_sha)
    failures = list(status.errors)
    if status.approval is None:
        return failures
    review_body = str(status.approval.get("body") or "")
    failures.extend(validate_review_body(snapshot, review_body))
    if CEILING_GUARD_PATH in snapshot.changed_files:
        try:
            raises, additions = ceiling_changes_for(snapshot)
        except GateInputError as error:
            failures.append(f"ceiling map could not be diffed: {error}")
        else:
            failures.extend(
                validate_ceiling_evidence(snapshot, review_body, raises, additions)
            )
    return failures


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=(
            "Require a formal current-head APPROVED review with complete "
            "reviewer evidence."
        )
    )
    add_gate_arguments(parser)
    args = parser.parse_args(argv)
    try:
        snapshot = load_snapshot(args, require_issues=False)
        reviewer = reviewer_login(args)
    except GateInputError as error:
        print(f"review evidence: {error}", file=sys.stderr)
        return 2
    failures = validate_review_evidence(snapshot, reviewer)
    if failures:
        print_failures("review evidence", failures)
        return 1
    print(
        f"review evidence: OK (pull request #{snapshot.number}, "
        f"head {short_sha(snapshot.head_sha)}, reviewer {reviewer})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
