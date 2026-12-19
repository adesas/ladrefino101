/*
 * 2018 Kia Niro PHEV — DIY Smart MDPS (SMDPS) Dual-CAN Interceptor
 * MCU: TI TM4C123GH6PM (EK-TM4C123GXL Tiva C LaunchPad) @ 80 MHz
 *
 * Topology:
 *   CAN0 (PB4=RX, PB5=TX) <-> Car / comma four C-CAN (500 kbps)
 *   CAN1 (PA0=RX, PA1=TX) <-> Isolated MDPS ECU (500 kbps)
 *
 * Behavior:
 *   - All CAN1 (MDPS) -> CAN0 (Car) frames forwarded unaltered (<10 us MCU latency).
 *   - All CAN0 (Car)  -> CAN1 (MDPS) frames forwarded unaltered EXCEPT 0x4F1 (CLU11):
 *       * Floor-clamps CF_Clu_Vanz to 38 mph (MPH cluster) or 60 km/h (km/h cluster)
 *         while preserving CF_Clu_AliveCnt1 and all other bits.
 *       * Transmits 0x2AA (DLC 4, 00 00 00 00) on CAN0 so sunnypilot auto-detects
 *         SmartMDPS and drops minSteerSpeed from 32 mph to 0 mph.
 *   - Hardware 16-deep RX FIFO + interrupt-driven TX pump prevents burst drops.
 *   - Automatic CAN Bus-Off recovery + 500 ms hardware Watchdog Timer.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "inc/hw_can.h"
#include "inc/hw_ints.h"
#include "inc/hw_memmap.h"
#include "inc/hw_types.h"

#include "driverlib/can.h"
#include "driverlib/gpio.h"
#include "driverlib/interrupt.h"
#include "driverlib/pin_map.h"
#include "driverlib/sysctl.h"
#include "driverlib/watchdog.h"

#include "smdps_config.h"
#include "smdps_protocol.h"

/* LaunchPad RGB LED pins on Port F */
#define LED_RED    GPIO_PIN_1
#define LED_BLUE   GPIO_PIN_2
#define LED_GREEN  GPIO_PIN_3
#define LED_ALL    (LED_RED | LED_BLUE | LED_GREEN)

typedef struct {
  uint32_t id;
  uint8_t  len;
  uint8_t  extended;
  uint8_t  data[8];
} CanFrame;

typedef struct {
  CanFrame          buf[CAN_TX_QUEUE_SIZE];
  volatile uint32_t head;
  volatile uint32_t tail;
  volatile uint32_t drops;
} CanRingQueue;

/* Software TX queues: CAN0->CAN1 (car to MDPS) and CAN1->CAN0 (MDPS to car) */
static CanRingQueue g_q_to_mdps;
static CanRingQueue g_q_to_car;

/* Diagnostic / health counters */
static volatile uint32_t g_rx_car_cnt      = 0U;
static volatile uint32_t g_rx_mdps_cnt     = 0U;
static volatile uint32_t g_spoof_cnt       = 0U;
static volatile bool     g_spoof_active    = false;
static volatile bool     g_can0_bus_off    = false;
static volatile bool     g_can1_bus_off    = false;
static volatile bool     g_can_err_seen    = false;
static volatile bool     g_send_smdps_flag = false;

static uint8_t g_smdps_hb_data[4];

/* ============================================================================
 * Atomic Ring Queue + Interrupt-Driven TX Pump
 * ============================================================================ */

static inline bool queue_push_isr(CanRingQueue *q, const CanFrame *frame) {
  uint32_t next_head = (q->head + 1U) & CAN_TX_QUEUE_MASK;
  if (next_head == q->tail) {
    q->drops++;
    return false;
  }
  q->buf[q->head] = *frame;
  q->head = next_head;
  return true;
}

static inline bool queue_pop_isr(CanRingQueue *q, CanFrame *out) {
  if (q->head == q->tail) {
    return false;
  }
  *out = q->buf[q->tail];
  q->tail = (q->tail + 1U) & CAN_TX_QUEUE_MASK;
  return true;
}

/*
 * Kick the hardware TX object if idle and frames are waiting.
 * Uses a brief PRIMASK critical section so CAN0 ISR, CAN1 ISR, and main loop
 * never race on the TX queue or TX_BRIDGE_OBJ.
 */
