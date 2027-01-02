# Schema compiler

Refrain describes its data and contracts in two schema languages. RSC describes
data layouts and registry content; RIDL describes service contracts. The
`refrain-tools schema gen` command compiles both into headers under
`sdk/generated/`.

## Sources

| Language | Location | Purpose |
|---|---|---|
| RSC | `schema/` | data structs, enums, packets, records, handles |
| RIDL | `sdk/idl/` | service contracts, events, method metadata |

Both dialects share a parser and a semantic analyzer. A file starts with a
module, a version and imports:

```ridl
module refrain::services::world;
version 1.0.0;

import refrain::core;
```

## Declarations

| Declaration | Meaning |
|---|---|
| `struct` | value type with a fixed layout |
| `enum` | unsigned integer with named values |
| `flags` | bit set over an unsigned integer |
| `record` | data record with a stable identity |
| `packet` | protocol message with an explicit identifier |
| `handle` | opaque typed handle |
| `event` | transient in-process notification |
| `callback` | C function pointer type for method parameters |
| `service` | contract with methods and composition metadata |
| `extension` | optional provider capability attached to one service |

Fields use scalar types (`i8`–`i64`, `u8`–`u64`, `bool`, `f32`, `f64`), or
`string`, `bytes`, `array<T>`, `slice<T>`, `result<T, E>` and handles. A field
inherits a default `struct_size` prologue in generated ABI structs.
`opaque_ptr` and `mut_bytes` are RIDL-only contract primitives: `opaque_ptr`
is a 64-bit `void *` used for opaque provider tables/references, and
`mut_bytes` is a writable byte span (`refrain_mut_bytes`) used for host-owned
allocations. Both are rejected in RSC data schemas.

A `string` field becomes a `refrain_str`, a borrowed view valid for the
duration of the call. A provider that fills an output struct keeps the backing
storage alive across the call and the caller copies the value out before it
returns, so no provider-allocated memory has to cross the boundary or be freed
by the consumer. The `refrain:world` level projection uses this for
`level_name`.

A service block declares its version, side, thread affinity, composition mode,
provided and required services, and capabilities. Composition modes are
`exclusive` (the default), `instanced`, `chain` and `sealed`.
A `sealed` service is a process-owned host runtime API: the host bootstrap
registers its only provider, and a gamepack or mod cannot select or replace it
(for example `refrain:host.core`).

A service block may also declare its binding scope and isolation flag:

```ridl
service world : 1.3.0 {
    side = server;
    thread = sim;
    scope = per_world;
    provides = [ "refrain:world" ];
    requires = [ "refrain:core>=1.0.0" ];
    capabilities = [ "block-access" ];
}
```

`scope` is `global` (the default), `instanced`, `per_world` or `per_session`.
`global` and `instanced` bindings resolve on the server scope and are inherited
by every child scope; a `per_world` binding lives only in a world scope and a
`per_session` binding only in a session scope. The resolver rejects a scoped
binding, resolution or isolation outside its scope with `permission_denied`
before any registry lookup. `isolatable = false` marks a service that a scope
may never isolate with `isolate()` (the host-owned runtime APIs); the default
is `true`. The generator emits both attributes into the C ABI (`_SCOPE`,
`_ISOLATABLE`), the C++ contract metadata and the `contracts` table in
`sdk/generated/cpp/refrain/metadata.hpp`, which the composition scope reads as
its contract catalog.

The generator also emits `metadata::schema_sources`, mapping each
repository-relative schema resource path (`schema/...` or `idl/...`) to the
generated types declared in that file. A manifest submod `config` reference is
a generated type id, a schema resource path that declares exactly one type, or
`path#<type-id>` selecting one declaration of a multi-type schema file. The
built-in server submods declare their configuration schemas in
`schema/server/submods.rsc`, one table type per submod.

```ridl
service world : 1.0.0 {
    side = server;
    thread = sim;
    provides = [ "refrain:world" ];
    requires = [ "refrain:core>=1.0.0" ];
    capabilities = [ "block-access" ];

    #[thread(sim)] #[can_fail]
    fn block_at(in block_pos pos) -> u32;
}
```

