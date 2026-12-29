#!/usr/bin/env python3
"""Player-load measurement using the headless Titanium client.

Boots the perf harness database, loginserver, world, and qeynos, then samples
zone CPU and RSS at 0, 1, 10, and optionally 50 connected players.
"""

from __future__ import annotations

import argparse
import json
import os
import secrets
import shutil
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

PERF = Path(__file__).resolve().parent
ROOT = PERF.parent
sys.path.insert(0, str(PERF))

import harness  # noqa: E402

ZONE = os.environ.get("HEADLESS_ZONE", "qeynos")
ZONE_PORT = int(os.environ.get("HEADLESS_ZONE_PORT", "7000"))
LOAD_SECONDS = int(os.environ.get("HEADLESS_LOAD_SECONDS", "300"))
MAX_PLAYERS = int(os.environ.get("HEADLESS_MAX_PLAYERS", "50"))
PREFIX = os.environ.get("HEADLESS_ACCOUNT_PREFIX", "headless")
LOGIN_PORT = 5998
WORLD_SHORT = "headless"


def log(msg: str) -> None:
    harness.log(msg)


def write_login_json() -> None:
    cfg = {
        "database": {
            "host": "127.0.0.1",
            "port": harness.DB_PORT,
            "db": harness.DB_NAME,
            "user": harness.DB_USER,
            "password": harness.DB_PASS,
        },
        "account": {"auto_create_accounts": False},
        "worldservers": {
            "unregistered_allowed": True,
            "reject_duplicate_servers": False,
        },
        "web_api": {"enabled": False, "port": 6000},
        "security": {
            "mode": 14,
            "allow_password_login": True,
            "allow_token_login": False,
        },
        "logging": {"trace": False, "world_trace": False},
        "client_configuration": {
            "titanium_port": LOGIN_PORT,
            "titanium_opcodes": "login_opcodes.conf",
            "sod_port": 5999,
            "sod_opcodes": "login_opcodes_sod.conf",
        },
        "general": {"listen_port": LOGIN_PORT},
    }
    (harness.SERVER / "login.json").write_text(json.dumps(cfg, indent=2) + "\n", encoding="utf-8")
    opcode_dir = Path(harness.SERVER)
    for name in ("login_opcodes.conf", "login_opcodes_sod.conf"):
        src = ROOT / "loginserver" / "login_util" / name
        dst = opcode_dir / name
        if src.exists():
            shutil.copy(src, dst)
    # Loginserver resolves opcodes from eqemu_config directories.opcodes.
    # It writes login_opcodes.conf there if the file is missing.


def write_world_config() -> None:
    harness.write_config()
    path = harness.SERVER / "eqemu_config.json"
    cfg = json.loads(path.read_text(encoding="utf-8"))
    world = cfg["server"]["world"]
    world["shortname"] = WORLD_SHORT
    world["longname"] = "EQEmu headless load"
    world["maxclients"] = "100"
    world["loginserver"] = {
        "host": "127.0.0.1",
        "port": str(LOGIN_PORT),
        "account": "",
        "password": "",
        "legacy": "1",
    }
    world["localaddress"] = "127.0.0.1"
    world["address"] = "127.0.0.1"
    cfg["server"]["directories"]["opcodes"] = str(ROOT / "utils" / "patches")
    path.write_text(json.dumps(cfg, indent=2) + "\n", encoding="utf-8")


def ensure_peq_zip() -> None:
    """Download the PEQ archive with a User-Agent. The dump host rejects Python's default agent."""
    req = urllib.request.Request(harness.PEQ_API, headers={"User-Agent": "eqemu-headless-client"})
    with urllib.request.urlopen(req, timeout=60) as resp:
        artifacts = json.loads(resp.read().decode())
    artifacts.sort(key=lambda a: a.get("created_at") or "", reverse=True)
    name = artifacts[0]["filename"]
    dest = harness.CACHE / name
    if dest.exists() and dest.stat().st_size > 0:
        return
    url = harness.PEQ_ZIP_TMPL.format(name=name)
    log(f"download {url}")
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_suffix(dest.suffix + ".partial")
    zip_req = urllib.request.Request(url, headers={"User-Agent": "eqemu-headless-client"})
    with urllib.request.urlopen(zip_req, timeout=180) as resp, tmp.open("wb") as out:
        shutil.copyfileobj(resp, out)
    tmp.replace(dest)


