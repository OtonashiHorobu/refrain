#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Protection contract reporter for the default branch (CI and lead tooling).

Issue governance needs the live merge policy to match the documented one:
every check in REQUIRED_CHECKS (tools/review_gate_common.py) is required on
the default branch, required checks are up-to-date (strict policy), merges go
through the merge queue, and only merge commits are allowed. This tool reads
the protection state and reports it against that contract; it never writes
settings.

Modes:
- Live: reads GET /repos/{repo}/rulesets (plus each ruleset), the branch
  protection fallback GET /repos/{repo}/branches/{branch}/protection, and the
  repository merge-queue state through the GraphQL field repository.mergeQueue
  (null while the queue is disabled). Needs GITHUB_TOKEN or GH_TOKEN.
- Offline: --input FILE with {"default_branch": "main", "rulesets": [...],
  "protection": {...}, "merge_queue_enabled": true} validates the same
  contract from fixture data; --self-test runs the built-in cases.

--emit-ruleset-payload prints the exact JSON body for
PATCH /repos/{owner}/{repo}/rulesets/{RULESET_ID} that satisfies the
contract; the repository administrator applies it after the workflow side of
the change is on main, then re-runs this tool live to verify AC3.

Exit codes: 0 contract satisfied, 1 contract violations, 2 inputs unreadable.

Usage:
    python3 tools/check_required_checks.py [--input FILE] [--repo owner/name]
    python3 tools/check_required_checks.py --self-test
    python3 tools/check_required_checks.py --emit-ruleset-payload
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import tempfile
from typing import Any

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from review_gate_common import (  # noqa: E402
    GitHubClient,
    MERGE_METHODS,
    REQUIRED_CHECKS,
    RULESET_ID,
    RULESET_NAME,
    STRICT_REQUIRED_CHECKS,
    GateInputError,
    print_failures,
)

# Actions-produced checks carry the GitHub Actions app integration id.
ACTIONS_INTEGRATION_ID = 15368
# Merge-queue rule parameters documented in docs/testing.md. Bounds follow the
# ruleset API (check_response_timeout_minutes 1..360, entries 0..100).
MERGE_QUEUE_PARAMETERS = {
    "check_response_timeout_minutes": 60,
    "grouping_strategy": "HEADGREEN",
    "max_entries_to_build": 5,
    "max_entries_to_merge": 1,
    "merge_method": "MERGE",
    "min_entries_to_merge": 1,
    "min_entries_to_merge_wait_minutes": 0,
}
# The pull_request rule parameters carried forward unchanged from the live
# ruleset except allowed_merge_methods, which is narrowed to merge commits.
PULL_REQUEST_PARAMETERS = {
    "required_approving_review_count": 0,
    "dismiss_stale_reviews_on_push": False,
    "required_reviewers": [],
    "require_code_owner_review": False,
    "require_last_push_approval": False,
    "required_review_thread_resolution": False,
    "require_extra_approval_for_unattributed_changes": True,
    "allowed_merge_methods": list(MERGE_METHODS),
}


def find_rule(ruleset: dict[str, Any], kind: str) -> dict[str, Any] | None:
    for rule in ruleset.get("rules") or []:
        if isinstance(rule, dict) and rule.get("type") == kind:
            return rule
    return None


def validate_required_status_rule(rule: dict[str, Any] | None,
                                  failures: list[str]) -> None:
    if rule is None:
        failures.append("ruleset carries no required_status_checks rule")
        return
    params = rule.get("parameters") or {}
    strict = bool(params.get("strict_required_status_checks_policy"))
    if strict != STRICT_REQUIRED_CHECKS:
        failures.append(
            "required checks are not up to date: "
            "strict_required_status_checks_policy must be true"
        )
    contexts = [
        str(item.get("context") or "")
        for item in params.get("required_status_checks") or []
        if isinstance(item, dict)
    ]
    missing = [name for name in REQUIRED_CHECKS if name not in contexts]
    for name in missing:
        failures.append(f"required status check '{name}' is not configured")
    extras = [name for name in contexts if name and name not in REQUIRED_CHECKS]
    for name in extras:
        failures.append(
            f"required status check '{name}' is configured but outside the "
            "documented list; update docs/testing.md or remove it"
        )


