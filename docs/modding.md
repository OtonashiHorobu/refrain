# Mods and gamepacks

Refrain composes a server from mods. A mod owns content, data, scripts or a
service provider. A gamepack selects one provider per service, lists the mods
to load and fixes the composition for a world.

## Mod layout

```text
mods/<id>/
    manifest.toml
    data/       optional datapack resources
    assets/     optional client assets
    scripts/    optional scripts
    lib/        optional native entry libraries, by platform triple
    src/        optional C++ sources linked into the server
```

The directory name must equal the manifest `id`. A directory without a manifest
fails `refrain-tools mods check`; loose files are ignored.

This tree is a *source* layout: `refrain-tools mods pack` turns it into an
`.rfmod` package, and only an installed package can load at runtime. Dropping a
directory under an instance's `mods/` is not a load path (see
[Installing mods](#installing-mods)).

## Manifest

```toml
[mod]
id = "example.content"
version = "1.0.0"
abi = "1"
side = "both"
host_api = "1.0.0"          # optional: required host runtime API
host_capabilities = ["log"] # optional: required host capabilities

[meta]
display_name = "Example content"
description = "Example datapack resources."
license = "MIT"

[provides]
services = ["example:content"]

[requires]
"refrain.core" = "^1.0.0"

[entry]
loader = "native"
native = "lib/x86_64-linux/libexample.so"
```

`[mod]` carries the identity, a SemVer 2.0.0 version, the integer ABI major and
the side (`server`, `client` or `both`). It may also declare `host_api` (a full
SemVer version of the host runtime API the mod requires) and
`host_capabilities` (host runtime capability names such as `log` or `config`);
the loader rejects a major mismatch, a newer minor or an unknown capability
before any mod code runs. `[meta]` is display metadata and never
affects composition. `[provides]` lists service keys. `[requires]` maps mod ids
to version ranges; ranges support `=`, `>`, `>=`, `<`, `<=`, `^`, `~`, space for
conjunction and `||` for alternation. `[optional_requires]` marks dependencies
that may be absent. A service id with a namespace other than
`refrain` is a custom contract: a mod that registers a provider for it must
also declare it in `[contracts]`. The descriptor format and its evolution rules
are under [Mod-defined contracts](#mod-defined-contracts).

Static mods bundled with the server omit `[entry]`; their code is linked into
the binary, paired with the manifest through the static registry and executed
by the implicit `builtin` loader. External packages are installed into a
content store and read back through their install receipt: the runtime catalog
is built from receipts, so an installed package's manifest and data are exactly
the installed bytes.

Every external manifest declares `[entry].loader`, the loader that executes the
package, and carries that loader's payload. External native mods use
`loader = "native"` with `[entry].native` and implement the C entry ABI in
`include/refrain/mod/entry.h`; the native loader reads the member from the
installed package, calls `refrain_mod_main`, validates the versioned submod
descriptor table, and activates each submod through `apply(scope, config)` over
the sealed host scope and effect API. External WASM mods use
`loader = "wasm"` with `[entry].wasm` and are executed by the sandboxed wasm
loader when the build links the WebAssembly runtime; [WASM mods](#wasm-mods)
describes the guest ABI, the budgets and the build switch. [Mod
loaders](#mod-loaders) describes the contract and the dispatch rules.

### Native and WASM trust

Only load native code from sources you trust. Bundled and external native
modules run with the full privileges of the process that loads them, including
during library initialization. The loader checks contract versions and tracks
activation effects, but neither symbol visibility nor service permissions can
isolate native code from process memory or operating system calls.

There is no intermediate native trust tier. Sandboxed native execution would
require an isolation boundary outside the current process. For restricted code,
use [WASM mods](#wasm-mods): the runtime enforces import capabilities and
resource budgets, and the guest receives no native pointers.

## Language tables

A mod ships client translations as source files under
`assets/<namespace>/lang/<locale>.json`. `refrain-tools mods pack` includes
the `assets/**` tree like `data/**`; at runtime a bundle's nested
`mods/<id>/assets/**` tree is promoted to the archive root, so the client reads
the table at `assets/<namespace>/lang/<locale>.json` exactly as it reads a
vanilla resource pack.

```json
{
  "example.content.welcome": "Welcome to %s",
  "example.content.saved": "Saved %s"
}
```

The file is a flat JSON object mapping message keys to translated text. A key
follows the dotted message-key grammar, and a mod conventionally uses its
manifest id as the key prefix (`example.content.welcome` for mod
`example.content`); first-party messages use the `refrain.*` namespace and ship
in `mods/refrain.content.vanilla/assets/refrain/lang/en_us.json`. The source
message always carries an English fallback, so a client whose locale table
lacks a key still shows readable text instead of a raw key. The server never
formats a translation itself and stores no per-player locale: it composes the
tables and delivers the archive, and the client selects the locale it reads.

The table is bounded and strict: at most 4 MiB per file, 65536 entries per
table, 512 bytes per key, 16 KiB per text value and 262144 merged entries per
locale. Keys must be valid message keys and appear once after JSON escape
normalisation; values must be valid UTF-8 text. The locale in the file name is
two to three underscore-separated lowercase segments of one to eight
alphanumeric characters (`en_us`, `zh_hant_cn`), and a file inside
`assets/<namespace>/lang/` with any other name is rejected because the client
never requests it. A malformed, oversized, duplicate-key or wrong-locale table
fails composition with an error naming the layer and path and leaves the
previously delivered pack in place.

Tables for the `minecraft` namespace are the client's own game assets and
must not be shipped in a server pack: root asset trees exclude vanilla language
tables, while a mod bundle that ships one under its promoted tree is rejected
so it cannot shadow the client's localisation. Use a mod's own key namespace
and resource namespace for its translations.

## Mod loaders

A loader is the execution environment a mod package is loaded through. Every
package is dispatched through one active instance of the instanced
`refrain:mod.loader` service. The host bootstraps its own `builtin` and
`native` loaders (plus the script loaders a build enables), and a trusted mod
that the gamepack declares as a loader provider can add a namespaced instance
during the same startup load. A package never chooses its loader by itself: the
manifest names the loader and the gamepack plan decides whether a
package-provided one exists.

### Declaring a loader

`[entry].loader` names the loader. A reserved first-party id (`native`,
`wasm`, `lua`, `bukkit`) is unqualified; a package-provided loader uses a
namespaced id such as `com.example.loader`. `builtin` is reserved for the host
itself and cannot be declared: a package without an `[entry]` table is internal
and is loaded by the builtin loader.

The loader id must match the payload shape of a first-party loader: `native`
requires `[entry].native`, `wasm` requires `[entry].wasm`. A package-provided
loader defines its own payload keys; this parser only knows the shared ones and
the loader validates the rest.

An external manifest must declare `[entry].loader`; a manifest with an
`[entry]` table but no loader is rejected and the error names the missing
field. There is no second way to express an entry point.

A gamepack that declares loader providers must also declare every namespaced
loader its packages name (`[loaders]`, see
[Package-provided loaders](#package-provided-loaders)); naming a namespaced
loader id that the plan does not declare fails composition resolution and the
error lists the declared ids. A gamepack without `[loaders]` keeps accepting
the host bootstrap's own namespaced loaders, which is what embedders and tests
register before `load()`.

### Dispatch and fail-closed rules

The host resolves a manifest's loader id to the active `refrain:mod.loader`
provider instance with that name before any mod code runs. The provider
declares its capabilities first; the host validates the loader id, the loader
ABI major, the unload semantics, the sandbox flag and the declared provider,
re-checks them before every dispatch and records the declared unload semantics
on the loaded mod.

The dispatch refuses to guess:

- a loader id with no active instance fails the load, naming the id and the
  active loader ids; an unknown namespaced id is `not_found`, a first-party
  loader that is not built into this host is `unsupported`;
- a manifest naming `wasm` in a build without the WebAssembly runtime, and a
  manifest naming `lua` in every build, are refused by the registered provider
  with `unsupported` and a message naming the disabled or missing runtime;
- a loader whose capabilities change after registration fails the next load
  instead of silently reconfiguring, and the diagnostic names the provider mod;
- a sandboxed loader cannot register providers on behalf of its guest: the
  registration is refused and the load fails with the sandbox diagnostic;
- a declared loader can only be registered by the mod package the gamepack
  names as its provider, and every other registration attempt is refused;
- a mod cannot provide, replace or shadow `builtin`, `native`, `wasm`, `lua`,
  `bukkit` or a `refrain.` loader id.

### Package-provided loaders

A trusted mod can be the execution environment other packages run in. Two
declarations are required and both are validated before any guest code runs:

1. the gamepack plan selects the launcher with a `[loaders]` entry keyed by
   the loader id, for example

   ```toml
   [loaders]
   "com.example.loader" = "com.example.scripts@^1.0.0"
   ```

   Loader ids contain dots, so every key is a quoted literal key. The value is
   the providing mod and the version range its installed version must satisfy.
   `builtin`, `native`, `wasm`, `lua`, `bukkit` and any `refrain.` id are
   refused here, so a gamepack can never make a package the environment for
   host-owned loaders.

2. the provider mod declares the service in its own manifest and registers
   the instance from its factory while the host is loading:

   ```toml
   [provides]
   services = ["refrain:mod.loader"]
   ```

   ```cpp
   // statically linked mod factory; the table is the provider's own generated
   // `refrain_services_mod_loader_vtable` and its state pointer
   auto make_loader(refrain::mod::host &host) -> refrain::status {
       const refrain::mod::provider_api api{
           .vtable = &loader_vtable,
           .self = &loader_state,
           .abi_major = REFRAIN_SERVICES_MOD_LOADER_ABI_MAJOR,
       };
       return host.register_provider("refrain:mod.loader", "com.example.loader",
                                     api);
   }
   ```

   An installed native package has no C++ host symbol: its submod `apply`
   (`include/refrain/mod/entry.h`) receives the versioned host scope with the
   sealed `refrain:host.core` table and registers through the stable C surface
   of that contract.

   ```c
   refrain_host_core_provider_ref api = {
       .struct_size = REFRAIN_HOST_CORE_PROVIDER_REF_SIZE,
       .vtable = &loader_vtable,   /* the loader's own generated vtable */
       .self = &loader_state,
       .abi_major = REFRAIN_SERVICES_MOD_LOADER_ABI_MAJOR,
   };
   const refrain_str service = {(const uint8_t *)"refrain:mod.loader",
                                sizeof("refrain:mod.loader") - 1};
   const refrain_str instance = {(const uint8_t *)"com.example.loader",
                                 sizeof("com.example.loader") - 1};
   scope->host_core->register_provider(scope->host_core_self, service, instance,
                                       &api);
   ```

The host loads loader providers in a bootstrap phase before the rest of the
composition: the declared providers and their transitive hard dependencies are
loaded first, in plan load order. The set is derived from the plan and the
manifests and does not depend on discovery or hash-map order. A loader provider
itself must run through the host-owned `builtin` or `native` loader: a
sandboxed guest (`wasm`, `lua`) can never become a loader, and a
package-provided loader cannot host another package-provided loader. The host
refuses a provider mod whose package source is neither the built-in image nor
an installed, receipt-checked package: a directory tree is not an install, so
the signature and install policy has already decided the package is trusted
before it is loaded.

The registration is gated by the same checks first-party loaders get: the
capability table must name the instance it is registered on, report the loader
ABI major the host implements, declare a known unload guarantee and name the
providing mod in the `provider` field of the capability struct. The loader
service is sealed after the first composition epoch, so a loader instance is
registered once per process: a second registration of the same id is
`already_exists` and the plan cannot add, remove or repoint a loader at
runtime. One provider mod may register several loader ids; each registration
carries its own capability table and names its own instance.

A package naming a declared loader loads after the provider: resolution adds a
dependency edge from the provider to every package that names its loader, so
the load order is the same as if the package declared the dependency itself.
A cycle between loader providers and the packages they order is rejected at
composition resolution with the cycle members named. A `[loaders]` entry whose
provider is missing, out of range or does not declare `refrain:mod.loader`
fails resolution before any package is loaded.

The lifecycle guarantee is a refusal: a loader provider is part of the
bootstrap composition, so it cannot be hot-unloaded or reloaded while the
process runs, whether or not it currently has live guests. A staging request
that removes a declared provider, changes the loader plan or reloads the
provider fails with `unsupported` and names the loader and provider mod; the
running epoch is untouched. A loader that changes its capabilities after
registration is detected on the next dispatch and the load fails with
`version_mismatch`, naming the loader and the provider mod.

The loader contract hands the provider the guest manifest subset and a package
root; it does not forward a package's custom `[entry]` payload keys, because
the parser keeps only the shared entry fields and the loader validates its own
layout. A loader therefore defines a fixed member layout for its guests, for
example a `data/payload.bin` member that the package walker records.

`package_root` is empty for a manifest read from the built-in image. For an
installed package it is the directory that holds the install receipt, so
`<package_root>/<version>.json` is the receipt and the guest members are the
receipt-checked content-store blobs. Host-linked code reads them through the
package API (`make_receipt_package_source()` in `refrain/mod/package.hpp`,
which verifies the receipt and the member hashes); an external native loader
receives the path only and implements the read against the receipt and the
content store itself.

### Loader boundaries

| Loader | Execution | Unload semantics | Status |
|---|---|---|---|
| `builtin` | host-owned: pairs the built-in image manifests with the statically linked code and calls the factory of every selected provider | `restart_required` | shipped |
| `native` | host-owned: materialises the installed `[entry].native` member out of the content store, validates the entry ABI and submod descriptor table, opens the shared library and activates each submod through `apply(scope, config)` | `retire` | shipped |
| `wasm` | host bootstrap: materialises the installed `[entry].wasm` member from the receipt-checked content store, validates the guest ABI and its imports, instantiates the module in a fresh store with size/memory/instruction budgets, calls its `on_load` hook and dispatches bounded callbacks through the sealed `refrain:script.host` service | `clean` | shipped when built (`REFRAIN_WITH_WASM`) |
| `lua` | fail-closed placeholder: no Lua runtime ships, so every package naming `lua` is refused with the missing runtime named | `clean` | fail-closed |
| `com.example.loader` | package-provided: the declared provider mod registers a `refrain:mod.loader` instance and runs its guests itself | declared by the provider | via `[loaders]` |
| `bukkit` | optional standalone mod that embeds a JVM and manages its own plugin directory | declared by that mod | via `[loaders]` |

The `builtin` and `native` loaders are host bootstrap code: they wrap the
static mod registry and the dynamic-library entry ABI the host already owns, so
they are registered by the host itself instead of shipping as a mod. A
package-provided loader ships as a mod that declares `refrain:mod.loader` in
`[provides]` and is selected by the gamepack `[loaders]` table; the same table
can select a standalone implementation such as a future Bukkit bridge.

Every loader declaration, including a package-provided loader, is part of the
bootstrap composition. The host refuses to unload or reload such a provider
while the process runs, whether or not it has active guests, and staging
refuses any change to the loader plan; the refusal leaves the running epoch
unchanged. There is no hand-over of loader state between providers, so
changing the loader plan requires a process restart. The
`refrain:mod.loader` contract stays an instanced service because several
loaders can be registered at once; the bootstrap boundary is enforced on the
loader plan and provider mod rather than through the contract capability.

The native loader copies the entry library into a private host-owned directory
before opening it: an installed package keeps its members in the content store,
so the manifest path is a package member and never a filesystem path next to a
manifest. Each load materialises a new private copy under a unique path (the
member digest plus a per-load sequence), so a reload can never resolve to a
mapping of an earlier generation; the bytes are the installed,
receipt-checked bytes.

The loader's unload semantics bound what the host may release: a `clean`
loader releases the guest completely, a `retire` loader keeps its resources
mapped and only stops dispatching, and a `restart_required` loader cannot be
unloaded while the process runs. The hot lifecycle below honours exactly the
declared guarantee.

### WASM mods

A WASM mod is an installed `.rfmod` package whose manifest names the wasm
loader and declares the module member:

```toml
[entry]
loader = "wasm"
wasm = "scripts/example.wasm"
```

The wasm loader reads the member back from the content store through the
install receipt, so the bytes it compiles are exactly the installed bytes; a
missing, oversized or corrupt member fails the load before any guest code runs.

#### Guest ABI

The guest is a core WebAssembly module. The loader does not use the component
model, WIT or a guest-language SDK: the binding is a narrow, documented module
ABI that any wasm producer can target, and the generated host-side contract
headers describe the host side of the same names. A component-model surface
with generated guest bindings is the later path if this ABI outgrows direct
module imports; it would replace the guest side without changing the host
policy described here.

A module must export `on_load: () -> i32`, called once before the mod becomes
active. It may export `on_unload: () -> i32`, called on unload, and callbacks
with the `(i32 argument_address, i32 argument_bytes) -> i32` signature that the
host invokes after load. Zero reports success; a non-zero `on_load` return fails
the load. A callback may use any export name of 1 to 64 characters from
`[A-Za-z0-9_.-]` starting with a letter, digit or underscore.

#### Host imports

The only imports a guest may declare are the functions of the `refrain` module.
Each is gated by a capability. A module that imports anything else, or an import
whose capability the loader does not grant, is refused before instantiation;
the error names the import and the active grant set.

| Import | Signature | Capability | Behaviour |
|---|---|---|---|
| `refrain.log` | `(i32 level, i32 message_ptr, i32 message_bytes) -> i32` | `log` | queues one bounded log line for the host; `level` is 0 trace, 1 debug, 2 info, 3 warn, 4 error |
| `refrain.config_get` | `(i32 key_ptr, i32 key_bytes, i32 value_ptr, i32 value_capacity) -> i32` | `config` | copies one sealed configuration value into the guest and returns its length |
| `refrain.tick` | `() -> i64` | `clock` | returns the host tick index |

Guest views are relative to the guest's own linear memory and are re-checked
against its current size. The host reads and writes that memory through the
module export literally named `memory`: a guest that exports its linear memory
under another name is treated as having no linear memory, so its imports and
call arguments are refused. A log message is at most 1024 bytes and must be
UTF-8 without control characters; a configuration key is at most 128 printable
ASCII bytes and a value at most 4096 bytes. One call emits at most 64 log
lines. An import returns `0` on success and a negative status: `-1` malformed
argument, `-2` unknown configuration key, `-3` output buffer too small, `-4`
log quota exhausted and `-5` host-side failure such as running out of memory
while recording a log line.

The imports are functions over values and guest memory: there is no handle,
vtable, provider table, registry, filesystem or network access, and a guest
cannot register a provider, claim a service or receive a pointer to host state.
A guest that imports nothing behaves exactly as it did before this surface
existed.

#### Call dispatch, budgets and failures

The host dispatches a callback with the instance handle the loader returned for
the mod, through the sealed `refrain:script.host` service. The request also
names the loader that owns the handle: instance handles are allocated per
loader, so the script host refuses a request naming a loader it does not serve
instead of resolving the handle against another loader's guest table. The
loader stages the argument bytes at address 0 of the guest's linear memory (at
most 256 bytes) and calls the export with `(0, length)`. A guest that accepts
arguments keeps that prefix of its memory free; a guest without an exported
memory can only be called without arguments.

Every load and every call has its own budgets. A load holds a module size limit,
a linear-memory ceiling, an instruction budget for instantiation and `on_load`,
and a wall-clock phase deadline. The default wasm loader budgets one load with
an 8 MiB module limit, a 64 MiB memory ceiling, 5,000,000 instructions and a
5 s phase deadline. A call provisions a fresh instruction budget and a fresh
wall-clock deadline from the loader's call budgets, 2,000,000 instructions and
100 ms by default; it never reuses
the load path's remainder or the previous call's remainder. A guest that
exhausts a call budget, outlives its deadline or traps is stopped and reported
with a typed error (`budget_exceeded`, `deadline_exceeded` or `guest_trapped`),
and the instance is quarantined: it stays registered but runs no further
callbacks until the host unloads it. An unknown callback name, an oversized
argument list or a callback that does not implement the call signature is
refused without quarantining.

Load-path budgets and clean unload are unchanged: budgets are charged per loaded
instance and reported by the loader's accounting, and a `clean` unload destroys
the store and returns every live counter to zero. A reload builds the
replacement generation first and unloads the old instance after the composition
epoch commits, so a staged change never frees code the running composition
still calls.

The default server composition grants only `log` to its guests: the least a
guest needs to report anything, and the only import that reads no host state. A
loader constructed with a sealed `refrain::script::host::environment` can also
grant `config` and `clock`, which is what tests and embedders own. The guest
import ABI is versioned independently of the host runtime ABI: its names,
signatures and bounds are the stable part a guest compiles against, while the
manifest `[mod].abi` major stays the loader ABI a package was built for.

The limits of this surface are deliberate: there is no component model, no WIT
world, no filesystem, no network and no WASI, and a guest cannot register a
provider, claim a service or receive a host handle. The supported interaction is
host imports in and bounded callbacks out. The `refrain:script.host` contract is
separate from `refrain:mod.loader`: loading is a composition-time lifecycle
operation the mod host drives through a loader instance, while calling a guest is
a per-call execution path with its own budgets, error codes and quarantine
state. A contract that grows content or listener registration later adds it to
the script host service or to the guest imports, not to the loader lifecycle
contract.

The wasm loader ships with the server composition when the build links the
WebAssembly runtime (`with_wasm=True`, the default). A build configured with
`-o with_wasm=False` registers the loader as an explicit fail-closed provider:
every manifest naming `wasm` is refused with `unsupported` and a message naming
the disabled build. The `lua` loader is registered the same way as an explicit
fail-closed provider: it names the missing Lua runtime, and no Lua runtime ships
with the server.

`refrain-tools mods load` prints the registered loaders and, for every loaded
mod, the loader that executed it and the recorded unload semantics.

## Build profiles

Two layers decide what runs:

| Layer | Decides | Where |
|---|---|---|
| Build profile | which first-party mods exist in the binary | `profiles/<name>.toml` |
| Gamepack | which providers of that set are active and how they compose | `gamepack/*.toml` |

A gamepack can only select mods the binary was built with. The default build
profile is `vanilla`, which contains every bundled mod. A profile lists mod ids
without versions; the build resolves the manifests under `mods/`:

```toml
name = "minimal"
description = "Content and data layer only."
gamepack = "gamepack/presets/data-only.toml"
mods = ["refrain.content.vanilla", "refrain.data.vanilla"]
dynamic = []
```

The build uses that one list to compile the mod sources, to pack the built-in
image and to validate the default gamepack, then records the profile name, the
resolved mod list and a build id in the binary and in `mods.lock`. The `dynamic`
list names mods compiled as shared modules loaded through the native loader
instead of being linked in; the mod code and manifest are the same. The loader
resolves the module's runtime calls from the host executable, so a module may
only use runtime functions the host already links; the shared runtime library
that lifts this restriction is future work.

Check a profile before building (this reads the profile and the mod tree, so it
works with any `refrain-tools` binary):

```bash
refrain-tools mods check --profile minimal
refrain-tools gamepack check --profile minimal
```

Add `--built` to compare the profile file with the mod set compiled into the
binary you are running, and `--image <builtin.image>` to verify the built-in
image contains exactly that set:

```bash
refrain-tools mods check --profile vanilla --built \
    --image build/Release/generated/builtin.image
```

A composition that asks for a mod the binary does not contain fails before the
server starts, naming the profile and the mod:

```
mod 'refrain.world.vanilla' is not built into this binary (profile=minimal,
build 0123456789abcdef); gamepack 'gamepack/gamepack.toml' pins it. Rebuild
with a profile that includes it or use a composition without it
```

The same check applies to a `mods.lock` written by a different build: a lock is
refused when its profile or build id does not match the running binary, because
the two binaries do not contain the same mods.

### Adding a bundled mod

1. Add `mods/<id>/manifest.toml` (and `src/` when the mod has code).
2. Add the id to the profiles that should contain it. `vanilla` lists every
   bundled mod; a new optional feature belongs in a dedicated profile
   (`profiles/1.17.toml` is the template for a version-specific set).
3. Pin it in the default gamepack of each profile that contains it, and add a
   `[providers]` binding when it provides a service.
4. If the mod is a provider whose code should be hot-reloadable, add the id to
   the profile's `dynamic` list. Dynamic modules are built from the same sources
   and manifest; there is no second source tree.

The build validates the profile/gamepack pair at configure time and the CI
profile matrix runs the same checks for `minimal` and `dynamic`.

## Gamepack

```toml
[gamepack]
id = "refrain.vanilla"
version = "26.3.0"
side = "server"
abi = "1"
auto_scan = true

[mods]
list = [
    "refrain.data.vanilla@1.0.0",
    "refrain.world.vanilla@1.0.0",
    "com.example.scripts@1.0.0",
]

[mods."refrain.data.vanilla"]
requires = ["refrain.content.vanilla@^1.0.0"]

[providers]
world = "refrain.world.vanilla@^1.0.0"
data = "refrain.data.vanilla@^1.0.0"

[loaders]
"com.example.loader" = "com.example.scripts@^1.0.0"
```

`[mods].list` pins the composition. `[providers]` maps a service name to the mod
that provides it, using a version range; it cannot bind the loader service
(`refrain:mod.loader`), because package-provided loaders are declared in
`[loaders]` and the host-owned ones come from the host bootstrap. `[loaders]`
declares the package-provided loader instances a composition trusts, keyed by
loader id and pointing at the providing mod. Both are optional.

An out-of-tree or test mod can be bound without a provider contract through a
fixture binding:

```toml
[providers]
worldgen = { fixture = "com.example.worldgen.flat@^1.0.0" }
```

The value is one requirement or an ordered array of requirements. The selected
mod is loaded and version-checked, but it need not declare a provider contract,
does not occupy a provider slot, and does not satisfy a required service. A
normal binding fails closed when the selected mod declares no contract or no
active provider. `refrain-tools mods check` rejects a normal binding whose
selected mod declares no matching contract, so the preflight reports the same
failure that host activation would.

Discovery is on in the shipped gamepack (`auto_scan = true`). A mod installed
into a content store (`--content-store`, plus any `--mods` store roots) joins
the composition on the next start without editing the gamepack; the gamepack
stays the source of truth for provider bindings, loader declarations and
explicit version pins. `--no-auto-scan`, or `auto_scan = false` in the gamepack,
turns discovery off: then `[mods].list` is the only source and every required
mod must be listed. The same opt-out stops the startup content bootstrap from
installing inbox packages; `--auto-install` forces installation for one run and
`--no-auto-install` keeps installation off while discovery stays on.

An installed mod may declare `[provides]` for a service the gamepack already
binds. Resolution fails closed in that case and names both candidates rather
than silently keeping the gamepack's provider and loading the installed mod as
data only. To choose the installed mod, name it explicitly: add it to
`[mods].list` and bind it under `[providers]`. An explicit gamepack declaration
always wins; the competition is then recorded as a lock warning.

A declaration competes when it names the contract the binding's provider
declares for the slot. The short spellings of a slot (`data`, `refrain:data`)
name whatever contract that provider binds there, so a mod providing
`refrain:data` competes with the shipped `data` binding even though its provider
declares the full id `refrain:data.packs`. A different contract in the same
namespace is not a conflict: `refrain:world.migration` does not compete with the
`world` binding.

A resolved composition is written to `mods.lock` next to the gamepack. The lock
records the gamepack identity, every selected mod with its version, ABI, origin
and manifest hash, the digest of an effective configuration overlay when one
changes the mounted composition, a fingerprint of the resolution and the build
profile and build id that wrote it. Provider bindings stay in the gamepack; the
lock freezes which installed versions those bindings resolved to. It is a
generated file: do not edit it by hand. The lock format version stays 1 and
`overlay` is an optional `[lock]` key: current binaries read locks without it,
while older binaries reject an overlay-bearing lock as an unknown key and fail
closed. Installing or updating a mod changes the
resolved set, so the next start reports drift instead of silently changing the
composition:

```text
mods.lock: '/srv/refrain/gamepack/mods.lock' is out of date:
version drift: com.example.mod: lock says '1.0.0', resolved '1.0.1'
fingerprint: lock says <old>, resolved <new>
refresh it with: refrain-server --gamepack '/srv/refrain/gamepack/gamepack.toml' --mods '/srv/refrain/store' --mods-lock '/srv/refrain/gamepack/mods.lock' --update-lock --check
```

`--check` only resolves the composition, so the refresh does not open a world or
a port. `refrain-tools mods lock` runs the same resolution from a development
tree and reports or writes the lock without starting the server:

```bash
# Report drift; exit non-zero when the lock is missing or out of date.
refrain-tools mods lock -g gamepack/gamepack.toml \
    --mods /srv/refrain/store \
    --image build/Release/generated/builtin.image \
    --lock gamepack/mods.lock

# Write the resolved lock after an intended install or update.
refrain-tools mods lock -g gamepack/gamepack.toml \
    --mods /srv/refrain/store \
    --image build/Release/generated/builtin.image \
    --lock gamepack/mods.lock --write
```

`refrain-tools mods lock` accepts the server's resolution options: `--config-dir`
selects the overlay layer directory, `--auto-scan` and `--no-auto-scan`
override the gamepack policy and `--require` names services the host cannot
start without, so a lock is resolved with the same options as the start it
describes. Like the server, the CLI rejects `--mods`, `--lock` and
`--write` with exit 2 when discovery is off, because those inputs would
otherwise be ignored. Explicit `--mods` roots must contain a `mods/`
directory, matching the server's check, while a fresh `--content-store` root
without `mods/` is accepted by the resolver as an empty catalog.

A composition bundle packages the gamepack, `mods.lock`, optional installed mod
store roots and an optional content root into one directory that the server
can start from with `--bundle`. `refrain-tools mods bundle` writes
`bundle.toml` recording the build profile, build id and composition digest; the
digest is the lock fingerprint and the lock keeps the `mods.lock` format, so no
second digest or lock format exists. Startup verifies the recorded profile,
build id, lock profile and lock fingerprint against the running binary and the
embedded lock, and fails closed on any mismatch. Discovery precedence and the
bundle layout are documented in the running guide. Packing refuses symbolic
links anywhere in the inputs or their parent directories, an output directory
that overlaps an input tree, and inputs over the file, total byte, entry or
directory depth limits. Trailing separators on `--out` are normalized, an
existing empty output directory is replaced, and a failed pack removes its
staging directory and leaves no partial bundle. Output normalization removes
`.` and `..` elements lexically, while symbolic links in both the original and
normalized output path are refused before packing starts.

```bash
refrain-tools mods bundle -g gamepack/gamepack.toml \
    --lock gamepack/mods.lock \
    --mods /srv/refrain/store \
    --out /srv/refrain/composition.bundle
```

A missing lock is written once on the first start that resolves a composition;
after that startup never rewrites it. A lock written by a different build
profile or build id is refused rather than compared, and a lock that names a mod
the binary was not built with fails before any world is opened. A release
upgrade changes the build id, so remove the old lock once after upgrading and
let the next resolve write it again.

The install/update flow is therefore: install or update the package into the
content store (`refrain-tools mods install`, or the server's startup inbox), then
refresh `mods.lock`, then start. Installation writes receipts and content only;
it never edits `gamepack.toml` or `mods.lock`.

Validate and inspect a composition:

```bash
refrain-tools gamepack check --file gamepack/gamepack.toml
refrain-tools gamepack dump-plan --file gamepack/gamepack.toml
refrain-tools mods check --gamepack gamepack/gamepack.toml
```

### Generated gamepacks and group servers

A build profile is enough to write a starter gamepack. The generator reads the
profile's mod set and the manifest of each mod, pins every mod at its manifest
version and binds every declared service contract to the mod that provides it:

```bash
refrain-tools gamepack gen \
    --profile vanilla --mods mods --out gamepack/gamepack.toml
```

The output is byte-identical for the same profile and manifests: mod ids are
sorted, provider bindings are sorted by service key, and no host-local paths or
timestamps enter the file. A service with no candidates is left unbound. A
service with more than one candidate fails and names the service and every
candidate; the generator never guesses which mod should provide a contract.
Use `--check` with the same arguments to verify that an existing file is still
the generated one without writing it.
Provider composition is a deployment decision: the generated bindings are all
exclusive, and switching a service to instanced or chain is an explicit edit to
`[providers]`. The generated gamepack sets `policy.conflict = "explicit"` so an
installed update of a pinned mod can win over the built-in copy of that mod.

On a group server, keep one gamepack and its `mods.lock` with the shared
instance files and keep installed packages in a content store reachable by every
server that uses them. The gamepack decides which services exist and how they
are composed; the lock records the exact versions the group has agreed on; the
content store supplies the package bytes. All three travel together. A new mod
or a new provider is a deliberate gamepack edit followed by a lock refresh, not
a side effect of installing a package.

An install or update never edits either file. After a package changes, report
pin drift first and only rewrite when the change is intended:

```bash
# Report version pins that no longer match the installed receipts.
refrain-tools gamepack sync --check \
    -g gamepack/gamepack.toml --mods /srv/refrain/store

# Apply the new pins, then refresh the lock through the normal lock path.
refrain-tools gamepack sync --write \
    -g gamepack/gamepack.toml --mods /srv/refrain/store \
    --image build/Release/generated/builtin.image
```

`sync` replaces only the version tokens in `[mods].list` and `[providers]`. Mod
ids, provider keys, candidate order, composition modes, comments and loader
declarations are left as written, so the group's provider decisions survive an
update. A provider range keeps its operator: `^1.0.0` becomes `^1.1.0` when the
installed version is `1.1.0`. A compound range is left alone because changing
its bounds would change the decision it encodes. The lock is written through
the same resolution as `mods lock --write` and `refrain-server --update-lock`;
`--image` seeds the built-in mods when the gamepack pins them. A second
`--check` after `--write` reports that the pins are up to date.

The manual path stays first-class: edit the gamepack and refresh the lock with
`mods lock --write`, or start the server with `--update-lock --check`. Generated
gamepacks are a starting point for that workflow, not a replacement for it.

## Providers

A provider implements a RIDL service and registers its service key. The
composition mode of the service decides whether one provider is active
(`exclusive`), one per instance name (`instanced`), a chain of wrappers
(`chain`). The provider receives calls through a generated C++ wrapper; every
struct carries its size and the ABI version is checked on load. A gamepack
binding marked as a fixture is exempt from the provider contract check. A mod
can also define its own contract
instead of implementing a RIDL contract; [Mod-defined
contracts](#mod-defined-contracts) covers that path.

Provider implementations live in `mods/<id>/src/` for first-party mods. Their
code is compiled into the server and registered through the static registry (or
loaded from a shared module when the profile lists the mod as dynamic). The
build profile decides which first-party providers exist; a provider the
gamepack selects from outside that set fails before startup with the profile
diagnostic described under [Build profiles](#build-profiles), not with a
missing service key.

### Mod-defined contracts

A mod can publish a service contract of its own without a server patch. The
contract is data in the package manifest: the defining mod declares the service
id, its ABI version, the generated vtable layout and the range of contract
versions it promises compatibility with. Other mods declare the range they
consume, and every provider is reached through the same `query_service` and
`query_service_handle` API as a first-party service.

Custom service ids use the `namespace:name` form with a namespace other than
`refrain`; `refrain` stays reserved for the host runtime and the first-party
contracts generated from RIDL.

#### Contract descriptor

```toml
[provides]
services = ["example:shop"]

[contracts."example:shop"]
version = "1.0.0"
vtable_size = 32
compatible = ">=1.0.0 <2.0.0"
trusted_providers = ["example.shop.extra"]
```

`version` is the contract ABI version, not the mod version. Its three
components are copied into the generated vtable header (`abi_major`,
`abi_minor`, `abi_patch`) and must be a release SemVer with a non-zero major.
`vtable_size` is the generated vtable `struct_size`. The host records both,
checks every provider table against them, and never reads the contract
functions.

`compatible` is the range of contract versions the declaration covers, as a
SemVer range. It defaults to the whole major line
(`>=<major>.0.0 <<major+1>.0.0`) and must include the declared version.
Consumers must require a range inside it, so a package cannot depend on an
evolution band the owner does not promise.

`trusted_providers` is optional. The declaring mod is the contract owner and
may register a provider for the service; another mod may do so only when the
owner lists it here. Every other provider is refused.

A consumer declares the range it uses:

```toml
[requires]
"example.shop" = "^1.0.0"

[contract_requires]
"example:shop" = "^1.0.0"
```

`[contract_requires]` maps a custom service id to the range the consumer
accepts. The hard dependency in `[requires]` is what orders the load: a
consumer that calls the provider from its own submod `apply` must require the
provider mod, so the provider is loaded first. The host checks the requirement
after the whole composition is assembled and fails closed when no declaring mod
is present.

#### Registration

The gamepack binds the custom service by its full id; the value is the provider
mod and its version range:

```toml
[providers]
"example:shop" = "example.shop@^1.0.0"
```

A provider registers for a custom service through `register_provider` like any
other provider. The request passes only when all of these hold:

| Check | Failure |
|---|---|
| the manifest `[provides]` lists the service | `permission_denied` |
| the gamepack plan binds the service to the mod | `permission_denied` |
| a loaded mod declares the contract | `permission_denied` |
| the registering mod is the owner or in `trusted_providers` | `permission_denied` |
| the vtable header matches `version` and `vtable_size` | `version_mismatch` |
| the service is neither sealed nor in the reserved namespace | `permission_denied` |

A provider whose vtable header disagrees with the descriptor fails with
`version_mismatch` naming the declared version, the header version and the two
sizes. When the provider is not the declaring mod, the declaration owner must
be loaded first; list it in the provider's `[requires]` so the load order
guarantees it. A hot epoch re-checks every still-active custom provider table
against the declaration it republishes, so reloading a declaration cannot leave
an older trusted table serving the new contract. Reserved host ids cannot be shadowed by a custom declaration: a
`[contracts]` entry in the `refrain` namespace is rejected when the manifest is
parsed.

Removing the declaring mod from a hot composition retires every custom service
slot served under its declaration, even when a trusted provider keeps only an
optional dependency on the owner and the gamepack still binds that provider.
The host drops the orphaned provider binding from the committed gamepack plan,
so removing an owner does not require editing `[providers]` by hand. New queries
for a custom service without a live declaration report `not_found`, and cached
handles report `stale`.

#### Consumption

`query_service` and `query_service_handle` address a custom service by id; the
returned `provider_ref` is cast to the client wrapper generated from the
contract RIDL. Nothing in the runtime path changes. A consumer caches the
handle for one tick, calls `validate_handle` at the tick boundary and
re-queries after a `stale` result. A replaced or unloaded provider reports
`stale` for cached handles and `not_found` for new queries.

Version conformance happens before activation. After assembling the whole
composition the host requires the declared contract version to satisfy every
consumer's required range, requires that range to lie inside the declaring
mod's `compatible` band, and fails with `version_mismatch` naming both mods and
both versions. Two mods declaring the same service id fail at load, naming both
mods; a differing ABI is a `version_mismatch` and an identical declaration is an
`already_exists` conflict.

The requirement is checked when the composition is assembled, not on every
query. Any mod that knows a custom service id can call `query_service` without
declaring `[contract_requires]`, so the manifest declaration is a composition
guarantee rather than a query-time authorization check; a deployment that needs
that isolation must restrict the packages it installs.

`refrain-tools mods check --mods <dir>` prints every descriptor it parsed
(`contracts: example:shop@1.0.0 vtable 32 compatible ...`), so a malformed
declaration fails the tool before a server ever loads the package.

#### Version evolution

Custom contracts follow the same SemVer 2.0.0 policy as RIDL contracts. A major
bump is a breaking change and consumers must require the new major. A minor
bump appends vtable slots, increases `vtable_size` and leaves the existing
slots unchanged, so a consumer can keep requiring an older minor while the
owner widens `compatible` to accept both. A patch bump changes no layout and no
ABI field. A released version number is never reused for different content.

Ship the contract RIDL source and its generated headers in the package and
regenerate the headers whenever the contract changes; `version` and
`vtable_size` in the manifest must be updated in the same step. A provider that
forgets the bump fails registration instead of silently mismatching the
declaration.

#### Sandbox limit

A sandboxed loader refuses provider registration on behalf of its guest. A
scripted guest cannot publish a custom contract provider and never receives a
raw provider table: the refusal is `permission_denied` and names the loader and
the service, and the guest reaches the host only through its import layer. A
custom contract package may still ship data for a sandboxed guest, but a
provider table stays a native-host capability: the script host API of a
sandboxed loader exposes bounded imports and callbacks, never provider
registration.

### Session features

A mod may implement optional session feature services instead of a packet
provider:

| Service | Contract | Purpose |
|---|---|---|
| `refrain:session.status` | `session_status.ridl` | dynamic MOTD, online and max player counts |
| `refrain:session.tab` | `session_tab.ridl` | tab-list header and footer |
| `refrain:session.lifecycle` | `session_lifecycle.ridl` | player join/leave and per-tick notifications |

Each service is `instanced`; select the mod under the matching gamepack
provider key (`session_status`, `session_tab`, `session_lifecycle`). The runtime
calls every active instance and uses the first handled view for status/tab.
Lifecycle providers are notification-only.

A `refrain:session.status` provider cannot advertise secure-chat enforcement:
the network layer forces `enforces_secure_chat` false in every status response.
Refrain accepts chat packets without validating signatures and delivers player
messages only as unsigned `system_chat`. Custom chat output follows the same
policy through `system_chat` rather than `player_chat`.

[`demo/refrain.session.dynamic`](../demo/refrain.session.dynamic) is an
unbundled example. It is intentionally outside `mods/` and is not selected by
the default gamepack; copy it into an instance mods root and bind it explicitly
when testing.
### Permission nodes and queries

`refrain:permissions` is a `chain` service provided by the built-in
`refrain.permissions` mod. A query names a subject, a node and an optional
context and is answered with `allowed`, `denied` or `not_handled`; a chain
wrapper answers `not_handled` for nodes it does not own and the built-in
default resolver answers the rest. The default gamepack binds the built-in mod
as the chain `base`.

Nodes are dot-separated lowercase paths. A first-party feature declares its
nodes under `refrain.<area>` (for example `refrain.command.teleport` or
`refrain.mods.admin`); a third-party mod uses its own reverse-domain root, for
example `com.example.mymod.home`. At least two segments are required. A
configured rule may end in `.*` to cover a namespace and may start with `!` to
deny, and a deny wins over every grant:

```toml
# config/permissions.toml
[defaults]
default = "deny"        # or "op": an operator holds every node
nodes = ["refrain.command.help", "refrain.command.list"]

[op]
min_level = 1           # vanilla ladder level that counts as an operator
nodes = ["refrain.mods.admin"]

[ops]
players = ["069a79f4-44e9-4726-a5be-fca90e38aaf5"]   # account uuids that count as operators

[grants]
"player:069a79f4-44e9-4726-a5be-fca90e38aaf5" = ["refrain.command.*", "!refrain.command.stop"]
"plugin:com.example.mymod" = ["refrain.world.edit"]

[groups]
moderators = ["refrain.permissions.admin"]
```

Rules resolve in this order: the console holds every node; a matching deny
denies; a matching grant allows; an operator's `[op].nodes` set allows; a grant
in `[defaults].nodes` allows; `[defaults].default` decides. An operator is a
player whose canonical lowercase account uuid is listed in `[ops].players` or
one at or above `[op].min_level` on the vanilla ladder supplied in the query.
Profile names are mutable and are rejected in `[ops].players`, `[grants]` and
`[context_grants]`; use the account uuid instead.
`[defaults].nodes` is the public surface every subject holds; it is how the
built-in command tree keeps `/help` and `/list` available on a fresh install
while management commands stay grant-only. A grant joins a group with `@name`;
groups are single-level in v1. Without a mounted `permissions` configuration
namespace the resolver serves the built-in policy: the console holds every node
and every other subject is denied, so a composition that adds the service
before the operator writes a policy fails closed instead of granting players
access.

The built-in command tree is the reference consumer of this policy: every
in-game command declares a stable node (`refrain.command.<name>` and
`refrain.mods.admin` below the feature namespace), and the tree, the
suggestion list and the execution check all consult the same node. A command
node also declares a vanilla ladder fallback, which decides when no provider is
active; the complete node table is in
[Running a server](running.md#in-game-commands). A command denied by the policy
is absent from the tree and from completion, and the execution answers with the
missing node text. Management commands use a feature namespace instead of the
command namespace: the permission administration commands require
`refrain.permissions.admin`, and the built-in permission service administers its
own policy through a host-side API that the contract does not expose. A chain
wrapper can answer queries and add nodes in front of the base resolver, but it
cannot change the base policy; a composition without the built-in mod has no
`/permissions` management surface and refuses changes as unsupported.

A mod declares its nodes by using them: there is no registration call, only the
namespace convention above. To query from mod code, look the provider up
through the sealed host table and bind the consumer helper (header-only, no
engine symbol):

```cpp
#include <refrain/contracts/host/core.hpp>
#include <refrain/permissions/client.hpp>

// `scope` is passed to the submod's `apply`; the sealed host table stays
// valid for the process lifetime and the lookup belongs to this activation.
const refrain::host::core::provider host{*scope->host_core,
                                         scope->host_core_self};
const auto service = host.query_service("refrain:permissions", "");
if (service) {
    const auto client = refrain::permissions::client::bind(service->vtable,
                                                           service->self);
    const auto who = refrain::permissions::subject::player(profile_uuid,
                                                           profile_name,
                                                           op_level);
    if (client.has(who, "com.example.mymod.home")) {
        // allowed, or the service has no opinion: the caller decides its own
        // fallback for not_handled
    }
    if (client.query(who, "refrain.mods.admin") ==
        refrain::permissions::permission_result::denied) {
        // explicitly denied
    }
}
```

`has()` reads `not_handled` as "maybe"; a caller that must separate "no
opinion" from "allowed" uses `query()` directly. Queries are read-only and may
run on any thread, so a consumer keeps the provider table for one composition
epoch and re-queries after a hot epoch. `revision()` is a monotonic policy
counter: a command tree or suggestion cache compares it and rebuilds when it
changed. `reload()` re-reads the configuration file and publishes a new
snapshot; it runs on the main thread and fails with the parser's diagnostic
without touching the published policy.

## External native entry

A native mod exports `refrain_mod_main` (or the symbol named by
`[entry].symbol`) with `REFRAIN_MOD_MAIN` and returns a process-lifetime
`refrain_mod_desc` in entry ABI 2. The descriptor exports a table of submod
descriptors; each activation unit declares its id, required and provided
services, optional configuration schema and `apply(scope, config)`. A
descriptor that exports no submod table has one default submod whose id equals
the mod id and whose activation entry is the descriptor's `apply`:

```c
#include <refrain/mod/entry.h>

static void release_cache(void *context) { (void)context; }

static refrain_status apply(const refrain_mod_scope *scope, refrain_str config)
{
    (void)config;
    if (scope == nullptr || scope->host_core == nullptr ||
        scope->abi_major != REFRAIN_MOD_SCOPE_ABI_MAJOR) {
        return 1;
    }
    refrain_host_core_provider_ref ref = {
        .struct_size = REFRAIN_HOST_CORE_PROVIDER_REF_SIZE,
        .vtable = &example_vtable,
        .self = &example_state,
        .abi_major = 1,
    };
    const refrain_str service = {(const uint8_t *)"refrain:data.packs",
                                 sizeof("refrain:data.packs") - 1};
    const refrain_str instance = {NULL, 0};
    refrain_status status = scope->host_core->register_provider(
        scope->host_core_self, service, instance, &ref);
    if (status != REFRAIN_STATUS_OK) {
        return status;
    }
    refrain_host_core_handle_registration effect = 0;
    return scope->host_core->register_effect(
        scope->host_core_self, &release_cache, &example_state, &effect);
}

static const refrain_mod_desc desc = {
    .struct_size = sizeof(refrain_mod_desc),
    .abi_major = REFRAIN_MOD_ABI_MAJOR,
    .submods = NULL,
    .submod_count = 0,
    .apply = &apply,
};

REFRAIN_MOD_MAIN(refrain_mod_main) {
    (void)init;
    return &desc;
}
```

`refrain_mod_scope` is the versioned view of one activation: it carries the
mod and submod ids, `abi_major`, the capability bits (`EFFECTS`), and the
sealed `refrain:host.core` table with its context. Every registration made
through `host.core` while `apply` runs — including `register_provider` and
`register_effect` — becomes a reversible effect of the active submod. Returning
a non-zero status rolls those effects back last-in-first-out and fails the
load or staged change without publishing a new generation. `register_effect`
returns an opaque handle for closure-style cleanup; `release_effect` runs that
cleanup early, and an unknown or already released handle reports `stale`.

The manifest declares the native loader, the packaged member, and the same
submod metadata the descriptor exports:

```toml
[entry]
loader = "native"
native = "lib/x86_64-linux/libexample.so"
symbol = "refrain_mod_main"   # optional

[submods.example]
provides = ["refrain:data.packs"]

[submods.consumer]
config = "refrain::core::block_pos"

[submods.consumer.requires."refrain:data.packs"]
version = ">=1.0.0"
mode = "exclusive"
optional = false
```

A mod that declares no `[submods]` table has one default submod with its own
id. The descriptor's submod ids, requirements, provided services and config
schema must match the manifest metadata exactly; missing, duplicate or
mismatched submod declarations fail with an `invalid_argument` diagnostic
naming the symbol and submod. Entry ABI 1 callback descriptors are rejected
with `version_mismatch`: the entry header has no load or unload callback fields
and no per-mod user pointer.

The native loader reads the member from the installed package (verifying it
against the install receipt), copies it into a private host directory the
dynamic loader can open, and validates the descriptor `struct_size`,
`abi_major` and submod table before activation. Each enabled submod is mounted
as a Montage activation on a child scope; its `apply` receives the effective
overlay configuration text, and the submod's overlay configuration namespace
`mod/<mod_id>/submod/<local>` is published as an effect and cleared when the
activation stops. A disabled submod is not activated. Reloading a mod stages
the replacement activation beside the running one, publishes the new provider
generation at the commit and then stops the old activation, unwinding its
effects last-in-first-out; submods whose required provider generation changed
are stopped and re-applied in dependency order. The shared library stays mapped
for the process lifetime and retired mappings are counted per mod, which is the
loader's `retire` semantics.

A first-time staged install of a multi-submod native mod whose submod requires a
service provided by a sibling submod that is not already active in the
committed composition is refused; install it at startup or reload after the
provider is active. Staged reloads of an already active service bind the
committed provider during staging and rebuild the dependent submods after the
commit.

## Host runtime

The server exposes a stable runtime API to mods through sealed services.
`refrain:host.core` is registered by the host bootstrap before any mod factory
runs; it covers logging, time, host memory, read-only config namespaces, service
lookup/registration and reversible effect registration/release. During a native
submod `apply`, provider registrations and `register_effect` cleanup callbacks
belong to that activation and unwind in last-in-first-out order when it stops;
a disposer failure is recorded and quarantines the activation instead of
skipping the remaining disposers. Releasing an effect handle is legal only
from the owning submod's `apply`; a release from another mod or submod, outside
the active apply context, or off the owning thread reports `permission_denied`
and leaves the handle live for retry. A mod that keeps a provider lookup across ticks uses
`query_service_handle`, which returns the provider table together with the
committed `(service, instance)` generation, and re-checks it with
`validate_handle` at each tick boundary. A replaced or retired generation
reports `stale`, and the mod re-queries instead of calling the table it cached;
the sealed host tables report generation zero because they never change.
`query_service` stays the process-lifetime form for those sealed tables and
for providers a caller uses only within one call chain. `refrain:host.platform` adds random-access files,
read-only mmap and crash annotations; file handles are host-owned and
single-threaded. `refrain:host.kernel` adds background jobs and a process-local
event bus; job callbacks run on host workers and event callbacks run on the
publishing thread. `refrain:host.metadata` exposes the generated schema
metadata (types, fields, enum values and contract versions) as read-only data;
it is not C++ `reflect<T>`. Rust bindings for the sealed host contracts are
generated under `sdk/generated/rust/refrain_host.rs`. `refrain-server --config-dir <dir>` mounts `refrain.toml` as `host`, the
sibling `<name>.toml` files as their namespaces and `mods/<id>.toml` as
`mod/<id>`; without the option no namespace is mounted and config reads return
`unsupported`. The effective overlay configuration of an external mod's
manifest submod is exposed as the in-memory namespace
`mod/<mod_id>/submod/<local>`, while `mod/<mod_id>` keeps its file-backed
namespace; a mod reads both with the same `config_get_*` calls. A loader that
reads its namespace during load sees the publication before the host loads the
package; a native submod's publication and clear are effects of its activation,
so the document is present while the activation is active and cleared when it
stops. Built-in server submods
declare their configuration schemas under `schema/server/submods.rsc` and apply
the effective overlay table to the registrations they own. A sealed service is
not a gamepack provider: a mod cannot declare it in `[provides]` or replace it
through `register_provider`. The C ABI
and C++ wrapper are generated from `sdk/idl/refrain/host/core.ridl`, so host
code and mods share the same versioned contract definitions.

Event metadata generated from RIDL carries each event's declared dispatch mode
(`<EVENT>_DISPATCH` in the C header, `event_traits<T>::dispatch` in C++ and an
entry in the generated event catalog). `refrain:host.kernel` exposes
`event_subscribe_mode` and `event_publish_mode` alongside the mode-less
entries: the host validates the requested mode against the catalog and rejects
an unknown event type or a mismatched mode before any callback runs.

## Installing mods

Every external mod is installed into a content store before it can load. The
store layout is:

```text
<store>/
  mods/<id>/<version>.json          install receipt (the load source)
  mods/pins/<id>.json               pinned signer of a mod id
  content/blobs.idx                 content-addressed blob table
  content/segments/*.rfseg          sealed segments for small members
  content/resolutions/<composition>.idx   published content index
  content/.staging/                 install transaction debris (self-healing)
```

Install one package:

```bash
refrain-tools mods install package.rfmod --store /path/to/store \
    --key-hex <3904-hex-public-key> --key-id first-party
refrain-tools mods installed --store /path/to/store
```

`--content-store <dir>` enables the same store for the server. Packages placed
in the inbox (`<store>/mods/inbox` by default) are verified, unpacked into a
staging directory, committed to the content-addressed store and recorded with a
receipt; the startup bootstrap then publishes one resolution index from the
installed receipts and may run a mark-sweep GC.

An install is one transaction:

1. verify the package (structure, per-file BLAKE3, ML-DSA-65 signature);
2. check the update policy (see below);
3. unpack the verified members into `<store>/content/.staging/<id>-<version>-...`;
4. commit the members to the CAS in one batch;
5. publish the merged blob table and re-encode the resolution indexes;
6. write the receipt (the commit point: an install exists exactly when its
   receipt does);
7. write or refresh the signer pin;
8. remove the staging directory.

A crash or failure never leaves a half install: the previous receipt is
untouched and the next install prunes a staging directory whose owner process is
gone. Reinstalling the exact archive digest of an installed `(id, version)` is a
no-op.

An install changes the receipt catalog, not the gamepack: `gamepack.toml` is
never edited by an install or an update. The composition is resolved again on
the next start, and because discovery is on by default the installed mod is part
of it. That resolved set is recorded in `mods.lock`, so an install that changes
it is drift until the lock is refreshed:

```bash
# 1. install or update the package
refrain-tools mods install package.rfmod --store /path/to/store
# 2. refresh the lock from the same resolution the server uses
refrain-tools mods lock -g gamepack/gamepack.toml --mods /path/to/store \
    --image build/Release/generated/builtin.image \
    --lock gamepack/mods.lock --write
# 3. start; the composition is verified against the lock
refrain-server --gamepack gamepack/gamepack.toml --content-store /path/to/store
```

On a deployed server without a built-in image file, step 2 is
`refrain-server ... --update-lock --check`, which resolves the composition and
exits before opening a world or a port.

The receipt is one schema, `refrain.mod-receipt/1`. It records the package
identity and digests, the signer identity (`key_id` and the BLAKE3
`public_key_fingerprint` of the verifying key), the policy that accepted the
install, the audit fields `installed_at` and `installer_version`, the
host-observed `origin` and one `path`/`size`/`blake3`/`mode` record per installed
file.

A store written by an older development build carries receipts with the retired
`refrain.mod-receipt/2` schema. They are not migrated: parsing fails closed, so
the runtime refuses the store and names the unsupported schema. Reinstall the
packages to recover it: remove the old `mods/` receipt tree and run
`mods install` for each package, which recreates the receipts with the current
schema and reuses the content blobs already in the store.

## Hot lifecycle

A running server can install, uninstall and reload a mod while the composition
keeps ticking. The unit of change is a composition **epoch**: a complete
provider-generation set that is built while the server runs and switched in one
atomic step at a tick boundary.

```text
staged -> active -> quiescing -> retired -> removed
```

- `staged`: the package is resolved and its loader instance is built, but the
  running composition does not call it yet. A failure here is rolled back and
  leaves the committed epoch untouched.
- `active`: the mod's providers belong to the committed registry generation;
  callers hold generation-stamped handles.
- `quiescing`: the generation stops accepting new calls. The lifecycle waits a
  bounded time (five seconds) for calls that are already inside it.
- `retired`: the mod's activations stopped and their effects unwound (or the
  mod was quarantined) and the generation's handles fail as `stale`. Native
  code may still be mapped.
- `removed`: the composition record and the install receipt are gone; content
  garbage collection may reclaim the package blobs.

Staging does the slow work outside the tick: reading the package, verifying a
receipt, opening a shared library, building the replacement provider table.
The publish is one call at the next tick boundary (the server runtime commits
before the tick body). It swaps every staged provider slot at once, advances
the composition epoch, stops the retained activations (unwinding their effects
last-in-first-out) and retires the old generations. No package or store I/O
happens inside the tick.

### Restart-required mods

Not every mod can be hot-switched. A contract declares the `restart-required`
capability in its RIDL metadata when its live state has no hand-over path. The
runtime lifecycle catalog binds each generated service capability string to a
short key and a blocker explanation; the host refuses a change before staging
when a retiring or added slot matches a restart-required contract by canonical
id or gamepack short key, and names the service and its blocker. Gamepack
manifests name services by id or short key rather than carrying capability
metadata. Adding a service still requires a catalog row, and a compile-time
check rejects generated service contracts missing from the catalog.

The contracts that declare `restart-required`, with the live state that blocks
replacement:

| Service | Short key | Blocker |
| --- | --- | --- |
| `refrain:sim` | `sim` | The tick loop holds live simulation state and the replay cursor |
| `refrain:world` | `world` | The tick loop holds live chunk, entity and block-entity objects |
| `refrain:storage` | `storage` | Open region files and the write-ahead queue hold uncommitted world edits |
| `refrain:net.protocol` | `protocol` | Open connections hold protocol framing and packet codec state with no hand-over contract |
| `refrain:net.session` | `net.session` | The provider holds live connection authentication, transport binding, current profile and per-connection menu state |
| `refrain:transport` | `transport` | The provider holds live listeners, connection queues and transport stop state |
| `refrain:runtime` | `runtime` | The runtime provider owns the tick loop, console and maintenance workers |

A change is also refused when the mod

- runs statically linked code (the `builtin` loader declares
  `restart_required`), or
- provides a package-provided loader declared in `[loaders]`: the loader
  provider is part of the bootstrap composition, a staged composition cannot
  change the loader plan, and the provider cannot be unloaded or reloaded
  while the process runs, whether or not it has live guests. There is no
  loader state hand-over; the process must restart.

Leaf services, data-only mods and providers behind a `clean` or `retire` loader
are hot-swappable: staging builds the replacement, `commit_epoch` quiesces the
retiring slots and drains in-flight leases, and the atomic registry switch
publishes the new generation. A failed quiesce or commit resumes the quiesced
slots and aborts the staged change, leaving the previous provider active at the
same epoch; a drain timeout is not a rollback, it quarantines the retiring mod
and advances the epoch with stale handles for its old generation. A mod that
other active mods still require cannot be uninstalled; uninstall or reload the
dependency first.

### Data-only content reload

A data mod contributes a `data/` tree and no code. Its documents (recipes, loot
tables, advancements, worldgen documents, structure templates and tags) are the
datapack content layer, not the composition, so they reload on their own path:
`mods reload-data` (console or op `/mods reload-data`) rebuilds the layered
content view from the same stack the server came up with, loads and validates
it off the tick, and publishes it at the next tick boundary. Readers take the
live snapshot once per tick, so the previous view stays mapped until the last
reader drops its snapshot and a tick that started on it finishes on it.

The gate is `[lifecycle] hot_reload_data` in `config/mods_admin.toml`, off by
default. A failed rebuild rolls back: the live generation stays and the error
names the layer and the path, which makes a broken edit visible without taking
the server down.

Chunk generation reads the published generation. When a publish advances it, a
tile worker composes the view over the installed game-data directory and builds
a new generator for the newest generation; the generator it replaces finishes
the tile it was producing, so no tile ever mixes two generations. Tag documents
merge with the datapack rules for every tag kind: `"replace": true` clears the
installed values and the lower view layers, otherwise the values append, so a
biome tag keeps the installed values a feature predicate or structure match
needs unless the view replaces it. A view that changes no document chunk
generation reads produces byte-identical chunks. The merged tree is a temporary
directory removed when the last generator that captured the generation is
destroyed, and a leftover tree from a crashed process is swept when a process
first materializes a content generation. The experimental per-chunk scheduler
keeps its boot content because its frozen shared block-state table cannot be
rebuilt safely; the service reports that capability, so a registry-document
reload is refused with restart required named for that path instead of
publishing a generation nothing rebinds. The tile path reloads.

Block, item and entity registry documents become immutable registry generations:
the entry ids of a generation are assigned per registry kind in content-key
order and each entry records its document digest, a snapshot keeps the
generation it started with, and a published change advances the generation for
chunks generated afterwards. The mapping is a data-layer identity: chunk
generation resolves block names on demand from the reloadable worldgen documents
and tag documents, and a stored palette keeps canonical block-state keys, not
numeric ids, so existing chunks need no remap and no registry document change is
generation-observable by itself. A registry document path that cannot define an
entry is refused as restart-required. A pack that ships `tables.rvtb` or
`protocol_registry.json` changes the numeric identities the runtime froze at
startup, so that class is refused with `restart required` and the changed files
are named; a pack that changes both classes is refused as one unit. Mod code and
the provider composition are the other half of a reload and go through
`mods reload <id>` and `hot_reload`, not `hot_reload_data`.

### Entity type contributions

Protocol entity type ids come from the tracked `minecraft:entity_type` registry
and from contributions the runtime provider supplies for the run. A provider of
`refrain:runtime` populates `server_run_options::entity_types` in
`refrain/mod/handoff/server_runtime.hpp` with `entity_type_contribution`
entries declared in `refrain/mod/handoff/entity_type_contribution.hpp`, each a
namespaced resource location and an unsigned 32-bit protocol id.
The runtime builds one table from the vanilla entries and these contributions
before the listener starts; a malformed name, a protocol id above the signed
32-bit packet range, a name or id that collides with another entry, unavailable
vanilla tables, a missing entity type registry, or a vanilla registry without
the player type fails startup.
Player broadcasts and free-entity metadata synchronization resolve their
protocol type ids from this table, and entities of a contributed type use the
same spawn, metadata and removal projection as vanilla free entities.

A different runtime provider is a restart-required service, so changing its
contributions takes a server restart. A data pack's entity registry documents
are data-layer generations and do not add protocol entity types. The
first-party runtime provider leaves the contribution list empty; a mod that
adds an entity type must also provide the matching client registry so the
client resolves the same numeric id.

### Native retire and quarantine

A shared library is never `dlclose`d during live replacement: a call that started
before the epoch switch may still be inside the old mapping. A reload
materialises the replacement `.so` from its install receipt into a new unique
path, opens it, and retires the old mapping after the commit. Retired
`dlopen` handles are kept in the host's retired-library list until the host is
destroyed, when the vector's destructor releases the retained handles; no live
replacement calls `dlclose`. Each retired generation counts toward the per-mod
retirement cap, including a library retired by a failed reload or quarantine.

The default cap is eight retired native generations per mod, configurable by the
embedding with `host::set_native_retire_limit`. A reload or uninstall is refused
with `unsupported` when retirement would exceed the cap, naming the retired
generation count and that a server restart is needed; the active provider and
the composition epoch are unchanged. With a limit of two, for example, two
successful reloads retire two generations and the third reload is refused; a
failed reload also consumes one generation, so two failed reloads at the same
cap leave only one further attempt. Restarting the process rebuilds the host
with an empty retired-library list and a zero generation count.

A mod whose effect disposal reports a failure, or whose in-flight calls do not
drain within the bounded wait, is **quarantined**: the host records the
disposal failure, still unwinds the remaining effects in reverse order after a
failed disposer, never calls the mod again, and refuses to install or reload
that id until the process restarts. A drain timeout quarantines instead of
silently continuing to call an implementation whose lifetime can no longer be
proven.

Script loaders declare `clean` unload: destroying the guest runtime releases
its state completely, so they never accumulate retired mappings. The `wasm`
loader is hot-swappable when built and refuses packages in a build without the
runtime; the `lua` loader is an explicit fail-closed provider because no Lua
runtime ships with the server.

### Registry epochs and stale handles

The service registry keeps `(service, instance) -> provider generation`.
Sealed host services stay frozen forever; ordinary services accept a staged
activation, a staged retirement or a replacement candidate. `quiesce` marks a
slot so `acquire` and `query` fail with `stale` for new calls while existing
leases continue; `resume` reverses it on rollback. `drain` waits up to the
configured bound for the outstanding leases to finish, and a timeout leaves
the retiring mod quarantined rather than calling an implementation whose
lifetime can no longer be proven. Callers read a handle with its generation and
re-check it (`service_registry::validate`) when crossing a composition
boundary; a handle from a retired generation returns `stale` instead of
reaching freed code. Normal tick-path calls are direct vtable calls; the
generation check is a per-boundary check, not a per-call lookup. The sealed
host core ABI exposes the same state to mods:
`query_service_handle` returns the table with its generation and
`validate_handle` answers `stale` when the cached generation was replaced, so
a mod does not need in-process registry access to detect a hot reload. An
in-process consumer that keeps a table across ticks caches it through
`mod::provider_cache` and refreshes the cache at the tick boundary.

The composition epoch and a BLAKE3 digest over the committed mod generations,
provider generations and gamepack identity are part of the audit record, so a
run with hot changes can be told apart from an identical static composition.

### Application API

`app::mod_lifecycle` is the shared service the command surfaces call. It offers
`install(path)`, `uninstall(id[, version])`, `reload(id)` and `commit()`:

- `install` runs the content-store install transaction, re-resolves the
  catalog and stages the new composition. A refused staging step leaves the
  package installed, so the next server start loads it;
- `uninstall` stages the removal first and deletes the install receipt only
  after the staging step accepted it;
- `reload` rebuilds the active generation from its installed package;
- `commit` is what the tick loop calls; the command layer never publishes an
  epoch by itself.

`make_mod_lifecycle_port()` adapts the service to the shared command service's
`mod_lifecycle_port`. The command layer keeps parsing, permission checks,
durable store transactions and audit; the port stages the running-composition
half and reports that the change publishes at the next tick boundary. The
server composition root builds the service from the running host and the
catalog it resolved (content-store roots and the effective auto-scan policy)
and wires the port into `mod_management_context.lifecycle`; the runtime commits
staged changes at the next tick boundary. A server without a loaded host or a
content store leaves the port empty, and the `mods` commands then report that
the running composition was not changed instead of simulating one.

## Trust, signatures and updates

Install-time policy lives in server configuration, not in command-line flags:
`config/mods.toml` is read before the startup bootstrap and every `mods install`
takes it with `--policy-file`. The command line can override individual values
for one invocation.

```toml
[signature]
require = true            # reject unsigned packages / unknown signers
policy = "strict"         # or "trusted-any" for a self-hosted store

[trust]                   # trust anchors, key id -> ML-DSA-65 public key hex
"first-party" = "<3904 lowercase hex characters>"

[install]
allow_downgrade = false
replace_same_version = false
keep_signer_pin = false

[rotation."example.mod"]  # explicit signer rotation allowlist
old_key_id = "example-2025"
new_key_id = "example-2026"
```

The built-in default is the production default for the server and for
`refrain-tools mods install`: a trusted signature is required and updates are
strict. With no `--policy-file` the tool applies that default and prints the
policy it used, so a missing policy file cannot be mistaken for a lax one. A
development store that installs unsigned packages opts out explicitly with a
policy file that sets `require = false`.

Update semantics are Android-style:

- **Signer continuity.** The first signed install pins the signer for the mod
  id: the receipt records the key id and the BLAKE3 fingerprint of the
  verifying public key, and `mods/pins/<id>.json` records the pin. A later
  version must carry the same key id and fingerprint. A different signer is
  rejected unless a `[rotation."<id>"]` allowlist entry names the exact
  transition; the rotation moves the pin to the new key. `policy =
  "trusted-any"` accepts any trusted signer instead.
  A signed install accepted without a configured trust anchor records the key
  id but no fingerprint (the key bytes were never checked against an anchor),
  so configure the anchor to pin the key material as well as the name.
- **Signed state.** A signed mod cannot be updated by an unsigned package.
  Updating an unsigned mod with a signed package is allowed and pins the signer.
- **Version monotonicity.** A version lower than the highest installed version
  is rejected; `--allow-downgrade` accepts it for one run (audited).
- **Same-version content identity.** The same `(id, version)` with a different
  archive digest is rejected; `--replace-same-version` accepts it (audited).
Every override prints an audit line naming what was accepted.

## Updating and uninstalling

```bash
# Update: the same command, a newer package.
refrain-tools mods install newer.rfmod --store /path/to/store \
    --policy-file config/mods.toml

# Uninstall one version, or every installed version of the id.
refrain-tools mods uninstall my.mod@1.0.0 --store /path/to/store
refrain-tools mods uninstall my.mod --store /path/to/store

# Reclaim the now-unreferenced blobs.
refrain-tools content gc --store /path/to/store --apply --allow-empty-roots
```

The commands above operate on an offline store. The same operations are
available against a running server through `app::mod_lifecycle` (the command
surface calls it): the package is installed or the receipt removed immediately,
and the composition change is published at the next tick boundary. Native code
reloaded at runtime accumulates retired mappings as described in
[Hot lifecycle](#hot-lifecycle).

Uninstall removes the receipts and, for the last installed version, the signer
pin (`--keep-signer-pin` keeps it so a reinstall must use the same signer). The
CAS is append-only: the blobs stay until the next mark-sweep GC runs with no
root pointing at them. `--allow-empty-roots` is required when nothing is
installed any more, because an empty root set by accident would otherwise look
like a request to wipe the store. Uninstalling changes the resolved set, so
refresh `mods.lock` exactly as after an install; the next start reports the
removed mod as drift until it is refreshed.

## Managing mods on a running server

The server exposes the same catalog from its console and from the
`refrain.mods.admin`-gated `/mods` command, and both call one application
service, so a result, an error or an audit entry is identical whichever
frontend ran the command:

```text
mods list
mods installed
mods verify package.rfmod
mods install package.rfmod confirm
mods uninstall my.mod@1.0.0 confirm
mods reload my.mod
mods reload-data
mods trust
mods trust pin my.mod confirm
mods trust clear my.mod confirm
```

The management service reads the install/trust policy from the same
`config/mods.toml` the startup bootstrap uses, so a runtime install cannot
accept a package the next start would reject. `config/mods_admin.toml` holds
the hot lifecycle gates (`[lifecycle] hot_install`, `hot_reload`,
`hot_reload_data`). Who may run the in-game command is the
`refrain.mods.admin` permission node: grant it in `config/permissions.toml`,
either by listing the player in `[ops].players` or with a `[grants]` entry. The
console frontend is unconditional. The old `[admin] operators` list is not
read; a stale table is ignored with a warning so an old allowlist never
silently becomes a grant. The hot gates default off: installing or
uninstalling changes the content store at
once, but the running composition picks the change up on the next start unless
the gate is enabled. A hot install only publishes a mod the composition
resolves: with discovery on that is every trusted installed mod, with
`--no-auto-scan` the gamepack has to list it, otherwise the receipt stays
installed for the next start. A store change does not rewrite `mods.lock`; the
next start verifies the lock and reports the change as drift until it is
refreshed.

`install`, `uninstall` and the trust changes require the literal `confirm`
argument; `--dry-run` reports without writing store state. Every operation,
including a refusal or a failure, writes one structured audit line through the
`mod-audit` logger with the actor, the action, the mod id/version, the package
digest, the signer key id, the policy and the result.

[Running a server](running.md#mod-management) documents the console and
in-game command tables, the permission node and the configuration defaults.

## Content store

`refrain-server --content-store <dir>` enables the content store. The startup
bootstrap scans the inbox, installs packages, publishes one resolution index per
composition and can garbage-collect unreferenced content.

`--content-gc off|dry-run|apply` selects the startup policy. In `apply` mode the
deletion queue is drained by a background worker; the tick thread never unlinks
files.

## Built-in image

The build packs the mods selected by the build profile into a single
deterministic image:

```bash
refrain-tools builtin image --mods mods --mod refrain.data.vanilla \
    -o build/Release/generated/builtin.image
```

`--mod <id>` (repeatable), `--mod-list <profile.toml>` and `--profile <name>`
select the included mods; without a selection every manifest in the tree is
packed, which the tooling fixtures use. The image is embedded in the server
binary. A deterministic build produces the same image bytes, which the test
suite and the profile consistency check rely on.

## See also

- [Schema compiler](schema.md) for RIDL service declarations and the generated
  C ABI and C++ wrappers a provider implements.
- [Running a server](running.md) for the CLI flags, configuration namespaces and
  content-store options that load a composition.
- [Architecture](architecture.md) for the composition and contract model in
  context.
