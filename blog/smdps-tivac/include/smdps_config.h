#ifndef SMDPS_CONFIG_H
#define SMDPS_CONFIG_H

#include <stdint.h>

/* ============================================================================
 * 2018 Kia Niro PHEV — DIY Smart MDPS (SMDPS) CAN Interceptor Configuration
 * Target MCU : TI TM4C123GH6PM (EK-TM4C123GXL Tiva C LaunchPad)
 *
 * Wiring:
 *   CAN0 (Car / comma four side)  : PB4 (CAN0Rx), PB5 (CAN0Tx)
 *   CAN1 (Isolated MDPS rack side): PA0 (CAN1Rx), PA1 (CAN1Tx)
 *   Status RGB LED (LaunchPad)    : PF1 (Red), PF2 (Blue), PF3 (Green)
 * ============================================================================ */

#define SYSTEM_CLOCK_HZ          80000000UL
#define CAN_BITRATE_HZ           500000UL

/* HKG C-CAN Message IDs */
#define CAN_ID_CLU11             0x4F1U  /* 1265: Cluster speed & cruise buttons (DLC 4) */
#define CAN_ID_SMDPS_HEARTBEAT   0x2AAU  /* 682:  sunnypilot SmartMDPS detection ID (DLC 4) */

/*
 * SmartMDPS floor-clamp speed thresholds (CF_Clu_Vanz has 0.5 unit/LSB scale):
 *   MPH cluster  (CF_Clu_SPEED_UNIT == 1):  76 * 0.5 = 38.0 mph (> 32 mph lockout)
 *   km/h cluster (CF_Clu_SPEED_UNIT == 0): 120 * 0.5 = 60.0 km/h (> 52 km/h lockout)
 * Matches production sunnyhaibin/panda (escc-smdps) send_mdps_enable_speed().
 */
#define SMDPS_CUTOFF_RAW_MPH     76U
#define SMDPS_CUTOFF_RAW_KPH     120U

/*
 * Hardware CAN Message Object allocation (TM4C123 has 32 objects per CAN module):
 *   1..16 : Hardware-chained RX FIFO (accepts all frames)
 *   17    : Bridged TX object (strict FIFO order via software ring buffer)
 *   18    : Dedicated TX object for 0x2AA SmartMDPS heartbeat (CAN0 only)
 */
#define CAN_RX_FIFO_FIRST        1U
#define CAN_RX_FIFO_LAST         16U
#define CAN_TX_BRIDGE_OBJ        17U
#define CAN_TX_SMDPS_OBJ         18U

/* Power-of-two software ring buffer capacity per forwarding direction */
#define CAN_TX_QUEUE_SIZE        64U
#define CAN_TX_QUEUE_MASK        (CAN_TX_QUEUE_SIZE - 1U)

/* Hardware Watchdog half-period (250 ms x 2 = 500 ms total to hard reset @ 80 MHz) */
#define WATCHDOG_TIMEOUT_TICKS   (SYSTEM_CLOCK_HZ / 4UL)

/*
 * Optional NC DPDT Failsafe Relay Control (disabled by default per build config).
 * Set to 1 once you wire a transistor/MOSFET + flyback diode relay driver to PE1.
 *   HIGH = energize relay (route CAN through Tiva C)
 *   LOW  = de-energized NC bypass (stock CAN directly bridged to MDPS)
 */
#define ENABLE_FAILSAFE_RELAY    0
#define RELAY_GPIO_PERIPH        SYSCTL_PERIPH_GPIOE
#define RELAY_GPIO_BASE          GPIO_PORTE_BASE
#define RELAY_GPIO_PIN           GPIO_PIN_1

/*
 * Set to 1 ONLY for standalone bench testing without a car (enables internal
 * CAN loopback / self-test diagnostics). MUST be 0 for vehicle use!
 */
#define SMDPS_BENCH_TEST_MODE    0

#endif /* SMDPS_CONFIG_H */
