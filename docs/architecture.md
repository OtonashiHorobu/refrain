# Architecture

Refrain is a server-first implementation of the Minecraft Java Edition 26.3
protocol and world model. The code is layered so that platform code, contract
definitions and gameplay modules can evolve independently.

## Layers

| Layer | Path | Responsibility |
|---|---|---|
| Platform | `include/refrain/platform`, `src/platform` | files, memory mapping, threads, processes, dynamic loading |
| Kernel | `include/refrain/core`, `include/refrain/kernel`, `src/core`, `src/kernel` | errors, logging, time, memory, jobs, events, configuration, I/O, async, service registry, crash reporting |
| Montage | `include/montage`, `src/montage` | composition runtime: scopes, reversible effects, submod descriptors, activation and scoped async task groups with cancellation and bounded drain under the `montage` namespace |
| Contracts | `sdk/idl`, `sdk/generated` | RIDL service contracts, generated C ABI and C++ wrappers |
| Data | `include/refrain/data`, `src/data` | datapacks, registries, resource store, content-addressed store, cook artifacts |
| World | `include/refrain/world`, `src/world` | RWF world storage, chunk codec, Anvil import and export |
| Worldgen | `include/refrain/worldgen`, `src/worldgen` | datapack documents, biome sources, terrain, carvers, features, structures and templates |
| Simulation | `include/refrain/sim`, `src/sim` | runtime world, block registry, entities, inventory, tick loop, replay |
| Mods | `include/refrain/mod`, `src/mod` | manifests, gamepack composition, discovery, resolution, loading, provider registry, static mod registry, startup content |
| Session | `include/refrain/session`, `src/session` | player table, entity visibility/movement, chunk subscriptions |
| Server runtime | `include/refrain/server`, `src/server` | headless tick loop, console, watchdog, per-namespace TOML configuration |
| Application | `include/refrain/app`, `src/app`, `src/main` | composition root, service layer shared by the CLIs, CLI entry points |
| Tools | `tools`, `src/main/tools.cpp` | schema compiler, world conversion, packaging, diagnostics |

A module may include the public headers of the layers below it. Generated
headers are checked through the public headers they include, so a generated
header cannot smuggle a lower layer into a higher one. The platform layer has
no dependency on the kernel; the kernel has no dependency on data, world or
simulation code. The foundation header `include/refrain/error.hpp` is available
to every layer, including the platform layer. `include/refrain/reflect.hpp`
depends on third-party reflection libraries and is not part of the platform
layer.

Each CMake target declares its include layer through its own module directory
and the transitive closure of its `refrain-*` link dependencies. The
`tools/check_include_layers.py` guard checks every hand-written source and
header, including test support headers, against that declared layer and fails
offline CI on an undeclared include or a reverse link. First-party mods compile
against `include/refrain/mod/handoff/` and never
include `refrain/server/` headers. The server runtime links the application
services, while the application layer never includes or links the server
runtime; server-owned declarations that the application layer needs live under
`include/refrain/app/`, with compatibility forwarding headers in
`include/refrain/server/`.

## Contracts

Services are declared in RIDL under `sdk/idl/`. The schema compiler emits a C
ABI header, a C++ wrapper header and reflection metadata into `sdk/generated/`.
Every service carries a version, side, thread affinity, composition mode and a
set of provided service keys.

A provider implements the C vtable and registers the service key. Consumers
receive a type-safe C++ wrapper that checks the ABI version and copies struct
sizes at the boundary. Structs crossing the boundary start with a `struct_size`
field; slices are borrowed views valid for the duration of a call.

Calls return `refrain::status` or `refrain::result`; error codes are part of the
contract. Exceptions never cross a contract boundary.

The composition mode of a service decides how many providers may be active:
`exclusive` (one), `instanced` (one per instance name), `chain` (wrappers that
forward selectively). `sealed` is the host-owned mode: the process bootstrap
registers the only provider before mod loading, and a gamepack or mod cannot
select or replace it.
The sealed host services (`refrain:host.core`, `refrain:host.platform`,
`refrain:host.kernel` and `refrain:host.metadata`) are the stable runtime API
offered to mods.

The first-party server does not resolve the `refrain:data.packs` service; it
reads its configured data roots directly. The contract remains published for
out-of-tree providers, and new in-tree runtime code must not call it.

## Composition

A gamepack selects one provider per service and lists the mods to load. Each
mod carries a `manifest.toml` with its identity, dependencies and provided
services. The loader resolves the dependency graph, orders providers, checks
versions and ABI compatibility, then activates the composition.

First-party mods are linked into the server binary and register through the
static mod registry. Their data, assets and scripts travel in a deterministic
RFSI image embedded in the binary. External packages use the same manifest
model and are installed into the content store.

### Composition epochs

