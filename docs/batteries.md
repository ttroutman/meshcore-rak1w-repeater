# Batteries

Use one Li-ion or LiPo cell that can deliver 1.5 A, in the cold too. That's what a 1 W transmission takes, and it pulls
the voltage down by about 0.2 V. A protection circuit has to pass 1.5 A too. "18650" is a size, so check the chemistry.

| Battery | Use it? | Why |
|---|---|---|
| Li-ion or LiPo | Yes | Switching off at 3.2 V leaves about 8% of a [Panasonic NCR18650B](https://e2e.ti.com/cfs-file/__key/communityserver-discussions-components-files/196/Panasonic-NCR18650B-datasheet.pdf), 6% more than stopping at 2.9 V |
| LiFePO4 | No | Too low to start with [a third of its charge left](https://www.ti.com/lit/an/slua565/slua565.pdf) |
| LTO | No | [Full at 2.8 V](https://cdn.shopify.com/s/files/1/0592/3694/2029/files/HKD-2.4V_40A.pdf), so it never starts |
| Sodium-ion | No | [This cell](https://cdn.shopify.com/s/files/1/0592/3694/2029/files/HKD_18650-1300mAh-20C.pdf) is 3.0 V nominal, below the 3.3 V it takes to start |

**Charger:** the [RAK19007](https://docs.rakwireless.com/product-categories/wisblock/rak19007/datasheet/) charges to
4.2 V, whatever limits the firmware has. LiFePO4 takes 3.6 V, LTO 2.8 V and that sodium-ion cell 4.0 V.

**Solar:** the RAK19007's solar connector charges the battery but doesn't count as USB power. A board that has switched
off waits for the battery to reach the wake level.

**RAK13302:** with the battery out, USB still runs the chip for flashing and settings. The amplifier needs the battery on
a [VC](https://docs.rakwireless.com/product-categories/wisblock/rak13302/datasheet/) with the jumper on IN_5V or a
[VD](https://docs.rakwireless.com/product-categories/wisblock/rak13302/datasheet-vd/) labelled 001. On EX_5V or 002 it
needs 5 V on the RAK13302's own connector.

## Changing the limits

The board starts at 3.30 V and switches off below 3.20 V, so at 3.25 V a running one keeps going and a restarted one
stays off. On USB power neither applies. In `variants/rak3401/variant.h`, keep this order, lowest first:
`PWRMGT_VOLTAGE_RUNTIME`, `PWRMGT_VOLTAGE_BOOTLOCK`, then the wake level, `PWRMGT_LPCOMP_REFSEL`. `12` wakes at about
2.8 to 3.2 V, `4` (used here) at 3.1 to 3.6 V, `13` at 3.4 to 3.9 V. On a bench supply, a RAK4631
[woke at about 3.28 V](https://github.com/meshcore-dev/MeshCore/pull/2088#issuecomment-4895124876).
