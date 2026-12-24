#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["pyserial>=3.5"]
# ///
"""Serial helper for the RAK3401 1W MeshCore repeater.

    tools/rak.py ports                 list USB serial devices by name
    tools/rak.py cli <command...>      send one CLI command, print the reply
    tools/rak.py snapshot              save all settings (+ private key) to backups/
    tools/rak.py diagnose              read-only health check, diffed against a baseline backup
    tools/rak.py clock-set             set the repeater clock from this Mac (only moves forward)
    tools/rak.py monitor               log serial output to logs/ with host timestamps
    tools/rak.py watch                 poll read-only stats every minute, log to logs/, flag held packets
    tools/rak.py watch --gps           also log GPS syncs and compare the RTC with this Mac

Nothing here reboots the board or makes it transmit, except commands you pass
to `cli` yourself (reboot, advert, ...). The board sends a 1 W advert on every
boot: have the antenna attached before anything that reboots it.
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import re
import sys
import time
from pathlib import Path

import serial
from serial.tools import list_ports

ROOT = Path(__file__).resolve().parent.parent
BACKUPS = ROOT / "backups"
LOGS = ROOT / "logs"
BAUD = 115200
USB_NAME = "RAK3401"  # the board reports itself as "WisCore RAK3401 Board"
DEFAULT_CLOCK_EPOCH = 1715770351  # firmware's cold-boot clock: 15 May 2024 10:52 UTC
DEFAULT_PASSWORD_HINT = "password"  # stock ADMIN_PASSWORD; the CLI cannot read the current one

# Order matches the original 2026-11-27 backup so files diff cleanly.
SNAPSHOT_CMDS = [
    "ver", "board", "get bootloader.ver", "get role", "get name", "get public.key",
    "get prv.key", "get radio", "get tx", "get lat", "get lon", "get owner.info",
    "get repeat", "get dutycycle", "get af", "get txdelay", "get direct.txdelay",
    "get rxdelay", "get flood.max", "get flood.max.advert", "get flood.max.unscoped",
    "get advert.interval", "get flood.advert.interval", "get int.thresh", "get cad",
    "get agc.reset.interval", "get multi.acks", "get allow.read.only",
    "get path.hash.mode", "get loop.detect", "get radio.rxgain", "get guest.password",
    "powersaving", "gps", "gps advert", "sensor list", "region", "get acl",
]
# Settings whose change after a power loss would explain "admin stopped working".
CRITICAL = ["get public.key", "get radio", "get acl", "get name", "get repeat", "region"]
# Expected to differ between runs; not reported as drift.
VOLATILE = {"gps", "sensor list"}
# Error flags in `stats-core` (ERR_EVENT_* in MeshCore's src/Dispatcher.h).
ERROR_FLAGS = {
    1: ("BAD", "ran out of packet memory"),
    2: ("INFO", "the channel looked busy for over 4 s, so it transmitted anyway (fine while packets keep arriving)"),
    4: ("BAD", "the radio was out of receive mode for over 8 s"),
    256: ("WARN", "an admin command arrived garbled"),
    4096: ("INFO", "the radio gave an impossible airtime estimate and the firmware replaced it "
                   "(`stats-radio` counts them as airtime_errs)"),
    8192: ("WARN", "a received packet was scheduled to be repeated more than 60 s later, and was sent at 60 s instead"),
}


def usb_ports() -> list:
    return sorted((p for p in list_ports.comports() if "usbmodem" in p.device), key=lambda p: p.device)


def describe(ports: list) -> str:
    return "\n".join(f"  {p.device}  {p.product or '(no name)'}" for p in ports) or "  none"


def find_port(explicit: str | None) -> str:
    """The attached RAK3401. Never guesses: other devices also show up as usbmodem ports."""
    if explicit:
        return explicit
    ports = usb_ports()
    boards = [p for p in ports if USB_NAME in (p.product or "")]
    if len(boards) == 1:
        return boards[0].device
    if boards:
        sys.exit(f"More than one {USB_NAME} attached, choose one with --port:\n{describe(boards)}")
    sys.exit(
        f"No {USB_NAME} found on USB.\n"
        "  1. Unplug the battery from the base board (a discharged battery blocks USB).\n"
        "  2. Use a known data-capable USB cable, directly into the Mac.\n"
        "  3. Re-run:  tools/rak.py ports\n"
        f"USB serial devices attached now:\n{describe(ports)}"
    )


class Repeater:
    def __init__(self, port: str):
        self.ser = serial.Serial(port, BAUD, timeout=0.1)
        time.sleep(0.3)
        self.ser.write(b"\r")          # terminate any half-typed line
        self._drain(0.5)

    def close(self) -> None:
        self.ser.close()

    def _drain(self, quiet: float, limit: float = 4.0) -> str:
        """Read until the line has been quiet for `quiet` seconds (or `limit` elapsed)."""
        buf = b""
        start = last = time.monotonic()
        while True:
            chunk = self.ser.read(256)
            now = time.monotonic()
            if chunk:
                buf += chunk
                last = now
            elif now - last >= quiet or now - start >= limit:
                return buf.decode("utf-8", "replace")

    def cmd(self, command: str, quiet: float = 0.5) -> list[str]:
        """Send a command; return reply lines with the echo and '-> ' prefix removed."""
        self.ser.reset_input_buffer()
        self.ser.write(command.encode() + b"\r")
        try:
            raw = self._drain(quiet)
        except serial.SerialException:
            if command in ("reboot", "clkreboot"):
                return ["(rebooting - port dropped, back in ~10 s)"]
            raise
        lines = [ln.rstrip() for ln in raw.replace("\r", "\n").split("\n")]
        out, seen_echo = [], False
        for ln in lines:
            s = ln.strip()
            if not s:
                continue
            if not seen_echo and s == command:
                seen_echo = True
                continue
            if s.startswith("-> "):
                s = s[3:]
            if s == ">":
                s = ""
            elif s.startswith("> "):
                s = s[2:]
            out.append(s)
        return out


def parse_backup(path: Path) -> dict[str, list[str]]:
    """Backup format: unindented command line, then 4-space-indented reply lines."""
    data: dict[str, list[str]] = {}
    current = None
    for ln in path.read_text().splitlines():
        if not ln.strip() or ln.startswith("#"):
            continue
        if ln.startswith("    "):
            if current is not None:
                data[current].append(ln.strip())
        else:
            current = ln.strip()
            data[current] = []
    return data


def baseline_backup() -> Path | None:
    files = sorted(BACKUPS.glob("meshcore-rak1w-backup-*.txt"))
    return files[0] if files else None  # oldest = the known-good baseline


def take_snapshot(rep: Repeater) -> dict[str, list[str]]:
    return {c: rep.cmd(c) for c in SNAPSHOT_CMDS}


def write_snapshot(snap: dict[str, list[str]], path: Path) -> None:
    now = dt.datetime.now(dt.timezone.utc)
    lines = [
        f"# MeshCore repeater backup (RAK3401 1W) taken {now:%Y-%m-%d %H:%M:%S} UTC",
        "# CONTAINS THE NODE PRIVATE KEY - keep this file private.",
        "# Restore identity with:  set prv.key <value>   then reboot",
        "",
    ]
    for c, reply in snap.items():
        lines.append(c)
        lines += [f"    {r}" for r in (reply or [""])]
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write("\n".join(lines) + "\n")


def parse_clock(reply: list[str]) -> dt.datetime | None:
    m = re.search(r"(\d+):(\d+) - (\d+)/(\d+)/(\d+) UTC", " ".join(reply))
    if not m:
        return None
    hh, mm, d, mo, y = map(int, m.groups())
    return dt.datetime(y, mo, d, hh, mm, tzinfo=dt.timezone.utc)


def cmd_ports(args) -> None:
    print(describe(usb_ports()))


def cmd_cli(args) -> None:
    rep = Repeater(find_port(args.port))
    try:
        print("\n".join(rep.cmd(" ".join(args.command), quiet=args.wait)))
    finally:
        rep.close()


def cmd_snapshot(args) -> None:
    rep = Repeater(find_port(args.port))
    try:
        snap = take_snapshot(rep)
    finally:
        rep.close()
    BACKUPS.mkdir(mode=0o700, exist_ok=True)
    stamp = dt.datetime.now().strftime("%Y-%m-%d-%H%M")
    path = BACKUPS / f"meshcore-rak1w-backup-{stamp}.txt"
    write_snapshot(snap, path)
    print(f"wrote {path} (mode 600, contains private key)")


def cmd_diagnose(args) -> None:
    base_path = Path(args.baseline) if args.baseline else baseline_backup()
    baseline = parse_backup(base_path) if base_path and base_path.exists() else {}
    rep = Repeater(find_port(args.port))
    try:
        snap = take_snapshot(rep)
        clock = rep.cmd("clock")
        bootreason = rep.cmd("get pwrmgt.bootreason")
        pwrmgt = rep.cmd("get pwrmgt.support")
        core = rep.cmd("stats-core")
        radio = rep.cmd("stats-radio")
        packets = rep.cmd("stats-packets")
        neighbors = rep.cmd("neighbors", quiet=0.8)
    finally:
        rep.close()

    findings: list[tuple[str, str]] = []   # (severity, text)

    def js(reply):
        try:
            return json.loads(" ".join(reply))
        except ValueError:
            return {}

    print(f"baseline : {base_path or 'NONE FOUND'}")
    print(f"firmware : {' '.join(snap['ver'])}   bootloader {' '.join(snap['get bootloader.ver'])}")
    print(f"name     : {' '.join(snap['get name'])}")
    print(f"pub key  : {' '.join(snap['get public.key'])}")
    print(f"radio    : {' '.join(snap['get radio'])}  tx {' '.join(snap['get tx'])}")
    print(f"clock    : {' '.join(clock)}")
    print(f"boot     : {' '.join(bootreason)}   pwrmgt: {' '.join(pwrmgt)}")
    print(f"core     : {' '.join(core)}")
    print(f"radio st : {' '.join(radio)}")
    print(f"packets  : {' '.join(packets)}")
    print("acl      :")
    for ln in snap["get acl"]:
        print(f"    {ln}")
    print(f"neighbors: {len([n for n in neighbors if n and not n.startswith('-none')])} line(s)")
    for ln in neighbors:
        print(f"    {ln}")
    print()

    # 1. clock
    now = dt.datetime.now(dt.timezone.utc)
    dev = parse_clock(clock)
    if dev is None:
        findings.append(("WARN", f"could not parse clock reply: {clock}"))
    else:
        skew = (dev - now).total_seconds()
        if dev.year <= 2024:
            findings.append(("BAD", f"clock is at the cold-boot default ({dev:%Y-%m-%d %H:%M} UTC, "
                             f"{abs(skew)/86400:.0f} days behind). Adverts carry this stale timestamp, so "
                             "companions that already know the node drop them as replays. "
                             "Fix now with:  tools/rak.py clock-set"))
        elif abs(skew) > 600:
            findings.append(("WARN", f"clock is off by {skew/60:+.0f} min"))
        else:
            findings.append(("OK", f"clock within {abs(skew):.0f} s of this Mac"))

    # 2. drift vs baseline
    if not baseline:
        findings.append(("WARN", "no baseline backup to compare against"))
    else:
        for c in SNAPSHOT_CMDS:
            if c in VOLATILE or c not in baseline or c == "get prv.key":
                continue
            old, new = baseline[c], snap[c]
            if c == "get acl":
                old, new = sorted(old), sorted(new)
            if [x for x in old if x] != [x for x in new if x]:
                sev = "BAD" if c in CRITICAL else "INFO"
                findings.append((sev, f"`{c}` changed: {' | '.join(old) or '(empty)'}  ->  {' | '.join(new) or '(empty)'}"))
        if baseline.get("get public.key") != snap["get public.key"]:
            findings.append(("BAD", "IDENTITY CHANGED: the node generated a new keypair (identity file lost). "
                             "Phones still hold the old key, so logins go unanswered. Restore with "
                             "`set prv.key <value from baseline>` then reboot."))
        elif baseline.get("get prv.key") and baseline["get prv.key"] != snap["get prv.key"]:
            findings.append(("BAD", "private key differs from baseline although public key matches (unexpected)"))
        else:
            findings.append(("OK", "identity (public + private key) matches baseline"))
        admins = [ln for ln in snap["get acl"] if re.match(r"^[0-9A-F]{2} [0-9A-F]{64}$", ln)]
        if not admins:
            findings.append(("BAD", "ACL is empty: saved admins were lost. A blank-password login now gets guest access "
                             "at most. Log in once with the admin password and your key is saved again. If the other "
                             f"settings were lost too, the password is back to the stock '{DEFAULT_PASSWORD_HINT}'."))

    # 3. radio / power
    core_j, pk_j = js(core), js(packets)
    for bit in (1 << n for n in range(16)):
        if core_j.get("errors", 0) & bit:
            sev, text = ERROR_FLAGS.get(bit, ("BAD", "not known to this tool"))
            findings.append((sev, f"error flag {bit}: {text}"))
    mv = core_j.get("battery_mv")
    if mv is not None:
        sev = "BAD" if mv < 3400 else "WARN" if mv < 3600 else "OK"
        findings.append((sev, f"battery reads {mv} mV" + (" (USB-only with no battery reads low/garbage)" if mv < 3000 else "")))
    up = core_j.get("uptime_secs", 0)
    if pk_j and up > 600 and pk_j.get("recv", 0) == 0:
        findings.append(("BAD", f"0 packets received in {up} s of uptime: radio is deaf "
                         "(wrong frequency, antenna, FEM/5 V boost, or GPS in wrong slot)"))
    if "unsupported" in " ".join(pwrmgt):
        findings.append(("INFO", "firmware built without NRF52_POWER_MANAGEMENT: no low-battery shutdown or "
                         "boot-voltage lockout, so a draining battery ends in brown-out resets"))

    order = {"BAD": 0, "WARN": 1, "INFO": 2, "OK": 3}
    for sev, text in sorted(findings, key=lambda f: order[f[0]]):
        print(f"[{sev:4}] {text}")

    if args.save:
        LOGS.mkdir(exist_ok=True)
        out = LOGS / f"diagnose-{dt.datetime.now():%Y-%m-%d-%H%M%S}.json"
        safe = {k: v for k, v in snap.items() if k != "get prv.key"}
        out.write_text(json.dumps({
            "taken_utc": now.isoformat(), "snapshot": safe, "clock": clock, "bootreason": bootreason,
            "pwrmgt": pwrmgt, "core": core, "radio": radio, "packets": packets,
            "neighbors": neighbors, "findings": findings}, indent=2))
        print(f"\nsaved {out} (no private key)")


def cmd_clock_set(args) -> None:
    rep = Repeater(find_port(args.port))
    try:
        print("before:", " ".join(rep.cmd("clock")))
        print(" ".join(rep.cmd(f"time {int(time.time())}")))
        print("after: ", " ".join(rep.cmd("clock")))
    finally:
        rep.close()


def cmd_monitor(args) -> None:
    LOGS.mkdir(exist_ok=True)
    out = LOGS / f"serial-{dt.datetime.now():%Y-%m-%d-%H%M%S}.log"
    ser = serial.Serial(find_port(args.port), BAUD, timeout=0.5)
    print(f"logging to {out} - Ctrl-C to stop")
    buf = b""
    with out.open("a") as f:
        try:
            while True:
                buf += ser.read(256)
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    text = f"{dt.datetime.now():%H:%M:%S} {line.decode('utf-8', 'replace').rstrip()}"
                    print(text)
                    f.write(text + "\n")
                    f.flush()
        except KeyboardInterrupt:
            pass
        finally:
            ser.close()


def read_gps_clock(rep: Repeater) -> dict[str, int]:
    """Read patch 0005 counters without requesting coordinates or triggering an acquisition."""
    before = int(time.time())
    reply = " ".join(rep.cmd("gps diag"))
    fields = {k: int(v) for k, v in re.findall(r"(\w+):(\d+)", reply)}
    if not {"pvt", "sync", "utc", "rtc"}.issubset(fields):
        return {}
    fields["skew_secs"] = fields["rtc"] - before
    return fields


def cmd_watch(args) -> None:
    """Poll read-only stats until stopped; log one JSON line per poll and flag signs of a held packet."""
    try:
        watch_stats(args)
    except KeyboardInterrupt:
        print()


def watch_stats(args) -> None:
    LOGS.mkdir(exist_ok=True)
    out = LOGS / f"watch-{dt.datetime.now():%Y-%m-%d-%H%M%S}.jsonl"
    print(f"logging to {out}, every {args.every:.0f} s - Ctrl-C to stop", flush=True)
    prev: dict = {}
    queued_since = None   # host time the outbound queue was first seen non-empty
    while True:
        now = dt.datetime.now().astimezone()
        rec: dict = {"t": now.isoformat(timespec="seconds")}
        alerts: list[str] = []
        try:
            rep = Repeater(find_port(args.port))
            try:
                for key, command in (("core", "stats-core"), ("radio", "stats-radio"), ("packets", "stats-packets")):
                    reply = rep.cmd(command)
                    try:
                        rec[key] = json.loads(reply[0])
                    except (IndexError, ValueError):
                        rec[key] = {"raw": reply}
                if args.gps:
                    rec["gps"] = read_gps_clock(rep)
            finally:
                rep.close()
        except (SystemExit, serial.SerialException, OSError) as e:
            rec["error"] = str(e).splitlines()[0]
        core, radio = rec.get("core", {}), rec.get("radio", {})
        if "uptime_secs" in core:
            if prev.get("uptime_secs") is not None and core["uptime_secs"] < prev["uptime_secs"]:
                alerts.append(f"RESTARTED (uptime {prev['uptime_secs']} -> {core['uptime_secs']} s): counters start from 0")
            errs = core.get("errors", 0)
            for flag, text in ((4096, "flag 4096: a bad airtime estimate was replaced"),
                               (8192, "flag 8192: a packet was scheduled over 60 s ahead and sent at 60 s")):
                if errs & flag and not prev.get("errors", 0) & flag:
                    alerts.append(text)
            q = core.get("queue_len", 0)
            if q:
                queued_since = queued_since or now
                waited = (now - queued_since).total_seconds()
                if waited >= args.held:
                    alerts.append(f"outbound queue not empty for {waited / 60:.1f} min (queue_len {q}): a packet may be held")
            else:
                queued_since = None
            prev.update(uptime_secs=core["uptime_secs"], errors=errs)
        a = radio.get("airtime_errs")
        if a is not None:
            if a > prev.get("airtime_errs", 0):
                alerts.append(f"airtime_errs rose to {a}")
            prev["airtime_errs"] = a
        if "error" in rec and not prev.get("offline"):
            alerts.append(f"board not reachable: {rec['error']}")
        prev["offline"] = "error" in rec
        gps = rec.get("gps", {})
        if gps and abs(gps["skew_secs"]) > 5:
            alerts.append(f"RTC differs from this Mac by {gps['skew_secs']:+d} s")
        elif args.gps and not gps and not prev["offline"]:
            alerts.append("GPS clock counters unavailable (requires RAK12500 and patch 0005)")
        rec["alerts"] = alerts
        with out.open("a") as f:
            f.write(json.dumps(rec) + "\n")
        line = (f"{now:%H:%M:%S} up {core.get('uptime_secs', '?')} s  errors {core.get('errors', '?')}  "
                f"queue {core.get('queue_len', '?')}  airtime_errs {radio.get('airtime_errs', '?')}  "
                f"batt {core.get('battery_mv', '?')} mV")
        if gps:
            line += (f"  GPS reports {gps['pvt']}  syncs {gps['sync']}  "
                     f"last fix {gps['utc']}  RTC skew {gps['skew_secs']:+d} s")
        print(line + "".join(f"\n  ALERT {x}" for x in alerts), flush=True)
        time.sleep(args.every)


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", help="serial port (default: the attached RAK3401)")
    sub = p.add_subparsers(dest="sub", required=True)
    sub.add_parser("ports").set_defaults(fn=cmd_ports)
    c = sub.add_parser("cli")
    c.add_argument("command", nargs="+")
    c.add_argument("--wait", type=float, default=0.5, help="quiet time that ends a reply (s)")
    c.set_defaults(fn=cmd_cli)
    sub.add_parser("snapshot").set_defaults(fn=cmd_snapshot)
    d = sub.add_parser("diagnose")
    d.add_argument("--baseline", help="backup file to diff against (default: oldest in backups/)")
    d.add_argument("--no-save", dest="save", action="store_false", help="do not write logs/diagnose-*.json")
    d.set_defaults(fn=cmd_diagnose)
    sub.add_parser("clock-set").set_defaults(fn=cmd_clock_set)
    sub.add_parser("monitor").set_defaults(fn=cmd_monitor)
    w = sub.add_parser("watch")
    w.add_argument("--gps", action="store_true", help="log GPS syncs and RTC skew in seconds (patch 0005)")
    w.add_argument("--every", type=float, default=60, help="seconds between polls")
    w.add_argument("--held", type=float, default=120, help="alert when the outbound queue stays non-empty this long (s)")
    w.set_defaults(fn=cmd_watch)
    args = p.parse_args()
    args.fn(args)


if __name__ == "__main__":
    main()
