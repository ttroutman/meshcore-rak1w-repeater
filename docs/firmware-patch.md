# The firmware patches

Three patch files on top of [MeshCore](https://github.com/meshcore-dev/MeshCore) v1.19.0:

| File in `firmware/patches/` | What it does |
|---|---|
| `0001-rak3401-power-mgmt-atomic-acl-gps-resync.patch` | [Battery check at startup](#1-battery-check-at-startup), [admin list save](#4-admin-list-save), [GPS clock](#5-gps-clock) |
| `0002-watchdog.patch` | [Watchdog](#3-watchdog) |
| `0003-low-battery-shutoff.patch` | [Shutoff while running](#2-shutoff-while-running) |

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

**Source:** one line added to the RAK12500 GPS code by [fdlamotte](https://github.com/fdlamotte)
([#3753](https://github.com/meshcore-dev/MeshCore/pull/3753),
[#3843](https://github.com/meshcore-dev/MeshCore/pull/3843)).

Stock firmware sets the clock from this GPS once, at the first fix after a start. The patch sets it again
at every periodic fix. Put the GPS in slot A only: B, C and D share pins with the 1 W radio.

```sh
tools/rak.py cli gps               # state, fix status, mode
tools/rak.py cli gps fix           # last fix and its age
tools/rak.py cli gps period 6h     # time between fixes (0 = continuous)
tools/rak.py cli gps once -s       # get a fix now and set the clock
```

Adverts carry the last GPS position with `gps advert share` (0,0 until the first fix after a start), or the
stored `lat`/`lon` with `gps advert prefs`. `gps setloc` copies the current GPS position into the stored one.
Indoors the receiver usually gets no fix, so neither position nor time is set.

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
   - The clock is set at every periodic GPS fix.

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
