# Admin stops working after a power loss

Status as of 2026-12-13 (firmware v1.19.0-a292187, checked over USB).

## What was measured on the board

| Check | Result |
|---|---|
| Identity (public + private key) | unchanged from the 2026-11-27 backup |
| Radio settings, name, region | unchanged |
| Clock | correct (within 1 min) |
| Radio | healthy: 227 packets received in 15 min, 0 error flags |
| **ACL (saved admins)** | **empty** - both admin keys from the backup were gone |
| `get pwrmgt.support` | `unsupported` |

Both admin keys were put back with `setperm <key> 3` and **survived a clean `reboot`**.
So a normal restart keeps the admin list; an unclean power loss is what loses it.

## Why an empty ACL means "no admin"

`handleLoginReq()` in `examples/simple_repeater/MyMesh.cpp`:

- A login with a **blank password** is accepted as admin only if the sender's key is in the ACL.
- If it is not, the blank password is compared with the passwords. The guest password is
  blank on this node, so the login succeeds **as guest** - connected, but no admin rights.
- A login with the **actual admin password** still works with an empty ACL and re-adds the key.

## Why the ACL gets lost (inferred from source, not yet reproduced)

`ClientACL::save()` on nRF52 deletes `/s_contacts` and then writes it again
(`openWrite()` in `src/helpers/ClientACL.cpp`). It runs 5 s after every admin login or `setperm`.
If the supply collapses between the delete and the finished write, the file is gone and the
node boots with no admins. Prefs and identity are rewritten far less often, which fits them surviving.

## Why it needs a battery unplug to restart

The stock RAK3401 build does not define `NRF52_POWER_MANAGEMENT` (confirmed by
`pwrmgt: unsupported`). There is no low-battery shutdown and no boot-voltage lockout, although
`variants/rak3401/variant.h` already carries the thresholds (3300 mV lockout, LPCOMP wake).
A draining battery therefore ends in brown-out; each boot attempt fires a 1 W advert
(battery sags ~0.2 V even when healthy), and the board stays stuck until power is fully removed.

## Fixes

1. **Now:** admins restored. After any outage run `tools/rak.py diagnose`; re-add with `setperm` if empty.
2. **Without USB:** log in from the app with the admin password instead of a blank one.
   Forgotten? Set a new one over USB: `tools/rak.py cli password <new>`.
3. **Patched firmware (flashed 2026-12-13):** v1.19.0 built with `-D NRF52_POWER_MANAGEMENT` and an
   admin-list save that writes a temp file and renames it into place (`firmware/patches/`).
   Verified on the board: `pwrmgt.support` = supported, admins survive a save + reboot.
   **Not yet verified:** a real battery drain and recovery, and a power cut during a save.
   The boot lockout only acts at boot; nothing shuts the node down while it runs on a sagging battery.
4. **Upstream:** the delete-then-write save is worth reporting to meshcore-dev/MeshCore.

## To confirm the ACL-loss mechanism

After the next real power loss, before touching anything: `tools/rak.py diagnose`.
An empty ACL with identity and prefs intact confirms it.