The active composition is not frozen for the process lifetime. Sealed services
(`refrain:host.*` and the mod loader bootstrap) are sealed permanently, while an
ordinary service can be replaced in epochs: a new provider generation is staged
as a candidate, activated without publishing it, and then committed atomically
at the next tick boundary. Each `(service, instance)` slot carries a
monotonically increasing generation; callers cache a generation-stamped handle
for the tick and a handle from a retired generation fails with `stale` instead
of reaching code that is being unloaded. In-process callers read that handle
from the registry; a mod reads it from the sealed `refrain:host.core` table
through `query_service_handle`, and `validate_handle` answers whether the
cached generation is still committed.

Staging is the IO half (read and verify the package, open a shared library,
build the provider table) and runs on the command/installation thread. The
commit is the tick half: it swaps the staged slots, advances the epoch, drains
in-flight calls with a bounded wait and stops the old generations' activations,
unwinding the effects they registered last-in-first-out.
A failed staging attempt rolls back to the previous epoch. Native libraries are
never unloaded from the process; retired mappings are counted per mod and
capped, after which a reload requires a restart.

The composition epoch and a digest over its mod/provider generations are part
of the audit record, so a run with hot changes can be distinguished from a
static composition with the same mods.

### Built-in server submods

The headless server is a first-party static mod whose internal wiring is
mounted as submods on the composition scope: console commands, session
lifecycle observers, server-list and tab providers, world and entity broadcast
wiring, chunk streaming and the command bridge. Each submod registers through
reversible effects; its registrations return handles that the activation
unwinds in reverse order when it stops, so a stopped or reloaded submod leaves
no live listener, tick hook, schedule, provider slot, command or session
observer behind. Provider slots hold immutable snapshots: a network I/O thread
keeps the snapshot it loaded while a reload publishes or clears the slot, so a
reader never observes a callable being replaced. Stopping chunk streaming
releases the viewport tickets it pinned before detaching the streamer.

A provider replacement at an epoch commit stops the affected submods and their
dependents in reverse activation order, unwinds their effects, then re-applies
them in activation order with the refreshed service handles. A disposer that
fails still lets the remaining effects unwind; the activation whose teardown
failed becomes quarantined while unrelated activations keep running.

Each built-in submod declares a generated configuration schema under
`schema/server/submods.rsc`. Its apply callback parses the effective overlay
configuration table and applies it to the registrations it owns: the console
submod gates command registration, the session submod gates join and leave
observers, the status, tab and command submods gate their provider slots (the
tab submod gates its encoder slot separately), the broadcast submod sets the
world-time tick interval, and the chunk submod sets the chunk tick interval. A
zero tick interval is rejected at activation instead of disabling the hook.

### Scopes and configuration overlays

The composition scope tree gives each world and each player session its own
binding domain. World and session scopes are children of the server scope and
inherit its bindings, determinism domain and isolation rules. A scope may name
another thread of the same determinism domain as its affinity, so a per-world
tick thread can own its world composition without changing the threading model
of the composition runtime. A service contract declares where its binding may
live (`scope = global | instanced | per_world | per_session`, default `global`)
and whether a scope may isolate it (`isolatable`, default `true`); the resolver
rejects a per-world binding outside a world scope and a per-session binding
outside a session scope with `permission_denied` at bind, resolve, isolation
and activation time. Server-scope siblings never see each other's bindings, and
each scoped composition commits its own epochs: a provider replacement rebuilds
one world's submods without touching another's.

Ordered configuration layers sit above the gamepack composition: a distribution
base, the server configuration, a world override and a user-local override. A
layer replaces one submod's configuration table or enable state as one unit;
values are never deep-merged across layers. Every layer is validated against
the generated schema of the submod it targets before any state is applied, and
an invalid layer fails as a whole with the offending field path. The effective
deviations (a disabled submod or a non-empty configuration) enter the
composition digest used by world identity and audit, so the digest changes only
when the effective composition changes; a shadowed or no-op layer leaves it
alone, and a digest mismatch fails closed.

An external mod with manifest submods receives its effective overlay
configuration through the host config store namespace
`mod/<mod_id>/submod/<local>`, leaving the existing file-backed `mod/<mod_id>`
namespace untouched. The namespace is published before the host loads the mod,
so a mod can read it during initialization, and its override layer is cleared
when the submod activation stops while the namespace stays mounted.
An overlay configuration for an external manifest submod fails closed when no
host config store is attached. An external mod whose manifest submods are all
disabled is removed from the load plan before host activation, so none of its
provider slots become active.

## Network

The network stack is split along three contracts:

- `refrain:transport` moves bytes. Providers declare reliability, ordering,
  message orientation, MTU and backpressure. The bundled provider is TCP.
- `refrain:net.protocol` turns bytes into packet ids and payloads. A provider
  declares an edition/family descriptor, canonical and accepted versions,
  required transport capabilities, framing/compression/encryption and the
  optional `tab_codec` extension. Packet semantics and the connection state
  machine stay in the network session shell; protocol providers do not own
  world or player state.
