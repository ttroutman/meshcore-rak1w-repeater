# The firmware patch

[One patch](../firmware/patches/0001-rak3401-power-mgmt-atomic-acl-gps-resync.patch) on top of
[MeshCore](https://github.com/meshcore-dev/MeshCore) v1.19.0, with three changes.

## 1. Battery check at startup

**Source:** MeshCore's own code, written by [entr0p1](https://github.com/entr0p1)
([#1413](https://github.com/meshcore-dev/MeshCore/pull/1413)) and brought to the RAK3401 by
[samschlegel](https://github.com/samschlegel) ([#1984](https://github.com/meshcore-dev/MeshCore/pull/1984)).
MeshCore has left it out of its builds since v1.18.0
([#2377](https://github.com/meshcore-dev/MeshCore/pull/2377)), because a fixed 3.3 V cutoff keeps
LiFePO4, LTO and sodium-ion nodes from starting. The patch adds the build flag that turns it back on,
`-D NRF52_POWER_MANAGEMENT`.
[MeshCore's documentation](https://github.com/meshcore-dev/MeshCore/blob/repeater-v1.19.0/docs/nrf52_power_management.md)
covers the design.

At every start:

1. On USB power, or with the battery at 3.30 V or above, the board starts normally.
2. Below 3.30 V it turns off the radio amplifier and the plug-in modules, then puts the chip in its
   lowest-power state. Nothing is transmitted.
3. The chip wakes when the battery rises past roughly 3.1 to 3.6 V, or when USB is plugged in. Waking
   is a restart, so it goes back to step 1.

Readings under 1 V are ignored, so a board with no battery still starts.

| Setting in `variants/rak3401/variant.h` | Value | Meaning |
|---|---|---|
| `PWRMGT_VOLTAGE_BOOTLOCK` | `3300` | Lowest battery voltage to start on, in mV |
| `PWRMGT_LPCOMP_AIN` | `3` | Battery sense pin (AIN3, P0.05) |
| `PWRMGT_LPCOMP_REFSEL` | `4` | Wake level: 5/8 of the chip's supply voltage |

Changing a value means rebuilding. MeshCore plans to make the cutoff a normal setting
([#2088](https://github.com/meshcore-dev/MeshCore/pull/2088)). If that ships, this change can probably be dropped.

```sh
tools/rak.py cli get pwrmgt.support      # "supported" means the check is built in
tools/rak.py cli get pwrmgt.source       # battery or external
tools/rak.py cli get pwrmgt.bootmv       # battery voltage at the last start
tools/rak.py cli get pwrmgt.bootreason   # why it last restarted and shut down
```

### Does it work?

On a bench supply, yes. On a real battery, the only report found for this hardware says no.

| Test | Battery check | Result |
|---|---|---|
| RAK3401, bench supply ([samschlegel](https://github.com/meshcore-dev/MeshCore/pull/1984)) | on | Switched off below 3.3 V, restarted when the voltage came back |
| RAK4631, bench supply, v1.18.0 ([petkorazzi](https://github.com/meshcore-dev/MeshCore/issues/3883#issuecomment-7085584327)) | on | Restarted by itself |
| RAK3401 1 W, Li-ion, v1.17.1 ([Mitch1200](https://github.com/meshcore-dev/MeshCore/issues/3883)) | on | Still dead at 3.92 V, needed RESET |
| RAK3401 1 W, Li-ion, v1.18.0 ([Mitch1200](https://github.com/meshcore-dev/MeshCore/issues/3883)) | off | Still dead at 4.02 V, needed RESET |
| This board, v1.19.0 with this patch | on | Runs and reports correctly on USB. Not yet drained on battery |

The likely reason is that low voltage [often locks the chip up](https://github.com/meshcore-dev/MeshCore/issues/1629#issuecomment-3920223790)
instead of restarting it, and a startup check can't help a chip that never restarts. v1.18.0 also
[loosened the wake-up setting](https://github.com/meshcore-dev/MeshCore/pull/3002) to make recovery more
likely, so v1.19.0 may do better than v1.17.1 did.

To settle it for this board, let the battery run flat, recharge it without touching the board, then
read `pwrmgt.bootreason`. `Reset: Wake from LPCOMP; Shutdown: Boot Protection` means the fix worked.

Two pieces are still missing from this build:

- **Switching off while running,** before the voltage gets low enough to lock the chip up. MeshCore has the
  shutdown code, but nothing calls it. [weebl2000](https://github.com/weebl2000) wrote the missing check in
  [#2019](https://github.com/meshcore-dev/MeshCore/pull/2019), which was closed without being merged.
- **A watchdog** that restarts a locked-up chip after 30 seconds, so the startup check can run.
  [liamcottle](https://github.com/liamcottle) added it to MeshCore on 2026-12-07
  ([#4033](https://github.com/meshcore-dev/MeshCore/pull/4033)), four days after v1.19.0.
  [What it does and when to expect it](../README.md#coming-next-the-watchdog).

The [prompt in the README](../README.md#prompt-for-newer-versions) adds both when it builds a newer version.

## 2. Admin list save

**Source:** written for this repo. The same approach is proposed to MeshCore in three open pull requests:
[#2386](https://github.com/meshcore-dev/MeshCore/pull/2386) by [winnieXY](https://github.com/winnieXY),
[#3254](https://github.com/meshcore-dev/MeshCore/pull/3254) by [benallfree](https://github.com/benallfree) and
[#3763](https://github.com/meshcore-dev/MeshCore/pull/3763) by [marcelverdult](https://github.com/marcelverdult).
Once one of them ships, this change can be dropped.

Stock firmware deletes the admin list and then writes the new one, so losing power in between loses every
admin. The patch writes the new list to `/s_contacts.tmp` and renames it into place, so there is always
one complete copy. [How the loss showed up on this board](admin-after-power-loss.md).

## 3. GPS clock

**Source:** one line added to the RAK12500 GPS code by [fdlamotte](https://github.com/fdlamotte)
([#3753](https://github.com/meshcore-dev/MeshCore/pull/3753),
[#3843](https://github.com/meshcore-dev/MeshCore/pull/3843)).

Stock firmware sets the clock from this GPS once, at the first fix after a start. The patch sets it again
at every periodic fix.

```sh
tools/rak.py cli gps               # state, fix status, mode
tools/rak.py cli gps fix           # last fix and its age
tools/rak.py cli gps period 6h     # time between fixes (0 = continuous)
tools/rak.py cli gps once -s       # get a fix now and set the clock
```

Adverts carry the last GPS position with `gps advert share` (0,0 until the first fix after a start), or the
stored `lat`/`lon` with `gps advert prefs`. `gps setloc` copies the current GPS position into the stored one.
Indoors the receiver usually gets no fix, so neither position nor time is set.
