# Late re-sends: old packets coming back hours later

**Problem:** a MeshCore repeater sometimes holds one received packet for hours, then sends it. Its neighbours have
forgotten it by then, so it crosses the mesh a second time and people see old messages again
([MeshCore #3562](https://github.com/meshcore-dev/MeshCore/issues/3562)). This repeater held packets for 254 and
173 minutes on 2026-12-18 and 2026-12-19.

**Fix:** [patch 0004](../../firmware/patches/0004-late-resend-limits.patch), part of this repo's build. A received
packet waits at most 60 seconds before it is repeated. An airtime estimate of 0 or above 10 minutes, the cause
guarded against ([RadioLib #1961](https://github.com/jgromes/RadioLib/issues/1961)), is replaced by the last good
one and counted.

**For:** the RAK3401 1 W repeater this repo builds, on MeshCore v1.19.0. No other board was built or tested. It
costs 208 bytes of flash. A normal wait on this board is under 7 seconds, so the limits change nothing else.

## Does it work?

| Part | Result |
|---|---|
| Bench: one bad airtime estimate | Stock held the packet up to 279 minutes. Patched: 6.4 seconds at most |
| Bench: waits of 173, 254 and 279.6 minutes | Stock sent after that long. Patched: after 60 seconds |
| Bench: replacement estimate, 9 million cases | Never shorter than the real airtime |
| On the board, flashed 2026-12-20 | Started normally, kept its settings and admins, repeats packets |
| Untested | That either limit ever acts on the board, that bad estimates happen there, why the radio chip gives one |

Bench: on a Mac on 2026-12-20, the real MeshCore source around a stand-in for the radio chip.

## Build and flash

Tools: see the [main README](../../README.md#build-and-flash). Then:

```sh
tools/rak.py snapshot                        # settings and private key go to backups/, never share it
firmware/build.sh                            # applies every patch in firmware/patches/
firmware/tests/run.sh                        # optional: the bench tests above
tools/rak.py ports                           # shows <port>
stty -f <port> 1200; sleep 2                 # flashing mode. Antenna on first: the board sends 1 W at every start
adafruit-nrfutil dfu serial -b 115200 --singlebank -p <port> \
  --package firmware/out/RAK_3401_repeater-repeater-v1.19.0-patched.zip
tools/rak.py clock-set                       # flashing resets the clock
```

**Check it:**

```sh
tools/rak.py cli stats-radio                 # "airtime_errs": bad estimates replaced since the last start
tools/rak.py cli stats-core                  # "errors" includes 4096 with them, 8192 if the 60-second limit acted
```

Flag 8192 without 4096 means a long wait came from somewhere else. `clear stats` resets both.

**Go back** (untested): delete `firmware/patches/0004-late-resend-limits.patch`, then build and flash again.

More: [what was measured, the cause, a lead on the trigger, watching from a station](investigation.md),
[how the patch works](../firmware-patch.md#6-limits-on-late-re-sends).

## Credits

Built on [MeshCore](https://github.com/meshcore-dev/MeshCore) by Scott Powell and contributors.
[jgromes](https://github.com/jgromes) fixed the RadioLib bug
([commit 9e1a4fb](https://github.com/jgromes/RadioLib/commit/9e1a4fbdd0), in no release yet). Late packets were
traced with the [MeshTexas analyzer](https://analyzer.meshtexas.org/).