- `refrain:net.session` resolves offline and online player profiles. Online
  mode uses it for the `hasJoined` check; offline mode does not require a
  provider.

`refrain:net.session` has one ownership boundary: the profile methods own
authentication identity only, and the menu methods own per-connection
container-menu state and events. Network login calls the profile methods and
keeps no menu state; menu callers run on the simulation thread and keep no
authentication state. The provider keeps the two states under separate locks.
Neither the admin surface nor the content object model owns either state.

Session presentation and observation are optional feature services, never
network code:

- `refrain:session.status` supplies server-list description, online and max
  counts.
- `refrain:session.tab` supplies tab-list header and footer.
- `refrain:session.lifecycle` receives player join/leave and per-tick notifications.

The runtime enumerates every active instance in deterministic order. An empty
service list keeps the static `network.toml` status, sends no tab packet and
dispatches no lifecycle events.

The stable C++ facade for the current wire version is
`include/refrain/protocol/current.hpp`. Session and server code include this
facade; only protocol providers and client tooling name a concrete version.

Version acceptance is contract data at every hop. A codec states a canonical
protocol number, an accepted-version range and its game release; the handshake,
the status reply and the client tools read those three values instead of
comparing against a number of their own. The range grammar is a
comma-separated list of decimal versions and inclusive `low-high` spans, shared
with the world-data migration window, and each bound must fit a 32-bit version:
an unparsable declaration yields no identity, so a broken provider cannot admit
a client on an unknown wire format. A provider that names a canonical version
but states no range means that version alone. A provider-backed codec derives
its advertised range from what this build can actually serve: a provider whose
descriptor extends past the facade's range is bounded by it unless the
descriptor declares a translation capability, and each candidate version is put
to the provider's own predicate, so identity is either complete or absent rather
than half-kept. The status reply carries the
resulting range as its `protocol_window` field and the same numbers the
handshake consults, which keeps the server list and the handshake in agreement:
a client never invites itself to a version the reply promised.

One protocol provider instance serves a listener, so a server speaks exactly one
version range. Cross-version play is a translation capability rather than a
negotiation the session shell can perform: a translator needs the packet
identity of both editions, and a provider advertises only the range it can
encode. A future multi-version server therefore registers one provider per
supported range and selects by the version the client states in its handshake;
the accepted-version predicate and the advertised window are the hooks such a
composition supplies, and no change to the session shell is needed to feed one.

### Session layer

`refrain::session` owns gameplay-side player and entity state:

- `play_session`: connection-scoped player records, entity id allocation,
  movement/health/game-mode updates, per-player inventory slots, visibility.
  Movement is a request: the runtime validates it against the simulation's
  authoritative record and sends the position back when it is rejected.
- `chunk_tracker`: viewport changes and pending chunk subscription requests.

Player records live where the active world port keeps them. The first-party
composition runs the simulation in this process, so `play_session` forwards
every read and write to the simulation's player table without a copy. A
composition reached through the contracts keeps the table inside the provider:
the session's store holds a value projection refreshed by one bulk read per
tick (`player_count()` plus the indexed accessor) and turns the mutation calls
into the provider's connection-addressed player calls. Health, game mode, the
ground flag and movement are written through those calls; inventory slots are
read and written through the inventory calls, with pending local changes pushed
slot by slot before each refresh so a provider-side edit is preserved. Either
way a packet's connection lookup is answered from the session's view, not by a
provider call per packet, and the runtime never holds a pointer into a
provider's table across calls.

The network shell reports neutral events (`player_join`, `player_leave`,
`movement`, `player_input`, `flight`, `teleport_confirm`, `attack`,
`animation`, `play_ready`, `view_distance`, `held_slot`,
`start_destroy_block`, `stop_destroy_block`, `abort_destroy_block`) and
provides a raw packet sink plus the gameplay packet senders (teleport, health,
experience, death screen, entity events, destroy-stage animation). It does not
decide which entities exist, who can see them, how much health a player has, or
when a chunk view changes.

## World storage

RWF v1 is the native world format. A world directory holds a header, world
metadata, a world-level block palette, dimension dictionaries, region files and
auxiliary object stores.

Region files use a 4 KiB header, two 36 KiB index pages written alternately, and
an append-only data area of compressed records. A record holds the chunk
sections, block entities, generated entities, biomes and light. The world
palette maps canonical block-state keys to compact identifiers; it is
append-only and compacted only by an offline rebuild.

A generated entity record keeps the fields the reference chunk entity compound
carries — the type, the world position, the body rotation, the block position —
apart from the remaining template data components, which stay opaque NBT. The
list is sorted by position, and a column without entities omits the record
field, so an entity-free column keeps the record bytes (and the semantic hash)
it had before the field existed and an older world stays readable. The Anvil
conversion writes the list back as the chunk `entities` compound and reads it
from there, so RWF to Anvil and back preserves the generated entities.

