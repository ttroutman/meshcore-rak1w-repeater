# Batteries

Use one Li-ion or LiPo cell. It's the only kind tried on the test board. Everything else here comes from the
source code and datasheets, and nobody has tested it.

| Battery | Startup check, 3.30 V | Running shutoff, 3.20 V | Wakes again? | Verdict |
|---|---|---|---|---|
| Li-ion or LiPo | Fine until it's nearly empty | Leaves about 8% of a [Panasonic NCR18650B](https://e2e.ti.com/cfs-file/__key/communityserver-discussions-components-files/196/Panasonic-NCR18650B-datasheet.pdf), about 6% more than stopping at 2.9 V | Should, once charging lifts it past the wake level | Yes |
| Same, but small, old or cold | Can refuse a battery that isn't empty | Can trip early, or miss a dip that crashes the board | May start, sag and switch off again, over and over | Get a better one |
| Same, with a protection circuit | As above | As above, unless the circuit cuts the power first | After a cut it's a cold start. Unknown how well that goes | Yes |
| LiFePO4 | Refuses with [about a third left](https://www.ti.com/lit/an/slua565/slua565.pdf) | Off with about a tenth left | Only when almost full | No |
| LTO, one cell | Never starts. [Full is 2.8 V](https://cdn.shopify.com/s/files/1/0592/3694/2029/files/HKD-2.4V_40A.pdf) | Never gets that far | No | No |
| Sodium-ion | Varies by cell. [This one](https://cdn.shopify.com/s/files/1/0592/3694/2029/files/HKD_18650-1300mAh-20C.pdf) is 3.0 V nominal, so it can refuse with plenty left | Same | Unknown | No |
| Any, with power on the USB port | Skipped | Skipped | Starts when USB power appears, however low the battery is | No protection while USB is live |

**The charger matters as much as the firmware.** The [RAK19007](https://docs.rakwireless.com/product-categories/wisblock/rak19007/datasheet/)
charges to 4.2 V and expects a 3.7 V cell. LiFePO4 wants 3.6 V, LTO 2.8 V and that sodium-ion cell 4.0 V. No
firmware setting changes that, so they need their own charger.

**1 W bursts are hard on a battery.** RAK lists 1 A at 5 V for a full-power transmission, so at least 1.5 A from a
battery at 3.3 V. Cold makes it worse: Panasonic's cell, full and at -20 °C, drops to about 3 V under a 3 A load.

**Solar isn't USB.** On the RAK19007's schematic, the solar connector feeds the charger but not the pin that detects
USB. A panel there has to raise the battery to the wake level. A panel on the USB port starts the board right away,
even on an empty battery.

## Which RAK13302?

It decides what feeds the amplifier. With the battery out, USB still runs the chip, so you can flash and change
settings, but don't judge the radio that way.

| Board | The amplifier runs from |
|---|---|
| [VC](https://docs.rakwireless.com/product-categories/wisblock/rak13302/datasheet/), jumper on IN_5V | The battery. RAK says it always needs one |
| VC, jumper on EX_5V | A 5 V supply on the RAK13302's own connector |
| [VD](https://docs.rakwireless.com/product-categories/wisblock/rak13302/datasheet-vd/), label says 001 | The battery |
| VD, label says 002 | A 5 V supply on the RAK13302's own connector |

## Changing the limits

They're in `variants/rak3401/variant.h`, and they have to stay in this order, lowest first:

1. `PWRMGT_VOLTAGE_RUNTIME`, the running shutoff.
2. `PWRMGT_VOLTAGE_BOOTLOCK`, the startup check.
3. The wake level, set by `PWRMGT_LPCOMP_REFSEL`. It's a fraction of the chip's supply, not a voltage, so it's
   approximate: `12` is about 2.8 to 3.2 V, `4` (used here) about 3.1 to 3.6 V, `13` about 3.4 to 3.9 V.

If the wake level lands under the startup check, the board wakes, fails the check and goes off again. The chip only
wakes while the battery is climbing through that level, so it could then stay off until you plug in USB. `4` can land
there: a RAK4631 on a bench supply [woke at about 3.28 V](https://github.com/meshcore-dev/MeshCore/pull/2088#issuecomment-4895124876).
