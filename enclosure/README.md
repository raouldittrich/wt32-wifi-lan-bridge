# Enclosure

Slim inline enclosure for the WT32-ETH01 and an LM2596 step-down module. DC input at the rear, RJ45 and DC output at the front.



## Files

| File           | Content                                                                                              |
| -------------- | ---------------------------------------------------------------------------------------------------- |
| `base`         | Base, 127.8 × 31.8 × 35.5 mm                                                                         |
| `lid`          | Lid, already oriented for printing                                                                   |
| `stopper`      | Plate that supports the board when the LAN cable is plugged in                                       |
| `fit_test`     | Small test piece: LM2596 standoffs and DC jack hole                                                  |
| `enclosure.py` | Parametric source ([CadQuery](https://github.com/CadQuery/cadquery)), creates all STL and STEP files |

## Printing

PLA or PETG, 0.2 mm layers, 3 walls, 15 % infill, no supports. Print the base floor-down and the lid with the lettering facing down.



## Component dimensions

| Component            | Dimension                      | Value                           |     |
| -------------------- | ------------------------------ | ------------------------------- | --- |
| WT32-ETH01           | Board, length × width          | 58.3 × 26 mm                    |     |
|                      | Height                         | 17 mm                           |     |
|                      | RJ45 overhang beyond the board | 4.5 mm                          |     |
|                      | Total length including RJ45    | 62.8 mm                         |     |
|                      | Pin headers pointing down      | up to 11.5 mm                   |     |
| RJ45 jack            | Width                          | 16 mm                           |     |
| LM2596 module        | Board                          | 43.5 × 21 mm                    |     |
|                      | Height at the tallest point    | 14 mm                           |     |
|                      | Mounting holes                 | 2 × 3 mm                        |     |
|                      | Hole centres from corner OUT+  | 5.9 / 18.4 mm and 37.7 / 1.8 mm |     |
| DC jack 5.5 × 2.1 mm | Thread                         | 7.8 mm                          |     |
|                      | Nut                            | 10 mm                           |     |
|                      | Depth behind the panel         | 10 mm                           |     |

Modules from other sellers may differ. Measure yours before printing.

## Assembly

1. Solder wires to both DC jacks, insert them from the outside, add heat shrink tube over the wires, thread the nut over the wires and tighten it, apply heat to shrink the tube. Pay extra attention that the jack under the ESP32 is well insulated by the tube and does not touch it. Any short circuit with the 18V will fry it!  
2. Solder wires to the LM2596 and **set it to 5.0 V**.
3. Place the LM2596 on the standoffs with the OUT side facing the ESP32. Fix it with two M2.5 × 6–8 mm screws (head 4.5 mm or smaller, the coil is close). They cut their own thread, so tighten gently.
4. Route the DC wires to the front jack along the floor, through the opening in `stopper`.
5. Solder 5V and GND to the WT32-ETH01.  
6. Insert the board from above and slide it forward against the two stops. The RJ45 jack is then flush with the outside.
7. Push `stopper` into the front slot behind the board. The rear slot is a spare.
8. Hook in the lid at the front and close it at the rear with two M3 × 8–10 mm screws.

Keep wires away from the antenna end of the board and do not mount the box on metal.