Anvil import and export convert between RWF and the vanilla region layout,
including zstd and LZ4 compressed regions, block palette keys, block entities,
biomes and light. The conversion is lossless for the fields the format carries.

A world records the game data version its records were written with. The
storage layer reads and writes one version only; upgrading a world recorded
with an older version is a separate provider over the
`refrain:world.migration` contract, implemented by the bundled migration mod
and run by the runtime before the store opens. The migration rewrites the
version-sensitive records and stamps the new version last, so an interrupted
upgrade leaves the old version recorded and is retried by the next start. A
composition that omits the provider refuses an older world instead of reading
it with the wrong schema.

## Simulation

The simulation owns the loaded chunks, tickets, block registry, entity store and
inventory state. A tick advances player movement, entities, RNG and timers in a
fixed order. The tick loop runs at 20 Hz and derives a state hash from the
world contents and simulation state.

The runtime reaches the world through `world_port`. A composition whose three
providers all declare an in-process object on their contract uses an in-process
direct port; any other composition uses the contract port over `refrain:world`,
`refrain:sim` and `refrain:storage`. The selection asks the providers instead of
matching their identifiers, so a first-party provider that stops declaring an
in-process object is served by the contract port, and a third-party provider
that declares one is served directly. The runtime opens one store through
`refrain:storage` and hands its handle to the world and sim providers, so a
composition shares one store instead of opening the level directory per
provider. The bundled world and sim providers share one live `sim::world` for
each open store: the first provider to open creates and seeds it, every later
open borrows it through the sim provider's contract, and the last release
destroys it.

The contract surface covers the level projection, chunk payloads and block-key
registry, lightweight chunk revisions, tickets and residency, deferred
snapshot capture and writer-side encoding, store and region compaction,
palette rebuild, gameplay and spawn persistence, clock-state persistence,
seed and item rules on both the world and simulation providers, serialized
block-light rules on both providers, movement-report validation, the
connection-addressed player, inventory, health, damage, food, experience and
respawn calls, player lookup by entity id, entity enumeration, clock and
weather reads and mutations, incremental block-edit and light-section streams,
an optional sim event listener, and the capability queries plus the in-process
store and aggregate resolution that the port selection depends on. Process-local accessors such as raw player
tables, block registries, clocks and entity maps remain direct-port only and
return null over the contract port. `events()` returns the provider's own
world bus on the direct port and a port-owned bus fed by the sim event
listener on the contract port; it is null when the listener is unavailable.
The contract port caches the item rules it receives so command item lookups
keep working.

Gameplay systems use those operations on both ports: server-authoritative
block breaking and tool durability, survival/death packet sync and kill
rewards, attack reach and target validation, teleport-confirmation movement
state, console food and experience commands, entity listing, world clock and
weather publishing and commands, and incremental block-edit and light-change
streams. A provider that omits a required operation fails closed with an error
naming the operation instead of falling back to in-process state.

Determinism is a contract: the same world and the same command sequence produce
the same hash at the same tick. Timers are ordered by due tick and insertion
id. The event bus is single-threaded and preserves subscription order.
Typed RIDL events carry a declared dispatch mode (`emit`, `decide`, `around`,
`pipeline` or `parallel`). Listeners run by priority descending and then by
the registration key `(submod_id, declaration_index)`; `decide` stops on the
first non-empty decision, `around` wraps `next` under a bounded depth,
`pipeline` threads values through each listener and `parallel` runs read-only
listeners on the job pool with results merged in listener order. Mutations
during a dispatch affect only the next dispatch, removed listeners are skipped
immediately, failures aggregate in listener order and no listener exception
unwinds into the publisher. Hot-path simulation events stay batch-only `emit`
notifications.

### Entities

Runtime entities are stored in an EnTT registry owned by the simulation. Each
entity is identified by a logical id and a set of components grouped by write
set: identity (logical id and interned type id), transform (feet position),
rotation, movement (velocity, ground contact, held input, flight and pending
validated move), survival (health, food, air, experience and death state),
inventory (slots and selected slot), game mode and view distance, session link
(connection, client authority and profile), column origin, and tags for pinned,
point-physics, runtime and player entities. Type keys live in a stable intern
pool so a component stores an id rather than a per-entity string; canonical
strings are materialised only for protocol, save, host and test projections.
New gameplay state is added as a component rather than as a field on a growing
struct. The registry handle is an implementation detail: `entt::entity` never
leaves the simulation, and the protocol, the save format, the state hash and
the mod ABI only ever see the logical entity id.

