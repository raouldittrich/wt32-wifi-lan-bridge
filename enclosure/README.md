# Enclosure

Slim inline enclosure for the WT32-ETH01 and an LM2596 step-down module. DC input at the rear, RJ45 and DC output at the front.

> **Status:** checked for collisions in CAD, not yet confirmed with a complete print. Print `fit_test` first.

## Files

| File | Content |
|---|---|
| `base` | Base, 127.8 × 31.8 × 35.5 mm |
| `lid` | Lid, already oriented for printing |
| `stopper` | Plate that supports the board when the LAN cable is plugged in |
| `fit_test` | Small test piece: LM2596 standoffs and DC jack hole |
| `enclosure.py` | Parametric source ([CadQuery](https://github.com/CadQuery/cadquery)), creates all STL and STEP files |

## Printing

PETG, 0.2 mm layers, 3 walls, 15 % infill, no supports. Print the base floor-down and the lid with the lettering facing down.

## Generating the files

    pip install cadquery
    python enclosure.py          # 8.2 mm jack hole (7.8 mm thread)
    python enclosure.py 12.2     # other hole diameter

| Parameter | Meaning |
|---|---|
| `DC_HOLE` | Hole diameter for the DC jacks |
| `OUT_Z`, `IN_Z` | Height of the jack centre, front / rear |
| `WT_LEN`, `WT_W`, `RJ_OVER` | WT32-ETH01 board length, width and RJ45 overhang |
| `WT_UNDER` | Space below the board for the DC jack and pin headers |
| `RJ_W` | Width of the RJ45 opening |
| `LM_L`, `LM_W`, `LM_X` | LM2596 board size and position |
| `LM_HOLES` | Hole centres measured from corner OUT+: x towards IN, y towards OUT- |
| `LM_PILOT`, `LM_UP` | Pilot hole for M2.5 (2.1 mm), standoff height (6 mm) |
| `CHAMFER` | Chamfer on the outer edges (0.4 mm) |
| `L`, `W`, `H` | Interior dimensions |

## Component dimensions

| Component | Dimension | Value | Source |
|---|---|---|---|
| WT32-ETH01 | Board, length × width | 58.3 × 26 mm | measured |
| | Height | 17 mm | measured |
| | RJ45 overhang beyond the board | 4.5 mm | measured |
| | Total length including RJ45 | 62.8 mm | calculated |
| | Pin headers pointing down | up to 11.5 mm | assumed |
| RJ45 jack | Width | 16 mm | assumed |
| LM2596 module | Board | 43.5 × 21 mm | measured |
| | Height at the tallest point | 14 mm | measured |
| | Mounting holes | 2 × 3 mm | measured |
| | Hole centres from corner OUT+ | 5.9 / 18.4 mm and 37.7 / 1.8 mm | from photo, ± 0.4 mm |
| DC jack 5.5 × 2.1 mm | Thread | 7.8 mm | measured |
| | Nut | 10 mm | measured |
| | Depth behind the panel | 10 mm | measured |

Modules from other sellers may differ. Measure yours before printing.

## Assembly

1. Solder wires to both DC jacks, insert them from the outside, thread the nut over the wires and tighten it.
2. Solder wires to the LM2596 and **set it to 5.0 V**.
3. Place the LM2596 on the standoffs with the OUT side facing the ESP32. Fix it with two M2.5 × 6–8 mm screws (head 4.5 mm or smaller, the coil is close). They cut their own thread, so tighten gently.
4. Route the DC wires to the front jack along the floor, through the opening in `stopper`.
5. Solder 5V and GND to the WT32-ETH01. Capacitors up to 8 mm diameter fit lying down between the pin rows; insulate their leads. **Cover the underside of the board below the RJ45 jack with Kapton tape**, because the DC output jack sits right beneath it.
6. Insert the board from above and slide it forward against the two stops. The RJ45 jack is then flush with the outside.
7. Push `stopper` into the front slot behind the board. The rear slot is a spare.
8. Hook in the lid at the front and close it at the rear with two M3 × 8–10 mm screws.

Keep wires away from the antenna end of the board and do not mount the box on metal.
