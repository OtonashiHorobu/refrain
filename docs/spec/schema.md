# Schema language specification

The supported RSC and RIDL schema grammar, version rules and diagnostics
are specified below. The conformance examples at the end are machine-checked
against the parser, validator and round-trip oracle, so the text and
implementation cannot drift apart.

## Lexical structure

Whitespace is space, tab, carriage return and line feed. Two comment forms are
ignored: `//` to the end of a line and a `/* ... */` block, which must be
closed. A `///` line comment is a documentation comment; it attaches to the
following declaration, field, enum or flags entry, or method. The lexer strips
the three slashes and one optional following space. Consecutive documentation
lines are joined with a newline, and an empty leading documentation text is
not recorded.

Identifiers match `[A-Za-z_][A-Za-z0-9_]*`. Keywords are identifiers in their
production position; a keyword outside that position is a plain identifier.

Integer literals are decimal digits with an optional leading `-`, or
`0x`/`0X` followed by one or more hexadecimal digits without a sign; the
value must fit a signed 64-bit value, and a hexadecimal prefix with no digits
reports a missing-digit error. A `-` not followed by a digit begins no
literal and is reported as an unexpected character unless it starts `->`.
A numeric literal containing at least one `.<digit>` part is a version or
floating token; its decimal body may carry a leading `-`, and a suffix
immediately following the dotted body consumes the characters `-`, `+`, `.`,
digits and ASCII letters so `1.2.3-rc.1+build` is one token. A bare `.` is a
punctuation token.

String literals are double-quoted. The supported escapes are `\\`, `\"`,
`\n`, `\t` and `\r`. Any other escape, a raw newline or carriage return, or
an unterminated string is a diagnostic.

Punctuation tokens are `{`, `}`, `(`, `)`, `[`, `]`, `<`, `>`, `:`, `::`, `;`,
`,`, `=`, `.`, `->` and the attribute opener `#[`.

## Grammar

The grammar below is expressed in EBNF. A `docs` prefix is not shown on every
production: documentation comments may precede declarations, fields, entries
and methods and are preserved in the syntax tree.

```ebnf
file            = module_decl, version_decl, { item } ;
item            = import_decl | declaration ;
module_decl     = "module", qualified_name, ";" ;
version_decl    = "version", version_token, ";" ;
import_decl     = "import", qualified_name, ";" ;
qualified_name  = identifier, { "::", identifier } ;

declaration     = { attribute }, declaration_body ;
declaration_body =
    struct_decl | record_decl | event_decl | packet_decl
  | enum_decl | flags_decl | handle_decl | callback_decl
  | service_decl | extension_decl ;

struct_decl     = "struct", identifier, "{", { field }, "}", [ ";" ] ;
record_decl     = "record", identifier, "{", { field }, "}", [ ";" ] ;
event_decl      = "event", identifier, "{", { event_member }, "}", [ ";" ] ;
event_member    = field | "dispatch", "=", identifier, ";" ;
packet_decl     = "packet", ( identifier | string ), "=", integer,
                  "{", { field }, "}", [ ";" ] ;

field           = { attribute }, ( rsc_field | ridl_field ) ;
rsc_field       = identifier, ":", type, [ "=", value ], ";" ;
ridl_field      = type, identifier, [ "=", value ], ";" ;
value           = identifier | integer | number | string ;

enum_decl       = "enum", identifier, ":", type,
                  "{", [ entry, { ",", entry }, [ "," ] ], "}", [ ";" ] ;
flags_decl      = "flags", identifier, ":", type,
                  "{", [ entry, { ",", entry }, [ "," ] ], "}", [ ";" ] ;
entry           = identifier, [ "=", integer ] ;

handle_decl     = "handle", "<", identifier, ">", ";" ;
callback_decl   = "callback", identifier, "=", "fn", "(",
                  [ parameter, { ",", parameter } ], ")", [ "->", type ], ";" ;

service_decl    = "service", identifier, ":", number,
                  "{", { service_item }, "}", [ ";" ] ;
service_item    = method | service_metadata ;
extension_decl  = "extension", identifier, ":", number,
                  "{", { extension_item }, "}", [ ";" ] ;
extension_item  = method | extension_metadata ;
method          = { attribute }, "fn", identifier, "(",
                  [ parameter, { ",", parameter } ], ")", [ "->", type ], ";" ;
parameter       = { attribute }, [ "in" | "out" ], type, identifier ;

service_metadata =
    scalar_key, "=", identifier, ";"
  | list_key, "=", "[", [ list_entry, { ",", list_entry }, [ "," ] ], "]", ";" ;
scalar_key      = "side" | "thread" | "composition" | "scope" | "isolatable" ;
list_key        = "provides" | "requires" | "capabilities" | "emits"
                | "consumes" | "extensions" ;
list_entry      = qualified_name | string ;
extension_metadata = ( "extends" | "capability" ), "=", string, ";" ;

type            = qualified_name, [ "<", type, { ",", type }, ">" ] ;
attribute       = "#[", identifier, [ "(", attr_arg, { ",", attr_arg }, ")" ], "]" ;
attr_arg        = value | identifier, "=", value ;
```

