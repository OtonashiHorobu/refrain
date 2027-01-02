#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Shared plumbing for the merge gates: snapshots, review parsing and policy.

The acceptance-mapping and review-evidence gates validate the same
pull-request snapshot: the pull-request body and head commit, its changed
files, the linked issue bodies and the formal pull-request reviews. In CI the
snapshot is loaded through the GitHub REST API using GITHUB_TOKEN or
GH_TOKEN. Local runs and self-tests supply the same structure as a JSON file
through --input so they never touch the network.

The same module carries the merge-policy constants (the required-check list,
the merge-queue ruleset contract, the file-size ceiling justification block
format and the main-health rule) so the ceiling-raise gate, the protection
reporter, the merge gate and the file-size guard read one definition instead
of parallel copies.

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


# --- Merge-policy constants -------------------------------------------------
#
# The required status checks are the job display names that must be green on
# the current head (pull request) or on the merge-group commit. They are
# documented in docs/testing.md; tools/check_required_checks.py reports the
# live protection state against this list and prints the ruleset payload the
# default branch is configured with.
REQUIRED_CHECKS: tuple[str, ...] = (
    "dco",
    "vendor guard",
    "policy guard",
    "main health",
    "format",
    "build",
    "profile minimal",
    "profile dynamic",
    "acceptance mapping",
    "review evidence",
)

# The default-branch ruleset contract: every pull request must carry all
# REQUIRED_CHECKS on an up-to-date head (strict policy) and reach main through
# the merge queue, so the combined merge result is tested before it lands.
# Only merge commits are allowed: the merge queue validates the merge commit
# it records on main, and a squash or rebase would land untested content.
RULESET_NAME = "Restrict Main"
RULESET_ID = 26919334
MERGE_METHODS = ("merge",)
STRICT_REQUIRED_CHECKS = True
MERGE_QUEUE_ENABLED = True
TRIAGE_LABEL = "main-health"

# File-size ceiling governance. The formal review of a pull request that
# raises a ceiling or adds an exemption in tools/check_file_size.py must
# carry a File-size block: Tier, Paths, Why (why the file cannot be split
# now) and Owner (the follow-up owner who splits it or justifies the next
# ceiling). A raise without the block fails the review-evidence gate even
# when the ceiling itself still covers the file.
FILE_SIZE_FIELD = "File-size"
CEILING_GUARD_PATH = "tools/check_file_size.py"
FILE_SIZE_TIER = "independent"


CEILING_ENTRY_RE = re.compile(
    r"ReviewedExemption\(\s*['\"]([^'\"]+)['\"]\s*,\s*(\d+)\s*,",
    re.DOTALL,
)


def extract_ceilings(source: str) -> dict[str, int]:
    """Map every reviewed ceiling path to its maximum from the guard source.

    Parses `ReviewedExemption("path", max_lines, ...)` entries in order; a
    repeated path keeps its last maximum, the same view `audit` builds from
    the tuple. This is the single ceiling-map reader shared by the file-size
    guard, the ceiling-raise check and the review-evidence gate.
    """
    ceilings: dict[str, int] = {}
    for match in CEILING_ENTRY_RE.finditer(source):
        ceilings[match.group(1)] = int(match.group(2))
    return ceilings


FILE_SIZE_KEY_RE = re.compile(
    r"^\s*(?:[-*+]\s+)?(?:#{1,6}\s*)?(?:\*\*)?(Tier|Paths|Why|Owner)(?:\*\*)?\s*[:=]\s*(.*)$",
    re.IGNORECASE,
)
FILE_SIZE_FIELD_KEYS = ("Tier", "Paths", "Why", "Owner")


def parse_file_size_block(content: str) -> tuple[dict[str, str], list[str]]:
    """Parse the File-size justification block from a formal review body.

    The block is the content of the `File-size:` field of the review:
    key lines `Tier:`, `Paths:`, `Why:` (why the file cannot be split now)
    and `Owner:` (the follow-up owner). Returns the field map (Paths keeps
    its comma-separated text) and structural errors; the caller decides
    whether a raise needs the block at all.
    """
    collected: dict[str, list[str]] = {}
    errors: list[str] = []
    current: str | None = None
    for raw in strip_html_comments(content).splitlines():
        match = FILE_SIZE_KEY_RE.match(raw)
        if match:
            key = next(
                name
                for name in FILE_SIZE_FIELD_KEYS
                if name.lower() == match.group(1).lower()
            )
            if key in collected:
                errors.append(f"File-size block key '{key}' appears more than once")
            collected.setdefault(key, []).append(match.group(2))
            current = key
        elif current is not None and raw.strip():
            collected[current].append(raw.strip())
    fields = {
        key: " ".join(part for part in values if part).strip()
        for key, values in collected.items()
    }
    for key in FILE_SIZE_FIELD_KEYS:
        if key not in fields:
            errors.append(f"File-size block is missing '{key}:'")
        elif not fields[key] or is_placeholder(fields[key]):
            errors.append(f"File-size block field '{key}' is empty or a placeholder")
    return fields, errors


