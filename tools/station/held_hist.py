"""Read-only: how long late packets were held, measured from when the station first heard each one."""
import collections, sqlite3, time
GAP = 120.0
db = sqlite3.connect("file:/var/lib/openhop_repeater/repeater.db?mode=ro", uri=True, timeout=3)
db.execute("PRAGMA query_only=ON")
held = []
for ph, kind in db.execute("SELECT packet_hash,MIN(type) FROM packets WHERE rssi<0 AND packet_hash IS NOT NULL AND route IN (0,1) "
                           "GROUP BY packet_hash HAVING MAX(timestamp)-MIN(timestamp)>? AND MIN(type)!=4", (GAP,)).fetchall():
    stamps = [r[0] for r in db.execute("SELECT timestamp FROM packets WHERE packet_hash=? AND rssi<0 ORDER BY id", (ph,))]
    starts = [stamps[0]] + [b for a, b in zip(stamps, stamps[1:]) if b - a > GAP]
    for k in range(1, len(starts)):
        held.append(((starts[k] - starts[0]) / 60, (starts[k] - starts[k - 1]) / 60, kind, k))
first = sorted(h[0] for h in held if h[3] == 1)
print(f"late re-appearances (non-advert): {len(held)}; first re-appearance of each packet: {len(first)}")
print("minutes after first heard, 20-minute bins (first re-appearance only):")
bins = collections.Counter(min(int(m // 20), 30) for m in first)
for b in range(31):
    label = f"{b * 20:>4}-{b * 20 + 20:<4}" if b < 30 else " 600+    "
    print(f"   {label} {bins.get(b, 0):>3} {'#' * bins.get(b, 0)}")
print("closest to the 279.6-minute mark:")
print("   last ten below 290 min:", [round(m, 1) for m in first if m < 290][-10:])
print("   first ten above 270 min:", [round(m, 1) for m in first if m > 270][:10])
print("   between 280 and 600 min:", sum(1 for m in first if 280 < m <= 600), "| over 600 min:", sum(1 for m in first if m > 600))
under = [m for m in first if m <= 280]
print(f"   up to 280 min: {len(under)}; quarter points {under[len(under)//4]:.0f}, {under[len(under)//2]:.0f}, {under[3*len(under)//4]:.0f} min")
