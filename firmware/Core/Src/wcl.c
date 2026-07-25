/**
  ******************************************************************************
  * @file    wcl.c
  * @brief   Wireless Communication Layer - BAU (STM32) side.
  *
  * Owns USART1 (PA9 TX / PA10 RX @ 921600 baud).
  * Encodes BiometricFrame as protobuf (nanopb), COBS-frames it, transmits to ESP32.
  * ESP32 decodes and republishes over MQTT to the host broker.
  *
  * Debug printf stays on USART2 (ST-Link VCP) -- this file never touches it.
  ******************************************************************************
  */
#include "wcl.h"
#include "main.h"
#include "cobs.h"
#include "alive.pb.h"
#include "pb_encode.h"
#include <string.h>
#include <stdio.h>

/* Set to 1 to hex-dump each encoded frame over the debug console (USART2).
 * Turn off (0) once the link is confirmed working. */
#define WCL_DEBUG_DUMP  1

/* ---------- configuration ------------------------------------------------- */
/* Design target is 921600 (doc 3.2.4). On the breadboard, 921600 corrupts on
 * the jumper wiring (RX sees all-0x00), so the wired hop runs at 115200 for
 * bring-up. This is a wiring limit, not a design change: protobuf+COBS+MQTT and
 * the QoS split are unchanged, and 115200 adds ~1.5 ms/frame vs the 20-40 ms
 * Wi-Fi hop, so N1/N7 budgets are unaffected. Raise to 921600 on the final PCB.
 * NOTE: the ESP32 bridge STM32_BAUD must match this value. */
#define WCL_UART_BAUD   115200u

/* USART1 handle -- owned entirely by this module, never declared in main.c */
static UART_HandleTypeDef hwcl;

/* Monotonic frame sequence counter */
static uint32_t wcl_seq = 0;

/* Encode/frame scratch buffers (static = no stack pressure in the loop) */
static uint8_t pb_buf   [alive_BiometricFrame_size];
static uint8_t cobs_buf [cobs_encode_bufsize(alive_BiometricFrame_size) + 1u];

/* ---------- USART1 init ---------------------------------------------------- */
/* Done by hand (not CubeMX) so regenerating the .ioc won't clobber this.      */
static bool wcl_uart_init(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART1_CLK_ENABLE();

    GPIO_InitTypeDef gpio = {0};
    gpio.Pin       = GPIO_PIN_9 | GPIO_PIN_10;   /* PA9=TX, PA10=RX */
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &gpio);

    hwcl.Instance          = USART1;
    hwcl.Init.BaudRate     = WCL_UART_BAUD;
    hwcl.Init.WordLength   = UART_WORDLENGTH_8B;
    hwcl.Init.StopBits     = UART_STOPBITS_1;
    hwcl.Init.Parity       = UART_PARITY_NONE;
    hwcl.Init.Mode         = UART_MODE_TX_RX;
    hwcl.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    hwcl.Init.OverSampling = UART_OVERSAMPLING_16;

    return (HAL_UART_Init(&hwcl) == HAL_OK);
}

/* ---------- public API ---------------------------------------------------- */

bool WCL_Init(void)
{
    wcl_seq = 0;
    bool ok = wcl_uart_init();
#if WCL_DEBUG_DUMP
    printf("WCL_Init: USART1 configured @ %u baud (compiled)\r\n",
           (unsigned)WCL_UART_BAUD);
#endif
    return ok;
}

bool WCL_SendBiometricFrame(float roll,  float pitch, float yaw,  bool imu_valid,
                            float hr,    bool  hr_valid,
                            float gsr,   bool  gsr_valid)
{
    /* 1. Fill protobuf struct */
    alive_BiometricFrame f = alive_BiometricFrame_init_zero;
    f.seq             = wcl_seq++;
    f.timestamp_ms    = HAL_GetTick();
    f.imu_roll        = roll;
    f.imu_pitch       = pitch;
    f.imu_yaw         = yaw;
    f.imu_valid       = imu_valid;
    f.hr_bpm          = hr;
    f.hr_valid        = hr_valid;
    f.gsr_conductance = gsr;
    f.gsr_valid       = gsr_valid;

    /* 2. Protobuf encode into pb_buf */
    pb_ostream_t os = pb_ostream_from_buffer(pb_buf, sizeof(pb_buf));
    if (!pb_encode(&os, alive_BiometricFrame_fields, &f)) {
#if WCL_DEBUG_DUMP
        printf("WCL: pb_encode FAILED: %s\r\n", PB_GET_ERROR(&os));
#endif
        return false;
    }

    /* 3. COBS encode, then append 0x00 delimiter */
    size_t n = cobs_encode(pb_buf, os.bytes_written, cobs_buf);
    cobs_buf[n++] = 0x00u;

#if WCL_DEBUG_DUMP
    printf("WCL: pb_len=%u frame_len=%u  bytes:", (unsigned)os.bytes_written, (unsigned)n);
    for (size_t i = 0; i < n; i++) printf(" %02X", cobs_buf[i]);
    printf("\r\n");
#endif

    /* 4. Blocking UART TX (~0.4 ms at 921600 baud for a 45-byte frame) */
    return (HAL_UART_Transmit(&hwcl, cobs_buf, (uint16_t)n, 20) == HAL_OK);
}
