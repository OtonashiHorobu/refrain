#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
"""Guard source and test files against unbounded growth (CI).

Every hand-written source and test file is limited to THRESHOLD physical
lines. A file above the limit must be split by responsibility, or it must be
listed in REVIEWED_EXEMPTIONS with a rationale and a maximum size. An
exemption is a ceiling: growth past its maximum fails, and an entry whose
file disappears or falls back to the threshold is stale and fails as well.

Generated trees (``sdk/generated/``) and data tables (``content/vanilla/``)
are not scanned. Lines are counted from bytes, so the result does not depend
on the text encoding: every newline ends a line and an unterminated final
line counts as one.

Usage:
    python3 tools/check_file_size.py [--root DIR] [--verbose]
    python3 tools/check_file_size.py --self-test

Exit code 0 = clean, 1 = a file or exemption violates the policy, 2 = the
check could not run (no source files found).
"""

from __future__ import annotations

import argparse
import os
import pathlib
import sys
import tempfile
from dataclasses import dataclass

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))

from review_gate_common import (  # noqa: E402
    GateInputError,
    ceiling_changes,
    extract_ceilings,
    read_blob,
)

THRESHOLD = 2500

# Only hand-written code roots are scanned. Generated code, data tables and
# build output live outside them and are also rejected if an exemption names
# one of the excluded prefixes.
SCAN_ROOTS = (
    "bench",
    "cmake",
    "demo",
    "include",
    "mods",
    "scripts",
    "src",
    "test",
    "tools",
)
SOURCE_SUFFIXES = frozenset({
    ".c",
    ".cc",
    ".cmake",
    ".cpp",
    ".cxx",
    ".h",
    ".hh",
    ".hpp",
    ".hxx",
    ".inl",
    ".ipp",
    ".java",
    ".py",
    ".sh",
})
SOURCE_NAMES = frozenset({"CMakeLists.txt"})
EXCLUDED_PREFIXES = (
    "content/vanilla/",
    "sdk/generated/",
)


@dataclass(frozen=True)
class ReviewedExemption:
    path: str
    max_lines: int
    rationale: str


