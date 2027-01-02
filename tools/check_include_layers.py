#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
#
# Deterministic include-layer and ownership direction guard.
#
#   python3 tools/check_include_layers.py
#   python3 tools/check_include_layers.py --self-test
#
# CMake exports a single build-tree include root because generated headers and
# the installed layout share one namespace. The declared boundary is therefore
# enforced over includes: a target's public include layer is its own module
# header directory plus the transitive closure of its declared CMake
# `refrain-*` link dependencies, and the foundation error taxonomy. Public
# headers see only PUBLIC/INTERFACE dependencies; implementation files also see
# PRIVATE dependencies. Both angle-bracket and relative includes are resolved
# against the including file's directory and the repository search roots before
# their layer is checked. Generated headers have no hand-written owning target,
# so they are traversed as part of every including target's closure: a target
# that includes one must declare every layer that header reaches. Test support
# headers are likewise traversed from each test group that includes them, so
# their includes and link requirements are checked per group.
#
# Two explicit ownership rules narrow a target's include layer below its link
# closure:
#
# - `refrain-platform` declares no kernel dependency and may only include
#   `refrain/platform/*` and foundation headers.
# - `refrain-first-party-mods` and its dynamic mod variants link
#   `refrain-server-runtime` for runtime symbols, but neither their public
#   headers nor their sources may include `refrain/server/*`; mod-facing server
#   declarations are published under `include/refrain/mod/handoff/`.
# - The JSON facade `refrain/data/json.hpp` (and its implementation
#   `src/data/json.cpp`) belongs to the lower `refrain-json` target shared by
#   archive and data. Archive may include the facade without gaining access to
#   other `refrain/data/*` headers.
#
# The app/server ownership is one-way: `refrain-server-runtime` links
# `refrain-app`, never the reverse.

from __future__ import annotations

import argparse
import re
import sys
import tempfile
from collections import deque
from pathlib import Path

# Headers every target may include without declaring a layer dependency.
FOUNDATION = frozenset({"refrain/error.hpp"})

# Generated C/C++ tree: no hand-written owning target, so its headers are
# checked transitively from every target that includes them.
GENERATED_ROOT = "sdk/generated/"

# Include prefix -> owning CMake target. `refrain/mod` covers both the mod
# host and the server's mod-facing handoff headers under
# `include/refrain/mod/handoff/`. Private `src/<layer>/` headers inherit the
# same layer as `include/refrain/<layer>/`.
LAYER_OWNERS = {
    "montage": "refrain-kernel",
    "refrain/core": "refrain-kernel",
    "refrain/kernel": "refrain-kernel",
    "refrain/platform": "refrain-platform",
    "refrain/reflect": "refrain-reflect",
    "refrain/reflect.hpp": "refrain-reflect",
    "refrain/contracts": "refrain-contracts",
    "refrain/contracts.hpp": "refrain-contracts",
    "refrain/metadata.hpp": "refrain-contracts",
    "refrain/reflection.hpp": "refrain-contracts",
    "refrain/schema": "refrain-contracts",
    "schema": "refrain-schema",
    "refrain/archive": "refrain-archive",
    "refrain/data/json.hpp": "refrain-json",
    "refrain/data": "refrain-data",
    "refrain/world": "refrain-world",
    "refrain/worldgen": "refrain-worldgen",
    "refrain/command": "refrain-command",
    "refrain/permissions": "refrain-permissions",
    "refrain/sim": "refrain-sim",
    "refrain/protocol": "refrain-protocol",
    "refrain/net": "refrain-net",
    "refrain/session": "refrain-session",
    "refrain/mod": "refrain-mod-host",
    "refrain/host": "refrain-host",
    "refrain/app": "refrain-app",
    "refrain/server": "refrain-server-runtime",
    "refrain/builtin": "refrain-builtin",
    "refrain/script/host_api.hpp": "refrain-script-wasm",
    "refrain/script/wasm.hpp": "refrain-script-wasm",
    "refrain/script/loaders.hpp": "refrain-script-loaders",
}

SRC_TO_PREFIX = {
    "core": "refrain/core",
    "kernel": "refrain/kernel",
    "montage": "montage",
    "platform": "refrain/platform",
    "reflect": "refrain/reflect",
    "schema": "schema",
    "archive": "refrain/archive",
    "data": "refrain/data",
    "world": "refrain/world",
    "worldgen": "refrain/worldgen",
    "command": "refrain/command",
    "permissions": "refrain/permissions",
    "sim": "refrain/sim",
    "protocol": "refrain/protocol",
    "net": "refrain/net",
    "session": "refrain/session",
    "mod": "refrain/mod",
    "host": "refrain/host",
    "app": "refrain/app",
    "server": "refrain/server",
    "script": "refrain/script",
}

# Link dependency excluded from the first-party mod include layer.
MOD_LINK_EXCLUSION = frozenset({"refrain-server-runtime"})
# Dynamic first-party mod targets link no library: their host exports the
# runtime symbols, and they compile against the first-party mod header layer.
DYNAMIC_MOD_HEADER_LAYER = "refrain-first-party-mods"