static void can_tx_pump(uint32_t can_base, CanRingQueue *q) {
  bool was_disabled = IntMasterDisable();

  uint32_t tx_req_mask = CANStatusGet(can_base, CAN_STS_TXREQUEST);
  if ((tx_req_mask & (1UL << (CAN_TX_BRIDGE_OBJ - 1U))) == 0U) {
    CanFrame frame;
    if (queue_pop_isr(q, &frame)) {
      tCANMsgObject tx_obj;
      tx_obj.ui32MsgID     = frame.id;
      tx_obj.ui32MsgIDMask = 0U;
      tx_obj.ui32Flags     = MSG_OBJ_TX_INT_ENABLE |
                             (frame.extended ? MSG_OBJ_EXTENDED_ID : 0U);
      tx_obj.ui32MsgLen    = frame.len;
      tx_obj.pui8MsgData   = frame.data;

      CANMessageSet(can_base, CAN_TX_BRIDGE_OBJ, &tx_obj, MSG_OBJ_TYPE_TX);
    }
  }

  if (!was_disabled) {
    IntMasterEnable();
  }
}

/* Send the 0x2AA SmartMDPS heartbeat on CAN0 using its dedicated TX object */
static void can0_send_smdps_heartbeat(void) {
  bool was_disabled = IntMasterDisable();

  uint32_t tx_req_mask = CANStatusGet(CAN0_BASE, CAN_STS_TXREQUEST);
  if ((tx_req_mask & (1UL << (CAN_TX_SMDPS_OBJ - 1U))) == 0U) {
    tCANMsgObject hb_obj;
    hb_obj.ui32MsgID     = CAN_ID_SMDPS_HEARTBEAT;
    hb_obj.ui32MsgIDMask = 0U;
    hb_obj.ui32Flags     = MSG_OBJ_TX_INT_ENABLE;
    hb_obj.ui32MsgLen    = 4U;
    hb_obj.pui8MsgData   = g_smdps_hb_data;

    CANMessageSet(CAN0_BASE, CAN_TX_SMDPS_OBJ, &hb_obj, MSG_OBJ_TYPE_TX);
  }

  if (!was_disabled) {
    IntMasterEnable();
  }
}

/* ============================================================================
 * CAN Interrupt Service Routines
 * ============================================================================ */

static void handle_can_isr(uint32_t rx_base,
                           uint32_t tx_peer_base,
                           CanRingQueue *tx_self_q,
                           CanRingQueue *tx_peer_q,
                           bool is_car_side) {
  for (uint32_t iter = 0U; iter < 32U; iter++) {
    uint32_t cause = CANIntStatus(rx_base, CAN_INT_STS_CAUSE);
    if (cause == 0U) {
      break;
    }

    if (cause == CAN_INT_INTID_STATUS) {
      uint32_t status = CANStatusGet(rx_base, CAN_STS_CONTROL);
      if ((status & CAN_STATUS_BUS_OFF) != 0U) {
        if (is_car_side) {
          g_can0_bus_off = true;
        } else {
          g_can1_bus_off = true;
        }
        g_can_err_seen = true;
      } else if ((status & (CAN_STATUS_EPASS | CAN_STATUS_EWARN)) != 0U) {
        g_can_err_seen = true;
      }
      continue;
    }

    if ((cause >= CAN_RX_FIFO_FIRST) && (cause <= CAN_RX_FIFO_LAST)) {
      CanFrame frame;
      tCANMsgObject rx_obj;
      rx_obj.pui8MsgData = frame.data;

      CANMessageGet(rx_base, cause, &rx_obj, true);

      frame.id       = rx_obj.ui32MsgID;
      frame.len      = (rx_obj.ui32MsgLen > 8U) ? 8U : (uint8_t)rx_obj.ui32MsgLen;
      frame.extended = ((rx_obj.ui32Flags & MSG_OBJ_EXTENDED_ID) != 0U) ? 1U : 0U;

      if ((rx_obj.ui32Flags & MSG_OBJ_DATA_LOST) != 0U) {
        g_can_err_seen = true;
      }

      if (is_car_side) {
        g_rx_car_cnt++;
        /* Intercept CLU11 (0x4F1) on Car -> MDPS path */
        if ((frame.extended == 0U) && (frame.id == CAN_ID_CLU11)) {
          bool clamped = smdps_spoof_clu11(frame.data, frame.len);
          g_spoof_active = clamped;
          if (clamped) {
            g_spoof_cnt++;
          }
          /* Emit 0x2AA heartbeat on CAN0 at CLU11 cadence (~50 Hz) */
          g_send_smdps_flag = true;
        }
      } else {
        g_rx_mdps_cnt++;
      }

      bool was_disabled = IntMasterDisable();
      queue_push_isr(tx_peer_q, &frame);
      if (!was_disabled) {
        IntMasterEnable();
      }

      /* Immediately start transmission on the opposite CAN bus */
      can_tx_pump(tx_peer_base, tx_peer_q);

      if (is_car_side && g_send_smdps_flag) {
        g_send_smdps_flag = false;
        can0_send_smdps_heartbeat();
      }
    } else if (cause == CAN_TX_BRIDGE_OBJ) {
      CANIntClear(rx_base, CAN_TX_BRIDGE_OBJ);
      can_tx_pump(rx_base, tx_self_q);
    } else if (cause == CAN_TX_SMDPS_OBJ) {
      CANIntClear(rx_base, CAN_TX_SMDPS_OBJ);
    } else {
      CANIntClear(rx_base, cause);
    }
  }
}

