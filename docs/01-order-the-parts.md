# Order the parts
**Status: draft.** Adapted from the SixEyes guide, because OpenACTR is the same board. The screenshots are from a SixEyes order, and the prices come from the SixEyes price survey (October 2026), so treat them as rough estimates.

Three orders: the **PCB** from JLCPCB (step 1), the **electronic parts** from LCSC (step 2), then **the modules and wire** (step 3). Build as many boards as you have mechanisms: one board for each stepper.

## Step 1: order the PCB (JLCPCB)

The board is 52 x 60 mm. Order the number you need, plus a spare. JLCPCB sells a minimum of 5.

1. Go to [JLCPCB](https://jlcpcb.com) and start a new order.
2. Upload [`SXE-PCB-v1.3-FAB.zip`](../hardware/pcb/gerbers/SXE-PCB-v1.3-FAB.zip). Do not unzip it. The order page reads the board size from the files.
3. Set the options below. Leave everything else at the default.

| Setting | Value |
|---|---|
| Base material | FR-4 |
| Layers | 4 |
| Dimensions | 52 x 60 mm (read from the files) |
| Quantity | 5 |
| Delivery format | Single PCB |
| Thickness | 1.6 mm, default stackup |
| Colour | Green (any colour works) |
| Surface finish | HASL (with lead) |
| Impedance control | none |
| Smallest drill | 0.3 mm |

<img src="images/jlcpcb-order.png" alt="The JLCPCB order screen with the settings above" width="700">

*The JLCPCB order screen with these settings. The detected size is 60 x 52 mm, and the board price is shown on the right.*

4. Check the preview shows the board and the holes, then place the order.

**Expect to pay about US$8 (around S$10 to S$15) for 5 boards.** **Shipping costs more than the boards:** the SixEyes quote was about US$25 for UPS Express, so check the cheaper shipping options at checkout. JLCPCB prices change, so the order page is the real quote.

## Step 2: order the electronic parts (LCSC)

Resistors, capacitors, regulators, the CAN chip, the inductor, terminals, headers and the two standoffs. Download the list for how many boards you are building. Each file already has the **minimum order quantities** (MOQs) applied, so you can upload it as it is:

- [1 board](../hardware/pcb/bom/OpenACTR_v1.3_BOM_LCSC_1board.csv) · [5 boards](../hardware/pcb/bom/OpenACTR_v1.3_BOM_LCSC_5boards.csv) · [20 boards, for a club or class](../hardware/pcb/bom/OpenACTR_v1.3_BOM_LCSC_20boards.csv)

Many small parts are only sold in packs (50 resistors, 10 capacitors and so on), so one board costs a lot more than a fifth of five. The **Spare** column shows what you will have left over. These files are made from the SixEyes [`v1.3_BOM_LCSC.csv`](../hardware/pcb/bom/v1.3_BOM_LCSC.csv) and its checked MOQs, with the servo parts marked optional.

1. Make an account on [LCSC](https://www.lcsc.com).
2. Use the **BOM tool** on LCSC to upload the CSV. It matches the LCSC part numbers (the `C...` codes) and fills the cart.

<img src="images/lcsc-bom-upload.png" alt="The LCSC home page with the Upload a BOM button marked in red" width="700">

*The LCSC home page. Click **Upload a BOM** (the red square), next to the search box, and choose the CSV.*

3. **Check the BOM Mapping page** that opens after the upload (the red squares below):
   - **Row:** select the **first row of parts** (row 2, the `C55881` line), not the heading row above it.
   - **Column 1** is **LCSC Part Number** and **Column 2** is **Quantity**. LCSC fills these in for you, so just check them. The other columns do not matter.
   - Leave **Quantity Multiple** at **1**. The quantities already include the minimum order sizes.
   - Click **Create BOM**.

<img src="images/lcsc-bom-mapping.png" alt="The LCSC BOM Mapping page with the row, the two columns and the Create BOM button marked in red" width="700">

*The BOM Mapping page: row 2 selected, Column 1 = LCSC Part Number, Column 2 = Quantity, then Create BOM.*

4. **Another quantity?** Edit the Quantity column in the cart, or in the file before you upload it. Keep each line at or above its minimum, in whole multiples of it.
5. **Expect to pay** about **US$21 for one board, US$60 for five, US$221 for twenty**, before shipping (unit prices at quantity 1 from 2026-10-21). LCSC discounts bigger quantities, so the 20-board figure is on the high side.
6. **Remove anything you already have.** Look through the cart and delete the lines for parts you already own (resistors, headers and capacitors are common ones), so you only pay for what you need.
7. **Servos?** The servo headers and their three 1 kΩ resistors are only needed if you want servos on that board. They are cheap, so you can order them either way.
8. Check that every line is in stock before you pay. Some parts have run low before (the 6.2 kΩ resistor, the MCP2562).

## Step 3: order the modules and wire

Per board: an ESP32-C6 Super Mini, a TMC2209 driver module (**BIGTREETECH V1.2 or MKS V2.0 only**), an AS5600 encoder module (it comes with its magnet). Add wire, a fuse and a power supply. Buy them from a marketplace or a local shop. Your stepper motors and servos are not in this list: bring your own.

**Roughly what to expect to pay.** Marketplace prices change daily, so these are rounded estimates from a dated price survey (October 2026), not exact prices.

| Part | Per board | About (S$) |
|---|---|---|
| ESP32-C6 Super Mini | 1 | 4 to 5 each |
| TMC2209 driver module (BIGTREETECH V1.2 or MKS V2.0) | 1 | 4 to 5 each |
| AS5600 encoder module (magnet included) | 1 | 2 to 5 each |
| Motor lead, XH 4-pin to the motor's plug | 1 | 1 each |
| Wire for power (16 AWG) and CAN (22 AWG, twisted pair) | per chain | 3 to 5 per 5 m |
| Inline fuse holder and fuse | 1 per supply | 2 |
| USB-C cable, for flashing | 1 | not priced |

**The power supply** is not in the list. It must be regulated, between **12 V and 24 V**, and no higher than about 26 V. Each stepper board draws about 1 to 1.5 A at 24 V (an estimate), and servos add to that. Size the supply and the fuse to your chain. The [Power page](reference/v1.3_PCB_Design_Reference.md) has the details.

**Your motor and servos.** They are not in the parts list. If you are buying a stepper, an ordinary single-shaft NEMA 17 works, because the encoder magnet (supplied with the AS5600 module) goes on the open rear shaft end. Check the rear shaft is reachable before you order. Servos are optional and are set by the servo voltage: see the [Power page](reference/v1.3_PCB_Design_Reference.md).

## What it costs

**About S$31 per board if you build five, or S$30 each for a club batch of twenty.** JLCPCB makes at least 5 boards and LCSC sells small parts in packs, so five is the smallest sensible batch. Rounded estimates, before shipping, **without** motors, servos and the power supply, at US$1 = S$1.28.

| Per board | Buy 5 | Buy 20 (club) |
|---|---|---|
| **The board** | | |
| PCB (JLCPCB) | US$1.60 · S$2 | US$1.50 · S$2 |
| Electronic parts (LCSC) | US$11.97 · S$15 | US$11.03 · S$14 |
| *Subtotal* | *US$13.57 · S$17* | *US$12.53 · S$16* |
| **The control modules** (you may own some) | | |
| ESP32-C6, TMC2209 and AS5600 (magnet included) | US$9.77 · S$12.50 | US$9.77 · S$12.50 |
| Motor lead | US$0.78 · S$1 | US$0.78 · S$1 |
| **Total, everything new** | **US$24 · S$31** | **US$23 · S$30** |

How these were made:
- **PCB:** 5 boards cost about US$8 (a JLCPCB quote). The 20-board price (US$30) is an assumption, not a quote.
- **LCSC:** the order totals are US$59.87 for 5 boards and US$220.62 for 20. They are the minimum-quantity orders in the CSV files above at quantity-1 prices (the same method gives US$52 for four boards, matching the SixEyes cart of US$51). LCSC lowers prices on bigger orders, so 20 boards should come in below this.
- **Modules:** the middle of a S$10 to 15 range from the October 2026 price survey. Marketplace prices change daily.
- **Wire and a fuse** (S$5 to 7 per chain) are not included.

**You may already own some of this.** The modules plug into sockets, so they are not tied to the board. If you have spare ESP32-C6 Super Minis, TMC2209 drivers or AS5600 modules, you do not need to buy them. Resistors, headers, capacitors, wire and a fuse are also common bench stock: delete those lines from the LCSC cart. Many people will only need the board: about S$17 each for five.

The LCSC and module lines are from the dated price survey in this guide (October 2026) and a scaled-up cart, not a fresh quote. Shipping, which was larger than the PCB price on the SixEyes order, is extra.

Next: [Build the board](02-build-the-board.md).
