# Late re-sends: the investigation

What was measured, the cause, and what is still open. The problem, the fix and how to flash it are in the
[README](README.md).

**Status (2026-12-20):** flashed over USB at 15:45 UTC and running. The board started normally, kept its settings and
admins, and `stats-radio` shows `airtime_errs: 0`. Whether the limits ever act on the board is not
known yet. Next step: watch for a few days, on the board ([README](README.md#build-and-flash)) and
[from the station](#watching-from-the-station). The build before it is kept as
`firmware/out/known-good-2026-12-16-RAK_3401_repeater-repeater-v1.19.0-patched.zip`.

## What was seen

Measured in the archive of the G3-Rover station, which sits beside this repeater (hash prefix `a57e`) and the
'Station G3 ESP32 Repeater' (`0df4`):

- 2026-12-19: a Public channel message sent at 7:23 pm came back at 10:16 pm, byte for byte the same packet. This
  repeater re-sent it after 173 minutes. On 2026-12-18 it held another packet 254 minutes.
- About 40 packets a day come back late across the mesh, from dozens of repeaters. Of 389 late packets, 11 were held
  273 to 279.6 minutes and none longer.
- Neighbours forget a packet after about 34 minutes here, so shorter holds go unnoticed.

## Cause

Upstream: [MeshCore #3562](https://github.com/meshcore-dev/MeshCore/issues/3562) (open) and
[RadioLib #1961](https://github.com/jgromes/RadioLib/issues/1961) (fixed by
[commit 9e1a4fb](https://github.com/jgromes/RadioLib/commit/9e1a4fbdd0), in no release yet).

1. MeshCore waits a random part of `5 x airtime x txdelay` before it repeats a packet.
2. RadioLib 7.8.1 reads the packet type from the radio chip for every airtime estimate. If the chip does not answer,
   it returns an error code as the time: 71.6 minutes.
3. The wait is stored in 24 bits of milliseconds, which is where the 279.6-minute ceiling comes from.

`set txdelay` does not fix it: it only scales the bad wait.

## Why the chip would not answer: a lead, UNTESTED on hardware

- **Not random read errors.** The transmit budget check asks for an estimate far more often. A bad value there would
  silence the repeater for 11.6 minutes or more and then release a burst of old packets. The archive shows no such
  silence on v1.19.0.
- **The gain reset fits.** With `agc.reset.interval 4` the firmware puts the chip to sleep and wakes it whenever 4
  seconds pass without a transmission. Before it restarts the receiver, it handles one packet that has finished its
  `rxdelay` wait. If the wake-up was missed, that one packet gets the 71.6-minute airtime. Restarting the receiver
  then wakes the chip, so nothing else looks wrong.
- **Both settings are off by default** in MeshCore and on here (`rxdelay 3.0`, `agc.reset.interval 4`, from Austin
  Mesh's table). So `set rxdelay 0` or `set agc.reset.interval 0` might stop the holds without a flash. Not tried.
- **Not shown:** that the chip ever misses a wake-up. One possible reason: RadioLib's 1 ms pause after the sleep
  command ends at the next tick of a 1024 Hz timer on this board, so it can be near zero.
- **Not written:** a patch that makes the wake-up reliable and counts missed ones.

A separate bug, [MeshCore #3870](https://github.com/meshcore-dev/MeshCore/issues/3870), also shows here: packets
wrap at 64 hops. A `flood.max` of 63 or less avoids it (this board has 60).

## Bench tests

```sh
firmware/tests/run.sh
```

It builds the real MeshCore source twice in a temporary folder, without patch 0004 and with it, around a stand-in for
the radio chip. It leaves `firmware/MeshCore` and `firmware/out` alone. Results of 2026-12-20:

| Test | Without patch 0004 | With it |
|---|---|---|
| One bad airtime estimate, `txdelay` 1.5 | Held 136 min on average, 279 at most | Held 6.4 s at most, flag 4096 |
| Chip misses a wake-up, `rxdelay` on | Held 135 min on average, 279 at most | Sent within 10 s, flag 4096 |
| Chip misses a wake-up, `rxdelay 0` | Not held | Not held |
| Waits of 173, 254 and 279.6 min handed to the dispatcher | Sent after that long | Sent after 60 s, flag 8192 |
| Replacement estimate against the real airtime, 9 million cases | | Never shorter |

## Watching from the station

Read-only scripts for the G3-Rover archive. They print counts and times, no message text or keys, and leave nothing
on the station. After a few days on the new build, no packet whose last repeater was `a57e` should come back more
than two minutes after it was first heard:

```sh
ssh -o BatchMode=yes g3-ops 'sudo -n python3 -' < tools/station/held_hist.py      # how long late packets were held
ssh -o BatchMode=yes g3-ops 'sudo -n python3 -' < tools/station/silence_scan.py   # silences of a57e and 0df4, and what followed
```

To trace one packet across the mesh: `https://analyzer.meshtexas.org/api/packets/<16-hex packet hash>` lists every
observer's copy with its path. The repeater that ends the path shared by all late copies sent it late. A repeater
adds itself to the path already in the packet, so a late copy shows more hops, not fewer.
