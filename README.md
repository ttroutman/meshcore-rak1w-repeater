# meshcore-rak1w-repeater

**Problem:** when the battery runs low, a RAK3401 1 W [MeshCore](https://github.com/meshcore-dev/MeshCore)
repeater gets stuck restarting. Each start sends a 1 W advert, which pulls the battery down and restarts
the board again. The loop drains what is left and can erase the saved admin list.

**Fix:** this patched firmware switches the board off when the battery is low: below 3.3 V at startup, before
the radio turns on, and below 3.2 V while running. The board starts again by itself once the battery has
recharged or USB is plugged in. If the chip freezes, a watchdog restarts it after 30 seconds.

This is MeshCore v1.19.0 with [three patches](firmware/patches). They also protect the admin list from a power
cut during a save, and set the clock at every periodic GPS fix.
[How each part works and where it comes from](docs/firmware-patch.md).

## Does it work?

Flashed to this board and tested on 2026-12-16:

| Part | Result |
|---|---|
| Startup check | Worked on the real battery: it switched the board off, and plugging in USB started it again |
| Shutoff while running | Reacted correctly to a faked 3.0 V reading. The test skipped the final power-off, which is the same step the startup check uses |
| Watchdog | Worked: frozen on purpose in two ways, the board restarted after 30 seconds both times |
| Starting by itself after a recharge, and a freeze caused by real low voltage | Not tested yet |

## The watchdog

A watchdog is a timer inside the chip that restarts the board if the firmware stops responding. Low voltage
[can freeze this hardware](https://github.com/meshcore-dev/MeshCore/issues/3883) until someone presses RESET.
With the watchdog it should restart, and the startup check then keeps it off until the battery has recharged.

[liamcottle](https://github.com/liamcottle) added it to MeshCore
([#4033](https://github.com/meshcore-dev/MeshCore/pull/4033)) on 2026-12-07, four days after v1.19.0, so this
repo patches it in. It should be in MeshCore's next release. No number or date has been announced; going by
past releases, expect v1.20.0 around January or February 2027.

The patch also has a fix by [weebl2000](https://github.com/weebl2000)
([#4049](https://github.com/meshcore-dev/MeshCore/pull/4049)), not merged yet, that catches freezes while the
chip sleeps.

## Build and flash

Once:

```sh
brew install uv                              # runs tools/rak.py and installs the two below
uv tool install --python 3.12 platformio     # builds the firmware
uv tool install adafruit-nrfutil             # flashes it
```

Each time, **with the antenna attached** ([Li-ion or LiPo batteries only](#rules-for-this-board)):

```sh
firmware/build.sh
tools/rak.py snapshot                        # back up the settings
tools/rak.py ports                           # shows the RAK3401's port
stty -f <port> 1200; sleep 2                 # restarts the board into flashing mode
adafruit-nrfutil dfu serial -b 115200 --singlebank -p <port> \
  --package firmware/out/RAK_3401_repeater-repeater-v1.19.0-patched.zip
tools/rak.py clock-set                       # flashing resets the clock
```

For a newer MeshCore, run `firmware/build.sh repeater-v<version>`. It stops if a patch no longer fits.
[This prompt](#prompt-for-newer-versions) does the whole upgrade.

## OTA update over Bluetooth (UNTESTED)

**Not tried on this board yet.** The steps are from
[MeshCore's guide](https://blog.meshcore.io/2026/04/02/nrf-ota-update). This board already has the
[OTAFIX bootloader](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX) by
[oltaco](https://github.com/oltaco) that MeshCore recommends for it.

Your phone has to be within Bluetooth range of the repeater. Do the first update while you can still reach the
board, with the antenna on and the battery charged.

1. Run `firmware/build.sh` and copy the zip from `firmware/out/` to your phone. Don't unzip it.
2. In the MeshCore app, log in to the repeater as admin, open the Command Line and send `start ota`. It should
   answer `OK - mac: …`. From then until the board restarts, anyone in Bluetooth range can upload firmware to
   it. Changed your mind? Send `reboot`.
3. In Nordic's nRF Device Firmware Update app
   ([Android](https://play.google.com/store/apps/details?id=no.nordicsemi.android.dfu),
   [iPhone](https://apps.apple.com/app/device-firmware-update/id1624454660)), set packet receipt notifications
   on, number of packets 8, disable resume on and force scanning on. On Android, also set request high MTU off.
4. Pick the zip, pick `RAK3401_OTA`, and start the upload. It takes a few minutes.
5. Log in again and send `clock sync`. Updating resets the clock.

**If the upload stops partway**, the repeater is off the mesh until one succeeds, because the new firmware
overwrites the old one as it arrives. It shows up as `3401_DFU`, so retry from the phone. If that doesn't help,
press RESET twice quickly and flash over USB.

## Everyday commands

```sh
tools/rak.py diagnose        # read-only health check, compared with the oldest backup
tools/rak.py snapshot        # new full backup into backups/
tools/rak.py cli get acl     # any CLI command
tools/rak.py clock-set       # set the clock from this Mac (forward only)
tools/rak.py monitor         # timestamped serial log into logs/
```

## After a power loss

1. Run `tools/rak.py diagnose` and look for `[BAD]` lines.
2. Admin list empty? Run `tools/rak.py cli setperm <64-hex-pubkey> 3` for each admin key in the oldest
   backup, wait 6 seconds, then check with `tools/rak.py cli get acl`.
   [Why this happens](docs/admin-after-power-loss.md).
3. Identity changed? Run `tools/rak.py cli set prv.key <value from backup>`, then reboot.

## Rules for this board

- **Antenna on before power, reboot or flashing.** Every start sends a 1 W advert.
- **Li-ion or LiPo batteries only.** MeshCore leaves the startup check switched off, because its fixed 3.3 V
  cutoff stops LiFePO4 and similar batteries from starting. Our patch switches it on.
- **Board missing from `tools/rak.py ports`?** Unplug the battery. A discharged one blocks USB.
- **GPS goes in slot A only.** B, C and D share pins with the 1 W radio.
- **`backups/` holds the node's private key.** Never commit or share it.

| This board | |
|---|---|
| Hardware | RAK3401 core, RAK13302 1 W LoRa, RAK19007 base, RAK12500 GPS |
| Bootloader | 0.9.2-OTAFIX2.3-BP1.4 |
| Radio | 910.525 MHz, 62.5 kHz, SF7, CR5, tx 22 (1 W out) |
| Busy-mesh tuning | `txdelay` 1.5, `direct.txdelay` 1, `rxdelay` 3, `agc.reset.interval` 4, `multi.acks` 1, from [Austin Mesh's table](https://www.austinmesh.org/join/meshcore-setup/) for 10 to 14 neighbors (this board hears 8, on a busy channel) |
| Public key | `A57EA7EF…9E89E1` |

## Prompt for newer versions

Open this folder in Claude Code and paste this when MeshCore has a new release. It carries the patches over
and looks for newer power management work.

```text
Build the newest MeshCore repeater firmware for my RAK3401 1 W board, with this repo's patches. Read
README.md and docs/firmware-patch.md first.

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

4. Keep the startup level above the running shutoff, so the board can't switch on and off in a loop. Keep the
   running shutoff well above 2.9 V, where this board loses power: transmitting at 1 W pulls the battery
   down by about 0.2 V.

5. Save each change as its own file in firmware/patches/. Edits made directly in firmware/MeshCore are lost on
   the next build. Set the new version as the default in firmware/build.sh, then run it until it builds.

6. Update README.md, this prompt and docs/firmware-patch.md: the new version, what each patch does, a credit
   and link for every source, and what has not been tested on the board.

7. Don't flash. Show me what changed and how to test it with a real battery drain and recharge. The board
   transmits at 1 W on every start, so ask me first and confirm the antenna is attached.
```

## Credits

Built on [MeshCore](https://github.com/meshcore-dev/MeshCore) by Scott Powell and contributors
([MIT license](https://github.com/meshcore-dev/MeshCore/blob/main/license.txt)).

- **Battery check:** written by [entr0p1](https://github.com/entr0p1)
  ([#1413](https://github.com/meshcore-dev/MeshCore/pull/1413)), brought to the RAK3401 by
  [samschlegel](https://github.com/samschlegel) ([#1984](https://github.com/meshcore-dev/MeshCore/pull/1984)).
- **Shutoff while running:** adapted from [weebl2000](https://github.com/weebl2000)'s
  [#2019](https://github.com/meshcore-dev/MeshCore/pull/2019).
- **Watchdog:** written by [liamcottle](https://github.com/liamcottle)
  ([#4033](https://github.com/meshcore-dev/MeshCore/pull/4033)), with a fix by
  [weebl2000](https://github.com/weebl2000) ([#4049](https://github.com/meshcore-dev/MeshCore/pull/4049)).
- **Admin list:** written for this repo. The same approach is proposed to MeshCore by
  [winnieXY](https://github.com/winnieXY) ([#2386](https://github.com/meshcore-dev/MeshCore/pull/2386)),
  [benallfree](https://github.com/benallfree) ([#3254](https://github.com/meshcore-dev/MeshCore/pull/3254)) and
  [marcelverdult](https://github.com/marcelverdult) ([#3763](https://github.com/meshcore-dev/MeshCore/pull/3763)).
- **GPS clock:** one line added to the GPS code by [fdlamotte](https://github.com/fdlamotte)
  ([#3753](https://github.com/meshcore-dev/MeshCore/pull/3753),
  [#3843](https://github.com/meshcore-dev/MeshCore/pull/3843)).