# Reviewed ceilings for files that predate the threshold. Each entry names a
# file that is above THRESHOLD today, states the responsibility that keeps its
# parts together, and caps its growth. The file must stay above the threshold
# and at or below max_lines; splitting it below the threshold or deleting it
# makes the entry stale, and any growth past max_lines needs a new review.
REVIEWED_EXEMPTIONS: tuple[ReviewedExemption, ...] = (
    ReviewedExemption(
        "src/mod/host.cpp",
        5557,
        "one mod host state graph: loader ABI bridge, provider chains, "
        "lifecycle transitions and dynamic-library retirement share the "
        "host-owned registry and teardown order",
    ),
    ReviewedExemption(
        "src/mod/rfmod.cpp",
        3955,
        "one RFMOD archive implementation: deterministic tar writer, header "
        "scan, manifest validation, reader and content-store install must "
        "agree on the same format",
    ),
    ReviewedExemption(
        "src/net/server.cpp",
        5655,
        "one connection engine: handshake, login, configuration and play "
        "state transitions share the connection table, rate limits and "
        "outbound queues",
    ),
    ReviewedExemption(
        "src/net/wire.cpp",
        4249,
        "current-protocol packet codecs: each payload family keeps its "
        "encoder and decoder next to the shared reader/writer and "
        "data-component mapping",
    ),
    ReviewedExemption(
        "src/server/contract_world_port.cpp",
        2745,
        "one world_port adapter class over the generated world, sim and "
        "storage ABIs; every operation shares the request, projection and "
        "error-translation scaffolding",
    ),
    ReviewedExemption(
        "src/server/server_runtime.cpp",
        2906,
        "one runtime composition sequence: listener startup, lifecycle "
        "wiring, content reload, callbacks, chunk streaming and watchdog "
        "startup over the shared runtime context, plus the session-layer "
        "entity metadata synchronization composed beside the player "
        "broadcaster",
    ),
    ReviewedExemption(
        "src/sim/world.cpp",
        2926,
        "sim::world owns resident chunks, block and entity mutation, "
        "tickets, light edits and snapshots over one mutable world and "
        "store pair",
    ),
    ReviewedExemption(
        "src/world/anvil.cpp",
        3739,
        "one Anvil import/export path: level conversion, palette rebuild, "
        "region scan, datafix counters and temp-world guards share the "
        "chunk staging pipeline",
    ),
    ReviewedExemption(
        "src/worldgen/chunk_generator.cpp",
        3244,
        "one chunk generator pipeline: shared generator data, config "
        "validation, structure starts, decoration ordering and staged "
        "status generation",
    ),
    ReviewedExemption(
        "src/worldgen/density/density.cpp",
        2539,
        "density function graph: every sampler node class and the shared "
        "buffer and volume-cache evaluation live against one visitor and "
        "cache context",
    ),
    ReviewedExemption(
        "src/worldgen/feature/feature.cpp",
        5626,
        "concrete feature placement algorithms share the feature_context "
        "contract and block placement helpers, with each feature kept as a "
        "small method on the interface",
    ),
    ReviewedExemption(
        "src/worldgen/feature/feature_registry.cpp",
        3343,
        "feature document decoding and resolution: provider decode, nested "
        "references, rule tests and placement wiring resolve against one "
        "block-state registry",
    ),
    ReviewedExemption(
        "src/worldgen/structure/placement_stage.cpp",
        2782,
        "procedural structure piece placement for the built-in families "
        "shares chest placement, piece coordinates and loot seed "
        "consumption",
    ),
    ReviewedExemption(
        "src/worldgen/structure/template.cpp",
        2858,
        "structure template decode and placement: NBT palette, rule "
        "matching, orientation transforms and container loot seeds form "
        "one template format path",
    ),
    ReviewedExemption(
        "test/kernel/test_composition_scope.cpp",
        2537,
        "composition scope suite: activation, submodule ownership, "
        "disposal and job teardown cases share the same synthetic scope "
        "fixtures",
    ),
    ReviewedExemption(
        "test/mod/test_mod_lifecycle.cpp",
        2936,
        "hot mod lifecycle suite: staged install and uninstall, registry "
        "epochs, stale handles, restart-required refusals, retire counting "
        "and quarantine share synthetic loaders",
    ),
    ReviewedExemption(
        "test/server/test_world_port.cpp",
        6382,
        "world port routing suite: direct and contract ports, selection "
        "rules, level projection and tick-equivalence cases share the "
        "instrumented provider fixtures",
    ),
    ReviewedExemption(
        "test/sim/test_light.cpp",
        3300,
        "sky and block light suite: cave darkness, torches, column "
        "borders, incremental edits and reload order share synthetic "
        "flat-world fixtures",
    ),
    ReviewedExemption(
        "test/world/test_anvil.cpp",
        2710,
        "Anvil import/export suite: level conversion, palette rebuild, "
        "compression, migration and fsck cases share synthetic world-store "
        "fixtures",
    ),
    ReviewedExemption(
        "test/worldgen/test_feature_stage.cpp",
        3931,
        "feature stage suite: configured feature types, placement "
        "modifiers and decorators share synthetic chunk and block-state "
        "helpers",
    ),
    ReviewedExemption(
        "test/worldgen/test_template.cpp",
        2552,
        "structure template suite: palette decode, rule matching, mirror "
        "and rotation transforms and placement share the scripted random "
        "fixtures",
    ),
    ReviewedExemption(
        "tools/schema/emit_ridl.cpp",
        3143,
        "RIDL emitter: declaration layout, slices, service tables and "
        "dispatch wrappers are emitted in one pass over the analysed model; "
        "runtime schema range and default annotations stay in this shared "
        "emitter so every generated header follows one output path",
    ),
    ReviewedExemption(
        "tools/schema/sema.cpp",
        3182,
        "schema analyzer: type resolution, declaration validation, "
        "versioning and layout computation feed every emitter from one "
        "semantic model; RSC range and default constraint checks stay here "
        "because they share the resolved type model",
    ),
)


