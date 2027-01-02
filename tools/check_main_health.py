#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Pre-merge main-health gate (CI).

A merge queue with strict required checks only guarantees that each entry was
tested against a recent main; it cannot notice that the latest main push
itself failed or is still running. When main is red, every queued merge lands
on broken code and the failure attribution for later runs becomes unreliable.

This gate runs on pull_request and merge_group events. It reads the workflow
runs of the default branch and reports the state of the latest push run:

- Latest run completed successfully -> the gate passes.
- Latest run is queued/in-progress/pending -> non-revert merges wait: the
  queue must not build a merge result whose base state is unknown.
- Latest run failed or was cancelled -> non-revert merges are blocked until
  someone triages main: apply the 'main-health' label to the pull request
  (meaning: the base failure is understood and unrelated to this change), or
  land an emergency revert first.

Emergency reverts and fixes for the broken state stay allowed without the
label: a pull request whose title starts with 'Revert ', 'revert:',
'fix: main' or 'emergency:' is a repair of main, and blocking it would keep
main red longer. The escape hatch exists so the fastest path back to green is
never gated.

Live mode needs GITHUB_TOKEN or GH_TOKEN plus GITHUB_REPOSITORY (or --repo)
and a pull-request number (--pr, REFRAIN_PR_NUMBER, or the event payload).
Offline and self-test mode reads a snapshot JSON with --input:

    {"pull_request": {...}, "reviews": [...],
     "branch_runs": [ {"name": ..., "event": "push", "status": ...,
                       "conclusion": ..., "head_sha": ...}, ... ]}

branch_runs is the newest-first list from
GET /repos/{repo}/actions/runs?branch={default}&event=push. Exit codes match
the other gates: 0 pass, 1 policy failure, 2 the gate could not read inputs.

Usage:
    python3 tools/check_main_health.py [--input FILE] [--pr N]
    python3 tools/check_main_health.py --self-test
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import tempfile
from typing import Any

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from review_gate_common import (  # noqa: E402
    TRIAGE_LABEL,
    GateInputError,
    Snapshot,
    add_gate_arguments,
    GitHubClient,
    load_snapshot,
    print_failures,
    read_event,
    resolve_pr_number,
    short_sha,
)

RUNS_PATH = "/repos/{repo}/actions/runs"
TERMINAL_OK = ("success", "neutral", "skipped")
TERMINAL_BAD = ("failure", "cancelled", "timed_out", "action_required",
                "startup_failure")
PENDING = ("queued", "in_progress", "pending", "requested", "waiting")
# Titles identifying an emergency repair of main; these bypass the block so
# the fastest path back to green is never gated (see module docstring).
EMERGENCY_TITLE_RE = re.compile(
    r"^(?:revert\b|revert:|emergency:|fix:\s*main)", re.IGNORECASE
)


def is_emergency_repair(snapshot: Snapshot) -> bool:
    """True when the pull request is itself a repair of a broken main."""
    for line in snapshot.body.splitlines():
        if line.strip():
            return bool(EMERGENCY_TITLE_RE.match(line.strip()))
    return False


def has_triage_label(snapshot: Snapshot) -> bool:
    wanted = {"main health", "main-health", TRIAGE_LABEL}
    labels = getattr(snapshot, "labels", None) or []
    for label in labels:
        if isinstance(label, dict) and str(label.get("name") or "").lower() in wanted:
            return True
        if isinstance(label, str) and label.lower() in wanted:
            return True
    return False


def latest_push_run(runs: list[Any]) -> dict[str, Any] | None:
    for run in runs:
        if not isinstance(run, dict):
            continue
        if str(run.get("event") or "").lower() == "push":
            return run
    return None


def classify_run(run: dict[str, Any]) -> tuple[str, str]:
    """Return (state, detail) with state ok | bad | pending | unknown."""
    status = str(run.get("status") or "").lower()
    conclusion = str(run.get("conclusion") or "").lower()
    name = run.get("name") or "run"
    head = short_sha(str(run.get("head_sha") or ""))
    if status == "completed":
        if conclusion in TERMINAL_OK:
            return "ok", f"latest main run '{name}' succeeded on {head}"
        if conclusion in TERMINAL_BAD:
            return "bad", (f"latest main run '{name}' {conclusion} on {head}")
        return "unknown", (
            f"latest main run '{name}' completed with conclusion "
            f"'{conclusion or 'missing'}' on {head}"
        )
    if status in PENDING:
        return "pending", f"latest main run '{name}' is {status} on {head}"
    return "unknown", f"latest main run '{name}' has status '{status}' on {head}"


