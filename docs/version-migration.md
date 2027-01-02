# Migrate to a new Minecraft version

Refrain supports one game version at a time. Keep the current release usable
until the target passes the checks below. Back up worlds before conversion;
restore a backup rather than opening a converted world with an older server.

## Pin the target

1. Record the baseline commit. Resolve `latest.release` in the [official
   manifest](https://piston-meta.mojang.com/mc/game/version_manifest_v2.json)
   and select its matching release entry. Stop if it differs from the planned
   target. Verify the version JSON against the entry’s SHA-1.
2. Fetch the client, server, libraries and asset index from the version JSON.
   Check each published digest and byte count before use. Record SHA-256
   digests, the Java requirement, library count and asset index ID. Keep jars,
   assets, worlds and decompiled sources outside the repository.
3. Verify the inner server and libraries against the bundle lists. Compare
   the client and inner server `version.json` records. Use the release ID,
   `world_version` (DataVersion) and `protocol_version` as one authoritative
   version tuple. Derive codec selection, status, storage checks, content
   paths, tool defaults and packaging from that tuple. Reject mismatches.

## Compare releases before changing code

Use the same pinned decompiler and options for both releases. Decompile the
client, inner server and dependencies. Separate multi-release overrides by
Java version. Record commands, input hashes and outer-class coverage. Check
missing or ambiguous methods against bytecode before relying on the output.

- Compare added, changed and removed classes and methods. Trace each affected
  call chain, including branch conditions, random draws and write order.
- Compare datapack entries, tags, recipes, loot and structures. Run data
  generation with `--reports` and compare registries, block defaults, biome
  parameters, light and mining probes.
- Compare packet phase, direction, ID, name, class and field encoding against
  the packet reports. Check both client and server expectations.
- Run each official server in an isolated world with matching seeds and
  inputs. Compare packet captures, terrain, structure and lighting results
  across dimensions. Label each sample with the version and jar digest.

Map each difference to a module, generated table, test or documentation
change. Record why any remaining difference needs no change. Point source
search and reference tools at the target and verify the selected version.

## Regenerate data and migrate behaviour

Run `tools/content/generate.sh` with the target server jar, version and
DataVersion in a fresh output directory. Verify the table manifest, reports
and notice. Keep the extracted datapack local. Regenerate the packet catalog,
protocol registry and schemas. Check counts, unique IDs within each phase and
direction, class resolution and codec round trips. Run `refrain-tools schema
gen` and `refrain-tools schema gen --check` as described in the [schema
guide](schema.md).

Implement the measured differences by subsystem and test each against the
target. Replace obsolete protocol bindings, defaults and runtime branches;
never fall back to the previous game logic when target data is missing.

## Convert saved worlds

Declare an inclusive window from the oldest migratable DataVersion to the
target. For every supported record type and schema transition, run minimal
records through the target jar’s DataFixer. Extract the complete fix tables
and record the input digest and window. Compare complex transformations
individually against the official before-and-after results.

Use the same tables and conversion kernel for Anvil import and RWF migration.
Retain required readers until coverage is complete. Reject unknown types,
corrupt records, missing transitions and versions outside the window without
writing partial results. Report the type, version and record. Test both ends
of the window, adjacent rejected versions and target-version reloads.

## Verify the cutover

Update synthetic fixtures, review golden changes and check scripts, CI,
launchers, packaging and documentation for stale defaults. Run the fast
checks and `scripts/ci.sh --offline`, then repeat the reference comparisons,
chunk reload tests and client join smoke. Check Windows builds and unpack
each distribution in a clean directory. Verify startup, advertised protocol,
content selection and world save and reload.

At cutover, remove obsolete tracked content, codecs and version-specific
logic. Search for the old tuple and review every remaining match against the
declared migration window. Repeat the checks on the release commit.

## Minecraft 26.4.1 checklist

The [release metadata](https://piston-meta.mojang.com/v1/packages/9e644161ef390571bf01f72f722d6a428aedbbfd/26.4.1.json)
specifies Java 25, asset index 36 and 115 launcher libraries. The client is
42,629,497 bytes and the server bundle is 64,187,408 bytes. Both game jars
identify DataVersion 5141, protocol 779, data pack 129.0 and resource pack
104.0. These are migration targets, not a claim of runtime support.

- [ ] Verify the pinned inputs and account for all outer classes, including
  the 41 bundled libraries and their multi-release overrides.
- [ ] Compare 26.3 and 26.4.1 sources, reports, packets and world samples.
- [ ] Regenerate content and protocol 779 schemas and migrate affected code.
- [ ] Verify complete DataFixer coverage through 5141 and rejection outside
  the declared window.
- [ ] Pass CI, reference comparisons, client and distribution checks, then
  confirm no 26.3 runtime fallback or tracked content remains.