def is_source_file(path: pathlib.Path) -> bool:
    return path.suffix in SOURCE_SUFFIXES or path.name in SOURCE_NAMES


def is_excluded(rel: str) -> bool:
    return any(
        rel == prefix.rstrip("/") or rel.startswith(prefix)
        for prefix in EXCLUDED_PREFIXES
    )


def source_files(root: pathlib.Path) -> list[pathlib.Path]:
    """Hand-written source and test files under the scanned roots, sorted."""
    found: set[pathlib.Path] = set()
    if root.is_dir():
        for child in root.iterdir():
            if child.is_file() and is_source_file(child):
                found.add(child)
    for folder in SCAN_ROOTS:
        base = root / folder
        if not base.is_dir():
            continue
        for path in base.rglob("*"):
            if path.is_file() and is_source_file(path):
                found.add(path)
    selected = []
    for path in found:
        rel = path.relative_to(root).as_posix()
        if is_excluded(rel):
            continue
        selected.append(path)
    return sorted(selected, key=lambda p: p.relative_to(root).as_posix())


def physical_lines(path: pathlib.Path) -> int:
    data = path.read_bytes()
    if not data:
        return 0
    return data.count(b"\n") + (0 if data.endswith(b"\n") else 1)


def audit(
    root: pathlib.Path,
    exemptions: tuple[ReviewedExemption, ...] = REVIEWED_EXEMPTIONS,
) -> tuple[dict[str, int], list[str]]:
    counts = {
        path.relative_to(root).as_posix(): physical_lines(path)
        for path in source_files(root)
    }
    errors: list[str] = []
    entries: dict[str, ReviewedExemption] = {}
    for entry in exemptions:
        rel = entry.path
        if rel in entries:
            errors.append(f"{rel}: duplicate reviewed exemption entry")
            continue
        entries[rel] = entry
        if not entry.rationale.strip():
            errors.append(f"{rel}: reviewed exemption needs a rationale")
        if entry.max_lines <= THRESHOLD:
            errors.append(
                f"{rel}: reviewed maximum size {entry.max_lines} must exceed "
                f"the {THRESHOLD}-line threshold"
            )
        if rel not in counts:
            if is_excluded(rel) or (root / rel).is_file():
                errors.append(
                    f"{rel}: reviewed exemption targets an excluded or "
                    "non-source file; remove it from tools/check_file_size.py"
                )
            else:
                errors.append(
                    f"{rel}: stale reviewed exemption for a missing file; "
                    "remove it from tools/check_file_size.py"
                )

    oversized = 0
    exempted = 0
    for rel in sorted(counts):
        lines = counts[rel]
        if lines > THRESHOLD:
            oversized += 1
            entry = entries.get(rel)
            if entry is None:
                errors.append(
                    f"{rel}: {lines} physical lines exceed the {THRESHOLD}-line "
                    "threshold; split it by responsibility or add a reviewed "
                    "exemption with a rationale and maximum size to "
                    "REVIEWED_EXEMPTIONS in tools/check_file_size.py"
                )
            elif lines > entry.max_lines:
                errors.append(
                    f"{rel}: {lines} physical lines exceed the reviewed "
                    f"maximum size {entry.max_lines}; split it or raise the "
                    "reviewed maximum in tools/check_file_size.py"
                )
            else:
                exempted += 1
        elif rel in entries:
            errors.append(
                f"{rel}: stale reviewed exemption at {lines} physical lines, "
                f"at or below the {THRESHOLD}-line threshold; remove it from "
                "tools/check_file_size.py"
            )
    stats = {"files": len(counts), "oversized": oversized, "exempted": exempted}
    return stats, errors


