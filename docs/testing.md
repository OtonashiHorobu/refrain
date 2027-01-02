# Testing

## Unit tests

The test suite uses Boost.UT. Test sources are compiled once into object
libraries grouped by directory and balanced by measured wall time. Each group
becomes a `refrain-tests-<group>` executable registered with CTest, so parallel
CTest runs groups concurrently:

```bash
ctest --preset conan-release --output-on-failure --parallel 4
```

Every group object file also links into the monolithic `refrain-tests` binary,
which contains every suite in one process:

```bash
build/Release/bin/refrain-tests
```

Pass an exact test name to run one case. The filter matches the full name
printed by `--list-tests`; a suite name or a partial pattern matches nothing and
exits successfully with every case reported as skipped. Add `-s` when the
passing case should be printed.

```bash
build/Release/bin/refrain-tests --list-tests
build/Release/bin/refrain-tests "storage/refrain.storage.rwf serves self-contained chunk payloads" -s
build/Release/bin/refrain-tests --help
```

Tests that take 250 ms or more carry the `slow` tag. Boost.UT inverts a query
with `!`, so quote the pattern in interactive shells to skip slow-tagged tests
for a fast local feedback loop; CTest always runs the full suite:

```bash
build/Release/bin/refrain-tests '!slow'
```

Set `REFRAIN_TEST_PROFILE=1` to print test names and millisecond durations above
`REFRAIN_TEST_PROFILE_MS`, which defaults to 50 ms, on stderr:

```bash
REFRAIN_TEST_PROFILE=1 REFRAIN_TEST_PROFILE_MS=10 build/Release/bin/refrain-tests
```

World generation has data-driven cases that read the datapack from
`content/vanilla/<version>/data`. The datapack is not distributed; the server
and the tests stage it from a locally owned `server.jar` with
`scripts/fetch-content.sh`, or the server fetches it on the first accepted start
as described in [World generation data](worldgen.md). CI runs without the
datapack, so those cases are skipped there with a diagnostic.

## Configurations

The suite runs in more than one configuration because they do not agree about
what counts as an error.

```bash
cmake -S . -B build/debug -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=build/Release/generators/conan_toolchain.cmake \
  -DREFRAIN_DEBUG_ASSERTS=ON -DREFRAIN_LTO=OFF
cmake --build build/debug
build/debug/bin/refrain-tests
```

`-DREFRAIN_DEBUG_ASSERTS=ON` builds without optimisation and defines
`_GLIBCXX_ASSERTIONS`, so the standard library checks its preconditions: reading
the error of a successful `std::expected`, indexing a vector out of range or
using a disabled iterator aborts there instead of returning whatever the invalid
state holds. An optimised build compiles those checks away, which is why a
defect of that class passes every other gate; it is also the configuration that
catches a pointer handed to a C library that keeps it past the call, because the
bytes read back from a reused stack slot are stable enough to look correct once
optimised. It is still a CPU-bound suite, so the build is `-O0` and not a
sanitizer configuration.

`-DREFRAIN_COVERAGE=ON` instruments the same binary for gcov and lowers the
optimisation the same way. `scripts/dev/coverage.sh` drives the whole sequence
and writes `build/coverage-report/summary.txt`; set `REFRAIN_COVERAGE_MIN` to
fail under a threshold. Coverage is a local measurement only: neither
`scripts/ci.sh` nor the CI workflows build an instrumented binary, because the
total is a weak signal and the report is worth reading for the list of files no
test ever enters, not for the percentage.

## Continuous integration

```bash
scripts/ci.sh --offline
```

The pipeline checks, in order: vendored recipes against the lock, the platform
abstraction boundary, the large-file threshold with reviewed exemptions and its
ceiling-raise diff against the base commit, a review gate self-test, the merge
gate self-tests (main health, required checks), a lockfile-pinned Conan
install, a full configure and build, the unit tests, schema generation drift,
the C ABI headers as C11, the command-line contract, the runtime replay smoke,
archive extraction, the block light and block mining report packers and
tracked-report checks, the crash reporter smoke, the server diagnostics smoke
(default log and crash database, a forced crash, and the console-only fallback
when the log directory is unwritable) and `clang-format` over first-party
sources.