# Runtime-only symbol providers that no public header in the group requires.
# Each entry is justified by a concrete link dependency; everything else in a
# test target's project link surface must be derived from its declared headers.
# `refrain-first-party-mods` carries static first-party mod registrations whose
# definitions live in mod implementation files with no public header in the
# test's include closure: the permissions test seam in
# test/permissions/test_chain_lifecycle.cpp, the built-in world/data-fix and
# simulation providers required by server runtime tests, and the mod-host
# registration tests in the mod group.
TEST_RUNTIME_TARGETS: dict[str, frozenset[str]] = {
    "misc": frozenset({"refrain-first-party-mods"}),
    "mod": frozenset({"refrain-first-party-mods"}),
    "server": frozenset({"refrain-first-party-mods"}),
}

SCANNED_SUFFIXES = (".cpp", ".hpp", ".h", ".c")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*(?P<delim>[<"])(?P<header>[A-Za-z0-9_./-]+)(?P<close>[>"])')
LINK_CALL_RE = re.compile(r"target_link_libraries\(")
SCOPE_RE = re.compile(r"\b(PUBLIC|PRIVATE|INTERFACE)\b")
HEADER_SEARCH_DIRS = ("include", "sdk/generated/cpp", "sdk/generated/c",
                      "tools", "src", "test", "bench/include")

TEST_GROUP_DIRS = {
    "server": "server",
    "worldgen": "worldgen-rest",
    "mod": "mod",
    "net": "net",
    "data": "data",
    "sim": "sim-core",
    "core": "sim-core",
    "world": "world",
    "schema": "misc",
    "permissions": "misc",
    "platform": "misc",
    "command": "misc",
    "host": "misc",
    "app": "misc",
    "reflect": "misc",
    "kernel": "misc",
    "session": "misc",
    "script": "misc",
    "fixtures": "misc",
    "support": "misc",
    "protocol": "misc",
    "contracts": "misc",
    "archive": "misc",
}


def link_graph(cmake_text: str) -> tuple[dict[str, set[str]], dict[str, set[str]]]:
    """Return (public_deps, all_deps) for each CMake target."""
    common_match = re.search(
        r"set\(REFRAIN_TEST_COMMON_LIBS\b([^)]*)\)", cmake_text
    )
    common_libs = common_match.group(1).split() if common_match else []
    group_libs = {
        name: set(body.split())
        for name, body in re.findall(
            r"set\(REFRAIN_TEST_GROUP_LIBS_([A-Za-z0-9_-]+)\b([^)]*)\)", cmake_text
        )
    }
    group_libs["all"] = set().union(*(deps for name, deps in group_libs.items()
                                      if name != "all"))
    dynamic_targets = {
        "refrain-test-objects-" + name
        for name in re.findall(r"refrain_add_test_group\(\s*([A-Za-z0-9_-]+)", cmake_text)
    } | {
        "refrain-tests-" + name
        for name in re.findall(r"refrain_add_test_group\(\s*([A-Za-z0-9_-]+)", cmake_text)
    } | {"refrain-tests"}
    group_names = re.findall(r"refrain_add_test_group\(\s*([A-Za-z0-9_-]+)", cmake_text)
    alias_groups: dict[str, str] = {"refrain-tests": "all"}
    for alias, group in re.findall(
        r"refrain_configure_test_target\(\s*([^\s)]+)\s+([^\s)]+)\s*\)", cmake_text
    ):
        if "${group}" in alias:
            for name in group_names:
                alias_groups[alias.replace("${group}", name)] = name
        elif alias == "${object_target}":
            for name in group_names:
                alias_groups["refrain-test-objects-" + name] = name
        else:
            alias_groups[alias] = group
    public: dict[str, set[str]] = {}
    all_deps: dict[str, set[str]] = {}
    for match in LINK_CALL_RE.finditer(cmake_text):
        start = match.end()
        depth = 1
        end = start
        while end < len(cmake_text) and depth:
            if cmake_text[end] == "(":
                depth += 1
            elif cmake_text[end] == ")":
                depth -= 1
            end += 1
        words = cmake_text[start:end - 1].split()
        if not words:
            continue
        raw_targets = [words[0]]
        if words[0] == "${target}":
            raw_targets = sorted(dynamic_targets)
        for target in raw_targets:
            public.setdefault(target, set())
            all_deps.setdefault(target, set())
        scope = "PUBLIC"
        for token in words[1:]:
            if token in ("PUBLIC", "PRIVATE", "INTERFACE"):
                scope = token
                continue
            if token == "${REFRAIN_TEST_COMMON_LIBS}":
                extra = common_libs
            elif token == "${REFRAIN_TEST_GROUP_LIBS_${group}}":
                extra = None  # resolved per target using alias_groups
            elif token.startswith("${REFRAIN_TEST_GROUP_LIBS_"):
                extra = sorted(group_libs.get(token[len("${REFRAIN_TEST_GROUP_LIBS_"):-1], set()))
            else:
                extra = [token]
            for item in extra if extra is not None else []:
                _add_link_dependency(public, all_deps, raw_targets, item, scope,
                                     group_libs, alias_groups)
            if extra is None:
                for target in raw_targets:
                    _add_link_dependency(public, all_deps, [target], token, scope,
                                         group_libs, alias_groups)
    for target in list(all_deps):
        if target.startswith("refrain-mod-") and target != "refrain-mod-host":
            public[target] = set(public.get(DYNAMIC_MOD_HEADER_LAYER, set()))
            all_deps[target] = set(all_deps.get(DYNAMIC_MOD_HEADER_LAYER, set()))
    return public, all_deps