A `callback` declaration defines a C function pointer type
(`callback job_callback = fn(opaque_ptr userdata) -> void;`). Callbacks are
method parameters only; their parameters are limited to numeric primitives and
`opaque_ptr`, and they return `void`, so the C and C++ function pointer
spellings stay ABI-identical.

Methods may carry attributes such as `#[thread(sim)]`, `#[can_fail]`,
`#[borrow]`, `#[owned]`, `#[caller_provided]` and `#[hot_path]`. A method
annotated `#[schedule(interval=N, phase=pre_tick|post_tick)]` must take no
parameters and return `void` or `result<void, E>`; the generator emits a
descriptor table that the host scheduler runs on the tick grid.

An error enumeration carries `#[error_domain(...)]` to bind its values to a
segmented contract error code. The attribute is valid only on a RIDL `u32`
enum, and every entry status must be in `1..65535`. It requires unique named
arguments `id` and `fallback`: `id` is the contract segment in `2..32767` and
must be unique across all contracts, and `fallback` names one of the enum
entries. Every other argument maps a source error name to an enum entry: the
source is either a kernel error name from `invalid_argument` through
`limit_exceeded` or an `auth_<reason>` name for the eight authentication
reasons. Each target value must name an enum entry, and providing any
`auth_<reason>` alias requires mapping all eight authentication reasons. An
enum entry whose name matches a kernel error name automatically maps that
kernel error to itself unless an explicit alias overrides it; any unmapped
kernel error, including `unknown`, maps to `fallback`. The generated domain
exposes the segment, entry table, fallback, alias table, `code`, `status`,
`alias_code`, `failure` and `from_status` helpers, and compares an error value
against an enum value by the segment and local status.

Events are declared at module scope. Their fields are limited to scalars,
`string`, `bytes` and `slice<scalar>`. An event annotated `#[batch]` carries
exactly one `slice<scalar>` field. The generator emits a deterministic layout,
a stable string id and a trait specialization used for compile-time checks.

An event body may declare its dispatch mode as metadata:

```ridl
event permission_check {
    dispatch = decide;
    u64 source_key;
    string node;
}
```

The mode is `emit` (the default), `decide`, `around`, `pipeline` or
`parallel`, and is orthogonal to `#[batch]` and `#[cancellable]`:

| Mode | Listener signature | Semantics |
|---|---|---|
| `emit` | `status(const Event &)` | every listener runs in order; failures aggregate in listener order |
| `decide` | `result<event_decision>(const Event &)` | the first non-empty decision wins; remaining listeners do not run |
| `around` | `status(Event &, next_fn)` | middleware around `next`; not calling `next` short-circuits; nesting is capped (default 16) |
| `pipeline` | `result<Event>(const Event &)` | each listener receives the previous value and returns the next; the final value is returned |
| `parallel` | `status(const Event &)` | read-only listeners run on the job pool; results merge in listener order |

Listeners are ordered by priority descending, then by the registration key
`(submod_id, declaration_index)` ascending. A listener added during a dispatch
receives the next dispatch; a listener removed during a dispatch is skipped
immediately. Dispatch never throws across the boundary: listener exceptions
become error values and failures aggregate in order. The default listener
budget is 1024 per dispatch (`typed_bus::set_max_listeners_per_dispatch`) and
the default `around` depth is 16 (`set_max_around_depth`).

The generator emits each event's declared mode into the C ABI
(`_DISPATCH` as a `REFRAIN_EVENT_DISPATCH_*` code and `_DISPATCH_NAME`), the
C++ `event_traits<T>::dispatch` / `dispatch_code` / `dispatch_name` fields, and
five `event_dispatch` functions (`emit`, `decide`, `around`, `pipeline`,
`parallel`) constrained to the declared mode, so calling the wrong mode's
function does not compile. The generated `sdk/generated/event_catalog.txt` and
the `events` table in `sdk/generated/cpp/refrain/metadata.hpp` list every event
with its mode; the host kernel's `event_subscribe_mode` and
`event_publish_mode` entries validate the requested mode against that catalog.