`--skip-configure` and `--skip-build` reuse an existing build directory.
`--policy-only` stops after the policy gates, the review gate self-test and the
merge gate self-tests; it needs no compiler and no network.

Every workflow that runs on the default branch keys its concurrency group by
event: pull requests cancel superseded heads of the same ref, while pushes to
the default branch and merge-queue runs get a unique per-run group and are
never cancelled. A push run to the default branch records the merge result and
its history is the main-health signal, so cancelling an earlier commit's gate
would erase the attribution the merge gates read.

### Source file size threshold

The policy gate `tools/check_file_size.py` limits hand-written source and test
files to 2500 physical lines. A file at or below the threshold passes; a
larger file must be split by responsibility or carry a reviewed exemption.
`scripts/ci.sh` runs the gate and its self-test both with `--policy-only` and
in the full pipeline.

The scan covers hand-written code under `bench`, `cmake`, `demo`, `include`,
`mods`, `scripts`, `src`, `test` and `tools`, plus root-level build files
(`CMakeLists.txt`, `conanfile.py`). Generated code under `sdk/generated/` and
data tables under `content/vanilla/` are excluded.

A reviewed exemption in `REVIEWED_EXEMPTIONS` in `tools/check_file_size.py`
records the file path, the maximum permitted size and the rationale that keeps
its parts together. The exemption is a ceiling: the file must stay above 2500
lines and at or below its maximum. The gate fails for a new or growing file
above the threshold, growth past a reviewed maximum, and any stale, duplicate,
out-of-scope or rationale-free exemption. Each failure names the file, its
line count and whether to split it, add an exemption, raise the reviewed
maximum or remove the stale entry.

An exemption is reviewed with the change that adds or grows the file. When a
split brings the file back to the threshold or removes it, delete the entry in
the same change.

Ceiling changes are governance events, not incidental edits. Any raise of an
existing maximum or any newly exempted path must come from a change that
was reviewed independently, whose formal review carries a `File-size`
justification block:

```markdown
File-size:
  Tier: independent
  Paths: src/net/server.cpp
  Why: the dispatcher and its framing share one write-order invariant
  Owner: net lead
```

`Paths` names every changed entry, `Why` states why the file cannot be split
now, and `Owner` names who carries the follow-up split. The gate
`tools/check_review_evidence.py` diffs the ceiling map between the base and
head commits of the pull request — a merge-result view, so a raise produced by
combining two concurrent branches is caught even when neither branch raised it
alone — and fails an approval that lacks the block, omits a changed path, or
does not record an independent review. `scripts/ci.sh --policy-only` runs
the same diff through
`tools/check_file_size.py --check-raises BASE_REF`; a raise bundled into a
a default-branch repair or a conflict-resolution-only commit fails because
the formal review on the head carries no File-size block. Lowering a
maximum or
deleting an entry never needs the block.

Run the check and its synthetic fixtures directly:

```bash
python3 tools/check_file_size.py --self-test
python3 tools/check_file_size.py
```

### Required checks and the merge queue

A merge into the default branch happens through the merge queue with strict
required status checks: every entry is built and tested against a fresh
base, and an entry whose checks fall behind the branch re-validates before it
merges. Merge commits only: squash and rebase are not offered, so every
landing records its pull-request ancestry. The required checks, exactly as the
protection API reports their contexts:

1. `dco` — sign-off trailer on every commit (pull-request and merge-queue events).
2. `vendor guard` — vendoring rules and pin manifest.
3. `policy guard` — the `scripts/ci.sh --policy-only` gate set, including the
   ceiling-raise diff against the entry's base commit.
