#ifndef SMDPS_PROTOCOL_H
#define SMDPS_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>
#include "smdps_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Modify CLU11 (0x4F1, DLC 4) in place for the isolated MDPS ECU.
 *
 * Verified against sunnypilot/opendbc hyundai_can.dbc (BO_ 1265 CLU11: 4 CLU):
 *   Byte 1 [7:0] = CF_Clu_Vanz[7:0]   (bits 8..15, 0.5 unit/LSB, little-endian)
 *   Byte 2 [0]   = CF_Clu_Vanz[8]     (bit 16, MSB of 9-bit speed)
 *   Byte 2 [1]   = CF_Clu_SPEED_UNIT  (bit 17: 0 = km/h, 1 = MPH)
 *   Byte 3 [7:4] = CF_Clu_AliveCnt1   (bits 28..31, preserved untouched)
 *   CLU11 has NO checksum byte.
 *
 * Returns true if the speed was below the cutoff and clamped upward.
 */
static inline bool smdps_spoof_clu11(uint8_t *data, uint8_t len) {
  if (len < 3U) {
    return false;
  }

  bool is_mph = (data[2] & 0x02U) != 0U;
  uint16_t cutoff = is_mph ? SMDPS_CUTOFF_RAW_MPH : SMDPS_CUTOFF_RAW_KPH;
  uint16_t speed  = (uint16_t)data[1] | (((uint16_t)(data[2] & 0x01U)) << 8);

  if (speed < cutoff) {
    data[1] = (uint8_t)(cutoff & 0xFFU);
    data[2] = (uint8_t)((data[2] & 0xFEU) | ((cutoff >> 8) & 0x01U));
    return true;
  }
  return false;
}

/*
 * Build the 4-byte 0x2AA heartbeat payload expected on Bus 0 by sunnypilot
 * (opendbc/car/hyundai/interface.py: `if 0x2AA in fingerprint[0]`) to clear
 * HyundaiFlags.MIN_STEER_32_MPH and lower minSteerSpeed to 0.0.
 */
static inline void smdps_fill_heartbeat(uint8_t out_data[4]) {
  out_data[0] = 0x00U;
  out_data[1] = 0x00U;
  out_data[2] = 0x00U;
  out_data[3] = 0x00U;
}

/*
 * Reference only (NOT needed for standard HKG SMDPS):
 * Verified WHL_SPD11 (0x386, DLC 8) 4-bit popcount checksum from
 * sunnypilot/opendbc hyundaican.py.
 *   Checksum LSB [1:0] -> Byte 5 bits [7:6]
 *   Checksum MSB [3:2] -> Byte 7 bits [7:6]
 */
static inline uint8_t hkg_whl_spd11_checksum(const uint8_t d[8]) {
  uint8_t bits = 0U;
  for (uint8_t i = 0U; i < 8U; i++) {
    uint8_t b = (i & 1U) ? (uint8_t)(d[i] & 0x3FU) : d[i];
    /* Portable popcount */
    while (b != 0U) {
      b &= (uint8_t)(b - 1U);
      bits++;
    }
  }
  return (uint8_t)((bits ^ 9U) & 0x0FU);
}

#ifdef __cplusplus
}
#endif

#endif /* SMDPS_PROTOCOL_H */
