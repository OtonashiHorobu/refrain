# Agent and contributor guide

Refrain is a C++26 reimplementation of the Minecraft Java Edition 26.3
server. The repository ships code, contracts, tests, user documentation and
game-derived tables under `content/vanilla/`; it ships no game code, no game
assets and no datapack. Those tables carry their own notice and are not
covered by the repository license; the datapack is generated locally from the
user's own `server.jar`.

## Ground rules

- Read surrounding code, tests and documentation before changing behaviour;
  prefer the smallest change and keep unrelated refactors out of the commit.
- Search before implementing (code-search tooling or existing repo code);
  prefer existing abstractions/vanilla call chains. A second implementation
  needs a recorded empty search or reuse failure in the feature spec.
- For vanilla behaviour, first read the complete relevant 26.3 mapped source
  (entry point, full call chain, branches, data, randomness order, write
  order) and record those files/call chains in the feature spec. Summaries,
  older versions and memory are not evidence; code is written independently,
  never copied or line-by-line translated, and reviewed against the spec.
- Game assets never live in source. Derived tables live only under
  `content/vanilla/`; the datapack is generated locally and never committed.
  Fixtures not derived from the game stay synthetic.

## Repository map

`include/refrain/` public headers by module; `src/` implementations;
`sdk/idl/` RIDL contracts and `sdk/generated/` generated C/C++; `schema/` RSC
data schemas; `test/` Boost.UT suites and synthetic fixtures; `bench/` Google
Benchmark suites; `tools/` schema compiler, vendor tooling and repository
checks; `cmake/`, `conan/` build modules, recipes and lock; `mods/`,
`gamepack/` bundled manifests and default composition; `content/vanilla/`
derived tables; `docs/` architecture, build, run, test, schema and modding
guides.

## Build and test

- `scripts/bootstrap.sh` installs deps, configures the `conan-release` preset
  and runs the test suite; manual sequence/options: [docs/building.md](docs/building.md).
- `cmake --build --preset conan-release`; `./build/Release/bin/refrain-tests`;
  `ctest --preset conan-release --output-on-failure`; `scripts/ci.sh --offline`
  (vendor checks, schema drift, C ABI compile, unit tests, CLI contract,
  runtime/extraction/crash-reporter smokes, format gate).
- Local iteration build: `cmake --preset conan-release -DREFRAIN_LTO=OFF
  -DREFRAIN_ARCH_LEVEL=baseline`. LTO and raised arch belong to release
  artifacts and benchmarks; a single-file change stays incremental. Measure in
  a separate directory (e.g. `build/bench` with `-DREFRAIN_LTO=ON
  -DREFRAIN_ARCH_LEVEL=x86-64-v3`) and say which directory produced a number.
- PRs run fast gates (Linux build, vendor guard, format, DCO); sanitizer,
  Windows and CodeQL jobs run on the default branch and schedule. Do not wait
  for those on a PR; fix their default-branch failures there.
- One topic per PR; the branch keeps the build green before merge. Every
  behaviour-changing commit updates the tracker issue it belongs to (comment,
  tick checklist, close finished work, reopen partial work) and checks
  milestone totals.

## Code rules

- C++26, GCC 16 on Linux x86_64; `-fno-rtti`; warnings are errors.
- Errors are values (`refrain::result`/`refrain::status`); exceptions never
  cross a public API or contract boundary.
- Format with `fmt`; never mix `std::format`, `iostream` formatting or
  `sprintf` into the same path.
- OS calls live in `src/platform/{posix,windows}`; other layers use
  `refrain::platform` or `refrain::core::io`.
- Declare dependencies in `conanfile.py` and pin them in
  `conan/locks/vendor.lock`; no bundled copies or configure-time downloads.
- Run `clang-format` on changed C++ files; never format or hand-edit
  `sdk/generated/`.
- Mark incomplete/placeholder code at the exact site with `TODO:`/`FIXME:`
  stating what is missing and the correct behaviour; never ticket numbers,
  milestones or dates. A silent default/ignore/hard-coded stub is a defect.

## Determinism

State hashes, replays and golden outputs iterate in state-derived order
(ascending entity id, ascending chunk position, sorted keys). Hash-map order
and creation order never decide mutation order, randomness consumption or
packet emission. A subsystem that cannot comply runs on the simulation thread
and documents the exception next to the code.

## Logging

Every runtime line is an operator sentence with the component as implicit
subject: what happened, to which object, and whether attention is needed.

- Tag through `refrain::log::logger` with a lowercase hyphenated module, e.g.
  `[12:00:00] [main/info] [mod-host]: loaded 11 mods`; never repeat the module
  name in the message body.
- Start lowercase and omit the final period; proper nouns keep case
  (`Minecraft`, `Asio`, `zstd`).
- Use tense for state: `-ing` started/observable, `-ed` finished,
  `failed to <verb> <object>`, `received <object> from <actor>`,
  `<verb>ing/<verb>ed <object> because <reason>`.
- Name the object (path/id/coordinate/count); counts are `<number> <noun>`
  with correct plural (`49 chunks`, never `chunk(s)`); units attach to the
  number (`6.8s`, `255MiB`, `60000ms`).
- One line, one event, one sentence; details follow after commas, never in
  parentheses; no bare `key=value` message.
- Put failure causes in the returned error message, not a second log line.
  Debug logs may carry detail; info/warn/error stay terse.

## Documentation and commits

Public prose and comments are English and self-contained: state the invariant,
failure mode or reason; never cite planning documents, ADRs, milestones, task
ids, dates, review notes, internal files or local paths.

Commit messages are English Conventional Commits:
`type(scope): imperative summary` (types `feat`, `fix`, `refactor`, `perf`,
`test`, `docs`, `build`, `ci`, `chore`; subject under 72 characters; body only
when the behaviour change needs context, never process/schedules/review
history). Sign off with `git commit -s`; the `Signed-off-by` trailer must match
the author (DCO 1.1); unsigned PRs are not merged.

## Generated files

`sdk/generated/` is produced by the schema compiler. Build
`build/Release/bin/refrain-tools`, run `refrain-tools schema gen` after
changing `sdk/idl/`, `schema/` or the `tools/schema/` emitter, and verify with
`refrain-tools schema gen --check` (CI runs the drift check).

## Tests and fixtures

New behaviour needs a test; negative cases matter more than a second happy
path. Test names describe behaviour, not the change. Golden files under
`test/fixtures/golden/` freeze output; update them only for an intentional
contract change and review the diff.

## Security

Report vulnerabilities privately via [SECURITY.md](SECURITY.md); never open a
public issue for a security problem.
