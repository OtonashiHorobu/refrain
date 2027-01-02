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
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace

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


def main() -> int:
    acceptance_count = check_specs(
        "acceptance", acceptance.validate_acceptance, acceptance_specs()
    )
    review_count = check_specs(
        "review", review_evidence.validate_review_evidence, review_evidence_specs()
    )
    cli_count = check_cli_and_docs()
    event_count = check_event_resolution()
    print(
        "review gates self-test: OK "
        f"({acceptance_count} acceptance cases, {review_count} review cases, "
        f"{cli_count} CLI/doc cases, {event_count} event-resolution cases)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
