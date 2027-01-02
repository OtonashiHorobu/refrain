#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Shared pull-request snapshot loading and review parsing for merge gates.

The acceptance-mapping and review-evidence gates validate the same
pull-request snapshot: the pull-request body and head commit, its changed
files, the linked issue bodies and the formal pull-request reviews. In CI the
snapshot is loaded through the GitHub REST API using GITHUB_TOKEN or
GH_TOKEN. Local runs and self-tests supply the same structure as a JSON file
through --input so they never touch the network.

Pull-request number resolution order is --pr, REFRAIN_PR_NUMBER, the event
payload (pull_request.number, then merge_group.head_ref), and finally the
GitHub API for a merge_group whose head_ref has no pull-request suffix. The
merge queue names its synthetic branch
refs/heads/gh-readonly-queue/<base>/pr-<number>-<sha>; when that shape is
absent, the commit behind merge_group.head_sha is looked up and matched by
base branch. The gate always compares reviewer evidence with the real
pull-request head returned by the API, never the synthetic merge-group commit.
"""

from __future__ import annotations

import json
import os
import re
import sys
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass, field
from typing import Any

DEFAULT_REVIEWER = "refrain-reviewer[bot]"
REVIEWER_ENV = "REFRAIN_REVIEWER_LOGIN"
REQUIRED_SECTIONS = (
    "Linked issue",
    "Acceptance mapping",
    "Tests and gates",
    "Docs/contracts",
    "Review evidence",
)
REVIEW_FIELDS = (
    "Reviewed-head",
    "Acceptance",
    "Findings",
    "Evidence",
    "Origin",
    "Decision",
)

COMMENT_RE = re.compile(r"<!--.*?-->", re.DOTALL)
HEADING_RE = re.compile(r"^##\s+(.+?)\s*$")
FIELD_RE = re.compile(
    r"^\s*(?:#{1,6}\s*)?(?:\*\*)?"
    r"(Reviewed-head|Acceptance|Findings|Evidence|Origin|Decision)"
    r"(?:\*\*)?\s*:\s*(.*)$",
    re.IGNORECASE,
)
ISSUE_REF_RE = re.compile(
    r"(?:https?://github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/issues/|#)(\d+)\b"
)
MERGE_GROUP_PR_RE = re.compile(r"(?:^|/)pr-(\d+)(?:-|$)")
PULL_REF_RE = re.compile(r"/pull/(\d+)(?:/|$)")
SHA_RE = re.compile(r"^[0-9a-fA-F]{40}$")
PLACEHOLDER_RE = re.compile(r"^(?:\.\.\.|tbd|todo|n/?a|-+)$", re.IGNORECASE)
ANGLE_PLACEHOLDER_RE = re.compile(r"^<[^>]*>$")
API_TIMEOUT_SECONDS = 30
API_MAX_BYTES = 16 * 1024 * 1024
API_MAX_PAGES = 30


class GateInputError(RuntimeError):
    """The gate could not read or resolve the pull-request data."""


@dataclass
class Snapshot:
    number: int
    head_sha: str
    body: str
    changed_files: list[str]
    reviews: list[dict[str, Any]]
    issues: list[dict[str, Any]] = field(default_factory=list)
    base_sha: str = ""


@dataclass
class ReviewerStatus:
    login: str
    head_sha: str
    errors: list[str] = field(default_factory=list)
    approval: dict[str, Any] | None = None
    approvals: list[dict[str, Any]] = field(default_factory=list)
    changes_requested: list[dict[str, Any]] = field(default_factory=list)


def is_placeholder(text: str) -> bool:
    stripped = text.strip().strip("`").strip()
    return bool(
        PLACEHOLDER_RE.fullmatch(stripped)
        or ANGLE_PLACEHOLDER_RE.fullmatch(stripped)
    )


def short_sha(sha: str) -> str:
    return sha[:12] if sha else "missing"


def strip_html_comments(text: str) -> str:
    return COMMENT_RE.sub("", text)


def markdown_sections(text: str) -> list[tuple[str, str]]:
    sections: list[tuple[str, list[str]]] = []
    current_name: str | None = None
    current_lines: list[str] = []
    for line in strip_html_comments(text).splitlines():
        match = HEADING_RE.match(line)
        if match:
            if current_name is not None:
                sections.append((current_name, current_lines))
            current_name = match.group(1).strip()
            current_lines = []
        elif current_name is not None:
            current_lines.append(line)
    if current_name is not None:
        sections.append((current_name, current_lines))
    return [(name, "\n".join(lines).strip()) for name, lines in sections]


def required_section_contents(
    body: str, names: tuple[str, ...] = REQUIRED_SECTIONS
) -> tuple[dict[str, str], list[str]]:
    canonical = {name.lower(): name for name in names}
    found: dict[str, str] = {}
    order: list[str] = []
    errors: list[str] = []
    for heading, content in markdown_sections(body):
        key = canonical.get(heading.strip().lower())
        if key is None:
            continue
        if key in found:
            errors.append(f"section '## {key}' appears more than once")
            continue
        found[key] = content
        order.append(key)
    for name in names:
        if name not in found:
            errors.append(f"missing required section '## {name}'")
        elif not found[name].strip():
            errors.append(f"section '## {name}' is empty")
    expected_order = [name for name in names if name in found]
    if order != expected_order:
        errors.append(
            "required sections are out of order; expected: "
            + ", ".join(f"## {name}" for name in names)
        )
    return found, errors


def extract_issue_refs(text: str) -> list[int]:
    seen: set[int] = set()
    numbers: list[int] = []
    for match in ISSUE_REF_RE.finditer(text):
        number = int(match.group(1))
        if number not in seen:
            seen.add(number)
            numbers.append(number)
    return numbers


def linked_issue_numbers(body: str) -> list[int]:
    for heading, content in markdown_sections(body):
        if heading.strip().lower() == "linked issue":
            return extract_issue_refs(content)
    return []


def parse_review_fields(body: str) -> tuple[dict[str, str], list[str]]:
    found: list[tuple[str, str]] = []
    current_name: str | None = None
    current_lines: list[str] = []

    def flush() -> None:
        nonlocal current_name, current_lines
        if current_name is not None:
            found.append((current_name, "\n".join(current_lines).strip()))
        current_name = None
        current_lines = []

    for line in strip_html_comments(body).splitlines():
        match = FIELD_RE.match(line)
        if match:
            flush()
            raw_name = match.group(1)
            current_name = next(
                name for name in REVIEW_FIELDS if name.lower() == raw_name.lower()
            )
            current_lines = [match.group(2)]
        elif current_name is not None:
            current_lines.append(line)
    flush()

    fields: dict[str, str] = {}
    errors: list[str] = []
    for name, content in found:
        if name in fields:
            errors.append(f"review field '{name}' appears more than once")
        else:
            fields[name] = content
    return fields, errors


def reviewer_login(args: Any = None) -> str:
    explicit = getattr(args, "reviewer", None) if args is not None else None
    login = (explicit or os.environ.get(REVIEWER_ENV) or DEFAULT_REVIEWER).strip()
    if not login:
        raise GateInputError("reviewer login must not be empty")
    return login


def _review_sort_key(item: tuple[int, dict[str, Any]]) -> tuple[str, int, int]:
    index, review = item
    ident = review.get("id")
    numeric_id = ident if isinstance(ident, int) else 0
    return (str(review.get("submitted_at") or ""), numeric_id, index)


def reviewer_status(
    reviews: list[Any], login: str, head_sha: str
) -> ReviewerStatus:
    wanted = login.strip().lower()
    selected: list[tuple[int, dict[str, Any]]] = []
    for index, review in enumerate(reviews):
        if not isinstance(review, dict):
            continue
        user = review.get("user")
        author = str(user.get("login") or "") if isinstance(user, dict) else ""
        if author.strip().lower() != wanted:
            continue
        state = str(review.get("state") or "").upper()
        if state in ("PENDING", "DISMISSED"):
            continue
        selected.append((index, review))
    selected.sort(key=_review_sort_key)

    approval: dict[str, Any] | None = None
    approvals: list[dict[str, Any]] = []
    changes_requested: list[dict[str, Any]] = []
    unresolved: dict[str, Any] | None = None
    comment_only: list[dict[str, Any]] = []
    for _, review in selected:
        state = str(review.get("state") or "").upper()
        commit = str(review.get("commit_id") or "")
        if state == "CHANGES_REQUESTED":
            unresolved = review
            changes_requested.append(review)
        elif state == "APPROVED":
            approvals.append(review)
            if commit.strip().lower() == head_sha.strip().lower():
                approval = review
                unresolved = None
        elif state == "COMMENTED":
            comment_only.append(review)

    errors: list[str] = []
    if unresolved is not None:
        errors.append(
            f"unresolved CHANGES_REQUESTED review from {login} on "
            f"{short_sha(str(unresolved.get('commit_id') or ''))}"
        )
    if approval is None:
        if approvals:
            latest = approvals[-1]
            errors.append(
                f"no APPROVED review from {login} on the current head "
                f"{short_sha(head_sha)}; latest approval is on "
                f"{short_sha(str(latest.get('commit_id') or ''))}"
            )
        elif comment_only:
            errors.append(
                f"no formal APPROVED review from {login}; a comment-only "
                "verdict does not satisfy the gate"
            )
        else:
            errors.append(f"no formal APPROVED review from {login} exists")
    return ReviewerStatus(
        login=login,
        head_sha=head_sha,
        errors=errors,
        approval=approval,
        approvals=approvals,
        changes_requested=changes_requested,
    )


def normalize_snapshot(data: Any) -> Snapshot:
    if not isinstance(data, dict):
        raise GateInputError("snapshot must be a JSON object")
    pr = data.get("pull_request")
    if not isinstance(pr, dict):
        raise GateInputError("snapshot is missing the pull_request object")
    number = pr.get("number")
    if not isinstance(number, int) or number <= 0:
        raise GateInputError("snapshot pull_request.number must be a positive integer")
    head = pr.get("head")
    head_sha = str(head.get("sha") or "") if isinstance(head, dict) else ""
    if not head_sha:
        head_sha = str(data.get("head_sha") or pr.get("head_sha") or "")
    head_sha = head_sha.strip().lower()
    if not SHA_RE.fullmatch(head_sha):
        raise GateInputError("snapshot head commit must be a 40-character SHA")
    body = pr.get("body")
    if body is None:
        body = ""
    if not isinstance(body, str):
        raise GateInputError("snapshot pull_request.body must be a string")

    files_raw = pr.get("files")
    if files_raw is None:
        files_raw = data.get("changed_files", [])
    changed_files: list[str] = []
    if isinstance(files_raw, list):
        for item in files_raw:
            if isinstance(item, str) and item:
                changed_files.append(item)
            elif isinstance(item, dict):
                name = item.get("filename") or item.get("path")
                if isinstance(name, str) and name:
                    changed_files.append(name)

    reviews = data.get("reviews", [])
    if not isinstance(reviews, list):
        raise GateInputError("snapshot reviews must be a list")

    issues_raw = data.get("issues", [])
    issues: list[dict[str, Any]] = []
    if isinstance(issues_raw, list):
        issues = [item for item in issues_raw if isinstance(item, dict)]
    elif isinstance(issues_raw, dict):
        for key, item in issues_raw.items():
            if isinstance(item, dict):
                copy = dict(item)
                if "number" not in copy and str(key).isdigit():
                    copy["number"] = int(key)
                issues.append(copy)
    else:
        raise GateInputError("snapshot issues must be a list or object")

    base = pr.get("base")
    base_sha = str(base.get("sha") or "") if isinstance(base, dict) else ""
    return Snapshot(
        number=number,
        head_sha=head_sha,
        body=body,
        changed_files=changed_files,
        reviews=reviews,
        issues=issues,
        base_sha=base_sha,
    )


class GitHubClient:
    """Bounded read-only GitHub REST client using the standard library."""

    def __init__(self, repo: str, token: str, api_url: str | None = None) -> None:
        if repo.count("/") != 1 or not all(repo.split("/")):
            raise GateInputError("repository must be owner/name")
        self.repo = repo
        self.token = token
        self.api_url = (
            api_url
            or os.environ.get("GITHUB_API_URL")
            or "https://api.github.com"
        ).rstrip("/")

    def _get(self, path: str, params: dict[str, Any] | None = None) -> Any:
        url = self.api_url + path
        if params:
            url += "?" + urllib.parse.urlencode(params)
        request = urllib.request.Request(
            url,
            headers={
                "Accept": "application/vnd.github+json",
                "Authorization": f"Bearer {self.token}",
                "User-Agent": "refrain-review-gates",
                "X-GitHub-Api-Version": "2022-11-28",
            },
        )
        try:
            with urllib.request.urlopen(request, timeout=API_TIMEOUT_SECONDS) as response:
                payload = response.read(API_MAX_BYTES + 1)
        except urllib.error.HTTPError as error:
            detail = ""
            try:
                detail = error.read(500).decode("utf-8", "replace").strip()
            except OSError:
                pass
            raise GateInputError(
                f"GitHub API {path} returned HTTP {error.code}: {detail}"
            ) from error
        except (urllib.error.URLError, TimeoutError, OSError) as error:
            raise GateInputError(f"GitHub API {path} failed: {error}") from error
        if len(payload) > API_MAX_BYTES:
            raise GateInputError(f"GitHub API {path} response exceeds size limit")
        try:
            return json.loads(payload.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as error:
            raise GateInputError(f"GitHub API {path} returned invalid JSON: {error}") from error

    def get(self, path: str, params: dict[str, Any] | None = None) -> Any:
        return self._get(path, params)

    def get_paginated(self, path: str, params: dict[str, Any] | None = None) -> list[Any]:
        items: list[Any] = []
        for page in range(1, API_MAX_PAGES + 1):
            query = dict(params or {})
            query["per_page"] = 100
            query["page"] = page
            chunk = self._get(path, query)
            if not isinstance(chunk, list):
                raise GateInputError(f"GitHub API {path} did not return a list")
            items.extend(chunk)
            if len(chunk) < 100:
                return items
        raise GateInputError(f"GitHub API {path} exceeded {API_MAX_PAGES} pages")


def positive_int(value: Any) -> int | None:
    if isinstance(value, int) and value > 0:
        return value
    if isinstance(value, str) and value.strip().isdigit():
        number = int(value.strip())
        return number if number > 0 else None
    return None


def resolve_pr_number(
    args: Any, event: dict[str, Any], client: GitHubClient | None
) -> int:
    explicit = getattr(args, "pr", None) if args is not None else None
    if explicit is not None:
        number = positive_int(explicit)
        if number is None:
            raise GateInputError(f"--pr must be a positive integer, got {explicit!r}")
        return number
    env_pr = os.environ.get("REFRAIN_PR_NUMBER", "").strip()
    if env_pr:
        number = positive_int(env_pr)
        if number is None:
            raise GateInputError("REFRAIN_PR_NUMBER must be a positive integer")
        return number
    pr = event.get("pull_request")
    if isinstance(pr, dict):
        number = positive_int(pr.get("number"))
        if number is not None:
            return number
    if "pull_request" in event:
        number = positive_int(event.get("number"))
        if number is not None:
            return number
    merge_group = event.get("merge_group")
    if isinstance(merge_group, dict):
        head_ref = str(merge_group.get("head_ref") or "")
        match = MERGE_GROUP_PR_RE.search(head_ref) or PULL_REF_RE.search(head_ref)
        if match:
            return int(match.group(1))
        head_sha = str(merge_group.get("head_sha") or "").strip()
        if not head_sha:
            head_commit = merge_group.get("head_commit")
            if isinstance(head_commit, dict):
                head_sha = str(head_commit.get("id") or "").strip()
        if not head_sha:
            raise GateInputError(
                "merge_group event has no head_ref pull-request suffix or head_sha"
            )
        if client is None:
            raise GateInputError(
                "cannot resolve merge_group pull request without GitHub API access"
            )
        candidates_raw = client.get(f"/repos/{client.repo}/commits/{head_sha}/pulls")
        candidates = (
            [item for item in candidates_raw if isinstance(item, dict)]
            if isinstance(candidates_raw, list)
            else []
        )
        usable = [
            item for item in candidates if positive_int(item.get("number")) is not None
        ]
        base_ref = str(merge_group.get("base_ref") or "")
        base_ref = base_ref.replace("refs/heads/", "")
        if base_ref:
            matching = [
                item
                for item in usable
                if isinstance(item.get("base"), dict)
                and str(item["base"].get("ref") or "") == base_ref
            ]
            if len(matching) == 1:
                return positive_int(matching[0].get("number")) or 0
        if len(usable) == 1:
            return positive_int(usable[0].get("number")) or 0
        if usable:
            raise GateInputError(
                "merge_group commit maps to multiple pull requests; set REFRAIN_PR_NUMBER"
            )
        raise GateInputError(
            "GitHub API found no pull request for the merge_group head commit"
        )
    raise GateInputError(
        "pull request number not found in event payload; pass --pr or set REFRAIN_PR_NUMBER"
    )


def read_event(event_path: str | None) -> dict[str, Any]:
    path = event_path or os.environ.get("GITHUB_EVENT_PATH")
    if not path:
        return {}
    try:
        with open(path, encoding="utf-8") as handle:
            data = json.load(handle)
    except (OSError, json.JSONDecodeError) as error:
        raise GateInputError(f"cannot read GitHub event payload {path}: {error}") from error
    if not isinstance(data, dict):
        raise GateInputError("GitHub event payload must be a JSON object")
    return data


def load_snapshot(args: Any, require_issues: bool = False) -> Snapshot:
    input_path = getattr(args, "input", None)
    if input_path:
        try:
            with open(input_path, encoding="utf-8") as handle:
                data = json.load(handle)
        except (OSError, json.JSONDecodeError) as error:
            raise GateInputError(f"cannot read snapshot {input_path}: {error}") from error
        return normalize_snapshot(data)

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
    head = pr.get("head") if isinstance(pr.get("head"), dict) else {}
    base = pr.get("base") if isinstance(pr.get("base"), dict) else {}
    head_sha = str(head.get("sha") or "")
    base_sha = str(base.get("sha") or "")
    body = pr.get("body") or ""
    if not isinstance(body, str):
        raise GateInputError("GitHub pull request body was not a string")

    files = client.get_paginated(f"/repos/{repo}/pulls/{number}/files")
    changed_files = []
    for item in files:
        if isinstance(item, dict):
            name = item.get("filename")
            if isinstance(name, str) and name:
                changed_files.append(name)
    reviews = client.get_paginated(f"/repos/{repo}/pulls/{number}/reviews")

    issues: list[dict[str, Any]] = []
    if require_issues:
        for issue_number in linked_issue_numbers(body):
            issue = client.get(f"/repos/{repo}/issues/{issue_number}")
            if isinstance(issue, dict):
                issues.append(issue)
            else:
                issues.append({"number": issue_number, "body": ""})
    data = {
        "pull_request": {
            "number": number,
            "body": body,
            "head": {"sha": head_sha},
            "base": {"sha": base_sha},
            "files": [{"filename": name} for name in changed_files],
        },
        "reviews": reviews,
        "issues": issues,
    }
    return normalize_snapshot(data)


def add_gate_arguments(parser: Any) -> None:
    parser.add_argument(
        "--input",
        help="read a snapshot JSON file instead of the GitHub API",
    )
    parser.add_argument(
        "--pr",
        type=int,
        help="pull request number (overrides event payload and REFRAIN_PR_NUMBER)",
    )
    parser.add_argument(
        "--repo",
        help="repository owner/name (defaults to GITHUB_REPOSITORY)",
    )
    parser.add_argument(
        "--event-path",
        help="GitHub event payload path (defaults to GITHUB_EVENT_PATH)",
    )
    parser.add_argument(
        "--reviewer",
        help=(
            "formal reviewer login "
            f"(defaults to {REVIEWER_ENV} or {DEFAULT_REVIEWER})"
        ),
    )


def print_failures(label: str, failures: list[str]) -> None:
    print(f"{label}: {len(failures)} failure(s)", file=sys.stderr)
    for failure in failures:
        print(f"  - {failure}", file=sys.stderr)