def validate_merge_queue_rule(rule: dict[str, Any] | None,
                              merge_queue_enabled: bool | None,
                              failures: list[str], notes: list[str]) -> None:
    if rule is None:
        failures.append(
            "ruleset carries no merge_queue rule; merges must be required "
            "through the queue so the merge result is tested before landing"
        )
    else:
        params = rule.get("parameters") or {}
        if str(params.get("merge_method") or "").upper() != "MERGE":
            failures.append("merge_queue rule must use merge_method MERGE")
    if merge_queue_enabled is False:
        failures.append(
            "repository merge queue is disabled (GraphQL repository.mergeQueue "
            "is null); enable it in repository settings before the ruleset "
            "merge_queue rule can act"
        )
    elif merge_queue_enabled is None:
        notes.append("merge-queue enablement not observed; contract assumed")


def validate_pull_request_rule(rule: dict[str, Any] | None,
                               failures: list[str]) -> None:
    if rule is None:
        failures.append("ruleset carries no pull_request rule")
        return
    methods = sorted((rule.get("parameters") or {}).get("allowed_merge_methods") or [])
    if methods != sorted(MERGE_METHODS):
        failures.append(
            f"allowed merge methods are {methods}; the merge queue validates "
            f"the merge commit, so only {list(MERGE_METHODS)} is permitted"
        )


def validate_ruleset(ruleset: dict[str, Any], merge_queue_enabled: bool | None,
                     failures: list[str], notes: list[str]) -> None:
    if str(ruleset.get("enforcement") or "").lower() != "active":
        failures.append(f"ruleset '{ruleset.get('name')}' is not active")
    validate_required_status_rule(find_rule(ruleset, "required_status_checks"), failures)
    validate_merge_queue_rule(find_rule(ruleset, "merge_queue"),
                              merge_queue_enabled, failures, notes)
    validate_pull_request_rule(find_rule(ruleset, "pull_request"), failures)
    for kind in ("deletion", "non_fast_forward", "required_signatures"):
        if find_rule(ruleset, kind) is None:
            failures.append(f"ruleset lost the {kind} protection")


def validate_protection(protection: dict[str, Any], failures: list[str]) -> None:
    """Branch-protection API shape (required_status_checks.strict/contexts)."""
    required = protection.get("required_status_checks") or {}
    if bool(required.get("strict")) != STRICT_REQUIRED_CHECKS:
        failures.append("branch protection required_status_checks.strict must be true")
    contexts = [str(name) for name in required.get("contexts") or []]
    for name in REQUIRED_CHECKS:
        if name not in contexts:
            failures.append(f"branch protection misses '{name}'")


def select_default_ruleset(rulesets: list[Any]) -> dict[str, Any] | None:
    named = [item for item in rulesets
             if isinstance(item, dict) and item.get("id") == RULESET_ID]
    if named:
        return named[0]
    return next((item for item in rulesets if isinstance(item, dict)
                 and item.get("name") == RULESET_NAME), None)


def contract_report(data: dict[str, Any]) -> tuple[list[str], list[str]]:
    failures: list[str] = []
    notes: list[str] = []
    merge_queue_enabled = data.get("merge_queue_enabled")
    if merge_queue_enabled is not None and not isinstance(merge_queue_enabled, bool):
        raise GateInputError("fixture merge_queue_enabled must be a boolean")
    rulesets = data.get("rulesets")
    if isinstance(rulesets, list) and rulesets:
        ruleset = select_default_ruleset(rulesets)
        if ruleset is None:
            ids = [item.get("id") for item in rulesets if isinstance(item, dict)]
            failures.append(
                f"no ruleset names the default branch contract "
                f"(looking for id {RULESET_ID} or '{RULESET_NAME}'); present: {ids}"
            )
        else:
            validate_ruleset(ruleset, merge_queue_enabled, failures, notes)
        return failures, notes
    protection = data.get("protection")
    if isinstance(protection, dict):
        validate_protection(protection, failures)
        if merge_queue_enabled is False:
            failures.append("branch protection is in use but the merge queue is disabled")
        notes.append("validated against branch protection; rulesets absent")
        return failures, notes
    failures.append("input carries neither rulesets nor branch protection")
    return failures, notes