GUARD_PATH = "tools/check_file_size.py"
EVIDENCE_ENV = "REFRAIN_CEILING_EVIDENCE_APPROVED"


def check_raises(base_ref: str, root: pathlib.Path) -> int:
    """Fail when the tree raises a ceiling against base_ref without evidence."""
    try:
        base_source = read_blob(base_ref, GUARD_PATH, str(root))
    except GateInputError as error:
        print(f"file-size guard: cannot read {GUARD_PATH} at {base_ref}: {error}",
              file=sys.stderr)
        return 2
    head_source = (root / GUARD_PATH).read_text(encoding="utf-8")
    raises, additions = ceiling_changes(extract_ceilings(base_source),
                                        extract_ceilings(head_source))
    if not raises and not additions:
        print(f"file-size guard: no ceiling raise or addition against {base_ref}")
        return 0
    approved = os.environ.get(EVIDENCE_ENV, "").strip().lower() in {"1", "true", "yes"}
    parts = [f"{path}: {old} -> {new}" for path, (old, new) in sorted(raises.items())]
    parts += [f"{path}: new ceiling {new}" for path, new in sorted(additions.items())]
    if approved:
        print(
            "file-size guard: "
            f"{len(raises) + len(additions)} ceiling change(s) against {base_ref} "
            f"accepted with reviewer evidence ({EVIDENCE_ENV}): "
            + "; ".join(parts)
        )
        return 0
    print(
        f"file-size guard: {len(raises)} ceiling raise(s) and "
        f"{len(additions)} addition(s) against {base_ref} without reviewer "
        f"evidence ({EVIDENCE_ENV} unset): " + "; ".join(parts),
        file=sys.stderr,
    )
    print(
        "file-size guard: a raise needs an independent review carrying the "
        "justification block; the review-evidence gate validates it and the "
        "policy run sets REFRAIN_CEILING_EVIDENCE_APPROVED only for "
        "merge-result runs whose pull request carries that block",
        file=sys.stderr,
    )
    return 1