Logical ids are allocated in spawn order, start at one and are never reused.
Player and non-player entity ids come from one sequence, so a client never sees
two entities with one id. A single query entry point in the entity store filters
by required components over the ascending logical-id order and returns cached
id lists that rebuild deterministically on structural change. Systems call that
query and declare the component sets they read and write; they run in a fixed
phase order, and structural listeners only maintain the query cache. Component
pools, raw views and registry contexts are never used to decide iteration order
or to carry gameplay state, so the state hash and the clientbound entity stream
see the same order regardless of which entity was created or destroyed first.

Players are entities with the full player component set. The player table is an
index and boundary adapter in the same registry: it maps connections to logical
ids and keeps a coherent value projection for session, command and network
callers while systems read and write the components directly.

### Player physics and survival

The simulation owns each player's authoritative position, velocity, health,
hunger, air, experience and death state; the session projection and the
console read that one record. A client movement packet is a request, not a
position: `world::submit_player_move()` accepts it only when it is finite,
inside the teleport-sized displacement gate, reachable through the block
collision sweep (Y, then X, then Z, with step-up over partial shapes) and —
for a body that is not flying — within the walking speed envelope and not
higher than a jump can reach above the last ground contact. The reported body
itself must be collision-free as well: a request whose player box overlaps a
solid block is rejected even when the sweep stops within the position
tolerance, so an accepted report can never become the next report's anchor
inside a wall. The runtime answers a rejected request with a teleport back to
the authoritative position. The client's acknowledgement has to carry the id of
the last teleport. In the default vanilla policy the server snaps the player to
the position it sent and runs the reported position and rotation through the
same movement validator as a regular move, so a forged acknowledgement is
corrected like any other rejected movement. The optional hardened policy
(`teleport_confirmation = "hardened"` in `network.toml`) keeps the server-sent
position and ignores the reported position, adopting only the reported view
angle. A provider-owned simulation keeps its own movement rules; the runtime
then only projects the reported position for visibility and chunk streaming.

A record owned by a network connection is client-driven: the simulation only
applies its validated requests and never predicts its motion between reports.
The client stops reporting while it stands still or hovers, so a prediction
would walk the record away from the body the client actually has; the next
report would then read as a correction and its displacement as a fall
velocity, and the record would be pulled away from the client until the
distance gate rejects it. Console and replay records have no client and stay
fully input-driven.

Each tick advances the record the same way on the ground, in air, in water and
in lava: input-driven acceleration, gravity, friction, a collision sweep, fall
distance tracking, and the landing damage. Survival state then ticks in a fixed
order: fall damage, movement exhaustion, drowning, void and suffocation damage,
hunger and natural regeneration or starvation. Creative and spectator players
take no damage, spectators ignore collision, and creative and spectator flight
is honoured only while the game mode allows it. Damage opens a short immunity
window, records its source and the attacking connection, and at zero health
moves the record into the dead state: the runtime sends the death screen and
the system chat message, and a respawn request is accepted only while the
record is dead. Respawning restores health, hunger, air and position at the
world spawn point; the level record supplies the spawn point, difficulty and
hardcore flag at boot.

Block collision is derived from the block-state key rather than a full
`VoxelShape` table, so the sweep understands full cubes, slabs, snow layers and
carpets; fences, walls and stairs collide as full blocks. That approximation
can over-restrict a move but never lets a player through a solid block, and it
is the one place where collision differs from the reference implementation.

### Block breaking

Block breaking is server-authoritative. The network shell decodes the three
block actions of `player_action` (`START_DESTROY_BLOCK`, `STOP_DESTROY_BLOCK`,
`ABORT_DESTROY_BLOCK`) and the selected hotbar slot and forwards them on the
simulation thread; it acknowledges every action packet and sends the
destroy-stage animation to the observers, but it never changes a block itself.
The runtime owns one break record per connection: the target position, the
tick the break started, the last stage sent, the game mode and the hotbar slot
the break started with. The record's order is the connection order, so the
packets a tick produces are deterministic.

Destroy times and tool rules come from the tracked mining tables, not from
source constants. One tick of progress is
`toolSpeed / destroyTime / (correctTool ? 30 : 100)`; a block that does not
require a correct tool counts as correct for bare hands, and a tool counts when
its family and harvest level match the block. The reference accumulates that
fraction times the elapsed ticks plus one, because the tick a break starts on
counts, and progress is written to the client as tenths so the destroy-stage
animation follows the reference's packet sequence. The held tool is the stack
in the recorded hotbar slot; an empty slot mines at the bare-hand speed. A zero
destroy time breaks on the start tick, and a block with no destroy time never
progresses. Creative breaks any block on the start tick, except one whose held
tool component forbids creative destruction.

