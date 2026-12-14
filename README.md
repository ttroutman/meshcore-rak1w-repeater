# meshcore-rak1w-repeater

Operations project for the **RAK3401 1W MeshCore repeater**.

| | |
|---|---|
| Hardware | RAK3401 core + RAK13302 1 W LoRa + RAK19007 base + RAK12500 GPS (Slot A) |
| Firmware | MeshCore repeater v1.19.0 + this repo's patch (`firmware/patches/`), bootloader 0.9.2-OTAFIX2.3-BP1.4 |
| Radio | 910.525 MHz / 62.5 kHz / SF7 / CR5, tx 22 (1 W out) |
| Public key | `A57EA7EF…9E89E1` |
| USB serial | `/dev/cu.usbmodem*`, 115200 baud |

## Layout

```
tools/rak.py   serial helper: diagnose, snapshot, cli, clock-set, monitor
backups/       settings + PRIVATE KEY snapshots (mode 600, git-ignored)
logs/          diagnose-*.json and serial logs (git-ignored)
firmware/      build.sh + patches/ for the patched firmware (source and binaries git-ignored)
docs/          admin-after-power-loss.md - the open issue and what is known
```

## Everyday commands

```sh
tools/rak.py diagnose        # read-only health check, diffed against the oldest backup
tools/rak.py snapshot        # new full backup into backups/
tools/rak.py cli get acl     # any CLI command
tools/rak.py clock-set       # set clock from this Mac (forward only)
tools/rak.py monitor         # timestamped serial log into logs/
```

`rak.py` runs through `uv` (pulls pyserial on first run). Without uv:
`~/.local/share/uv/tools/adafruit-nrfutil/bin/python tools/rak.py ...`

## Patched firmware

Stock v1.19.0 plus one patch (`firmware/patches/`):

- enables `NRF52_POWER_MANAGEMENT` for the RAK3401 (boot refused below 3.3 V, wake on battery recovery or USB); see the next section
- saves the admin list to a temp file and renames it into place, instead of delete-then-write
- re-syncs the clock from GPS at every periodic GPS wake-up, not only at the first fix after boot

```sh
firmware/build.sh                      # clone the tag, apply patches, build -> firmware/out/
tools/rak.py snapshot
stty -f /dev/cu.usbmodemXXXX 1200; sleep 2
adafruit-nrfutil dfu serial --package firmware/out/<zip> -p /dev/cu.usbmodemXXXX -b 115200 --singlebank
tools/rak.py clock-set                 # the clock resets on flash
```

Re-apply on every firmware upgrade until upstream carries both changes.

## NRF52_POWER_MANAGEMENT in detail

`NRF52_POWER_MANAGEMENT` is a compile-time flag in MeshCore that adds battery protection for
nRF52 boards. The RAK3401 variant already contains the code and thresholds for it, but the
stock release builds do not set the flag, so a stock repeater reports
`get pwrmgt.support` = `unsupported`. The patch here adds `-D NRF52_POWER_MANAGEMENT` to
`variants/rak3401/platformio.ini`. Upstream reference: MeshCore `docs/nrf52_power_management.md`.

### The problem it addresses

Without it, the firmware never looks at battery voltage when deciding whether to run.
As the battery drains the nRF52 browns out. When the cell rebounds a little with the load gone,
the board boots again, and every boot sends a 1 W advert. That transmit pulls the weak battery
back down (about 0.2 V of sag even on a healthy cell), and the board browns out again.
The result is a boot loop that can leave the board hung until the battery is physically
unplugged, and repeated resets at marginal voltage are exactly when flash writes are at risk.

### What the flag turns on

| Feature | Behaviour |
|---|---|
| **Boot voltage lockout** | In `RAK3401Board::begin()`, before the radio front end is enabled and before any mesh activity, the firmware reads the battery. Below `PWRMGT_VOLTAGE_BOOTLOCK` it does not boot; it goes into protective shutdown. |
| **Protective shutdown** | The 1 W front end (SKY66122) and the switched 3V3 rail / 5 V boost are turned off, wake sources are armed, and the nRF52 enters SYSTEMOFF, its lowest-power state. Nothing transmits. |
| **Battery-recovery wake** | The nRF52 low-power comparator (LPCOMP) watches the battery sense pin and wakes the chip when the voltage rises back through the recovery threshold. Waking from SYSTEMOFF is a reset, so the board boots normally. |
| **USB wake** | VBUS detection is armed alongside LPCOMP, so plugging in USB wakes the board immediately. |
| **External-power bypass** | If USB power is present at boot, the lockout check is skipped, so the board always starts on the bench. |
| **Reset and shutdown reasons** | The reset reason and the last shutdown reason are captured very early in boot (before the SDK clears them) and exposed on the CLI. |

