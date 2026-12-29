# Headless test client

`headless_client` is a command-line Titanium client with no graphics and no game assets. It speaks the same reliable UDP protocol as the real client: loginserver, world, character select or create, and zone-in. It is meant for post-deploy checks and for measuring zone CPU and memory with simulated players.

The default server build does not compile this target. Enable it with `-DEQEMU_BUILD_HEADLESS_CLIENT=ON`.

## Protocol

This client uses **Titanium** (login UDP **5998**).

Titanium is the Classic client the character-creation path already validates (race, class, deity, and the Titanium stat tables). Its login opcodes and world/zone signatures are the smaller of the two well-supported stacks, and the server identifies a Titanium session from the first world packet (`OP_SendLoginInfo`, 488 bytes) and the first zone packet (`OP_ZoneEntry`, 68 bytes). RoF2 on port 5999 would also work, but its structs and zone-in sequence are larger and were not required for this check.

The client reuses `common/net` reliable UDP (`ReliableStreamConnection`), the Titanium packed structs, and the login DES block from the loginserver protocol. It does not load EverQuest client files.

## Build

```bash
cmake -S . -B build -DEQEMU_BUILD_HEADLESS_CLIENT=ON -DEQEMU_BUILD_LOGIN=ON
cmake --build build --target headless_client
```

The binary is `build/bin/headless_client` (or `build/release/bin/headless_client` for the release tree).

## Accounts

Create each test account with the loginserver, from the server directory that contains `login.json` and `eqemu_config.json`:

```bash
./loginserver login-user:create headless1 'your-test-password'
```

Do not commit passwords. The load script generates a password for the run and passes it on the command line.

World must be registered with that loginserver (`world.loginserver` host and port). Titanium clients connect to login port 5998. The loginserver world listener defaults to TCP 5998; that is a different protocol on the same port number.

## Run

```bash
./headless_client \
  --host 127.0.0.1 \
  --login-port 5998 \
  --account headless1 \
  --password 'your-test-password' \
  --count 1 \
  --duration 30 \
  --zone qeynos \
  --walk-delta 20 \
  --json /tmp/headless.json \
  --verbose
```

Walk a relative loop, then zone along a Classic path:

```bash
./headless_client \
  --host 127.0.0.1 \
  --account headless1 \
  --password 'your-test-password' \
  --duration 8 \
  --zones qeynos,qeynos2,qeytoqrg \
  --walk-delta 20 \
  --verbose
```

Useful flags:

| Flag | Meaning |
| --- | --- |
| `--host` | Loginserver host |
| `--login-port` | Titanium login port, default 5998 |
| `--world-port` | World port, default 9000 |
| `--account-prefix` | Accounts are `PREFIX1` .. `PREFIXN` |
| `--count` | Concurrent bots |
| `--ramp` | Bots started per second |
| `--duration` | Seconds to stay in each zone after the handshake |
| `--zone` | Require this zone short name on the first zone-in |
| `--zones` | Comma-separated zone short names to visit in order |
| `--hops` | Number of zone changes along the default Classic path when `--zones` is omitted |
| `--walk-delta` | Walk bound around the zone-in spawn, default 20 units |
| `--db-host` / `--db-port` / `--db-user` / `--db-password` / `--db-name` | Database used to look up `zone_points` before a hop |
| `--maps-dir` | Maps directory. If `water/<zone>.wtr` is present, the client walks into that zone-line region before requesting the hop |
| `--server` | World long name; default is the first server in the list |
| `--json` | Write the summary |
| `--who` / `--say` | Optional chat after zone-in |
| `--combat` | After zone-in, walk to nearby attackable NPCs and melee them. Off by default |
| `--combat-radius` | Search radius for the next NPC, default 400 units |
| `--max-kills` | Stop combat after this many kills, default 3 |
| `--combat-duration` | Stop combat after this many seconds, default 20 |

Each bot logs in, selects a world, creates a Human warrior named from the bot index if that character is missing, enters the world, finishes the zone handshake through `OP_ClientReady`, walks back and forth within `--walk-delta` of the spawn point, then either logs out or requests the next zone.

`--combat` replaces that idle walk. The client learns NPCs from `OP_ZoneSpawns` / `OP_NewSpawn`, picks the nearest attackable NPC inside `--combat-radius`, walks there with the same `OP_ClientUpdate` steps used for zone lines, faces it, sends Titanium `OP_TargetMouse` (`0x6c47`), `OP_Consider` (`0x65ca`), and `OP_AutoAttack` (`0x5e55`, 4-byte on/off). Melee swings are server-side once auto-attack is on; the client keeps sending position updates every 500 ms and stays inside melee range. When the target dies it picks the next NPC until `--max-kills` or `--combat-duration`. Merchants, bankers, guildmasters, pets, corpses, players, city guards, and NPCs more than 8 levels above the character are skipped. If the character dies, the client echoes `OP_Death`, records the death, and disconnects so the loop cannot hang. Spellcasting, grouping, and loot are out of scope.

