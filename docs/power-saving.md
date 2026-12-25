# Power saving

How this repeater is set up to use less power, as last read from the board on 2026-12-24 at 14:44 CST. Its radio
settings and transmit power were not lowered for this.

| Part | Setting | Set by | Effect |
|---|---|---|---|
| Processor | `powersaving on` (stock: `off`) | Command, saved on the board | [Sleeps whenever nothing is waiting to be sent](#processor-sleep) |
| GPS | `gps period 1d`, `gps firstfix 15m` | [Patch 0006](firmware-patch.md#7-gps-sleep), and commands saved on the board | [The receiver sleeps, and wakes once a day for a fix](#gps) |
| Low battery | Off below 3.20 V, starts at 3.30 V | Patches 0001 and 0003 | [Protects the battery, doesn't stretch it](#low-battery-shutoff) |
| Voltage regulator, spare radio | DC/DC mode, spare radio asleep | Stock firmware | [Always on, nothing to set](#built-into-stock) |

## Turn it on, check it, undo it

```sh
tools/rak.py snapshot                 # save the current settings first
tools/rak.py cli powersaving on       # works at once, no restart
tools/rak.py cli powersaving          # "on"
tools/rak.py cli gps period 1d        # time between searches. Turns the GPS on and starts a search
tools/rak.py cli gps firstfix 15m     # longest first search after a start
tools/rak.py cli gps diag             # asleep:2 means the receiver is asleep
tools/rak.py cli powersaving off      # undo
tools/rak.py cli gps period 0         # undo: the receiver stays on, as in stock
```

`firmware/build.sh` doesn't set any of these. A new board, or one whose settings were erased, needs the commands.

## Processor sleep

**Source:** stock MeshCore code by [oltaco](https://github.com/oltaco)
([#1562](https://github.com/meshcore-dev/MeshCore/pull/1562)). No patch here changes it.

At the end of each pass of the main loop, the processor sleeps until the next interrupt if the send queue is empty.
A received packet, USB data or the clock tick wakes it. A packet waiting to be repeated keeps it awake until it's sent.

| Still running | Why |
|---|---|
| LoRa receiver and its amplifier | The radio listens all the time, so packets aren't missed while the processor sleeps |
| 1 W transmissions | Same power, same number of repeats |
| [Watchdog](firmware-patch.md#3-watchdog) | Patch 0002 keeps it counting during sleep. Tested: a board frozen while asleep restarted |
| Low-battery check | The clock tick wakes the processor often enough to read the voltage every 30 seconds |

**It doesn't slow the repeater down.** The clock tick wakes the processor 1,024 times a second, so a packet waits
about 2 ms longer at most, against the 0.3 seconds it spends on the air. [The test](#processor-sleep-on-and-off)
found no difference.

## GPS

**Problem:** the RAK12500's receiver draws about 40 mA whenever it's on
([data sheet](https://content.u-blox.com/sites/default/files/ZOE-M8_DataSheet_UBX-16008094.pdf), not measured here),
and stock firmware never turns it off. It shares a power rail with the 5 V supply of the 1 W amplifier, which the
firmware [keeps on](https://github.com/meshcore-dev/MeshCore/blob/repeater-v1.19.0/variants/rak3401/RAK3401Board.cpp)
while the repeater runs. Between fixes, stock only stops asking the receiver for data.

**Fix:** [patch 0006](firmware-patch.md#7-gps-sleep) tells the receiver to sleep, at 20 µA by the data sheet, and
wakes it for each search.

| When | What the receiver does |
|---|---|
| After a start | Searches until its first fix, for at most `gps firstfix` (15 minutes here, 1 hour if never set). Without a fix it sleeps and tries again an hour later |
| At a fix | The clock is set and the receiver sleeps |
| Every `gps period` (1 day here) | Wakes, searches for at most 5 minutes, sleeps |
| `gps off` | Sleeps until `gps on` |
| `gps period 0` | Stays on, as in stock |

**Limits:**

- **Weak signals.** A receiver that slept has to find its satellites again, which takes signals ten times stronger
  than following them (-157 against -167 dBm in the data sheet). Indoors, [half the searches found no fix](#gps-sleep).
  Give the GPS antenna a clear view of the sky.
- **A failed search isn't repeated** until the next period, a day later here. The clock runs on between fixes.
- **An active GPS antenna keeps its power** while the receiver sleeps. The
  [module](https://docs.rakwireless.com/product-categories/wisblock/rak12500/datasheet/) can't switch it off.
- **The period hardly matters for power now.** One search a day costs under 0.2 mA on average even if every one
  fails. [How the clock is set](firmware-patch.md#5-gps-clock).

## Low-battery shutoff

This doesn't lower the normal drain. It switches the board off before a low battery can freeze it, and costs about the
last 6% of each charge. On USB power it does nothing.
[How it works](firmware-patch.md#2-shutoff-while-running), [changing the limits](batteries.md#changing-the-limits).

## Built into stock

- The chip's DC/DC converter is on, which wastes less than its default linear regulator
  ([fschrempf](https://github.com/fschrempf), [#1201](https://github.com/meshcore-dev/MeshCore/pull/1201)).
- If the core module has its own LoRa radio, it's put to sleep at startup, since the RAK13302 does the work
  ([agessaman](https://github.com/agessaman), [#3613](https://github.com/meshcore-dev/MeshCore/pull/3613)).

## What it saves

**Not measured on this board.** It can't read its own current, and it has been on USB power since these were set.

| Part | Expected saving | From |
|---|---|---|
| GPS asleep | About 40 mA | Data sheet: 40 mA while following GPS and GLONASS satellites at 3 V, 20 µA asleep |
| Processor sleep | 1 to 2 mA | oltaco measured other nRF52 repeaters going [from 6-7 mA to 5 mA](https://github.com/meshcore-dev/MeshCore/pull/1562) when idle |

Transmitting is the other large drain: this board transmits about 3% of the time, and at the
[1.5 A a transmission can take](batteries.md) that averages up to 45 mA. A busy mesh drains the battery whatever
these settings say.

To measure it, put a meter in the battery lead with USB unplugged. Compare `gps period 0` with the receiver asleep,
and `powersaving` on with off, for an hour each at a similar time of day.

## What was tested

### Processor sleep, 30 hours

Turned on at 09:05 CST on 2026-12-22, read again 30 hours later:

| Check | Result |
|---|---|
| Restarts | None. 38.5 hours of uptime, counting from before the change |
| Traffic | 37,822 packets received, 9,966 sent |
| Failed receptions | 8% of attempts, against 15% in the 8 hours before. Traffic differs by time of day, so this only shows it got no worse |
| Clock | Within a second of the Mac |
| Other settings | The ones compared match the snapshot taken before |
| GPS fixes | About 38 of 54 searches found no fix, against none of the 15 before. [Reception, not power saving](#the-missed-gps-fixes) |
| Running on battery | Untested |

### Processor sleep, on and off

On 2026-12-24 the setting was switched every 10 minutes (off, on, on, off) and the board's own counters compared:

| | Off | On |
|---|---|---|
| Packets received per minute | 26.3 | 33.5 |
| Failed receptions | 5.7% (7.9% and 3.6% in the two blocks) | 7.4% (7.3% and 7.4%) |
| Packets sent, as a share of received | 19.8% | 21.3% |
| Time spent transmitting | 2.8% | 3.8% |
| Packets waiting at each reading | 1 at most | 1 at most |

The two "off" blocks differ from each other more than "on" differs from "off", so 40 minutes show no effect of the
setting. A small one would need days of switching to see.

### The missed GPS fixes

The misses of 2026-12-22 and 23 were most likely poor reception where the board sat:

- With power saving on, 33 of 33 searches found a fix between 20:20 on 2026-12-23 and 12:27 the next day, each
  within 6 seconds, the last one with 14 satellites.
- An hour later, indoors next to the Mac, the receiver stayed on for 9 minutes and had a fix 37% of the time, from 3
  to 5 satellites at signal levels of 17 to 30 dB-Hz. Good reception is 40 and up.
- The receiver is a separate chip. The processor only asks it for data once a second, and its sleep delays that by
  2 ms at most.

Where the board stood during the misses wasn't recorded, so this isn't proven.

### GPS sleep

On the board on 2026-12-24, indoors next to the Mac, with the poor reception described above:

| Check | Result |
|---|---|
| Going to sleep | 9 of 9 times the receiver stopped answering within 10 seconds of the command. A test build also showed its serial output stop |
| Waking | 7 of 7 at the first try, in 0.7 seconds on a test build |
| Fix after waking | 5 of 10 searches, in 23 to 85 seconds. The others found none in 3 to 5 minutes |
| 26 minutes asleep | Still asleep at both 10-minute checks |
| What the receiver remembers | The time and the satellite positions, read from its own output right after a wake |
| Clock | Set at each scheduled fix, within a second of the Mac |
| First search limit | `gps firstfix 1m` ended a search that had no fix. The receiver slept and searched again after the period |
| `gps off`, `gps on` | Slept, woke |
| Restart while asleep | The receiver was found at startup and went back to sleep |
| Start under open sky | First fix 60 seconds after the start. Clock set, receiver asleep at the first try |
| Start at the desk | No fix in 9 minutes. A fix about 30 seconds after the board was carried outside |
| Repeating | Went on through all of it. No watchdog restart, `airtime_errs` 0 |
| A day asleep and the daily search, the hourly retry after a start without a fix, the current saved, running on battery | Untested |

`firmware/tests/run.sh` covers the rest with simulated replies: a lost wake byte, a receiver that ignores the command
or wakes by itself, and the timing of the daily and hourly searches.

## Left alone

These would also lower the drain, but each costs coverage or repeats:

- `set tx`: 22, the full 1 W.
- `set radio.rxgain`: on. The receiver draws slightly more and hears weaker packets.
- `set dutycycle`: 50%, far above the 3% used, so it doesn't limit anything.
- Adverts: local every 4 hours, flood every 24 hours.