def ceiling_changes(
    base: dict[str, int], head: dict[str, int]
) -> tuple[dict[str, tuple[int, int]], dict[str, int]]:
    """Diff two ceiling maps: raises (path -> (old, new)) and additions.

    A raise is an increased maximum for a path present in both maps; an
    addition is a path only in head. A lowering or an unchanged entry needs
    no reviewer evidence. The maps come from extract_ceilings applied to
    the merged text, so two branches editing the same map are governed by
    the union of their changes (the merge-result view).
    """
    raises = {
        path: (base[path], head[path])
        for path in head
        if path in base and base[path] < head[path]
    }
    additions = {path: maximum for path, maximum in head.items() if path not in base}
    return raises, additions


FILE_SIZE_BLOCK_RE = re.compile(
    r"^\s*(?:#{1,6}\s*)?(?:\*\*)?File-size(?:\*\*)?\s*:\s*(.*)$",
    re.IGNORECASE,
)


def locate_file_size_block(body: str) -> str | None:
    """Return the File-size block content from a review body, or None.

    FIELD_RE does not match File-size, so parse_review_fields would fold the
    block into the previous field; this helper extracts it explicitly:
    everything from the File-size marker line until the next review field
    key line (or end of body).
    """
    lines = strip_html_comments(body).splitlines()
    start = None
    first: list[str] = []
    for index, line in enumerate(lines):
        match = FILE_SIZE_BLOCK_RE.match(line)
        if match:
            start = index
            if match.group(1).strip():
                first.append(match.group(1).strip())
            break
    if start is None:
        return None
    collected = list(first)
    for line in lines[start + 1:]:
        if FIELD_RE.match(line):
            break
        collected.append(line)
    return "\n".join(collected)


def read_blob(rev: str, path: str, root: str | None = None) -> str:
    """Read one tracked blob through git; raise GateInputError on any failure."""
    import subprocess  # local import keeps the common module network-free first

    proc = subprocess.run(
        ["git", *( ["-C", root] if root else [] ), "show", f"{rev}:{path}"],
        capture_output=True, text=True, errors="replace", check=False,
    )
    if proc.returncode != 0:
        raise GateInputError(
            f"cannot read {path} at {rev[:12]}: "
            f"{proc.stderr.strip() or 'no such object in this checkout'}"
        )
    return proc.stdout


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

    in_file_size_block = False
    for line in strip_html_comments(body).splitlines():
        match = FIELD_RE.match(line)
        if match:
            flush()
            in_file_size_block = False
            raw_name = match.group(1)
            current_name = next(
                name for name in REVIEW_FIELDS if name.lower() == raw_name.lower()
            )
            current_lines = [match.group(2)]
            continue
        if FILE_SIZE_BLOCK_RE.match(line):
            # The File-size justification block is its own region; its lines
            # must not fold into the preceding review field.
            flush()
            in_file_size_block = True
            continue
        if in_file_size_block:
            continue
        if current_name is not None:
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

    def graphql(self, query: str, variables: dict[str, Any] | None = None) -> Any:
        """One POST to /graphql for read-only queries (merge-queue state)."""
        body = json.dumps({"query": query, "variables": variables or {}}).encode("utf-8")
        request = urllib.request.Request(
            self.api_url + "/graphql",
            data=body,
            method="POST",
            headers={
                "Accept": "application/vnd.github+json",
                "Authorization": f"Bearer {self.token}",
                "Content-Type": "application/json",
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
                f"GitHub GraphQL API returned HTTP {error.code}: {detail}"
            ) from error
        except (urllib.error.URLError, TimeoutError, OSError) as error:
            raise GateInputError(f"GitHub GraphQL API failed: {error}") from error
        if len(payload) > API_MAX_BYTES:
            raise GateInputError("GitHub GraphQL API response exceeds size limit")
        try:
            decoded = json.loads(payload.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as error:
            raise GateInputError(
                f"GitHub GraphQL API returned invalid JSON: {error}"
            ) from error
        if isinstance(decoded, dict) and decoded.get("errors"):
            first = decoded["errors"][0] if isinstance(decoded["errors"], list) else {}
            message = first.get("message") if isinstance(first, dict) else str(first)
            raise GateInputError(f"GitHub GraphQL API error: {message}")
        return decoded.get("data") if isinstance(decoded, dict) else None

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