def fetch_branch_runs(client: GitHubClient, branch: str) -> list[dict[str, Any]]:
    path = RUNS_PATH.format(repo=client.repo)
    payload = client.get(path, {"branch": branch, "event": "push", "per_page": 10})
    if not isinstance(payload, dict) or not isinstance(payload.get("workflow_runs"), list):
        raise GateInputError("GitHub Actions runs response did not include workflow_runs")
    return [item for item in payload["workflow_runs"] if isinstance(item, dict)]


def default_branch(client: GitHubClient) -> str:
    payload = client.get(f"/repos/{client.repo}")
    if isinstance(payload, dict) and payload.get("default_branch"):
        return str(payload["default_branch"])
    return "main"


def evaluate(runs: list[Any], snapshot: Snapshot) -> tuple[list[str], list[str]]:
    """Return (failures, notes) for the merge-gate decision."""
    failures: list[str] = []
    notes: list[str] = []
    run = latest_push_run(runs)
    if run is None:
        notes.append("no push workflow run recorded on the default branch yet")
        return failures, notes
    state, detail = classify_run(run)
    if state == "ok":
        notes.append(detail)
        return failures, notes
    if state == "pending":
        if is_emergency_repair(snapshot):
            notes.append(f"{detail}; emergency repair may merge while it completes")
        else:
            failures.append(
                detail + "; wait for it to finish, or apply the "
                f"'{TRIAGE_LABEL}' label after triaging that the in-flight run "
                "does not affect this change"
            )
        return failures, notes
    if has_triage_label(snapshot):
        notes.append(f"{detail}; triaged with the '{TRIAGE_LABEL}' label")
        return failures, notes
    if is_emergency_repair(snapshot):
        notes.append(
            f"{detail}; emergency revert/fix allowed so main returns to green "
            "without waiting for triage"
        )
        return failures, notes
    failures.append(
        detail + "; triage main first (fix or revert the breakage), then apply "
        f"the '{TRIAGE_LABEL}' label to this pull request or wait for a green "
        "main run to record"
    )
    return failures, notes


def load_inputs(args: Any) -> tuple[list[Any], Snapshot]:
    """Return (branch runs, snapshot) from a fixture file or the live API."""
    input_path = getattr(args, "input", None)
    if input_path:
        try:
            with open(input_path, encoding="utf-8") as handle:
                data = json.load(handle)
        except (OSError, json.JSONDecodeError) as error:
            raise GateInputError(f"cannot read snapshot {input_path}: {error}") from error
        if not isinstance(data, dict):
            raise GateInputError("snapshot JSON must be an object")
        runs = data.get("branch_runs")
        if runs is None:
            raise GateInputError("fixture snapshot is missing the branch_runs list")
        if not isinstance(runs, list):
            raise GateInputError("fixture branch_runs must be a list")
        snapshot = load_snapshot(args)
        raw_labels = (data.get("pull_request") or {}).get("labels")
        if isinstance(raw_labels, list):
            snapshot.labels = raw_labels  # type: ignore[attr-defined]
        return runs, snapshot

    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    if not token:
        raise GateInputError("GITHUB_TOKEN or GH_TOKEN is required without --input")
    repo = getattr(args, "repo", None) or os.environ.get("GITHUB_REPOSITORY", "")
    if repo.count("/") != 1 or not all(repo.split("/")):
        raise GateInputError("GITHUB_REPOSITORY or --repo must name owner/repository")
    event = read_event(getattr(args, "event_path", None))
    client = GitHubClient(repo, token)
    number = resolve_pr_number(args, event, client)
    pr = client.get(f"/repos/{repo}/pulls/{number}")
    if not isinstance(pr, dict):
        raise GateInputError("GitHub pull request response was not an object")
    snapshot = load_snapshot(args)
    raw_labels = pr.get("labels")
    snapshot.labels = raw_labels if isinstance(raw_labels, list) else []  # type: ignore[attr-defined]
    runs = fetch_branch_runs(client, default_branch(client))
    return runs, snapshot


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Block non-revert merges onto a red or in-flight main"
    )
    add_gate_arguments(parser)
    parser.add_argument("--self-test", action="store_true",
                        help="run the built-in fixture cases")
    args = parser.parse_args(argv)
    if args.self_test:
        return self_test()
    try:
        runs, snapshot = load_inputs(args)
    except GateInputError as error:
        print(f"main health: {error}", file=sys.stderr)
        return 2
    failures, notes = evaluate(runs, snapshot)
    for note in notes:
        print(f"main health: {note}")
    if failures:
        print_failures("main health", failures)
        return 1
    print(
        f"main health: OK (pull request #{snapshot.number}, head "
        f"{short_sha(snapshot.head_sha)})"
    )
    return 0


