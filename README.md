# Actua

**One hub for every actuator.**

Actua is an open-source actuator controller: a closed-loop stepper driver, adjustable servo power and a CAN bus on one hand-solderable board. Put one on each mechanism and daisy-chain them.

A competition robot can have a dozen mechanisms, and each one wants a motor, a driver, an encoder and a way to talk to the rest of the robot. Actua puts all of that on one board, so each mechanism gets one board and one two-wire bus.

The board is the Universal Joint PCB from [SixEyes](https://github.com/studiosanka/sixeyes), where four of them drive the arm. Actua is that same board (v1.3), documented and offered on its own.

| Front | Back |
|:-:|:-:|
| <img src="docs/images/joint-board-top-iso.png" alt="The board front on a NEMA 17 motor" width="100%"> | <img src="docs/images/joint-board-bottom-iso.png" alt="The board back on a NEMA 17 motor" width="100%"> |

*3D renders of the board on a NEMA 17 motor (the motor is drawn transparent). The Super Mini and TMC2209 modules are not shown in their sockets.*

<img src="docs/images/actua-six-jobs.webp" alt="A board in its case on a NEMA 17, with power, CAN and servo wires" width="620">

*Render: a board in the optional 3D-printable case on a NEMA 17, with power and CAN in, and servo outputs.*

## What it does

| | |
|---|---|
| **One power input** | 12–24 V DC in. Every other rail is made on the board. Keep the input at or below about 26 V, and fit a fuse: there is no reverse-polarity protection. |
| **Closed-loop stepper** | One NEMA 17, a TMC2209 driver module and an AS5600 magnetic encoder on the back of the board. |
| **Three servo outputs** | Their own adjustable supply from an XL4016 buck converter, set by two resistors (6.42 V as built). |
| **Daisy-chain CAN** | MCP2562 transceiver, in and out screw terminals, 120 Ω termination on the two end boards only. |
| **Bluetooth per board** | ESP32-C6 Super Mini, plugged into sockets so it can be reflashed or replaced. |
| **Hand-solderable** | Through-hole parts and socketed modules. The one exception is a large inductor with big pads. |
| **Or just a buck converter** | Leave off the control parts and use it as an adjustable buck converter board. |

<img src="docs/images/actua-board-chain.webp" alt="Three boards daisy-chained over CAN, the last driving three servos" width="760">

*Render: boards daisy-chained on one two-wire bus. Two drive steppers; the last drives three servos.*

<img src="docs/images/actua-buck.webp" alt="A board used only as a buck converter" width="380">

*Render: a board used only as an adjustable buck converter.*

Size: 52 × 60 mm. Parts from LCSC, boards from JLCPCB.

## Status

Only what has been seen working is marked done. Everything else says so.

| Part | Status |
|---|---|
| Board built | ✅ Built and powered |
| Stepper drive | ✅ Steppers play a tune from the board |
| CAN daisy chain | ✅ Tested on the bench with 12 V and 24 V inputs. Chains longer than four boards not tried |
| Bluetooth control | ✅ Tested on the bench with 12 V and 24 V inputs |
| Closed-loop stepper control | ✅ Tested on the bench with 12 V and 24 V inputs |
| Adjustable servo supply | ✅ Tested on the bench with 12 V and 24 V inputs. Output range beyond what is tested is TBC |
| Buck converter on its own | ✅ Tested with 12 V and 24 V inputs. The output range is a recommendation, not a measured limit |
| Current limit per board | ⬜ TBC: depends on the driver module and cooling, not measured on this board |
| Standalone documentation | 🚧 Draft: adapted from the SixEyes guides, so photos and prices are from a SixEyes build |

## Build one

1. [Order the parts](docs/01-order-the-parts.md): PCB from JLCPCB, parts from LCSC. Order-ready bills of materials for 1, 5 and 20 boards are in [`hardware/pcb/bom/`](hardware/pcb/bom/).
2. [Build the board](docs/02-build-the-board.md)
3. [Flash the firmware](docs/03-flash-the-firmware.md)

You also need a TMC2209 module (BIGTREETECH V1.2 or MKS V2.0 only), an ESP32-C6 Super Mini, an AS5600 module, a regulated 12–24 V supply and a NEMA 17 motor.

## What is in this repository

| Folder | What is in it |
|---|---|
| [`hardware/`](hardware/) | KiCad project, libraries, manufacturing files, schematic PDF and bills of materials |
| [`firmware/actua_core/`](firmware/actua_core/) | The Actua firmware: stepper, servo and ESC outputs, safety, USB serial protocol, and a browser page to control, graph and flash a board (PlatformIO) |
| [`firmware/joint_node/`](firmware/joint_node/) | The earlier SixEyes arm firmware (base, shoulder and elbow roles). Builds, but is not run on hardware |
| [`hardware/case/`](hardware/case/) | A two-piece 3D-printable case: the print files (STL) and the scripts that generate them |
| [`docs/`](docs/) | Build guides and the [PCB design reference](docs/reference/v1.3_PCB_Design_Reference.md) |

## Known limits

- `actua_core` is the firmware to start with. It has been run on real boards over USB with a stepper and a servo; the ESC modes, the BOOT-button stop, closed loop with the encoder, CAN and Bluetooth are not tested or not written yet (see its [handoff](firmware/actua_core/HANDOFF.md)).
- `joint_node` is still named for the SixEyes arm (base, shoulder and elbow roles).
- The `joint_node` firmware in this repository documents its Bluetooth link, stop button and saved motions as written but not yet run on real hardware (see the [firmware README](firmware/joint_node/docs/README.md)). Some bench results in the status table (CAN, Bluetooth, closed loop) were obtained with separate test firmware that is not in this repository.
- The encoder is meant to read a magnet on the rear shaft of an ordinary single-shaft NEMA 17. This is not yet checked on a real motor.
- The BOOT button is a software stop. A real emergency stop must be a switch or a plug in the power lead.

## Licence

| | Licence |
|---|---|
| Firmware and software | [Apache 2.0](LICENSE) |
| Hardware designs | [CERN-OHL-S-2.0](hardware/LICENSE) |
| Documentation | [CC BY 4.0](docs/LICENSE) |

## AI assistance

The firmware, software and documentation in this repository were developed with AI assistance from
[Claude](https://www.anthropic.com/claude) (Anthropic) and [GitHub Copilot](https://github.com/features/copilot).
The designs, decisions and review are by the Studio Sanka team.

## Credits

| Role | Contributor |
|---|---|
| Project Lead, PCB design and firmware | Vincent Santosa ([@markantosa](https://github.com/markantosa)) |

Actua is a [Studio Sanka](https://github.com/studiosanka) project (SK-02).