Attribute arguments are positional in RSC. RIDL accepts positional arguments
and named `identifier=value` arguments. A trailing comma is accepted in enum,
flags and metadata lists and rejected in attribute argument lists. A
`dispatch` member is recognized in event bodies; a second `dispatch` member
reports a duplicate metadata diagnostic. The `handle` and `callback`
declarations require a trailing semicolon; the block declarations accept an
optional one.

## Field defaults

Field defaults are optional in both dialects. In RSC the validator accepts
only the following forms and reports `expected an integer, boolean or string
default matching the field type` for any other literal kind or type mismatch:

- an integer literal, decimal or hexadecimal, for a primitive integer field
  (`i8` to `i64`, `u8` to `u64`) whose value fits the field type and any
  `#[range]` bounds; a value outside the field type or its declared range
  reports `integer default is outside the field range`;
- the identifier `true` or `false` for a `bool` field;
- a string literal for a `string` field.

One enclosing `optional<...>` wrapper is unwrapped before these checks. Enum
and flags members, named types, composites, floating-point fields and other
primitives do not accept an RSC default. RIDL `struct` fields keep the written
default literal without these type checks. Event fields in RIDL cannot declare
a default value or use `#[default]`; the validator reports `event field
'<name>' cannot have a default value` or `event field '<name>' cannot use
'#[default]'`.

`#[range]` is an RSC-only field attribute. In RIDL it reports `#[range] is only
valid on RSC fields`. On an RSC field it takes exactly two integer arguments
and requires an integer type after unwrapping one `optional<...>`; otherwise
the validator reports `#[range] requires an integer field and two integer
bounds`. Both bounds must fit the field type and the first must not exceed the
second, or the validator reports `#[range] bounds must be ordered and fit the
field type`. A default value must lie within the bounds.

## Dialect matrix

RSC and RIDL share the grammar and semantic model. Each declaration is valid in
one dialect:

| Declaration | RSC | RIDL |
|---|---|---|
| `struct` | yes | yes |
| `enum` | yes | yes |
| `record` | yes | no |
| `packet` | yes | no |
| `flags` | no | yes |
| `handle` | no | yes |
| `callback` | no | yes |
| `event` | no | yes |
| `service` | no | yes |
| `extension` | no | yes |

A declaration outside its dialect produces a diagnostic. In particular,
`record` and `packet` in RIDL report `'<kind>' is only valid in RSC schemas`,
`flags` in RSC reports `'flags' is only valid in RIDL schemas`, `handle`,
`service`, `extension` and `callback` in RSC report `'<kind>' is only valid in
RIDL service contracts`, and `event` in RSC reports `event is a RIDL
declaration`.

## Version rules

Every file begins with a module name and a version. A module name has at
least two `::`-separated segments and its first segment is `refrain`. All
files that declare the same module must use the same dialect and the same
version.

RSC module versions are a single non-negative decimal component without
leading zeros; `0` is valid and `01` is not. A dotted value such as `1.0` is
rejected with `module '<name>' has invalid version '<text>'`.

RIDL module versions are full SemVer 2.0.0 versions of the form
`major.minor.patch` with optional `-prerelease` and `+build` parts. A malformed
version reports `expected a full SemVer 2.0.0 version major.minor.patch (...)`
after the module name. Prerelease and build metadata are accepted on RIDL
module declarations.

Service and extension versions are full SemVer 2.0.0 versions. Published
contract versions must be releases: a prerelease identifier is rejected with
`published contracts must declare a release version`, while build metadata is
accepted and ignored for ABI constants. An extension version whose major or
minor component exceeds `65535` is rejected with `cannot be encoded in the
extension query` because the extension query packs major and minor into
16-bit fields.

