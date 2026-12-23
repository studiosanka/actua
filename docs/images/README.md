# Board pictures

3D renders and photos of the joint board v1.3. The build steps are in the [build guide](../02-build-the-board.md).

## On a NEMA 17 motor (renders)

| Front | Back |
|:-:|:-:|
| <img src="joint-board-top-iso.png" alt="Joint board front on a NEMA 17 motor" width="300"><br>**Front.** The motor is drawn transparent. | <img src="joint-board-bottom-iso.png" alt="Joint board back on a NEMA 17 motor" width="300"><br>**Back.** The AS5600 encoder module and the two standoffs that carry the motor. |

The Super Mini and TMC2209 modules are not shown in their sockets.

## In the case (renders)

| | |
|:-:|:-:|
| <img src="actua-exploded.webp" alt="Exploded view of the board, case and motor" width="300"><br>**Exploded.** Cover, TMC2209 module, board, two standoffs, frame, motor. | <img src="actua-enclosure-iso.webp" alt="The case cover" width="300"><br>**The cover.** Window over the driver module, vents, logo. |
| <img src="actua-six-jobs.webp" alt="Board in its case on a motor with wires" width="300"><br>**On a motor,** with power, CAN and servo wires. | <img src="actua-board-chain.webp" alt="Three boards daisy-chained" width="300"><br>**Daisy-chained** over CAN, the last driving three servos. |
| <img src="actua-buck.webp" alt="Board used as a buck converter" width="300"><br>**As a buck converter** only. | |

These are renders. The case has not been printed yet (see the [case README](../../hardware/case/README.md)).

## The bare board

| Front | Back |
|:-:|:-:|
| <img src="bare-pcb-top.png" alt="The bare board, front (3D render)" width="300"><br>**Front (render).** The silkscreen marks the power terminals (⊖ and ⊕), the CAN terminals (H and L), the module sockets and every part name. | <img src="bare-pcb-bottom.png" alt="The bare board, back (3D render)" width="300"><br>**Back (render).** The outlined square is where the AS5600 module goes. The edges are marked +24V, GND, CANH, CANL and the three servo outputs (PWM, 6.5V, GND). |
| <img src="assembly/bare-pcb-front-photo.jpg" alt="Bare PCB, front, photo" width="300"><br>**Front** of a real bare board. | <img src="assembly/bare-pcb-back-photo.jpg" alt="Bare PCB, back, photo" width="300"><br>**Back** of a real bare board. |
