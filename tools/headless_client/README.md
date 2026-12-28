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
  --json /tmp/headless.json \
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
| `--duration` | Seconds to stay in zone after the handshake |
| `--zone` | Require this zone short name |
| `--server` | World long name; default is the first server in the list |
| `--json` | Write the summary |
| `--who` / `--say` | Optional chat after zone-in |

Each bot logs in, selects a world, creates a Human warrior named from the bot index if that character is missing, enters the world, finishes the zone handshake through `OP_ClientReady`, walks in a short loop, then logs out.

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

This expects a server that is already running, or it calls the load harness with one bot and a short duration. It does not run in GitHub CI, because CI has no game database.