A service `requires` list entry has the form `<service_id><op><semver>` with
`op` one of `>=`, `^`, `~` and `=`, and a full SemVer 2.0.0 version. The
service id must be non-empty and contain no whitespace and no `<` or `>`
character. The earliest supported operator in the entry separates the id from
the version; an entry without an operator reports `expected
'<service_id><op><semver>'`. Attributes and metadata use the values enumerated
by the grammar; for example `isolatable` accepts only `true` or `false`, and
`#[schedule]` names `interval` and optional `phase` (`pre_tick` or
`post_tick`).

## Diagnostics and limits

A diagnostic is formatted as `<file>:<line>:<column>: error: <message>`, with
one-based line and column numbers. The diagnostic store keeps at most 256
entries and counts overflow entries as dropped. Formatting prints at most the
first 24 retained entries, followed by `... and N more error(s)` when the total
exceeds 24, where `N` includes dropped entries.

Parsing returns no syntax tree when it adds any diagnostic. Semantic analysis
returns no compiled model when it adds any diagnostic. Recovery after a
recoverable syntax error skips to the next declaration boundary so later
diagnostics can be reported in the same run.

Type nesting is bounded at 64 recursive type nodes on one path. The parser
checks the depth on entry before consuming a type token: 63 wrapper generic
types around a leaf type are accepted, and a 64th wrapper reports `type nesting
exceeds the maximum depth of 64`. The fuzz target and corpus include
malformed, truncated and deeply nested inputs.

## Conformance examples

Each annotation names the dialect, whether the parser and validator accept or
reject the block, and, for rejection, a diagnostic substring. The schema test
suite extracts every annotated block, compiles accepted examples with no
diagnostics, checks the round-trip oracle and requires rejected examples to
fail with the named diagnostic.

Accepted RIDL contract covering handles, enums, flags, structs, callbacks,
events, extensions and services:

<!-- schema-example dialect=ridl expect=accept -->
```ridl
module refrain::spec::contracts;
version 1.2.3-rc.1+spec;

handle<compiled>;

enum status : u32 {
    ready = 1,
    busy = 2,
}

flags options : u32 {
    fast,
    safe = 0x8,
}

struct payload {
    u32 count = 0;
    string label = "none";
    handle<compiled> handle_value;
}

struct encoded {
    u32 size;
}

enum error_code : u32 {
    failed = 1,
}

callback visitor = fn(in u32 item) -> void;

#[batch]
event tick {
    dispatch = parallel;
    slice<u32> values;
}

extension codec : 1.0.0+spec {
    extends = "refrain:spec.worker";
    capability = "codec";
    fn encode(in payload value, out encoded output);
}

service worker : 2.3.4+spec {
    side = server;
    thread = worker;
    composition = chain;
    scope = per_world;
    isolatable = false;
    provides = ["refrain:spec.worker"];
    requires = ["refrain:core>=1.0.0"];
    capabilities = ["codec"];
    extensions = [codec];
    emits = [tick];
    consumes = [refrain::core];

    #[schedule(interval = 2, phase = pre_tick)]
    fn step() -> void;

    fn read(in payload value, out encoded output) -> result<u32, error_code>;
}
```

Accepted RSC data module covering structs, enums and records:

<!-- schema-example dialect=rsc expect=accept -->
```rsc
module refrain::spec::data;
version 2;

enum status : u32 {
    ready = 1,
    busy = 2,
}

struct item {
    state: status;
    #[range(-10, 20)] offset: i32 = -5;
    count: u32 = 0x8;
    name: string = "none";
    enabled: bool = false;
}

record row {
    state: status;
    count: u32 = 0;
}
```

Accepted RSC protocol packet module:

<!-- schema-example dialect=rsc expect=accept -->
```rsc
module refrain::protocol::v1::play::clientbound;
version 1;

packet keep_alive = 4 {
    id: i64;
}
```

Rejected RIDL module name outside the refrain root:

<!-- schema-example dialect=ridl expect=reject diagnostic="must be rooted at 'refrain'" -->
```ridl
module sample::contracts;
version 1.0.0;
```

Rejected RIDL module version missing the patch component:

