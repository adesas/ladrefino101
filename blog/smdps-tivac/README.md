# DIY Smart MDPS (SMDPS) CAN Interceptor — 2018 Kia Niro PHEV

Standalone, interrupt-driven dual-CAN MITM bridge on a **TI EK-TM4C123GXL Tiva C LaunchPad** (`TM4C123GH6PM` @ 80 MHz) that bypasses the factory 32 mph steering lockout on a **2018 Kia Niro PHEV** running **sunnypilot** on a comma four.

## What It Does
1. **Bridges C-CAN (500 kbps) bidirectionally** with `<10 µs` MCU processing latency using 16-deep hardware RX FIFOs and interrupt-driven TX queues:
   - `CAN1` (MDPS) → `CAN0` (Car/comma): forwarded unaltered.
   - `CAN0` (Car/comma) → `CAN1` (MDPS): forwarded unaltered, **except `0x4F1` (`CLU11`)**.
2. **Floor-clamps `CLU11` (`0x4F1`, DLC 4) speed** (matching `sunnyhaibin/panda` `escc-smdps`):
   - Reads `CF_Clu_SPEED_UNIT` (`Byte 2 bit 1`: `1 = MPH`, `0 = km/h`) and 9-bit `CF_Clu_Vanz` (`Byte 1` + `Byte 2 bit 0`, `0.5` unit/LSB).
   - Clamps upward only when below **38.0 mph** (`raw 76`) or **60.0 km/h** (`raw 120`), preserving `CF_Clu_AliveCnt1` and all other bits. (`CLU11` has no checksum byte.)
3. **Transmits `0x2AA` (DLC 4, `00 00 00 00`) on `CAN0`** at `CLU11` cadence (~50 Hz) so sunnypilot auto-detects SmartMDPS (`if 0x2AA in fingerprint[0]`) and drops `minSteerSpeed` from 32 mph to `0.0`.
4. **Hardened for automotive use:** 500 ms hardware Watchdog Timer, automatic CAN Bus-Off recovery, highest NVIC priority for `CAN0`/`CAN1`, and an optional `#define ENABLE_FAILSAFE_RELAY` hook in `include/smdps_config.h`.

## Pin Mapping (`EK-TM4C123GXL`)

| Function | LaunchPad Pin | TJA1050 Pin | Destination |
|---|---|---|---|
| `CAN0Rx` | `PB4` | `RXD` | Car / comma four C-CAN |
| `CAN0Tx` | `PB5` | `TXD` | Car / comma four C-CAN |
| `CAN1Rx` | `PA0` | `RXD` | Isolated MDPS ECU |
| `CAN1Tx` | `PA1` | `TXD` | Isolated MDPS ECU |
| `+5V` | `VBUS` | `VCC` | Filtered automotive 12V→5V buck |
| `GND` | `GND` | `GND` | Common vehicle chassis ground |
| Status LEDs | `PF1`/`PF2`/`PF3` | — | Onboard RGB: Red=Error, Blue=Spoofing, Green=Bridging |
| Failsafe Relay *(optional)* | `PE1` | — | Set `ENABLE_FAILSAFE_RELAY 1` when added (via MOSFET + flyback diode) |

### Bus Termination Note
Measure resistance across the unplugged MDPS ECU `CAN_H`/`CAN_L` pins with a multimeter before finalizing the TJA1050 breakout boards:
- **~120 Ω:** MDPS is a bus endpoint — remove the 120 Ω resistor from the `CAN1` TJA1050 (keep one 120 Ω on `CAN0` only if the car side drops to ~120 Ω instead of ~60 Ω with MDPS unplugged).
- **Open / High-kΩ:** MDPS is a stub — remove the 120 Ω resistor on `CAN0`, and **keep one 120 Ω resistor on the `CAN1` TJA1050** so the isolated MDPS bus is properly terminated.

## Build & Flash (USB ICDI Debug Port)

1. Plug the LaunchPad's **DEBUG** USB port into your PC (with the board's power switch set to `DEBUG`).
2. Build and upload with PlatformIO:
   ```powershell
   C:\Users\al\AppData\Local\Programs\Python\Python313\Scripts\pio.exe run -t upload
   ```
   *(If Windows reports `open failed in procedure 'init'`, install the **WinUSB** driver for the Stellaris/In-Circuit Debug Interface via [Zadig](https://zadig.akeo.ie/), or flash `.pio\build\lptm4c123gh6pm\firmware.bin` using TI's **LM Flash Programmer**.)*
3. Run the host-side `CLU11` bit-level verification tests anytime:
   ```powershell
   python tests\test_protocol.py
   ```

## Onboard LED Status Codes
- **Green:** Actively receiving and bridging CAN traffic.
- **Blue (+ Green = Cyan):** Actively clamping `0x4F1` below 38 mph / 60 km/h and sending `0x2AA`.
- **Red:** CAN Bus-Off, Error Warning/Passive, RX FIFO overrun, or TX queue drop detected (auto-recovers on Bus-Off).

## Bench & First-Car Test Checklist
1. **Bench check (no car):** Connect `CAN0` and `CAN1` transceivers together (with 120 Ω across the bus) or to a USB-CAN adapter at 500 kbps. Inject `0x4F1` = `[0x28, 0x14, 0x62, 0x33]` (10.0 mph, MPH unit, alive=3) on `CAN0` and verify:
   - `CAN1` receives `[0x28, 0x4C, 0x62, 0x33]` (38.0 mph = raw `76 = 0x4C`, alive=3 untouched).
   - `CAN0` sees `0x2AA` = `[0x00, 0x00, 0x00, 0x00]`.
   - Injecting `[0x28, 0x78, 0x62, 0x43]` (60.0 mph) passes through completely unchanged.
2. **In-car static test (ignition ON, parked):**
   - Verify no EPS/MDPS/ABS/ESC warning lights on the dash.
   - Verify power steering feels normal turning wheel lock-to-lock while parked (note: because `CLU11` reports 38 mph to the MDPS at standstill, steering assist at 0 mph may feel slightly firmer than stock; that is normal for `escc-smdps`).
   - Verify sunnypilot detects SmartMDPS (no "steering unavailable below 32 mph" alert; steer engages in a parking lot at <10 mph).
