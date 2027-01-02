#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Validate the version policy for contracts and mod manifests.

Every RIDL module and mod manifest carries a SemVer 2.0.0 version. A breaking
change bumps the major, an additive method or appended struct field bumps the
minor, and a fix bumps the patch. A service contract version is the version in
the service declaration, and its identity is its provides entry. A service
major starts at one: the emitted ABI major is the contract major, and a zero
major would disable the provider ABI header check.

With --check-docs the gate also checks that every service contract has exactly
one row in the version record of docs/schema.md with the same version and
composition. With --base-ref the gate compares RIDL and docs/schema.md blobs
from the base commit against the head tree, rejects changed contracts that
keep or lower their version, and requires an explicit Contract-Change commit
trailer for every changed, added or removed contract in base..HEAD.
"""

from __future__ import annotations

import argparse
import dataclasses
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SEMVER = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-[0-9A-Za-z.-]+)?(?:\+[0-9A-Za-z.-]+)?$"
)
SEMVER_PARTS = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-([0-9A-Za-z.-]+))?(?:\+([0-9A-Za-z.-]+))?$"
)
MODULE_VERSION = re.compile(r"^\s*version\s+(\S+)\s*;", re.MULTILINE)
MOD_VERSION = re.compile(r'^version\s*=\s*"([^"]+)"', re.MULTILINE)
RIDL_TOKEN = re.compile(
    r"""
    (?P<line_comment>//[^\n]*)
  | (?P<block_comment>/\*.*?\*/)
  | (?P<space>\s+)
  | (?P<string>"(?:\\.|[^"\\])*")
  | (?P<ident>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<number>[0-9][0-9A-Za-z_.+-]*)
  | (?P<punct>[{}()\[\];:,=<>])
  | (?P<other>.)
    """,
    re.VERBOSE | re.DOTALL,
)
COMPOSITIONS = ("exclusive", "instanced", "chain", "sealed")
VALID_CLASSIFICATIONS = ("fix", "additive", "breaking", "added", "removed")


@dataclasses.dataclass(frozen=True)
class Contract:
    contract_id: str
    service_name: str
    version: str
    composition: str
    path: str
    line: int
    source_text: str


@dataclasses.dataclass(frozen=True)
class DocsRow:
    contract_id: str
    version: str
    composition: str
    line: int


@dataclasses.dataclass(frozen=True)
class Token:
    kind: str
    text: str
    line: int
    start: int
    end: int


def parse_semver(version: str):
    match = SEMVER_PARTS.fullmatch(version)
    if match is None:
        return None
    return (
        int(match.group(1)),
        int(match.group(2)),
        int(match.group(3)),
        match.group(4),
        match.group(5),
    )


def check_published_version(
    version: str, label: str, failures: list[str]
) -> None:
    parts = parse_semver(version)
    if parts is None:
        failures.append(
            f"{label} version {version!r} is not SemVer 2.0.0"
        )
        return
    if parts[3] is not None:
        failures.append(
            f"{label} version {version} must be a release version without a "
            "prerelease suffix"
        )
    if parts[0] == 0:
        failures.append(
            f"{label} version {version} is below 1.0.0; a service contract "
            "starts at major one"
        )


def check_version(
    text: str,
    pattern: re.Pattern[str],
    path: pathlib.Path,
    root: pathlib.Path,
    label: str,
    failures: list[str],
    require_major_one: bool,
) -> None:
    match = pattern.search(text)
    if match is None:
        failures.append(f"{path.relative_to(root)}: missing {label}")
        return
    version = match.group(1)
    if not SEMVER.match(version):
        failures.append(
            f"{path.relative_to(root)}: {label} {version} is not SemVer 2.0.0"
        )
        return
    if require_major_one and version.split(".", 1)[0] == "0":
        failures.append(
            f"{path.relative_to(root)}: {label} {version} has major 0; a "
            "service contract starts at major one"
        )


def tokenize_ridl(text: str) -> list[Token]:
    tokens: list[Token] = []
    line = 1
    for match in RIDL_TOKEN.finditer(text):
        kind = match.lastgroup or ""
        value = match.group()
        if kind == "space":
            line += value.count("\n")
            continue
        if kind == "line_comment":
            continue
        if kind == "block_comment":
            line += value.count("\n")
            continue
        tokens.append(
            Token(kind, value, line, match.start(), match.end())
        )
        line += value.count("\n")
    return tokens


def parse_ridl_services(
    text: str, path: str, source_text: str | None = None
) -> tuple[list[Contract], list[str]]:
    contracts: list[Contract] = []
    failures: list[str] = []
    tokens = tokenize_ridl(text)
    count = len(tokens)
    depth = 0
    index = 0
    while index < count:
        token = tokens[index]
        if token.kind == "punct":
            if token.text == "{":
                depth += 1
            elif token.text == "}":
                depth = max(0, depth - 1)
            index += 1
            continue
        if not (token.kind == "ident" and token.text == "service" and depth == 0):
            index += 1
            continue
        line = token.line
        if index + 1 >= count or tokens[index + 1].kind != "ident":
            failures.append(
                f"{path}:{line}: malformed service declaration (missing service name)"
            )
            index += 1
            continue
        service_name = tokens[index + 1].text
        cursor = index + 2
        if cursor >= count or tokens[cursor].text != ":":
            failures.append(
                f"{path}:{line}: malformed service {service_name} declaration "
                "(missing colon)"
            )
            index += 1
            continue
        cursor += 1
        version_tokens: list[Token] = []
        while cursor < count and tokens[cursor].text not in ("{", ";", "}"):
            version_tokens.append(tokens[cursor])
            cursor += 1
        if cursor >= count or tokens[cursor].text != "{":
            failures.append(
                f"{path}:{line}: malformed service {service_name} declaration "
                "(missing opening brace)"
            )
            index += 1
            continue
        if len(version_tokens) == 1:
            version = version_tokens[0].text
        else:
            if version_tokens:
                version = text[version_tokens[0].start:version_tokens[-1].end]
            else:
                version = ""
            failures.append(
                f"{path}:{line}: malformed service {service_name} version "
                f"{version!r}; expected one full SemVer triple"
            )
        body_start = cursor + 1
        nesting = 1
        body_end = body_start
        while body_end < count and nesting:
            body_token = tokens[body_end]
            if body_token.kind == "punct" and body_token.text == "{":
                nesting += 1
            elif body_token.kind == "punct" and body_token.text == "}":
                nesting -= 1
                if nesting == 0:
                    break
            body_end += 1
        if body_end >= count:
            failures.append(
                f"{path}:{line}: malformed service {service_name} declaration "
                "(unclosed body)"
            )
            break
        body = tokens[body_start:body_end]
        provides: list[str] = []
        composition = "exclusive"
        provides_malformed = False
        local_depth = 0
        body_index = 0
        while body_index < len(body):
            body_token = body[body_index]
            if body_token.kind == "punct" and body_token.text == "{":
                local_depth += 1
                body_index += 1
                continue
            if body_token.kind == "punct" and body_token.text == "}":
                local_depth = max(0, local_depth - 1)
                body_index += 1
                continue
            if not (
                local_depth == 0
                and body_token.kind == "ident"
                and body_token.text in ("provides", "composition")
            ):
                body_index += 1
                continue
            previous = body[body_index - 1].text if body_index else ""
            if previous == "fn":
                body_index += 1
                continue
            if body_token.text == "provides":
                if not (
                    body_index + 2 < len(body)
                    and body[body_index + 1].text == "="
                    and body[body_index + 2].text == "["
                ):
                    failures.append(
                        f"{path}:{body_token.line}: malformed provides metadata "
                        f"for service {service_name}"
                    )
                    provides_malformed = True
                    body_index += 1
                    continue
                scan = body_index + 3
                values: list[str] = []
                closed = False
                valid = True
                while scan < len(body):
                    item = body[scan]
                    if item.text == "]":
                        closed = True
                        break
                    if item.kind == "string":
                        values.append(item.text[1:-1])
                    elif item.text != ",":
                        valid = False
                        break
                    scan += 1
                if not valid or not closed:
                    failures.append(
                        f"{path}:{body_token.line}: malformed provides metadata "
                        f"for service {service_name}"
                    )
                    provides_malformed = True
                    body_index = max(body_index + 1, scan + 1)
                    continue
                if scan + 1 >= len(body) or body[scan + 1].text != ";":
                    failures.append(
                        f"{path}:{body_token.line}: malformed provides metadata "
                        f"for service {service_name}"
                    )
                    provides_malformed = True
                    body_index = scan + 1
                    continue
                provides.extend(values)
                body_index = scan + 2
                continue
            if (
                body_index + 3 < len(body)
                and body[body_index + 1].text == "="
                and body[body_index + 2].kind == "ident"
                and body[body_index + 3].text == ";"
            ):
                composition = body[body_index + 2].text
                if composition not in COMPOSITIONS:
                    failures.append(
                        f"{path}:{body_token.line}: unknown composition "
                        f"{composition!r} for service {service_name}"
                    )
                body_index += 4
                continue
            failures.append(
                f"{path}:{body_token.line}: malformed composition metadata "
                f"for service {service_name}"
            )
            body_index += 1
        if not provides and not provides_malformed:
            failures.append(
                f"{path}:{line}: service {service_name} version {version} has no "
                "provides entry"
            )
        contract_label = provides[0] if provides else service_name
        check_published_version(
            version, f"{path}:{line}: service contract {contract_label}", failures
        )
        stored_text = text if source_text is None else source_text
        for contract_id in provides:
            if not contract_id:
                failures.append(
                    f"{path}:{line}: service {service_name} has an empty provides entry"
                )
                continue
            contracts.append(
                Contract(
                    contract_id=contract_id,
                    service_name=service_name,
                    version=version,
                    composition=composition,
                    path=path,
                    line=line,
                    source_text=stored_text,
                )
            )
        index = body_end + 1
    return contracts, failures


def split_table_row(line: str) -> list[str] | None:
    stripped = line.strip()
    if len(stripped) < 2 or not (stripped.startswith("|") and stripped.endswith("|")):
        return None
    return [cell.strip() for cell in stripped[1:-1].split("|")]


def parse_docs(text: str) -> tuple[list[DocsRow], list[str]]:
    lines = text.splitlines()
    section = None
    for index, line in enumerate(lines):
        if line.strip() == "### Version record":
            section = index
            break
    if section is None:
        return [], ["docs/schema.md: missing Version record section"]
    cursor = section + 1
    while cursor < len(lines) and not lines[cursor].strip().startswith("|"):
        stripped = lines[cursor].strip()
        if stripped.startswith("## ") or stripped.startswith("### "):
            return [], [
                "docs/schema.md: missing contract version table in Version record"
            ]
        cursor += 1
    if cursor >= len(lines):
        return [], [
            "docs/schema.md: missing contract version table in Version record"
        ]
    header = split_table_row(lines[cursor])
    if header != ["Contract", "Version", "Composition"]:
        return [], [
            f"docs/schema.md line {cursor + 1}: expected table header "
            "'| Contract | Version | Composition |'"
        ]
    cursor += 1
    if cursor >= len(lines):
        return [], ["docs/schema.md: missing version table separator row"]
    separator = split_table_row(lines[cursor])
    if (
        separator is None
        or len(separator) != 3
        or not all(re.fullmatch(r":?-{3,}:?", cell) for cell in separator)
    ):
        return [], [
            f"docs/schema.md line {cursor + 1}: malformed version table separator"
        ]
    cursor += 1
    rows: list[DocsRow] = []
    failures: list[str] = []
    while cursor < len(lines) and lines[cursor].strip().startswith("|"):
        line_number = cursor + 1
        cells = split_table_row(lines[cursor])
        if cells is None or len(cells) != 3:
            failures.append(
                f"docs/schema.md line {line_number}: malformed version row"
            )
            cursor += 1
            continue
        contract_cell, version_cell, composition_cell = cells
        backtick = chr(96)
        if (
            len(contract_cell) >= 3
            and contract_cell.startswith(backtick)
            and contract_cell.endswith(backtick)
        ):
            contract_id = contract_cell[1:-1]
        else:
            failures.append(
                f"docs/schema.md line {line_number}: malformed contract cell "
                f"{contract_cell!r}"
            )
            contract_id = contract_cell.strip(backtick)
        if not contract_id:
            failures.append(
                f"docs/schema.md line {line_number}: version row has an empty contract name"
            )
        check_published_version(
            version_cell,
            f"docs/schema.md line {line_number}: contract {contract_id}",
            failures,
        )
        if composition_cell not in COMPOSITIONS:
            failures.append(
                f"docs/schema.md line {line_number}: contract {contract_id} has "
                f"unknown composition {composition_cell!r}"
            )
        rows.append(
            DocsRow(contract_id, version_cell, composition_cell, line_number)
        )
        cursor += 1
    return rows, failures


def group_contracts(contracts: list[Contract]) -> dict[str, list[Contract]]:
    grouped: dict[str, list[Contract]] = {}
    for contract in contracts:
        grouped.setdefault(contract.contract_id, []).append(contract)
    return grouped


def group_docs(rows: list[DocsRow]) -> dict[str, list[DocsRow]]:
    grouped: dict[str, list[DocsRow]] = {}
    for row in rows:
        grouped.setdefault(row.contract_id, []).append(row)
    return grouped


def duplicate_contract_failures(
    grouped: dict[str, list[Contract]], prefix: str = ""
) -> list[str]:
    failures: list[str] = []
    for contract_id in sorted(grouped):
        contracts = grouped[contract_id]
        if len(contracts) <= 1:
            continue
        details = "; ".join(
            f"{item.path}:{item.line} declares version {item.version}"
            for item in contracts
        )
        failures.append(
            f"{prefix}{contract_id}: duplicate RIDL service contract declarations "
            f"({details})"
        )
    return failures


def describe_docs_rows(head_rows: list[DocsRow], base_rows: list[DocsRow]) -> str:
    if head_rows:
        return "; ".join(
            f"docs/schema.md line {row.line} declares version {row.version}"
            for row in head_rows
        )
    if base_rows:
        base_text = "; ".join(
            f"line {row.line} declared version {row.version}" for row in base_rows
        )
        return f"docs/schema.md has no version row (base {base_text})"
    return "docs/schema.md has no version row"


def check_docs_consistency(
    contracts: dict[str, list[Contract]],
    docs_rows: dict[str, list[DocsRow]],
    *,
    base_contracts: dict[str, list[Contract]] | None = None,
    base_docs_rows: dict[str, list[DocsRow]] | None = None,
    base_label: str | None = None,
) -> list[str]:
    failures: list[str] = []
    base_contracts = base_contracts or {}
    base_docs_rows = base_docs_rows or {}
    for contract_id in sorted(set(contracts) | set(docs_rows)):
        contract_list = contracts.get(contract_id, [])
        row_list = docs_rows.get(contract_id, [])
        if len(contract_list) > 1:
            docs_text = describe_docs_rows(
                row_list, base_docs_rows.get(contract_id, [])
            )
            failures.append(
                f"{contract_id}: duplicate RIDL service contract declarations ("
                + "; ".join(
                    f"{item.path}:{item.line} declares version {item.version}"
                    for item in contract_list
                )
                + f"); {docs_text}"
            )
            continue
        if len(row_list) > 1:
            details = "; ".join(
                f"line {row.line} declares version {row.version}" for row in row_list
            )
            if contract_list:
                contract = contract_list[0]
                contract_text = (
                    f"{contract.path}:{contract.line} declares service version "
                    f"{contract.version}"
                )
            else:
                contract_text = (
                    "no RIDL service contract declares this contract name in "
                    "sdk/idl/**/*.ridl"
                )
            failures.append(
                f"{contract_id}: docs/schema.md has duplicate version rows "
                f"({details}); {contract_text}"
            )
            continue
        if contract_list and not row_list:
            contract = contract_list[0]
            extra = ""
            if contract_id in base_docs_rows:
                base_text = "; ".join(
                    f"line {row.line} declared version {row.version}"
                    for row in base_docs_rows[contract_id]
                )
                extra += f" (base docs/schema.md {base_text})"
            if base_contracts and contract_id not in base_contracts:
                extra += " (new contract)"
            failures.append(
                f"{contract_id}: {contract.path}:{contract.line} declares service "
                f"version {contract.version}, but docs/schema.md has no version row "
                f"for this contract{extra}"
            )
            continue
        if row_list and not contract_list:
            row = row_list[0]
            base_text = ""
            if base_contracts.get(contract_id):
                removed = base_contracts[contract_id][0]
                base_text = (
                    f"; the contract was removed from {removed.path}:{removed.line}, "
                    f"which declared service version {removed.version}"
                )
                if base_label:
                    base_text += f" at {base_label}"
            failures.append(
                f"{contract_id}: docs/schema.md line {row.line} declares version "
                f"{row.version}, but no RIDL service contract provides this contract "
                f"name in sdk/idl/**/*.ridl{base_text}"
            )
            continue
        if contract_list and row_list:
            contract = contract_list[0]
            row = row_list[0]
            if contract.version != row.version:
                failures.append(
                    f"{contract_id}: {contract.path}:{contract.line} declares service "
                    f"version {contract.version}, but docs/schema.md line {row.line} "
                    f"declares version {row.version}"
                )
            if contract.composition != row.composition:
                failures.append(
                    f"{contract_id}: {contract.path}:{contract.line} declares "
                    f"composition {contract.composition} at version {contract.version}, "
                    f"but docs/schema.md line {row.line} declares composition "
                    f"{row.composition} at version {row.version}"
                )
    return failures


def run_git(root: pathlib.Path, args: list[str]) -> str:
    result = subprocess.run(
        ["git", "-C", str(root), *args],
        capture_output=True,
        text=True,
    )
    if result.returncode != 0:
        message = result.stderr.strip() or f"git {' '.join(args)} failed"
        raise RuntimeError(message)
    return result.stdout


def resolve_base(root: pathlib.Path, ref: str) -> str | None:
    if not ref or ref.startswith("-"):
        return None
    try:
        output = run_git(
            root, ["rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}"]
        )
    except RuntimeError:
        return None
    lines = output.strip().splitlines()
    return lines[0] if lines else None


def load_head_snapshot(
    root: pathlib.Path,
) -> tuple[list[Contract], list[DocsRow], list[str]]:
    failures: list[str] = []
    contracts: list[Contract] = []
    for path in sorted((root / "sdk/idl").rglob("*.ridl")):
        try:
            relative = path.relative_to(root).as_posix()
            text = path.read_text(encoding="utf-8")
        except (OSError, ValueError) as error:
            failures.append(f"{path}: cannot read RIDL contract: {error}")
            continue
        parsed, errors = parse_ridl_services(text, relative, source_text=text)
        contracts.extend(parsed)
        failures.extend(errors)
    docs_rows: list[DocsRow] = []
    docs_path = root / "docs/schema.md"
    if not docs_path.is_file():
        failures.append("docs/schema.md: missing Version record section")
    else:
        try:
            docs_text = docs_path.read_text(encoding="utf-8")
        except (OSError, ValueError) as error:
            failures.append(f"docs/schema.md: cannot read version table: {error}")
        else:
            docs_rows, errors = parse_docs(docs_text)
            failures.extend(errors)
    return contracts, docs_rows, failures


def load_base_snapshot(
    root: pathlib.Path, ref: str
) -> tuple[str | None, list[Contract], list[DocsRow], list[str]]:
    failures: list[str] = []
    base_sha = resolve_base(root, ref)
    if base_sha is None:
        return (
            None,
            [],
            [],
            [f"base ref {ref!r}: cannot resolve to a commit in this repository"],
        )
    short = base_sha[:12]
    contracts: list[Contract] = []
    try:
        listed = run_git(
            root, ["ls-tree", "-r", "--name-only", base_sha, "--", "sdk/idl"]
        )
    except RuntimeError as error:
        failures.append(
            f"base ref {ref!r}: cannot list sdk/idl at {short}: {error}"
        )
        listed = ""
    for relative in sorted(
        line for line in listed.splitlines() if line.endswith(".ridl")
    ):
        try:
            text = run_git(root, ["show", f"{base_sha}:{relative}"])
        except RuntimeError as error:
            failures.append(
                f"base ref {ref!r}: cannot read {relative} at {short}: {error}"
            )
            continue
        parsed, errors = parse_ridl_services(text, relative, source_text=text)
        contracts.extend(parsed)
        failures.extend(
            f"base ref {ref!r}: {item}" for item in errors
        )
    docs_rows: list[DocsRow] = []
    try:
        docs_text = run_git(root, ["show", f"{base_sha}:docs/schema.md"])
    except RuntimeError as error:
        failures.append(
            f"base ref {ref!r}: cannot read docs/schema.md at {short}: {error}"
        )
    else:
        docs_rows, errors = parse_docs(docs_text)
        failures.extend(
            f"base ref {ref!r}: {item}" for item in errors
        )
    return base_sha, contracts, docs_rows, failures


def load_trailers(
    root: pathlib.Path, base_sha: str
) -> tuple[dict[str, dict[str, list[str]]], list[str]]:
    failures: list[str] = []
    values: dict[str, dict[str, list[str]]] = {}
    try:
        output = run_git(
            root,
            [
                "log",
                "--format=%H%x00%(trailers:key=Contract-Change,separator=%x1f)%x1e",
                f"{base_sha}..HEAD",
            ],
        )
    except RuntimeError as error:
        return {}, [f"cannot read commit trailers in {base_sha[:12]}..HEAD: {error}"]
    for raw_record in output.split("\x1e"):
        record = raw_record.strip("\n")
        if not record:
            continue
        fields = record.split("\x00", 1)
        commit = fields[0].strip()
        trailer_text = fields[1] if len(fields) > 1 else ""
        if not trailer_text:
            continue
        for entry in trailer_text.split("\x1f"):
            entry = entry.strip()
            if not entry:
                continue
            if not entry.lower().startswith("contract-change:"):
                failures.append(
                    f"commit {commit[:12]}: malformed trailer {entry!r}"
                )
                continue
            value = entry.split(":", 1)[1].strip()
            parts = value.split()
            if len(parts) != 2 or parts[1] not in VALID_CLASSIFICATIONS:
                failures.append(
                    f"commit {commit[:12]}: invalid Contract-Change trailer "
                    f"{entry!r}; expected "
                    "'<contract-id> <fix|additive|breaking|added|removed>'"
                )
                continue
            contract_id, classification = parts
            values.setdefault(contract_id, {}).setdefault(
                classification, []
            ).append(commit[:12])
    return values, failures


def check_lifecycle(
    root: pathlib.Path,
    base_sha: str,
    base_contracts: list[Contract],
    base_docs_rows: list[DocsRow],
    head_contracts: list[Contract],
    head_docs_rows: list[DocsRow],
) -> list[str]:
    failures: list[str] = []
    base_groups = group_contracts(base_contracts)
    head_groups = group_contracts(head_contracts)
    base_docs = group_docs(base_docs_rows)
    head_docs = group_docs(head_docs_rows)
    trailers, trailer_failures = load_trailers(root, base_sha)
    failures.extend(trailer_failures)
    short = base_sha[:12]
    for contract_id in sorted(set(base_groups) | set(head_groups)):
        base_list = base_groups.get(contract_id, [])
        head_list = head_groups.get(contract_id, [])
        if len(base_list) > 1 or len(head_list) > 1:
            continue
        entries = trailers.get(contract_id, {})
        classifications = sorted(entries)
        docs_text = describe_docs_rows(
            head_docs.get(contract_id, []), base_docs.get(contract_id, [])
        )
        if len(classifications) > 1:
            location = ""
            if head_list:
                item = head_list[0]
                location = f"{item.path}:{item.line} version {item.version}; "
            elif base_list:
                item = base_list[0]
                location = f"{item.path}:{item.line} version {item.version}; "
            failures.append(
                f"{contract_id}: conflicting Contract-Change classifications in "
                f"{short}..HEAD: {', '.join(classifications)}; {location}{docs_text}"
            )
            continue
        classification = classifications[0] if classifications else None
        if base_list and not head_list:
            base = base_list[0]
            if classification is None:
                failures.append(
                    f"{contract_id}: {base.path}:{base.line} declared service version "
                    f"{base.version} at {short} and the contract was removed "
                    "without a Contract-Change trailer (expected "
                    f"'Contract-Change: {contract_id} removed'); {docs_text}"
                )
            elif classification != "removed":
                failures.append(
                    f"{contract_id}: contract removed since {short} "
                    f"({base.path}:{base.line} version {base.version}) is classified "
                    f"{classification!r}, expected 'removed'; {docs_text}"
                )
            continue
        if head_list and not base_list:
            head = head_list[0]
            if classification is None:
                failures.append(
                    f"{contract_id}: {head.path}:{head.line} adds service contract "
                    f"version {head.version} since {short} without a Contract-Change "
                    "trailer (expected "
                    f"'Contract-Change: {contract_id} added'); {docs_text}"
                )
            elif classification != "added":
                failures.append(
                    f"{contract_id}: new contract {head.path}:{head.line} version "
                    f"{head.version} is classified {classification!r}, expected "
                    f"'added'; {docs_text}"
                )
            continue
        base = base_list[0]
        head = head_list[0]
        if base.source_text == head.source_text:
            if classification is not None:
                failures.append(
                    f"{contract_id}: Contract-Change classification "
                    f"{classification!r} supplied but the contract did not change "
                    f"between {short} and head ({head.path}:{head.line} version "
                    f"{head.version}; {docs_text})"
                )
            continue
        old_version = base.version
        new_version = head.version
        if old_version == new_version:
            failures.append(
                f"{contract_id}: {head.path}:{head.line} changed since {short} but "
                f"kept service version {old_version} (version unchanged); {docs_text}"
            )
            continue
        old_parts = parse_semver(old_version)
        new_parts = parse_semver(new_version)
        if old_parts is None or new_parts is None:
            continue
        old_core = old_parts[:3]
        new_core = new_parts[:3]
        if new_core <= old_core:
            failures.append(
                f"{contract_id}: {head.path}:{head.line} changed service version "
                f"{old_version} -> {new_version} since {short}, but the version "
                f"does not increase; {docs_text}"
            )
            continue
        if classification is None:
            failures.append(
                f"{contract_id}: {head.path}:{head.line} changed service version "
                f"{old_version} -> {new_version} without a Contract-Change trailer "
                f"in {short}..HEAD (expected "
                f"'Contract-Change: {contract_id} fix|additive|breaking'); {docs_text}"
            )
            continue
        if classification not in ("fix", "additive", "breaking"):
            failures.append(
                f"{contract_id}: {head.path}:{head.line} changed service version "
                f"{old_version} -> {new_version} cannot be classified "
                f"{classification!r}; modified contracts use fix, additive or "
                f"breaking; {docs_text}"
            )
            continue
        major, minor, patch = old_core
        expected = {
            "fix": (major, minor, patch + 1),
            "additive": (major, minor + 1, 0),
            "breaking": (major + 1, 0, 0),
        }[classification]
        if new_core != expected:
            expected_version = f"{expected[0]}.{expected[1]}.{expected[2]}"
            failures.append(
                f"{contract_id}: {head.path}:{head.line} service version "
                f"{old_version} -> {new_version} is inconsistent with "
                f"Contract-Change classification {classification!r} (expected "
                f"{expected_version}); {docs_text}"
            )
    for contract_id in sorted(set(trailers) - set(base_groups) - set(head_groups)):
        classifications = sorted(trailers[contract_id])
        if len(classifications) > 1:
            failures.append(
                f"{contract_id}: conflicting Contract-Change classifications in "
                f"{short}..HEAD: {', '.join(classifications)}; the contract is "
                "present in neither the base commit nor head"
            )
        else:
            failures.append(
                f"{contract_id}: Contract-Change classification "
                f"{classifications[0]!r} names a contract present in neither "
                f"{short} nor head"
            )
    return failures


SELF_CONTRACT = "refrain:sim"
SELF_EXTRA_CONTRACT = "refrain:extra"
SELF_RIDL_PATH = "sdk/idl/refrain/services/sim.ridl"
SELF_EXTRA_RIDL_PATH = "sdk/idl/refrain/services/extra.ridl"


def make_ridl(
    contract_id: str = SELF_CONTRACT,
    version: str = "1.0.0",
    *,
    service: str = "sim",
    composition: str | None = None,
    extra: str = "",
    module_version: str = "1.0.0",
) -> str:
    composition_line = (
        f"    composition = {composition};\n" if composition is not None else ""
    )
    return (
        f"module test::{service};\n"
        f"version {module_version};\n\n"
        f"service {service} : {version} {{\n"
        "    side = server;\n"
        "    thread = main;\n"
        f"{composition_line}"
        f'    provides = [ "{contract_id}" ];\n'
        f"{extra}"
        "}\n"
    )


def make_docs(rows: list[tuple[str, str, str]]) -> str:
    tick = chr(96)
    lines = [
        "# Schema fixture",
        "",
        "### Version record",
        "",
        "| Contract | Version | Composition |",
        "|---|---|---|",
    ]
    for contract_id, version, composition in rows:
        lines.append(f"| {tick}{contract_id}{tick} | {version} | {composition} |")
    lines.extend(["", "Trailing prose.", ""])
    return "\n".join(lines)


def write_fixture(
    root: pathlib.Path,
    ridls: dict[str, str],
    rows: list[tuple[str, str, str]],
) -> None:
    for relative, text in ridls.items():
        path = root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
    docs_path = root / "docs/schema.md"
    docs_path.parent.mkdir(parents=True, exist_ok=True)
    docs_path.write_text(make_docs(rows), encoding="utf-8")


def self_git(root: pathlib.Path, args: list[str]) -> str:
    env = os.environ.copy()
    env["GIT_CONFIG_NOSYSTEM"] = "1"
    env["GIT_CONFIG_GLOBAL"] = os.devnull
    result = subprocess.run(
        ["git", "-C", str(root), *args],
        capture_output=True,
        text=True,
        env=env,
    )
    if result.returncode != 0:
        raise AssertionError(
            f"git {' '.join(args)} failed: {result.stderr.strip()}"
        )
    return result.stdout


def self_init_repo(root: pathlib.Path) -> None:
    self_git(root, ["init", "-q"])
    self_git(root, ["config", "user.name", "Contract Check"])
    self_git(root, ["config", "user.email", "contract-check@example.invalid"])
    self_git(root, ["config", "commit.gpgsign", "false"])


def self_commit(
    root: pathlib.Path, subject: str, trailers: tuple[str, ...] = ()
) -> str:
    message = subject
    if trailers:
        message += "\n\n" + "\n".join(trailers)
    self_git(root, ["add", "-A"])
    self_git(root, ["commit", "-q", "-m", message])
    return self_git(root, ["rev-parse", "HEAD"]).strip()


def self_run(root: pathlib.Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [
            sys.executable,
            str(pathlib.Path(__file__).resolve()),
            "--root",
            str(root),
            *args,
        ],
        capture_output=True,
        text=True,
    )


def expect_success(result: subprocess.CompletedProcess[str], label: str) -> None:
    if result.returncode != 0:
        raise AssertionError(
            f"{label}: expected success, got {result.returncode}: "
            f"{result.stderr.strip()}"
        )


def expect_failure(
    result: subprocess.CompletedProcess[str], label: str, *needles: str
) -> None:
    if result.returncode == 0:
        raise AssertionError(
            f"{label}: expected failure, got success: {result.stdout.strip()}"
        )
    output = result.stderr + result.stdout
    for needle in needles:
        if needle not in output:
            raise AssertionError(
                f"{label}: expected {needle!r} in failure output, got: "
                f"{output.strip()}"
            )


def run_self_tests() -> int:
    passed = 0

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        expect_success(self_run(root, "--check-docs"), "clean head snapshot")
        passed += 1


    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(root, {SELF_RIDL_PATH: make_ridl(version="1.5.0")}, [])
        expect_failure(
            self_run(root, "--check-docs"),
            "missing docs row",
            "refrain:sim",
            SELF_RIDL_PATH,
            "docs/schema.md",
            "has no version row",
            "1.5.0",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl(version="1.0.0")},
            [
                (SELF_CONTRACT, "1.0.0", "exclusive"),
                (SELF_CONTRACT, "1.0.1", "exclusive"),
            ],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "duplicate docs row",
            "duplicate version rows",
            "docs/schema.md",
            "1.0.0",
            "1.0.1",
            SELF_RIDL_PATH,
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(),
                "sdk/idl/refrain/services/sim_dup.ridl": make_ridl(
                    service="sim_dup"
                ),
            },
            [(SELF_CONTRACT, "1.2.0", "exclusive")],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "duplicate RIDL declarations",
            "duplicate RIDL service contract declarations",
            SELF_RIDL_PATH,
            "sdk/idl/refrain/services/sim_dup.ridl",
            "declares version 1.0.0",
            "docs/schema.md",
            "declares version 1.2.0",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl(version="1.5")},
            [(SELF_CONTRACT, "1.5", "exclusive")],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "malformed RIDL version",
            SELF_RIDL_PATH,
            "1.5",
            "is not SemVer 2.0.0",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl(version="1.0.0")},
            [(SELF_CONTRACT, "1.x.0", "exclusive")],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "malformed docs version",
            "docs/schema.md",
            "1.x.0",
            "is not SemVer 2.0.0",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl(version="0.9.0")},
            [(SELF_CONTRACT, "0.9.0", "exclusive")],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "version below 1.0.0",
            SELF_RIDL_PATH,
            "0.9.0",
            "below 1.0.0",
            "docs/schema.md",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "instanced")],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "composition mismatch",
            "composition exclusive",
            "composition instanced",
            SELF_RIDL_PATH,
            "docs/schema.md",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl(version="1.0.0")},
            [(SELF_CONTRACT, "1.1.0", "exclusive")],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "docs-only drift",
            SELF_RIDL_PATH,
            "declares service version 1.0.0",
            "docs/schema.md",
            "declares version 1.1.0",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl(version="1.2.0")},
            [(SELF_CONTRACT, "1.1.0", "exclusive")],
        )
        expect_failure(
            self_run(root, "--check-docs"),
            "contract-only drift",
            SELF_RIDL_PATH,
            "declares service version 1.2.0",
            "docs/schema.md",
            "declares version 1.1.0",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {
                "sdk/idl/refrain/core.ridl": (
                    "module refrain::core;\nversion 1.1.0;\n"
                )
            },
            [],
        )
        expect_success(self_run(root, "--check-docs"), "module-only RIDL")
        passed += 1

    def bump_case(
        label: str,
        old_version: str,
        new_version: str,
        classification: str,
    ) -> int:
        with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
            root = pathlib.Path(tmp)
            write_fixture(
                root,
                {
                    SELF_RIDL_PATH: make_ridl(
                        version=old_version, extra="    fn old() -> u32;\n"
                    )
                },
                [(SELF_CONTRACT, old_version, "exclusive")],
            )
            self_init_repo(root)
            base = self_commit(root, "chore: add base contract")
            write_fixture(
                root,
                {
                    SELF_RIDL_PATH: make_ridl(
                        version=new_version, extra="    fn new() -> u32;\n"
                    )
                },
                [(SELF_CONTRACT, new_version, "exclusive")],
            )
            self_commit(
                root,
                "feat(contract): update service",
                (f"Contract-Change: {SELF_CONTRACT} {classification}",),
            )
            expect_success(
                self_run(root, "--check-docs", "--base-ref", base), label
            )
            return 1

    passed += bump_case("clean fix bump", "1.2.3", "1.2.4", "fix")
    passed += bump_case("clean additive bump", "1.2.3", "1.3.0", "additive")
    passed += bump_case("clean breaking bump", "1.2.3", "2.0.0", "breaking")

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.3", extra="    fn one() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.3", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.3", extra="    fn two() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.3", "exclusive")],
        )
        self_commit(
            root,
            "chore: edit contract body",
            (f"Contract-Change: {SELF_CONTRACT} fix",),
        )
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "changed contract unchanged version",
            "version unchanged",
            SELF_RIDL_PATH,
            "kept service version 1.2.3",
            "docs/schema.md",
            "declares version 1.2.3",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.3", extra="    fn old() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.3", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.2", extra="    fn new() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.2", "exclusive")],
        )
        self_commit(
            root,
            "fix(contract): decrease service version",
            (f"Contract-Change: {SELF_CONTRACT} fix",),
        )
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "decreasing version",
            "changed service version 1.2.3 -> 1.2.2",
            "does not increase",
            SELF_RIDL_PATH,
            "docs/schema.md",
            "declares version 1.2.2",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.3", extra="    fn old() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.3", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.4", extra="    fn new() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.4", "exclusive")],
        )
        self_commit(root, "feat(contract): bump without trailer")
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "missing classification",
            "without a Contract-Change trailer",
            "1.2.3 -> 1.2.4",
            SELF_RIDL_PATH,
            "docs/schema.md",
            "declares version 1.2.4",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.3", extra="    fn old() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.3", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.3.0", extra="    fn new() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.3.0", "exclusive")],
        )
        self_commit(
            root,
            "feat(contract): conflicting classes",
            (
                f"Contract-Change: {SELF_CONTRACT} fix",
                f"Contract-Change: {SELF_CONTRACT} additive",
            ),
        )
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "conflicting classification",
            "conflicting Contract-Change classifications",
            "additive",
            "fix",
            SELF_RIDL_PATH,
            "docs/schema.md",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.2.3", extra="    fn old() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.2.3", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(
                    version="1.3.0", extra="    fn new() -> u32;\n"
                )
            },
            [(SELF_CONTRACT, "1.3.0", "exclusive")],
        )
        self_commit(
            root,
            "feat(contract): inconsistent classification",
            (f"Contract-Change: {SELF_CONTRACT} breaking",),
        )
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "inconsistent classification",
            "inconsistent with Contract-Change classification 'breaking'",
            "expected 2.0.0",
            "1.2.3 -> 1.3.0",
            SELF_RIDL_PATH,
            "docs/schema.md",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(),
                SELF_EXTRA_RIDL_PATH: make_ridl(
                    contract_id=SELF_EXTRA_CONTRACT,
                    version="1.0.0",
                    service="extra",
                ),
            },
            [
                (SELF_CONTRACT, "1.0.0", "exclusive"),
                (SELF_EXTRA_CONTRACT, "1.0.0", "exclusive"),
            ],
        )
        self_commit(
            root,
            "feat(contract): add extra service",
            (f"Contract-Change: {SELF_EXTRA_CONTRACT} added",),
        )
        expect_success(
            self_run(root, "--check-docs", "--base-ref", base),
            "clean new contract",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(),
                SELF_EXTRA_RIDL_PATH: make_ridl(
                    contract_id=SELF_EXTRA_CONTRACT,
                    version="1.0.0",
                    service="extra",
                ),
            },
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        self_commit(
            root,
            "feat(contract): add extra without docs",
            (f"Contract-Change: {SELF_EXTRA_CONTRACT} added",),
        )
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "new contract missing docs row",
            "refrain:extra",
            SELF_EXTRA_RIDL_PATH,
            "docs/schema.md",
            "has no version row",
            "1.0.0",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(),
                SELF_EXTRA_RIDL_PATH: make_ridl(
                    contract_id=SELF_EXTRA_CONTRACT,
                    version="1.0.0",
                    service="extra",
                ),
            },
            [
                (SELF_CONTRACT, "1.0.0", "exclusive"),
                (SELF_EXTRA_CONTRACT, "1.0.0", "exclusive"),
            ],
        )
        self_commit(root, "feat(contract): add extra without trailer")
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "new contract missing trailer",
            "refrain:extra",
            SELF_EXTRA_RIDL_PATH,
            "adds service contract version 1.0.0",
            "without a Contract-Change trailer",
            "Contract-Change: refrain:extra added",
            "docs/schema.md",
        )
        passed += 1

    def setup_two_contracts(root: pathlib.Path) -> str:
        write_fixture(
            root,
            {
                SELF_RIDL_PATH: make_ridl(),
                SELF_EXTRA_RIDL_PATH: make_ridl(
                    contract_id=SELF_EXTRA_CONTRACT,
                    version="1.0.0",
                    service="extra",
                ),
            },
            [
                (SELF_CONTRACT, "1.0.0", "exclusive"),
                (SELF_EXTRA_CONTRACT, "1.0.0", "exclusive"),
            ],
        )
        self_init_repo(root)
        return self_commit(root, "chore: add base contracts")

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        base = setup_two_contracts(root)
        (root / SELF_EXTRA_RIDL_PATH).unlink()
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        self_commit(
            root,
            "feat(contract): remove extra service",
            (f"Contract-Change: {SELF_EXTRA_CONTRACT} removed",),
        )
        expect_success(
            self_run(root, "--check-docs", "--base-ref", base),
            "clean removed contract",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        base = setup_two_contracts(root)
        (root / SELF_EXTRA_RIDL_PATH).unlink()
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [
                (SELF_CONTRACT, "1.0.0", "exclusive"),
                (SELF_EXTRA_CONTRACT, "1.0.0", "exclusive"),
            ],
        )
        self_commit(
            root,
            "feat(contract): remove extra with stale docs row",
            (f"Contract-Change: {SELF_EXTRA_CONTRACT} removed",),
        )
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "removed contract leftover docs row",
            "refrain:extra",
            "docs/schema.md",
            "declares version 1.0.0",
            "no RIDL service contract",
            SELF_EXTRA_RIDL_PATH,
            "removed",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        base = setup_two_contracts(root)
        (root / SELF_EXTRA_RIDL_PATH).unlink()
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        self_commit(root, "feat(contract): remove extra without trailer")
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "removed contract missing trailer",
            "refrain:extra",
            SELF_EXTRA_RIDL_PATH,
            "declared service version 1.0.0",
            "without a Contract-Change trailer",
            "Contract-Change: refrain:extra removed",
            "docs/schema.md",
        )
        passed += 1

    with tempfile.TemporaryDirectory(prefix="refrain-contract-") as tmp:
        root = pathlib.Path(tmp)
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        self_init_repo(root)
        base = self_commit(root, "chore: add base contract")
        write_fixture(
            root,
            {SELF_RIDL_PATH: make_ridl()},
            [(SELF_CONTRACT, "1.0.0", "exclusive")],
        )
        (root / "notes.txt").write_text("unrelated change\n", encoding="utf-8")
        self_commit(
            root,
            "docs: unrelated note with stray classification",
            (f"Contract-Change: {SELF_CONTRACT} fix",),
        )
        expect_failure(
            self_run(root, "--check-docs", "--base-ref", base),
            "stray classification",
            "did not change",
            SELF_RIDL_PATH,
            "docs/schema.md",
            "1.0.0",
        )
        passed += 1

    print(f"contract-versions self-test: OK ({passed} fixtures passed)")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Validate contract and mod manifest version policy."
    )
    parser.add_argument(
        "--check-docs",
        action="store_true",
        help="also check the docs/schema.md service contract version table",
    )
    parser.add_argument(
        "--base-ref",
        metavar="REF",
        help="compare RIDL and docs/schema.md at REF with head and require trailers",
    )
    parser.add_argument(
        "--root",
        type=pathlib.Path,
        default=ROOT,
        help="repository root to check (defaults to this checkout)",
    )
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="run negative and clean fixture self-tests and exit",
    )
    args = parser.parse_args(argv)
    if args.self_test:
        return run_self_tests()
    root = args.root.resolve()
    check_docs = args.check_docs or args.base_ref is not None
    failures: list[str] = []
    contract_files = 0
    for path in sorted((root / "sdk/idl").rglob("*.ridl")):
        try:
            text = path.read_text(encoding="utf-8")
        except (OSError, ValueError) as error:
            failures.append(f"{path.relative_to(root)}: cannot read RIDL module: {error}")
            continue
        check_version(
            text,
            MODULE_VERSION,
            path,
            root,
            "module version",
            failures,
            require_major_one=True,
        )
        contract_files += 1
    mods = 0
    for path in sorted((root / "mods").glob("*/manifest.toml")):
        try:
            text = path.read_text(encoding="utf-8")
        except (OSError, ValueError) as error:
            failures.append(f"{path.relative_to(root)}: cannot read mod manifest: {error}")
            continue
        check_version(
            text,
            MOD_VERSION,
            path,
            root,
            "mod version",
            failures,
            require_major_one=False,
        )
        mods += 1
    service_count = 0
    docs_count = 0
    if check_docs:
        head_contracts, head_docs_rows, head_failures = load_head_snapshot(root)
        failures.extend(head_failures)
        head_groups = group_contracts(head_contracts)
        head_docs = group_docs(head_docs_rows)
        base_contracts: list[Contract] = []
        base_docs_rows: list[DocsRow] = []
        base_group: dict[str, list[Contract]] | None = None
        base_docs: dict[str, list[DocsRow]] = {}
        base_label: str | None = None
        base_sha: str | None = None
        if args.base_ref is not None:
            base_sha, base_contracts, base_docs_rows, base_failures = (
                load_base_snapshot(root, args.base_ref)
            )
            failures.extend(base_failures)
            if base_sha is not None:
                base_group = group_contracts(base_contracts)
                base_docs = group_docs(base_docs_rows)
                base_label = base_sha[:12]
                failures.extend(
                    duplicate_contract_failures(
                        base_group, prefix=f"base ref {args.base_ref!r}: "
                    )
                )
        failures.extend(
            check_docs_consistency(
                head_groups,
                head_docs,
                base_contracts=base_group,
                base_docs_rows=base_docs,
                base_label=base_label,
            )
        )
        if args.base_ref is not None and base_sha is not None:
            failures.extend(
                check_lifecycle(
                    root,
                    base_sha,
                    base_contracts,
                    base_docs_rows,
                    head_contracts,
                    head_docs_rows,
                )
            )
        service_count = len(head_contracts)
        docs_count = len(head_docs_rows)
    if failures:
        for failure in failures:
            print(f"contract-versions: {failure}", file=sys.stderr)
        return 1
    if check_docs:
        print(
            f"contract-versions: OK ({contract_files} RIDL contracts, "
            f"{service_count} service contracts, {docs_count} docs rows, "
            f"{mods} mod manifests, SemVer 2.0.0)"
        )
    else:
        print(
            f"contract-versions: OK ({contract_files} contracts, {mods} mod "
            "manifests, SemVer 2.0.0)"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