static void CAN0IntHandler(void) {
  handle_can_isr(CAN0_BASE, CAN1_BASE, &g_q_to_car, &g_q_to_mdps, true);
}

static void CAN1IntHandler(void) {
  handle_can_isr(CAN1_BASE, CAN0_BASE, &g_q_to_mdps, &g_q_to_car, false);
}

/* ============================================================================
 * Peripheral Initialization
 * ============================================================================ */

static void init_leds_and_relay(void) {
  SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOF);
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOF)) {}

  GPIOPinTypeGPIOOutput(GPIO_PORTF_BASE, LED_ALL);
  GPIOPinWrite(GPIO_PORTF_BASE, LED_ALL, 0U);

#if ENABLE_FAILSAFE_RELAY
  SysCtlPeripheralEnable(RELAY_GPIO_PERIPH);
  while (!SysCtlPeripheralReady(RELAY_GPIO_PERIPH)) {}
  GPIOPinTypeGPIOOutput(RELAY_GPIO_BASE, RELAY_GPIO_PIN);
  /* Keep relay de-energized (NC stock bypass) until CAN0 & CAN1 are initialized */
  GPIOPinWrite(RELAY_GPIO_BASE, RELAY_GPIO_PIN, 0U);
#endif
}

static void init_can_controller(uint32_t can_base, void (*isr_fn)(void)) {
  CANInit(can_base);

  /* Explicit 80 MHz clock avoids older TivaWare SysCtlClockGet() 80 MHz bug */
  CANBitRateSet(can_base, SYSTEM_CLOCK_HZ, CAN_BITRATE_HZ);

  /* Enable automatic hardware retransmission on arbitration loss */
  CANRetrySet(can_base, true);

#if SMDPS_BENCH_TEST_MODE
  /* Enable silent/loopback test mode ONLY for bench testing */
  HWREG(can_base + CAN_O_CTL) |= CAN_CTL_TEST;
  HWREG(can_base + CAN_O_TST) |= CAN_TST_LBACK;
#endif

  /*
   * Configure Message Objects 1..16 as a 16-deep hardware RX FIFO accepting
   * all standard and extended CAN frames (ID=0, Mask=0, no EXT filter).
   */
  tCANMsgObject rx_fifo_obj;
  rx_fifo_obj.ui32MsgID     = 0U;
  rx_fifo_obj.ui32MsgIDMask = 0U;
  rx_fifo_obj.ui32MsgLen    = 8U;
  rx_fifo_obj.pui8MsgData   = NULL;

  for (uint32_t obj = CAN_RX_FIFO_FIRST; obj <= CAN_RX_FIFO_LAST; obj++) {
    rx_fifo_obj.ui32Flags = MSG_OBJ_RX_INT_ENABLE | MSG_OBJ_USE_ID_FILTER;
    if (obj < CAN_RX_FIFO_LAST) {
      rx_fifo_obj.ui32Flags |= MSG_OBJ_FIFO;
    }
    CANMessageSet(can_base, obj, &rx_fifo_obj, MSG_OBJ_TYPE_RX);
  }

  CANIntRegister(can_base, isr_fn);
  CANIntEnable(can_base, CAN_INT_MASTER | CAN_INT_ERROR);
  CANEnable(can_base);
}

static void init_can_buses(void) {
  /* CAN0 on PB4 (RX) / PB5 (TX) -> Car / comma four side */
  SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOB);
  SysCtlPeripheralEnable(SYSCTL_PERIPH_CAN0);
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOB)) {}
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_CAN0)) {}

  GPIOPinConfigure(GPIO_PB4_CAN0RX);
  GPIOPinConfigure(GPIO_PB5_CAN0TX);
  GPIOPinTypeCAN(GPIO_PORTB_BASE, GPIO_PIN_4 | GPIO_PIN_5);

  /* CAN1 on PA0 (RX) / PA1 (TX) -> Isolated MDPS rack side */
  SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOA);
  SysCtlPeripheralEnable(SYSCTL_PERIPH_CAN1);
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOA)) {}
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_CAN1)) {}

  GPIOPinConfigure(GPIO_PA0_CAN1RX);
  GPIOPinConfigure(GPIO_PA1_CAN1TX);
  GPIOPinTypeCAN(GPIO_PORTA_BASE, GPIO_PIN_0 | GPIO_PIN_1);

  init_can_controller(CAN0_BASE, CAN0IntHandler);
  init_can_controller(CAN1_BASE, CAN1IntHandler);

  /* Give CAN0/CAN1 highest NVIC priority above Energia's SysTick */
  IntPrioritySet(FAULT_SYSTICK, 0xE0U);
  IntPrioritySet(INT_CAN0, 0x00U);
  IntPrioritySet(INT_CAN1, 0x00U);

  IntEnable(INT_CAN0);
  IntEnable(INT_CAN1);
}

