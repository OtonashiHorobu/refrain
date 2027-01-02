# Running a server

`refrain-server` runs a world headless for a fixed number of ticks or until the
console receives `stop`. It listens for the protocol versions its selected
protocol provider declares, using the `network.toml` settings.

## First run

A fresh download or build starts like the vanilla server jar: no required
arguments. The first start writes `eula.toml` next to the working directory with
`eula = false`, prints the notice below and exits without creating a world or
opening a port:

```text
Refrain needs your acceptance of the Minecraft End User License Agreement before it can start.
Read the agreement at https://www.minecraft.net/en-us/eula.
Acceptance file: 'eula.toml'.
The file was created with eula = false.
To accept the agreement and start the server, run:
  refrain-server --accept-eula
No world was created and no port was opened.
```

A vanilla `eula.txt` present when `eula.toml` does not exist yet is imported
once, so an existing installation keeps the decision it already recorded. After
that, `eula.toml` is the only acceptance file the server reads.

Accept the agreement and start:

```bash
refrain-server --accept-eula
```

After acceptance the server:

1. fetches the official Minecraft Java Edition 26.3 server archive named by
   [Mojang's version manifest](https://piston-meta.mojang.com/mc/game/version_manifest_v2.json)
   over HTTPS;
2. verifies the archive against the SHA-1 the manifest publishes;
3. unpacks only the datapack documents and the structure templates into the
   data directory and writes `data/MANIFEST.json`, which records the game
   version, the DataVersion, the archive SHA-1 and a content digest;
4. creates `world`, `config`, `logs` and `crash`, generates the spawn area
   and listens on `0.0.0.0:25565`.

Later starts reuse `data` without touching the network. No game asset is
committed, redistributed or bundled with the release archive: only the unpacked
data stays on the machine that fetched it.

### Where the game data comes from

The datapack and the tracked artifacts (the table container, the climate
reports and the protocol registry) resolve separately. Each lookup uses the
first source that provides it:

1. the data directory named by `--data-dir`, or `./data` when it holds a valid
   marker or a staged datapack;
2. the content snapshot shipped next to the binary
   (`content/vanilla/<version>/`), which supplies the tracked data even when
   the datapack itself has to be fetched or staged;
3. the official server archive, downloaded and verified on the first accepted
   start, unless `--no-data-download` disables the network;
4. generation from an operator-owned server archive with `--server-jar`, when
   a source checkout provides `tools/content/generate.sh` and its toolchain.

A world cannot be generated or served without the tracked table container,
the climate reports and the protocol registry. When no source provides them,
startup stops before creating or opening a world with one message that names
the missing file and the command that generates it. The check covers the
artifact files: a table container that exists but carries no block light data
is still reported by the runtime warning and falls back to the documented
opaque default.

The first start prints a one-screen summary at info level: the version it
serves, the world and seed, where the game data came from, the generated
configuration files, the listening address and the ready line with the console
hint.

### Offline and pre-staged starts

`--no-data-download` never touches the network. It starts from an existing data
directory, from the packaged content snapshot, or from data the server
generates from a local archive.

To stage the data directory for an offline host, either copy an existing
`data` directory, or generate one from a `server.jar` you own in a source
checkout:

```bash
tools/content/generate.sh --server-jar /path/to/server.jar \
    --out content/vanilla/26.3 --force
refrain-server --data-dir content/vanilla/26.3 --no-data-download
```

A checkout's `content/vanilla/26.3` already holds the tracked tables and
reports, so replacing that snapshot requires `--force`; the entry point
refuses before running the pipeline without it.

The generation entry point runs the vanilla data generator and the light,
mining and climate probes through the existing tools, so it needs a Java
runtime (25 or newer for 26.3), Python 3, `unzip` and the `refrain-tools`
binary of the same build, and it reuses the protocol registry tracked in the
checkout. It writes `data/`, `reports/`, `tables.rvtb` and
`protocol_registry.json`. `scripts/fetch-content.sh` remains available when
only the datapack is needed.

When `--server-jar` names an archive and the tracked data is missing, the
server runs the same generation on the first start; a first-run download also
feeds it when the install ships no content snapshot. A package that ships
neither the content snapshot nor the source tooling therefore fails before the
world is created, naming the artifact to install.

The data directory layout is the content snapshot layout:

```text
data/
  MANIFEST.json           game version, DataVersion, archive SHA-1, content digest
  data/                   the datapack documents world generation reads
    <namespace>/worldgen/**       biomes, features, structures, carvers, noise
    <namespace>/tags/block/**     block tags
    <namespace>/tags/worldgen/**  biome and structure tags
  templates/              structure templates, <namespace>/structure/**.nbt
  reports/                the climate, default-state, block light and block
                          mining reports
  tables.rvtb             tracked block, item, registry, light, mining and tool
                          tables
  protocol_registry.json  tracked protocol registry
```

A data directory is accepted when its marker names this game version and the
datapack is present, or when it is a pre-staged `data/` tree without a marker. A
marker for another game version is stale: it is replaced when downloads are
allowed and is a `version_mismatch` error otherwise. A directory with no marker
that carries the datapack is used as-is and reported as pre-staged.

The tracked tables, reports and protocol registry ship with the release
archive under `content/vanilla/26.3`; a data directory that only holds the
downloaded datapack receives the reports from there on first start. The tracked
tables carry the block light table, so the runtime warns at startup when the
tables it loaded carry no light data: every block state then falls back to
opaque and emitting nothing, and lighting stays dark until a table with the
block light report is staged. A start instead refuses to proceed while a
tracked artifact file is missing, so the failure is reported before world
generation rather than inside it; a file that exists without light data still
takes the documented warning path.

The release archive layout is:

```text
refrain-<version>-<platform>/
  bin/refrain-server
  bin/refrain-tools
  gamepack/gamepack.toml
  gamepack/presets/
  content/vanilla/26.3/      tracked tables, reports and protocol registry
  content/vanilla/NOTICE.md
  run-server.sh
```

The archive carries the tracked data but not the generation tooling: an
incomplete package, or a binary moved away from its archive, fails closed and
names what is missing instead of starting half-configured. Unpack the archive
as a whole so the composition and the content snapshot stay next to the
binaries.

`logs/` and `crash/` are not part of the archive: the first start creates both
next to the process working directory. The release archives for Windows carry
`crashpad_handler.exe` beside `refrain-server.exe` when the package was built
with Crashpad (the MSVC package); the MinGW package uses the server's
Windows-native minidump fallback instead.

The server searches the working directory, the executable's directory and up to
three parent directories for `gamepack/gamepack.toml` and
`content/vanilla/<version>`, so it starts the same way from an extracted
archive, from `build/Release/bin` in a checkout and from an instance directory
that carries its own composition. The files are not embedded in the binary: the
composition and the tracked tables already ship as inspectable files with their
own notice, and embedding them would duplicate several MiB per binary. A
build-tree or installed start therefore needs those directories next to the
binary; `--gamepack` and `--data-dir` override the search.

## Composition bundles

A composition bundle packages one verified composition into a directory so the
server can start from it without relying on the working directory or the
executable location. Create it with `refrain-tools mods bundle`; the artifact
contains the gamepack, its `mods.lock`, optional installed mod store roots and
an optional content root, plus `bundle.toml` recording the build profile, build
id and composition digest. The composition digest is the lock fingerprint and
the embedded lock keeps the existing `mods.lock` format; there is no second
digest or lock format.

Composition discovery uses the first existing candidate in this order:

1. an explicit `--bundle <directory-or-bundle.toml>`;
2. `composition.bundle/bundle.toml` in the working directory;
3. `composition.bundle/bundle.toml` in the executable's directory or up to
   three parent directories;
4. `gamepack/gamepack.toml` in the working directory, the executable's
   directory or up to three parent directories, and explicit `--gamepack`.

`--bundle` cannot be combined with `--gamepack`, `--mods`, `--mods-lock`,
`--update-lock` or `--no-auto-scan`. A candidate that exists but fails
validation stops startup instead of falling through to the next path; a
dangling symbolic link at a candidate path fails closed instead of being
treated as absent. A bundle
records the build profile and build id of the binary that packed it and verifies
them against the running binary, verifies the embedded lock against the binary's
build profile and build id, and verifies the recorded composition digest
against the lock fingerprint. Any mismatch fails closed before the server opens
a world or port. The bundle root and every path component inside it must not be
a symbolic link, including intermediate directories. A bundled start never
rewrites `mods.lock`; refresh the composition and repack the bundle instead.

```bash
refrain-tools mods bundle -g gamepack/gamepack.toml \
    --lock gamepack/mods.lock \
    --out /srv/refrain/composition.bundle
refrain-server --bundle /srv/refrain/composition.bundle --check
```

`refrain-tools mods bundle` refuses symbolic links anywhere in the gamepack,
lock, store root, content root or output path, including parent directories. It
normalizes trailing directory separators, `.`/`..` elements and repeated
separators on `--out` lexically without following symbolic links, replaces an
existing empty output directory, and removes its staging directory and any
partial output when packing fails.

## Defaults

Every default is printed at startup and can be overridden by the matching flag
or TOML file:

| Setting | Default | Override |
|---|---|---|
| World directory | `./world` | `--world`, `world.path` |
| Configuration directory | `./config` | `--config-dir` |
| Game data directory | `./data`, or the installed content snapshot when it already holds the datapack | `--data-dir` |
| Server archive for generation | none; a first-run download feeds it | `--server-jar` |
| Composition | `composition.bundle/bundle.toml` or `gamepack/gamepack.toml` in the working directory, next to the executable or in the checkout root above it | `--bundle`, `--gamepack` |
| Listening address | `0.0.0.0:25565` | `--bind`, `--port`, `bind_host` and `port` in `network.toml` |
| Online mode | on | `online_mode` in `network.toml` |
| View distance | 10 | `view_distance` in `network.toml` |
| Simulation distance | 10 | `simulation_distance` in `network.toml` |
| Maximum players | 20 | `status.max_players` in `network.toml` |
| MOTD | `A Refrain Server` | `status.motd` in `network.toml` |
| Game mode, difficulty | the values stored in the world | in-game commands |
| Compression threshold | 256 | `compression_threshold` in `network.toml` |
| Chat policy | unsigned system chat | `enforce_secure_profile` in `network.toml` (`false` by default) |
| Teleport confirmation | vanilla | `teleport_confirmation` in `network.toml` (`vanilla` or `hardened`) |
| Log file | `./logs/refrain.log` (rotating, 16 MiB, 4 files) | none; the file sink is always attached |
| Startup banner | `auto` (interactive terminal only) | `banner` in `refrain.toml`, `--banner` |
| Crash database | `./crash` | `--crash-dir` |

The first start writes `config/refrain.toml`, `config/network.toml`,
`config/world.toml`, `config/runtime.toml`, `config/storage.toml`,
`config/mods.toml`, `config/mods_admin.toml` and `config/permissions.toml` with
these defaults; existing files are never rewritten. `--import-properties` skips
the generated files, because the imported properties are a fallback layer below
the operator's TOML files.

## Start

A fresh world is created from a seed, its spawn area is generated and the
server then listens. `--seed` only applies when the world is created; an
existing world keeps the seed it was created with.

```bash
refrain-server --seed 12345
```

Start an existing world from any directory:

```bash
refrain-server --world /path/to/world --ticks 200
```

The server enters the tick loop as soon as it starts. `--check` stops after the
composition, the mod lock and the content layers have been verified, without
creating a world or starting the loop, which is what a configuration check or a
CI smoke wants. A run that only inspects the composition does not need the EULA.
`--ticks 0` runs until `stop` or a scripted stop command; end of file on stdin
only ends console input and does not stop the tick loop.

## Inputs

| Option | Meaning |
|---|---|
| `--bundle <path>` | composition bundle directory or `bundle.toml`; takes precedence over working-directory and executable-relative discovery |
| `--gamepack <file>` | composition file; by default discovered under `gamepack/gamepack.toml` |
| `--config-dir <dir>` | host config directory, created with the defaults on first start; each `*.toml` becomes a read-only runtime namespace (`refrain.toml` is `host`, `mods/*.toml` is `mod/<id>`); empty disables |
| `--world <dir>` | RWF world directory (default `world`, or `world.path`) |
| `--data-dir <dir>` | game data directory (default `data`, or the installed content snapshot) |
| `--no-data-download` | never fetch the server archive; start only from staged, cached or generated data |
| `--server-jar <file>` | your own 26.3 server archive; generates missing tables and reports |
| `--data-manifest-url <url>` | version manifest used to locate the server archive (default Mojang's launcher manifest); point it at a mirror |
| `--accept-eula` | record EULA acceptance and start |
| `--eula-file <file>` | EULA acceptance file (default `eula.toml`) |
| `--bind <address>` | listening address override (default `0.0.0.0` from `network.toml`) |
| `--port <n>` | listening port override (default `25565` from `network.toml`) |
| `--check` | verify configuration, composition and lock, then exit without starting |
| `--import-properties <file>` | import Java `server.properties` as a fallback layer (not written) |
| `--ticks <n>` | stop after n ticks, 0 disables the limit |
| `--script <file>` | tick-indexed commands, one `<tick> <command>` per line |
| `--cmd-file <file>` | commands executed at tick 0 |
| `--hash-every <n>` | log the deterministic state hash every n ticks |
| `--log-level <level>` | console and file log level |
| `--banner <mode>` | startup banner policy: `auto`, `always` or `never` |
| `--crash-dir <dir>` | local crash database directory (default: `crash`) |
| `--watchdog-timeout-ms <n>` | warn when a tick stalls longer than n milliseconds |
| `--autosave-interval-ticks <n>` | flush dirty chunks every n ticks, 0 disables |
| `--compact-interval-ticks <n>` | compact region files every n ticks, 0 disables |
| `--content-store <dir>` | enable the content store and startup maintenance; installed mods in it are part of the composition |
| `--mods <dir>` | content store root whose install receipts are part of the mod catalog, repeatable |
| `--mods-lock <file>` | `mods.lock` path (default: next to the gamepack) |
| `--auto-scan` | force discovery on regardless of the gamepack |
| `--no-auto-scan` | disable discovery: only `[mods].list` entries load |
| `--update-lock` | rewrite a drifted `mods.lock` during this resolve instead of failing; a missing lock is always written |
| `--auto-install` | install inbox packages even when discovery is disabled (default: follow the effective discovery policy) |
| `--no-auto-install` | scan and report the inbox without installing anything |
| `--allow-downgrade` | accept a mod version lower than the installed highest (one run) |
| `--replace-same-version` | accept the same mod `(id, version)` with a different archive digest (one run) |
| `--keep-signer-pin` | keep a mod's signer pin after uninstalling its last version |
| `--signature-policy <mode>` | override the install signature policy: `strict` or `trusted-any` |
| `--content-trusted-key <id>:<hex>` | add a trusted signing key (repeatable) |

`--dump-gamepack` prints the resolved composition and exits.

External mods load from content-store install receipts only: `--content-store`
contributes the server's own store and `--mods` names additional store roots. A
`mods/<id>/` directory is a packaging source (`refrain-tools mods pack`), never
a load path. The install/trust policy is `mods.toml` in the configuration
directory; the flags above override individual values for one run. See
[Mods and gamepacks](modding.md#installing-mods).

Discovery is on by default in the shipped gamepack: a trusted mod installed into
a content store joins the composition without editing `gamepack.toml`.
`--no-auto-scan` (or `auto_scan = false` in the gamepack) is the single opt-out;
then only the mods pinned in `[mods].list` load. The gamepack always decides
provider bindings and loader declarations, and an explicit pin still overrides
the discovered version. With discovery off, `--mods`, `--mods-lock` and
`--update-lock` are usage errors (exit 2) rather than silently ignored flags.

The same opt-out governs the startup content bootstrap: with discovery off,
packages in the inbox are scanned and reported but not installed, so a start
that pins a fixed composition cannot change it through the inbox. `--auto-install`
forces installation for one run and `--no-auto-install` keeps installation off
while discovery stays on.

`mods.lock` next to the gamepack is the generated resolution record: the
gamepack identity, every selected mod with its version, ABI, origin and manifest
hash, the resolution fingerprint and the build profile and build id that wrote
it. Provider bindings stay in the gamepack. The server verifies the lock before
loading. A missing lock is written once on the
first resolve; after that startup never rewrites it. An install or update
changes the resolved set, so the next start fails closed with a diff naming both
sides and the exact refresh command:

```text
mods.lock: '/srv/refrain/gamepack/mods.lock' is out of date:
version drift: com.example.mod: lock says '1.0.0', resolved '1.0.1'
fingerprint: lock says <old>, resolved <new>
refresh it with: refrain-server --gamepack '/srv/refrain/gamepack/gamepack.toml' --content-store '/srv/refrain/store' --mods-lock '/srv/refrain/gamepack/mods.lock' --update-lock --check
```

Refresh it with `--update-lock` on a resolve-only run (`--check` opens no world
and no port), or with `refrain-tools mods lock --write` in a development tree.
The flow is install or update the package, refresh the lock, then start;
installation writes the content store and its receipts only and never edits the
gamepack or the lock.

A lock is also refused when the build profile or the build id that wrote it does
not match the running binary. A release upgrade ships a new build id, which
invalidates an existing lock even when the profile is unchanged: `--update-lock`
only refreshes a lock written by the same build, so after upgrading remove the
old `mods.lock` and let the next resolve write a new one, or remove it and run
`refrain-tools mods lock --write` in a development tree. The same rule rejects a
lock written by another profile; that one is never refreshed, because the two
builds do not contain the same mods. A composition that claims a provider slot
the gamepack already binds fails naming both candidates rather than silently
keeping one.

The server logs the build's mod profile and build id at startup:

```
[main/info] [cli]: starting Refrain 0.1.0-alpha [mc 26.3] [git main:abc1234] [gcc 16.2.1] with mod profile vanilla (build 0123456789abcdef)
```

The version segment names the target game version, the build's git branch and
commit when both are present, and the build compiler; a non-release build adds
`[debug]`. `refrain-server --version` and `refrain-tools --version` print the
same string.

A gamepack or `mods.lock` that pins a mod this binary was not built with fails
before any world is opened, naming the profile and the missing mod. Rebuild
with a profile that contains the mod or start with a composition that does not
pin it; see [Mods and gamepacks](modding.md#build-profiles).

## Configuration

Configuration lives in one TOML file per namespace under `--config-dir`:

```text
config/
  refrain.toml      host namespace; [logging] level sets the console log level
  network.toml      bind_host, port, compression, view distance, status,
                    online mode, broadcast budgets
  world.toml        path, level_name, allow_nether
  runtime.toml      tick/watchdog/autosave knobs
  storage.toml      zstd and compaction policy
  mods.toml             mod install/trust policy: [signature], [trust],
                        [install] and [rotation."<id>"] (see docs/modding.md)
  mods_admin.toml       mod management: [lifecycle] hot gates
  permissions.toml      permission policy served by the built-in permission
                        service: [defaults], [op], [ops], [grants], [groups]
  providers/<id>.toml   implementation-specific options
  mods/<id>.toml        options of mods that do not provide a service
```

Precedence, high to low: CLI overrides, user TOML, imported properties, code
defaults. A missing file is an empty layer. The eight runtime namespaces
(`host`, `runtime`, `network`, `world`, `storage`, `permissions`, `mods` and
`mods_admin`) are validated against generated RSC schemas when loaded,
reloaded or changed through the configuration store. Each schema declares field
types, documented defaults and numeric ranges; an unknown field, a wrong type,
an out-of-range value or a missing required field fails loading with the
configuration origin, field path and reason. A failed startup load stops
startup; a rejected reload keeps the previous snapshot. Programmatic updates
validate the effective configuration merged across defaults, fallback, user
and overlay layers, so a partial update is accepted when another layer supplies
the required sibling keys and rejected when the merged result would be invalid;
a rejected update or overlay reset leaves the previous layers and published
values unchanged. Saving also validates the user layer on its own, because the file
must pass the same validation on the next start. The `mods` and `mods_admin`
policy loaders fail when their generated schema is unavailable. Schema
defaults document the value used when a key is absent; a namespace file may
still omit optional tables and keys. The console log
level comes from
`--log-level`; when the flag is absent it is read from `[logging].level` in
`refrain.toml` before the logger starts. The top-level `banner` key in
`refrain.toml` is written by the first start with `banner = "auto"` before any
table:

```toml
banner = "auto"

[logging]
level = "info"
```

`--banner` overrides `banner`; an invalid value is a usage error (exit 2) on
the command line and a startup `invalid_argument` error in the configuration
file. `network.toml` example:

```toml
bind_host = "0.0.0.0"
port = 25565
compression_threshold = 256
online_mode = true
view_distance = 10          # 2..32; also sent to the client as chunk radius
simulation_distance = 10    # 2..32
enforce_secure_profile = false # compatibility key; true is warned and ignored
transport_instance = "asio_tcp"   # provider instance name
protocol_instance = "java_777"    # provider instance name
rate_limit = 500        # packets/second per play connection; 0 disables
player_idle_timeout = 0 # minutes; 0 disables
teleport_confirmation = "vanilla" # vanilla validates the reported pose; hardened ignores its position
login_timeout_ms = 30000
max_connections = 28    # default: [status].max_players + 8
pre_play_buffer_bytes = 65536
max_inbound_packets = 256
max_inbound_bytes = 1048576
max_inbound_packets_total = 8192
max_inbound_bytes_total = 8388608
max_connection_tasks = 64
max_connection_task_bytes = 1048576
connection_task_drain_ms = 1000

[status]
enabled = true          # false: close status handshakes without a response
motd = "A Refrain Server"
max_players = 20

[broadcast]
info_bytes_per_tick = 1048576
queued_info_bytes = 33554432
visibility_pairs_per_tick = 100000
spawns_per_tick = 8000

[chunk_stream]
max_connection_backlog = 1048576
max_total_backlog = 67108864

# Built-in plus mod resource pack; delivery is off until an address is set, so
# an unconfigured server announces nothing. See "Resource pack delivery".
resource_pack_directory = "resourcepacks"
resource_pack_base_url = "https://packs.example.com/refrain"
resource_pack_required = false
```

`view_distance` and `simulation_distance` must be between 2 and 32; any other
value stops startup with an error instead of being narrowed into a different
setting. `max_connections` caps the sockets the server accepts at once and
defaults to `[status].max_players` plus eight slots for the status list,
reconnects and the login burst; a connection above the cap is closed before it
gets a session. `login_timeout_ms` is the deadline for a connection to reach
play: handshake, status, login and configuration share it, so an
unauthenticated peer cannot hold a slot, a descriptor and a receive buffer
forever. `pre_play_buffer_bytes` bounds what one unauthenticated connection may
leave in its frame decoder; an ordinary handshake, status or login packet is a
few hundred bytes, so the default is far below the 2 MiB frame ceiling.
`[status].enabled` controls whether the server answers the server list ping:
when it is false a status handshake is closed without a response, so the MOTD,
version and player count are not disclosed. `[status].max_players` must be
between 0 and 1,000,000 and `auth_timeout_ms` between 1 and 60,000; a value
outside those ranges stops startup instead of being narrowed into a different
setting.

The play queue limits bound the work a tick has to catch up on.
`max_inbound_packets` and `max_inbound_bytes` apply per connection,
`max_inbound_packets_total` and `max_inbound_bytes_total` apply to every
connection together. A play packet that would pass either budget closes the
connection that sent it and is never queued, so a client flooding a server
whose tick is stalled cannot grow memory without bound. `rate_limit` is the
per-connection packet ceiling the token bucket enforces while a client is in
play; it defaults to 500 packets per second, well above the traffic of a
normal client, and 0 disables it. `online_mode` also bounds session
verification: the request runs on a small worker pool with a bounded queue
rather than on the network I/O thread, and one client address may start at most
eight login attempts per minute.

`max_connection_tasks` and `max_connection_task_bytes` bound asynchronous work
owned by one connection; exhausting either budget rejects new work without
affecting other connections. `connection_task_drain_ms` is the grace window
used when a connection closes or the server stops. Suspended task frames are
cancelled, destroyed and their completions discarded before the session is
released. A task body that is still executing when the grace window expires
is waited for until it reaches an await point or returns, so a blocking body
extends teardown past the grace window.

`[broadcast]` bounds the work one tick spends on the player list and on entity
visibility. The byte counts are tick work budgets, not wire limits:
`info_bytes_per_tick` is the encoded player-list fan-out a tick hands to the
transport, and a cohort that does not fit stays queued, in order, for the next
tick. `queued_info_bytes` is the backlog valve: above it the whole queue drains
in one tick even though that overruns the per-tick budget, because an unbounded
queue is the worse failure. `visibility_pairs_per_tick` and `spawns_per_tick`
spread the visibility sweep over as many ticks as it needs without dropping a
transition. The values shown are the defaults. A value below one is raised to
one, and the effective values are logged at startup, because a zero budget
would stop the corresponding pass from making progress.

`[chunk_stream]` bounds what the chunk stream may queue. A connection whose
write queue passes `max_connection_backlog` is left alone for that tick, so a
client that stops reading slows only its own view and catches up when it
resumes; `max_total_backlog` pauses the whole stream, generation included, once
every client is behind. The transport holds 8 MiB of undelivered frames for one
connection and 64 MiB for all connections together, and closes a connection
whose queue would pass either ceiling; the per-connection cap is above both
stream values, so these two decide when the stream yields first, not when a
client is dropped. The values shown are the
defaults, a value below one is raised to one, and the effective values are
logged at startup.

### Resource pack delivery

Refrain composes the built-in content image and every enabled content layer into
one Minecraft-compatible resource pack and announces it with
`resource_pack_push`, so the client fetches server-provided language tables the
same way it fetches any other pack. Language tables live at
`assets/<namespace>/lang/<locale>.json` inside the archive; a mod bundle's
nested `mods/<id>/assets/**` tree is promoted to that root form, `data/**`
trees and per-layer `pack.mcmeta` files are left out, and a vanilla language
table never enters the archive: one under a mounted tree is dropped, and one
inside a mod bundle stops that composition, because those tables are the
client's own assets and a server that shipped them would shadow the client's
localisation of vanilla content.

Delivery is configured in `network.toml`. The address a client fetches the
pack from, set through `resource_pack_base_url` or `resource_pack_host`, decides
whether a pack is announced at all. `resource_pack_directory` is needed only to
publish a locally generated archive: with an address and no directory the
configuration still announces the expected URL and writes nothing.

```toml
resource_pack_directory = "resourcepacks"
resource_pack_base_url = "https://packs.example.com/refrain"
resource_pack_host = "play.example.com"
resource_pack_required = false
resource_pack_prompt = "Refrain needs its resources to display this server"
resource_pack_description = "Refrain server resources"
resource_pack_format = 97     # Java Edition 26.3 resource pack format
resource_pack_min_format = 0
resource_pack_max_format = 0
resource_pack_max_archive_bytes = 268435456
resource_pack_max_content_bytes = 268435456
```

The archive is written to `resource_pack_directory` under its content hash as
`<hash>.zip` and is announced as `<resource_pack_base_url>/<hash>.zip`. The
server does not become a file server: serving that directory over HTTP at the
configured base URL is the operator's job, exactly as it is when a proxy or a
static host serves a hand-built pack. `resource_pack_base_url` includes the
scheme and takes precedence; with only `resource_pack_host` set, the URL is
derived as `https://<host>/<hash>.zip`. With neither set, nothing is announced
and startup says why, because announcing a pack nobody can download fails every
join when the pack is required.

`resource_pack_required` decides whether a client may decline: a declined
required pack ends the session, an optional pack can be skipped.
`resource_pack_prompt` is the text shown with the download request, and
`resource_pack_description` is the one-line text shown in the client's pack
list. `resource_pack_format` selects the pack format written to `pack.mcmeta`;
zero keeps the format this build writes by default, which is the Java Edition
26.3 resource pack format.
`resource_pack_min_format` and `resource_pack_max_format` are emitted as a
declared usable range only when both are non-zero and ordered, since a client
that falls outside a declared range refuses the pack outright.
`resource_pack_max_archive_bytes` and `resource_pack_max_content_bytes` bound
one composition, so a mistaken or hostile content layer cannot make the server
build an archive nobody can download; a value of zero keeps the built-in
ceiling shown above.

The announced identifier is the SHA-1 of the exact archive bytes, and the
archive is byte-identical across rebuilds of the same content, so a content
reload that changed no client asset produces no protocol traffic at all. A
reload that did change one pops the replaced pack before pushing the new one,
and a reload whose layers no longer carry any client asset withdraws the pack.
The pack is delivered on entry to configuration and play, so it never affects
simulation order or state hashes, and no per-player locale is stored: the client
picks which locale table it reads.

Composition failures name the offending layer and path and leave the previous
pack in place, so a broken language table cannot tear down working
localisation. A layer that exceeds a bound, or that carries an unsafe path, an
invalid namespace or locale, a duplicate entry, or a non-object table, is
rejected with that message; the server logs it and continues running.

The built-in content image includes the first-party English table
`assets/refrain/lang/en_us.json`, which translates every reviewed `refrain.*`
message key using the same text as the message's fallback; vanilla
`minecraft` tables are never included because they belong to the client. A
stock server therefore composes and announces a pack when a base URL or host is
configured. Mounted mods and datapacks can add or override tables under
`assets/<namespace>/lang/<locale>.json`; see [the modding guide](modding.md#language-tables)
for the table format and validation rules.

### Chat and reporting policy

Refrain applies a server-side no-chat-reports policy by default. Player chat
packets, including unsigned `chat` messages and legacy command packets, are
accepted without signature validation and broadcast only as unsigned
`system_chat` messages. Refrain never emits `player_chat`, never advertises an
`INITIALIZE_CHAT` chat session, and never requires profile public keys for
offline-mode or online-mode joins. The status response and play login both
advertise `enforcesSecureChat=false`, so clients can identify the server as not
enforcing secure chat.

This is the server-side equivalent of No Chat Reports and SystemChat. A
client-side No Chat Reports mod is optional: the server alone prevents
reportable signed player chat from being produced. Screenshots, server logs and
out-of-band reports are not prevented, and unmodified clients may show an
insecure-chat notice.

`enforce_secure_profile = false` is the default in `network.toml` and in parsed
Java `server.properties`. An explicit `enforce_secure_profile = true`, including
an imported vanilla `server.properties` where `enforce-secure-profile=true` is
the default, is accepted so import does not fail. Startup logs a warning
because Refrain does not validate chat signatures, and the setting is ignored
for status and login advertisement: `enforcesSecureChat` stays false and player
chat stays unsigned `system_chat`. Dynamic status providers cannot set
`enforces_secure_chat` true for the same reason.

`storage.toml` holds the zstd policy and maintenance cadence:

```toml
zstd_level = 3
zstd_near_level = 1
zstd_mid_level = 3
zstd_far_level = 6
zstd_near_radius = 2
zstd_mid_radius = 8
autosave_interval_ticks = 6000
compact_interval_ticks = 0
```

`runtime.toml` holds the watchdog and other tick-loop policy:

```toml
watchdog_timeout_ms = 5000
```

`permissions.toml` is the policy of the built-in permission service. A node is
a dot-separated lowercase path such as `refrain.command.gamemode` or
`refrain.mods.admin`; a rule may end in `.*` to cover a namespace and may start
with `!` to deny, and a deny wins over every grant. Subjects are
`player:<uuid>`, `entity:<uuid>` and `plugin:<mod id>`; a grant may list
`@<group>` to join a group declared in `[groups]`.

Profile names are mutable. Online mode identifies an account by its profile
uuid, and a player who renames releases the old name for another account to
claim. The policy therefore identifies accounts only by canonical lowercase
profile uuid: a `player:<profile name>` key in `[grants]` or `[context_grants]`
and a profile name in `[ops].players` are rejected with an error naming the
uuid replacement, so a rename cannot transfer a grant or operator status. The
join log line `player joined with id <uuid> as <name>` prints the profile uuid
of a joining player, and `permissions grant <name> <node>` resolves an online
name to that uuid before it writes the entry.

```toml
[defaults]
default = "deny"        # or "op": an operator holds every node
# Nodes every subject holds. The public command surface of the server.
nodes = ["refrain.command.help", "refrain.command.list",
         "refrain.command.me", "refrain.command.msg"]

[op]
# Vanilla ladder level that counts as an operator. It is reserved for a
# composition that supplies a real op level in the query.
min_level = 1
nodes = ["*"]           # nodes every operator holds

[ops]
# Players treated as operators, by canonical lowercase profile uuid. A profile
# name is rejected because it can move to another account after a rename. The
# server console always holds every node.
players = []

[grants]
"player:069a79f4-44e9-4726-a5be-fca90e38aaf5" = ["refrain.command.*", "!refrain.command.stop"]

[groups]
moderators = ["refrain.mods.admin"]

[contexts]
# A named predicate over the query context: it applies only when every entry
# matches. `world` and `gamemode` address those context fields; any other key
# matches one extra key/value pair a caller supplied.
creative = { gamemode = "creative" }
overworld = { world = "minecraft:overworld" }

[context_grants]
# Rules attached to a subject while one context applies. The subject key has
# the same shape as in `[grants]`, and `@group` joins a global group.
creative = { "player:069a79f4-44e9-4726-a5be-fca90e38aaf5" = ["!refrain.command.gamemode"] }
```

Context rules are additive. Every `[contexts]` predicate that matches the
query applies, and its `[context_grants]` rule set joins the subject's own rule
sets in the same deny-wins order: a matching deny in any applicable set
(global, group, operator, public default or context) denies, otherwise a
matching grant allows, otherwise `[defaults].default` decides. A context rule
therefore narrows or extends one subject's access for that context but cannot
override a deny. Group definitions stay global and single-level; a context rule
can join one with `@name`, and that membership, together with the group's rules,
applies only while the context matches. When several contexts match they are
scanned in name order, and `permissions check` names the first matching deny,
or the first matching grant, that decided.

A query context carries the player's world, its game mode and any extra
key/value pairs the caller supplies. The command bridge fills the game mode;
this server leaves the world key empty because the session does not track a
dimension, so a `world` predicate matches only a context a caller supplies
explicitly. A context with no `[contexts]` rule never changes an answer, and a
policy without `[contexts]`/`[context_grants]` answers the same way for every
context. A malformed context is rejected and the query is denied instead of
being matched: an oversized or empty key, a reserved key in the extra list or
a duplicate extra key all fail closed, so a caller that cannot supply a
well-formed context does not get a match.

The console always holds every node. Rules resolve in this order: console, a
matching deny, a matching grant, an operator's `[op].nodes` (an operator is a
player in `[ops].players` or at `[op].min_level` on the ladder), a grant in
`[defaults].nodes`, then `[defaults].default`. The rule sets of every matching
context are folded into the same order, as described above.

The generated first-start policy leaves the public command surface
(`refrain.command.help`, `refrain.command.list`, `refrain.command.me`,
`refrain.command.msg`) open to every player, grants `[ops].players` every node,
and denies everything else. A fresh install therefore announces and runs
`/help`, `/list`, `/me` and `/msg` for everyone; `/say`, the world and player
commands and `/mods` need an `[ops].players` entry or an explicit `[grants]`
rule. Remove an entry from `[defaults].nodes` to hide that command from
players, and add a node there to make another command public.

The old `config/mods_admin.toml` operator list is not imported: the file keeps
only its `[lifecycle]` gates. Move its entries into `[ops].players` to keep
them operators, or into a `[grants]` entry to allow one player one node. A stale
`[admin]` table is ignored with a warning at startup.

A composition without the `refrain:permissions` provider (for example a
gamepack that does not select `refrain.permissions`) has no operator list and
no persisted vanilla op level. Every player receives the `everyone` fallback
level, so only command nodes declared at `everyone`, such as `/help`, `/list`,
`/me` and `/msg`, are announced and executable. Every command with a higher
declared fallback level, including `/gamemode`, `/give`, `/tp`, `/hardcore`,
`/mods` and `/permissions`, is hidden from players and denied at execution.
The server console retains its own console commands. An embedding that needs a
different fallback can set `command_environment::permission` explicitly; an
active `refrain:permissions` provider is authoritative and replaces the
fallback for every player.

`refrain:permissions` is a chain, and a gamepack may name wrapper providers in
front of the built-in resolver:

```toml
[providers]
permissions = { base = "refrain.permissions@^1.0.0", wrappers = ["com.example.permissions@^1.0.0"] }
```

A wrapper answers `allowed` or `denied` for the nodes it owns and
`not_handled` for every other node, which forwards the query to the next
provider until the base resolver answers. The wrappers are listed from the
innermost to the outermost, so the outermost wrapper sees the query first. A
wrapper can deny a node the base would grant and grant a node the base would
deny, which is how an external policy extends the built-in one. The served
revision is the base revision plus every wrapper revision, so a change in a
wrapper invalidates the command tree exactly like a policy change, and
`permissions reload` reloads the base and every wrapper. A wrapper the
gamepack names but the host did not register, or names without a provider
contract, fails composition, so the running server always has a complete chain.

A wrapper is hot-changeable, the base resolver is not. Every wrapper occupies
its own provider slot next to the base's, so with the hot lifecycle gate
enabled `mods reload <wrapper id>` and `mods uninstall <wrapper id>` stage a new
chain generation without touching the base: the composed chain applies at the
next tick boundary and the previous chain keeps answering until then. A wrapper
loaded by a loader with clean or retire semantics can be swapped this way; the
built-in `refrain.permissions` resolver is statically linked into the host, so
reloading or uninstalling it still needs a restart. A staged change that moves a
declared wrapper to another position (removing a wrapper declared before it,
for example) is refused until that wrapper is rebuilt, because the position is
the slot the wrapper occupies.

Queries pin the chain they walk. Before the first wrapper is called, a query
takes an in-flight lease on every wrapper slot it will consult and releases the
leases when the answer is complete. A commit that retires or replaces a wrapper
waits for those leases to drain before the retired activation stops and its
effects unwind, so a query racing the commit finishes on the previous table
instead of calling a retired one. A query that starts while the commit is switching the slots cannot lease
the quiescing wrapper and is answered `denied` rather than from the base policy
alone: dropping a wrapper's deny for the duration of the drain would widen
permissions, so an incompletely applied chain fails closed. The next epoch
publishes the composed chain again. A failed stage changes neither the running
chain nor the registry.

The service publishes a monotonic revision for caches. The administration
commands below re-read the file or change one rule at runtime, and every policy
change advances the revision, which invalidates the command-tree cache and makes
the server resend the tree to every player in play without a restart.

### Permission administration

The console line `permissions ...` and the in-game `/permissions` tree share one
implementation, so both frontends print the same lines, report the same errors
and write the same audit records. Every in-game node requires the
`refrain.permissions.admin` permission and declares the admin fallback level.
Without a provider every player source is at `everyone`, so the `/permissions`
tree is hidden and denied for players; only the console or an explicit embedding
override can reach it.

| Command | Effect |
|---|---|
| `permissions check <subject> <node> [<op-level>]` | Answer allowed, denied or not-handled for one subject and node, name the deciding rule set (console, grant, deny, group, context, operator, public default or fallback) and print the player's world and game mode context; an optional operator ladder level from 0 to 4 (default 0) is passed to the policy query and explanation; a node a chain wrapper decided is reported as such with the base resolver's own answer |
| `permissions grant <subject> <node>` | Add one rule to the subject's `[grants]` entry, write the configuration file and report the new revision |
| `permissions revoke <subject> <node>` | Remove one rule from the subject's `[grants]` entry, write the configuration file and report the new revision |
| `permissions groups` | List every `[groups]` entry with its rules and the subjects that joined it; a membership contributed by `[context_grants]` is listed with its context |
| `permissions reload` | Re-read `config/permissions.toml` and every chain wrapper, and report the old and new revision |

A `<subject>` is `console`, a player name, or one configured subject key:
`player:<uuid>`, `entity:<uuid>` or `plugin:<mod id>`. An explicit
`player:<profile name>` key is rejected with an error naming the uuid form.
A name resolves to the canonical account uuid: first through a live session,
then, on a server running with online mode disabled, through the deterministic
offline profile the login would create. A name that resolves through the
offline profile does not authenticate anything, it only names the account a
change targets. Changes refuse a subject whose name does not resolve to an
account, so a rule never targets a mutable profile name. An online-mode server
cannot map a name to an account without the account, so a player who is not
online is addressed by `player:<uuid>` there, and an unknown bare name is an
error. A `<node>` is a rule: a concrete node, a namespace
wildcard such as `refrain.command.*`, a bare `*`, or one of those prefixed with
`!` for an explicit deny. Granting a rule that is already present and revoking
one that is absent report the unchanged revision and write nothing.

A change edits the loaded configuration file and replaces it atomically before
it becomes visible to queries. Comments, table order and every unrelated entry
stay byte-for-byte intact; a document that expresses its grants as root-level
dotted keys is refused rather than rewritten, and the running policy then stays
unchanged. A provider built without a mounted `permissions` namespace serves the
built-in policy and refuses changes with `unsupported`, so the in-memory policy
and the durable file can never diverge. A failed write also leaves the running
policy and the revision untouched.

The configuration store mounted the namespace at startup and keeps its own
in-memory copy. The administration commands read and write the file directly, so
do not edit the same file through `config <ns> set` / `config save` while using
them; `permissions reload` re-reads whatever is on disk, and `config reload
permissions` refreshes the store copy after an administration change.

Every changing command appends one audit record through the
`permissions-audit` logger: the actor (console or player name and uuid), the
action, the subject, the node, the result and the resulting revision. Read-only
`check` and `groups` are not audited. The record never contains a filesystem
path. Write access to `config/permissions.toml` is therefore equivalent to
permission administration: keep it operator-owned, and remember that a `!`
deny for `refrain.permissions.admin` removes a player's access to this command
tree even if the command itself was granted earlier.

A CLI flag that names the same setting is an explicit override and wins over
both the TOML file and imported properties.

To migrate a Java `server.properties`:

```bash
build/Release/bin/refrain-tools config import-properties \
    --in server.properties --out-dir config
```

`--import-properties` on `refrain-server` only installs the values at runtime as
the fallback layer; it never rewrites the TOML files.

## Console

The server reads commands from stdin. The scripted replay format uses the same
commands with a leading tick number. Dirty configuration is saved on shutdown;
`config reload` changes the store but running subsystems keep their startup
snapshot until restart.

## In-game commands

The server announces a small command tree after joining:

| Command | Effect |
|---|---|
| `/help` | list the available commands |
| `/list` | show connected players |
| `/say <message>` | broadcast a message to every player |
| `/gamemode <mode>` | change the calling player's game mode |
| `/defaultgamemode <mode>` | persist the world's default game mode |
| `/difficulty <0-3>` | persist and broadcast the world difficulty |
| `/hardcore <on\|off>` | persist hardcore for new logins |
| `/time <...>`, `/weather <...>` | read and change the overworld clock and weather |
| `/tp <x y z>`, `/tp <target>`, `/tp <targets> <x y z>`, `/tp <targets> <destination>` | move the source or the selected entities (also `/teleport`); every target can be a bare player name or an entity selector |
| `/setblock <x y z> <block> [replace\|keep]` | place one block |
| `/fill <from> <to> <block> [replace\|keep\|hollow\|outline]` | edit a block region |
| `/clone <from> <to> <destination> [replace\|masked]` | copy a block region |
| `/give <targets> <item> [count]` | add items to the inventory of every selected player |
| `/me <action>` | broadcast an emote |
| `/msg <targets> <message>` | whisper to every selected player (also `/tell` and `/w`) |
| `/save-all [flush]` | flush dirty chunks and the clock state to the store |
| `/mods <command>` | list, verify, install, uninstall, reload, reload content data or manage the trust state of mods (requires `refrain.mods.admin`; see [Mod management](#mod-management)) |
| `/permissions <command>` | check, grant, revoke, list groups or reload the permission policy (requires `refrain.permissions.admin`; see [Permission administration](#permission-administration)) |

Entity selectors (`@p`, `@a`, `@r`, `@s`, `@e`, `@n`) and the
`limit`/`sort`/`distance`/`x`/`y`/`z`/`dx`/`dy`/`dz`/`name`/`gamemode`/`type`
filters are accepted wherever a command takes a target in the table above.
Selectors resolve against the players in play; a filter the server does not
model is rejected instead of ignored. The draw behind `@r` and `sort=random`
is derived from the command source, the world tick and the command text, so a
replay reproduces it. The full grammar and the v1 limits are in
[Commands](commands.md#entity-selectors).

Every in-game command declares a stable permission node and a vanilla ladder
fallback level. With an active provider the policy decides who holds the node;
without a provider every player is at the `everyone` fallback level, so only
the nodes listed as `everyone` below are visible and runnable. The console
ignores the nodes and may run every console command.

| Command | Permission node | Fallback level |
|---|---|---|
| `/help` | `refrain.command.help` | everyone |
| `/list` | `refrain.command.list` | everyone |
| `/say <message>` | `refrain.command.say` | gamemaster |
| `/gamemode <mode>` | `refrain.command.gamemode` | gamemaster |
| `/defaultgamemode <mode>` | `refrain.command.defaultgamemode` | gamemaster |
| `/difficulty <0-3>` | `refrain.command.difficulty` | gamemaster |
| `/time <...>` | `refrain.command.time` | gamemaster |
| `/weather <...>` | `refrain.command.weather` | gamemaster |
| `/hardcore <on\|off>` | `refrain.command.hardcore` | admin |
| `/tp <...>`, `/teleport <...>` | `refrain.command.teleport` | gamemaster |
| `/setblock <...>` | `refrain.command.setblock` | gamemaster |
| `/fill <...>` | `refrain.command.fill` | gamemaster |
| `/clone <...>` | `refrain.command.clone` | gamemaster |
| `/give <...>` | `refrain.command.give` | gamemaster |
| `/me <action>` | `refrain.command.me` | everyone |
| `/msg <targets> <message>`, `/tell`, `/w` | `refrain.command.msg` | everyone |
| `/save-all [flush]` | `refrain.command.save-all` | owner |
| `/mods <command>` | `refrain.mods.admin` | admin |
| `/permissions <command>` | `refrain.permissions.admin` | admin |

The tree snapshot and the completion list omit a node the player's subject may
not use, and the same check rejects the command at execution, so the three
paths agree. A denied command answers with the missing node instead of a
generic parse error.

The console reads the same commands without a permission check; its table:

| Command | Effect |
|---|---|
| `stop` | stop after the current tick |
| `config names` | list mounted configuration namespaces |
| `config <ns> get <key>` | print one typed value |
| `config <ns> set <key> <value>` | update the user layer in memory |
| `config save [ns]` | persist dirty namespaces (all when omitted) |
| `config reload [ns]` | re-read files; running subsystems need a restart |
| `save` | flush pending snapshots and commit the world |
| `tps` | print rolling tick work avg/p99/max |
| `net` | print connection/packet/byte counters |
| `hash` | print the state hash |
| `pos` | print the player position |
| `move <dx> <dy> <dz>` | move the player by a delta |
| `walk <dx> <dz>` | move the player on the horizontal plane |
| `jump` | apply a jump impulse |
| `gamemode <mode> [player]` | change a player's game mode immediately |
| `heal [player]` | restore the player to full health |
| `food [player] <0-20>` | set the food level |
| `damage [player] <amount>` | apply one damage hit |
| `xp [player] <points>` | add experience points |
| `dig <x> <y> <z>` | remove a block and wear the first damageable inventory stack |
| `place <x> <y> <z> <block>` | place a block state |
| `give <item> <count>` | add items to the inventory |
| `inv` | print the inventory |
| `spawn <type> <x> <y> <z>` | spawn an entity |
| `entities` | list entities |
| `kill <entity-id>` | remove an entity |
| `time query` | print the game time and the daylight clock |
| `time set <ticks\|day\|noon\|night\|midnight>` | move the daylight clock |
| `time add <ticks>` | add ticks to the daylight clock |
| `time pause` / `time resume` | stop or resume the daylight clock |
| `weather clear\|rain\|thunder [duration]` | switch the weather for a number of ticks |
| `mods <command>` | list, verify, install, uninstall, reload, reload content data or manage the trust state of mods (see [Mod management](#mod-management)) |
| `permissions <command>` | check, grant, revoke, list groups or reload the permission policy (see [Permission administration](#permission-administration)) |
| `palette-gc` | rebuild the world palette while the world is quiesced |
| `schedules` | list periodic maintenance tasks and their counters |
| `help` | list commands |

## Mod management

Operators manage installed mods from the console and from an op-only in-game
command. Both frontends call the same application service, so the status lines,
the error text and the audit entry are identical whichever one ran the command.

| Command | Effect |
|---|---|
| `mods list` | list the running composition: id, version, loader, whether code runs, where the mod came from and the services it provides |
| `mods installed` | list the install receipts of the content store |
| `mods verify <package.rfmod>` | verify a package (structure, digests, signature, trust) without installing it |
| `mods install <package.rfmod> confirm` | install a package into the content store |
| `mods uninstall <id>[@<version>] confirm` | remove one or every installed version of a mod |
| `mods reload <id>[@<version>]` | reload a mod that is part of the running composition |
| `mods reload-data` | rebuild the datapack content view (recipes, loot tables, advancements, worldgen documents, assets) without restarting |
| `mods trust` | show the install policy, the trust anchors and the recorded signer pins |
| `mods trust pin <id> confirm` | pin the signer recorded by the highest installed version |
| `mods trust clear <id> confirm` | clear a signer pin |

`install`, `uninstall` and the trust changes are destructive and need the
literal `confirm` argument; without it the command is refused, audited and
changes nothing. Every command accepts `--dry-run`, which reports what would
happen without writing store state.

The command surface reads the install/trust policy from the same
`config/mods.toml` the startup bootstrap uses, and its own switches from
`config/mods_admin.toml`:

```toml
[lifecycle]
# Apply an install or uninstall to the running composition while the server
# runs. Production defaults are off: the store change lands on the next start.
hot_install = false
# Rebuild a loaded mod in place.
hot_reload = false
# Rebuild the datapack content view (data and assets) in place.
hot_reload_data = false
```

The policy file is the source of truth for every runtime install. One-run
command-line overrides such as `--content-trusted-key` or `--allow-downgrade`
apply to the startup bootstrap only; the console and in-game commands always use
`config/mods.toml`.

The in-game command is gated by the `refrain.mods.admin` permission node and is
only announced to a subject that holds it. A player without it is denied with a
message naming the node; the command tree is filtered per player, and the
completion list follows the same filter, so one player's tree is never shown to
another. The server console holds every node and keeps its unconditional
`mods` console command.

Who holds the node is decided in `config/permissions.toml`: list the player in
`[ops].players` to make them an operator, or grant the node to one player in
`[grants]`. The old `[admin] operators` list of `config/mods_admin.toml` is not
read; move its entries to `[ops].players` (or a `[grants]` rule) when upgrading.
A composition without the permission service gives every player the `everyone`
fallback level, so `/mods` is hidden and denied for all players and remains
available only on the server console.

Installing and uninstalling change the content store immediately. Whether the
running composition also changes is controlled by `hot_install`; with it off
(the production default) the command reports `restart required` and the change
lands on the next start. Reload needs `hot_reload`. A hot change is applied by
the lifecycle registry at a tick boundary; a build without that registry
answers `unsupported`, naming the missing layer, instead of pretending the
composition changed.

### Hot lifecycle

The server builds the lifecycle service from the composition it is running and
from the catalog the start resolved: the same content-store roots, install
receipts and effective auto-scan policy. A staged change therefore follows the
same rules as the next start would, and the running composition only changes
when those rules resolve the mod into it. With discovery on (the default) a
trusted installed mod resolves; with `--no-auto-scan` and the mod not listed by
the gamepack, the install command keeps the receipt for the next start and
refuses with the reason instead of joining the running composition. A store
change never rewrites `mods.lock`; the next start reports the change as drift
until the lock is refreshed.

A staged change is published at a tick boundary. The registry switch is atomic
and no package or store IO happens there: reading and verifying the package,
opening a library and building the replacement providers all happen on the
command path before the change is staged. Until that boundary the running
composition keeps calling the current generation.

- `hot_install = true` makes `mods install` and `mods uninstall` stage their
  running-composition half after the store transaction. The store change is
  durable either way; a staging refusal leaves the receipt installed for the
  next start instead of rolling the store back.
- `hot_reload = true` makes `mods reload <id>` rebuild the active generation as
  the next one. After the commit, handles from the previous generation fail as
  stale; a call that started before the switch is drained for up to five
  seconds before the retired activation stops and its effects unwind.
- With a gate off nothing is staged. `mods install`/`mods uninstall` still
  change the content store and report `restart required`; `mods reload` is
  refused with the gate named. The change lands on the next start.
- A chain wrapper is an ordinary hot-swappable provider: its own provider slot
  is staged and published independently of the chain base, so a wrapper reload
  or uninstall never touches the base's slot. This does not make the base
  swappable; see [Permission administration](#permission-administration).

A successful reload or uninstall does not disconnect players and does not
unload chunks: the world keeps ticking with the same entities, chunks and
simulation state. What changes from the next tick on is which provider
implementations the tick loop and the other mods reach. Content and registry
data a mod contributed were read at start; rebuilding its code generation does
not re-read them. A native library is never unloaded while the process runs, so
reloaded code accumulates retired mappings (eight generations by default before
a further reload is refused).

Not every mod can be hot-switched. A change is refused with the reason named
when the mod runs statically linked code or provides a service the running
process owns (`refrain:sim`, `refrain:world`, `refrain:storage`,
`refrain:net.protocol`, `refrain:net.session`, `refrain:transport` or
`refrain:runtime`). A package-provided loader selected by `[loaders]` is part
of the bootstrap composition: unloading or reloading its provider, or changing
the loader plan, is refused for a process restart whether or not the loader
has active guests, and no loader state is handed over. A mod that another
active mod still requires cannot be uninstalled. The refusal is audited, and
the store change stays durable for the next start.

Every operation writes one line through the `mod-audit` logger with the actor
(console, or the player uuid), the action, the mod id and version, the package
digest, the signer key id, the policy in force and the result. Refused and
failed operations are audited too:

```text
[mod-audit/info] console ran install on example.mod 1.0.0 from archive <blake3> signed by key 'first-party' under the strict policy, the result was ok after 4ms
```

### Content reload

The datapack content the server reads is one re-buildable content view: the
published content composition (when `--content-store` is used) with every
`--datapack` and `--dev` directory layered above it, i.e. the same stack the
next start would mount. `mods reload-data` rebuilds that stack on a background
thread, loads and validates it, and publishes the result at the next tick
boundary. The command returns immediately: it queues the rebuild, reports the
generation that stays live for the rest of the tick and never makes the tick
wait for a build.

The gate is `[lifecycle] hot_reload_data` in `config/mods_admin.toml`, off by
default. With the gate off the command is refused and names the file; with the
gate on a runtime that has no content view answers `unsupported` and names the
missing layer.

A reload replaces the content layer: recipes, loot tables, advancements,
worldgen documents, structure templates, tags and the file/asset layer every
layer-aware consumer reads. Readers take the live snapshot once per tick and
never hold it across a tick boundary; the snapshot keeps the view and its
registry generation alive, so the previous view is released when the last
reader drops it and a tick that started on the old view finishes on it.

Chunk generation follows the published generation. A tile worker composes the
published view over the installed game-data directory when a publish advances
the generation, so a worldgen document, structure template or tag document the
view changes is generation input for the chunks produced after the publish.
Tag documents merge with the datapack rules for every tag kind: the installed
document holds the lowest-priority values, each view layer appends its values,
and a layer with `"replace": true` clears everything below it. A biome tag
therefore keeps the installed values a feature predicate or structure match
needs unless the view replaces it. A generator captures the generation it was
built from; the worker swaps the generator between tiles, so the previous
generator finishes the tile it is producing (up to `tile_size` squared chunks,
64 by default), queued tiles are served by the newest generation, and chunks
already written keep their content. A view that changes nothing chunk
generation reads costs no copy and produces byte-identical chunks, which is the
ordinary recipe or loot reload. The merged tree of a generation is a temporary
directory removed when the last generator that captured it is destroyed; a
leftover tree from a crashed process is swept when a process first materializes
a content generation.

Registry data follows the same rule with two boundaries:

- A change to block, item or entity registry documents
  (`data/<namespace>/block/...`, `data/<namespace>/item/...`,
  `data/<namespace>/entity_type/...`) is published as a new immutable registry
  generation together with the view. Its entry ids are assigned per registry
  kind in content-key order and every entry records its document digest, so the
  mapping is a pure function of the content and a snapshot keeps the generation
  it started with. The mapping is a data-layer identity: chunk generation
  resolves block names on demand from the reloadable worldgen documents and
  tag documents, and a stored palette keeps canonical block-state keys rather
  than numeric ids, so no remap is needed and no registry document change is
  generation-observable by itself. The commit names the changed class and says
  that generated chunk content changes only through worldgen and tag
  documents. A registry document path that cannot define an entry is refused as
  restart-required instead of publishing an unchanged mapping;
- A change to a registry container (`tables.rvtb` or
  `protocol_registry.json`) is refused with `restart required`, naming the
  changed files. The server froze the numeric identities of those tables and
  the wire registry catalog at startup, and a connected client received the old
  catalog at login. A pack that changes both classes is refused as one unit
  rather than applying the document half.

The spawn prefill of a fresh world runs before the first publish, so it takes
the composition-root boot view and binds the same generation the tile workers
will stream from: a spawn chunk and a streamed chunk of the same tile are
produced from one generation.

A reload does not replace mod code or the mod composition; that is
`mods reload <id>` under `hot_reload`, not `mods reload-data`.

The experimental per-chunk scheduler keeps its boot content after a reload: it
runs one frozen shared block-state table whose ids every worker generator has
already resolved, so it cannot be rebound safely. A composition that selects
that path also declares that it cannot bind registry generations, and a
registry-document reload is then refused as restart-required with the scheduler
named instead of reporting a publish that nothing rebinds. The tile path is the
production path and is rebound.

A failed rebuild (a malformed document, a missing layer, a validation error) is
rolled back: the live generation stays and the error names the layer and the
path. A reload does not disconnect players and does not unload chunks; a player
standing in generated terrain sees no change. Every successful publish logs one
line through the `content` logger:

```text
[content/info] published content view generation 2 with 2 content layers, 412 files, 18 recipes, 9 loot tables, 4 advancements, 121 worldgen documents, 0 structures and 36 tags
```

## Player state

The server owns its players' positions, health, hunger, experience and death
state; a client's movement packets are validated against the world and rejected
when they walk through a block, report a speed a walking or jumping player
cannot reach, or jump higher than the game allows. A rejected request is
answered with the authoritative position, so the client snaps back instead of
keeping the impossible position.

A teleport acknowledgement follows the same rule by default
(`teleport_confirmation = "vanilla"` in `network.toml`): the server snaps the
player to the position it sent and validates the acknowledgement's reported
position and rotation as a movement, sending a fresh corrective teleport when
the report is unreachable. Setting `teleport_confirmation = "hardened"` keeps
the server-sent position and ignores the reported position, adopting only the
requested view angle.

Falling hurts, drowning and the void hurt, hunger drains while sprinting and
regenerates health while saturation and food are high, and zero health shows the
death screen. The respawn request is accepted only from a dead player and
returns it to the world spawn point with full health and food. `/gamemode`
switches the rules on the next tick: creative takes no damage and may fly,
spectator passes through blocks, adventure and spectator cannot break or place
blocks.

Survival mining is server-authoritative. The client reports the selected hotbar
slot and the start, stop and abort block actions; the server accumulates the
destroy progress from the block's destroy time and the held tool, shows the
destroy-stage animation to nearby players, writes air when the progress
completes and damages the tool. An incorrect tool mines slower, a block that
needs a tool tier leaves its break progress without the tool bonus, and
creative breaks immediately. Broken blocks do not drop items yet, and neither
placement rules nor neighbour updates are implemented.

A replay script exercises a deterministic path:

```text
0 place 0 64 0 minecraft:dirt
5 hash
10 stop
```

```bash
build/Release/bin/refrain-server \
    --gamepack gamepack/gamepack.toml \
    --world /path/to/world \
    --script replay.txt \
    --hash-every 5 \
    --ticks 20
```

Two runs over the same world and script produce the same hash for the same
tick.

## Client

The server accepts the protocol versions its provider declares, currently
protocol 777 (Minecraft Java Edition 26.3), so an unmodified client joins with
the address the server prints on startup (`[net]: listening on ...`). The
server list reply advertises that accepted set as `version.protocol_window`, and
a client naming any other version is disconnected during the handshake. Set
`online_mode = false` in `network.toml` to accept any username; enable it when
the server is reachable from outside the machine.

The client is accepted when the following hold on a fresh join:

- the join screen leaves `Loading terrain` and the player stands on the
  generated terrain at the world spawn;
- the tab list shows the player, and a second client sees the first one move;
- opening the inventory shows the hotbar and the 27 main slots, and a
  left-click moves a stack between a slot and the cursor;
- closing the inventory with a stack on the cursor puts the stack back into
  the first free inventory slot.

The server owns the viewport: it streams `view_distance` chunks around the
player and tells the client to unload the chunks that leave that square, so a
client with a larger render distance still sees only the server viewport.

## Persistence and recovery

### Autosave and backups

The default recovery point objective (RPO) for dirty chunks is one autosave
interval: 6,000 ticks, or five minutes at 20 ticks per second, plus time to
finish the write. Set `autosave_interval_ticks` in `storage.toml` or pass
`--autosave-interval-ticks`; zero disables periodic saves. A crash can lose
changes since the last successful commit. Slow ticks, a full writer queue
or repeated I/O failures can extend that window without a fixed limit.
A queued snapshot is not a commit. Run the console `storage` command to see
whether autosave is healthy, and check the storage log for skipped saves and
failures; correct disk space or permission errors before retrying.

Use the console `save` command to drain the writer and flush dirty chunks.
Wait for `saved all dirty chunks`, then stop the server cleanly and check
for shutdown errors. Copy or snapshot the entire world directory while it
is closed. Keep metadata, palettes, dimensions, players and auxiliary stores
together: a live file copy or a single region can mix revisions. Keep the
matching configuration, mods and data packs separately. Test a restore in
a fresh directory before relying on the backup.

### Palette maintenance

Back up first. Budget roughly twice the world size for the original and
rebuilt worlds combined, plus room for the intermediate Anvil export and
any backups. This is an estimate, not a ceiling. With the server stopped,
`refrain-tools world palette-gc --from rwf-world --to compact-world` writes
a separate world. Check the result before switching paths.

The console `palette-gc` command instead drains writes, pauses simulation
and swaps in a rebuilt sibling directory. Reserve a quiet maintenance
window for the entire rebuild and reload. If the store cannot reopen, the
server stops. After an interruption, preserve the sibling directories and
`<world>.palette-maintenance.json` alongside the world. Opening the store
uses that marker to finish or roll back the swap; do not delete it or run
another writer during recovery.

### Crash recovery

An RWF region with a readable header selects the newest readable index
slot. Losing the latest slot can roll that region back independently of
others. If the world fails to open or reports damage, stop all writers and
preserve the failed state before attempting recovery.

1. Run `refrain-tools world fsck rwf-world` offline. Resolve any pending
   palette swap at its original location before moving the world.
2. On a working copy, `refrain-tools world fsck rwf-copy --repair` can
   rebuild damaged region indexes from surviving records. A chunk may
   revert to older data or be missing. Run `world fsck` again and inspect
   the result before serving it.
3. If the store cannot open, metadata or auxiliary records are damaged, or
   salvage is incomplete, restore the last verified whole-world backup.
   In the worst case, allow for a full scan, restore and recheck. Downtime
   depends on world size and disk speed. Changes since the backup may be
   lost; without a backup, unreadable records may be unrecoverable.

### World generation cache

Directory snapshots are read in place. For ZIP snapshots, use a trusted,
writable local data directory without symbolic links, separate for each
server account. The server creates an owner-private `.refrain-worldgen`
directory beside the ZIP. Processes on the same host serialize publication
by the full BLAKE3 digest of the archive. A miss stages the ZIP (up to
256 MiB) and its extracted files (up to 1 GiB total, 512 MiB per entry).
A lock wait can time out after 60 seconds. No system temporary directory
is used as a fallback.

A matching `.ready` marker and data directory allow reuse without checking
every file. A missing or invalid marker starts a new generation without
replacing paths held by readers. After 16 unusable generations for one
digest, materialization fails. Old digests and generations remain on disk.
The cache is disposable: to reclaim space or recover from damaged files,
stop every server using the cache and remove `.refrain-worldgen` offline.
Keep the source ZIP, not the cache, in backups.

## World conversion

```bash
build/Release/bin/refrain-tools world import --from vanilla-world --to rwf-world
build/Release/bin/refrain-tools world export --from rwf-world --to vanilla-world
build/Release/bin/refrain-tools world info rwf-world
build/Release/bin/refrain-tools world fsck rwf-world
build/Release/bin/refrain-tools world diff world-a world-b
```

Import keeps chunk contents, block palette keys, block entities, biomes and
light. It also accepts a world saved by an older data version inside the
supported migration window (see [World data version
migration](#world-data-version-migration)): every record is fixed for its type
before it is converted, and the resulting RWF world records the current data
version. The import line reports the source data version, the number of fix
steps, how many records changed and the resulting data version. A world from
outside the window, a record whose version is newer than the current one, or a
corrupt record fails closed; the source world is never modified.

`--dry-run` validates the source the same way and prints the plan without
creating the target:

```bash
build/Release/bin/refrain-tools world import --from vanilla-world --to rwf-world --dry-run
```

Export writes the vanilla Anvil layout expected by the matching DataVersion.

## World data version migration

A world directory records the game data version its records were written with.
This build reads one data version: a world saved by an older build is upgraded
before it is opened, and a world from a version outside the supported window is
refused with the recorded version and the window named in the error.

Anvil import and the RWF open path share the same built-in DataFixer: the fixes
for a record type are implemented once and applied by whichever path reads the
record, so importing an old Anvil world and opening an equivalent older RWF
world produce the same records. The window is a property of the fix table, not
of one storage format.

The upgrade runs automatically at startup through the built-in
`refrain.world.datafix` mod. It rewrites the version-sensitive records, then
stamps the new data version into the level record and the saved-data headers. A
world already at the current version is opened unchanged, and a second start
does no work. `refrain-tools world info` prints the recorded `data_version`, so
an operator can check a world before and after an upgrade.

The supported source window is data version 5013 through 5023: the two
reference schema changes registered after 5013 (the removed block-transformer
item component and the renamed buried-treasure map item name) are applied, and
no reference schema change exists between 5016 and 5023.

- **Back up the world directory before the first start of a build that
  upgrades it.** The upgrade rewrites records in place and there is no
  automatic rollback to the older version; a directory copy or a filesystem
  snapshot is the rollback path.
- The version stamp is written last. If the upgrade fails, the world stays
  recorded at its old version and the next start refuses it instead of serving
  half-upgraded records; the start that failed can simply be retried, because
  every record rewrite is idempotent.
- Upgrading from a version older than the supported window is refused, for
  both an Anvil import and an RWF open. The same applies to a world in a legacy
  storage layout the importer does not read yet, such as a pre-1.13 `.mcr`
  world or a pre-1.18 section layout. Open the world once in Minecraft 26.3 (or
  a newer build) to bring it forward, then import or start it with Refrain
  again. A world newer than this build is refused as well; do not copy a world
  back from a newer build.
- A corrupt record fails the whole operation: the import does not write the
  target world's metadata, so an interrupted or failed import is never opened
  as a half-upgraded world, and the source directory is left untouched.
- The migration is a mod. A custom gamepack that does not load it refuses an
  older world and leaves it untouched; only the current data version opens.

## Logging and crash reporting

Every start attaches two log sinks at the level selected by `--log-level` or
`[logging].level`: the console (stderr) and a rotating file at
`logs/refrain.log`. The file sink keeps four files of 16 MiB each and rotates
the oldest out. The first start creates `logs/`, and a start where it cannot be
created continues with console logging only and says why; startup never fails
because of a diagnostic sink.

### Console colour

The console colours the level field only, and only when that is useful. The
default mode is `auto`: stderr is coloured when it is an interactive terminal
and stays plain when it is redirected to a file, a pipe or CI. The log file
never contains escape sequences, and a captured console stream keeps the same
line shape as plain output.

The `REFRAIN_COLOR` environment variable overrides the mode with `auto`,
`always` or `never`; an unknown or empty value is ignored. `NO_COLOR` disables
colour inside the automatic mode when it holds any non-empty value. It does not
override an explicit `always`, because a caller that asks for colour on a
redirected stream wants the escape sequences in that stream:

```bash
REFRAIN_COLOR=always ./refrain-server ... 2> server.log   # escapes in the file
NO_COLOR=1 ./refrain-server ...                           # plain auto output
```

### Startup banner

An accepted start prints a plain monochrome, left-aligned banner to stdout
before the startup summary: a half-block katakana `リフレイン` wordmark and a
wide-tracked `REFRAIN` line. The startup log already emits the complete version
string, so the banner does not repeat it. The banner contains no ANSI colour or
escape sequences and no decorative frame. A terminal without UTF-8 gets a plain
ASCII wordmark, and a terminal narrower than the banner gets a compact one-line
`REFRAIN` form instead of wrapping.

The banner goes straight to stdout and never enters the logger, the
`logs/refrain.log` file or `refrain-tools`. `banner = "auto"` prints it only
when stdout is an interactive terminal, so redirected and piped output stays
plain; `banner = "always"` prints it even when redirected, and
`banner = "never"` suppresses it. `--check` and `--dump-gamepack` never print
it, even with `always`.

### Crash reporting

Crash reporting is also on by default. The local crash database is `crash/`
under the working directory; `--crash-dir <dir>` overrides the location. Crash
dumps and their metadata stay local. When the build enables Crashpad, the
server resolves `crashpad_handler` from its own directory (the release archive
ships it beside the server) and starts the handler as a child process. When
Crashpad is not attached, the platform fault handler is installed instead: it
writes `crash_marker.txt`, and on Windows it also writes a native `.dmp`
minidump through dbghelp. The server log says which reporter is active and
where the database lives.

## See also

- [Building](building.md) for the toolchain, presets and build options behind
  the binaries used in this guide.
- [World generation data](worldgen.md) for the datapack and structure templates
  a generated world reads.
- [Mods and gamepacks](modding.md) for the composition `--gamepack` selects and
  the configuration namespaces mods read.