### Values for this board (`variants/rak3401/variant.h`)

| Setting | Value | Meaning |
|---|---|---|
| `PWRMGT_VOLTAGE_BOOTLOCK` | `3300` | Will not boot on battery below 3.30 V |
| `PWRMGT_LPCOMP_AIN` | `3` | AIN3 = P0.05, the battery sense pin |
| `PWRMGT_LPCOMP_REFSEL` | `4` | Wake reference 5/8 of VDD, roughly 3.13 to 3.44 V at the battery |

The lockout ignores readings under 1000 mV, so a glitched or floating ADC read (for example
USB with no battery fitted) does not trigger a false shutdown. The comparator uses 50 mV of
hysteresis and only reacts to a rising voltage.

### Boot sequence with the flag on

1. Reset. Reset reason and last shutdown reason are captured.
2. Board init. Radio front end pin is configured but held off.
3. USB power present? Skip the check and boot.
4. Battery at or above 3.30 V? Boot: enable the front end, start the radio, send the boot advert.
5. Battery below 3.30 V? Turn off the front end and peripheral rails, arm LPCOMP and VBUS wake,
   record `Boot Protection` as the shutdown reason, enter SYSTEMOFF.
6. Battery recharges past the wake threshold, or USB is plugged in: the chip resets and starts again at step 1.

### Checking it from the CLI

```sh
tools/rak.py cli get pwrmgt.support      # supported
tools/rak.py cli get pwrmgt.source       # battery | external
tools/rak.py cli get pwrmgt.bootmv       # battery voltage measured at boot, e.g. 3800 mV
tools/rak.py cli get pwrmgt.bootreason   # Reset: <reason>; Shutdown: <reason>
```

`bootreason` is the useful one after an outage. Reset reasons include `Cold Boot`,
`Soft Reset`, `Wake from LPCOMP`; shutdown reasons are `None`, `Low Voltage`,
`User Request`, `Boot Protection`. A line like
`Reset: Wake from LPCOMP; Shutdown: Boot Protection` means the lockout caught a low battery
and the board came back by itself once the battery recovered.

### What it does not do

- **No runtime monitoring.** This is upstream's "Phase 1": the voltage is checked at boot only.
  A running repeater still drains the battery down to brown-out; the gain is that it then
  stays quietly off until the battery recovers, instead of boot-looping. Runtime monitoring
  and staged shutdown are listed upstream as planned Phase 2.
- **It does not charge-manage or protect the cell itself.** A protected battery or a separate
  low-voltage cutoff is still worthwhile.
- **Thresholds are compile-time.** Changing 3300 mV or the wake reference means editing
  `variant.h` and rebuilding.
- **Not yet proven on this unit.** Verified here: the flag is active and the board boots and
  reports correctly on USB. A full drain-and-recover cycle on battery has not been observed yet.

## GPS position and time

With the RAK12500 in Slot A, `gps on` and `gps advert share`:

| | Stock v1.19.0 | With this repo's patch |
|---|---|---|
| Position in adverts | Taken from GPS after each fix. Before the first fix after boot the advert carries no position (0,0). | same |
| How often | At boot, then every `gps period` (set here to `6h`). The receiver stops between acquisitions. | same |
| Clock | Set from GPS once, at the first fix after boot. | Set at the first fix after boot and again at every periodic fix. |

```sh
tools/rak.py cli gps               # state, fix status, mode
tools/rak.py cli gps fix           # last fix and its age
tools/rak.py cli gps period 6h     # acquisition interval (0 = continuous)
tools/rak.py cli gps once -s       # fix now and sync the clock
```

The stored `lat`/`lon` settings are only used with `gps advert prefs`; `gps setloc` copies the
current GPS position into them. Indoors the receiver usually gets no fix, so neither position
nor time is set until the board can see the sky.

## After any power loss - 30-second check

1. `tools/rak.py diagnose` - look for `[BAD]` lines.
2. If the ACL is empty, restore the admins (keys are in the baseline backup):
   `tools/rak.py cli setperm <64-hex-pubkey> 3` for each, wait 6 s, `tools/rak.py cli get acl`.
3. If the identity changed: `tools/rak.py cli set prv.key <value from backup>`, then reboot.

## Rules for this board

- **Every boot transmits a 1 W advert.** Antenna on before power, reboot or flash.
- A **discharged battery blocks USB enumeration**. Nothing on `tools/rak.py ports`? Unplug the battery.
- GPS goes in **Slot A** only; B/C/D share pins with the 1 W radio.
- Flashing: `stty -f <port> 1200`, wait 2 s, then
  `adafruit-nrfutil dfu serial --package <zip> -p <port> -b 115200 --singlebank`.
  Take a `snapshot` first.
- `backups/` holds the node private key. Never commit or share it.
