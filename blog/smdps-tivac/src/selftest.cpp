/*
 * Bench Loopback Hardware Self-Test for EK-TM4C123GXL Dual-CAN SMDPS
 *
 * Setup:
 *   Bridge SN65HVD230 #0 (CAR) CANH <-> SN65HVD230 #1 (MDPS) CANH
 *   Bridge SN65HVD230 #0 (CAR) CANL <-> SN65HVD230 #1 (MDPS) CANL
 *   (SN65 #1 provides the 120 ohm bus termination.)
 *
 * LED Codes:
 *   GREEN  = BOTH CAN0->CAN1 and CAN1->CAN0 PASSED!
 *   BLUE   = Only CAN0->CAN1 passed (CAN1->CAN0 failed)
 *   YELLOW = Only CAN1->CAN0 passed (CAN0->CAN1 failed)
 *   RED    = NEITHER direction passed
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "inc/hw_can.h"
#include "inc/hw_ints.h"
#include "inc/hw_memmap.h"
#include "inc/hw_types.h"

#include "driverlib/can.h"
#include "driverlib/gpio.h"
#include "driverlib/interrupt.h"
#include "driverlib/pin_map.h"
#include "driverlib/sysctl.h"

#include "smdps_config.h"

#define LED_RED   GPIO_PIN_1
#define LED_BLUE  GPIO_PIN_2
#define LED_GREEN GPIO_PIN_3
#define LED_ALL   (LED_RED | LED_BLUE | LED_GREEN)

typedef struct {
  uint32_t magic;          /* 0x534D4450 ("SMDP") */
  uint32_t rounds;
  uint32_t c0_to_c1_pass;
  uint32_t c0_to_c1_fail;
  uint32_t c1_to_c0_pass;
  uint32_t c1_to_c0_fail;
  uint32_t can0_sts;
  uint32_t can1_sts;
  uint32_t can0_err;       /* raw CAN_O_ERR register (REC/TEC) */
  uint32_t can1_err;       /* raw CAN_O_ERR register (REC/TEC) */
  uint32_t last_rx1_id;
  uint32_t last_rx0_id;
} SelfTestDiag;

/* Placed in SRAM so OpenOCD can read live results without UART0 */
extern "C" {
volatile SelfTestDiag g_selftest = { 0x534D4450UL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
}

static void init_can_simple(uint32_t base) {
  CANInit(base);
  CANBitRateSet(base, SYSTEM_CLOCK_HZ, CAN_BITRATE_HZ);
  CANRetrySet(base, false); /* Single-shot for fast failure reporting in bench test */

  tCANMsgObject rx_obj;
  rx_obj.ui32MsgID     = 0U;
  rx_obj.ui32MsgIDMask = 0U;
  rx_obj.ui32Flags     = MSG_OBJ_USE_ID_FILTER;
  rx_obj.ui32MsgLen    = 8U;
  rx_obj.pui8MsgData   = NULL;
  CANMessageSet(base, 1U, &rx_obj, MSG_OBJ_TYPE_RX);

  CANEnable(base);
}

static bool send_and_expect(uint32_t tx_base, uint32_t rx_base, uint32_t id, uint8_t len, uint8_t *payload, uint32_t *out_rx_id) {
  /* Clear any stale RX data on rx_base obj 1 */
  if ((CANStatusGet(rx_base, CAN_STS_NEWDAT) & 1UL) != 0U) {
    uint8_t dummy[8];
    tCANMsgObject clr;
    clr.pui8MsgData = dummy;
    CANMessageGet(rx_base, 1U, &clr, true);
  }

  tCANMsgObject tx_obj;
  tx_obj.ui32MsgID     = id;
  tx_obj.ui32MsgIDMask = 0U;
  tx_obj.ui32Flags     = 0U;
  tx_obj.ui32MsgLen    = len;
  tx_obj.pui8MsgData   = payload;
  CANMessageSet(tx_base, 2U, &tx_obj, MSG_OBJ_TYPE_TX);

  /* Wait up to ~15 ms for RX */
  for (uint32_t i = 0U; i < 150000UL; i++) {
    if ((CANStatusGet(rx_base, CAN_STS_NEWDAT) & 1UL) != 0U) {
      uint8_t rx_buf[8] = {0};
      tCANMsgObject rx_obj;
      rx_obj.pui8MsgData = rx_buf;
      CANMessageGet(rx_base, 1U, &rx_obj, true);
      *out_rx_id = rx_obj.ui32MsgID;
      return (rx_obj.ui32MsgID == id) && (rx_obj.ui32MsgLen == len) && (rx_buf[0] == payload[0]);
    }
  }
  return false;
}

extern "C" void setup(void) {
  SysCtlClockSet(SYSCTL_SYSDIV_2_5 | SYSCTL_USE_PLL |
                 SYSCTL_OSC_MAIN | SYSCTL_XTAL_16MHZ);

  SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOF);
  SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOB);
  SysCtlPeripheralEnable(SYSCTL_PERIPH_GPIOA);
  SysCtlPeripheralEnable(SYSCTL_PERIPH_CAN0);
  SysCtlPeripheralEnable(SYSCTL_PERIPH_CAN1);
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_GPIOF)) {}
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_CAN0)) {}
  while (!SysCtlPeripheralReady(SYSCTL_PERIPH_CAN1)) {}

  GPIOPinTypeGPIOOutput(GPIO_PORTF_BASE, LED_ALL);
  GPIOPinWrite(GPIO_PORTF_BASE, LED_ALL, 0U);

  /* CAN0: PB4=RX, PB5=TX */
  GPIOPinConfigure(GPIO_PB4_CAN0RX);
  GPIOPinConfigure(GPIO_PB5_CAN0TX);
  GPIOPinTypeCAN(GPIO_PORTB_BASE, GPIO_PIN_4 | GPIO_PIN_5);

  /* CAN1: PA0=RX, PA1=TX */
  GPIOPinConfigure(GPIO_PA0_CAN1RX);
  GPIOPinConfigure(GPIO_PA1_CAN1TX);
  GPIOPinTypeCAN(GPIO_PORTA_BASE, GPIO_PIN_0 | GPIO_PIN_1);

  init_can_simple(CAN0_BASE);
  init_can_simple(CAN1_BASE);
}

