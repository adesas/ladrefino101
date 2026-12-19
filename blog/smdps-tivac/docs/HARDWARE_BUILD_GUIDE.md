# Hardware Build & Wiring Guide — 2018 Kia Niro PHEV Smart MDPS (Your Exact Parts)

> **CRITICAL:** Your blue CAN breakout boards are **`3.3V` SN65HVD230** transceivers—**NOT** 5V TJA1050s! Power them ONLY from the LaunchPad's **`+3.3V` (`J1.1`)** pin, never from the `HW-688` 5V output.

## Visual Overview
- Step 1 (Harness Flat-Lay): `docs/images/step1_harness.jpg`
- Step 2 (Soldered Perfboard Stack): `docs/images/step2_electronics.jpg`
- Step 3 (Under-Dash Install): `docs/images/step3_install.jpg`

---

## 1. System Wiring Diagram (Updated for SN65HVD230 + HW-688 + Aptiv 8-Pin)

```mermaid
flowchart LR
  subgraph HARNESS["Aptiv Micro 64 8-Pin T-Harness (Tesa 51608 Wrapped)"]
    CAR["Car Side: 15420151 Male<br/>8-pin PCB header + heat-shrink"]
    MDPS["MDPS Side: 15406142 Female<br/>8-pin + 15401440-L pins"]
    CAR -->|"All non-CAN wires (1:1 pass-through, 12-15 cm)"| MDPS
  end

  subgraph PLUGS["Salvaged Color-Keyed 4-Pin Plugs"]
    W1["WHITE Pin 1: +12V IGN"]
    W2["WHITE Pin 2: GND"]
    B1["BLACK Pin 1: CAN0_H (Green)"]
    B2["BLACK Pin 2: CAN0_L (Grn/Blk)"]
    B3["BLACK Pin 3: CAN1_H (Purple)"]
    B4["BLACK Pin 4: CAN1_L (Purp/Blk)"]
  end

  CAR -->|"+12V tap + 1A Inline Fuse"| W1
  CAR -->|"GND tap"| W2
  CAR -->|"C-CAN_H (twisted)"| B1
  CAR -->|"C-CAN_L (twisted)"| B2
  B3 -->|"MDPS CAN_H (twisted)"| MDPS
  B4 -->|"MDPS CAN_L (twisted)"| MDPS

  subgraph BOX["ASA/ABS 3D-Printed Box (Soldered Perfboard)"]
    BUCK["HW-688 12V->5V Buck<br/>50V input cap + rev diode"]
    SN0["SN65HVD230 #0 (Car Side)<br/>3.3V ONLY | 120 ohm jumper OFF"]
    SN1["SN65HVD230 #1 (MDPS Side)<br/>3.3V ONLY | 120 ohm jumper ON if stub"]
    TIVA["EK-TM4C123GXL @ 80 MHz<br/>PWR SELECT = DEVICE<br/>VBUS=J3.1 | +3.3V=J1.1 | GND=J3.2"]

    W1 --> BUCK
    W2 --> BUCK
    BUCK -->|"+5V -> VBUS (or USB-A to DEVICE)"| TIVA
    TIVA -->|"+3.3V (J1.1) -> BOTH SN65s"| SN0
    TIVA -->|"+3.3V (J1.1) -> BOTH SN65s"| SN1

    B1 --- SN0
    B2 --- SN0
    SN0 -->|"CAN RX -> PB4 (J1.7)"| TIVA
    TIVA -->|"PB5 (J1.2) -> CAN TX"| SN0

    B3 --- SN1
    B4 --- SN1
    SN1 -->|"CAN RX -> PA0 (Cut-ICDI RXD)"| TIVA
    TIVA -->|"PA1 (Cut-ICDI TXD) -> CAN TX"| SN1
  end
```

---

## 2. Exact EK-TM4C123GXL Pin Mapping

Verified directly against `variants/EK-TM4C123GXL/pins_energia.h`:

| Signal | MCU Pin | LaunchPad Location | Connects To |
|---|---|---|---|
| `+5V In` | `VBUS` | **`J3.1`** *(or `DEVICE` Micro-USB)* | `HW-688` `5V OUT+` (set `PWR SELECT` = **`DEVICE`**) |
| `+3.3V Out` | `+3.3V` | **`J1.1`** (Left outer, pin 1) | **BOTH** `SN65HVD230` `3.3V` pins *(never 5V!)* |
| `Ground` | `GND` | **`J3.2`** & **`J2.1`** | `HW-688` `OUT-`, both `SN65HVD230` `GND`s |
| `CAN0Rx` (Car) | `PB4` | **`J1.7`** (Left outer, pin 7) | `SN65HVD230 #0` `CAN RX` |
| `CAN0Tx` (Car) | `PB5` | **`J1.2`** (Left outer, pin 2) | `SN65HVD230 #0` `CAN TX` |
| `CAN1Rx` (MDPS) | `PA0` | **Cut-ICDI `RXD` pad** | `SN65HVD230 #1` `CAN RX` |
| `CAN1Tx` (MDPS) | `PA1` | **Cut-ICDI `TXD` pad** | `SN65HVD230 #1` `CAN TX` |
| `Status RGB LED` | `PF1`/`PF2`/`PF3` | Onboard LaunchPad LED | Pinhole in lid: Green=Bridging, Cyan=Spoofing, Red=Error |

---

## 3. Quick Steps (Zero-Overthinking Checklist)
1. **Multimeter check at Niro 8-pin MDPS plug:**
   - Unplugged ECU CAN_H/L Ohms: open/high-kΩ → `SN65 #1` 120 Ω jumper **ON**; ~120 Ω → jumper **OFF**. (`SN65 #0` always **OFF**.)
   - Ignition ON on car-side plug: confirm C-CAN H (~2.6V), C-CAN L (~2.4V), +12V IGN (12V only when IG ON), GND (0 Ω to chassis).
2. **Build 8-pin Aptiv T-harness (`docs/images/step1_harness.jpg`):**
   - 12–15 cm pass-through wires between `15406142` (Female + `15401440-L` pins) and `15420151` (Male right-angle PCB header).
   - 40 cm trunk wrapped in **Tesa 51608**: Green/Grn-Blk (Car CAN0) + Purple/Purp-Blk (MDPS CAN1) → **Black 4-pin plug**; Red (+ **1 A inline fuse**) + Black → **White 4-pin plug**.
   - Seal back pins of `15420151` with adhesive heat-shrink or neutral-cure RTV silicone.
3. **Solder perfboard (`docs/images/step2_electronics.jpg`):**
   - Ditch the breadboard & duct tape; mount LaunchPad + 2× `SN65HVD230` + `HW-688` on a ~70×90 mm perfboard.
   - Set LaunchPad `PWR SELECT` = **`DEVICE`**. (Always unplug White 4-pin power plug before flipping to `DEBUG` to reflash over USB!)
4. **Mount under dash (`docs/images/step3_install.jpg`):**
   - Put in a matte-black **ASA/ABS** box (~105×75×42 mm, never PLA) and zip-tie to the stationary steel dash cross-beam clear of steering u-joint, pedals, and knee airbag.
   - Start car in Park → confirm **Cyan/Green** status LED, zero dash warnings, and low-speed steering unlocked in sunnypilot.
