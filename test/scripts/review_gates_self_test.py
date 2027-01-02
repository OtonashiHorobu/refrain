#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Offline negative and positive self-test for the review gates.

The baseline snapshot in test/fixtures/review/baseline.json is deep-copied
for each case. Every failure mode is mutated from the passing case so the
expected failure names the broken rule and the positive case proves the
complete current-head path.
"""

from __future__ import annotations

import copy
import io
import json
import os
import subprocess
import sys
import tempfile
import urllib.error
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / "tools"
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import check_pr_acceptance as acceptance  # noqa: E402
import check_review_evidence as review_evidence  # noqa: E402
import review_gate_common as common  # noqa: E402

BASELINE_PATH = ROOT / "test/fixtures/review/baseline.json"
baseline = json.loads(BASELINE_PATH.read_text(encoding="utf-8"))
HEAD = baseline["pull_request"]["head"]["sha"]
OLD_HEAD = "2" * 40


def fresh():
    return copy.deepcopy(baseline)


def replace_once(text, old, new):
    if old not in text:
        raise AssertionError(f"fixture text missing: {old!r}")
    return text.replace(old, new, 1)


def pr_body(snapshot):
    return snapshot["pull_request"]["body"]


def set_pr_body(snapshot, body):
    snapshot["pull_request"]["body"] = body


def review_body(snapshot):
    return snapshot["reviews"][0]["body"]


def set_review_body(snapshot, body):
    snapshot["reviews"][0]["body"] = body


def issue_body(snapshot):
    return snapshot["issues"][0]["body"]


def set_issue_body(snapshot, body):
    snapshot["issues"][0]["body"] = body


def replace_pr(snapshot, old, new):
    set_pr_body(snapshot, replace_once(pr_body(snapshot), old, new))


def replace_review(snapshot, old, new):
    set_review_body(snapshot, replace_once(review_body(snapshot), old, new))


def replace_issue(snapshot, old, new):
    set_issue_body(snapshot, replace_once(issue_body(snapshot), old, new))


def set_review_field_line(snapshot, field, value):
    lines = review_body(snapshot).splitlines()
    replaced = False
    for index, line in enumerate(lines):
        if line.startswith(field + ":"):
            lines[index] = f"{field}: {value}"
            replaced = True
            break
    if not replaced:
        raise AssertionError(f"fixture review field missing: {field}")
    set_review_body(snapshot, "\n".join(lines))


def remove_review_line(snapshot, substring):
    lines = review_body(snapshot).splitlines()
    kept = [line for line in lines if substring not in line]
    if len(kept) == len(lines):
        raise AssertionError(f"fixture review line missing: {substring!r}")
    set_review_body(snapshot, "\n".join(kept))


def remove_mapping_row(snapshot, key):
    lines = pr_body(snapshot).splitlines()
    kept = [line for line in lines if f"| {key} |" not in line]
    if len(kept) == len(lines):
        raise AssertionError(f"fixture mapping row missing: {key}")
    set_pr_body(snapshot, "\n".join(kept))


def insert_mapping_row(snapshot, row):
    lines = pr_body(snapshot).splitlines()
    for index, line in enumerate(lines):
        if line.startswith("| #100 AC4 |"):
            lines.insert(index + 1, row)
            set_pr_body(snapshot, "\n".join(lines))
            return
    raise AssertionError("fixture mapping table missing AC4 row")


def append_review(snapshot, state, submitted_at="2026-01-02T00:00:00Z", body="", commit=None, review_id=2):
    snapshot["reviews"].append(
        {
            "id": review_id,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": state,
            "commit_id": commit or HEAD,
            "body": body,
            "submitted_at": submitted_at,
        }
    )


def set_waiver(snapshot, annotated=True, checked=True, mapping="Waived", review_verdict="Waived"):
    old_criterion = "- [x] Incomplete criteria with a closing keyword fail validation."
    if checked and annotated:
        new_criterion = (
            "- [x] Incomplete criteria with a closing keyword fail validation "
            "(waived: tracked separately)."
        )
    elif checked:
        new_criterion = old_criterion
    else:
        new_criterion = "- [ ] Incomplete criteria with a closing keyword fail validation."
    replace_issue(snapshot, old_criterion, new_criterion)
    replace_pr(snapshot, "| #100 AC2 | Pass |", f"| #100 AC2 | {mapping} |")
    replace_review(snapshot, "- #100 AC2: Pass", f"- #100 AC2: {review_verdict}")


def set_waiver_annotation(snapshot, annotation):
    replace_issue(
        snapshot,
        "- [x] Incomplete criteria with a closing keyword fail validation.",
        "- [x] Incomplete criteria with a closing keyword fail validation "
        f"{annotation}.",
    )
    replace_pr(snapshot, "| #100 AC2 | Pass |", "| #100 AC2 | Waived |")
    replace_review(snapshot, "- #100 AC2: Pass", "- #100 AC2: Waived")


def check_specs(label, validator, specs):
    passed = 0
    for name, snapshot, needle in specs:
        normalized = common.normalize_snapshot(snapshot)
        failures = validator(normalized, common.DEFAULT_REVIEWER)
        if needle is None:
            if failures:
                raise AssertionError(f"{label}: {name}: expected pass, got {failures}")
        else:
            if not failures:
                raise AssertionError(f"{label}: {name}: expected failure, got pass")
            joined = "\n".join(failures).lower()
            if needle.lower() not in joined:
                raise AssertionError(
                    f"{label}: {name}: expected {needle!r} in {failures}"
                )
        passed += 1
    return passed


def acceptance_specs():
    specs = []

    def add(name, snapshot, needle=None):
        specs.append((name, snapshot, needle))

    add("fully mapped current-head approval passes", fresh())

    snapshot = fresh()
    remove_mapping_row(snapshot, "#100 AC3")
    add("missing acceptance row fails", snapshot, "unmapped acceptance criterion #100 AC3")

    snapshot = fresh()
    replace_issue(
        snapshot,
        "- [x] Incomplete criteria with a closing keyword fail validation.",
        "- [ ] Incomplete criteria with a closing keyword fail validation.",
    )
    add(
        "incomplete criterion with closing keyword fails",
        snapshot,
        "closing keyword used while #100 AC2 is incomplete",
    )

    snapshot = fresh()
    replace_issue(
        snapshot,
        "- [x] Incomplete criteria with a closing keyword fail validation.",
        "- [ ] Incomplete criteria with a closing keyword fail validation.",
    )
    replace_pr(snapshot, "Closes #100", "Refs #100")
    add("incomplete criterion without closing keyword passes", snapshot)

    snapshot = fresh()
    replace_pr(snapshot, "Closes #100", "Fixes #100")
    add("Fixes keyword with checked criteria passes", snapshot)

    snapshot = fresh()
    replace_pr(snapshot, "Closes #100", "Resolves #100")
    add("Resolves keyword with checked criteria passes", snapshot)

    snapshot = fresh()
    replace_issue(
        snapshot,
        "- [x] Incomplete criteria with a closing keyword fail validation.",
        "- [ ] Incomplete criteria with a closing keyword fail validation.",
    )
    replace_pr(snapshot, "Closes #100", "Fixes #100")
    add(
        "Fixes keyword with incomplete criterion fails",
        snapshot,
        "closing keyword used while #100 AC2 is incomplete",
    )

    snapshot = fresh()
    replace_pr(
        snapshot,
        "`tools/check_pr_acceptance.py`; `python3 tools/check_pr_acceptance.py --input test/fixtures/review/baseline.json`",
        "`python3 -V`",
    )
    add(
        "evidence lacking changed file path fails",
        snapshot,
        "evidence for #100 AC1 lacks a changed file or test path",
    )

    snapshot = fresh()
    replace_pr(
        snapshot,
        "`tools/check_pr_acceptance.py`; `python3 tools/check_pr_acceptance.py --input test/fixtures/review/baseline.json`",
        "tools/check_pr_acceptance.py",
    )
    add(
        "evidence lacking concrete command fails",
        snapshot,
        "evidence for #100 AC1 lacks a concrete verification command",
    )

    snapshot = fresh()
    replace_pr(
        snapshot,
        "`tools/check_pr_acceptance.py`; `python3 tools/check_pr_acceptance.py --input test/fixtures/review/baseline.json`",
        "`docs/not-changed.md`; `python3 -V`",
    )
    add(
        "evidence with path outside changed files fails",
        snapshot,
        "evidence for #100 AC1 lacks a changed file or test path",
    )

    snapshot = fresh()
    replace_pr(
        snapshot,
        "`tools/check_pr_acceptance.py`; `python3 tools/check_pr_acceptance.py --input test/fixtures/review/baseline.json`",
        "`tools/check_pr_acceptance.py`; `python3 <command>`",
    )
    add(
        "placeholder command fails",
        snapshot,
        "evidence for #100 AC1 lacks a concrete verification command",
    )

    snapshot = fresh()
    replace_pr(
        snapshot,
        "## Docs/contracts\n\nContributor and testing guidance is updated to match the template.\n\n",
        "",
    )
    add("missing template section fails", snapshot, "missing required section '## Docs/contracts'")

    snapshot = fresh()
    body = pr_body(snapshot)
    body = body.replace("## Tests and gates", "## TMP_HEADING")
    body = body.replace("## Docs/contracts", "## Tests and gates")
    body = body.replace("## TMP_HEADING", "## Docs/contracts")
    set_pr_body(snapshot, body)
    add("out-of-order template sections fail", snapshot, "out of order")

    snapshot = fresh()
    set_pr_body(snapshot, pr_body(snapshot) + "\n## Docs/contracts\n\nDuplicate.\n")
    add("duplicate template section fails", snapshot, "appears more than once")

    snapshot = fresh()
    replace_pr(
        snapshot,
        "Contributor and testing guidance is updated to match the template.",
        "",
    )
    add("empty template section fails", snapshot, "section '## Docs/contracts' is empty")

    snapshot = fresh()
    replace_pr(snapshot, "Closes #100", "None")
    add(
        "missing linked issue reference fails",
        snapshot,
        "Linked issue section does not reference an issue",
    )

    snapshot = fresh()
    snapshot["issues"] = []
    add("linked issue snapshot missing fails", snapshot, "linked issue #100 was not provided")

    snapshot = fresh()
    set_issue_body(snapshot, "# Example issue\n\nNo acceptance criteria here.\n")
    add(
        "linked issue without checkboxes fails",
        snapshot,
        "linked issue #100 has no acceptance criteria checkboxes",
    )

    snapshot = fresh()
    set_pr_body(snapshot, pr_body(snapshot) + "\n\nCloses #101\n")
    add(
        "closing keyword for unlinked issue fails",
        snapshot,
        "closing keyword references #101",
    )

    snapshot = fresh()
    set_waiver(snapshot, annotated=False, checked=False)
    add(
        "waiver on unchecked criterion fails",
        snapshot,
        "waiver for #100 AC2 requires the linked issue criterion to be checked and annotated waived",
    )

    snapshot = fresh()
    set_waiver(snapshot, annotated=False, checked=True)
    add(
        "waiver without issue annotation fails",
        snapshot,
        "waiver for #100 AC2 requires the linked issue criterion to be checked and annotated waived",
    )

    snapshot = fresh()
    replace_issue(
        snapshot,
        "- [x] Incomplete criteria with a closing keyword fail validation.",
        "- [x] Incomplete criteria with a closing keyword fail validation (not waived).",
    )
    replace_pr(snapshot, "| #100 AC2 | Pass |", "| #100 AC2 | Waived |")
    replace_review(snapshot, "- #100 AC2: Pass", "- #100 AC2: Waived")
    add(
        "negated waiver annotation does not allow waiver",
        snapshot,
        "waiver for #100 AC2 requires the linked issue criterion to be checked and annotated waived",
    )

    for annotation in (
        "(wasn't waived)",
        "(wasn’t waived)",
        "(hasn't been waived)",
        "(hasn’t been waived)",
        "(not, however, waived)",
        "(isn't, however, going to be waived)",
        "(won't be waived)",
        "(cannot, however, be waived)",
        "(never, under any circumstances, waived)",
        "(hasn't been, and will not be, waived)",
        "(not, however, under any circumstances, ever waived)",
        "(no longer waived)",
    ):
        snapshot = fresh()
        set_waiver_annotation(snapshot, annotation)
        add(
            f"negated waiver annotation {annotation} does not allow waiver",
            snapshot,
            "waiver for #100 AC2 requires the linked issue criterion to be checked and annotated waived",
        )

    for annotation in (
        "(waived)",
        "(waived: tracked separately)",
        "(waived, not deferred)",
        "(waived without follow-up)",
        "(not deferred; waived)",
        "(was waived, not rejected)",
    ):
        snapshot = fresh()
        set_waiver_annotation(snapshot, annotation)
        add(f"positive waiver annotation {annotation} passes", snapshot)

    snapshot = fresh()
    set_waiver(snapshot, annotated=True, checked=True)
    add("waiver with updated issue passes", snapshot)

    snapshot = fresh()
    replace_issue(
        snapshot,
        "- [x] Incomplete criteria with a closing keyword fail validation.",
        "- [x] Incomplete criteria with a closing keyword fail validation (waived).",
    )
    add(
        "issue waived annotation with Pass mapping fails",
        snapshot,
        "annotated waived in the issue but its mapping verdict is Pass",
    )

    snapshot = fresh()
    set_waiver(snapshot, annotated=True, checked=True, mapping="Waived", review_verdict="Pass")
    add(
        "mapping waiver without reviewer waiver fails",
        snapshot,
        "does not match the PR mapping verdict",
    )

    snapshot = fresh()
    replace_pr(snapshot, "| #100 AC1 | Pass |", "| #100 AC1 | Done |")
    add("invalid mapping verdict fails", snapshot, "invalid verdict")

    snapshot = fresh()
    insert_mapping_row(
        snapshot,
        "| #100 AC1 | Pass | `tools/check_pr_acceptance.py`; `python3 test/scripts/review_gates_self_test.py` |",
    )
    add("duplicate mapping row fails", snapshot, "duplicate mapping row for #100 AC1")

    snapshot = fresh()
    replace_pr(snapshot, "| #100 AC3 |", "| #100 AC9 |")
    add(
        "unknown mapping criterion fails",
        snapshot,
        "mapping row references unknown criterion #100 AC9",
    )

    snapshot = fresh()
    replace_pr(
        snapshot,
        "| Criterion | Verdict | Evidence |",
        "| Criterion | Evidence | Verdict |",
    )
    add("malformed mapping table header fails", snapshot, "Acceptance mapping table header must be")

    snapshot = fresh()
    snapshot["reviews"] = []
    add(
        "missing formal approval fails acceptance",
        snapshot,
        "no formal APPROVED review from refrain-reviewer[bot] exists",
    )

    snapshot = fresh()
    snapshot["reviews"][0]["commit_id"] = OLD_HEAD
    set_review_body(snapshot, replace_once(review_body(snapshot), HEAD, OLD_HEAD))
    add(
        "stale-head approval fails acceptance",
        snapshot,
        "no APPROVED review from refrain-reviewer[bot] on the current head",
    )

    snapshot = fresh()
    append_review(snapshot, "CHANGES_REQUESTED", "2026-01-02T00:00:00Z", "Please revise.")
    add(
        "unresolved changes requested fails acceptance",
        snapshot,
        "unresolved CHANGES_REQUESTED review from refrain-reviewer[bot]",
    )

    snapshot = fresh()
    snapshot["reviews"] = [
        {
            "id": 1,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": "COMMENTED",
            "commit_id": HEAD,
            "body": review_body(snapshot),
            "submitted_at": "2026-01-01T00:00:00Z",
        }
    ]
    snapshot["issue_comments"] = [
        {
            "user": {"login": common.DEFAULT_REVIEWER},
            "body": "APPROVED\n" + review_body(snapshot),
        }
    ]
    add(
        "comment-only verdict fails acceptance",
        snapshot,
        "comment-only verdict does not satisfy the gate",
    )

    snapshot = fresh()
    remove_review_line(snapshot, "- #100 AC3: Pass")
    add(
        "missing per-criterion review verdict fails",
        snapshot,
        "formal review body is missing verdict for #100 AC3",
    )

    snapshot = fresh()
    replace_review(snapshot, "- #100 AC2: Pass", "- #100 AC2: Waived")
    add(
        "mismatched per-criterion review verdict fails",
        snapshot,
        "does not match the PR mapping verdict",
    )

    snapshot = fresh()
    replace_review(snapshot, "- #100 AC1: Pass", "- #100 AC1: Fail")
    add(
        "invalid per-criterion review verdict fails",
        snapshot,
        "formal review verdict for #100 AC1 must be Pass or Waived",
    )

    snapshot = fresh()
    replace_review(snapshot, "Findings: none", "- #100 AC9: Pass\nFindings: none")
    add(
        "unknown criterion in formal review fails",
        snapshot,
        "formal review body gives a verdict for unknown criterion #100 AC9",
    )

    snapshot = fresh()
    replace_review(snapshot, "Findings: none", "- #100 AC1: Pass\nFindings: none")
    add(
        "duplicate criterion verdict in formal review fails",
        snapshot,
        "duplicate formal review verdict for #100 AC1",
    )

    snapshot = fresh()
    replace_review(
        snapshot,
        "Acceptance:\n- #100 AC1: Pass\n- #100 AC2: Pass\n- #100 AC3: Pass\n- #100 AC4: Pass\nFindings: none",
        "Findings: none",
    )
    add(
        "missing Acceptance block in formal review fails",
        snapshot,
        "formal review body is missing the Acceptance per-criterion verdicts",
    )

    snapshot = fresh()
    replace_review(snapshot, "- #100 AC1: Pass", "- #100 AC1 Pass")
    add(
        "malformed per-criterion verdict line fails",
        snapshot,
        "malformed formal review verdict line",
    )

    return specs


def review_evidence_specs():
    specs = []

    def add(name, snapshot, needle=None):
        specs.append((name, snapshot, needle))

    add("current-head complete review passes", fresh())

    snapshot = fresh()
    snapshot["reviews"][0]["commit_id"] = OLD_HEAD
    add(
        "approval on older commit fails",
        snapshot,
        "no APPROVED review from refrain-reviewer[bot] on the current head",
    )

    snapshot = fresh()
    replace_review(snapshot, f"Reviewed-head: {HEAD}", f"Reviewed-head: {OLD_HEAD}")
    add(
        "Reviewed-head mismatch fails",
        snapshot,
        "does not match the current pull request head",
    )

    snapshot = fresh()
    replace_review(snapshot, f"Reviewed-head: {HEAD}", "Reviewed-head: abcdef123456")
    add("short Reviewed-head fails", snapshot, "full 40-character commit SHA")

    snapshot = fresh()
    snapshot["reviews"].insert(
        0,
        {
            "id": 1,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": "APPROVED",
            "commit_id": OLD_HEAD,
            "body": "stale approval",
            "submitted_at": "2026-01-01T00:00:00Z",
        },
    )
    snapshot["reviews"][1]["id"] = 2
    snapshot["reviews"][1]["submitted_at"] = "2026-01-02T00:00:00Z"
    add("newer current-head approval supersedes older approval", snapshot)

    snapshot = fresh()
    set_review_body(
        snapshot,
        replace_once(review_body(snapshot), f"Reviewed-head: {HEAD}", f"Reviewed-head: {OLD_HEAD}"),
    )
    snapshot["reviews"][0]["commit_id"] = HEAD
    snapshot["reviews"].insert(
        0,
        {
            "id": 1,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": "APPROVED",
            "commit_id": OLD_HEAD,
            "body": "old body",
            "submitted_at": "2026-01-01T00:00:00Z",
        },
    )
    snapshot["reviews"][1]["id"] = 2
    snapshot["reviews"][1]["submitted_at"] = "2026-01-02T00:00:00Z"
    add(
        "current approval with stale Reviewed-head fails",
        snapshot,
        "does not match the current pull request head",
    )

    snapshot = fresh()
    snapshot["reviews"] = [
        {
            "id": 1,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": "COMMENTED",
            "commit_id": HEAD,
            "body": review_body(snapshot),
            "submitted_at": "2026-01-01T00:00:00Z",
        }
    ]
    snapshot["issue_comments"] = [
        {
            "user": {"login": common.DEFAULT_REVIEWER},
            "body": review_body(snapshot),
        }
    ]
    add(
        "comment-only approval fails",
        snapshot,
        "comment-only verdict does not satisfy the gate",
    )

    snapshot = fresh()
    comment_body = review_body(snapshot)
    snapshot["reviews"] = []
    snapshot["issue_comments"] = [
        {
            "user": {"login": common.DEFAULT_REVIEWER},
            "body": "Decision: MERGE\n" + comment_body,
        }
    ]
    add(
        "issue comment approval is ignored",
        snapshot,
        "no formal APPROVED review from refrain-reviewer[bot] exists",
    )

    snapshot = fresh()
    snapshot["reviews"][0]["user"]["login"] = "someone[bot]"
    add(
        "approval from wrong identity fails",
        snapshot,
        "no formal APPROVED review from refrain-reviewer[bot] exists",
    )

    snapshot = fresh()
    append_review(snapshot, "CHANGES_REQUESTED", "2026-01-02T00:00:00Z", "Please revise.")
    add(
        "unresolved changes requested fails",
        snapshot,
        "unresolved CHANGES_REQUESTED review from refrain-reviewer[bot]",
    )

    snapshot = fresh()
    snapshot["reviews"] = [
        {
            "id": 1,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": "CHANGES_REQUESTED",
            "commit_id": HEAD,
            "body": "Please revise.",
            "submitted_at": "2026-01-01T00:00:00Z",
        },
        {
            "id": 2,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": "APPROVED",
            "commit_id": HEAD,
            "body": review_body(snapshot),
            "submitted_at": "2026-01-02T00:00:00Z",
        },
    ]
    add("later current-head approval resolves changes requested", snapshot)

    snapshot = fresh()
    snapshot["reviews"] = [
        {
            "id": 1,
            "user": {"login": common.DEFAULT_REVIEWER},
            "state": "CHANGES_REQUESTED",
            "commit_id": HEAD,
            "body": "Please revise.",
            "submitted_at": "2026-01-01T00:00:00Z",
        }
    ]
    add(
        "changes requested without approval fails",
        snapshot,
        "unresolved CHANGES_REQUESTED review from refrain-reviewer[bot]",
    )

    snapshot = fresh()
    snapshot["reviews"][0]["state"] = "DISMISSED"
    add(
        "dismissed approval does not count",
        snapshot,
        "no formal APPROVED review from refrain-reviewer[bot] exists",
    )

    for name, substring, expected in [
        ("missing Reviewed-head", "Reviewed-head:", "missing 'Reviewed-head:'"),
        ("missing Findings", "Findings:", "missing 'Findings:'"),
        ("missing Evidence", "Evidence:", "missing 'Evidence:'"),
        ("missing Origin", "Origin:", "missing 'Origin:'"),
        ("missing Decision", "Decision:", "missing 'Decision:'"),
    ]:
        snapshot = fresh()
        remove_review_line(snapshot, substring)
        add(name + " fails", snapshot, expected)

    snapshot = fresh()
    remove_review_line(snapshot, "Acceptance:")
    for line in list(issue_body_lines(review_body(snapshot))):
        if line.startswith("- #100 AC"):
            set_review_body(snapshot, review_body(snapshot).replace(line + "\n", ""))
    add("missing Acceptance fails", snapshot, "missing 'Acceptance:'")

    snapshot = fresh()
    replace_review(snapshot, "Findings: none", "Findings:\n- Something is wrong.")
    add(
        "Findings without severity and file:line fails",
        snapshot,
        "Findings entry lacks severity and file:line",
    )

    snapshot = fresh()
    replace_review(snapshot, "Findings: none", "Findings:\n- major: missing validation")
    add(
        "Findings without file:line fails",
        snapshot,
        "Findings entry lacks severity and file:line",
    )

    snapshot = fresh()
    replace_review(
        snapshot,
        "Findings: none",
        "Findings:\n- tools/check_pr_acceptance.py:12 missing validation",
    )
    add(
        "Findings without severity fails",
        snapshot,
        "Findings entry lacks severity and file:line",
    )

    snapshot = fresh()
    replace_review(
        snapshot,
        "Findings: none",
        "Findings:\n- major: tools/check_pr_acceptance.py:120 missing validation",
    )
    add("Findings with severity and file:line passes", snapshot)

    for name, location in [
        ("extensionless file", "LICENSE:12"),
        ("dotfile", ".gitignore:4"),
        ("nested extensionless file", ".github/CODEOWNERS:7"),
        ("named extensionless file", "tools/Makefile:22"),
        ("slash extensionless file", "src/extensionless:12"),
        ("line range", "tools/check_review_evidence.py:12-14"),
    ]:
        snapshot = fresh()
        replace_review(
            snapshot,
            "Findings: none",
            f"Findings:\n- major: {location} missing validation",
        )
        add(f"Findings {name} path passes", snapshot)

    snapshot = fresh()
    replace_review(
        snapshot,
        "Findings: none",
        "Findings:\n- major: tools/check_review_evidence.py:12 missing validation\n  on a wrapped continuation line without severity or location",
    )
    add("Findings wrapped continuation passes", snapshot)

    snapshot = fresh()
    replace_review(
        snapshot,
        "Findings: none",
        "Findings:\n  wrapped continuation without a finding entry",
    )
    add(
        "Findings continuation without entry fails",
        snapshot,
        "Findings entry lacks severity and file:line",
    )

    snapshot = fresh()
    replace_review(
        snapshot,
        "Findings: none",
        "Findings:\n- major: foo:12 missing validation",
    )
    add(
        "Findings extensionless lowercase path without line fails",
        snapshot,
        "Findings entry lacks severity and file:line",
    )

    snapshot = fresh()
    replace_review(
        snapshot,
        "Findings: none",
        "Findings:\n- major: LICENSE missing line",
    )
    add(
        "Findings path without line fails",
        snapshot,
        "Findings entry lacks severity and file:line",
    )

    snapshot = fresh()
    replace_review(snapshot, "Findings: none", "Findings: none.")
    add("Findings none with period passes", snapshot)

    snapshot = fresh()
    replace_review(
        snapshot,
        "Origin: none",
        "Origin: introduced by commit abc1234 on pull request #42; missed by earlier tests; prevention: regression test.",
    )
    add("Origin historical details pass", snapshot)

    snapshot = fresh()
    replace_review(snapshot, "Origin: none", "Origin: ...")
    add(
        "Origin placeholder fails",
        snapshot,
        "Origin must be none or describe historical-origin details",
    )

    snapshot = fresh()
    replace_review(snapshot, "Origin: none", "Origin: <details>")
    add(
        "Origin angle placeholder fails",
        snapshot,
        "Origin must be none or describe historical-origin details",
    )

    snapshot = fresh()
    replace_review(snapshot, "Origin: none", "Origin:")
    add("empty Origin fails", snapshot, "formal review field 'Origin' is empty")

    snapshot = fresh()
    set_review_field_line(snapshot, "Evidence", "TBD")
    add("Evidence placeholder fails", snapshot, "Evidence must state what was inspected and run")

    snapshot = fresh()
    replace_review(
        snapshot,
        "Acceptance:\n- #100 AC1: Pass\n- #100 AC2: Pass\n- #100 AC3: Pass\n- #100 AC4: Pass",
        "Acceptance: ...",
    )
    add("Acceptance placeholder fails", snapshot, "Acceptance must list the per-criterion verdicts")

    snapshot = fresh()
    replace_review(snapshot, "Decision: MERGE", "Decision: BLOCK")
    add("Decision BLOCK fails", snapshot, "Decision must be MERGE")

    snapshot = fresh()
    replace_review(snapshot, "Decision: MERGE", "Decision: MERGE.")
    add("Decision MERGE with period passes", snapshot)

    snapshot = fresh()
    snapshot["reviews"][0]["body"] = ""
    add("empty review body fails", snapshot, "formal review body is empty")

    snapshot = fresh()
    replace_review(
        snapshot,
        "Decision: MERGE",
        "Decision: MERGE\nDecision: MERGE",
    )
    add("duplicate review field fails", snapshot, "review field 'Decision' appears more than once")

    return specs


def issue_body_lines(text):
    return text.splitlines()


def run_cli(script_name, snapshot, extra_env=None):
    with tempfile.NamedTemporaryFile(
        mode="w", suffix=".json", prefix="review-gate-", delete=False, encoding="utf-8"
    ) as handle:
        json.dump(snapshot, handle)
        path = handle.name
    env = os.environ.copy()
    for name in (
        "GITHUB_TOKEN",
        "GH_TOKEN",
        "GITHUB_EVENT_PATH",
        "GITHUB_REPOSITORY",
        "REFRAIN_PR_NUMBER",
        "REFRAIN_REVIEWER_LOGIN",
    ):
        env.pop(name, None)
    if extra_env:
        env.update(extra_env)
    try:
        return subprocess.run(
            [sys.executable, str(TOOLS / script_name), "--input", path],
            cwd=ROOT,
            env=env,
            capture_output=True,
            text=True,
            timeout=30,
        )
    finally:
        os.unlink(path)


def check_cli_and_docs():
    count = 0
    result = run_cli("check_pr_acceptance.py", fresh())
    if result.returncode != 0 or "acceptance mapping: OK" not in result.stdout:
        raise AssertionError(
            f"acceptance CLI failed: rc={result.returncode} out={result.stdout!r} err={result.stderr!r}"
        )
    count += 1
    result = run_cli("check_review_evidence.py", fresh())
    if result.returncode != 0 or "review evidence: OK" not in result.stdout:
        raise AssertionError(
            f"review CLI failed: rc={result.returncode} out={result.stdout!r} err={result.stderr!r}"
        )
    count += 1

    custom = fresh()
    custom["reviews"][0]["user"]["login"] = "custom-reviewer[bot]"
    result = run_cli("check_review_evidence.py", custom)
    if result.returncode != 1 or "no formal APPROVED review" not in result.stderr:
        raise AssertionError(
            f"default reviewer should reject custom login: rc={result.returncode} err={result.stderr!r}"
        )
    count += 1
    result = run_cli(
        "check_review_evidence.py",
        custom,
        {"REFRAIN_REVIEWER_LOGIN": "custom-reviewer[bot]"},
    )
    if result.returncode != 0 or "review evidence: OK" not in result.stdout:
        raise AssertionError(
            f"env reviewer override failed: rc={result.returncode} err={result.stderr!r}"
        )
    count += 1
    result = run_cli(
        "check_pr_acceptance.py",
        custom,
        {"REFRAIN_REVIEWER_LOGIN": "custom-reviewer[bot]"},
    )
    if result.returncode != 0 or "acceptance mapping: OK" not in result.stdout:
        raise AssertionError(
            f"acceptance env reviewer override failed: rc={result.returncode} err={result.stderr!r}"
        )
    count += 1

    env = os.environ.copy()
    for name in ("GITHUB_TOKEN", "GH_TOKEN", "GITHUB_EVENT_PATH", "GITHUB_REPOSITORY"):
        env.pop(name, None)
    missing = subprocess.run(
        [sys.executable, str(TOOLS / "check_review_evidence.py"), "--input", str(ROOT / "test/fixtures/review/missing.json")],
        cwd=ROOT,
        env=env,
        capture_output=True,
        text=True,
        timeout=30,
    )
    if missing.returncode != 2:
        raise AssertionError(f"missing snapshot should exit 2: {missing.returncode}")
    count += 1

    template_text = (ROOT / ".github/pull_request_template.md").read_text(encoding="utf-8")
    sections, errors = common.required_section_contents(template_text)
    if errors:
        raise AssertionError(f"PR template sections invalid: {errors}")
    headings = [heading for heading, _ in common.markdown_sections(template_text)]
    if headings != list(common.REQUIRED_SECTIONS):
        raise AssertionError(f"PR template headings out of order: {headings}")
    count += 1

    contributing = (ROOT / "CONTRIBUTING.md").read_text(encoding="utf-8")
    for heading in common.REQUIRED_SECTIONS:
        if f"## {heading}" not in contributing:
            raise AssertionError(f"CONTRIBUTING.md missing section '## {heading}'")
    for token in (
        "acceptance mapping",
        "review evidence",
        "up to date",
        "Decision: MERGE",
        "Reviewed-head:",
        "Findings:",
        "Origin:",
    ):
        if token not in contributing:
            raise AssertionError(f"CONTRIBUTING.md missing {token!r}")
    count += 1

    testing = (ROOT / "docs/testing.md").read_text(encoding="utf-8")
    for token in ("check_pr_acceptance.py", "check_review_evidence.py"):
        if token not in testing:
            raise AssertionError(f"docs/testing.md missing {token!r}")
    count += 1
    return count


def check_event_resolution():
    count = 0
    args = SimpleNamespace(pr=None)
    assert common.resolve_pr_number(args, {"pull_request": {"number": 42}}, None) == 42
    count += 1
    assert (
        common.resolve_pr_number(
            args,
            {"pull_request": {"head": {"sha": "a" * 40}}, "number": 43},
            None,
        )
        == 43
    )
    count += 1
    assert (
        common.resolve_pr_number(
            args, {"pull_request": None, "number": "44"}, None
        )
        == 44
    )
    count += 1
    assert (
        common.resolve_pr_number(
            args, {"merge_group": {"head_ref": "refs/pull/45/head"}}, None
        )
        == 45
    )
    count += 1

    for bad in (0, -1, "not-a-number"):
        count += assert_gate_error(
            lambda bad=bad: common.resolve_pr_number(
                SimpleNamespace(pr=bad), {}, None
            ),
            "--pr must be a positive integer",
        )

    previous = os.environ.get("REFRAIN_PR_NUMBER")
    os.environ["REFRAIN_PR_NUMBER"] = "not-a-number"
    try:
        count += assert_gate_error(
            lambda: common.resolve_pr_number(args, {}, None),
            "REFRAIN_PR_NUMBER must be a positive integer",
        )
    finally:
        if previous is None:
            os.environ.pop("REFRAIN_PR_NUMBER", None)
        else:
            os.environ["REFRAIN_PR_NUMBER"] = previous

    event = {
        "merge_group": {
            "head_ref": "refs/heads/gh-readonly-queue/main/pr-321-abcdef",
            "head_sha": "a" * 40,
            "base_ref": "refs/heads/main",
        }
    }
    assert common.resolve_pr_number(args, event, None) == 321
    count += 1

    class StubClient:
        repo = "o/r"

        def __init__(self, result):
            self.result = result
            self.paths = []

        def get(self, path, params=None):
            self.paths.append(path)
            return self.result

    stub = StubClient(
        [
            {"number": 77, "base": {"ref": "main"}},
            {"number": 78, "base": {"ref": "release"}},
        ]
    )
    event = {
        "merge_group": {
            "head_ref": "refs/heads/gh-readonly-queue/main/batch-abc",
            "head_sha": "b" * 40,
            "base_ref": "refs/heads/main",
        }
    }
    assert common.resolve_pr_number(args, event, stub) == 77
    assert stub.paths == [f"/repos/o/r/commits/{'b' * 40}/pulls"]
    count += 1

    stub = StubClient([{"number": 88, "base": {"ref": "main"}}])
    event = {
        "merge_group": {
            "head_ref": "refs/heads/gh-readonly-queue/main/no-suffix",
            "head_sha": "c" * 40,
            "base_ref": "refs/heads/main",
        }
    }
    assert common.resolve_pr_number(args, event, stub) == 88
    count += 1

    stub = StubClient([{"number": 91, "base": {"ref": "main"}}])
    event = {
        "merge_group": {
            "head_ref": "refs/heads/gh-readonly-queue/main/batch-abc",
            "head_commit": {"id": "e" * 40},
            "base_ref": "refs/heads/main",
        }
    }
    assert common.resolve_pr_number(args, event, stub) == 91
    assert stub.paths == [f"/repos/o/r/commits/{'e' * 40}/pulls"]
    count += 1

    stub = StubClient([{"number": 0}, {"number": 73, "base": {"ref": "main"}}])
    event = {
        "merge_group": {
            "head_ref": "refs/heads/gh-readonly-queue/main/batch-abc",
            "head_sha": "1" * 40,
            "base_ref": "refs/heads/main",
        }
    }
    assert common.resolve_pr_number(args, event, stub) == 73
    count += 1

    stub = StubClient([{"number": 74, "base": "main"}])
    assert common.resolve_pr_number(args, event, stub) == 74
    count += 1

    stub = StubClient({"not": "a list"})
    count += assert_gate_error(
        lambda: common.resolve_pr_number(args, event, stub),
        "GitHub API found no pull request for the merge_group head commit",
    )

    stub = StubClient(
        [
            {"number": 75, "base": {"ref": "main"}},
            {"number": 76, "base": {"ref": "main"}},
        ]
    )
    count += assert_gate_error(
        lambda: common.resolve_pr_number(args, event, stub),
        "merge_group commit maps to multiple pull requests; set REFRAIN_PR_NUMBER",
    )

    count += assert_gate_error(
        lambda: common.resolve_pr_number(
            args,
            {
                "merge_group": {
                    "head_ref": "refs/heads/gh-readonly-queue/main/batch-abc"
                }
            },
            None,
        ),
        "merge_group event has no head_ref pull-request suffix or head_sha",
    )
    count += assert_gate_error(
        lambda: common.resolve_pr_number(args, {}, None),
        "pull request number not found in event payload",
    )

    old = os.environ.get("REFRAIN_PR_NUMBER")
    os.environ["REFRAIN_PR_NUMBER"] = "55"
    try:
        assert common.resolve_pr_number(args, {"merge_group": {}}, None) == 55
        assert common.resolve_pr_number(SimpleNamespace(pr=66), {"merge_group": {}}, None) == 66
    finally:
        if old is None:
            os.environ.pop("REFRAIN_PR_NUMBER", None)
        else:
            os.environ["REFRAIN_PR_NUMBER"] = old
    count += 1

    event = {
        "merge_group": {
            "head_ref": "refs/heads/gh-readonly-queue/main/no-suffix",
            "head_sha": "d" * 40,
        }
    }
    try:
        common.resolve_pr_number(args, event, None)
    except common.GateInputError:
        count += 1
    else:
        raise AssertionError("merge_group without API client should fail closed")
    return count


def assert_gate_error(action, needle):
    try:
        action()
    except common.GateInputError as error:
        if needle not in str(error):
            raise AssertionError(
                f"expected {needle!r} in GateInputError, got {str(error)!r}"
            ) from error
        return 1
    raise AssertionError(f"expected GateInputError containing {needle!r}")


class FakeResponse:
    def __init__(self, payload=b"{}"):
        self.payload = payload

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, traceback):
        return False

    def read(self, size=-1):
        if size is None or size < 0:
            return self.payload
        return self.payload[:size]


class UnreadableHTTPError(urllib.error.HTTPError):
    def read(self, amount=None):
        raise OSError("error body unavailable")


class StubGitHubClient:
    def __init__(self, repo="owner/name", token="token", api_url=None):
        self.repo = repo
        self.token = token
        self.api_url = api_url or "https://api.github.com"
        self.pr_response = {}
        self.files = []
        self.reviews = []
        self.issues = {}
        self.paths = []
        self.paginated_paths = []

    def get(self, path, params=None):
        self.paths.append(path)
        if path == f"/repos/{self.repo}/pulls/7":
            return self.pr_response
        prefix = f"/repos/{self.repo}/issues/"
        if path.startswith(prefix):
            number = int(path[len(prefix):])
            value = self.issues.get(number, {"number": number, "body": ""})
            if isinstance(value, Exception):
                raise value
            return value
        raise AssertionError(f"unexpected GitHub API path {path}")

    def get_paginated(self, path, params=None):
        self.paginated_paths.append(path)
        if path.endswith("/files"):
            if isinstance(self.files, Exception):
                raise self.files
            return self.files
        if path.endswith("/reviews"):
            if isinstance(self.reviews, Exception):
                raise self.reviews
            return self.reviews
        raise AssertionError(f"unexpected paginated GitHub API path {path}")


def temp_json_path(payload):
    handle = tempfile.NamedTemporaryFile(
        mode="w",
        suffix=".json",
        prefix="review-gate-test-",
        delete=False,
        encoding="utf-8",
    )
    try:
        if isinstance(payload, str):
            handle.write(payload)
        else:
            json.dump(payload, handle)
    finally:
        handle.close()
    return handle.name


def check_http_client():
    count = 0
    client = common.GitHubClient(
        "owner/name", "token", api_url="https://api.example/"
    )
    assert client.api_url == "https://api.example"
    count += 1

    with mock.patch.dict(
        os.environ, {"GITHUB_API_URL": "https://env.example/"}, clear=True
    ):
        assert (
            common.GitHubClient("owner/name", "token").api_url
            == "https://env.example"
        )
    count += 1
    with mock.patch.dict(os.environ, {}, clear=True):
        assert (
            common.GitHubClient("owner/name", "token").api_url
            == "https://api.github.com"
        )
    count += 1

    count += assert_gate_error(
        lambda: common.GitHubClient("invalid", "token"),
        "repository must be owner/name",
    )
    count += assert_gate_error(
        lambda: common.GitHubClient("/", "token"),
        "repository must be owner/name",
    )

    with mock.patch.object(
        common.urllib.request,
        "urlopen",
        return_value=FakeResponse(b'{"ok": true}'),
    ) as opened:
        assert client._get(
            "/repos/owner/name/pulls/1", {"state": "open"}
        ) == {"ok": True}
        request = opened.call_args.args[0]
        assert (
            request.full_url
            == "https://api.example/repos/owner/name/pulls/1?state=open"
        )
        assert request.get_header("Authorization") == "Bearer token"
    count += 1

    http_error = urllib.error.HTTPError(
        "https://api.example/repos/owner/name/pulls/1",
        403,
        "Forbidden",
        {},
        io.BytesIO(b"rate limited"),
    )
    with mock.patch.object(
        common.urllib.request, "urlopen", side_effect=http_error
    ):
        count += assert_gate_error(
            lambda: client._get("/repos/owner/name/pulls/1"),
            "returned HTTP 403: rate limited",
        )

    unreadable = UnreadableHTTPError(
        "https://api.example/x", 500, "Server Error", {}, None
    )
    with mock.patch.object(
        common.urllib.request, "urlopen", side_effect=unreadable
    ):
        count += assert_gate_error(
            lambda: client._get("/x"), "returned HTTP 500: "
        )

    for error in (
        urllib.error.URLError("dns failure"),
        TimeoutError("timed out"),
        OSError("connection reset"),
    ):
        with mock.patch.object(
            common.urllib.request, "urlopen", side_effect=error
        ):
            count += assert_gate_error(
                lambda: client._get("/x"), "GitHub API /x failed:"
            )

    for payload in (b"{not json", b"\xff\xfe"):
        with mock.patch.object(
            common.urllib.request,
            "urlopen",
            return_value=FakeResponse(payload),
        ):
            count += assert_gate_error(
                lambda: client._get("/x"), "returned invalid JSON"
            )

    with mock.patch.object(common, "API_MAX_BYTES", 8):
        with mock.patch.object(
            common.urllib.request,
            "urlopen",
            return_value=FakeResponse(b"123456789"),
        ):
            count += assert_gate_error(
                lambda: client._get("/x"), "response exceeds size limit"
            )

    client._get = lambda path, params=None: {"not": "a list"}
    count += assert_gate_error(
        lambda: client.get_paginated("/items"), "did not return a list"
    )

    calls = []

    def multi_page(path, params=None):
        calls.append((path, dict(params or {})))
        page = params["page"]
        if page == 1:
            return [{"id": index} for index in range(100)]
        if page == 2:
            return [{"id": 100}, {"id": 101}]
        raise AssertionError(f"unexpected page {page}")

    client._get = multi_page
    items = client.get_paginated("/items", {"state": "all"})
    assert len(items) == 102
    assert [call[1]["page"] for call in calls] == [1, 2]
    assert all(
        call[1]["per_page"] == 100 and call[1]["state"] == "all"
        for call in calls
    )
    count += 1

    calls = []

    def second_page_short(path, params=None):
        calls.append(params["page"])
        if params["page"] == 1:
            return [{"id": index} for index in range(100)]
        if params["page"] == 2:
            return [{"id": index} for index in range(99)]
        raise AssertionError("short page should stop pagination")

    client._get = second_page_short
    assert len(client.get_paginated("/items")) == 199
    assert calls == [1, 2]
    count += 1

    calls = []

    def first_page_short(path, params=None):
        calls.append(params["page"])
        if params["page"] == 1:
            return [{"id": 1}]
        raise AssertionError("short first page should stop pagination")

    client._get = first_page_short
    assert client.get_paginated("/items") == [{"id": 1}]
    assert calls == [1]
    count += 1

    calls = []

    def endless_pages(path, params=None):
        calls.append(params["page"])
        return [{"id": index} for index in range(100)]

    client._get = endless_pages
    count += assert_gate_error(
        lambda: client.get_paginated("/items"),
        f"exceeded {common.API_MAX_PAGES} pages",
    )
    assert len(calls) == common.API_MAX_PAGES == 30
    return count


def check_normalize_snapshot():
    count = 0
    count += assert_gate_error(
        lambda: common.normalize_snapshot([]), "snapshot must be a JSON object"
    )

    bad = fresh()
    bad["pull_request"] = None
    count += assert_gate_error(
        lambda: common.normalize_snapshot(bad),
        "snapshot is missing the pull_request object",
    )

    for number in (0, "1"):
        bad = fresh()
        bad["pull_request"]["number"] = number
        count += assert_gate_error(
            lambda: common.normalize_snapshot(bad),
            "snapshot pull_request.number must be a positive integer",
        )

    for head in ({"sha": "abc"}, {}):
        bad = fresh()
        bad["pull_request"]["head"] = head
        bad["pull_request"].pop("head_sha", None)
        bad.pop("head_sha", None)
        count += assert_gate_error(
            lambda: common.normalize_snapshot(bad),
            "snapshot head commit must be a 40-character SHA",
        )

    bad = fresh()
    bad["pull_request"]["body"] = 7
    count += assert_gate_error(
        lambda: common.normalize_snapshot(bad),
        "snapshot pull_request.body must be a string",
    )

    bad = fresh()
    bad["reviews"] = {"id": 1}
    count += assert_gate_error(
        lambda: common.normalize_snapshot(bad), "snapshot reviews must be a list"
    )

    bad = fresh()
    bad["issues"] = "not a list or object"
    count += assert_gate_error(
        lambda: common.normalize_snapshot(bad),
        "snapshot issues must be a list or object",
    )

    fallback = {
        "head_sha": "a" * 40,
        "changed_files": ["fallback.txt"],
        "pull_request": {"number": 5, "body": None, "base": {"sha": "b" * 40}},
        "reviews": [],
        "issues": {"100": {"body": "issue body"}},
    }
    snapshot = common.normalize_snapshot(fallback)
    assert snapshot.number == 5
    assert snapshot.head_sha == "a" * 40
    assert snapshot.body == ""
    assert snapshot.changed_files == ["fallback.txt"]
    assert snapshot.issues == [{"body": "issue body", "number": 100}]
    assert snapshot.base_sha == "b" * 40
    count += 1

    fallback = {
        "pull_request": {
            "number": 6,
            "head_sha": "c" * 40,
            "body": "text",
            "files": [
                {"path": "path.txt"},
                {"filename": "filename.txt"},
                "string.txt",
                {"bad": 1},
                "",
            ],
        },
        "reviews": [{"id": 1}],
        "issues": [{"number": 100}, "ignored"],
    }
    snapshot = common.normalize_snapshot(fallback)
    assert snapshot.head_sha == "c" * 40
    assert snapshot.changed_files == ["path.txt", "filename.txt", "string.txt"]
    assert snapshot.issues == [{"number": 100}]
    count += 1

    fallback = fresh()
    fallback["pull_request"]["files"] = "not a list"
    fallback["issues"] = {"abc": {"body": "text"}, "101": "ignored"}
    snapshot = common.normalize_snapshot(fallback)
    assert snapshot.changed_files == []
    assert snapshot.issues == [{"body": "text"}]
    count += 1
    return count


def check_load_snapshot():
    count = 0
    base_args = SimpleNamespace(input=None, pr=7, repo=None, event_path=None)
    missing_path = "/nonexistent/refrain-review-gate-snapshot.json"
    args = SimpleNamespace(
        input=missing_path, pr=None, repo=None, event_path=None
    )
    count += assert_gate_error(
        lambda: common.load_snapshot(args), "cannot read snapshot"
    )

    malformed_path = temp_json_path("{")
    try:
        args = SimpleNamespace(
            input=malformed_path, pr=None, repo=None, event_path=None
        )
        count += assert_gate_error(
            lambda: common.load_snapshot(args), "cannot read snapshot"
        )
    finally:
        os.unlink(malformed_path)

    valid_path = temp_json_path(fresh())
    try:
        args = SimpleNamespace(
            input=valid_path, pr=None, repo=None, event_path=None
        )
        snapshot = common.load_snapshot(args)
        assert snapshot.number == fresh()["pull_request"]["number"]
        count += 1
    finally:
        os.unlink(valid_path)

    args = SimpleNamespace(input=None, pr=7, repo=None, event_path=None)
    with mock.patch.dict(os.environ, {}, clear=True):
        count += assert_gate_error(
            lambda: common.load_snapshot(args),
            "GITHUB_TOKEN or GH_TOKEN is required without --input",
        )

    for repo in ("bad", "owner/name/extra", ""):
        args = SimpleNamespace(input=None, pr=7, repo=repo, event_path=None)
        with mock.patch.dict(
            os.environ, {"GITHUB_TOKEN": "token"}, clear=True
        ):
            count += assert_gate_error(
                lambda: common.load_snapshot(args),
                "GITHUB_REPOSITORY or --repo must name owner/repository",
            )

    with mock.patch.dict(
        os.environ, {"GITHUB_TOKEN": "token"}, clear=True
    ):
        count += assert_gate_error(
            lambda: common.load_snapshot(base_args),
            "GITHUB_REPOSITORY or --repo must name owner/repository",
        )

    with mock.patch.dict(os.environ, {}, clear=True):
        assert common.read_event(None) == {}
        count += 1

    event_path = temp_json_path({"pull_request": {"number": 9}})
    try:
        assert common.read_event(event_path) == {"pull_request": {"number": 9}}
        count += 1
        with mock.patch.dict(
            os.environ, {"GITHUB_EVENT_PATH": event_path}, clear=True
        ):
            assert common.read_event(None) == {"pull_request": {"number": 9}}
            count += 1
    finally:
        os.unlink(event_path)

    bad_event = temp_json_path("{")
    non_object_event = temp_json_path([])
    try:
        with mock.patch.dict(
            os.environ,
            {"GITHUB_TOKEN": "token", "GITHUB_REPOSITORY": "owner/name"},
            clear=True,
        ):
            for path in (missing_path, bad_event):
                args = SimpleNamespace(
                    input=None, pr=None, repo=None, event_path=path
                )
                count += assert_gate_error(
                    lambda: common.load_snapshot(args),
                    "cannot read GitHub event payload",
                )
            args = SimpleNamespace(
                input=None, pr=None, repo=None, event_path=non_object_event
            )
            count += assert_gate_error(
                lambda: common.load_snapshot(args),
                "GitHub event payload must be a JSON object",
            )
    finally:
        os.unlink(bad_event)
        os.unlink(non_object_event)

    env = {"GITHUB_TOKEN": "token", "GITHUB_REPOSITORY": "owner/name"}
    valid_pr = {
        "head": {"sha": HEAD},
        "base": {"sha": "b" * 40},
        "body": "## Linked issue\n\n#100",
    }

    stub = StubGitHubClient()
    stub.pr_response = []
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            count += assert_gate_error(
                lambda: common.load_snapshot(base_args),
                "GitHub pull request response was not an object",
            )

    for pr_response in (
        {"body": "text", "base": {"sha": "b" * 40}},
        {"head": {"sha": "not-a-sha"}, "body": "text"},
    ):
        stub = StubGitHubClient()
        stub.pr_response = pr_response
        with mock.patch.dict(os.environ, env, clear=True):
            with mock.patch.object(common, "GitHubClient", return_value=stub):
                count += assert_gate_error(
                    lambda: common.load_snapshot(base_args),
                    "snapshot head commit must be a 40-character SHA",
                )

    stub = StubGitHubClient()
    stub.pr_response = {"head": {"sha": HEAD}, "body": 7}
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            count += assert_gate_error(
                lambda: common.load_snapshot(base_args),
                "GitHub pull request body was not a string",
            )

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    stub.reviews = {"not": "a list"}
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            count += assert_gate_error(
                lambda: common.load_snapshot(base_args),
                "snapshot reviews must be a list",
            )

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    stub.files = [
        {"filename": "tools/check_pr_acceptance.py"},
        {"bad": 1},
        "ignored-string",
    ]
    stub.reviews = [{"id": 1}]
    stub.issues = {100: {"number": 100, "body": "- [x] criterion"}}
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            snapshot = common.load_snapshot(base_args, require_issues=True)
    assert snapshot.number == 7
    assert snapshot.head_sha == HEAD
    assert snapshot.changed_files == ["tools/check_pr_acceptance.py"]
    assert snapshot.reviews == [{"id": 1}]
    assert snapshot.issues == [{"number": 100, "body": "- [x] criterion"}]
    assert stub.paths == [
        "/repos/owner/name/pulls/7",
        "/repos/owner/name/issues/100",
    ]
    assert stub.paginated_paths == [
        "/repos/owner/name/pulls/7/files",
        "/repos/owner/name/pulls/7/reviews",
    ]
    count += 1

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    stub.issues = {100: ["not", "an", "object"]}
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            snapshot = common.load_snapshot(base_args, require_issues=True)
    assert snapshot.issues == [{"number": 100, "body": ""}]
    count += 1

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    stub.issues = {
        100: common.GateInputError(
            "GitHub API /repos/owner/name/issues/100 returned HTTP 500: boom"
        )
    }
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            count += assert_gate_error(
                lambda: common.load_snapshot(base_args, require_issues=True),
                "HTTP 500",
            )

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    stub.issues = {100: common.GateInputError("issue fetch should be skipped")}
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            snapshot = common.load_snapshot(base_args, require_issues=False)
    assert snapshot.issues == []
    assert stub.paths == ["/repos/owner/name/pulls/7"]
    count += 1

    stub = StubGitHubClient()
    stub.pr_response = {
        "head": {"sha": HEAD},
        "base": "not-an-object",
    }
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            snapshot = common.load_snapshot(base_args)
    assert snapshot.body == ""
    assert snapshot.base_sha == ""
    assert snapshot.changed_files == []
    count += 1

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    stub.files = common.GateInputError("files request failed")
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            count += assert_gate_error(
                lambda: common.load_snapshot(base_args), "files request failed"
            )

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    stub.reviews = common.GateInputError("reviews request failed")
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            count += assert_gate_error(
                lambda: common.load_snapshot(base_args), "reviews request failed"
            )

    stub = StubGitHubClient()
    stub.pr_response = {
        "head": {"sha": HEAD},
        "base": {"sha": "b" * 40},
        "body": "## Linked issue\n\nNo linked issue",
    }
    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            snapshot = common.load_snapshot(base_args, require_issues=True)
    assert snapshot.issues == []
    assert stub.paths == ["/repos/owner/name/pulls/7"]
    count += 1

    stub = StubGitHubClient()
    stub.pr_response = valid_pr
    with mock.patch.dict(
        os.environ,
        {"GH_TOKEN": "token", "GITHUB_REPOSITORY": "owner/name"},
        clear=True,
    ):
        with mock.patch.object(common, "GitHubClient", return_value=stub):
            snapshot = common.load_snapshot(base_args)
    assert snapshot.head_sha == HEAD
    count += 1

    with mock.patch.dict(os.environ, env, clear=True):
        with mock.patch.object(
            common.urllib.request,
            "urlopen",
            side_effect=urllib.error.URLError("offline"),
        ):
            count += assert_gate_error(
                lambda: common.load_snapshot(base_args),
                "GitHub API /repos/owner/name/pulls/7 failed",
            )
    return count


def ceiling_fixture(tmpdir, name, source):
    path = os.path.join(tmpdir, name)
    with open(path, "w", encoding="utf-8") as handle:
        handle.write(source)
    return path


def ceiling_source(entries):
    lines = ["REVIEWED_EXEMPTIONS = ["]
    for path, maximum in entries:
        lines.append("    ReviewedExemption(")
        lines.append("        %r," % path)
        lines.append("        %d," % maximum)
        lines.append("        \"fixture rationale\",")
        lines.append("    ),")
    lines.append("]")
    return "\n".join(lines) + "\n"


def ceiling_snapshot(extra_files):
    snapshot = fresh()
    files = snapshot["pull_request"]["files"]
    for name in extra_files:
        files.append({"filename": name})
    return snapshot


CEILING_GUARD = "tools/check_file_size.py"
CEILING_BLOCK = (
    "File-size:\n"
    "  Tier: independent\n"
    "  Paths: src/net/server.cpp\n"
    "  Why: the net dispatcher is one state machine and splitting it would "
    "scatter the write-order invariants\n"
    "  Owner: net lead\n"
)


def check_ceiling_evidence():
    count = 0
    base = ceiling_source([("src/net/server.cpp", 5655)])
    raised = ceiling_source([("src/net/server.cpp", 5700)])
    lowered = ceiling_source([("src/net/server.cpp", 5500)])
    with tempfile.TemporaryDirectory() as tmp:
        base_file = ceiling_fixture(tmp, "base.py", base)
        raised_file = ceiling_fixture(tmp, "raised.py", raised)
        lowered_file = ceiling_fixture(tmp, "lowered.py", lowered)
        env_raise = {
            "REFRAIN_CEILING_BASE_FILE": base_file,
            "REFRAIN_CEILING_HEAD_FILE": raised_file,
        }
        env_lower = {
            "REFRAIN_CEILING_BASE_FILE": base_file,
            "REFRAIN_CEILING_HEAD_FILE": lowered_file,
        }

        # A ceiling raise without the File-size block fails.
        snapshot = ceiling_snapshot([CEILING_GUARD])
        result = run_cli("check_review_evidence.py", snapshot, env_raise)
        if result.returncode != 1 or "file-size justification block" not in (
            result.stdout + result.stderr
        ).lower():
            raise AssertionError(
                f"ceiling raise without block must fail: rc={result.returncode} "
                f"out={result.stdout} err={result.stderr}"
            )
        count += 1

        # A justified independent raise passes.
        snapshot = ceiling_snapshot([CEILING_GUARD])
        set_review_body(snapshot, review_body(snapshot) + "\n" + CEILING_BLOCK)
        result = run_cli("check_review_evidence.py", snapshot, env_raise)
        if result.returncode != 0:
            raise AssertionError(
                f"justified independent raise must pass: rc={result.returncode} "
                f"out={result.stdout} err={result.stderr}"
            )
        count += 1

        # Lowering a ceiling needs no block.
        snapshot = ceiling_snapshot([CEILING_GUARD])
        result = run_cli("check_review_evidence.py", snapshot, env_lower)
        if result.returncode != 0:
            raise AssertionError(
                f"ceiling lowering must pass: rc={result.returncode}"
            )
        count += 1

        # A block that does not name every changed path fails.
        snapshot = ceiling_snapshot([CEILING_GUARD])
        set_review_body(
            snapshot,
            review_body(snapshot) + "\n"
            + CEILING_BLOCK.replace("src/net/server.cpp", "src/other.cpp"),
        )
        result = run_cli("check_review_evidence.py", snapshot, env_raise)
        if result.returncode != 1 or "does not name" not in (
            result.stdout + result.stderr
        ).lower():
            raise AssertionError(
                f"block missing the path must fail: rc={result.returncode}"
            )
        count += 1

        # A tier that is not an independent review fails.
        snapshot = ceiling_snapshot([CEILING_GUARD])
        set_review_body(
            snapshot,
            review_body(snapshot) + "\n"
            + CEILING_BLOCK.replace("Tier: independent", "Tier: self"),
        )
        result = run_cli("check_review_evidence.py", snapshot, env_raise)
        if result.returncode != 1 or "tier must be independent" not in (
            result.stdout + result.stderr
        ).lower():
            raise AssertionError(f"non-independent tier must fail: rc={result.returncode}")
        count += 1

        # A PR that does not touch the guard ignores the ceiling env.
        result = run_cli("check_review_evidence.py", fresh(), env_raise)
        if result.returncode != 0:
            raise AssertionError(
                f"non-guard PR must ignore ceilings: rc={result.returncode}"
            )
        count += 1
    return count


def main() -> int:
    acceptance_count = check_specs(
        "acceptance", acceptance.validate_acceptance, acceptance_specs()
    )
    review_count = check_specs(
        "review", review_evidence.validate_review_evidence, review_evidence_specs()
    )
    cli_count = check_cli_and_docs()
    event_count = check_event_resolution()
    http_count = check_http_client()
    snapshot_count = check_normalize_snapshot()
    load_count = check_load_snapshot()
    ceiling_count = check_ceiling_evidence()
    print(
        "review gates self-test: OK "
        f"({acceptance_count} acceptance cases, {review_count} review cases, "
        f"{cli_count} CLI/doc cases, {event_count} event-resolution cases, "
        f"{http_count} HTTP cases, {snapshot_count} snapshot cases, "
        f"{load_count} load cases, {ceiling_count} ceiling cases)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
