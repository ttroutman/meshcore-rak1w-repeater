# RAK3401 1W MeshCore repeater - project notes for Claude

Read `README.md` (flash, check, back to stock), `docs/firmware-patch.md` (what the patches do, what is untested,
Bluetooth updates, the prompt for newer versions), `docs/batteries.md` (limits, RAK13302 power) and
`docs/admin-after-power-loss.md` (recovery steps, this board's settings) first. For packets re-sent hours late, read
`docs/late-resends/README.md` (problem, fix, how to check) and `docs/late-resends/investigation.md` (cause, the
trigger lead, status of patch 0004, how to watch from the station).

- Talk to the board with `tools/rak.py` (`diagnose` is read-only and the right first step).
- The board transmits 1 W on every boot. Before `reboot`, flashing, or `advert`, confirm the
  antenna is attached (packets in `stats-packets` with a sane RSSI are good evidence).
- Run `tools/rak.py snapshot` before changing settings or flashing.
- `backups/` contains the node private key: never print it, commit it, or send it anywhere.
- No RAK3401 in `tools/rak.py ports` usually means a discharged battery is attached; ask the user to unplug it.
- MeshCore source for the running version: `git clone --depth 1 --branch repeater-v<ver> https://github.com/meshcore-dev/MeshCore.git`.
  Check `ver` on the board first; do not assume the version written here.
- `firmware/build.sh` resets `firmware/MeshCore` and overwrites the zip in `firmware/out/`: copy the known-good zip
  aside first. `firmware/tests/run.sh` runs the bench tests without touching either.
- This folder is iCloud-synced: reading files that are cloud-only (for example a copy of `.pio/libdeps`) can take minutes.
