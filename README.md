# meshcore-rak1w-repeater

If your solar repeater went quiet overnight and came back on USB, check the battery, panel and wiring first.
That's usually a flat battery, and this firmware can't add power.

It's for RAK's 1 W kit (RAK3401 core, RAK13302 radio) running as a [MeshCore](https://github.com/meshcore-dev/MeshCore)
repeater on one Li-ion or LiPo cell. Use it if low batteries leave yours restarting over and over, frozen until
someone presses RESET, or with its admins gone. On any other board or battery, stick with stock.

What you give up is the end of each charge. It switches off at 3.2 V, where stock runs on to
[about 2.9 V](docs/firmware-patch.md#2-shutoff-while-running), and stays off until the battery is well back up.

## Before you trust it

**Nobody has seen this board switch off, recharge from the sun and start again by itself.** It's built to, and
it has worked for [others on bench supplies](docs/firmware-patch.md#does-it-work). With the startup check alone, one
node of this kit still needed RESET. Here, only USB has woken it. Try it on the ground first.

**One Li-ion or LiPo cell only** (3.7 V nominal, 4.2 V full). That's what the RAK19007 base board charges,
whatever firmware you run. LiFePO4 can have a third of its charge left and still be too low to start, and changing
the limit won't fix the charger. LTO, sodium-ion and packs you can't identify are out too. "18650" is only a size,
so check the chemistry, and that the pack can handle 1 W bursts. [Battery details](docs/batteries.md).

| Part | What's been shown on the test board, 2026-12-16 |
|---|---|
| Startup check | Worked on the real battery: switched the board off, and USB started it again |
| Shutoff while running | Simulated: a faked 3.0 V reading set it off. The test stopped short of the real power-off |
| Watchdog, restarts a frozen chip | Simulated: frozen on purpose two ways, back after 30 seconds both times. Untested on a real low-voltage freeze |
| Safer admin save | Admins survived saves, a reboot and a low-battery shutdown. Untested: a power cut during a save |
| Bluetooth update | Untested |

It's MeshCore v1.19.0 with [three patches](docs/firmware-patch.md), which also set the clock at every periodic GPS
fix.

## Is this your problem?

| What you see | What it points to |
|---|---|
| Dead until USB or a charge, then fine | A flat battery. A bigger battery or panel will do more than firmware |
| Comes and goes while the battery is low, and uptime keeps resetting | A restart loop. Every start sends a 1 W advert, which pulls the battery down again |
| Battery charged, still dead until RESET | The chip froze at low voltage ([reported on this kit](https://github.com/meshcore-dev/MeshCore/issues/3883)) |
| Back on the air, but you're not admin | The admin list was lost in a power cut ([happened to the test board](docs/admin-after-power-loss.md)) |

Then see what your firmware already does. Log in as admin in the app, open the Command Line and send
`get pwrmgt.support`:

- `unsupported`: no low-battery check. That's stock v1.18.0 and v1.19.0.
- `supported`: you already have the startup check, as in stock v1.14.1 to v1.17.1. This build would add the
  running shutoff and the watchdog.

## What happens at 3.25 V

A repeater that's already running on battery keeps going. Restart it at the same 3.25 V and it stays off.

Starting takes 3.30 V. Once it's running, it switches off only after three readings in a row below 3.20 V, 30
seconds apart, so one dip during a transmission doesn't count. A dip between readings isn't seen at all, and a weak
battery can still crash the board that way.

On USB both checks are skipped, so a board that runs fine on your desk tells you nothing about how it'll do on
battery.

## Should you wait for the next MeshCore?

Only if the watchdog is all you need. It was [merged](https://github.com/meshcore-dev/MeshCore/pull/4033) after
v1.19.0 and isn't in a release yet. MeshCore
[switched the startup check off](https://github.com/meshcore-dev/MeshCore/pull/2377) because its fixed limit locked
out other batteries, and [an adjustable one](https://github.com/meshcore-dev/MeshCore/pull/2088) is still being
worked on. The running shutoff and the safer admin save aren't merged either.

## Build and flash

You need the board within reach, a USB data cable and a Mac. Once:

```sh
git clone https://github.com/ttroutman/meshcore-rak1w-repeater.git && cd meshcore-rak1w-repeater
brew install uv                              # runs tools/rak.py, installs the rest
uv tool install --python 3.12 platformio     # builds the firmware
uv tool install adafruit-nrfutil             # flashes it
```

Each time, **with the antenna attached**:

```sh
tools/rak.py snapshot                        # back up the settings
firmware/build.sh
tools/rak.py ports                           # shows the RAK3401's port, use it for <port>
stty -f <port> 1200; sleep 2                 # restarts the board into flashing mode
adafruit-nrfutil dfu serial -b 115200 --singlebank -p <port> \
  --package firmware/out/RAK_3401_repeater-repeater-v1.19.0-patched.zip
tools/rak.py clock-set                       # flashing resets the clock
```

On Linux (untested), use `stty -F`, and name the port yourself: `tools/rak.py --port /dev/ttyACM0 snapshot`.

**Check it worked.** `get pwrmgt.support` should now say `supported`, and `tools/rak.py cli get acl` should still
list your admins. Then unplug USB and send `get pwrmgt.source` from the app. It should say `battery`.

**Back to stock.** In [MeshCore's flasher](https://flasher.meshcore.io/), pick RAK WisMesh 1W Booster, then
Repeater. Don't use Erase, it wipes the node's identity. Stock v1.19.0 reads the same settings files, but going back
hasn't been tried here.

For a newer MeshCore, use [this prompt](docs/firmware-patch.md#prompt-for-newer-versions).

## OTA update over Bluetooth (UNTESTED)

The steps are from [MeshCore's guide](https://blog.meshcore.io/2026/04/02/nrf-ota-update). The test board has the
[OTAFIX bootloader](https://github.com/oltaco/Adafruit_nRF52_Bootloader_OTAFIX) by
[oltaco](https://github.com/oltaco) that MeshCore recommends. Do the first one within reach of the board,
with the antenna on and the battery charged.

1. Run `firmware/build.sh` and copy the zip from `firmware/out/` to your phone. Don't unzip it.
2. As admin, send `start ota` from the app's Command Line. It should answer `OK - mac: …`. Until the
   board restarts, anyone in Bluetooth range can upload firmware to it. Changed your mind? Send `reboot`.
3. In Nordic's nRF Device Firmware Update app
   ([Android](https://play.google.com/store/apps/details?id=no.nordicsemi.android.dfu),
   [iPhone](https://apps.apple.com/app/device-firmware-update/id1624454660)), set packet receipt notifications
   on, number of packets 8, disable resume on and force scanning on. On Android, also set request high MTU off.
4. Pick the zip, pick `RAK3401_OTA` and start the upload.
5. Log in again and send `clock sync`.

**If the upload stops partway**, the repeater is off the mesh until one succeeds. Retry from the phone, where it
shows up as `3401_DFU`. If that doesn't help, press RESET twice quickly and flash over USB.

## Everyday commands

```sh
tools/rak.py diagnose        # read-only health check, compared with the oldest backup
tools/rak.py cli get acl     # any CLI command
tools/rak.py monitor         # timestamped serial log into logs/
```

Don't post `diagnose` output. It shows your admin keys, neighbors and any changed setting, guest
password included. It also reads the private key, even with `--no-save`, but never prints or saves it.

## After a power loss

1. Run `tools/rak.py diagnose` and look for `[BAD]` lines.
2. Admin list empty? Run `tools/rak.py cli setperm <64-hex-pubkey> 3` for each admin key in the oldest
   backup, wait 6 seconds, then check with `tools/rak.py cli get acl`.
   [Why this happens](docs/admin-after-power-loss.md).
3. Identity changed? Run `tools/rak.py cli set prv.key <value from backup>`, then reboot.

## Rules for this board

- **Antenna on before power, reboot or flashing.** Every start sends a 1 W advert.
- **Board missing from `tools/rak.py ports`?** Unplug the battery. On the test board a run-down one blocked USB.
  USB alone is fine for settings and flashing, but [the amplifier may need the battery](docs/batteries.md#which-rak13302).
- **GPS goes in slot A only.** B, C and D share pins with the 1 W radio.
- **`backups/` holds the node's private key.** Never commit or share it.

| The test board | Its radio settings aren't built into the firmware |
|---|---|
| Hardware | RAK3401 core, RAK13302 1 W LoRa, RAK19007 base, RAK12500 GPS |
| Bootloader | 0.9.2-OTAFIX2.3-BP1.4 |
| Radio | 910.525 MHz, 62.5 kHz, SF7, CR5, tx 22 (1 W out) |
| Busy-mesh tuning | `txdelay` 1.5, `direct.txdelay` 1, `rxdelay` 3, `agc.reset.interval` 4, `multi.acks` 1, from [Austin Mesh's table](https://www.austinmesh.org/join/meshcore-setup/) for 10 to 14 neighbors (this board hears 8, on a busy channel) |
| Public key | `A57EA7EF…9E89E1` |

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
