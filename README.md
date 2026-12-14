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

- enables `NRF52_POWER_MANAGEMENT` for the RAK3401 (boot refused below 3.3 V, wake on battery recovery or USB)
- saves the admin list to a temp file and renames it into place, instead of delete-then-write

```sh
firmware/build.sh                      # clone the tag, apply patches, build -> firmware/out/
tools/rak.py snapshot
stty -f /dev/cu.usbmodemXXXX 1200; sleep 2
adafruit-nrfutil dfu serial --package firmware/out/<zip> -p /dev/cu.usbmodemXXXX -b 115200 --singlebank
tools/rak.py clock-set                 # the clock resets on flash
```

Re-apply on every firmware upgrade until upstream carries both changes.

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
