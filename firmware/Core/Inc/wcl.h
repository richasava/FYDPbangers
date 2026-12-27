/**
  ******************************************************************************
  * @file    wcl.h
  * @brief   Wireless Communication Layer - BAU (STM32) side.
  *
  * Owns USART1 (PA9 TX / PA10 RX @ 921600 baud), the UART bridge to the ESP32.
  * Encodes biometric samples as protobuf (nanopb), COBS-frames them, and streams
  * them to the ESP32, which republishes over MQTT to the host broker.
  *
  * Debug printf stays on USART2 (ST-Link VCP); this module never touches it.
  ******************************************************************************
  */
#ifndef WCL_H
#define WCL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    WCL_TRANSPORT_UART = 0,
    WCL_TRANSPORT_USB_CDC = 1
} wcl_transport_mode_t;

/** Optional transport transmit callback (used for USB CDC fallback). */
typedef bool (*wcl_tx_fn_t)(const uint8_t *data, size_t len, void *ctx);

typedef struct {
    uint32_t tx_ok;
    uint32_t tx_fail;
    uint32_t rx_ok;
    uint32_t rx_cobs_err;
    uint32_t rx_pb_err;
    uint32_t rx_overflow;
    uint32_t rx_uart_err;
    uint32_t rx_restarts;
} wcl_stats_t;

/**
 * @brief Configure USART1 (PA9/PA10) and internal WCL state.
 *        Call once after HAL_Init() / SystemClock_Config().
 * @return true on success.
 */
bool WCL_Init(void);

/**
 * @brief Switch active outbound transport between USART1 (ESP32) and USB CDC fallback.
 *        Passing WCL_TRANSPORT_UART reverts to USART1.
 */
void WCL_SetTransport(wcl_transport_mode_t mode, wcl_tx_fn_t cdc_tx_fn, void *ctx);

/** Query the currently active transport mode. */
wcl_transport_mode_t WCL_GetTransport(void);

/**
 * @brief Encode one biometric frame and transmit it to the ESP32 (or USB CDC fallback).
 *
 * Channels that are not yet implemented should be passed with their *_valid
 * flag false; the AGE will ignore them. During BAU bring-up only motion is
 * live, so call e.g. WCL_SendBiometricFrame(roll, pitch, yaw, true, 0, false, 0, false).
 *
 * @param roll,pitch,yaw  Euler angles in degrees.
 * @param imu_valid       true once IMU fusion is producing usable angles.
 * @param hr_bpm          heart rate; ignored unless hr_valid.
 * @param hr_valid        true once the PPG channel is live.
 * @param gsr             normalized skin conductance; ignored unless gsr_valid.
 * @param gsr_valid       true once the GSR channel is live.
 * @return true if the frame was encoded and handed to the active transport.
 */
bool WCL_SendBiometricFrame(float roll, float pitch, float yaw, bool imu_valid,
                            float hr_bpm, bool hr_valid,
                            float gsr, bool gsr_valid);

/**
 * @brief Feed one received byte from USART1 / USB CDC into the COBS+protobuf RX state machine.
 *        Complete valid alive.HapticCommand frames are queued for WCL_PollHapticCommand().
 */
void WCL_RxByte(uint8_t byte);

/**
 * @brief Pop the oldest decoded inbound HapticCommand, if any.
 * @return true if a command was dequeued into the output parameters.
 */
bool WCL_PollHapticCommand(uint32_t *event_id, uint32_t *intensity, uint32_t *duration_ms);

/** Route the USART1 interrupt into the WCL-owned HAL handle. */
void WCL_UART_IRQHandler(void);

/** Copy current TX/RX counters for diagnostics and verification. */
void WCL_GetStats(wcl_stats_t *out_stats);

#ifdef __cplusplus
}
#endif

#endif /* WCL_H */
