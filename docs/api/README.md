# Public C++ API reference

The reference lists the declarations in `include/refrain` and `include/montage`:
namespaces, types, functions, enumerators, macros and the prose each header
carries in `///` comments. Doxygen produces it, and the generated HTML is an
artifact that is never committed, so the headers stay the only source for what
the API is.

Guides explain how to use the engine; the reference answers what a name means and
which signature carries it. See [Architecture](https://github.com/OtonashiHorobu/refrain/blob/main/docs/architecture.md)
for the layering, [Mods and gamepacks](https://github.com/OtonashiHorobu/refrain/blob/main/docs/modding.md)
for the modding surface and [Building](https://github.com/OtonashiHorobu/refrain/blob/main/docs/building.md)
for the build itself. Repository URLs are used rather than links relative to
`docs/api`, because the same file is also rendered as the main page of the
generated HTML under `build/api-docs/html`, where a relative path has no guide to
resolve to.

## Requirements

Doxygen, configured through `docs/api/Doxyfile`. The configuration is verified
against `1.9.8`, the version the `gcc:16` CI container installs from Debian 13 and
the version Ubuntu 24.04 packages, and against `1.18.0`, the version evaluated
locally. It names only options that exist in both, so a run on either version
prints no obsolete-tag notice.

```bash
doxygen --version
```

## Generate

Run the generator from anywhere in the tree:

```bash
scripts/dev/generate-api-docs.sh
```

The output lands in the ignored build tree:

| Path | Contents |
|---|---|
| `build/api-docs/html/index.html` | entry point: this page and the symbol indexes |
| `build/api-docs/html/namespacerefrain.html` | the `refrain` namespace by module |
| `build/api-docs/refrain.tag` | Doxygen tag file for cross-referencing tools |
| `build/api-docs/warnings.log` | one line per comment problem, repository-relative |

The script prints the page count and the warning count when it finishes.
`docs/api/Doxyfile` holds the configuration, and a bare `doxygen docs/api/Doxyfile`
from the repository root produces the same pages. Prefer the script: it resolves the
inputs, output directory, warning log and tag file against the repository root rather
than the current directory, and it rewrites warning paths to be repository-relative.

Two options cover the common needs. `--out DIR` writes somewhere else, which is
how a packaging step keeps the reference beside a release. `--check` generates
twice into temporary directories and compares them:

```bash
scripts/dev/generate-api-docs.sh --out /tmp/refrain-api
scripts/dev/generate-api-docs.sh --check
```

`build/api-docs` belongs to the script and is rewritten on every run. Another
directory is accepted only when it is new, empty, or carries the
`.refrain-api-docs` marker an earlier run left; a directory with other content is
reported and left untouched, and the filesystem root, the working directory, the
repository and its top-level directories are refused even when they are empty. A
mistyped `--out` therefore cannot delete a tree the script did not create.

Identical trees from two runs are the reproducibility gate. A difference means
the output carries machine state, such as a timestamp, a path, or an ordering
that depends on the filesystem instead of on the source.

## Scope

Only public headers are parsed, and only as declarations. Implementation files,
test code, `sdk/generated` and the tables under `content/vanilla` are outside
the reference. `EXTRACT_ALL` keeps an undocumented declaration visible with its
signature, because a mod author reading a header needs the name even where no
comment exists yet.

Symbols named `detail`, `detail_*` or `*_detail` are excluded. They are published
so a macro or a recursive template can reach them, and they change without
notice, so listing them would present an implementation as a contract.

The three C headers under `include/refrain` are `contracts/abi.h`,
`mod/entry.h` and `platform/export.h`. Doxygen parses them as C++: that is the
default while `OPTIMIZE_OUTPUT_FOR_C` is off, and `EXTENSION_MAPPING` states it
rather than relying on the default. Doxygen does not define `__cplusplus`, so it
evaluates the `extern "C"` guards in those headers as C. That selects the empty
definition of `REFRAIN_MOD_EXTERN_C` on the page and nothing else: the declaration
set and the page count are identical when the macro is defined, which is the
comparison to make if a mod ABI header ever looks wrong.

No macros are predefined. Every export and ABI macro in these headers is defined
in the header that uses it, so doxygen's own preprocessing already resolves them;
a `PREDEFINED` list naming the export macros was measured against the tree and
produced byte-identical output, so it is left out rather than kept as decoration.

Source browsing and graph images are off. Embedding every header body adds 276
pages and about a third to the artifact, and duplicates content the repository
already serves. Class diagrams need graphviz, and its output is not byte-stable
across releases, which breaks the reproducibility gate. To read diagrams locally,
install graphviz and set `HAVE_DOT = YES` in `docs/api/Doxyfile`; doxygen reads
settings from its configuration file and ignores `TAG=value` arguments, so the
file is the only place a setting changes.

## Warnings

Doxygen reports comment-markup problems in `warnings.log`, and the generator
rewrites each path to be repository-relative. The documentation job treats the
log as a report and does not fail on it: a stricter parser in a new Doxygen
release would otherwise break the build gate for the whole repository. A reported
line is still a defect in a header comment, and the fix belongs in that comment.

`WARN_IF_UNDOCUMENTED` is off because the headers document intent in prose and do
not restate every parameter, so an undocumented member is the normal case here
rather than a finding. `WARN_IF_DOC_ERROR` and `WARN_IF_INCOMPLETE_DOC` are on,
which is what surfaces unbalanced emphasis and a malformed command.

The entries it reports come from `///` comments that hold markup-like text: an
angle-bracket placeholder outside a code span, such as a path written as
`profiles/<name>.toml`; an asterisk pair that spans lines, as in a pointer
parameter in an indented example; or an `&`-prefixed name that reads as an entity.
A placeholder or an entity name is silenced by wrapping it in backticks, an
example block by fencing it as `cpp`, which is also the rendering an API reader
wants; each fix was checked against the form it addresses. The count depends on
how a given Doxygen release reads Markdown: the same tree reports 3 lines on 1.18
and 13 on 1.9.8, so the job summary records the number instead of asserting one.

## Continuous integration

`.github/workflows/api-docs.yml` generates the reference on a push to the default
branch and on every pull request, uploads `build/api-docs` as the `api-docs`
artifact, and writes the page count and the warning count to the job summary. The
job needs no compiler and no Conan cache, so it stays independent of the build
jobs. No generated HTML is committed, and the workflow deploys no page: the
artifact is the published result, and `docs/` guides stay the source of truth for
prose.
