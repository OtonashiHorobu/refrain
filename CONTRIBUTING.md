# Contributing to Refrain

Refrain reproduces the behavior of a proprietary game. A contribution that
implements vanilla behavior starts by reading the complete relevant source of
the target version (26.3, official mappings) and recording what was read in a
specification. Code is written from that specification, not copied or
translated from the source. Game assets and datapacks are never committed. The
game-derived tables live only under `content/vanilla/` and are covered by their
own notice, not by the repository license.

## Workflow

1. Open an issue describing the behavior you intend to add or change.
2. Build and test locally as described in [docs/building.md](docs/building.md)
   and [docs/testing.md](docs/testing.md).
3. Add tests for new behavior. Negative cases matter more than happy paths.
4. Update the documentation that the change makes stale.
5. Open a pull request with a subject in the commit convention below.

## Pull requests

Pull requests use `.github/pull_request_template.md` and keep its five sections
in this order: `## Linked issue`, `## Acceptance mapping`,
`## Tests and gates`, `## Docs/contracts`, `## Review evidence`. Keep every
section populated; do not reorder or duplicate them.

- `Linked issue`: reference every issue the pull request addresses, for
  example `Closes #123` or `Refs #123`. A `Closes`, `Fixes` or `Resolves`
  keyword requires every acceptance criterion in the linked issues to be
  checked in the issue body.
- `Acceptance mapping`: a markdown table with columns `Criterion`, `Verdict`
  and `Evidence`. Every acceptance checkbox in every linked issue needs one
  row keyed `#<issue> AC<n>`, where `n` is the 1-based checkbox index.
  `Pass` rows must cite a changed file or test path and a concrete
  verification command in backticks, such as
  `python3 test/scripts/review_gates_self_test.py`. `Waived` rows are allowed
  only when the linked issue criterion is checked and annotated as waived,
  with a waiver reason in the evidence cell.
- `Tests and gates`: state the commands run and their results.
- `Docs/contracts`: list updated documentation and contract checks, or why
  none apply.
- `Review evidence`: the formal reviewer records the decision in a pull-request
  review, not an issue comment.

The formal reviewer identity defaults to `refrain-reviewer[bot]`; fixtures may
override it with `REFRAIN_REVIEWER_LOGIN`. The latest current-head `APPROVED`
review must include `Reviewed-head: <40-character head SHA>`, `Acceptance:`
with a `Pass` or `Waived` verdict for every mapped criterion matching the
pull-request table, `Findings:` with a severity and `file:line` per finding or
`none`, `Evidence:`, `Origin:` with `none` or historical-origin details, and
`Decision: MERGE`. An unresolved `CHANGES_REQUESTED` review from the reviewer,
approval on an older commit, a comment-only verdict, or a missing or malformed
section fails the gate. Structural validation checks the record only; the
reviewer remains responsible for the judgment.

The required statuses are `acceptance mapping` and `review evidence`. Both run
on pull requests, pull-request reviews and merge queue entries. Keep the branch
up to date with the base branch before merge; required statuses must pass on
the current head commit.

## Coding rules

- C++26, GCC 16 on Linux x86_64. Keep the code warning-clean under the project
  warning set.
- Errors are values. Public APIs return `refrain::result` or `refrain::status`
  and never throw. Internal code may use exceptions only where an existing
  boundary already catches them.
- Use `fmt` for formatting. Do not mix `std::format`, `iostream` formatting or
  `sprintf` into the same path.
- The build uses `-fno-rtti`.
- Operating-system calls belong in `src/platform/{posix,windows}`. Upper layers
  use `refrain::platform` or `refrain::core::io`.
- Third-party dependencies are declared in `conanfile.py` and pinned in
  `conan/locks/vendor.lock`. Do not add bundled copies or fetch content at
  configure time.
- Files under `sdk/generated/` are produced by `refrain-tools schema gen`.
  Change the schema or the generator, then regenerate. Do not edit generated
  headers by hand.
- Run `clang-format` on changed C++ files. CI rejects formatting drift.

## Commit convention

Commits follow [Conventional Commits](https://www.conventionalcommits.org/):

```text
type(scope): short imperative summary

Optional body explaining the behavior change and its tradeoffs.
```

Accepted types are `feat`, `fix`, `refactor`, `perf`, `test`, `docs`, `build`,
`ci` and `chore`. Scope is a module name such as `world`, `sim`, `data`,
`schema` or `server`. Subject lines stay under 72 characters and do not end
with a period.

Commit messages describe the resulting behavior. They do not reference
internal planning documents, task identifiers, review threads or dates.

## Developer Certificate of Origin

Every commit must carry a `Signed-off-by: Name <email>` trailer certifying the
[Developer Certificate of Origin 1.1](https://developercertificate.org/). The
trailer states that you have the right to submit the contribution under the
repository license, and it is required on every commit in a pull request.

Sign the commits you write:

```bash
git commit -s
git commit --amend -s
git rebase --signoff <base>
```

The name and email in the sign-off must match the commit author. A pull request
that contains a commit without a matching sign-off is not merged.

## Tests and fixtures

Fixtures must be synthetic or generated from data you own. Do not commit game
jars, extracted assets, world saves or logs. Train and dictionary data must be
produced by the repository tooling so it can be regenerated.

## AI assistance

Parts of this repository are written with AI assistance and reviewed by
maintainers. Contributors using such tools remain responsible for every line
they submit: they must be able to explain the change, its failure modes and
its tests. User-facing prose, release notes and security responses are written
and reviewed by people.

## License

Contributions are accepted under the MIT License. By opening a pull request you
confirm that you have the right to submit the work under that license.
