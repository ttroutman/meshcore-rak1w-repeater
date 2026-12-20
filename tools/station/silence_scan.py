"""Read-only: silences of the user's two repeaters as heard by G3-Rover, and what each sent right afterwards."""
import collections, datetime, sqlite3
db = sqlite3.connect("file:/var/lib/openhop_repeater/repeater.db?mode=ro", uri=True, timeout=5)
db.execute("PRAGMA query_only=ON")
def ts(t): return datetime.datetime.fromtimestamp(t).strftime("%m-%d %H:%M:%S")
t_min, t_max = db.execute("SELECT MIN(timestamp), MAX(timestamp) FROM packets").fetchone()
print("archive", ts(t_min), "to", ts(t_max), "(station local time)")
sample = db.execute("SELECT upstream_hash, COUNT(*) FROM packets WHERE rssi > -50 AND rssi < 0 AND upstream_hash IS NOT NULL GROUP BY upstream_hash ORDER BY 2 DESC LIMIT 8").fetchall()
print("strongest-signal last relays (hash, rows):", sample)
all_t = [r[0] for r in db.execute("SELECT timestamp FROM packets WHERE rssi < 0 ORDER BY timestamp")]
import bisect
def heard_between(a, b): return bisect.bisect_left(all_t, b) - bisect.bisect_right(all_t, a)
first_seen = {}
for ph, t in db.execute("SELECT packet_hash, MIN(timestamp) FROM packets WHERE packet_hash IS NOT NULL GROUP BY packet_hash"):
    first_seen[ph] = t
for label, prefix, floor in (("RAK (a57e)", "a5", -55), ("ESP32 (0df4)", "0d", -45)):
    rows = db.execute("SELECT timestamp, packet_hash, rssi, type FROM packets WHERE lower(upstream_hash) LIKE ? AND rssi > ? AND rssi < 0 ORDER BY timestamp", (prefix + "%", floor)).fetchall()
    if not rows:
        print(label, "no rows"); continue
    gaps = sorted(b[0] - a[0] for a, b in zip(rows, rows[1:]))
    q = lambda p: gaps[int(p * (len(gaps) - 1))]
    print(f"\n{label}: {len(rows)} transmissions heard, {ts(rows[0][0])} to {ts(rows[-1][0])}; gap between them: median {q(.5):.0f} s, 99% under {q(.99):.0f} s, 99.9% under {q(.999):.0f} s")
    hist = collections.Counter()
    for g in gaps:
        m = g / 60
        hist["10-15" if 10 <= m < 15 else "15-30" if 15 <= m < 30 else "30-75" if 30 <= m < 75 else "75+" if m >= 75 else "5-10" if m >= 5 else "<5"] += 1
    print("   gaps by length (min):", {k: hist.get(k, 0) for k in ("5-10", "10-15", "15-30", "30-75", "75+")})
    shown = 0
    for a, b in zip(rows, rows[1:]):
        gap = b[0] - a[0]
        if gap < 600: continue
        others = heard_between(a[0], b[0])
        after = [r for r in rows if b[0] <= r[0] < b[0] + 60]
        ages = sorted((r[0] - first_seen.get(r[1], r[0])) / 60 for r in after)
        stale = sum(1 for x in ages if x > 2)
        if shown < 40:
            print(f"   silent {gap/60:6.1f} min from {ts(a[0])}; station heard {others:5d} other packets meanwhile; in the next 60 s it sent {len(after):3d}, of which {stale:3d} were over 2 min old (oldest {ages[-1] if ages else 0:.1f} min)")
            shown += 1