def ensure_zone_maps(zone: str) -> None:
    """Zone geometry is required once NPCs path or flee. The dump does not include maps."""
    base = "https://raw.githubusercontent.com/EQEmu/maps/master"
    specs = [
        (f"{base}/base/{zone}.map", harness.SERVER / "maps" / "base" / f"{zone}.map"),
        (f"{base}/water/{zone}.wtr", harness.SERVER / "maps" / "water" / f"{zone}.wtr"),
        (f"{base}/nav/{zone}.nav", harness.SERVER / "maps" / "nav" / f"{zone}.nav"),
    ]
    for url, dest in specs:
        if dest.exists() and dest.stat().st_size > 0:
            continue
        dest.parent.mkdir(parents=True, exist_ok=True)
        req = urllib.request.Request(url, headers={"User-Agent": "eqemu-headless-client"})
        try:
            with urllib.request.urlopen(req, timeout=120) as resp:
                dest.write_bytes(resp.read())
            log(f"map {dest.name} {dest.stat().st_size} bytes")
        except Exception as exc:
            log(f"map {dest.name} missing ({exc.__class__.__name__})")
            if dest.exists() and dest.stat().st_size == 0:
                dest.unlink()


def ensure_login_schema() -> None:
    schema = ROOT / "loginserver" / "login_util" / "login_schema.sql"
    if not harness.table_exists("login_accounts"):
        log("importing loginserver schema")
        harness.import_sql_file(schema)


def ensure_headless_build(bindir: Path) -> Path:
    binary = bindir / "headless_client"
    if binary.exists():
        return binary
    build_dir = bindir.parent
    log("building headless_client")
    subprocess.run(
        [
            "cmake",
            "-S",
            str(ROOT),
            "-B",
            str(build_dir),
            "-DEQEMU_BUILD_HEADLESS_CLIENT=ON",
        ],
        check=True,
    )
    subprocess.run(
        ["cmake", "--build", str(build_dir), "--target", "headless_client", "--parallel", "3"],
        check=True,
    )
    if not binary.exists():
        raise RuntimeError(f"headless_client missing at {binary}")
    return binary


def create_accounts(bindir: Path, count: int, password: str) -> None:
    for i in range(1, count + 1):
        user = f"{PREFIX}{i}"
        proc = subprocess.run(
            [str(bindir / "loginserver"), "login-user:create", user, password],
            cwd=str(harness.SERVER),
            text=True,
            capture_output=True,
        )
        text = (proc.stdout or "") + (proc.stderr or "")
        exists = harness.sql(
            f"SELECT COUNT(*) FROM login_accounts WHERE account_name='{user}'",
            harness.DB_NAME,
        ).strip()
        if exists != "1":
            raise RuntimeError(f"account create failed for {user}: {text[-500:]}")
        # Reruns reuse the account and set the password for this run.
        updated = subprocess.run(
            [str(bindir / "loginserver"), "login-user:update-credentials", user, password],
            cwd=str(harness.SERVER),
            text=True,
            capture_output=True,
        )
        if updated.returncode != 0:
            raise RuntimeError(
                f"account password update failed for {user}: "
                + ((updated.stdout or "") + (updated.stderr or ""))[-500:]
            )
        log(f"account {user} ready")


def sample_point(zone_pid: int, world_pid: int, login_pid: int, seconds: float) -> dict:
    return harness.sample_many(
        {"zone": zone_pid, "world": world_pid, "login": login_pid},
        seconds,
    )


def run_bots(
    binary: Path,
    password: str,
    count: int,
    duration: int,
    json_path: Path,
    extra: list[str] | None = None,
    account: str | None = None,
) -> dict:
    cmd = [
        str(binary),
        "--host",
        "127.0.0.1",
        "--login-port",
        str(LOGIN_PORT),
        "--password",
        password,
        "--count",
        str(count),
        "--ramp",
        "5",
        "--duration",
        str(duration),
        "--json",
        str(json_path),
        "--verbose",
    ]
    if account:
        cmd.extend(["--account", account])
    else:
        cmd.extend(["--account-prefix", PREFIX])
    if extra:
        cmd.extend(extra)
    elif ZONE:
        cmd.extend(["--zone", ZONE])
    cmd.extend(
        [
            "--db-host",
            "127.0.0.1",
            "--db-port",
            str(harness.DB_PORT),
            "--db-user",
            harness.DB_USER,
            "--db-password",
            harness.DB_PASS,
            "--db-name",
            harness.DB_NAME,
            "--maps-dir",
            str(harness.SERVER / "maps"),
        ]
    )
    log(f"running headless_client count={count} duration={duration} extra={extra or []}")
    proc = subprocess.run(cmd, text=True, capture_output=True)
    summary = {}
    if json_path.exists():
        summary = json.loads(json_path.read_text(encoding="utf-8"))
    summary["exit_code"] = proc.returncode
    if proc.returncode != 0:
        summary["stderr"] = (proc.stderr or "")[-4000:]
        summary["stdout_tail"] = (proc.stdout or "")[-1000:]
        if proc.stderr:
            log(proc.stderr[-2000:])
    return summary