The module C header also carries the payload struct a subscriber casts to, its
`_SIZE`, and a stable `_TYPE` that the host kernel's `event_subscribe` accepts;
the existing `_ID` stays for the C++ side. A payload is a borrowed notification
value: it is valid for the duration of the callback and carries no
`struct_size` of its own, because it is never filled in by the caller. A
publisher converts field by field, since a C++ `string_view` is not laid out
like the C `refrain_str` it becomes.

## Extensions

An `extension` declares an optional capability that providers may attach to a
base service without changing the service's existing method slots:

```ridl
extension chunk_codec : 1.0.0 {
    extends = "refrain:net.protocol";
    capability = "chunk-codec";

    #[thread(worker)] #[can_fail]
    fn encode_chunk(in chunk_view chunk, out chunk_buffer encoded)
        -> result<void, protocol_error>;
}

service net_protocol : 1.1.0 {
    extensions = [ chunk_codec ];
    // existing methods remain unchanged
}
```

`extends` names the parent service by one of its `provides` entries;
`capability` is a lowercase label (`[a-z0-9]` followed by `[a-z0-9._-]`, at
most 64 characters). An extension body accepts `fn` methods with the same
parameter, return and `result<T, E>` rules as service methods. `#[schedule]`
is rejected on extension methods: extension vtables have no tick table.

The stable extension id is derived deterministically as
`<extends>/<name>`; the example above is
`refrain:net.protocol/chunk_codec`. The id is emitted as a C macro, a C++
constant and reflection metadata. Extension declarations must be listed by
their parent service's `extensions` list; a service may list an extension from
an imported module. Duplicate extension ids and duplicate entries in one
service's list are errors.

Extension versions are full SemVer 2.0.0 release versions (like service
versions). Their major and minor components must fit 16 bits because the query
slot packs the requested minimum as `(major << 16) | minor`. A provider is
compatible when its major equals the requested major and its minor is at least
the requested minor; patch is informational. A newer provider minor is
accepted, a different major or an older minor returns
`REFRAIN_EXTENSION_VERSION_MISMATCH`.

### Generated ABI

A service that declares `extensions` appends one slot to its vtable, after the
contract method slots:

```c
refrain_status (*query_extension)(void *self, refrain_str id,
                                  uint32_t min_version,
                                  refrain_extension_ref *out);
```

The same header defines `refrain_extension_ref` (a `struct_size` prologue,
the provider version, the stable id, and type-erased `vtable`/`self` pointers)
together with `REFRAIN_EXTENSION_VERSION(major, minor)` and the status codes
`REFRAIN_EXTENSION_NOT_FOUND`, `REFRAIN_EXTENSION_VERSION_MISMATCH` and
`REFRAIN_EXTENSION_INVALID`. Each declared extension also gets a C vtable
(`<prefix>_vtable` with a leading `uint32_t struct_size`) and metadata macros
for its id, version, capability and parent. The host initialises
`ref->struct_size` before calling `query_extension`; a producer that returns a
different reference size, a mismatched id, an incompatible version or an
undersized extension vtable is rejected as malformed.

### Provider registration

The generated C++ header contains id-keyed registration helpers. A provider
builds one binding per extension and forwards the query slot; dispatch,
version comparison and struct-size validation are generated:

```cpp
const net_protocol::chunk_codec::vtable codec_table{
    REFRAIN_SERVICES_NET_PROTOCOL_CHUNK_CODEC_VTABLE_SIZE, &encode_chunk};

const net_protocol::extension_binding bindings[] = {
    net_protocol::make_extension_binding<net_protocol::chunk_codec>(
        codec_table, codec_state),
};

struct my_provider {
    net_protocol::extension_registry extensions{std::span{bindings}};
    // base provider state
};

my_provider state;
refrain_services_net_protocol_vtable vtable{};
// fill struct_size, the ABI version words and the service method slots
vtable.query_extension =
    &net_protocol::query_extension<my_provider>;
const net_protocol::provider service{vtable, &state};
```