The `--json` summary adds a `combat` object with NPCs engaged, kills, damage dealt, starting and ending XP when the client saw profile or `OP_ExpUpdate` values, and any anti-cheat text (`MQWarp`, `MQGhost`, `MQZone`, `CheatDetected`) that arrived on a chat opcode.

The walk is relative to the position recorded at zone-in. South Qeynos spawn x is about -510, so an absolute ±20 bound never left the spawn tile.

`--zones` is the visit list. After the stay in the current zone the client looks up `zone_points` rows in that zone whose `target_zone_id` is the next zone, walks in a straight line toward the closest real point with `OP_ClientUpdate`. If `--maps-dir` has a water map, it continues into the zone-line region within 200 units of that point. Only then does it send Titanium `OP_ZoneChange` (`0x5dd8`). The request uses the position at the zone line, the same way a real client crossing a zone line does. It then waits for a success reply, reconnects to world with `zoning=1`, and follows the `OP_ZoneServerInfo` address the same way as the first zone-in. `--hops N` builds a short Classic adjacency path from the zone the character actually entered. From `qeynos` that default path is `qeynos` → `qeynos2` → `qeytoqrg`: South Qeynos connects to North Qeynos, and North Qeynos connects to the Qeynos Hills. `qeynos` is not adjacent to `qeytoqrg`, and `highpass` is not adjacent to the Qeynos Hills. Each hop target must already be running, or a launcher must be connected so world can boot it. If world replies `ZoneNotReady` (`success -1`) because a prior dynamic zone is still inside its idle shutdown window, the client waits and retries. A rejected or cancelled hop fails the bot with a `zone_hop` error.

If neither `--zones` nor `--hops` is set, the client stays in the spawn zone. That keeps `perf/run-player-load.sh` on one zone process.

The JSON summary reports per-step success counts, average step time, and per-bot errors. Exit status is 0 only when every bot finished every step.

A Human warrior created with start city Qeynos zones into `qeynos` on this database. That zone process must be running, or a launcher must be connected so world can boot it. `perf/run-player-load.sh` boots `qeynos` before the clients connect.

## Load measurement

```bash
./perf/run-player-load.sh
```

The script brings up the private MariaDB and PEQ database used by `perf/harness.py`, starts loginserver, world, and `qeynos`, creates accounts, and records zone CPU and RSS at 0, 1, 10, and 50 players. Set `HEADLESS_LOAD_SECONDS=300` for a five-minute stay. Set `HEADLESS_MAX_PLAYERS=10` to skip the 50-player point.

## Measured load

One run of `./perf/run-player-load.sh` on this VM, Titanium clients in `qeynos`, 300 seconds in zone at each player count. CPU percent is process time over wall time, so 100 means one full core. RSS is `VmRSS`.

| Players | Zone CPU % | Zone RSS | World RSS | Login RSS |
| --- | ---: | ---: | ---: | ---: |
| 0 | 0.27 | 98.5 MB | 28.1 MB | 18.0 MB |
| 1 | 0.65 | 100.9 MB | 28.5 MB | 18.5 MB |
| 10 | 1.40 | 103.1 MB | 28.5 MB | 18.6 MB |
| 50 | 10.10 | 111.1 MB | 28.9 MB | 18.6 MB |

All 1, 10, and 50 bots completed login, world, character, zone-in, the 300 second stay, and disconnect. Eight seconds after the 50-player disconnect, zone CPU was 0.75% and zone RSS was 111.5 MB. RSS did not fall back to the empty-zone figure in that window.

## Smoke test

```bash
./tools/headless_client/smoke.sh
```

This expects a server that is already running, or it calls the load harness with one bot and a short duration. The smoke run checks two things against the private harness server:

1. After a 12 second stay in `qeynos`, `walk_max_dist` is at least 10 and the saved `character_data` position is at least 5 units from the zone-in spawn. Spawn x in South Qeynos is far from 0, so this fails if the walk still uses an absolute ±20 bound.
2. A second login with `--zones qeynos,qeynos2,qeytoqrg` walks to each zone line, visits those three zones, completes zone-in in each, and disconnects cleanly. The hop check fails if any zone log contains `MQZone`, `CheatDetected`, or `Closest zone point`.

The hop zones must be booted. The smoke harness starts `qeynos`, `qeynos2`, and `qeytoqrg`. The PEQ `zone_points` rows for that path have real coordinates, so the walk-to-line path is exercised. It does not run in GitHub CI, because CI has no game database.