def _runs_fixture() -> dict[str, list[dict[str, Any]]]:
    return {
        "green": [{"name": "linux-build", "event": "push", "status": "completed",
                   "conclusion": "success", "head_sha": "a" * 40}],
        "red": [{"name": "linux-build", "event": "push", "status": "completed",
                 "conclusion": "failure", "head_sha": "b" * 40}],
        "running": [{"name": "linux-build", "event": "push", "status": "in_progress",
                     "conclusion": None, "head_sha": "c" * 40}],
        "unknown": [{"name": "linux-build", "event": "push", "status": "completed",
                     "conclusion": "stuck", "head_sha": "d" * 40}],
        "empty": [],
        "pull_noise_first": [
            {"name": "review-gates", "event": "pull_request", "status": "completed",
             "conclusion": "failure", "head_sha": "9" * 40},
            {"name": "linux-build", "event": "push", "status": "completed",
             "conclusion": "success", "head_sha": "a" * 40},
        ],
    }


def _snapshot(body: str, labels: list[Any] | None = None) -> Snapshot:
    snapshot = Snapshot(number=1, head_sha="e" * 40, body=body, changed_files=[],
                        reviews=[], issues=[], base_sha="f" * 40)
    snapshot.labels = labels or []  # type: ignore[attr-defined]
    return snapshot


def self_test() -> int:
    runs = _runs_fixture()
    specs: list[tuple[str, bool, str, str, list[Any]]] = [
        ("green main passes", True, "green", "feat: add widgets", []),
        ("red main blocks a feature merge", False, "red", "feat: add widgets", []),
        ("red main allows an emergency revert", True, "red",
         'Revert "broken merge"', []),
        ("red main allows revert conventional subject", True, "red",
         "revert: drop the breaking change", []),
        ("red main allows an emergency fix subject", True, "red",
         "emergency: stop the crash loop", []),
        ("red main allows a main build fix", True, "red", "fix: main gate", []),
        ("red main passes after triage label", True, "red", "feat: unrelated",
         [TRIAGE_LABEL]),
        ("main health label spelling also triages", True, "red", "feat: unrelated",
         [{"name": "main health"}]),
        ("running main blocks a feature merge", False, "running", "feat: x", []),
        ("running main allows an emergency revert", True, "running",
         'Revert "broken merge"', []),
        ("unknown main state fails closed", False, "unknown", "feat: x", []),
        ("unknown main state passes after triage", True, "unknown", "feat: x",
         [TRIAGE_LABEL]),
        ("no main run yet passes with a note", True, "empty", "feat: x", []),
        ("pull-request runs never shadow the push run", True, "pull_noise_first",
         "feat: x", []),
    ]
    failures: list[str] = []
    for name, expect_pass, key, body, labels in specs:
        problems, _notes = evaluate(runs[key], _snapshot(body, labels))
        passed = not problems
        if passed != expect_pass:
            failures.append(f"{name}: expected {'pass' if expect_pass else 'block'}")
    if failures:
        print_failures("main health self-test", failures)
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "snapshot.json")
        payload = {
            "pull_request": {
                "number": 7,
                "body": "feat: add widgets",
                "head": {"sha": "e" * 40},
                "base": {"sha": "f" * 40},
                "files": [],
                "labels": [],
            },
            "reviews": [],
            "issues": [],
            "branch_runs": runs["green"],
        }
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(payload, handle)
        if main(["--input", path]) != 0:
            failures.append("fixture CLI green run must exit 0")
        payload["branch_runs"] = runs["red"]
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(payload, handle)
        if main(["--input", path]) != 1:
            failures.append("fixture CLI red run must exit 1")
        if not os.path.exists(path):
            failures.append("fixture file vanished")
    if failures:
        print_failures("main health self-test", failures)
        return 1
    print(
        f"main health guard self-test: {len(specs)} triage/revert cases and the "
        "fixture CLI runs OK"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
