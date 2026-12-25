# The firmware patches

Seven patch files on top of [MeshCore](https://github.com/meshcore-dev/MeshCore) v1.19.0:

| File in `firmware/patches/` | What it does |
|---|---|
| `0001-rak3401-power-mgmt-atomic-acl-gps-resync.patch` | [Battery check at startup](#1-battery-check-at-startup), [admin list save](#4-admin-list-save), [GPS clock](#5-gps-clock) |
| `0002-watchdog.patch` | [Watchdog](#3-watchdog) |
| `0003-low-battery-shutoff.patch` | [Shutoff while running](#2-shutoff-while-running) |
| `0004-late-resend-limits.patch` | [Limits on late re-sends](#6-limits-on-late-re-sends) |
| `0005-fresh-gps-time.patch` | [Reject cached GPS time](#5-gps-clock) |
| `0006-gps-sleep.patch` | [GPS sleep](#7-gps-sleep) |
| `0007-unattended-fixes.patch` | [Fixes for a node left alone](#8-fixes-for-a-node-left-alone-untested) |

## 1. Battery check at startup

**Source:** MeshCore's own code, written by [entr0p1](https://github.com/entr0p1)
([#1413](https://github.com/meshcore-dev/MeshCore/pull/1413)) and brought to the RAK3401 by
[samschlegel](https://github.com/samschlegel) ([#1984](https://github.com/meshcore-dev/MeshCore/pull/1984)).
MeshCore has left it out of its builds since v1.18.0
([#2377](https://github.com/meshcore-dev/MeshCore/pull/2377)), because a fixed 3.3 V cutoff keeps
LiFePO4, LTO and sodium-ion nodes from starting. Stock RAK3401 builds had it from v1.14.1 to v1.17.1.
The patch adds the build flag that turns it back on, `-D NRF52_POWER_MANAGEMENT`.
[MeshCore's documentation](https://github.com/meshcore-dev/MeshCore/blob/repeater-v1.19.0/docs/nrf52_power_management.md)
covers the design.

At every start:

1. On USB power, or with the battery at 3.30 V or above, the board starts normally.
2. Below 3.30 V it turns off the radio amplifier and the plug-in modules, then puts the chip in its
   lowest-power state. Nothing is transmitted.
3. The chip wakes when the battery climbs past roughly 3.1 to 3.6 V, or when USB is plugged in. Waking
   is a restart, so it goes back to step 1.

Readings under 1 V are ignored, so a board with no battery still starts.

| Setting in `variants/rak3401/variant.h` | Value | Meaning |
|---|---|---|
| `PWRMGT_VOLTAGE_BOOTLOCK` | `3300` | Lowest battery voltage to start on, in mV |
| `PWRMGT_VOLTAGE_RUNTIME` | `3200` | Switches off below this while running, in mV (added by patch 3) |
| `PWRMGT_LPCOMP_AIN` | `3` | Battery sense pin (AIN3, P0.05) |
| `PWRMGT_LPCOMP_REFSEL` | `4` | Wake level: 5/8 of the chip's supply voltage |

Changing a value means rebuilding, and [the order matters](batteries.md#changing-the-limits).
MeshCore plans to make the cutoff a normal setting
([#2088](https://github.com/meshcore-dev/MeshCore/pull/2088)). If that ships, this change can probably be dropped.

```sh
tools/rak.py cli get pwrmgt.support      # "supported" means the check is built in
tools/rak.py cli get pwrmgt.source       # battery or external
tools/rak.py cli get pwrmgt.bootmv       # battery voltage at the last start
tools/rak.py cli get pwrmgt.bootreason   # why it last restarted and shut down
```

## 2. Shutoff while running

**Source:** adapted from `checkRuntimeVoltage()` by [weebl2000](https://github.com/weebl2000)
([#2019](https://github.com/meshcore-dev/MeshCore/pull/2019), closed without being merged). MeshCore has the
shutdown code, but nothing calls it while the board is running.

On battery, the board reads the voltage every 30 seconds. After three readings in a row below 3.2 V it puts
the radio and GPS to sleep, then switches off the same way the startup check does. It wakes the same way too.

- Three in a row, because each 1 W transmission pulls the voltage down by about 0.2 V for a moment.
- Below the 3.3 V startup level, so the board doesn't switch on and off in a loop.
- Above about 2.9 V, where a RAK3401 on a bench supply
  [cut out](https://github.com/meshcore-dev/MeshCore/pull/1984#issuecomment-4099751589).

## 3. Watchdog

**Source:** MeshCore's own code by [liamcottle](https://github.com/liamcottle)
([#4033](https://github.com/meshcore-dev/MeshCore/pull/4033)), merged four days after v1.19.0, plus one line by
[weebl2000](https://github.com/weebl2000) ([#4049](https://github.com/meshcore-dev/MeshCore/pull/4049), not merged
yet) that keeps it counting while the chip sleeps. Drop this patch once a release has both.

The chip restarts if the main loop stops for 30 seconds (`WATCHDOG_TIMER_SECONDS` in `platformio.ini`). The
watchdog keeps running during a USB update. This board's bootloader allows for that, and updating with it
running was tested over USB. An [OTA update over Bluetooth](#ota-update-over-bluetooth-untested) is UNTESTED
on this board. The bootloader's code handles it the same way, and liamcottle
[reports testing it](https://github.com/meshcore-dev/MeshCore/pull/4033) with the watchdog running.

## Does it work?

| Test | Battery check | Result |
|---|---|---|
| RAK3401, bench supply ([samschlegel](https://github.com/meshcore-dev/MeshCore/pull/1984)) | on | Switched off below 3.3 V, restarted when the voltage came back |
| RAK4631, bench supply, v1.18.0 ([petkorazzi](https://github.com/meshcore-dev/MeshCore/issues/3883#issuecomment-7085584327)) | on | Restarted by itself |
| RAK3401 1 W, Li-ion, v1.17.1 ([Mitch1200](https://github.com/meshcore-dev/MeshCore/issues/3883)) | on | Still dead at 3.92 V, needed RESET |
| RAK3401 1 W, Li-ion, v1.18.0 ([Mitch1200](https://github.com/meshcore-dev/MeshCore/issues/3883)) | off | Still dead at 4.02 V, needed RESET |
| This board on its battery, v1.19.0 with patch 1 | on | Switched off below 3.3 V, started when USB was plugged in (boot record read on 2026-12-16) |
| This board, after a recharge | on | Started again by itself |

The two failures are the reason for patches 2 and 3: low voltage
[often locks the chip up](https://github.com/meshcore-dev/MeshCore/issues/1629#issuecomment-3920223790) instead
of restarting it, and a startup check can't help a chip that never restarts.

Patches 2 and 3 were tested on this board on 2026-12-16, using a test build with extra USB commands that
freeze the board and fake a low reading:

| Test | Result |
|---|---|
| Main loop stuck, chip busy | Restarted after 30 seconds, recorded as `Reset: Watchdog` |
| Main loop stuck, chip asleep | Same |
| Faked 3.0 V reading on battery | Shut down at the third reading, recorded as `Shutdown: Low Voltage`. The test build restarted instead of powering off |

`Reset: Wake from LPCOMP` in `pwrmgt.bootreason` means the board switched off and a recharge started it again.

## 4. Admin list save

**Source:** written for this repo. The same approach is proposed to MeshCore in three open pull requests:
[#2386](https://github.com/meshcore-dev/MeshCore/pull/2386) by [winnieXY](https://github.com/winnieXY),
[#3254](https://github.com/meshcore-dev/MeshCore/pull/3254) by [benallfree](https://github.com/benallfree) and
[#3763](https://github.com/meshcore-dev/MeshCore/pull/3763) by [marcelverdult](https://github.com/marcelverdult).
Once one of them ships, this change can be dropped.

Stock firmware deletes the admin list and then writes the new one, so losing power in between loses every
admin. The patch writes the new list to `/s_contacts.tmp` and renames it into place, so there is always
one complete copy. [How the loss showed up on this board](admin-after-power-loss.md).

## 5. GPS clock

Patch 0001 adds one line to the RAK12500 GPS code by [fdlamotte](https://github.com/fdlamotte)
([#3753](https://github.com/meshcore-dev/MeshCore/pull/3753),
[#3843](https://github.com/meshcore-dev/MeshCore/pull/3843)).

Stock firmware sets the clock once at the first fix after startup. Patch 0001 requests a new sync
at each periodic acquisition. Put the GPS in slot A only. B, C and D share pins with the 1 W radio.

On December 20–21, 2026, adverts sent 24 hours apart carried almost the same time. The SparkFun
u-blox library (2.2.29) can return cached fields when a navigation poll times out. With 30-minute
syncs, repeatedly accepting the original fix makes a four-hour advert repeat the same timestamp.
The bench test reproduced this failure. The station archive alone cannot show which I²C reads failed.

[Patch 0005](../firmware/patches/0005-fresh-gps-time.patch) polls once a second during acquisition.
It reads position and time from the same fresh NAV-PVT report and requires two valid reports whose
UTC seconds advance with elapsed time. It rejects a repeated or older fix and GPS time more than
five seconds behind the running clock. An invalid sample leaves the clock and last good position alone.
If the clock is already far ahead, this safeguard prevents automatic backward correction.

```sh
tools/rak.py cli gps               # state, fix status, mode
tools/rak.py cli gps diag          # GPS reports, accepted sync count and UTC seconds
tools/rak.py cli gps fix_stats     # time to fix, consecutive successes or misses
tools/rak.py watch --gps           # log syncs and clock skew every minute until Ctrl-C
tools/rak.py cli clock             # UTC to the minute
tools/rak.py clock-set             # move the clock forward from the Mac if necessary
```

Adverts carry the last GPS position with `gps advert share` (0,0 until the first fix after a start), or the
stored `lat`/`lon` with `gps advert prefs`. `gps setloc` copies the current GPS position into the stored one.
The first search after a start ends at the first fix or after `gps firstfix`, and later ones after five
minutes. [Between searches the receiver sleeps](#7-gps-sleep). It does not support one-shot acquisition.
A cold boot can send an advert with the default date before GPS acquires a fix. Use a clear sky view for
the receiver.

To check two cycles, record `gps diag` after the first fix and again after each configured period plus
acquisition time. Each successful periodic sync increments `sync` and advances `utc` (last accepted fix).
Compare `rtc` with `date +%s` on the Mac. While waiting between fixes, `en:0 fix:0 asleep:2` is normal.
An increasing `pvt` count means the receiver is replying, even without a fix. `timeout` counts failed
polls and `rejected` counts advancing samples rejected by the clock or last-fix check.

`firmware/tests/run.sh` tests the real driver and provider with simulated replies. It reproduces the old
rollback and checks failed polls, invalid dates, frozen time, recovery, two periodic syncs and a
four-hour outage. The RAK3401 build with patches 0001–0005 used 442,036 bytes of flash on 2026-12-22.

On the board that day, `gps diag` showed 16 syncs with the 30-minute interval and the clock within
one second of the Mac after eight hours. With CPU power saving enabled, a requested acquisition
used nine satellites and advanced the sync count to 17. There were no rejected timestamps.

## 6. Limits on late re-sends

The investigation, the bench tests (`firmware/tests/run.sh`) and how to watch for late re-sends are in
[late-resends/](late-resends/README.md).

**Source:** written for this repo. The fault is MeshCore issue
[#3562](https://github.com/meshcore-dev/MeshCore/issues/3562): a repeater holds one packet for hours, then sends
it after its neighbours have forgotten it, so the packet crosses the mesh a second time. The cause guarded
against is a RadioLib bug ([#1961](https://github.com/jgromes/RadioLib/issues/1961)), fixed in commit
[9e1a4fb](https://github.com/jgromes/RadioLib/commit/9e1a4fbdd0) but in no RadioLib release yet. MeshCore
v1.19.0 uses RadioLib 7.8.1, which has the bug. Drop this patch once a MeshCore release uses a RadioLib with
the fix and limits the delay itself.

Before it repeats a packet, the firmware waits a random time of up to 5 × the packet's airtime × `txdelay`.
RadioLib supplies the airtime, and asks the radio chip for its packet type each time. When the chip does not
answer, RadioLib 7.8.1 returns an error code as the airtime: 71.6 minutes. The wait then comes out anywhere up
to 4 hours 40 minutes, the most the firmware's delay field can hold.

This board re-sent two packets hours late: 254 minutes on 2026-12-18 and 173 minutes on 2026-12-19. That a
bad airtime caused them is not proven on the board. Flag 4096 shows whether bad estimates happen here.

The patch adds two limits. Each raises an error flag in `stats-core` when it acts:

| Limit | Build setting | Flag |
|---|---|---|
| An airtime estimate of 0 or above 10 minutes is replaced by the last good one | `MAX_EST_AIRTIME_MILLIS`, `600000` | 4096 |
| A received packet waits at most 60 seconds before it is repeated | `MAX_TX_DELAY_MILLIS`, `60000` | 8192 |

`stats-radio` counts the replaced estimates as `airtime_errs`, and `clear stats` resets the flags and the count.
At this board's radio settings the longest normal wait is 6.4 seconds, so flag 8192 should never appear. If it
does, something other than the airtime estimate produced the delay.

```sh
tools/rak.py cli stats-core      # "errors" includes 4096 once a bad estimate has been replaced
tools/rak.py cli stats-radio     # "airtime_errs" is how many
```

**A lead on why the chip would not answer, UNTESTED on hardware.** With `agc.reset.interval 4`, the firmware
puts the radio chip to sleep and wakes it again whenever 4 seconds pass without a transmission. If a wake-up is
missed, the chip stays asleep until the firmware next starts the receiver, a moment later in the same pass of
its main loop. One thing happens in between: a packet that has waited out its `rxdelay` is processed, and gets
the 71.6-minute airtime. On the bench this sequence reproduced the fault, and with `rxdelay 0` it did not.
Nothing has shown that the chip misses wake-ups. RadioLib waits 1 ms between the sleep command and the wake-up,
and on this board that wait ends at the next tick of a 1024 Hz timer, so it can be far shorter.

Tested on a Mac on 2026-12-20. The test programs were built around the patched
`Dispatcher.cpp` and `RadioLibWrappers.cpp`, with stand-ins for the radio chip and the clock:

| Test | Stock code | With the patch |
|---|---|---|
| One bad airtime estimate, `txdelay` 1.5 | Packet held 136 minutes on average, 279 at most | Held 6.4 seconds at most, flag 4096, counted |
| Chip misses a wake-up while a packet waits out its `rxdelay` | Packet held 135 minutes on average, 279 at most. Later packets on time | Sent within 10 seconds, flag 4096, counted |
| The same with `rxdelay 0` | Not held | Not held, no flag |
| Waits of 173, 254 and 279.6 minutes handed to the dispatcher | Sent after that long | Sent after 60 seconds, flag 8192 |
| Waits of 60 seconds or less | On time | On time, no flag |
| Replacement estimate against the real airtime, 140 radio settings | | Never shorter |
| Firmware build for `RAK_3401_repeater` with patches 0001–0004 | | Compiles: 442,564 bytes of flash, 208 more than the 2026-12-16 build |

Flashed to the board over USB on 2026-12-20. It started normally, kept its settings and admins, repeats packets,
and `stats-radio` initially showed `airtime_errs: 0`. On 2026-12-22 the board reported one replaced
airtime estimate (`airtime_errs: 1`, flag 4096). The 60-second limit (flag 8192) remains unobserved.

## 7. GPS sleep

**Source:** written for this repo. The method is the one
[Meshtastic](https://github.com/meshtastic/firmware/blob/master/src/gps/GPS.cpp) uses for u-blox receivers: the
`UBX-RXM-PMREQ` command from u-blox's
[protocol description](https://cdn.sparkfun.com/assets/0/9/4/3/5/u-blox8-M8_ReceiverDescrProtSpec__UBX-13003221__Public.pdf),
sent with `powerOffWithInterrupt()` of the
[SparkFun u-blox library](https://github.com/sparkfun/SparkFun_u-blox_GNSS_Arduino_Library), and a byte on the
receiver's serial input to wake it.

Stock firmware leaves the RAK12500's receiver on all the time, at about 40 mA by its
[data sheet](https://content.u-blox.com/sites/default/files/ZOE-M8_DataSheet_UBX-16008094.pdf). Its power rail
also feeds the 5 V supply of the 1 W amplifier, so it can't be switched off.
[Patch 0006](../firmware/patches/0006-gps-sleep.patch) puts the receiver to sleep instead, in the RAK3401 build only:

| Step | What the patch does |
|---|---|
| Sleep | Two seconds after a search ends, or after `gps off`, it sends the command with no time limit and the serial input as the only way to wake. The receiver keeps its clock and satellite data, at 20 µA by the data sheet |
| Check | A sleeping receiver doesn't answer at its I²C address. The patch looks 5 and 10 seconds after the command, then every 10 minutes. If the receiver answers, the command is sent again, three times in all, and after that `gps diag` reports it awake |
| Wake | One byte on the serial line of slot A, which nothing else uses. It's repeated every 5 seconds until the receiver answers. The search then asks for fixes over I²C as before |
| First search | Stock searches without a limit after a start. The patch applies `gps firstfix` (1 hour if never set) to this receiver too. Without a fix the receiver sleeps, and the search is repeated after an hour, or after `gps period` if that is shorter |
| Startup | The wake byte is sent before the firmware looks for the receiver, so a restart finds a sleeping one |

An unanswered request for a fix can't serve as the check. The receiver stops sending on I²C 1.5 seconds after the
last read, so the first request after any pause goes unanswered, asleep or not.

A wake restarts the receiver: it printed its startup lines on the board. By u-blox's description that drops the
settings the firmware made at startup without saving them, which are Galileo and the other extra satellite systems.
Until the board restarts it then uses GPS and GLONASS, as on boards where stock cuts its power between searches.

`gps diag` adds `asleep` (0 awake, 1 command sent, 2 stopped answering), `slept` (times it went to sleep),
`sleepfail` (times it still answered after the command) and `rewake` (wake bytes repeated).

[Settings, limits and what was tested on the board](power-saving.md#gps). `firmware/tests/run.sh` runs the real
driver against a simulated receiver. The build with patches 0001–0006 used 443,668 bytes of flash on 2026-12-24.

## 8. Fixes for a node left alone (UNTESTED)

[Patch 0007](../firmware/patches/0007-unattended-fixes.patch), flashed on 2026-12-24. The board started normally and
kept its settings and admins. None of the fixes below has been tried on the board.

| Problem | Fix | Source |
|---|---|---|
| After 48.5 days without a restart the clock and uptime jump 28 hours ahead. The [GPS clock](#5-gps-clock) then rejects every fix until a restart | The clock counts ticks instead of milliseconds | [akkerkid](https://github.com/akkerkid), MeshCore [#3595](https://github.com/meshcore-dev/MeshCore/pull/3595), not in a release yet |
| `poweroff` and `shutdown` stop the chip but leave the amplifier and plug-in modules powered, with no low-battery check running | They use the low-battery shutdown, which switches both off. The board stays off until RESET or USB | This repo |
| If the settings file is lost the node restarts on 869.618 MHz, SF8, at 1 W, with an advert every 2 minutes and MeshCore's published admin password | The defaults are 910.525 MHz, 62.5 kHz, SF7, CR5, adverts every 240 minutes and 24 hours, listen before sending. The build fails if the default frequency is outside 902 to 928 MHz or the default SF is not 7 | This repo |
| Settings are saved by deleting the file and writing it again, so a power cut in between loses them | Written to a temporary file, then renamed, like the [admin list](#4-admin-list-save) | The method of [marcelverdult](https://github.com/marcelverdult), MeshCore [#3763](https://github.com/meshcore-dev/MeshCore/pull/3763), open |
| `setperm` with an empty key deletes the first admin | Refused | [MarkRose](https://github.com/MarkRose), MeshCore [#3975](https://github.com/meshcore-dev/MeshCore/pull/3975), not in a release yet |

**Default admin password:** put your own, at most 15 characters, on one line in `firmware/admin-password.txt` before building. Git ignores
the file. Without it the build warns and keeps MeshCore's published default. A node only falls back to this password
if its settings file is lost; set the running one with `tools/rak.py cli password <new>`.
The built zip contains the password: don't share it.

The defaults are for the US. Elsewhere, change `LORA_FREQ`, `LORA_SF` and the frequency check in the patch.
The build with patches 0001–0007 used 443,972 bytes of flash.

## OTA update over Bluetooth (UNTESTED)

The steps are from [MeshCore's guide](https://blog.meshcore.io/2026/04/02/nrf-ota-update). This board has the
[OTAFIX bootloader](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX) by
[oltaco](https://github.com/oltaco) that MeshCore recommends. Do the first one within reach of the board,
with the antenna on and the battery charged.

1. Run `firmware/build.sh` and copy the zip from `firmware/out/` to your phone. Don't unzip it.
2. As admin, send `start ota` from the app's Command Line. It should answer `OK - mac: …`. Until the
   board restarts, anyone in Bluetooth range can upload firmware to it. To cancel, send `reboot`.
3. In Nordic's nRF Device Firmware Update app
   ([Android](https://play.google.com/store/apps/details?id=no.nordicsemi.android.dfu),
   [iPhone](https://apps.apple.com/app/device-firmware-update/id1624454660)), set packet receipt notifications
   on, number of packets 8, disable resume on and force scanning on. On Android, also set request high MTU off.
4. Pick the zip, pick `RAK3401_OTA` and start the upload.
5. Log in again and send `clock sync`.

**If the upload stops partway**, the repeater is off the mesh until one succeeds. Retry from the phone, where it
shows up as `3401_DFU`. If that doesn't help, press RESET twice quickly and flash over USB.

## Prompt for newer versions

Open this folder in Claude Code and paste this when MeshCore has a new release. It carries the patches over
and looks for newer power management work.

```text
Build the newest MeshCore repeater firmware for my RAK3401 1 W board, with this repo's patches. Read
README.md, docs/firmware-patch.md and docs/batteries.md first.

1. Find the newest repeater-v* release of https://github.com/meshcore-dev/MeshCore. Read its
   docs/nrf52_power_management.md and what changed in power management since the version this repo uses.

2. Make sure the firmware still does everything below. Where the release already does it, use MeshCore's
   version and drop our patch. Where it doesn't, carry our patch over.
   - Startup check: on battery below 3.3 V, switch off before the radio turns on. Wake on recharge or USB.
   - Shutoff while running: on battery, read the voltage every 30 seconds. After 3 readings in a row below
     3.2 V, call shutdownPeripherals() so the radio and GPS sleep too, then
     initiateShutdown(SHUTDOWN_REASON_LOW_VOLTAGE).
   - Watchdog: a frozen chip restarts by itself (MeshCore PR #4033), including when it freezes while asleep
     (PR #4049). The board's loop() must call the parent's loop(), or the watchdog restarts the board every
     30 seconds.
   - The admin list survives a power cut during a save.
   - Periodic GPS sync requires fresh, advancing, valid UTC. A failed read must never
     refresh a cached fix or set the clock back. Keep the GPS regression tests.
   - The GPS receiver sleeps between searches (UBX-RXM-PMREQ, woken by a byte on its serial input), a restart
     finds a sleeping receiver, and the first search after a start has a time limit.
   - No received packet is repeated hours late: an airtime estimate of 0 or above 10 minutes is replaced by
     the last good one (error flag 4096, counted as airtime_errs in stats-radio), and a received packet waits
     at most 60 seconds before it is repeated (flag 8192). See MeshCore issue 3562 and RadioLib issue 1961.

3. Look for newer power management work in MeshCore's releases and pull requests. List what would help this
   board, with your recommendation, and ask me before adding any of it.

4. Keep the running shutoff below the startup level, and the startup level below the wake level. Keep the
   running shutoff well above 2.9 V, where a RAK3401 cut out on a bench supply: transmitting at 1 W pulls the
   battery down by about 0.2 V.

5. Save each change as its own file in firmware/patches/. Edits made directly in firmware/MeshCore are lost on
   the next build. Set the new version as the default in firmware/build.sh, then run it until it builds.

6. Update README.md, docs/batteries.md and docs/firmware-patch.md, this prompt included: the new version, what
   each patch does, a credit and link for every source, and what has not been tested on the board.

7. Don't flash. Show me what changed and how to test it with a real battery drain and recharge. The board
   transmits at 1 W on every start, so ask me first and confirm the antenna is attached.
```
