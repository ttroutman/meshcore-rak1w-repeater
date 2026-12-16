# meshcore-rak1w-repeater

**Problem:** when the battery runs low, a RAK3401 1 W [MeshCore](https://github.com/meshcore-dev/MeshCore)
repeater gets stuck restarting. Each start sends a 1 W advert, which pulls the battery down and restarts
the board again. The loop drains what is left and can erase the saved admin list.

**Fix:** this patched firmware checks the battery at every start, before it turns the radio on. Below 3.3 V
it switches the board off instead. The board starts again by itself once the battery has recharged or USB
is plugged in.

The check is MeshCore's own code, which stock firmware has left out since v1.18.0.
[The patch](firmware/patches/0001-rak3401-power-mgmt-atomic-acl-gps-resync.patch) turns it back on for v1.19.0.
It also protects the admin list from a power cut during a save, and sets the clock at every periodic
GPS fix. [How each part works and where it comes from](docs/firmware-patch.md).

## What it does not fix

- **Running the battery flat.** The check only happens at startup. A running repeater keeps going until
  the battery gives out. `tools/rak.py cli powersaving on` makes it last longer.
- **A frozen chip.** Low voltage sometimes freezes the chip instead of restarting it. The check never
  runs, and the board needs a reset. This has been
  [reported on the same hardware](https://github.com/meshcore-dev/MeshCore/issues/3883) with the check on.
  MeshCore's [new watchdog](#coming-next-the-watchdog) is meant to solve this.
- **Other battery types.** Use Li-ion or LiPo only. LiFePO4, LTO and sodium-ion spend much of their
  charge below 3.3 V, so the board would refuse to start.

**Status:** flashed to this board on 2026-12-13. Not yet tested through a full drain and recharge.

## Coming next: the watchdog

A watchdog is a timer inside the chip that restarts the board if the firmware stops responding.
[liamcottle](https://github.com/liamcottle) added one to MeshCore
([#4033](https://github.com/meshcore-dev/MeshCore/pull/4033)), set to 30 seconds and on by default for this
board. A frozen chip would then restart by itself, and this repo's battery check would switch the board off
until the battery has recharged.

- **Which version:** not in v1.19.0, so not in this build. It was merged on 2026-12-07, four days after that
  release, and should be in the next one. MeshCore hasn't announced a number or date. Going by past releases,
  expect v1.20.0 around January or February 2027.
- **Not proven yet:** the pull request doesn't mention a low-battery test. It also stops counting while the chip
  sleeps, so it can miss some freezes. [weebl2000](https://github.com/weebl2000) has proposed a fix
  ([#4049](https://github.com/meshcore-dev/MeshCore/pull/4049)) that isn't merged yet.

## Build and flash

Once:

```sh
brew install uv                              # runs tools/rak.py and installs the two below
uv tool install --python 3.12 platformio     # builds the firmware
uv tool install adafruit-nrfutil             # flashes it
```

Each time, **with the antenna attached**:

```sh
firmware/build.sh
tools/rak.py snapshot                        # back up the settings
tools/rak.py ports                           # shows the RAK3401's port
stty -f <port> 1200; sleep 2                 # restarts the board into flashing mode
adafruit-nrfutil dfu serial -b 115200 --singlebank -p <port> \
  --package firmware/out/RAK_3401_repeater-repeater-v1.19.0-patched.zip
tools/rak.py clock-set                       # flashing resets the clock
```

For a newer MeshCore, run `firmware/build.sh repeater-v<version>`. It stops if the patch no longer fits.
[This prompt](#prompt-for-newer-versions) does the whole upgrade.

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
- **Board missing from `tools/rak.py ports`?** Unplug the battery. A discharged one blocks USB.
- **GPS goes in slot A only.** B, C and D share pins with the 1 W radio.
- **`backups/` holds the node's private key.** Never commit or share it.

| This board | |
|---|---|
| Hardware | RAK3401 core, RAK13302 1 W LoRa, RAK19007 base, RAK12500 GPS |
| Bootloader | 0.9.2-OTAFIX2.3-BP1.4 |
| Radio | 910.525 MHz, 62.5 kHz, SF7, CR5, tx 22 (1 W out) |
| Public key | `A57EA7EF…9E89E1` |

## Prompt for newer versions

Open this folder in Claude Code and paste this when MeshCore has a new release. It carries the patches over
and adds the low-battery protection that is still missing here.

```text
Build the newest MeshCore repeater firmware for my RAK3401 1 W board, with this repo's patches and full
low-battery protection. Read README.md and docs/firmware-patch.md first.

1. Find the newest repeater-v* release of https://github.com/meshcore-dev/MeshCore. Read its
   docs/nrf52_power_management.md and what changed in power management since the version this repo uses.

2. Make sure the firmware does everything below. Where the release already does it, use MeshCore's version
   and drop our patch. Where it doesn't, port or write the smallest patch that does.
   - Startup check: on battery below 3.3 V, switch off before the radio turns on. Wake on recharge or USB.
   - Shutoff while running: on battery, read the voltage every 30 seconds. After 3 readings in a row below
     3.2 V, call shutdownPeripherals() so the radio and GPS sleep too, then
     initiateShutdown(SHUTDOWN_REASON_LOW_VOLTAGE). Start from checkRuntimeVoltage() in MeshCore PR #2019.
   - Watchdog: a frozen chip restarts by itself (MeshCore PR #4033), including when it freezes while asleep
     (PR #4049). If you add a loop() to the board class, call the parent's loop() in it, or the watchdog will
     restart the board every 30 seconds.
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
- **Admin list:** written for this repo. The same approach is proposed to MeshCore by
  [winnieXY](https://github.com/winnieXY) ([#2386](https://github.com/meshcore-dev/MeshCore/pull/2386)),
  [benallfree](https://github.com/benallfree) ([#3254](https://github.com/meshcore-dev/MeshCore/pull/3254)) and
  [marcelverdult](https://github.com/marcelverdult) ([#3763](https://github.com/meshcore-dev/MeshCore/pull/3763)).
- **GPS clock:** one line added to the GPS code by [fdlamotte](https://github.com/fdlamotte)
  ([#3753](https://github.com/meshcore-dev/MeshCore/pull/3753),
  [#3843](https://github.com/meshcore-dev/MeshCore/pull/3843)).
