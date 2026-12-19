# Project Write-Up: DIY Smart MDPS (Steer-to-0) for 2018 Kia Niro PHEV + comma four

## 1. What We Accomplished
We designed, built, bench-verified, and road-tested a standalone hardware CAN Man-in-the-Middle (MITM) Smart MDPS (SMDPS) module that **removes the factory 32 mph steering lockout** on a **2018 Kia Niro PHEV** running **sunnypilot** on a **comma four**—unlocking active lateral steering down to **0 mph** with zero dash warning lights and clean vehicle fingerprinting.

---

## 2. How It Works (Verified Against `sunnypilot/opendbc` & `escc-smdps`)
Two separate lockouts normally stop a 2018 Kia Niro PHEV from steering below 32 mph:
1. **Hardware Lockout (Kia MDPS ECU):** The steering rack firmware reads cluster speed (`CLU11`, CAN ID `0x4F1`) from C-CAN and ignores `LKAS11` steering torque commands below ~32 mph (51–52 km/h).
2. **Software Lockout (`sunnypilot`):** `KIA_NIRO_PHEV` carries `HyundaiFlags.MIN_STEER_32_MPH`, causing sunnypilot itself to stop sending torque below 32 mph unless it detects Smart MDPS during fingerprinting.

Our standalone Tiva C module solves both inline on the steering column C-CAN bus (`500 kbps`):
- **Bidirectional Pass-Through (`<10 µs` MCU latency):** Forwards all frames `CAN1 (MDPS) → CAN0 (Car/comma)` unaltered (including `MDPS12` and UDS `0x7DC` firmware responses) and all frames `CAN0 → CAN1` unaltered except `0x4F1`.
- **Floor-Clamps `CLU11` (`0x4F1`, DLC 4):**
  - Reads `CF_Clu_SPEED_UNIT` (Byte 2, bit 1: `1 = MPH`, `0 = km/h`) and 9-bit `CF_Clu_Vanz` (`0.5` unit/LSB).
  - If below cutoff, clamps upward to **38.0 mph** (`raw 76`) or **60.0 km/h** (`raw 120`), preserving `CF_Clu_AliveCnt1` and all cruise switch bits. Above cutoff, real speed passes through unmodified.
  - Verified directly from `hyundai_can.dbc`: **`CLU11` has NO CRC-8 checksum byte.**
- **Emits `0x2AA` Heartbeat on `CAN0`:** Sends CAN ID `0x2AA` (`DLC 4`, `00 00 00 00`) at `CLU11` cadence (~50 Hz). `sunnypilot/opendbc` (`interface.py`) detects `0x2AA in fingerprint[0]`, clears `MIN_STEER_32_MPH`, and drops `minSteerSpeed` to `0.0`.

---

## 3. Verified 2018 Kia Niro PHEV Hardware & Wiring Findings

### Factory 8-Pin MDPS Connector (Only 3 Wires Populated!)
The Niro's grey 8-pin Aptiv Micro 64 MDPS communication plug only populates **3 cavities** (main motor ground is on the separate heavy 2-pin motor power plug):

| Factory Wire | Verified Reading | Signal | Inline Harness Routing |
|---|---|---|---|
| **Pink** | `12 V` (Ignition ON) | `+12V IGN` | 1:1 pass-through (`15420151` ↔ `15406142`), Y-tapped via **1 A inline fuse** → `HW-688 IN+` |
| **White** | `2.70 V` | `C-CAN High` | Split: Car side (`15420151`) → `SN65 #0 CANH`; MDPS side (`15406142`) → `SN65 #1 CANH` |
| **Brown** | `2.34 V` | `C-CAN Low` | Split: Car side (`15420151`) → `SN65 #0 CANL`; MDPS side (`15406142`) → `SN65 #1 CANL` |
| *(External)* | `< 1 Ω` to chassis | `GND` | Ring/fork terminal bolted to bare metal on the steel steering column / dash bracket |

### Prototype Bill of Materials Used
- **MCU:** TI `EK-TM4C123GXL` Tiva C LaunchPad (`TM4C123GH6PM` @ 80 MHz, 2× native CAN, ICDI UART0 traces cut to free `PA0`/`PA1` while keeping USB ICDI JTAG flashing intact).
- **CAN Transceivers:** 2× **`3.3V` SN65HVD230** blue breakout modules powered directly from LaunchPad **`+3.3V` (`J1.1`)** (never 5V!):
  - `SN65 #0` (Car / `CAN0` on `PB4=RX, PB5=TX`): **120 Ω SMD resistor removed** (car C-CAN is already 60 Ω terminated).
  - `SN65 #1` (MDPS / `CAN1` on `PA0=RXD, PA1=TXD`): **120 Ω SMD resistor kept** (MDPS is an unterminated stub).
- **Power:** `HW-688` automotive 12V→5V buck converter (50V input cap + reverse-polarity diode) feeding LaunchPad USB/VBUS.
- **OEM Connectors (Mouser):** Aptiv Micro 64 8-pin Female (`15406142`), Female crimp pins (`15401440-L`), and 8-pin Male right-angle PCB header (`15420151`).
- **Quick-Disconnects & Wire:** Salvaged **Black & White 4-pin locking inline plugs** (color-keyed: Black = CAN0/CAN1, White = Power/GND) and pre-twisted ~18–20 AWG wire pairs wrapped in Tesa black cloth harness tape.

