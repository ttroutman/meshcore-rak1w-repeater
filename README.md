# meshcore-rak1w-repeater

**Problem:** when the battery runs low, a RAK3401 1 W [MeshCore](https://github.com/meshcore-dev/MeshCore) repeater
gets stuck restarting. Each start sends a 1 W advert, which pulls the battery down and restarts the board again. It can
also freeze until someone presses RESET, or lose its admins.

**Fix:** this build of MeshCore v1.19.0 switches the board off below 3.3 V at startup and below 3.2 V while running. It
starts again once the battery recharges or USB is plugged in. A watchdog restarts a frozen chip after 30 seconds.
The cost: about the last 6% of each charge.

**For:** a RAK3401 and RAK13302 on a RAK19007 base, running as a repeater on
[one Li-ion or LiPo cell](docs/batteries.md). Not for other boards, LiFePO4, LTO or sodium-ion. If yours is fine once
it's charged, it needs a bigger battery or panel, not this.

## Power saving

The processor sleeps between packets and the GPS receiver sleeps between daily fixes, while the radio keeps
listening. [Full setup and results](docs/power-saving.md).

## Does it work?

[Details](docs/firmware-patch.md#does-it-work):

| Part | Result |
|---|---|
| Startup check | Worked on the real battery: it switched the board off, and USB started it again |
| Restart after a recharge | Worked |
| Shutoff while running | Reacted correctly to a faked 3.0 V reading, final power-off skipped |
| Watchdog | Worked: frozen on purpose in two ways, restarted both times |
| Admin save | Admins survived saves, a reboot and a low-battery shutdown |
| [GPS clock](docs/firmware-patch.md#5-gps-clock) | Worked: within a second after 38 hours, despite missed fixes |
| Processor sleep | Ran 30 hours on USB without a restart, no slowdown measured |
| GPS sleep | Worked: slept, woke, set the clock. First fix 60 seconds after a start under open sky |
| [Left-alone fixes](docs/firmware-patch.md#8-fixes-for-a-node-left-alone-untested) | Flashed, starts. Untested |
| A real low-voltage freeze, a power cut during an admin save, how much power saving saves, a day of GPS sleep | Untested |

## Build and flash

Needs a Mac and a USB data cable. Once:

```sh
git clone https://github.com/ttroutman/meshcore-rak1w-repeater.git && cd meshcore-rak1w-repeater
brew install uv                              # runs tools/rak.py, installs the rest
uv tool install --python 3.12 platformio     # builds the firmware
uv tool install adafruit-nrfutil             # flashes it
```

**Attach the antenna first.** Then, each time:

```sh
tools/rak.py snapshot                        # settings and private key go to backups/, never share it
firmware/build.sh
tools/rak.py ports                           # shows <port>. If it's missing, unplug the battery
stty -f <port> 1200; sleep 2                 # flashing mode
adafruit-nrfutil dfu serial -b 115200 --singlebank -p <port> \
  --package firmware/out/RAK_3401_repeater-repeater-v1.19.0-patched.zip
tools/rak.py clock-set                       # flashing resets the clock
```

**Default admin password:** put yours in `firmware/admin-password.txt` before building
([why](docs/firmware-patch.md#8-fixes-for-a-node-left-alone-untested)).

**Check it:** `tools/rak.py cli get pwrmgt.support` says `supported`, and `tools/rak.py cli get acl` lists your admins.
`sync` in `tools/rak.py cli gps diag` counts GPS clock updates.

**Back to stock** (untested): with the antenna attached, open [MeshCore's flasher](https://flasher.meshcore.io/), pick
RAK WisMesh 1W Booster, then Repeater. Stock reads the same settings files. Don't use Erase, it wipes the node's
identity.

More: [Bluetooth update](docs/firmware-patch.md#ota-update-over-bluetooth-untested),
[newer MeshCore versions](docs/firmware-patch.md#prompt-for-newer-versions),
[recovery after a power loss](docs/admin-after-power-loss.md),
[packets re-sent hours late](docs/late-resends/README.md), [how each patch works](docs/firmware-patch.md).
`tools/rak.py --help` lists the rest.

## Credits

[MIT license](LICENSE). Built on MeshCore by Scott Powell and contributors
([MIT license](https://github.com/meshcore-dev/MeshCore/blob/main/license.txt)), with code or ideas from
[entr0p1](https://github.com/entr0p1), [samschlegel](https://github.com/samschlegel),
[weebl2000](https://github.com/weebl2000), [oltaco](https://github.com/oltaco),
[liamcottle](https://github.com/liamcottle), [winnieXY](https://github.com/winnieXY),
[benallfree](https://github.com/benallfree), [marcelverdult](https://github.com/marcelverdult),
[fdlamotte](https://github.com/fdlamotte), [akkerkid](https://github.com/akkerkid),
[MarkRose](https://github.com/MarkRose) and [Meshtastic](https://github.com/meshtastic/firmware) (GPS sleep).