The break advances on the server clock. When the accumulated progress reaches
one the server writes air through the world port, which records the edit the
chunk streamer publishes as `block_update` in the same tick, and charges the
held tool its per-block durability; creative breaks and zero-destroy-time
blocks are free. A `STOP_DESTROY_BLOCK` that arrives after the reference's 0.7
completion threshold finishes the break early, and one that arrives below it
keeps the accumulated progress so the break still finishes without a new start
packet. `ABORT_DESTROY_BLOCK` drops the progress and clears the animation, and
a new start replaces the previous target. The destroy-stage animation goes to
the players within 32 blocks of the block in the same level, never to the
player that mines it, which renders its own prediction.

A break is refused for adventure and spectator players, for a target farther
from the eye than the reference's block interaction range (5.5 blocks in
survival, 6 in creative), for a column the runtime has not loaded and for air.
A refused action where the client predicted a change answers with the
authoritative block state, while a target that is too far answers nothing, like
the reference. Disconnect, teleport, respawn and a game-mode change drop the
record and clear its animation.

Breaking does not model drops, item entities, placement rules or neighbour
updates yet: a broken block leaves nothing behind and its neighbours are not
updated. Mining speed modifiers (effects, enchantments, the break-speed
attribute, the underwater and airborne penalties), spawn protection, the world
border, game-master blocks and adventure-mode `can_break` components are not
modelled either.

### Lighting

Chunks carry sky and block light. The simulation owns one light engine over
the loaded columns: a column is lit when it joins the resident set (loaded from
the store or adopted from the generator), light propagates across column and
section borders, and a block edit updates light incrementally before the tick
that sends the chunk packet and the update packets runs. The light arrays live
in the column's storage record, so the chunk codec, the background writer and
the `level_chunk_with_light` encoder read one copy. The engine keeps a
deterministic order (ascending column position, then ascending section) for
every propagation and every drained change, and a column's light does not
depend on the order the generator delivered its neighbours. Observation
counters for columns lit, initial and incremental drain nodes and wall time,
block edits and the queue peak are available for profiling through
`light_engine::stats()`; they never change which cells are lit.

Block light emission, sky dampening and shape-based occlusion come from the
content data. The tracked vanilla container carries one record per block state:
the block light level the state emits, the light levels a path loses when it
enters the state, and the six face shapes the reference lighting engine uses
for shape-based occlusion. A state the table does not carry - a modded state,
or a container imported without the block light report - falls back to the
documented default of opaque and emitting nothing; the table is never guessed
from a block name. The report is generated from the block registry of the
operator's own `server.jar` by `tools/light/extract.sh`, and the tables are
imported from it, so a game update updates the light data with the rest of the
content rather than an in-source table.

Block destroy times, the correct-tool-for-drops flag and the tool component
behaviour come from the same content data. The tracked vanilla container
carries one mining record per block - its destroy time, the tool families that
mine it efficiently, the harvest tier it needs and the shears and sword speeds
- and one record per item that carries a tool component: its family, material,
tier speed, damage per block, stack limit and durability. A block or item the
table does not carry falls back to the documented default instead of a guessed
value. `tools/block/extract.sh` regenerates the report from the block
registry, the item registry and the vanilla datapack tags of the operator's own
`server.jar`, and the container is imported from it with the rest of the
content.

### Generated entities

World generation places the entities a structure template carries, and the
storage bridge persists them with the column that contains them. A column owns
its generated entities: loading or adopting the column spawns them in the
entity store with fresh runtime ids exactly once, and unloading the column
removes them. The column record is the persistent copy and the store is the live
one, so a save, a reload or a chunk reload cannot duplicate or lose an entity.

A generated entity is pinned: this build has no entity AI or living-entity
physics, so applying the point-entity gravity would drag a shulker or an item
frame off its structure. The entity is in the entity store, its pinned position
is covered by `state_hash()`, and the position the structure wrote is what the
records keep.

The chunk streamer delivers the entities with the column. When it sends a
column's chunk packet it follows with the `add_entity` packets for the column's
entities, resolving the protocol entity type from the tracked vanilla tables and
deriving a stable uuid from the record; when the column leaves the viewport it
sends one `remove_entities` for the announced ids before telling the client to
forget the chunk. The per-connection known-column set is the interest
management, so a second pass or a second viewer announces the same entity once
per client, and a client that walks back receives it again with its column. The
spawn packet carries the type, position and rotation, and the reference `data`
field for an item frame's hanging direction; per-type synchronized data
components (an item frame's item, a shulker's colour) are not projected yet.
The records keep those components, so a later projection can send them without
a format change.

A world port whose provider keeps its columns in another process exposes no
in-process column entity table, so that composition streams chunks without the
entity announcements. The first-party in-process composition is the one the
runtime binds.

### Entity metadata synchronization

Free runtime entities are synchronized by a session-layer projection over the
entity store. Each entity carries a presentation with invisible, glowing and
silent flags; the projection validates the entity id, finite position and
rotation, and the protocol entity type from the registry table, then derives a
stable uuid from the type id and entity id. It maps the flags to the shared
flags byte at metadata index 0, with bit 5 for invisible and bit 6 for glowing,
and the silent boolean at metadata index 4, in ascending index order.