def self_test() -> int:
    def write_fixture(root: pathlib.Path, rel: str, lines: int) -> None:
        path = root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(
            "".join(f"// line {index}\n" for index in range(lines)),
            encoding="utf-8",
        )

    rationale = "paired reader and writer share one buffer state"
    with tempfile.TemporaryDirectory() as temporary:
        root = pathlib.Path(temporary)
        write_fixture(root, "src/at_limit.cpp", THRESHOLD)
        write_fixture(root, "src/oversized.cpp", THRESHOLD + 1)
        write_fixture(root, "sdk/generated/generated.cpp", THRESHOLD * 2)
        write_fixture(root, "content/vanilla/table.cpp", THRESHOLD * 2)
        stats, errors = audit(root, ())
        expected = [
            f"src/oversized.cpp: {THRESHOLD + 1} physical lines exceed the "
            f"{THRESHOLD}-line threshold; split it by responsibility or add a "
            "reviewed exemption with a rationale and maximum size to "
            "REVIEWED_EXEMPTIONS in tools/check_file_size.py"
        ]
        if errors != expected:
            raise AssertionError(f"self-test oversized detection failed: {errors}")
        if stats != {"files": 2, "oversized": 1, "exempted": 0}:
            raise AssertionError(f"self-test file counting failed: {stats}")

        exemption = ReviewedExemption("src/oversized.cpp", THRESHOLD + 1, rationale)
        stats, errors = audit(root, (exemption,))
        if errors or stats != {"files": 2, "oversized": 1, "exempted": 1}:
            raise AssertionError(f"self-test reviewed ceiling failed: {stats}, {errors}")

        write_fixture(root, "src/oversized.cpp", THRESHOLD + 2)
        stats, errors = audit(root, (exemption,))
        if errors != [
            f"src/oversized.cpp: {THRESHOLD + 2} physical lines exceed the "
            f"reviewed maximum size {THRESHOLD + 1}; split it or raise the "
            "reviewed maximum in tools/check_file_size.py"
        ]:
            raise AssertionError(f"self-test over-max growth failed: {errors}")

        write_fixture(root, "src/oversized.cpp", THRESHOLD)
        stats, errors = audit(root, (exemption,))
        if errors != [
            f"src/oversized.cpp: stale reviewed exemption at {THRESHOLD} "
            f"physical lines, at or below the {THRESHOLD}-line threshold; "
            "remove it from tools/check_file_size.py"
        ]:
            raise AssertionError(f"self-test stale threshold entry failed: {errors}")

        (root / "src/oversized.cpp").unlink()
        missing = ReviewedExemption("src/gone.cpp", THRESHOLD + 1, rationale)
        stats, errors = audit(root, (missing,))
        if errors != [
            "src/gone.cpp: stale reviewed exemption for a missing file; "
            "remove it from tools/check_file_size.py"
        ]:
            raise AssertionError(f"self-test missing-file entry failed: {errors}")

        write_fixture(root, "docs/tool.cpp", THRESHOLD + 1)
        outside = ReviewedExemption("docs/tool.cpp", THRESHOLD + 1, rationale)
        stats, errors = audit(root, (outside,))
        if errors != [
            "docs/tool.cpp: reviewed exemption targets an excluded or "
            "non-source file; remove it from tools/check_file_size.py"
        ]:
            raise AssertionError(f"self-test out-of-scope entry failed: {errors}")
        (root / "docs/tool.cpp").unlink()

        write_fixture(root, "src/oversized.cpp", THRESHOLD + 1)
        no_rationale = ReviewedExemption(
            "src/oversized.cpp", THRESHOLD + 1, "   "
        )
        _, errors = audit(root, (no_rationale,))
        if errors != ["src/oversized.cpp: reviewed exemption needs a rationale"]:
            raise AssertionError(f"self-test missing rationale failed: {errors}")

        low_max = ReviewedExemption("src/oversized.cpp", THRESHOLD, rationale)
        _, errors = audit(root, (low_max,))
        if errors != [
            f"src/oversized.cpp: reviewed maximum size {THRESHOLD} must exceed "
            f"the {THRESHOLD}-line threshold",
            f"src/oversized.cpp: {THRESHOLD + 1} physical lines exceed the "
            f"reviewed maximum size {THRESHOLD}; split it or raise the "
            "reviewed maximum in tools/check_file_size.py",
        ]:
            raise AssertionError(f"self-test low maximum failed: {errors}")

        _, errors = audit(root, (exemption, exemption))
        if errors != ["src/oversized.cpp: duplicate reviewed exemption entry"]:
            raise AssertionError(f"self-test duplicate entry failed: {errors}")

        link_root = pathlib.Path(temporary) / "link-tree"
        target = link_root / "src"
        target.mkdir(parents=True)
        (target / "real.cpp").write_text(
            "".join(f"// line {index}\n" for index in range(THRESHOLD + 1)),
            encoding="utf-8",
        )
        (target / "link.cpp").symlink_to(target / "real.cpp")
        (target / "dangling.cpp").symlink_to(target / "missing.cpp")
        _, link_errors = audit(link_root, ())
        if not any("link.cpp" in e for e in link_errors):
            raise AssertionError(
                f"self-test symlink must count through to its target: {link_errors}"
            )
        if any("dangling.cpp" in e for e in link_errors):
            raise AssertionError(
                f"self-test dangling symlink must be skipped: {link_errors}"
            )

        edge = pathlib.Path(temporary) / "edge-tree"
        edge_src = edge / "src"
        edge_src.mkdir(parents=True)
        (edge_src / "no_final_newline.cpp").write_bytes(b"a\nb\nc")
        if physical_lines(edge_src / "no_final_newline.cpp") != 3:
            raise AssertionError("self-test unterminated final line not counted")
        (edge_src / "crlf.cpp").write_bytes(b"a\r\nb\r\n")
        if physical_lines(edge_src / "crlf.cpp") != 2:
            raise AssertionError("self-test CRLF lines miscounted")
        (edge_src / "empty.cpp").write_bytes(b"")
        if physical_lines(edge_src / "empty.cpp") != 0:
            raise AssertionError("self-test empty file miscounted")
        (edge_src / "single.cpp").write_bytes(b"\n")
        if physical_lines(edge_src / "single.cpp") != 1:
            raise AssertionError("self-test single newline miscounted")

        def ceiling_source(entries: str) -> str:
            return "REVIEWED_EXEMPTIONS = (\n" + entries + ")\n"

        def ceiling_entry(path: str, maximum: int, why: str) -> str:
            return (
                "    ReviewedExemption(\n"
                f'        "{path}",\n'
                f"        {maximum},\n"
                f'        "{why}"),\n'
            )

        server = ceiling_entry("src/net/server.cpp", 5655, "legacy")
        base_map = ceiling_source(server)
        branch_a = ceiling_source(ceiling_entry("src/net/server.cpp", 5700, "legacy"))
        branch_b = ceiling_source(
            server + ceiling_entry("src/world/region.cpp", 3100, "new")
        )
        merged = ceiling_source(
            ceiling_entry("src/net/server.cpp", 5700, "legacy")
            + ceiling_entry("src/world/region.cpp", 3100, "new")
        )
        raises, additions = ceiling_changes(
            extract_ceilings(base_map), extract_ceilings(merged)
        )
        if raises != {"src/net/server.cpp": (5655, 5700)}:
            raise AssertionError(f"self-test merge simulation raises: {raises}")
        if additions != {"src/world/region.cpp": 3100}:
            raise AssertionError(f"self-test merge simulation additions: {additions}")
        lowered, extra = ceiling_changes(
            extract_ceilings(branch_a), extract_ceilings(branch_b)
        )
        if lowered or extra != {"src/world/region.cpp": 3100}:
            raise AssertionError("self-test ceiling lowering must not need evidence")


    print(
        "file-size guard self-test: threshold, exemptions, stale entries, "
        "exclusions, symlinks, physical lines and the merge-result "
        "ceiling simulation OK"
    )
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--root",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parent.parent,
    )
    parser.add_argument("--verbose", action="store_true")
    parser.add_argument(
        "--self-test",
        action="store_true",
        help="run synthetic threshold, exemption and exclusion checks",
    )
    parser.add_argument(
        "--check-raises",
        metavar="BASE_REF",
        help=(
            "diff the ceiling map against BASE_REF and fail on raises or "
            "additions without reviewer evidence"
        ),
    )
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    root = args.root.resolve()
    if args.check_raises:
        return check_raises(args.check_raises, root)
    root = args.root.resolve()
    if not root.is_dir():
        print(f"file-size guard: root {root} is not a directory", file=sys.stderr)
        return 2
    stats, errors = audit(root)
    if stats["files"] == 0:
        print(f"file-size guard: no source files found under {root}", file=sys.stderr)
        return 2
    if errors:
        for error in errors:
            print(f"file-size guard: {error}", file=sys.stderr)
        print(f"file-size guard: {len(errors)} violation(s)", file=sys.stderr)
        return 1
    print(
        f"file-size guard: {stats['files']} source/test files checked, "
        f"{stats['oversized']} above {THRESHOLD} lines, "
        f"{stats['exempted']} reviewed exemption(s)"
    )
    if args.verbose:
        for entry in REVIEWED_EXEMPTIONS:
            print(f"  {entry.path}: max {entry.max_lines}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