def proposed_payload(contexts: tuple[str, ...] = REQUIRED_CHECKS) -> dict[str, Any]:
    """The PATCH body for the Restrict Main ruleset that satisfies AC3."""
    return {
        "name": RULESET_NAME,
        "target": "branch",
        "enforcement": "active",
        "conditions": {"ref_name": {"include": ["~DEFAULT_BRANCH"], "exclude": []}},
        "rules": [
            {"type": "deletion"},
            {"type": "non_fast_forward"},
            {"type": "required_signatures"},
            {"type": "pull_request", "parameters": dict(PULL_REQUEST_PARAMETERS)},
            {
                "type": "required_status_checks",
                "parameters": {
                    "strict_required_status_checks_policy": STRICT_REQUIRED_CHECKS,
                    "do_not_enforce_on_create": False,
                    "required_status_checks": [
                        {"context": name, "integration_id": ACTIONS_INTEGRATION_ID}
                        for name in contexts
                    ],
                },
            },
            {"type": "merge_queue", "parameters": dict(MERGE_QUEUE_PARAMETERS)},
        ],
    }


def payload_as_ruleset(payload: dict[str, Any]) -> dict[str, Any]:
    """View the proposed payload as a stored ruleset for validation."""
    stored = dict(payload)
    stored["id"] = RULESET_ID
    return stored


def fetch_live(client: GitHubClient) -> dict[str, Any]:
    rulesets = client.get_paginated(f"/repos/{client.repo}/rulesets")
    full: list[dict[str, Any]] = []
    for item in rulesets:
        if not isinstance(item, dict):
            continue
        if item.get("id") == RULESET_ID or item.get("name") == RULESET_NAME:
            detail = client.get(f"/repos/{client.repo}/rulesets/{item.get('id')}")
            if isinstance(detail, dict):
                full.append(detail)
    enabled: bool | None
    try:
        data = client.graphql(
            "query($owner: String!, $name: String!) {"
            " repository(owner: $owner, name: $name) {"
            " mergeQueue { configuration { mergeMethod } } } }",
            {"owner": client.repo.split("/")[0], "name": client.repo.split("/")[1]},
        )
        queue = (((data or {}).get("repository") or {}).get("mergeQueue"))
        enabled = queue is not None
    except GateInputError as error:
        enabled = None
        print(f"required checks: merge-queue query failed: {error}", file=sys.stderr)
    return {"default_branch": "main", "rulesets": full,
            "merge_queue_enabled": enabled}


def live_failure_state(client: GitHubClient, data: dict[str, Any]) -> None:
    """Print the human-readable summary line used by CI and by the lead."""
    queue = data.get("merge_queue_enabled")
    summary = (
        f"{len(data.get('rulesets') or [])} matching ruleset(s), merge queue "
        f"{'enabled' if queue else 'disabled' if queue is False else 'unknown'}"
    )
    print(f"required checks: live state: {summary}")


def run_fixture_mode(args: Any) -> int:
    try:
        with open(args.input, encoding="utf-8") as handle:
            data = json.load(handle)
    except (OSError, json.JSONDecodeError) as error:
        print(f"required checks: cannot read input: {error}", file=sys.stderr)
        return 2
    if not isinstance(data, dict):
        print("required checks: input JSON must be an object", file=sys.stderr)
        return 2
    failures, notes = contract_report(data)
    return report(failures, notes)


def run_live_mode(args: Any) -> int:
    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    if not token:
        print("required checks: GITHUB_TOKEN or GH_TOKEN is required without --input",
              file=sys.stderr)
        return 2
    repo = args.repo or os.environ.get("GITHUB_REPOSITORY", "")
    if repo.count("/") != 1 or not all(repo.split("/")):
        print("required checks: GITHUB_REPOSITORY or --repo must name owner/repository",
              file=sys.stderr)
        return 2
    try:
        client = GitHubClient(repo, token)
        data = fetch_live(client)
    except GateInputError as error:
        print(f"required checks: {error}", file=sys.stderr)
        return 2
    live_failure_state(client, data)
    failures, notes = contract_report(data)
    return report(failures, notes)