Each viewer receives a spawned entity as an `add_entity` packet followed by a
full `set_entity_data` packet. Later changes send only the metadata entries
whose values changed, in ascending index order. Entity removal is sent before
new spawns in a tick, and both removals and spawns are ordered by ascending
entity id. A late joiner starts with no sent entities and receives the full
spawn and metadata sequence for every entity currently in view. Leaving the
server or respawning resets that viewer's tracked state, so the first tick
after a respawn sends full spawns instead of diffs against the previous life.
The projection skips pinned column entities and player entities, which the
chunk streamer and the player broadcaster own respectively.

Free entities are indexed by world and chunk through the player visibility
index. A viewer walks only the candidates in its chunk viewport, and a bounded
cursor resumes its scan and stale-entry removal on later ticks within the
configured visibility pair, spawn and information-byte budgets. Exhausting a
tick's budget rotates unfinished viewers behind the others, so no tick scans
every entity for every viewer or emits an unbounded batch of spawn or metadata
packets.

Player broadcasts resolve the player entity type id from the same registry
table by name instead of using a literal protocol id. The table is built from
the tracked `minecraft:entity_type` registry plus contributions supplied by
the runtime provider; malformed names, protocol ids outside the signed 32-bit
packet range, name or id collisions, unavailable vanilla tables, a missing
entity type registry and a registry without the player type fail startup
rather than being ignored.

### Chunk streaming

The streamer sends the columns of one accepted viewport, nearest ring first, in
small batches bounded by a per-tick time budget and a per-connection backlog.
The accepted viewport is the only input to the packet set: the chunk tracker
records the chunk centres the simulation validated for a connection, and a
client can never receive a column its accepted viewport does not contain.

The tracker also estimates where a moving viewport is heading. The estimate is
built from the accepted centre changes alone, never from a client-reported
velocity: two consecutive changes in the same direction activate a whole-chunk
look-ahead of at most two chunks, and a change against the heading, a viewport
that stopped changing or a direction that never repeated keeps it inactive. The
look-ahead centre is a generation hint. It ranks tiles behind every tile the
accepted viewport needs, so a prediction cannot starve the viewport a client is
standing in, and it lets the streamer ask the generator for the columns of the
band ahead of the player. Those columns are pre-generated and pinned by the
residency policy while the estimate lasts; they are never queued for the
client, and the band is recomputed every tick so a turn or a stop releases it
instead of pinning chunks the player will not reach.

A generation tile arrives as a whole, but the service adopts at most a small
number of its columns per tick. Each adoption runs the column decode, its
entity spawn and its initial light, so inserting a finished tile in one tick is
a spike; the remainder waits in position order for the next ticks. The world
still applies columns in ascending position order, so the adoption budget
changes how a tile is spread across ticks, not what the world ends up holding.

### Time and weather

The overworld clock advances on the tick grid: the game time counts every
server tick, the daylight clock follows the clock rate (paused when a command
stops it) and needs 24000 ticks for one day-night cycle. Once per second the
runtime broadcasts `set_time` with the game time and the clock state, which is
what lets the client interpolate the cycle between syncs; a joining client
receives the same snapshot in its login burst. Weather follows the reference
state machine: rain and thunder timers resample from the reference's uniform
ranges, the rain and thunder levels ease by 0.01 per tick and the runtime
broadcasts the level changes as game events. A resample draw is keyed by the
world seed and the level's game time rather than by a mutable stream, so two
worlds with different seeds get different weather and a reload continues the
sequence the running world had. Clock and weather are persisted into the
world's saved data on flush and restored on the next open.

### Chunk residency

The chunk pipeline pins what the players can see. A column is resident while it
is inside at least one connection's viewport or holds a ticket (the spawn area
and any forced load); every other loaded column is unloaded at the end of the
tick. Unloading writes a dirty column to the store first and only then drops
it, so a later viewport that covers the column reads it back from the region
file instead of handing it to the generator again. The store index is published
at the normal commit points (autosave, save, shutdown), so the tick never waits
for an fsync. A clean column needs no store traffic at all and is dropped
immediately; at most a small number of dirty columns are written per tick, so a
burst of generated columns cannot turn into a long tick.

The bound is the union of the active viewport squares, the small look-ahead
band of every moving player and the ticket set. It follows the view distances,
so walking away from an area releases its memory instead of growing the resident
set for as long as the process lives. A viewport pin covers columns that do not
exist yet, which is what keeps a generated column resident when it arrives. A
look-ahead pin exists so a column generated for movement prediction is not
written to the store and read back before the player reaches it; the streamer
bounds the band per connection and in aggregate, and it drops the band on a
turn or a stop, so the pin set cannot grow with the time a player has moved.