4. `main health` — the latest default-branch push run is green (see below).
5. `format` — `clang-format` over first-party sources.
6. `build` — GCC build, unit tests, schema drift, C ABI, CLI contract, smokes.
7. `profile minimal` — the minimal mod profile smoke.
8. `profile dynamic` — the dynamic mod profile smoke.
9. `acceptance mapping` — the pull-request acceptance body matches the issue.
10. `review evidence` — a formal approval review on the current head.

Sanitizer, debug, Windows and CodeQL jobs are not merge blockers: they run on
the default branch and the schedule, so a queue entry never waits on them and
their failures land as default-branch repairs.

`tools/check_required_checks.py` reads the branch protection and ruleset APIs
and fails when the live configuration drifts from this contract — a dropped
required context, strict mode off, a merge method beyond merge commits, the
merge queue disabled, or the ruleset enforcement loosened. It also prints the
exact ruleset payload that would restore the contract
(`--emit-ruleset-payload`), so a settings change is a reviewed artifact rather
than a click. Its offline self-test needs no token:

```bash
python3 tools/check_required_checks.py --self-test
python3 tools/check_required_checks.py --emit-ruleset-payload
```

### Main health before merge

`tools/check_main_health.py` runs on pull-request and merge-queue events and
reads the latest workflow run of the default branch. A failed or still-running
latest run blocks non-revert feature merges: merging on top of a broken base
lands a merge result nobody has seen pass and blurs which commit broke the
branch. The block clears when main returns to green, when the run in flight
completes, or when someone triages main and applies the `main-health` label to
the pull request — the label means the base failure is understood and
unrelated to this change.

Emergency reverts and main fixes stay allowed without the label: a pull
request whose title starts with `Revert `, `revert:`, `fix: main` or
`emergency:` is itself the repair, and gating it would keep the default branch
red longer. The gate prints the state it read and the escape it accepted, so
an override is visible in the merge record.

```bash
python3 tools/check_main_health.py --self-test
```

### Review gates

`tools/check_pr_acceptance.py` and `tools/check_review_evidence.py` enforce the
pull-request template mapping and formal current-head reviewer evidence. Both
accept `--input snapshot.json` for offline fixtures, or read the pull request
through the GitHub REST API using `GITHUB_TOKEN` or `GH_TOKEN`. The reviewer
identity defaults to `refrain-reviewer[bot]` and can be overridden with
`REFRAIN_REVIEWER_LOGIN` or `--reviewer`.

When the pull request touches the ceiling map
(`tools/check_file_size.py`), the evidence gate additionally requires the
File-size justification block described above in the approval body, naming
every raised or newly exempted path.

On pull requests the snapshot uses the API's current head commit; on merge
queue entries the pull request is derived from the `merge_group.head_ref`
branch suffix (`refs/heads/gh-readonly-queue/<base>/pr-<number>-<sha>`),
falling back to the commit's associated pull requests or `REFRAIN_PR_NUMBER`.
Reviewer evidence is always compared against the pull request's head, not the
synthetic merge-group commit.

Run the offline self-test directly (also part of `scripts/ci.sh --policy-only`):

```bash
python3 test/scripts/review_gates_self_test.py
```

The default job builds and tests the `vanilla` build profile. A second CI job
builds one non-default profile per matrix entry and runs that profile's checks:

```bash
scripts/mod-profile-smoke.sh minimal
scripts/mod-profile-smoke.sh dynamic
```

`REFRAIN_MOD_DEPS_DIR` points the script at a directory holding
`conan_toolchain.cmake`; it configures its own build directory without tests or
benchmarks, then checks the build id, the profile/gamepack/image consistency and
a composition start (`minimal` also checks that a gamepack pinning unbuilt mods
fails with the profile diagnostic; `dynamic` checks that the selected mod loads
as a shared module). The non-default profiles trim the mod set, so the full
unit-test suite only runs against `vanilla`; the profile suites that do not
depend on the full composition are covered by `refrain-tests` in that job.