def report(failures: list[str], notes: list[str]) -> int:
    for note in notes:
        print(f"required checks: note: {note}")
    if failures:
        print_failures("required checks", failures)
        return 1
    print(
        "required checks: OK (strict up-to-date, merge queue contract, "
        f"{len(REQUIRED_CHECKS)} required checks: {', '.join(REQUIRED_CHECKS)})"
    )
    return 0


def self_test() -> int:
    failures: list[str] = []
    payload = proposed_payload()
    good = {"rulesets": [payload_as_ruleset(payload)], "merge_queue_enabled": True}
    problems, _notes = contract_report(good)
    if problems:
        failures.append(f"proposed payload must satisfy the contract: {problems}")

    def mutate(base: dict[str, Any]) -> dict[str, Any]:
        return json.loads(json.dumps(base))

    cases: list[tuple[str, dict[str, Any]]] = []
    missing = mutate(good)
    rule = missing["rulesets"][0]["rules"]
    for item in rule:
        if item.get("type") == "required_status_checks":
            item["parameters"]["required_status_checks"].pop()
    cases.append(("dropped context fails", missing))
    not_strict = mutate(good)
    for item in not_strict["rulesets"][0]["rules"]:
        if item.get("type") == "required_status_checks":
            item["parameters"]["strict_required_status_checks_policy"] = False
    cases.append(("strict=false fails", not_strict))
    no_queue_rule = mutate(good)
    no_queue_rule["rulesets"][0]["rules"] = [
        item for item in no_queue_rule["rulesets"][0]["rules"]
        if item.get("type") != "merge_queue"
    ]
    cases.append(("missing merge_queue rule fails", no_queue_rule))
    queue_disabled = mutate(good)
    queue_disabled["merge_queue_enabled"] = False
    cases.append(("queue disabled while rule requires it fails", queue_disabled))
    squash = mutate(good)
    for item in squash["rulesets"][0]["rules"]:
        if item.get("type") == "pull_request":
            item["parameters"]["allowed_merge_methods"] = ["merge", "squash", "rebase"]
    cases.append(("extra merge methods fail", squash))
    dormant = mutate(good)
    dormant["rulesets"][0]["enforcement"] = "disable"
    cases.append(("bypass mode fails", dormant))
    protection_ok = {"protection": {"required_status_checks": {
        "strict": True, "contexts": list(REQUIRED_CHECKS)}},
        "merge_queue_enabled": True}
    problems, _notes = contract_report(protection_ok)
    if problems:
        failures.append(f"branch protection pass case failed: {problems}")
    protection_bad = {"protection": {"required_status_checks": {
        "strict": False, "contexts": ["build"]}}, "merge_queue_enabled": False}
    problems, _notes = contract_report(protection_bad)
    if not problems or len(problems) < 3:
        failures.append(f"branch protection negatives too weak: {problems}")
    for name, data in cases:
        problems, _notes = contract_report(data)
        if not problems:
            failures.append(f"negative case passed: {name}")

    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "contract.json")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(good, handle)
        if main(["--input", path]) != 0:
            failures.append("fixture CLI pass case must exit 0")
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(not_strict, handle)
        if main(["--input", path]) != 1:
            failures.append("fixture CLI fail case must exit 1")
    emitted = main(["--emit-ruleset-payload"])
    if emitted != 0:
        failures.append("--emit-ruleset-payload must exit 0")
    if failures:
        print_failures("required checks self-test", failures)
        return 1
    print(
        f"required checks self-test: {len(cases)} negative contract cases, "
        "the proposed payload and the fixture CLI runs OK"
    )
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Report the default-branch protection contract"
    )
    parser.add_argument("--input", help="fixture JSON instead of the live API")
    parser.add_argument("--repo", help="repository owner/name (live mode)")
    parser.add_argument("--self-test", action="store_true",
                        help="run the built-in contract cases")
    parser.add_argument("--emit-ruleset-payload", action="store_true",
                        help="print the proposed PATCH ruleset payload as JSON")
    args = parser.parse_args(argv)
    if args.self_test:
        return self_test()
    if args.emit_ruleset_payload:
        print(json.dumps(proposed_payload(), indent=2, sort_keys=False))
        return 0
    if args.input:
        return run_fixture_mode(args)
    return run_live_mode(args)


if __name__ == "__main__":
    raise SystemExit(main())