def _add_link_dependency(public: dict[str, set[str]],
                         all_deps: dict[str, set[str]],
                         raw_targets: list[str], token: str, scope: str,
                         group_libs: dict[str, set[str]],
                         alias_groups: dict[str, str]) -> None:
    if token in ("PUBLIC", "PRIVATE", "INTERFACE"):
        return
    for target in raw_targets:
        group = alias_groups.get(target)
        is_group_placeholder = token == "${REFRAIN_TEST_GROUP_LIBS_${group}}"
        if is_group_placeholder and group is None:
            continue
        deps = group_libs.get(group, set()) if is_group_placeholder else {token}
        for dep in deps:
            if not dep.startswith("refrain-"):
                continue
            all_deps.setdefault(target, set()).add(dep)
            if scope in ("PUBLIC", "INTERFACE"):
                public.setdefault(target, set()).add(dep)


def link_block(cmake_text: str, target: str) -> set[str]:
    """Return all project dependencies of one target (used by self-test)."""
    _, all_deps = link_graph(cmake_text)
    return all_deps.get(target, set())


def target_closure(graph: dict[str, set[str]], target: str,
                   exclude: frozenset[str] = frozenset()) -> set[str]:
    seen = {target}
    queue = deque([target])
    while queue:
        current = queue.popleft()
        for dep in graph.get(current, ()):
            if dep in seen or dep in exclude:
                continue
            seen.add(dep)
            queue.append(dep)
    return seen


def is_mod_target(target: str) -> bool:
    return target == "refrain-first-party-mods" or (
        target.startswith("refrain-mod-") and target != "refrain-mod-host"
    )


def declared_prefixes(public_graph: dict[str, set[str]],
                      all_graph: dict[str, set[str]], target: str,
                      public_only: bool) -> frozenset[str]:
    graph = public_graph if public_only else all_graph
    exclude = MOD_LINK_EXCLUSION if is_mod_target(target) else frozenset()
    closure = target_closure(graph, target, exclude)
    return frozenset(prefix for prefix, owner in LAYER_OWNERS.items()
                     if owner in closure)


def test_group_of(rel: str) -> str | None:
    if rel in ("test/main.cpp", "test/support/test_paths.cpp"):
        return "main"
    if not rel.startswith("test/"):
        return None
    parts = rel.split("/")
    if len(parts) < 3:
        return None
    if parts[1] == "server" and parts[2] == "test_chunk_generation_reload.cpp":
        return "server-reload-chunk"
    if parts[1] == "server" and parts[2] == "test_spawn_generation_reload.cpp":
        return "server-reload-spawn"
    if parts[1] == "worldgen":
        name = parts[2]
        if name == "test_tile_decoration.cpp":
            return "worldgen-tile"
        if name in ("test_chunk_generator.cpp", "test_generation_data.cpp",
                    "test_chunk_status_pipeline.cpp", "test_feature_coverage.cpp",
                    "test_biome_ties.cpp", "test_proto_bridge.cpp"):
            return "worldgen-generator"
        if name == "test_parallel_generation.cpp":
            return "worldgen-parallel"
        return "worldgen-rest"
    return TEST_GROUP_DIRS.get(parts[1])


def owner_of(rel: str) -> str | None:
    if rel.startswith(GENERATED_ROOT):
        return None
    if rel in ("cmake/version.cpp.in", "src/main/version.cpp"):
        return "refrain-kernel"
    if rel == "src/main/tools.cpp":
        return "refrain-tools"
    if rel == "src/main/server.cpp":
        return "refrain-server"
    if rel.startswith("mods/") or rel.startswith("demo/"):
        return "refrain-first-party-mods"
    if rel.startswith("test/"):
        group = test_group_of(rel)
        return f"refrain-test-objects-{group}" if group else None
    if rel.startswith("tools/schema/"):
        return "refrain-schema"
    if rel.startswith("bench/src/"):
        return "refrain-bench"
    if rel.startswith("bench/runtime/"):
        return {
            "bench_chunk_generator.cpp": "refrain-bench-runtime",
            "bench_light.cpp": "refrain-bench-light",
            "bench_chunk_packet.cpp": "refrain-bench-chunk-packet",
        }.get(rel.split("/")[-1])
    if rel.startswith("bench/variants/"):
        return "refrain-bench-variants"
    if rel == "include/refrain/error.hpp":
        return "refrain-error-foundation"
    if rel == "src/script/wasm.cpp":
        return "refrain-script-wasm"
    if rel == "src/data/json.cpp":
        return "refrain-json"
    if rel.startswith("src/script/") and rel.endswith("_loader.cpp"):
        return "refrain-script-loaders"
    if rel.startswith("include/refrain/mod/handoff/"):
        return "refrain-server-runtime"
    if rel.startswith("include/refrain/reflect"):
        return "refrain-reflect"
    if rel.startswith("include/montage/") or rel.startswith("src/montage/"):
        return "refrain-kernel"
    if rel.startswith("include/refrain/"):
        canonical = rel[len("include/"):]
        matches = [
            (prefix, owner)
            for prefix, owner in LAYER_OWNERS.items()
            if canonical == prefix or canonical.startswith(prefix + "/")
        ]
        return max(matches, key=lambda item: len(item[0]))[1] if matches else None
    if rel.startswith("src/"):
        prefix = SRC_TO_PREFIX.get(rel.split("/")[1])
        return LAYER_OWNERS.get(prefix) if prefix else None
    return None