Extensions are owned by the base provider: their bindings, vtables and
`self` pointers must stay valid for the provider's lifetime, and there is no
independent unload. A missing extension returns `not_found`; a version that
cannot satisfy the request returns `version_mismatch`; a malformed or
undersized reference fails closed with `invalid_argument`. The typed binding
performs these checks once:

```cpp
const auto codec = service.extension<net_protocol::chunk_codec>();
if (codec) {
    refrain::core::chunk_buffer buffer{};
    const auto encoded = codec->encode_chunk(view, buffer);
    // ...
}
```

`extension<T>()` checks the id, version, reference size and vtable size at
binding time; subsequent calls dispatch directly through the extension vtable.
The wrapper works with `-fno-rtti`.

### Compatibility

Services without an `extensions` list keep their exact previous vtable layout
and generated output, apart from the schema hash in the banner. Adding an
extension point appends the query slot: bump the service's minor version and
rebuild providers. Providers built against the older vtable are rejected
before the slot is called because their `struct_size` is too small.

## Generation

```bash
build/Release/bin/refrain-tools schema gen
build/Release/bin/refrain-tools schema gen --check
```

Generation writes C ABI headers under `sdk/generated/c/`, C++ wrappers under
`sdk/generated/cpp/`, reflection metadata in
`sdk/generated/cpp/refrain/reflection.hpp`, runtime schema metadata in
`sdk/generated/cpp/refrain/metadata.hpp`, and Rust bindings for the sealed host
contracts in `sdk/generated/rust/refrain_host.rs`. Every file records the schema hash
of the inputs. `--check` regenerates into a temporary directory and fails when
the committed output differs.

Generated files are not edited by hand. Change the schema or the emitter in
`tools/schema/`, then regenerate.

## Versioning

Contracts and mod manifests carry real versions. A service contract and a mod
manifest follow SemVer 2.0.0: a breaking change bumps the major, an added
vtable slot or an appended struct field bumps the minor, and a fix bumps the
patch. A version never decreases, and a released number is never reused for
different content.

Every service contract is listed once in the version record below. The
contract identity is each `provides` entry on the service declaration, the
contract version is that service declaration's version (separate from the
module `version` at the top of the file), and an omitted `composition` means
`exclusive`. A module that declares no service, such as the shared
primitives, has no contract row. Each contract has exactly one row with the
same version and composition as its service declaration.

Changing the dispatch mode of an existing event is a breaking contract change:
the generator compares the event catalog being written with the committed
catalog and refuses a mode change until the declaring module's major version
advances. Adding a new event, including with a non-emit mode, is additive and
does not require a major bump.

Host-owned service tables grow additively at the end of the vtable and bump
the minor version. A consumer checks that the supplied `struct_size` is at
least the size of the table it needs, so future additive slots stay
compatible; a mod built against an older table that compared the exact size
has to be rebuilt when a slot is appended (`refrain:host.kernel` 1.1.0 appends
the mode-aware event entries).

New services also start at `1.0.0`. The emitted ABI major is the contract
major. Every provider table starts with the 4 x `uint32_t` ABI header
(`struct_size`, `abi_major`, `abi_minor`, `abi_patch`), and a provider must
declare the major it was built against: the host verifies the declaration
against the header before it dispatches the table, and an undeclared (zero)
major or a mismatch is refused. There is no unchecked provider table.

