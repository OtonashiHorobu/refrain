#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
#
# SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu
#
# Smoke test for the content generation entry point.
#
# Stages a synthetic checkout whose probes, packers and tools binary are
# deterministic stubs, then exercises tools/content/generate.sh without a game
# archive or Java runtime. This checks the entry point's own control flow:
#
#   1. --no-datapack into a directory that does not exist writes the tracked
#      tables and reports and leaves no datapack tree;
#   2. two runs into fresh directories produce identical output trees;
#   3. existing tables or reports still require --force and are replaced by it;
#   4. the default path still packs a datapack into a fresh directory.
#
# Usage:
#   scripts/dev/generate-nodatapack-smoke.sh

set -euo pipefail

ROOT="$(CDPATH='' cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

die() {
    echo "generate no-datapack smoke: $*" >&2
    exit 1
}

STAGE="$WORK/checkout"
mkdir -p "$STAGE/tools/content" "$STAGE/tools/light" "$STAGE/tools/block" \
    "$STAGE/tools/worldgen" "$STAGE/content/vanilla/26.3"
cp "$ROOT/tools/content/generate.sh" "$STAGE/tools/content/generate.sh"
printf 'Synthetic notice\n' > "$STAGE/content/vanilla/NOTICE.md"
printf '{"game_version": "26.3"}\n' \
    > "$STAGE/content/vanilla/26.3/protocol_registry.json"

JAR="$WORK/server.jar"
python3 - "$JAR" <<'PY'
import io
import sys
import zipfile

inner = io.BytesIO()
with zipfile.ZipFile(inner, "w") as archive:
    archive.writestr("data/minecraft/worldgen/biome/plains.json", "{}\n")
with zipfile.ZipFile(sys.argv[1], "w") as archive:
    archive.writestr("META-INF/classpath-joined", "libraries/;versions/")
    archive.writestr("version.json", '{"id": "26.3"}')
    archive.writestr("META-INF/versions/26.3/server-26.3.jar", inner.getvalue())
PY

JAVA="$WORK/java"
cat > "$JAVA" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
if [[ "${1:-}" == "-version" ]]; then
    echo 'synthetic java 25'
    exit 0
fi
mkdir -p generated/reports/biome_parameters/minecraft
printf '{"blocks": {}}\n' > generated/reports/blocks.json
printf '{}\n' > generated/reports/biome_parameters/minecraft/overworld.json
EOF

TOOLS="$WORK/refrain-tools"
cat > "$TOOLS" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
out=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        -o) out="${2:?-o needs a value}"; shift 2 ;;
        *) shift ;;
    esac
done
[[ -n "$out" ]] || { echo 'missing -o' >&2; exit 1; }
mkdir -p "$out"
printf 'synthetic tables\n' > "$out/tables.rvtb"
EOF

cat > "$STAGE/tools/light/extract.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
mkdir -p "$2/block_light"
printf '{"light": {}}\n' > "$2/block_light/light.json"
EOF

cat > "$STAGE/tools/block/extract.sh" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
mkdir -p "$2/block_mining"
printf '{"mining": {}}\n' > "$2/block_mining/mining.json"
EOF

cat > "$STAGE/tools/worldgen/block_defaults.py" <<'PY'
import argparse
import json
import pathlib

parser = argparse.ArgumentParser()
parser.add_argument("--out", required=True)
args, _ = parser.parse_known_args()
root = pathlib.Path(args.out)
root.mkdir(parents=True, exist_ok=True)
(root / "defaults.json").write_text(json.dumps({"defaults": {}}) + "\n", encoding="utf-8")
PY

cat > "$STAGE/tools/worldgen/biome_parameters.py" <<'PY'
import argparse
import json
import pathlib

parser = argparse.ArgumentParser()
parser.add_argument("--out", required=True)
args, _ = parser.parse_known_args()
root = pathlib.Path(args.out)
root.mkdir(parents=True, exist_ok=True)
for name in ("overworld", "nether"):
    (root / f"{name}.json").write_text(json.dumps({"dimension": name}) + "\n", encoding="utf-8")