def verify_walk(summary: dict) -> dict:
    """Confirm the bot walked a meaningful distance from a non-origin spawn."""
    bots = summary.get("bots") or []
    if not bots:
        return {"ok": False, "error": "no bot rows in summary"}
    bot = bots[0]
    spawn = bot.get("spawn") or {}
    spawn_x = float(spawn.get("x") or 0)
    spawn_y = float(spawn.get("y") or 0)
    walk_max = float(bot.get("walk_max_dist") or 0)
    name = bot.get("character") or ""
    row = harness.sql(
        f"SELECT zone_id, x, y, z FROM character_data WHERE name='{name}'",
        harness.DB_NAME,
    ).strip()
    parts = row.split("\t") if row else []
    saved = {}
    moved = 0.0
    if len(parts) >= 3:
        saved = {
            "zone_id": int(float(parts[0])),
            "x": float(parts[1]),
            "y": float(parts[2]),
            "z": float(parts[3]) if len(parts) > 3 else 0.0,
        }
        moved = ((saved["x"] - spawn_x) ** 2 + (saved["y"] - spawn_y) ** 2) ** 0.5
    ok = (
        bool(bot.get("ok"))
        and abs(spawn_x) > 50
        and walk_max >= 10
        and moved >= 5
    )
    return {
        "ok": ok,
        "character": name,
        "spawn_x": spawn_x,
        "spawn_y": spawn_y,
        "walk_max_dist": walk_max,
        "saved": saved,
        "saved_moved": moved,
        "row": row,
    }


def zone_log_violations(zones: list[str]) -> list[str]:
    hits = []
    needles = ("MQZone", "CheatDetected", "Closest zone point")
    for zone in zones:
        path = harness.OUT / "logs" / f"headless-{zone}.log"
        if not path.exists():
            hits.append(f"missing zone log {path.name}")
            continue
        for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
            if any(n in line for n in needles):
                hits.append(f"{zone}: {line.strip()}")
    return hits