---

## 4. Firmware & Bench Verification Highlights
- **Firmware (`src/main.cpp`):** Built with PlatformIO (`titiva`), zero warnings (`7,136 B` Flash / `3,664 B` RAM).
  - 16-deep hardware RX FIFOs (Message Objects 1–16) + 64-entry TX ring queues with highest NVIC priority (`0x00`).
  - 500 ms hardware Watchdog Timer + automatic CAN Bus-Off recovery.
  - Non-latching per-bus RGB LED diagnostics: **Green** = `CAN0` (Car) live, **Blue** = `CAN1` (MDPS) live (**Cyan** = both healthy!), **Red** = active CAN error/drop.
- **Protocol Unit Tests (`tests/test_protocol.py`):** Verified exact bit equivalence against `sunnyhaibin/panda` `RDLR` masking for both MPH and km/h clusters, 9-bit speed values, and alive counter preservation.
- **Silicon-Level Bench Self-Test (`src/selftest.cpp` + OpenOCD):**
  - Used TM4C123's hardware `CAN_TST` register + live 500 kbps loopback across both SN65HVD230 transceivers to confirm `TXD` = `PA1` (`CAN1Tx`), `RXD` = `PA0` (`CAN1Rx`), catch a loose breadboard `3.3V` jumper, and verify bidirectional `0x4F1` / `0x251` frame exchange (`RXOK`/`TXOK`, 0 errors) before installing in the car.

---

## 5. Notes on Occasional `"Steering assist temporarily unavailable"` at Very Low Speed
1. **Solder off the breadboard first:** Even a 20 ms micro-dropout on a loose breadboard jumper can make `MDPS12.CF_Mdps_ToiUnavail` blink once and trigger that alert. Moving to soldered perfboard or a custom PCB will likely eliminate most or all occurrences.
2. **Dry-steering torque limit:** At 0–5 mph, turning stationary tires requires peak torque; the Niro's stock MDPS torque/rate limit (`STEER_MAX = 255`) can briefly trip temporary fault if torque saturates on tight parking-lot turns.
3. **Optional threshold bump:** If it still flickers occasionally right around standstill after soldering, bump `SMDPS_CUTOFF_RAW_MPH` in `include/smdps_config.h` from `76` (38 mph) to `80` (40 mph) to give extra margin above the MDPS hysteresis band.

---

## 6. Scaling Up: Cheaper Dual-CAN MCUs & Small-Batch Productization

### Recommended Lower-Cost Dual-CAN MCUs (Replacing the ~$25–$30 Tiva C)

| Option | MCU / Board | Native CAN | Est. Cost | Best For |
|---|---|---|---|---|
| **Best for Custom PCB (JLCPCB SMT)** | **STM32G0B1CBT6** (48-pin LQFP) | **2× FDCAN** (Classic + CAN-FD) | **~$2.00–$2.50** chip (~$12–$18 assembled PCB in qty 10–20) | Cleanest, smallest, zero hand-soldering, future-proof |
| **Proven Panda Family** | **STM32F405RGT6** or **STM32F105RCT6** | **2× bxCAN** | **~$3–$5** chip / **$6–$10** dev board | Same chip family as comma Black/White Panda |
| **Off-the-Shelf Dev Board** | **WeAct STM32G474 / STM32F405** mini board | **2× Native CAN** | **~$7–$10** | Small batch (2–5 units) without spinning a PCB |

> **Avoid** software/SPI CAN workarounds (e.g., `RP2040` PIO CAN or `MCP2515` SPI chips) on steering-critical units you sell—stick to **native hardware dual-CAN** controllers.

### Strongly Recommended Upgrade Before Selling to Others
- **Add the NC DPDT Failsafe Signal Relay** (`ENABLE_FAILSAFE_RELAY 1` is already hooked up in `include/smdps_config.h` & `src/main.cpp`!). If a customer's buck converter fails or MCU resets, the relay drops back to Normally-Closed and physically bridges stock C-CAN straight to their MDPS so they never lose stock steering communication on the highway.
- **Connector Compatibility:** The **firmware (`0x4F1` clamp + `0x2AA` heartbeat)** works across most classic-CAN `MIN_STEER_32_MPH` HKG cars (2018–19 Niro HEV/PHEV, 2017–19 Ioniq, 2018 Optima PHEV, 2017–20 Elantra / Elantra GT). However, **MDPS connector housings vary by model**, so ask Optima/Elantra buyers for a photo of their unplugged MDPS plug (or offer a bare-wire universal kit).

### Suggested Community Pricing
- **Bench-Tested Plug-and-Play Kit** (ASA/ABS enclosure + soldered/PCB module + failsafe relay + OEM Aptiv 8-pin T-harness + 1 A fuse): **`$95 – $125 + shipping`**
  - *Context:* Comparable to discontinued Mr. One SmartMDPS/ESCC units and Toyota SDSU plug-and-play harnesses (`$90–$140`), covers ~$30–$45 BOM + Mouser shipping/lead times + crimping/testing labor.
- **Universal / Bare-Wire Kit** (module in ASA box + color-keyed 4-pin pigtails for cars with different MDPS plugs): **`$65 – $85 + shipping`**.
- **Disclaimer:** Always test every unit with the 500 kbps loopback self-test before shipping and include a standard experimental/DIY off-road disclaimer.
