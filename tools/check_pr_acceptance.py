#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Validate the pull-request acceptance mapping against its linked issue.

Required pull-request sections keep their order: Linked issue, Acceptance
mapping, Tests and gates, Docs/contracts, Review evidence. The Linked issue
section must reference at least one issue. Every acceptance checkbox in each
linked issue must be mapped in the Acceptance mapping table with a Pass or
Waived verdict. Pass rows cite a changed file or test path and a concrete
verification command in backticks. Waived rows require the linked issue
criterion to be checked and annotated as waived in the issue body.

A closing keyword (Closes, Fixes, Resolves) requires every acceptance
criterion of the linked issues to be checked in the issue. The formal
pull-request approval on the current head must include per-criterion
verdicts in its Acceptance block that match the pull-request mapping. This is
structural validation; the reviewer still owns the semantic judgment recorded
in the formal review.

Usage:
    python3 tools/check_pr_acceptance.py --input snapshot.json
    python3 tools/check_pr_acceptance.py --pr 123 --repo owner/name

Exit code 0 = the mapping passes, 1 = violations were found, 2 = the snapshot
or configuration could not be read.
"""

from __future__ import annotations

import argparse
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from review_gate_common import (  # noqa: E402
    GateInputError,
    Snapshot,
    add_gate_arguments,
    is_placeholder,
    linked_issue_numbers,
    load_snapshot,
    parse_review_fields,
    print_failures,
    required_section_contents,
    reviewer_login,
    reviewer_status,
    short_sha,
    strip_html_comments,
)

CHECKBOX_RE = re.compile(r"^\s*[-*]\s+\[([ xX])\]\s+(.*)$")
CRITERION_RE = re.compile(r"^#(\d+)\s+AC(\d+)$", re.IGNORECASE)
SHORT_CRITERION_RE = re.compile(r"^AC(\d+)$", re.IGNORECASE)
CLOSING_RE = re.compile(
    r"\b(?:close[sd]?|fix(?:e[sd])?|resolve[sd]?)\b\s*:?\s*"
    r"(?:https?://github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/issues/|#)(\d+)\b",
    re.IGNORECASE,
)
WAIVED_RE = re.compile(r"\bwaive(?:d)?\b", re.IGNORECASE)
WAIVER_NEGATION_RE = re.compile(
    r"(?:"
    r"\b(?:not|no|never|without|cannot|neither|nor|none|nothing|nobody|nowhere"
    r"|hardly|scarcely|barely|seldom|rarely)\b"
    r"|\b\w+n['’ʼ]t\b"
    r"|\bnon\b"
    r")"
    r"(?:[^\w.!?]*\w+){0,5}[^\w.!?]*$",
    re.IGNORECASE,
)
BACKTICK_RE = re.compile(r"`([^`\n]+)`")
VERDICT_LINE_RE = re.compile(
    r"^(?:#(?P<issue>\d+)\s+)?AC(?P<index>\d+)"
    r"\s*(?:[:=|\u2014-])\s*(?P<verdict>[A-Za-z]+)\b",
    re.IGNORECASE,
)
TABLE_SEPARATOR_RE = re.compile(r"^:?-{3,}:?$")
KNOWN_COMMANDS = {
    "python",
    "python3",
    "bash",
    "sh",
    "ctest",
    "cmake",
    "ninja",
    "make",
    "git",
    "gh",
    "cargo",
    "node",
    "npm",
    "pnpm",
    "clang-format",
    "gcc",
    "g++",
    "pwsh",
    "curl",
}
COMMAND_PATH_PREFIXES = ("./", "scripts/", "test/scripts/", ".agents/bin/")


@dataclass
class Criterion:
    key: str
    issue: int
    index: int
    text: str
    checked: bool
    waived: bool


def _strip_markup(cell: str) -> str:
    return cell.strip().strip("`*_").strip()


def criterion_is_waived(text: str) -> bool:
    for clause in re.split(r"(?<=[.;!?])\s+|\n", text):
        for match in WAIVED_RE.finditer(clause):
            if WAIVER_NEGATION_RE.search(clause[: match.start()]):
                continue
            return True
    return False


def issue_criteria_text(issue_body: str) -> str:
    sections = []
    current_name: str | None = None
    current_lines: list[str] = []
    for line in strip_html_comments(issue_body).splitlines():
        match = re.match(r"^##\s+(.+?)\s*$", line)
        if match:
            if current_name is not None:
                sections.append((current_name, "\n".join(current_lines)))
            current_name = match.group(1).strip()
            current_lines = []
        elif current_name is not None:
            current_lines.append(line)
    if current_name is not None:
        sections.append((current_name, "\n".join(current_lines)))
    acceptance = [
        content for heading, content in sections if "acceptance" in heading.lower()
    ]
    if acceptance:
        return "\n".join(acceptance)
    return strip_html_comments(issue_body)


def parse_issue_criteria(issue: dict[str, Any]) -> list[Criterion]:
    raw_number = issue.get("number")
    if not isinstance(raw_number, int) or raw_number <= 0:
        try:
            raw_number = int(str(raw_number))
        except (TypeError, ValueError):
            return []
    issue_body = issue.get("body") or ""
    if not isinstance(issue_body, str):
        return []
    criteria: list[Criterion] = []
    for line in issue_criteria_text(issue_body).splitlines():
        match = CHECKBOX_RE.match(line)
        if not match:
            continue
        checked = match.group(1).lower() == "x"
        text = match.group(2).strip()
        index = len(criteria) + 1
        criteria.append(
            Criterion(
                key=f"#{raw_number} AC{index}",
                issue=raw_number,
                index=index,
                text=text,
                checked=checked,
                waived=criterion_is_waived(text),
            )
        )
    return criteria


def parse_closing_refs(pr_body: str) -> list[int]:
    numbers: list[int] = []
    seen: set[int] = set()
    for match in CLOSING_RE.finditer(strip_html_comments(pr_body)):
        number = int(match.group(1))
        if number not in seen:
            seen.add(number)
            numbers.append(number)
    return numbers


def _table_cells(line: str) -> list[str]:
    stripped = line.strip()
    if stripped.startswith("|"):
        stripped = stripped[1:]
    if stripped.endswith("|"):
        stripped = stripped[:-1]
    return [cell.strip() for cell in stripped.split("|")]


def parse_mapping_table(content: str) -> tuple[list[tuple[str, str, str]], list[str]]:
    lines = [line.strip() for line in content.splitlines() if line.strip().startswith("|")]
    if len(lines) < 2:
        return [], ["Acceptance mapping table is missing"]
    header = [_strip_markup(cell).lower() for cell in _table_cells(lines[0])]
    expected_header = ["criterion", "verdict", "evidence"]
    if header != expected_header:
        return [], [
            "Acceptance mapping table header must be "
            "| Criterion | Verdict | Evidence |"
        ]
    rows: list[tuple[str, str, str]] = []
    errors: list[str] = []
    for line in lines[1:]:
        cells = _table_cells(line)
        if cells and all(TABLE_SEPARATOR_RE.fullmatch(cell) for cell in cells if cell):
            continue
        if len(cells) != 3:
            errors.append(f"Acceptance mapping row must have three columns: {line}")
            continue
        rows.append((cells[0], cells[1], cells[2]))
    if not rows:
        errors.append("Acceptance mapping table has no rows")
    return rows, errors


def resolve_criterion_key(
    criterion_cell: str, criteria: list[Criterion]
) -> tuple[str | None, str | None]:
    text = _strip_markup(criterion_cell)
    match = CRITERION_RE.fullmatch(text)
    if match:
        return f"#{int(match.group(1))} AC{int(match.group(2))}", None
    short_match = SHORT_CRITERION_RE.fullmatch(text)
    if short_match:
        issue_numbers = {criterion.issue for criterion in criteria}
        if len(issue_numbers) != 1:
            return None, (
                f"mapping row criterion {criterion_cell!r} must name its linked issue "
                "as #<issue> AC<n>"
            )
        issue = next(iter(issue_numbers))
        return f"#{issue} AC{int(short_match.group(1))}", None
    return None, f"mapping row criterion {criterion_cell!r} must be #<issue> AC<n>"


def evidence_has_changed_path(evidence: str, changed_files: list[str]) -> bool:
    for path in changed_files:
        if not path:
            continue
        token = re.escape(path)
        if re.search(rf"(?<![A-Za-z0-9_./-]){token}(?![A-Za-z0-9_./-])", evidence):
            return True
    return False


def _concrete_command_span(span: str) -> bool:
    text = span.strip()
    if not text or "<" in text or ">" in text or is_placeholder(text):
        return False
    tokens = text.split()
    first = tokens[0]
    if any(is_placeholder(token) for token in tokens):
        return False
    if first in KNOWN_COMMANDS:
        return len(tokens) >= 2
    if first.startswith(COMMAND_PATH_PREFIXES):
        return True
    return False


def evidence_has_command(evidence: str) -> bool:
    return any(_concrete_command_span(span) for span in BACKTICK_RE.findall(evidence))


def parse_review_verdicts(
    content: str, criteria: list[Criterion]
) -> tuple[dict[str, str], list[str]]:
    verdicts: dict[str, str] = {}
    errors: list[str] = []
    issue_numbers = {criterion.issue for criterion in criteria}

    def record(key_text: str, verdict_raw: str) -> None:
        match = CRITERION_RE.fullmatch(key_text.strip())
        if not match:
            errors.append(f"malformed formal review verdict criterion {key_text!r}")
            return
        issue = int(match.group(1))
        index = int(match.group(2))
        key = f"#{issue} AC{index}"
        if key in verdicts:
            errors.append(f"duplicate formal review verdict for {key}")
            return
        verdict = verdict_raw.strip().strip(".;`* ").lower()
        verdicts[key] = {"pass": "Pass", "waived": "Waived"}.get(verdict, verdict_raw.strip())

    for raw in content.splitlines():
        line = raw.strip()
        if not line:
            continue
        if line.startswith("|"):
            cells = [_strip_markup(cell) for cell in _table_cells(line)]
            if cells and all(TABLE_SEPARATOR_RE.fullmatch(cell) for cell in cells if cell):
                continue
            if len(cells) >= 2 and CRITERION_RE.fullmatch(cells[0]):
                record(cells[0], cells[1])
            elif re.search(r"\bAC\d+\b", line, re.IGNORECASE):
                errors.append(f"malformed formal review verdict line: {line!r}")
            continue
        stripped = re.sub(r"^[-*]\s+", "", line)
        match = VERDICT_LINE_RE.match(stripped)
        if match:
            issue = int(match.group("issue")) if match.group("issue") else None
            index = int(match.group("index"))
            verdict_raw = match.group("verdict")
            if issue is None:
                if len(issue_numbers) != 1:
                    errors.append(
                        f"formal review verdict {line!r} must name its linked issue"
                    )
                    continue
                issue = next(iter(issue_numbers))
            key = f"#{issue} AC{index}"
            if key in verdicts:
                errors.append(f"duplicate formal review verdict for {key}")
                continue
            verdicts[key] = {
                "pass": "Pass",
                "waived": "Waived",
            }.get(verdict_raw.lower(), verdict_raw)
        elif re.search(r"\bAC\d+\b", line, re.IGNORECASE):
            errors.append(f"malformed formal review verdict line: {line!r}")
    return verdicts, errors


def validate_acceptance(snapshot: Snapshot, reviewer: str) -> list[str]:
    failures: list[str] = []
    sections, section_errors = required_section_contents(snapshot.body)
    failures.extend(section_errors)

    linked_numbers = linked_issue_numbers(snapshot.body)
    if not linked_numbers:
        failures.append("Linked issue section does not reference an issue")
    closing_numbers = parse_closing_refs(snapshot.body)
    for number in closing_numbers:
        if number not in linked_numbers:
            failures.append(
                f"closing keyword references #{number} but the Linked issue section "
                "does not link it"
            )

    issues_by_number: dict[int, dict[str, Any]] = {}
    for issue in snapshot.issues:
        raw_number = issue.get("number")
        try:
            number = int(raw_number)
        except (TypeError, ValueError):
            continue
        if number in linked_numbers:
            issues_by_number[number] = issue
    criteria: list[Criterion] = []
    for number in linked_numbers:
        issue = issues_by_number.get(number)
        if issue is None:
            failures.append(f"linked issue #{number} was not provided")
            continue
        parsed = parse_issue_criteria(issue)
        if not parsed:
            failures.append(
                f"linked issue #{number} has no acceptance criteria checkboxes"
            )
        criteria.extend(parsed)
    criteria_by_key = {criterion.key: criterion for criterion in criteria}

    mapped: dict[str, str] = {}
    if "Acceptance mapping" in sections:
        rows, table_errors = parse_mapping_table(sections["Acceptance mapping"])
        failures.extend(table_errors)
        for criterion_cell, verdict_cell, evidence_cell in rows:
            key, key_error = resolve_criterion_key(criterion_cell, criteria)
            if key_error or key is None:
                failures.append(key_error or "mapping row has an invalid criterion")
                continue
            if key in mapped:
                failures.append(f"duplicate mapping row for {key}")
                continue
            if key not in criteria_by_key:
                failures.append(f"mapping row references unknown criterion {key}")
                continue
            verdict_raw = _strip_markup(verdict_cell)
            verdict = {"pass": "Pass", "waived": "Waived"}.get(verdict_raw.lower())
            if verdict is None:
                failures.append(
                    f"mapping row for {key} has invalid verdict {verdict_cell!r}; "
                    "use Pass or Waived"
                )
                continue
            mapped[key] = verdict
            criterion = criteria_by_key[key]
            evidence = evidence_cell.strip()
            if verdict == "Waived":
                if not (criterion.checked and criterion.waived):
                    failures.append(
                        f"waiver for {key} requires the linked issue criterion to be "
                        "checked and annotated waived"
                    )
                if not evidence or is_placeholder(evidence):
                    failures.append(f"mapping row for {key} is missing a waiver reason")
            else:
                if not evidence or is_placeholder(evidence):
                    failures.append(f"mapping row for {key} lacks evidence")
                else:
                    if not evidence_has_changed_path(evidence, snapshot.changed_files):
                        failures.append(
                            f"evidence for {key} lacks a changed file or test path"
                        )
                    if not evidence_has_command(evidence):
                        failures.append(
                            f"evidence for {key} lacks a concrete verification command"
                        )
                if criterion.waived:
                    failures.append(
                        f"{key} is annotated waived in the issue but its mapping "
                        "verdict is Pass"
                    )
    for criterion in criteria:
        if criterion.key not in mapped:
            failures.append(f"unmapped acceptance criterion {criterion.key}")

    if closing_numbers:
        for criterion in criteria:
            if not criterion.checked:
                failures.append(
                    f"closing keyword used while {criterion.key} is incomplete "
                    "in the linked issue"
                )

    status = reviewer_status(snapshot.reviews, reviewer, snapshot.head_sha)
    failures.extend(status.errors)
    if status.approval is not None:
        review_body = str(status.approval.get("body") or "")
        fields, field_errors = parse_review_fields(review_body)
        failures.extend(
            error for error in field_errors if "'Acceptance'" in error
        )
        acceptance = fields.get("Acceptance")
        if acceptance is None or not acceptance.strip():
            failures.append(
                "formal review body is missing the Acceptance per-criterion verdicts"
            )
        else:
            verdicts, verdict_errors = parse_review_verdicts(acceptance, criteria)
            failures.extend(verdict_errors)
            for criterion in criteria:
                if criterion.key not in verdicts:
                    failures.append(
                        f"formal review body is missing verdict for {criterion.key}"
                    )
                    continue
                review_verdict = verdicts[criterion.key]
                if review_verdict not in ("Pass", "Waived"):
                    failures.append(
                        f"formal review verdict for {criterion.key} must be Pass or "
                        f"Waived (found {review_verdict})"
                    )
                elif (
                    criterion.key in mapped
                    and mapped[criterion.key] in ("Pass", "Waived")
                    and mapped[criterion.key] != review_verdict
                ):
                    failures.append(
                        f"formal review verdict for {criterion.key} ({review_verdict}) "
                        f"does not match the PR mapping verdict "
                        f"({mapped[criterion.key]})"
                    )
            for key in verdicts:
                if key not in criteria_by_key:
                    failures.append(
                        f"formal review body gives a verdict for unknown criterion {key}"
                    )
    return failures


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=(
            "Validate pull-request acceptance mapping against linked issue "
            "criteria and the formal review verdicts."
        )
    )
    add_gate_arguments(parser)
    args = parser.parse_args(argv)
    try:
        snapshot = load_snapshot(args, require_issues=True)
        reviewer = reviewer_login(args)
    except GateInputError as error:
        print(f"acceptance mapping: {error}", file=sys.stderr)
        return 2
    failures = validate_acceptance(snapshot, reviewer)
    if failures:
        print_failures("acceptance mapping", failures)
        return 1
    print(
        f"acceptance mapping: OK (pull request #{snapshot.number}, "
        f"head {short_sha(snapshot.head_sha)})"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