static void init_watchdog(void) {
  SysCtlPeripheralEnable(SYSCTL_PERIPH_WDOG0);
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_WDOG0)) {}

  if (WatchdogLockState(WATCHDOG0_BASE) == true) {
    WatchdogUnlock(WATCHDOG0_BASE);
  }

  WatchdogReloadSet(WATCHDOG0_BASE, WATCHDOG_TIMEOUT_TICKS);
  WatchdogResetEnable(WATCHDOG0_BASE);
  WatchdogStallEnable(WATCHDOG0_BASE); /* Pause watchdog while halted in ICDI debugger */
  WatchdogEnable(WATCHDOG0_BASE);
  WatchdogLock(WATCHDOG0_BASE);
}

static inline void feed_watchdog(void) {
  WatchdogUnlock(WATCHDOG0_BASE);
  WatchdogIntClear(WATCHDOG0_BASE);
  WatchdogReloadSet(WATCHDOG0_BASE, WATCHDOG_TIMEOUT_TICKS);
  WatchdogLock(WATCHDOG0_BASE);
}

/* ============================================================================
 * Entry Point (PlatformIO Energia/Arduino core calls extern "C" setup / loop)
 * ============================================================================ */

extern "C" void setup(void) {
  /* Force exact 80 MHz system clock (16 MHz XTAL + PLL / 2.5) */
  SysCtlClockSet(SYSCTL_SYSDIV_2_5 | SYSCTL_USE_PLL |
                 SYSCTL_OSC_MAIN | SYSCTL_XTAL_16MHZ);

  smdps_fill_heartbeat(g_smdps_hb_data);

  init_leds_and_relay();
  init_can_buses();
  init_watchdog();

  IntMasterEnable();

#if ENABLE_FAILSAFE_RELAY
  /* CAN controllers are up and interrupts active — engage MITM path */
  GPIOPinWrite(RELAY_GPIO_BASE, RELAY_GPIO_PIN, RELAY_GPIO_PIN);
#endif
}

extern "C" void loop(void) {
  static uint32_t last_rx_car   = 0U;
  static uint32_t last_rx_mdps  = 0U;
  static uint32_t last_drops    = 0U;
  static uint32_t loop_div      = 0U;

  /* 1. Feed hardware watchdog */
  feed_watchdog();

  /* 2. Automatic CAN Bus-Off recovery (clears CAN_CTL_INIT to restart recovery) */
  if (g_can0_bus_off) {
    g_can0_bus_off = false;
    CANEnable(CAN0_BASE);
  }
  if (g_can1_bus_off) {
    g_can1_bus_off = false;
    CANEnable(CAN1_BASE);
  }

  /* 3. Belt-and-suspenders TX pump in case a TX IRQ was masked during bus-off */
  if (g_q_to_mdps.head != g_q_to_mdps.tail) {
    can_tx_pump(CAN1_BASE, &g_q_to_mdps);
  }
  if (g_q_to_car.head != g_q_to_car.tail) {
    can_tx_pump(CAN0_BASE, &g_q_to_car);
  }

  /* 4. Non-blocking LED status update (~every few ms, non-latching errors):
   *      GREEN = CAN0 (Car) receiving frames
   *      BLUE  = CAN1 (MDPS) receiving frames
   *      CYAN  = Both Car & MDPS live and healthy!
   *      RED   = Active CAN error / bus-off / new drop since last tick
   */
  if ((++loop_div & 0x3FFFU) == 0U) {
    uint32_t rx_car  = g_rx_car_cnt;
    uint32_t rx_mdps = g_rx_mdps_cnt;
    uint32_t drops   = g_q_to_mdps.drops + g_q_to_car.drops;
    uint8_t led_state = 0U;

    if (rx_car != last_rx_car) {
      last_rx_car = rx_car;
      led_state |= LED_GREEN; /* CAN0 (Car) live */
    }
    if (rx_mdps != last_rx_mdps) {
      last_rx_mdps = rx_mdps;
      led_state |= LED_BLUE;  /* CAN1 (MDPS) live */
    }
    if (g_can_err_seen || (drops != last_drops)) {
      last_drops = drops;
      g_can_err_seen = false;
      led_state |= LED_RED;   /* Active error / new drop */
    }

    GPIOPinWrite(GPIO_PORTF_BASE, LED_ALL, led_state);
  }
}