def internal_includes(text: str) -> list[str]:
    return [
        m.group("header")
        for line in text.splitlines()
        if (m := INCLUDE_RE.match(line))
    ]


def resolve_header(root: Path, origin: Path, header: str,
                   quoted: bool) -> Path | None:
    if quoted:
        candidate = origin.parent / header
        if candidate.is_file():
            return candidate.resolve()
    for search_dir in HEADER_SEARCH_DIRS:
        candidate = root / search_dir / header
        if candidate.is_file():
            return candidate.resolve()
    return None


def header_layer(root: Path, resolved: Path) -> tuple[str | None, str | None]:
    """Return (canonical include name, owning target) for an internal file."""
    rel = resolved.relative_to(root).as_posix()
    if rel.startswith("include/"):
        canonical = rel[len("include/"):]
    elif rel.startswith("sdk/generated/cpp/"):
        canonical = rel[len("sdk/generated/cpp/"):]
    elif rel.startswith("sdk/generated/c/"):
        canonical = rel[len("sdk/generated/c/"):]
    elif rel.startswith("tools/"):
        canonical = rel[len("tools/"):]
    elif rel.startswith("src/"):
        prefix = SRC_TO_PREFIX.get(rel.split("/")[1])
        return prefix, LAYER_OWNERS.get(prefix) if prefix else None
    else:
        return None, None
    best = None
    for prefix, owner in LAYER_OWNERS.items():
        if canonical == prefix or canonical.startswith(prefix + "/"):
            if best is None or len(prefix) > len(best[0]):
                best = (prefix, owner)
    return (canonical, best[1]) if best else (canonical, None)


def source_files(root: Path) -> list[Path]:
    return sorted(
        p
        for p in root.rglob("*")
        if p.is_file()
        and (p.suffix in SCANNED_SUFFIXES or p.name == "version.cpp.in")
        and not any(
            part in (".git", "build", ".agents", "refrain-internal")
            for part in p.relative_to(root).parts
        )
    )


def required_test_targets(root: Path, group: str,
                          all_graph: dict[str, set[str]]) -> set[str]:
    """Minimal direct target cover for all internal headers reachable by a group."""
    needed_owners: set[str] = set()
    for path in source_files(root):
        rel = path.relative_to(root).as_posix()
        if test_group_of(rel) != group:
            continue
        seen: set[Path] = set()
        queue: deque[Path] = deque([path])
        while queue:
            current = queue.popleft()
            if current in seen:
                continue
            seen.add(current)
            for line in current.read_text(encoding="utf-8").splitlines():
                m = INCLUDE_RE.match(line)
                if not m:
                    continue
                resolved = resolve_header(root, current, m.group("header"),
                                          m.group("delim") == '"')
                if resolved is None or not resolved.is_relative_to(root):
                    continue
                _, owner = header_layer(root, resolved)
                if owner and owner != "refrain-error-foundation":
                    needed_owners.add(owner)
                if (resolved not in seen and resolved.suffix in (".hpp", ".h")
                        and not resolved.relative_to(root).as_posix().startswith("test/")):
                    queue.append(resolved)
    return {
        owner for owner in needed_owners
        if not any(owner != other and owner in target_closure(all_graph, other)
                   for other in needed_owners)
    }