An additive method appends one slot to the vtable and bumps the service minor
version: `refrain:world` moved from `1.0.0` to `1.1.0` when it gained the
read-only `level()` projection, and to `1.2.0` when it gained the storage
compression settings, while every existing slot kept its offset.
`refrain:world` 1.4.0 appends the chunk payload, block-key registry, ticket and
residency, snapshot lifecycle, maintenance, gameplay and spawn persistence,
seed and item-rule calls, lightweight chunk revision and dirty queries, deferred snapshot
capture/encoding/release calls, clock-state persistence and block-light
rule installation. `refrain:world` 1.5.0 appends the clock and weather
projection and mutation calls (`clock_state`, `set_clock_ticks`,
`add_clock_ticks`, `set_clock_paused`, `set_weather`) after the chunk-dirty
query. `refrain:sim`
moved from `1.0.0` to `1.1.0` when it gained the player projection and the
connection-addressed player calls, and to `1.2.0` when it gained player state,
inventory, damage and respawn calls plus seed and simulation settings,
item-rule and block-light delivery, client-driven and dead projection fields,
and movement-report validation. `refrain:sim` 1.3.0 appends
`player_by_entity`, `set_player_food`, `add_player_experience`, `entity_count`,
`entity_at`, `take_block_edits`, `take_light_changes` and the optional
`set_event_listener` callback; `player_info` appends the food, saturation,
experience, last-attacker, last-damage and selected-slot fields, and
`entity_info`, `light_section_change`, `block_edit_batch` and
`light_change_batch` carry the new projections and streams.
`refrain:storage` moved to `1.1.0` when it gained the optional
`write_chunk_level` slot appended after `is_open`. `refrain:world` 1.6.0
appends the `capabilities()` query and the `aggregate` field of `world_config`;
`refrain:sim` 1.4.0 appends `capabilities()` and the optional
`acquire_aggregate()`; `refrain:storage` 2.0.0 appends `capabilities()` and the
optional `resolve_store()`, and replaces the `store` pointer of `storage_handle`
with a provider-minted `store_token`. The three carry the in-process
reachability of a provider's state in the contract instead of an out-of-band
registry: `capabilities()` reports whether the provider can name its own
object, and `resolve_store`/`acquire_aggregate` return that object together
with a layout stamp that a consumer must match before using it. A provider
whose state is private or out of process leaves those slots empty and is
reached only through marshalled calls on its table. The `store` pointer became a
token because a bare pointer in a handle cannot be validated: the provider now
refuses a recycled or forged handle with `not_found` rather than dereferencing
it, and a handle stops resolving the moment its `close_world` returns. Because
that field changed meaning, the service took a major bump and `refrain:world`
requires `refrain:storage>=2.0.0`.
The table records its full length in `struct_size`, so a consumer can reject a
provider built against the older layout with a version error before
dispatching the new slot.

A bulk read whose records carry borrowed strings is expressed as a count plus
an indexed accessor, not as a packed buffer or a per-record provider callback.
A packed buffer needs either a size the consumer guesses or an allocation the
provider owns, and it still needs a second layout for the strings; a callback
puts provider code on the runtime's stack for a read the runtime already
batches once per tick. `refrain:sim` 1.1.0 exposes the player table that way:
`player_count()` plus `player_at(index)`, enumerated in ascending entity id
order, which is the order the state hash covers. Each record's name and profile
uuid are borrowed for the call, exactly like the level projection's level name.

A configuration struct grows the same way: `refrain:runtime` 2.1.0 appends the
host configuration directory to `runtime_config` so the provider can read the
mod management policy and its hot lifecycle gates, and the struct-size prologue
rejects a provider built against the older layout before its `run` is called.
`refrain:mod.loader` moved from `1.1.0` to `1.2.0` when
`mod_loader_capabilities` appended `provider`, the mod package that provides
the loader. A host-owned loader built against the older layout keeps working
because the table records its struct size and the field defaults to empty,
while a package-provided loader must report the mod that registered it.

An appended slot may be optional: a provider that does not implement the
operation leaves the slot empty (a null function pointer), which declares that
the operation does not apply to it. The consumer decides what absence means.
The runtime cannot boot without the level projection and refuses a composition
that does not answer it, while a provider that stores no zstd data simply has
no compression settings to configure, so the runtime reports the skipped
setting and continues. An error returned through a non-empty slot is a real
failure, never a way to say the operation does not apply.

