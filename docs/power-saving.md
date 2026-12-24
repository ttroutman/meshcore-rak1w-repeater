# Power saving

How this repeater is set up to use less power, as last read from the board on 2026-12-23 at 15:22 CST. Its radio
settings and transmit power were not lowered for this.

| Part | Setting | Set by | Effect |
|---|---|---|---|
| Processor | `powersaving on` (stock: `off`) | Command, saved on the board | [Sleeps whenever nothing is waiting to be sent](#processor-sleep) |
| GPS | `gps period 30m` | Command, saved on the board | [Asks for a fix every 30 minutes. Doesn't switch the receiver off](#gps) |
| Low battery | Off below 3.20 V, starts at 3.30 V | Patches 0001 and 0003 | [Protects the battery, doesn't stretch it](#low-battery-shutoff) |
| Voltage regulator, spare radio | DC/DC mode, spare radio asleep | Stock firmware | [Always on, nothing to set](#built-into-stock) |

## Turn it on, check it, undo it

```sh
tools/rak.py snapshot                 # save the current settings first
tools/rak.py cli powersaving on       # works at once, no restart
tools/rak.py cli powersaving          # "on"
tools/rak.py cli gps period 30m       # time between fixes
tools/rak.py cli powersaving off      # undo
```

`firmware/build.sh` doesn't turn power saving on. A new board, or one whose settings were erased, needs the command.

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

## GPS

The GPS shares a power rail with the 5 V supply of the 1 W amplifier, so the firmware
[never switches that rail off](https://github.com/meshcore-dev/MeshCore/blob/repeater-v1.19.0/variants/rak3401/RAK3401Board.cpp)
while the repeater runs. Between fixes it stops asking the receiver for data, but the receiver keeps its power.
A longer `gps period`, or `gps off`, therefore saves very little on this board. To save the receiver's power, unplug
the module. The clock then has to be set by hand after every power loss.

A search ends at the first good fix, or after five minutes. The first search after a start has no time limit.
[How the clock is set](firmware-patch.md#5-gps-clock).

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

**Not measured on this board.** It has been on USB power since the setting was turned on, so its battery voltage says
nothing about the drain.

oltaco measured other nRF52 repeaters going
[from 6-7 mA to 5 mA](https://github.com/meshcore-dev/MeshCore/pull/1562) when idle. Expect a similar 1 to 2 mA here,
where transmitting matters far more: this board transmits 3% of the time, and at the
[1.5 A a transmission can take](batteries.md) that averages up to 45 mA. A busy mesh drains the battery whatever this
setting says.

To measure it, put a meter in the battery lead with USB unplugged, and compare `on` and `off` for an hour each at a
similar time of day.

## What was tested

Turned on at 09:05 CST on 2026-12-22, read again 30 hours later:

| Check | Result |
|---|---|
| Restarts | None. 38.5 hours of uptime, counting from before the change |
| Traffic | 37,822 packets received, 9,966 sent |
| Failed receptions | 8% of attempts, against 15% in the 8 hours before. Traffic differs by time of day, so this only shows it got no worse |
| Clock | Within a second of the Mac |
| Other settings | The ones compared match the snapshot taken before |
| GPS fixes | **Worse:** about 38 of 54 searches found no fix. None of the 15 repeat searches before the change failed |
| Running on battery | Untested |

The failed GPS searches are unexplained. The receiver kept answering, so it was missing satellites rather than losing
its connection, and a poorer view of the sky would look the same. The counts are worked out from the `gps diag` totals.
The clock held through the misses. To find out, leave the board in one place and compare a few hours of
`tools/rak.py watch --gps` with power saving on and off.

## Left alone

These would also lower the drain, but each costs coverage or repeats:

- `set tx`: 22, the full 1 W.
- `set radio.rxgain`: on. The receiver draws slightly more and hears weaker packets.
- `set dutycycle`: 50%, far above the 3% used, so it doesn't limit anything.
- Adverts: local every 4 hours, flood every 24 hours.