PY

cat > "$STAGE/tools/worldgen/pack_content.py" <<'PY'
import argparse
import json
import pathlib

parser = argparse.ArgumentParser()
parser.add_argument("--out", required=True)
args, _ = parser.parse_known_args()
root = pathlib.Path(args.out)
biome = root / "data" / "minecraft" / "worldgen" / "biome"
biome.mkdir(parents=True, exist_ok=True)
(biome / "plains.json").write_text("{}\n", encoding="utf-8")
(root / "MANIFEST.json").write_text(json.dumps({"entry_count": 1}) + "\n", encoding="utf-8")
PY

chmod +x "$JAVA" "$TOOLS" "$STAGE/tools/light/extract.sh" \
    "$STAGE/tools/block/extract.sh"

generate() {
    "$STAGE/tools/content/generate.sh" --server-jar "$JAR" \
        --tools "$TOOLS" --java "$JAVA" "$@"
}

expect_files() {
    local root=$1
    shift
    local file
    for file in "$@"; do
        [[ -f "$root/$file" ]] || die "missing $file"
    done
}

expect_refusal() {
    local log=$1
    local status=0
    set +e
    generate --no-datapack --out "$FRESH" >"$log" 2>&1
    status=$?
    set -e
    [[ "$status" -eq 2 ]] || die "expected exit 2, got $status"
    grep -q 'pass --force to replace it' "$log" \
        || { cat "$log" >&2; die "missing replacement diagnostic"; }
}

echo "generate: --no-datapack into a fresh directory"
FRESH="$WORK/fresh"
generate --no-datapack --out "$FRESH" >"$WORK/fresh.log" 2>&1 \
    || { cat "$WORK/fresh.log" >&2; die "fresh generation failed"; }
expect_files "$FRESH" tables.rvtb protocol_registry.json NOTICE.md \
    reports/block_defaults/defaults.json reports/block_light/light.json \
    reports/block_mining/mining.json reports/biome_parameters/overworld.json \
    reports/biome_parameters/nether.json
[[ ! -e "$FRESH/data" ]] || die "unexpected datapack tree"
[[ ! -e "$FRESH/MANIFEST.json" ]] || die "unexpected datapack manifest"
[[ ! -e "$FRESH/templates" ]] || die "unexpected templates tree"
echo "  wrote the tracked data without a datapack"

echo "generate: deterministic output across fresh directories"
REPEAT="$WORK/repeat"
generate --no-datapack --out "$REPEAT" >"$WORK/repeat.log" 2>&1 \
    || { cat "$WORK/repeat.log" >&2; die "repeat generation failed"; }
diff -r "$FRESH" "$REPEAT" || die "two fresh runs produced different trees"
echo "  output trees are identical"

echo "generate: --force replacement checks"
expect_refusal "$WORK/refuse-tables.log"
rm -f "$FRESH/tables.rvtb"
expect_refusal "$WORK/refuse-reports.log"
printf 'stale\n' > "$FRESH/reports/stale.txt"
generate --no-datapack --force --out "$FRESH" >"$WORK/force.log" 2>&1 \
    || { cat "$WORK/force.log" >&2; die "forced replacement failed"; }
expect_files "$FRESH" tables.rvtb reports/biome_parameters/overworld.json
[[ ! -e "$FRESH/reports/stale.txt" ]] || die "--force did not replace the reports"
echo "  existing tables and reports require --force"

echo "generate: default path into a fresh directory"
PACKED="$WORK/packed"
generate --out "$PACKED" >"$WORK/packed.log" 2>&1 \
    || { cat "$WORK/packed.log" >&2; die "datapack generation failed"; }
expect_files "$PACKED" data/minecraft/worldgen/biome/plains.json \
    MANIFEST.json tables.rvtb reports/biome_parameters/overworld.json
echo "  packed the datapack and the tracked data"

echo "generate no-datapack smoke: OK"