extern "C" void loop(void) {
  uint8_t p_clu11[4]  = {0x28U, 0x14U, 0x62U, 0x33U};
  uint8_t p_mdps12[8] = {0xA5U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U, 0x88U};

  uint32_t rx1_id = 0U;
  uint32_t rx0_id = 0U;

  bool ok01 = send_and_expect(CAN0_BASE, CAN1_BASE, 0x4F1U, 4U, p_clu11, &rx1_id);
  bool ok10 = send_and_expect(CAN1_BASE, CAN0_BASE, 0x251U, 8U, p_mdps12, &rx0_id);

  g_selftest.rounds++;
  if (ok01) { g_selftest.c0_to_c1_pass++; g_selftest.last_rx1_id = rx1_id; }
  else      { g_selftest.c0_to_c1_fail++; }

  if (ok10) { g_selftest.c1_to_c0_pass++; g_selftest.last_rx0_id = rx0_id; }
  else      { g_selftest.c1_to_c0_fail++; }

  g_selftest.can0_sts = HWREG(CAN0_BASE + CAN_O_STS);
  g_selftest.can1_sts = HWREG(CAN1_BASE + CAN_O_STS);
  g_selftest.can0_err = HWREG(CAN0_BASE + CAN_O_ERR);
  g_selftest.can1_err = HWREG(CAN1_BASE + CAN_O_ERR);

  /* Recover Bus-Off if any */
  if ((g_selftest.can0_sts & CAN_STS_BOFF) != 0U) { CANEnable(CAN0_BASE); }
  if ((g_selftest.can1_sts & CAN_STS_BOFF) != 0U) { CANEnable(CAN1_BASE); }

  if (ok01 && ok10) {
    GPIOPinWrite(GPIO_PORTF_BASE, LED_ALL, LED_GREEN);
  } else if (ok01) {
    GPIOPinWrite(GPIO_PORTF_BASE, LED_ALL, LED_BLUE);
  } else if (ok10) {
    GPIOPinWrite(GPIO_PORTF_BASE, LED_ALL, LED_RED | LED_GREEN);
  } else {
    GPIOPinWrite(GPIO_PORTF_BASE, LED_ALL, LED_RED);
  }

  /* ~100 ms pacing */
  SysCtlDelay(SYSTEM_CLOCK_HZ / 30UL);
}