<!-- schema-example dialect=ridl expect=reject diagnostic="expected a full SemVer 2.0.0 version" -->
```ridl
module refrain::spec;
version 1.0;
```

Rejected RIDL service prerelease version:

<!-- schema-example dialect=ridl expect=reject diagnostic="published contracts must declare a release version" -->
```ridl
module refrain::spec::contracts;
version 1.0.0;

service worker : 1.0.0-rc.1 {
    provides = ["refrain:spec.worker"];
    fn step() -> void;
}
```

Rejected RIDL extension version outside the extension query range:

<!-- schema-example dialect=ridl expect=reject diagnostic="cannot be encoded in the extension query" -->
```ridl
module refrain::spec::contracts;
version 1.0.0;

extension codec : 65536.0.0 {
    extends = "refrain:spec.worker";
    capability = "codec";
    fn encode(out encoded output);
}
```

Rejected RIDL requires entry with an unsupported operator:

<!-- schema-example dialect=ridl expect=reject diagnostic="expected '<service_id><op><semver>'" -->
```ridl
module refrain::spec::contracts;
version 1.0.0;

service worker : 1.0.0 {
    provides = ["refrain:spec.worker"];
    requires = ["refrain:core>1.0.0"];
    fn step() -> void;
}
```

Rejected RIDL event with duplicate dispatch metadata:

<!-- schema-example dialect=ridl expect=reject diagnostic="duplicate event metadata 'dispatch'" -->
```ridl
module refrain::spec::contracts;
version 1.0.0;

event tick {
    dispatch = parallel;
    dispatch = emit;
    u32 value;
}
```

Rejected RIDL service isolatable metadata:

<!-- schema-example dialect=ridl expect=reject diagnostic="invalid isolatable value 'maybe'" -->
```ridl
module refrain::spec::contracts;
version 1.0.0;

service worker : 1.0.0 {
    isolatable = maybe;
    provides = ["refrain:spec.worker"];
    fn step() -> void;
}
```

Rejected RIDL type nested past the depth limit:

<!-- schema-example dialect=ridl expect=reject diagnostic="type nesting exceeds the maximum depth of 64" -->
```ridl
module refrain::spec::contracts;
version 1.0.0;

struct deep {
    array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<array<u32>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>>> value;
}
```

Rejected RSC module version with a dot:

<!-- schema-example dialect=rsc expect=reject diagnostic="has invalid version '1.0'" -->
```rsc
module refrain::spec::data;
version 1.0;
```

Rejected RSC string escape:

<!-- schema-example dialect=rsc expect=reject diagnostic="invalid escape sequence" -->
```rsc
module refrain::spec::data;
version 2;

struct bad {
    name: string = "bad\q";
}
```

Rejected RSC enum underlying type:

<!-- schema-example dialect=rsc expect=reject diagnostic="enum/flags underlying type must be an integer type, got 'string'" -->
```rsc
module refrain::spec::data;
version 2;

enum bad : string {
    one = 1,
}
```

Rejected RSC enum default value:

<!-- schema-example dialect=rsc expect=reject diagnostic="expected an integer, boolean or string default matching the field type" -->
```rsc
module refrain::spec::data;
version 2;

enum status : u32 {
    ready = 1,
}

struct item {
    state: status = ready;
}
```

Rejected RSC string default for an integer field:

<!-- schema-example dialect=rsc expect=reject diagnostic="expected an integer, boolean or string default matching the field type" -->
```rsc
module refrain::spec::data;
version 2;

struct item {
    count: u32 = "5";
}
```

Rejected RSC range with unordered bounds:

<!-- schema-example dialect=rsc expect=reject diagnostic="#[range] bounds must be ordered and fit the field type" -->
```rsc
module refrain::spec::data;
version 2;

struct item {
    #[range(8, 1)] credits: u32;
}
```

Rejected RSC default outside its declared range:

<!-- schema-example dialect=rsc expect=reject diagnostic="integer default is outside the field range" -->
```rsc
module refrain::spec::data;
version 2;

struct item {
    #[range(1, 8)] credits: u32 = 9;
}
```

Rejected RIDL range attribute:

<!-- schema-example dialect=ridl expect=reject diagnostic="#[range] is only valid on RSC fields" -->
```ridl
module refrain::spec::contracts;
version 1.0.0;

struct item {
    #[range(1, 8)] u32 credits;
}
```