The pass walks resident columns in ascending position order and unloads in that
order. `state_hash()` covers the loaded columns, so a replay has to unload the
same set at the same ticks; an order taken from a hash map or from task
completion would make the hash depend on thread timing.

### Generation failures

A generation task that fails reports the columns of its tile. The pipeline
forgets them so the streamer requests them again, and a column gets a fixed
number of attempts before it is left unserved for that viewport visit. That
keeps a permanently failing position from being requested once per tick, and it
means a client is never left waiting on an answer that will not arrive. A worker
whose generator cannot be created fails its tasks the same way instead of
exiting, so the queue drains and every affected column is reported.

### Tick budget

The simulation thread bounds the work a tick can take from state that arrives
asynchronously. Three budgets keep a login storm from turning into a
second-long tick:

- the network shell delivers at most 64 join events per tick and carries the
  remaining events to later ticks in queue order;
- the broadcaster queues the player-list updates of a tick, encodes one body
  per cohort, and hands at most 1 MiB to the transport per tick; the rest
  follows in order on later ticks. A body that goes to several connections is
  framed once by the transport, and each connection still takes its own
  ciphertext;
- the visibility pass re-evaluates only the players whose chunk, view distance
  or presence changed since the previous tick, in both directions, and stops
  at a pair budget and a spawn budget, so a dense fill spreads over several
  ticks. A full reconcile of every viewer runs every 600 ticks (thirty seconds)
  as the safety net for a pair whose distance test changed while both players
  stayed inside their chunks;
- the movement fan-out walks a reverse tracking index, so a mover is encoded
  once and appended only to the viewers that actually track it.

A player that waits a few ticks for its tab-list entry or its entity spawn
cannot observe the delay; a tick that applies the whole backlog can.

## Threading

The server uses a small fixed set of threads: the main thread owns startup and
the console, the simulation thread owns the tick loop and the world, and I/O
threads perform encoding, writes and content deletion. Jobs are dispatched
through the kernel job system. Ownership of a world or content store is never
shared between the simulation thread and an I/O thread without an explicit
handoff.

## Hash primitives

`refrain::core::hash` provides dependency-free deterministic derivations that
reproduce Java-compatible world generation, biome seed obfuscation and offline
player UUID calculations. MD5 and SHA-256 in that header never authenticate
peers, verify integrity or protect secrets. FNV-1a is a non-cryptographic
mixer, and CRC32C is a non-cryptographic checksum.

New security features use OpenSSL EVP, BLAKE3 or libsodium instead of MD5 or
SHA-1. Protocol-mandated uses stay confined to `refrain::net`: SHA-1 computes
the Minecraft online-mode login hash, and MD5 derives the offline player UUID.
OpenSSL EVP known-answer tests pin the compatibility digests.

Password, token and secret storage must derive keys with Argon2id rather than
any fast hash. A concrete storage feature selects libsodium's
`crypto_pwhash_argon2id` or an OpenSSL 3.6 Argon2 provider and specifies an
explicit salt, parameter policy, encoded hash format and verification API;
Argon2id is never implemented in this repository. Future features that store
secrets must document migration and parameter upgrades. FNV-1a, MD5, SHA-1,
SHA-256 compatibility helpers and other fast hashes are never acceptable for
secret derivation.

## Error handling

Functions return `refrain::result<T>` or `refrain::status`. Errors carry a code,
a message and the source location of the failing check. Allocation failures and
library exceptions are caught at the boundary where a library is called and
converted to error values.

Error codes are segmented: the high 15 bits select the source segment and the
low 16 bits hold the local status, exposed by `segmented_error`,
`error_segment` and `local_error` in `<refrain/error.hpp>`. Segment 0 is the
kernel `refrain::error_code`, segment 1 is the authentication error type with
`auth_reason_name` and `auth_code` in `<refrain/contracts/auth_error.hpp>`, and RIDL
contracts use segments 2 through 32767. A RIDL enum annotated with
`#[error_domain(...)]` generates the domain table that owns its segment, alias
mapping, fallback status and comparison operators; `<refrain/core/error_domain.hpp>`
defines only the service-agnostic template.

Generated contract wrappers reconstruct errors from raw ABI statuses with the
domain's `from_status` helper rather than casting them to a kernel code. When
the contract exposes `last_error_message`, the wrapper copies the borrowed
detail into the reconstructed error message before returning, so the message
stays valid after the next provider call. Providers map kernel failures with
the generated domain's `status` or `failure` helpers and outer layers add
context to the message without discarding the segment or local status. A
contract error therefore keeps its source segment and diagnostic text across
the ABI boundary.

## See also

- [Schema compiler](schema.md) for the RSC and RIDL sources behind the contracts.
- [Mods and gamepacks](modding.md) for the composition model and the host
  runtime API.
- [World generation data](worldgen.md) for the data the worldgen layer reads
  and how its output is verified.