def verify_hops(summary: dict, zone_list: str) -> dict:
    expected = [z.strip() for z in zone_list.split(",") if z.strip()]
    bots = summary.get("bots") or []
    if not bots:
        return {"ok": False, "error": "no bot rows in hop summary", "expected": expected}
    bot = bots[0]
    visited = bot.get("visited_zones") or []
    violations = zone_log_violations(expected)
    ok = bool(bot.get("ok")) and visited == expected and not violations
    return {
        "ok": ok,
        "expected": expected,
        "visited_zones": visited,
        "final_zone": bot.get("zone"),
        "error": bot.get("error"),
        "client_ok": bot.get("ok"),
        "cheat_or_zoneline_warnings": violations,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--smoke", action="store_true")
    args = parser.parse_args()

    smoke = args.smoke or os.environ.get("HEADLESS_SMOKE") == "1"
    max_players = 1 if smoke else MAX_PLAYERS
    # 12 seconds is 24 walk ticks. The bot turns at spawn±20, so logout lands
    # about 16 units from spawn instead of completing a full out-and-back.
    duration = 12 if smoke else LOAD_SECONDS
    points = [0, 1] if smoke else [n for n in (0, 1, 10, 50) if n <= max_players]
    hop_zones = os.environ.get("HEADLESS_ZONES", "qeynos,qeynos2,qeytoqrg")

    harness.OUT.mkdir(parents=True, exist_ok=True)
    bindir = harness.bin_dir()
    if not (bindir / "world").exists():
        harness.ensure_build()
        bindir = harness.bin_dir()

    ensure_peq_zip()
    zip_path, _url, digest = harness.resolve_peq_zip()
    harness.start_mysql()
    harness.import_database(zip_path, digest)
    write_world_config()
    write_login_json()
    harness.run_database_updates(bindir)
    ensure_login_schema()
    ensure_zone_maps(ZONE)
    if smoke:
        for extra_zone in hop_zones.split(","):
            extra_zone = extra_zone.strip()
            if extra_zone:
                ensure_zone_maps(extra_zone)
    harness.run_shared_memory(bindir, digest)
    client = ensure_headless_build(bindir)

    password = os.environ.get("HEADLESS_PASSWORD") or secrets.token_urlsafe(12)
    procs: list[harness.Proc] = []
    results: dict = {
        "zone": ZONE,
        "duration_sec": duration,
        "points": {},
        "bots": {},
    }
    try:
        login = harness.Proc(
            [str(bindir / "loginserver")],
            harness.OUT / "logs" / "headless-login.log",
            harness.SERVER,
        )
        procs.append(login)
        time.sleep(1)
        if not login.alive():
            raise RuntimeError("loginserver exited\n" + (harness.OUT / "logs" / "headless-login.log").read_text()[-2000:])

        world = harness.boot_world(bindir)
        procs.append(world)
        zone, _boot = harness.boot_zone(bindir, ZONE, ZONE_PORT, "headless")
        procs.append(zone)
        hop_procs = []
        if smoke:
            port = ZONE_PORT + 1
            for extra_zone in hop_zones.split(","):
                extra_zone = extra_zone.strip()
                if not extra_zone or extra_zone == ZONE:
                    continue
                extra, _ = harness.boot_zone(bindir, extra_zone, port, "headless")
                hop_procs.append(extra)
                procs.append(extra)
                port += 1
        time.sleep(2)

        create_accounts(bindir, max(points), password)
        if smoke:
            # A previous hop run leaves the character in the last zone. Put it
            # back in South Qeynos so the walk check still starts from spawn.
            harness.sql(
                "UPDATE character_data SET zone_id=1, zone_instance=0, x=-510, y=57, z=3.75 "
                "WHERE name='Hcxqaa'",
                harness.DB_NAME,
            )

        for n in points:
            if n == 0:
                sampled = sample_point(zone.pid, world.pid, login.pid, 15)
                results["points"][str(n)] = sampled
                log(f"sample {n} players: {sampled}")
                continue

            json_path = harness.OUT / f"headless-{n}.json"
            # Sample while the bots are in zone. Start the sampler after a ramp window.
            holder: dict = {}

            def _sample() -> None:
                time.sleep(min(25, max(8, n)))
                holder["sample"] = sample_point(zone.pid, world.pid, login.pid, min(20, duration))

            import threading

            thread = threading.Thread(target=_sample)
            thread.start()
            extra = ["--zone", ZONE, "--walk-delta", "20"]
            summary = run_bots(client, password, n, duration, json_path, extra=extra)
            thread.join()
            results["bots"][str(n)] = summary
            results["points"][str(n)] = holder.get("sample")
            log(f"bots {n}: ok={summary.get('ok')} sample={holder.get('sample')}")
            if not summary.get("ok"):
                results["ok"] = False
                break
            if smoke:
                walk = verify_walk(summary)
                results["walk"] = walk
                log(f"walk check: {walk}")
                if not walk.get("ok"):
                    results["ok"] = False
                    break
                time.sleep(4)
                hop_json = harness.OUT / "headless-hops.json"
                hop_summary = run_bots(
                    client,
                    password,
                    1,
                    8,
                    hop_json,
                    extra=["--zones", hop_zones, "--walk-delta", "20"],
                    account=f"{PREFIX}1",
                )
                hops = verify_hops(hop_summary, hop_zones)
                results["hops"] = {"summary": hop_summary, "check": hops}
                log(f"hop check: {hops}")
                if not hops.get("ok"):
                    results["ok"] = False
                    break
            # Let the zone drop clients before the next point.
            time.sleep(8)
            results.setdefault("after_disconnect", {})[str(n)] = sample_point(
                zone.pid, world.pid, login.pid, 8
            )
        else:
            results["ok"] = True

        zone_log = harness.OUT / "logs" / f"headless-{ZONE}.log"
        if zone_log.exists():
            text = zone_log.read_text(encoding="utf-8", errors="replace")
            results["zone_enter_lines"] = [
                line for line in text.splitlines() if "Hcxq" in line
            ][-20:]
    except Exception as exc:
        results["ok"] = False
        results["error"] = str(exc)
        log(f"FAILED: {exc}")
    finally:
        for proc in reversed(procs):
            try:
                proc.stop()
            except Exception:
                pass

    out = harness.OUT / ("headless-smoke.json" if smoke else "headless-load.json")
    out.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    log(f"wrote {out}")
    return 0 if results.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main())