def scan(root: Path) -> list[dict[str, str | int]]:
    violations: list[dict[str, str | int]] = []
    cmake_file = root / "CMakeLists.txt"
    cmake_text = cmake_file.read_text(encoding="utf-8") if cmake_file.is_file() else ""
    public_graph, all_graph = link_graph(cmake_text)
    prefixes_cache: dict[tuple[str, bool], frozenset[str]] = {}

    def prefixes_for(target: str, public_only: bool) -> frozenset[str]:
        key = (target, public_only)
        if key not in prefixes_cache:
            prefixes_cache[key] = declared_prefixes(public_graph, all_graph,
                                                    target, public_only)
        return prefixes_cache[key]

    files = source_files(root)
    for path in files:
        rel = path.relative_to(root).as_posix()
        target = owner_of(rel)
        if target is None:
            if rel.startswith(GENERATED_ROOT):
                continue
            violations.append({
                "kind": "unowned-file",
                "path": rel,
                "line": 0,
                "detail": "hand-written C++ file has no owning CMake target",
            })
            continue
        if target == "refrain-error-foundation":
            continue
        public_only = rel.startswith("include/")
        allowed = prefixes_for(target, public_only)
        text = path.read_text(encoding="utf-8")
        seen: set[Path] = set()
        queue: deque[Path] = deque([path])
        while queue:
            current = queue.popleft()
            if current in seen:
                continue
            seen.add(current)
            cur_rel = current.relative_to(root).as_posix()
            cur_target = owner_of(cur_rel)
            cur_public_only = current == path and public_only
            cur_allowed = (prefixes_for(cur_target, True)
                           if cur_target and cur_public_only else allowed)
            for lineno, line in enumerate(current.read_text(encoding="utf-8").splitlines(), 1):
                m = INCLUDE_RE.match(line)
                if not m:
                    continue
                header, quoted = m.group("header"), m.group("delim") == '"'
                if header in FOUNDATION:
                    continue
                resolved = resolve_header(root, current, header, quoted)
                if resolved is None or not resolved.is_relative_to(root):
                    if header.startswith(("refrain/", "montage/", "schema/")) or (
                        quoted and ".." in header
                    ):
                        violations.append({
                            "kind": "unresolved-include",
                            "path": cur_rel,
                            "line": lineno,
                            "detail": f"cannot resolve internal include {header}",
                        })
                    continue
                res_rel = resolved.relative_to(root).as_posix()
                canonical, header_owner = header_layer(root, resolved)
                if canonical in FOUNDATION:
                    continue
                if res_rel.startswith("test/"):
                    # Test-local headers are shared by multiple groups; their
                    # includes are checked against the root group's layer.
                    permitted = True
                else:
                    permitted = header in allowed or (
                        canonical is not None
                        and any(canonical == prefix or canonical.startswith(prefix + "/")
                                for prefix in cur_allowed)
                    )
                if not permitted:
                    violations.append({
                        "kind": "direct-include",
                        "path": cur_rel,
                        "line": lineno,
                        "detail": f"{target} includes {header} outside its declared layer",
                    })
                elif is_mod_target(target) and canonical and canonical.startswith("refrain/server/"):
                    violations.append({
                        "kind": "transitive-server-include",
                        "path": rel,
                        "line": 0,
                        "detail": f"reaches {header} via {cur_rel}",
                    })
                if resolved not in seen and resolved.suffix in (".hpp", ".h"):
                    queue.append(resolved)

    # Test and benchmark executables must declare the same minimal project link
    # surface as their object/library target, so no extra layer is linked in.
    if cmake_text:
        for target, deps in all_graph.items():
            if not target.startswith("refrain-test-objects-"):
                continue
            group = target.removeprefix("refrain-test-objects-")
            required = required_test_targets(root, group, all_graph) | \
                TEST_RUNTIME_TARGETS.get(group, frozenset())
            for extra in sorted(deps - required):
                violations.append({
                    "kind": "test-extra-link",
                    "path": "CMakeLists.txt",
                    "line": 0,
                    "detail": f"{target} links {extra} beyond its minimal surface",
                })
            for missing in sorted(required - deps):
                violations.append({
                    "kind": "test-missing-link",
                    "path": "CMakeLists.txt",
                    "line": 0,
                    "detail": f"{target} lacks required link {missing}",
                })
            exe = "refrain-tests-" + group
            if exe in all_graph and all_graph.get(exe, set()) != deps:
                violations.append({
                    "kind": "test-link-mismatch",
                    "path": "CMakeLists.txt",
                    "line": 0,
                    "detail": f"{exe} links a different surface than {target}",
                })
        monolithic = set()
        for target, deps in all_graph.items():
            if target.startswith("refrain-test-objects-"):
                monolithic |= deps
        if "refrain-tests" in all_graph and all_graph["refrain-tests"] != monolithic:
            violations.append({
                "kind": "test-link-mismatch",
                "path": "CMakeLists.txt",
                "line": 0,
                "detail": "refrain-tests links a different surface than the test groups",
            })
        app_links = link_block(cmake_text, "refrain-app")
        server_links = link_block(cmake_text, "refrain-server-runtime")
        if "refrain-server-runtime" in app_links or "Refrain::ServerRuntime" in app_links:
            violations.append({
                "kind": "reverse-link",
                "path": "CMakeLists.txt",
                "line": 0,
                "detail": "refrain-app must not link refrain-server-runtime",
            })
        if "refrain-app" not in server_links and "Refrain::App" not in server_links:
            violations.append({
                "kind": "missing-link",
                "path": "CMakeLists.txt",
                "line": 0,
                "detail": "refrain-server-runtime must declare its refrain-app link",
            })

    unique: dict[tuple[str, str, int, str], dict[str, str | int]] = {}
    for v in violations:
        unique[(str(v["kind"]), str(v["path"]), int(v["line"]), str(v["detail"]))] = v
    return [unique[key] for key in sorted(unique)]