## Fixtures

All fixtures under `test/fixtures/` are synthetic or generated by the
repository tooling. The tree contains no game jars, extracted assets, world
saves or logs. Golden files under `test/fixtures/golden/` capture command
output and canonical file encodings; regenerate them with the documented
command in `test/fixtures/golden/README.md` when a deliberate output change is
made.

## Determinism

Tests that cover the simulation compare the state hash across two runs, or
across an encode and a decode. A change that alters the hash must come with a
format or behavior change that explains it.

A test's pass/fail must not depend on a measured duration; waits are bounds. A
test waits for a worker to reach an observable state or for a deadline to pass,
then asserts the state it found, never that a duration was reached. A subsystem
whose behavior is governed by a time budget exposes that budget's clock to
tests: the chunk streamer accepts an injected drain clock, a test that is not
about the budget freezes it so the observed drain depends on the queued work,
and the dedicated budget test drives a logical clock advanced by its encoder
instead of sleeping. The chunk service forwards the same clock to its streamer,
so a service-level test can force the budget to expire between the deadline and
the first packet and still assert the queued column is deferred to the next
tick rather than dropped. Where a worker pool produces the results, a test
looks a result up by its key (a chunk position, an entity id) instead of
assuming the order the workers finished in, and synchronizes on the observable
state transition rather than sleeping for the operation to complete.

Two documented exceptions use a real interval on purpose, and each says so
next to the call:

- the prefetch tests space accepted centre updates by at least the chunk
  tracker's movement-history window (100 ms), because the look-ahead estimate is
  defined over samples separated by that span; the test asserts the band that
  spacing produces, not the spacing itself;
- a test that waits on a background worker polls until a deadline and fails
  with the last observed state; the deadline bounds the wait and is not the
  expected result.

## Repeat runs

A single pass cannot rule out a scheduling-dependent failure. Repeat the
datapack-free chunk streaming, cache and service suites under CPU load with:

```bash
scripts/dev/repeat-chunk-tests.sh --repeats 20 --full-suite
```

The script keeps the spare cores busy, discovers the cases of the streamer,
cache and service suites from the binary, runs every one of them twenty times
and fails on the first failing repetition, then runs the whole binary once
under the same load. The scheduled `chunk-repeat` workflow runs the same
command nightly on the default branch.

The content reload suite needs the locally generated datapack snapshot and
returns early in CI without it, so a green CI run says nothing about it. After
staging the snapshot with `scripts/fetch-content.sh <server.jar>`, run the same
loop with the reload suite added:

```bash
scripts/dev/repeat-chunk-tests.sh --reload --repeats 20
```

`--reload` fails when the snapshot is missing. That suite is a local gate: the
pipeline never stages the user-owned server jar.

## Fuzz smoke

`test/net/test_fuzz_smoke.cpp` feeds deterministic pseudo-random bytes to the
frame decoder (compressed and uncompressed), the text-component NBT decoder and
selected generated packet decoders. It runs in CI and asserts only that no input
crashes or hangs the decoder; malformed input is expected to return an error.

`test/net/test_fuzz_matrix.cpp` widens that to every serverbound decoder in the
schema: play, configuration and login. Each decoder sees random bytes, every
truncated prefix of a valid encoding and a byte-flipped copy, which is the shape
a truncated or corrupted client packet has. Adding a packet to the schema means
adding its decoder to that list.

`test/schema/fuzz_schema.cpp` is a libFuzzer target for the schema parser and
the RIDL/RSC round-trip oracle. It parses both dialects, emits every accepted
unit and requires the reparsed AST to compare equal with an idempotent emitter.
The checked-in seed corpus under `test/schema/corpus/` holds valid contracts
and layouts plus malformed, truncated and over-deep inputs. Build and run the
smoke locally with:

```bash
cmake -S . -B build/schema-fuzz -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DREFRAIN_SCHEMA_FUZZ_ONLY=ON
cmake --build build/schema-fuzz --target refrain-fuzz-schema -j 4
corpus="$(mktemp -d)"
cp test/schema/corpus/* "$corpus"/
build/schema-fuzz/bin/refrain-fuzz-schema -max_total_time=60 \
  -rss_limit_mb=2048 "$corpus"
rm -rf "$corpus"
```

The run copies the seeds to a temporary directory because libFuzzer writes new
coverage inputs into its output corpus. The scheduled `schema-fuzz` workflow
does the same smoke and uploads crash artifacts on failure.

## Protocol bot

`refrain-tools protocol bot` connects to an offline-mode server and walks the
handshake -> login -> configuration -> play sequence:

```bash
build/Release/bin/refrain-tools protocol bot \
    --host 127.0.0.1:25565 --username Bot --wait-chunks 1
```

`--wait-chunks` waits for that many chunk packets before reporting success;
`--command` sends a play command (for example `say hello`), `--wait-messages`
waits for system chat replies, and `--linger-ms` keeps the connection in play.
`--move-dx/--move-dy/--move-dz` move the bot relative to its spawn, with
`--move-delay-ms` / `--command-delay-ms` scheduling both actions.
The bot also performs the online-mode RSA/AES handshake; whether the session is
accepted is decided by the server's verifier.

### Packet capture

```bash
build/Release/bin/refrain-tools protocol capture \
    --host 127.0.0.1:25565 --out /tmp/join.rfcap
```

The tool records the clientbound packet bodies seen by the bot (state, packet
id, length, payload) in the RFCAP1 container. `--linger-ms` keeps recording
after the join, which is needed for packets sent after the first chunk. Compare
two captures by packet sequence with:

```bash
build/Release/bin/refrain-tools protocol diff \
    --left vanilla.rfcap --right refrain.rfcap
```

Captures are diagnostics and regression baselines; they contain no credentials.

### Load harness

```bash
build/Release/bin/refrain-tools protocol load \
    --host 127.0.0.1:25565 --bots 20 --duration-ms 5000
```

The harness opens N bots, keeps each in play for the duration and reports how
many joined. The server logs `runtime: <ticks> tick(s), avg <ms> ms, max <ms>
ms` on a clean shutdown, which is the baseline for MSPT checks.

`protocol load` opens one connection per bot. For runs beyond a few hundred
bots, `protocol pool-load` multiplexes every bot over one transport and one
timer thread:

```bash
build/Release/bin/refrain-tools protocol pool-load \
    --host 127.0.0.1:25565 --bots 1000 --duration-ms 60000 \
    --walk-radius 8 --walk-period-ms 100
```

It reports the joined count, join latency percentiles and packet counts, and
keeps each bot walking so the server exercises visibility and chunk streaming
under load. The shared transport keeps client-side memory and thread count
flat, which makes it the client to use when the measurement target is the
server.

### Load baseline

`scripts/soak.sh` prepares a world, starts the server on it, runs the load
client and prints one summary line per measurement:

```bash
scripts/soak.sh --bots 100 --seconds 120 --view-distance 6
```

By default the world is a synthetic anvil import. `--fresh` starts from an
empty world the server creates from `--seed`, so the run measures runtime
chunk generation against the tick budget instead of the storage path:

```bash
scripts/soak.sh --fresh --seed 99 --bots 20 --seconds 60 --view-distance 6
```

The fresh run also reports the spawn fill, the number of generator log lines
and how many connections finished their viewport. Its numbers depend on the
host's generator throughput; the reference below is the import baseline.

`--slow-clients N --read-delay-ms MS` adds a second cohort that refuses to read
at full speed, so its sockets stop draining and the transport's per-connection
write queue fills the way it does for a client on a bad connection. The delay is
per client, which is why the cohort is a separate load run:

```bash
scripts/soak.sh --fresh --seed 9 --bots 10 --seconds 40 --view-distance 6 \
    --slow-clients 1 --read-delay-ms 400
```

The run prints one `load:` line per cohort, so the throttled client's join
latency and chunk count are visible next to the normal bots'. It also prints a
`slow:` line only when the cohort exists.

The reference run uses 100 bots, a 6 chunk view distance and bots walking in an
8 block circle. On an Intel Core i7-10700K with the release build it reports:

```text
load: 100/100 joined packets=269209 chunks=400 join_ms p50=262 p99=281 max=281
soak: elapsed=125s
soak: shutdown=89ms
soak: server_peak_rss=48MiB
soak: bots_peak_rss=382MiB
soak: tick 2480 ran with an interval of 50ms and missed 0 ticks, work averaged 1.79ms with p99 3.51ms and max 14.88ms across 2048 samples
soak: 0 players are connected, received 121498 packets and 4335818 bytes, sent 271851 packets and 75668261 bytes
```

Read the numbers as follows:

- `p99` is the server tick work per 50 ms interval; `missed 0 ticks` means
  no interval overran its budget.
- `server_peak_rss` is the peak resident set of the server process, bots
  excluded.
- `sent ... packets and ... bytes` are the clientbound packet count and
  payload over the whole run, so the 120 s run sends roughly 630 KiB/s to 100
  players.
- `shutdown` is the time from the `stop` console command to process exit.

### Client input (X11)

Run the vanilla client under XWayland when a test needs real key/mouse input:

```bash
SDL_VIDEODRIVER=x11 MC_CLIENT_HOME=... MC_SERVER=127.0.0.1:25565 \
    scripts/dev/vanilla-client.sh
xdotool search --class com.mojang.minecraft windowactivate --sync
xdotool key e   # open the player inventory
```

This keeps the client unmodified; use it for manual inventory/click acceptance.
The native Wayland window does not accept `wlrctl keyboard type` as game input.

## Adding a suite

Create a file under the matching directory in `test/`, for example
`test/world/test_my_feature.cpp`, and define a `boost::ut::suite`. The CMake
build globs the directory, so no build file edit is needed. Prefer a negative
case over a second happy path.


## Acceptance

A change that touches the join path or the play loop is accepted against a real
client, not only against the protocol bot. The reproducible steps are:

1. `scripts/soak.sh --fresh --seed 99 --bots 20 --seconds 60
   --view-distance 6` proves the server creates a world from a seed, fills the
   spawn area, generates the viewport while the bots watch, accepts joins and
   shuts down cleanly. For a client join against an imported world, generate
   that world with `tools/make_test_world.py gen --chunks 256` rather than the
   default three-chunk fixture.
2. `build/Release/bin/refrain-tools protocol bot --host 127.0.0.1:25565
   --username Bot --wait-chunks 1` proves the handshake, configuration and first
   chunks.
3. `MC_CLIENT_HOME=/path/to/26.3-runtime scripts/dev/vanilla-acceptance.sh
   --world /path/to/rwf-world` joins with the unmodified client through the
   acceptance agent in `tools/net/client-agent/`, which asserts the level load
   and writes a screenshot. A vanilla client also passes the checks listed in
   [running.md](running.md#client).
4. `build/Release/bin/refrain-tools protocol capture --host 127.0.0.1:25565
   --out join.rfcap --wait-chunks 1` records the clientbound stream for a later
   comparison with `protocol diff` or the oracle below.

## Network oracle (optional, local)

`tools/net/oracle/` compares a capture from a locally owned vanilla 26.3 server
with a Refrain capture. It never downloads or commits server jars, assets or
captures. See [the oracle README](../tools/net/oracle/README.md).

## See also

- [Building](building.md) for the build presets, configuration flags and CI
  scripts that drive these tests.
- [Running a server](running.md) for the server command line and configuration
  used by the protocol and acceptance runs.