The ABI major version must match between a provider and its consumer and only
changes for an incompatible layout or calling change; the minor and patch carry
additive and compatible evolution. Sealed host contracts follow the same rule.
`refrain:host.core` moved from `1.0.0` to `1.1.0` when it gained the
generation-stamped provider handle: `provider_handle` appends a struct,
`query_service_handle` and `validate_handle` append vtable slots, and
`host_error` appends `stale`. Every existing slot, field and enum value keeps
its offset or number, so a provider built against `1.0.0` keeps its `version`,
`log` and registry calls; a consumer that needs the new path checks the table's
`struct_size` and minor. The sealed host tables themselves stay process-lifetime:
a sealed handle carries generation zero and never needs validation, and only an
ordinary service returns a replaceable generation.

On-disk formats keep a monotonic integer format version. A breaking layout
change bumps it and either migrates older data or refuses it with the supported
versions named. The schema hash identifies the build; it is not a version.

The RWF chunk record evolves by appending fields at the end of its field set.
An absent field decodes to a conservative default, so a record written before
the field existed stays readable without a version bump; the field-set version
moves only when an older record cannot be read as the current layout. The
light-correct flag and the light-table fingerprint were added that way: a record
without the flag reads as "light not correct", and a record without the
fingerprint reads as "unknown table", so the loader relights the column instead
of trusting arrays the record does not describe or arrays another content
version produced.

### Version record

| Contract | Version | Composition |
|---|---|---|
| `refrain:data.packs` | 1.1.0 | exclusive |
| `refrain:mod.loader` | 1.4.0 | instanced |
| `refrain:script.host` | 1.3.0 | sealed |
| `refrain:net.protocol` | 2.3.0 | instanced |
| `refrain:net.session` | 1.2.0 | exclusive |
| `refrain:net.translator` | 1.1.0 | exclusive |
| `refrain:permissions` | 1.1.0 | chain |
| `refrain:runtime` | 2.2.0 | exclusive |
| `refrain:session.lifecycle` | 1.1.0 | instanced |
| `refrain:session.status` | 1.1.0 | instanced |
| `refrain:session.tab` | 1.1.0 | instanced |
| `refrain:sim` | 1.5.0 | exclusive |
| `refrain:storage` | 2.1.0 | exclusive |
| `refrain:transport` | 1.3.0 | instanced |
| `refrain:worldgen` | 1.1.0 | exclusive |
| `refrain:world.migration` | 1.1.0 | exclusive |
| `refrain:world` | 1.7.0 | exclusive |
| `refrain:host.core` | 1.4.0 | sealed |
| `refrain:host.kernel` | 1.3.0 | sealed |
| `refrain:host.metadata` | 1.2.0 | sealed |
| `refrain:host.platform` | 1.2.0 | sealed |

`refrain:data.packs` is deprecated as a runtime dependency. The first-party
server reads its configured data roots directly and does not resolve the
service; the contract remains published for out-of-tree providers, and new
in-tree code must not call it.

The shared primitives module `refrain:core` is at 1.1.0; it declares no
service, so it has no composition mode.

`refrain:permissions` is the first contract with `composition = chain`. Its
gamepack binding names a `base` provider (the built-in default resolver) and may
name `wrappers`; the wrappers are consulted before the base and answer
`not_handled` for the nodes they do not own, so a deployment can extend the
policy without replacing the base. A wrapper is registered as a candidate just
like a chain link, and the base is the active default instance.

`refrain:mod.loader` is the loader contract: one provider instance per loader
id, addressed by the instance name. It started at `1.0.0` because no earlier
service described loader execution and moved to `1.1.0` when it gained the
explicit uninstall reason and staged-reload semantics; the existing slots keep
their offsets. Its capabilities struct
starts with `struct_size`, and its error enum starts at one so a failed
`validate`/`load`/`unload`/`reload` never collides with `REFRAIN_STATUS_OK`.
The unload semantics enum is `u8` because it is a small closed set carried in
the fixed capabilities struct.