def self_test() -> int:
    def fixture() -> tuple[Path, dict[str, Path]]:
        root = Path(tempfile.mkdtemp(prefix="refrain-include-layers-"))
        paths = {
            "cmake": root / "CMakeLists.txt",
            "error": root / "include/refrain/error.hpp",
            "core_error": root / "include/refrain/core/error.hpp",
            "platform": root / "include/refrain/platform/file.hpp",
            "contracts_event": root / "include/refrain/contracts/event.hpp",
            "net_base": root / "include/refrain/net/base.hpp",
            "archive_header": root / "include/refrain/archive/manifest.hpp",
            "data_json": root / "include/refrain/data/json.hpp",
            "data_pack": root / "include/refrain/data/pack.hpp",
            "generated_common": root / "sdk/generated/cpp/refrain/schema/protocol/777/common.hpp",
            "handoff": root / "include/refrain/mod/handoff/server_runtime.hpp",
            "app": root / "include/refrain/app/server_properties.hpp",
            "server": root / "include/refrain/server/world_port.hpp",
            "platform_src": root / "src/platform/file.cpp",
            "archive_src": root / "src/archive/archive.cpp",
            "json_src": root / "src/data/json.cpp",
            "data_src": root / "src/data/pack.cpp",
            "app_src": root / "src/app/props.cpp",
            "server_src": root / "src/server/runtime.cpp",
            "mod_src": root / "mods/m/src/provider.cpp",
            "test_src": root / "test/core/test_props.cpp",
            "test_support": root / "test/support/vanilla_data.hpp",
            "test_misc": root / "test/support/test_misc.cpp",
        }
        paths["cmake"].write_text(
            "target_link_libraries(refrain-server-runtime PUBLIC refrain-app)\n"
            "target_link_libraries(refrain-app PUBLIC refrain-kernel)\n"
            "target_link_libraries(refrain-json PUBLIC refrain-kernel PRIVATE simdjson::simdjson)\n"
            "target_link_libraries(refrain-archive PUBLIC refrain-kernel refrain-json)\n"
            "target_link_libraries(refrain-net PUBLIC refrain-kernel refrain-data)\n"
            "target_link_libraries(refrain-data PUBLIC refrain-kernel refrain-json "
            "PRIVATE refrain-archive)\n"
            "target_link_libraries(refrain-first-party-mods PUBLIC refrain-kernel "
            "refrain-server-runtime)\n"
            "target_link_libraries(refrain-test-objects-sim-core PRIVATE refrain-kernel)\n"
            "target_link_libraries(refrain-tests-sim-core PRIVATE refrain-kernel)\n",
            encoding="utf-8",
        )
        misc_links = (
            "target_link_libraries(refrain-test-objects-misc PRIVATE refrain-kernel "
            "refrain-first-party-mods)\n"
            "target_link_libraries(refrain-tests-misc PRIVATE refrain-kernel "
            "refrain-first-party-mods)\n"
        )
        paths["cmake"].write_text(
            paths["cmake"].read_text(encoding="utf-8") + misc_links, encoding="utf-8"
        )
        for key in ("error", "core_error", "platform", "contracts_event", "net_base",
                    "archive_header", "data_json", "data_pack", "generated_common",
                    "handoff", "app", "server", "test_support"):
            paths[key].parent.mkdir(parents=True, exist_ok=True)
            paths[key].write_text("#pragma once\n", encoding="utf-8")
        paths["generated_common"].write_text(
            "#include <refrain/net/base.hpp>\n", encoding="utf-8"
        )
        paths["test_support"].write_text("#pragma once\n", encoding="utf-8")
        for key in ("platform_src", "archive_src", "json_src", "data_src",
                    "app_src", "server_src", "mod_src",
                    "test_src", "test_misc"):
            paths[key].parent.mkdir(parents=True, exist_ok=True)
        paths["platform_src"].write_text("#include <refrain/platform/file.hpp>\n", encoding="utf-8")
        paths["archive_src"].write_text("#include <refrain/data/json.hpp>\n", encoding="utf-8")
        paths["json_src"].write_text("#include <refrain/data/json.hpp>\n", encoding="utf-8")
        paths["data_src"].write_text("#include <refrain/data/json.hpp>\n", encoding="utf-8")
        paths["app_src"].write_text("#include <refrain/app/server_properties.hpp>\n", encoding="utf-8")
        paths["server_src"].write_text("#include <refrain/app/server_properties.hpp>\n", encoding="utf-8")
        paths["mod_src"].write_text("#include <refrain/error.hpp>\n", encoding="utf-8")
        paths["test_src"].write_text("#include <refrain/core/error.hpp>\n", encoding="utf-8")
        paths["test_misc"].write_text("#include <refrain/core/error.hpp>\n", encoding="utf-8")
        return root, paths

    misc_links = (
        "target_link_libraries(refrain-test-objects-misc PRIVATE refrain-kernel "
        "refrain-first-party-mods)\n"
        "target_link_libraries(refrain-tests-misc PRIVATE refrain-kernel "
        "refrain-first-party-mods)\n"
    )
    root, paths = fixture()
    try:
        assert scan(root) == [], "clean fixture reported violations"
        public, all_graph = link_graph(paths["cmake"].read_text(encoding="utf-8"))
        assert declared_prefixes(public, all_graph, "refrain-test-objects-sim-core", False) == \
            frozenset({"refrain/core", "refrain/kernel", "montage"}), \
            "declared prefixes do not match the CMake target closure"

        paths["archive_src"].write_text(
            "#include <refrain/data/pack.hpp>\n", encoding="utf-8"
        )
        assert any(v["kind"] == "direct-include" for v in scan(root)), \
            "archive -> refrain-data header was not rejected"
        paths["json_src"].write_text(
            "#include <refrain/data/pack.hpp>\n", encoding="utf-8"
        )
        assert any(v["kind"] == "direct-include" for v in scan(root)), \
            "refrain-json -> refrain-data header was not rejected"
        paths["archive_src"].write_text(
            "#include <refrain/data/json.hpp>\n", encoding="utf-8"
        )
        paths["json_src"].write_text(
            "#include <refrain/data/json.hpp>\n", encoding="utf-8"
        )
        assert scan(root) == [], "archive -> refrain-json facade was rejected"

        paths["platform"].write_text("#include <refrain/core/error.hpp>\n", encoding="utf-8")
        found = {v["kind"] for v in scan(root)}
        assert "direct-include" in found, "platform -> core was not rejected"
        paths["platform"].write_text("#include <refrain/contracts/event.hpp>\n", encoding="utf-8")
        assert any(v["kind"] == "direct-include" for v in scan(root)), \
            "platform -> contracts was not rejected"
        paths["platform"].write_text(
            "#include <refrain/schema/protocol/777/common.hpp>\n", encoding="utf-8"
        )
        assert any(v["kind"] == "direct-include" for v in scan(root)), \
            "platform -> generated closure was not rejected"
        paths["platform"].write_text("#pragma once\n", encoding="utf-8")

        paths["app_src"].write_text(
            "#include <refrain/server/world_port.hpp>\n", encoding="utf-8"
        )
        assert any(v["kind"] == "direct-include" for v in scan(root)), \
            "app -> server include was not rejected"
        paths["app_src"].write_text(
            "#include <refrain/app/server_properties.hpp>\n", encoding="utf-8"
        )

        paths["mod_src"].write_text(
            "#include <refrain/server/world_port.hpp>\n", encoding="utf-8"
        )
        assert any(v["kind"] == "direct-include" for v in scan(root)), \
            "mod -> server include was not rejected"

        # Relative includes must be resolved from the including file's directory.
        for key, bad in (
            ("app_src", "../../include/refrain/server/world_port.hpp"),
            ("platform_src", "../../include/refrain/core/error.hpp"),
            ("mod_src", "../../../include/refrain/server/world_port.hpp"),
        ):
            paths[key].write_text(f'#include "{bad}"\n', encoding="utf-8")
            assert any(v["kind"] == "direct-include" for v in scan(root)), \
                f"relative include bypass was not rejected in {key}"
            paths[key].write_text("#pragma once\n", encoding="utf-8")
        paths["platform_src"].write_text("#include <refrain/platform/file.hpp>\n", encoding="utf-8")
        paths["app_src"].write_text("#include <refrain/app/server_properties.hpp>\n", encoding="utf-8")
        paths["mod_src"].write_text("#include <refrain/error.hpp>\n", encoding="utf-8")

        paths["handoff"].write_text(
            "#include <refrain/server/world_port.hpp>\n", encoding="utf-8"
        )
        paths["mod_src"].write_text(
            "#include <refrain/mod/handoff/server_runtime.hpp>\n", encoding="utf-8"
        )
        assert any(v["kind"] in ("direct-include", "transitive-server-include")
                   for v in scan(root)), \
            "transitive mod -> server include was not rejected"
        paths["handoff"].write_text("#pragma once\n", encoding="utf-8")
        paths["mod_src"].write_text("#include <refrain/error.hpp>\n", encoding="utf-8")

        paths["test_src"].write_text(
            "#include <refrain/server/world_port.hpp>\n", encoding="utf-8"
        )
        assert any(v["kind"] == "direct-include" for v in scan(root)), \
            "test -> server include outside minimal link was not rejected"
        paths["test_src"].write_text("#include <refrain/core/error.hpp>\n", encoding="utf-8")

        paths["test_support"].write_text(
            "#pragma once\n#include <refrain/server/world_port.hpp>\n", encoding="utf-8"
        )
        paths["test_src"].write_text('#include "support/vanilla_data.hpp"\n', encoding="utf-8")
        support_violations = scan(root)
        assert any(v["kind"] == "direct-include" for v in support_violations), \
            "test support header -> server include was not rejected"
        assert any(v["kind"] == "test-missing-link" for v in support_violations), \
            "test support header link requirement was not rejected"
        paths["test_support"].write_text("#pragma once\n", encoding="utf-8")
        paths["test_src"].write_text("#include <refrain/core/error.hpp>\n", encoding="utf-8")

        paths["cmake"].write_text(
            "target_link_libraries(refrain-server-runtime PUBLIC refrain-app)\n"
            "target_link_libraries(refrain-app PUBLIC refrain-kernel refrain-server-runtime)\n"
            "target_link_libraries(refrain-first-party-mods PUBLIC refrain-kernel "
            "refrain-server-runtime)\n"
            "target_link_libraries(refrain-test-objects-sim-core PRIVATE refrain-kernel)\n"
            "target_link_libraries(refrain-tests-sim-core PRIVATE refrain-kernel refrain-app)\n",
            encoding="utf-8",
        )
        paths["cmake"].write_text(
            paths["cmake"].read_text(encoding="utf-8") + misc_links, encoding="utf-8"
        )
        assert any(v["kind"] == "reverse-link" for v in scan(root)), \
            "refrain-app -> refrain-server-runtime link was not rejected"
        assert any(v["kind"] == "test-link-mismatch" for v in scan(root)), \
            "extra test executable link was not rejected"

        paths["cmake"].write_text(
            "target_link_libraries(refrain-server-runtime PUBLIC refrain-app)\n"
            "target_link_libraries(refrain-app PUBLIC refrain-kernel)\n"
            "target_link_libraries(refrain-first-party-mods PUBLIC refrain-kernel "
            "refrain-server-runtime)\n"
            "target_link_libraries(refrain-test-objects-sim-core PRIVATE refrain-kernel "
            "refrain-app)\n"
            "target_link_libraries(refrain-tests-sim-core PRIVATE refrain-kernel refrain-app)\n",
            encoding="utf-8",
        )
        paths["cmake"].write_text(
            paths["cmake"].read_text(encoding="utf-8") + misc_links, encoding="utf-8"
        )
        assert any(v["kind"] == "test-extra-link" for v in scan(root)), \
            "extra test object link was not rejected"

        paths["cmake"].write_text(
            "target_link_libraries(refrain-server-runtime PUBLIC refrain-app)\n"
            "target_link_libraries(refrain-app PUBLIC refrain-kernel)\n"
            "target_link_libraries(refrain-net PUBLIC refrain-kernel refrain-data)\n"
            "target_link_libraries(refrain-first-party-mods PUBLIC refrain-kernel "
            "refrain-server-runtime)\n"
            "target_link_libraries(refrain-test-objects-sim-core PRIVATE)\n"
            "target_link_libraries(refrain-tests-sim-core PRIVATE refrain-kernel)\n",
            encoding="utf-8",
        )
        paths["cmake"].write_text(
            paths["cmake"].read_text(encoding="utf-8") + misc_links, encoding="utf-8"
        )
        assert any(v["kind"] == "test-missing-link" for v in scan(root)), \
            "missing test object link was not rejected"

        paths["cmake"].write_text(
            "target_link_libraries(refrain-server-runtime PUBLIC refrain-app)\n"
            "target_link_libraries(refrain-app PUBLIC refrain-kernel)\n"
            "target_link_libraries(refrain-net PUBLIC refrain-kernel refrain-data)\n"
            "target_link_libraries(refrain-first-party-mods PUBLIC refrain-kernel "
            "refrain-server-runtime)\n"
            "target_link_libraries(refrain-test-objects-sim-core PRIVATE refrain-kernel "
            "refrain-server-runtime)\n"
            "target_link_libraries(refrain-tests-sim-core PRIVATE refrain-kernel "
            "refrain-server-runtime)\n",
            encoding="utf-8",
        )
        paths["cmake"].write_text(
            paths["cmake"].read_text(encoding="utf-8") + misc_links, encoding="utf-8"
        )
        assert any(v["kind"] == "test-extra-link" for v in scan(root)), \
            "cross-layer test link to server runtime was not rejected"

        paths["cmake"].write_text(
            "target_link_libraries(refrain-server-runtime PUBLIC refrain-kernel)\n"
            "target_link_libraries(refrain-app PUBLIC refrain-kernel)\n"
            "target_link_libraries(refrain-first-party-mods PUBLIC refrain-kernel "
            "refrain-server-runtime)\n"
            "target_link_libraries(refrain-test-objects-sim-core PRIVATE refrain-kernel)\n"
            "target_link_libraries(refrain-tests-sim-core PRIVATE refrain-kernel)\n",
            encoding="utf-8",
        )
        paths["cmake"].write_text(
            paths["cmake"].read_text(encoding="utf-8") + misc_links, encoding="utf-8"
        )
        assert any(v["kind"] == "missing-link" for v in scan(root)), \
            "missing refrain-app link was not rejected"
    finally:
        for path in sorted(root.rglob("*"), key=lambda p: len(p.parts), reverse=True):
            if path.is_file():
                path.unlink()
            elif path.is_dir():
                path.rmdir()
        root.rmdir()
    print("include-layer self-test: clean fixture accepted; violation classes rejected")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--self-test", action="store_true",
                        help="verify the checker rejects synthetic violations")
    args = parser.parse_args()
    if args.self_test:
        return self_test()
    root = Path(__file__).resolve().parent.parent
    violations = scan(root)
    if violations:
        for v in violations:
            line = f":{v['line']}" if v["line"] else ""
            print(f"{v['path']}{line}: {v['kind']}: {v['detail']}")
        print(f"include-layer check failed: {len(violations)} violation(s)")
        return 1
    print("include-layer check: all targets within declared public include layers")
    return 0


if __name__ == "__main__":
    sys.exit(main())
