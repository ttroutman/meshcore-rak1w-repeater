# Admin stops working after a power loss

Found on this board on 2026-12-13, running stock MeshCore v1.19.0 (a292187), checked over USB.
The [patched firmware](firmware-patch.md) is meant to prevent it.

## What was measured on the board

| Check | Result |
|---|---|
| Identity (public + private key) | unchanged from the 2026-11-27 backup |
| Radio settings, name, region | unchanged |
| Clock | correct (within 1 min) |
| Radio | healthy: 227 packets received in 15 min, 0 error flags |
| **ACL (saved admins)** | **empty** - both admin keys from the backup were gone |

Both admin keys were put back with `setperm <key> 3` and **survived a clean `reboot`**.
So a normal restart keeps the admin list; an unclean power loss is what loses it.

## Why an empty ACL means "no admin"

`handleLoginReq()` in `examples/simple_repeater/MyMesh.cpp`:

- A login with a **blank password** is accepted as admin only if the sender's key is in the ACL.
- If it is not, the blank password is compared with the passwords. The guest password is
  blank on this node, so the login succeeds **as guest** - connected, but no admin rights.
- A login with the **actual admin password** still works with an empty ACL and re-adds the key.

## Why the ACL gets lost (from the source code, not reproduced)

`ClientACL::save()` on nRF52 deletes `/s_contacts` and then writes it again (`openWrite()` in
[`ClientACL.cpp`](https://github.com/meshcore-dev/MeshCore/blob/repeater-v1.19.0/src/helpers/ClientACL.cpp)).
It runs 5 s after every admin login or `setperm`. If the power fails between the delete and the finished
write, the file is gone and the node boots with no admins. Prefs and identity are rewritten far less often,
which fits them surviving.

Others have found the same problem. These open MeshCore pull requests fix it the same way as the patch here:
[#2386](https://github.com/meshcore-dev/MeshCore/pull/2386) by [winnieXY](https://github.com/winnieXY),
[#3254](https://github.com/meshcore-dev/MeshCore/pull/3254) by [benallfree](https://github.com/benallfree) and
[#3763](https://github.com/meshcore-dev/MeshCore/pull/3763) by [marcelverdult](https://github.com/marcelverdult).

## Getting admin back

- **Over USB:** re-add each key with `setperm`. [Steps in the README](../README.md#after-a-power-loss).
- **Without USB:** log in from the app with the admin password instead of a blank one.
  Forgotten? Set a new one over USB: `tools/rak.py cli password <new>`.

## Still open

The patched firmware was flashed on 2026-12-13. Admins survive a save and a reboot. On 2026-12-16 both were still
there after the battery had run down and the startup check had switched the board off. A power cut during a save
has not been tested.

After the next real power loss, run `tools/rak.py diagnose` before touching anything. If the ACL is empty
even with the patch, the cause is something other than an interrupted save.