`refrain:script.host` is the execution counterpart of the loader contract: the
host bootstrap registers one sealed instance that invokes an exported guest
callback by its instance handle, under per-call instruction and wall-clock
budgets, and quarantines an instance whose call traps. The call request names
the loader that owns the handle, because instance handles are loader-local;
version 1.1.0 appended that field to `script_call_request` and a script host
refuses a request naming a loader it does not serve. It is a separate service
because loading and calling evolve independently: the loader contract describes
composition-time lifecycle (`validate`, `load`, `unload`, `reload`) that every
loader implements, while guest execution exists only for sandboxed script
runtimes and adds its own budgets, error codes and quarantine state. Its
`script_error` enum starts at one like the loader's, and it owns no provider
table or handle beyond the loader's own instance handle. A callback name is a
bounded identifier and the argument payload is a bounded byte view, so the
contract cannot carry a host handle or a vtable across the boundary. Appending
imports or callbacks to the guest surface bumps the script host's minor version;
changing the call method or its request layout bumps the major version.

### Contract version checks

`tools/check_contract_versions.py` is the executable version policy. It
validates the version of every RIDL module and mod manifest against SemVer
2.0.0, requires every service contract to start at major one, and with
`--check-docs` compares the service declarations in `sdk/idl` with the version
record above. A missing row, duplicate row, malformed version, wrong
composition or version difference fails the check. Each failure reports the
RIDL path and declared version together with the `docs/schema.md` row and its
version. `--self-test` runs the negative fixtures for these cases and the
history cases below without touching the checkout. `scripts/ci.sh --offline
--policy-only` runs the docs check and the self-tests without a build or
network access.

With `--base-ref <ref>`, the checker reads every RIDL file under `sdk/idl` and
`docs/schema.md` from the git objects at `<ref>`, not from a working tree, and
compares that snapshot with the current tree. A changed service contract must
bump its service version: keeping the old version fails even when the docs row
matches, and a lower version fails. A new contract must add exactly one docs
row and is classified `added`; a removed contract must remove its docs row and
is classified `removed`. Every service contract version must be a release
SemVer at least `1.0.0` without a prerelease suffix. The module version and the
service contract version are separate declarations and are both checked; any
byte change to a RIDL file that declares a service contract counts as a change
to that contract for the base comparison.

The semantic classification comes from commit trailers in `<ref>..HEAD`. A
changed contract declares exactly one class in a `Contract-Change` trailer in
the final trailer block of a commit:

    Contract-Change: <contract-id> <fix|additive|breaking|added|removed>

The class fixes the required next version: `fix` increments the patch
(`1.2.3` to `1.2.4`), `additive` increments the minor and resets the patch
(`1.2.3` to `1.3.0`), and `breaking` increments the major and resets the minor
and patch (`1.2.3` to `2.0.0`). `added` applies only to a contract absent from
the base snapshot, and `removed` applies only to a contract present there and
absent from the current tree. A missing trailer, conflicting classes or a
version that does not match the class fails the check; a trailer naming an
unchanged or unknown contract also fails. The pull-request and merge-group
workflow runs pass the base commit to `--base-ref`; local runs use the same
flag.

Contributors update the service version in the RIDL file and the matching row
in the version record, then add the trailer together with the sign-off in the
commit message. For a single contract:

    git commit -s \
      -m "feat(net): add capability query" \
      -m "Contract-Change: refrain:net.protocol additive"

Put all `Contract-Change` lines for one commit in the same final trailer block
so `git log` reads every class; independent `-m` paragraphs would leave earlier
lines outside that block. Then run the checker locally before pushing:

    python3 tools/check_contract_versions.py --check-docs
    python3 tools/check_contract_versions.py --check-docs --base-ref origin/main

## See also

- [Schema language specification](spec/schema.md) for the grammar, version
  rules, diagnostics and conformance examples.
- [Architecture](architecture.md) for the layer boundaries and the contract
  model these generated headers implement.
- [Mods and gamepacks](modding.md) for how a provider implements a service and
  is selected by a gamepack.
