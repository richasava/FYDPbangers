/**
  ******************************************************************************
  * @file    wcl.c
  * @brief   Wireless Communication Layer - BAU (STM32) side.
  *
  * Owns USART1 (PA9 TX / PA10 RX @ 115200 baud).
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
#include "pb_decode.h"
#include <string.h>
#include <stdio.h>

/* Set to 1 to hex-dump each encoded frame over the debug console (USART2).
 * Turn off (0) once the link is confirmed working. */
#ifndef WCL_DEBUG_DUMP
#define WCL_DEBUG_DUMP  0
#endif

/* ---------- configuration ------------------------------------------------- */
/* Design target is 921600 (doc 3.2.4). On the breadboard, 921600 corrupts on
 * the jumper wiring (RX sees all-0x00), so the wired hop runs at 115200 for
 * bring-up. This is a wiring limit, not a design change: protobuf+COBS+MQTT and
 * the QoS split are unchanged, and 115200 adds ~1.5 ms/frame vs the 20-40 ms
 * Wi-Fi hop, so N1/N7 budgets are unaffected. Raise to 921600 on the final PCB.
 * NOTE: the ESP32 bridge STM32_BAUD must match this value. */
#define WCL_UART_BAUD     115200u
#define WCL_RX_QUEUE_CAP  8u     /* power of two for lock-free SPSC ISR->main ring */
#define WCL_RX_QUEUE_MASK (WCL_RX_QUEUE_CAP - 1u)

/* USART1 handle -- owned entirely by this module, never declared in main.c */
static UART_HandleTypeDef hwcl;
static uint8_t            uart_rx_byte = 0u;
static volatile bool      uart_rx_armed = false;

/* Monotonic frame sequence counter */
static uint32_t wcl_seq = 0;

/* Active outbound transport (UART default; USB CDC fallback optional) */
static wcl_transport_mode_t wcl_transport = WCL_TRANSPORT_UART;
static wcl_tx_fn_t          wcl_cdc_tx_fn = NULL;
static void                *wcl_cdc_ctx   = NULL;

/* Encode/frame scratch buffers (static = no stack pressure in the loop) */
static uint8_t pb_buf   [alive_BiometricFrame_size];
static uint8_t cobs_buf [cobs_encode_bufsize(alive_BiometricFrame_size) + 1u];

/* Inbound COBS+protobuf RX state for alive.HapticCommand (SPSC: ISR writes tail, main writes head) */
static uint8_t rx_cobs_buf[cobs_encode_bufsize(alive_HapticCommand_size) + 4u];
static size_t  rx_cobs_len = 0u;
static bool    rx_dropping = false;

static alive_HapticCommand rx_queue[WCL_RX_QUEUE_CAP];
static volatile uint8_t    rx_q_head = 0u;
static volatile uint8_t    rx_q_tail = 0u;

static wcl_stats_t wcl_stats = {0};

/* ---------- USART1 init ---------------------------------------------------- */
/* Done by hand (not CubeMX) so regenerating the .ioc won't clobber this.      */
static bool wcl_uart_arm_rx(void)
{
    if (HAL_UART_Receive_IT(&hwcl, &uart_rx_byte, 1u) != HAL_OK) {
        uart_rx_armed = false;
        return false;
    }
    uart_rx_armed = true;
    wcl_stats.rx_restarts++;
    return true;
}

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

    if (HAL_UART_Init(&hwcl) != HAL_OK) {
        return false;
    }

    HAL_NVIC_SetPriority(USART1_IRQn, 5u, 0u);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
    return wcl_uart_arm_rx();
}

/* ---------- public API ---------------------------------------------------- */

bool WCL_Init(void)
{
    wcl_seq       = 0;
    wcl_transport = WCL_TRANSPORT_UART;
    wcl_cdc_tx_fn = NULL;
    wcl_cdc_ctx   = NULL;
    rx_cobs_len   = 0u;
    rx_dropping   = false;
    rx_q_head     = 0u;
    rx_q_tail     = 0u;
    uart_rx_armed = false;
    memset(&wcl_stats, 0, sizeof(wcl_stats));

    bool ok = wcl_uart_init();
#if WCL_DEBUG_DUMP
    printf("WCL_Init: USART1 configured @ %u baud (compiled)\r\n",
           (unsigned)WCL_UART_BAUD);
#endif
    return ok;
}

void WCL_UART_IRQHandler(void)
{
    HAL_UART_IRQHandler(&hwcl);
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart != &hwcl) {
        return;
    }

    uart_rx_armed = false;
    WCL_RxByte(uart_rx_byte);
    (void)wcl_uart_arm_rx();
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart != &hwcl) {
        return;
    }

    uart_rx_armed = false;
    rx_cobs_len = 0u;
    rx_dropping = true;  /* Discard the damaged suffix through the next delimiter. */
    wcl_stats.rx_uart_err++;
    (void)wcl_uart_arm_rx();
}

void WCL_SetTransport(wcl_transport_mode_t mode, wcl_tx_fn_t cdc_tx_fn, void *ctx)
{
    if (mode == WCL_TRANSPORT_USB_CDC && cdc_tx_fn != NULL) {
        wcl_transport = WCL_TRANSPORT_USB_CDC;
        wcl_cdc_tx_fn = cdc_tx_fn;
        wcl_cdc_ctx   = ctx;
    } else {
        wcl_transport = WCL_TRANSPORT_UART;
        wcl_cdc_tx_fn = NULL;
        wcl_cdc_ctx   = NULL;
    }
}

wcl_transport_mode_t WCL_GetTransport(void)
{
    return wcl_transport;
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
        wcl_stats.tx_fail++;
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

    /* 4. Transmit over active transport (USART1 default, or USB CDC fallback) */
    bool ok = false;
    if (wcl_transport == WCL_TRANSPORT_USB_CDC && wcl_cdc_tx_fn != NULL) {
        ok = wcl_cdc_tx_fn(cobs_buf, n, wcl_cdc_ctx);
    } else {
        if (!uart_rx_armed) {
            (void)wcl_uart_arm_rx();
        }
        ok = (HAL_UART_Transmit(&hwcl, cobs_buf, (uint16_t)n, 20) == HAL_OK);
    }

    if (ok) {
        wcl_stats.tx_ok++;
    } else {
        wcl_stats.tx_fail++;
    }
    return ok;
}

void WCL_RxByte(uint8_t byte)
{
    if (byte == 0x00u) {
        if (!rx_dropping && rx_cobs_len > 0u) {
            uint8_t decoded[alive_HapticCommand_size];
            /* COBS({0x01}) is a valid 0-byte proto3 message (all-default zero fields, e.g. stop cmd) */
            bool is_empty_proto = (rx_cobs_len == 1u && rx_cobs_buf[0] == 0x01u);
            size_t dlen = is_empty_proto
                ? 0u
                : cobs_decode_max(rx_cobs_buf, rx_cobs_len, decoded, sizeof(decoded));

            if (!is_empty_proto && dlen == 0u) {
                wcl_stats.rx_cobs_err++;
            } else {
                alive_HapticCommand cmd = alive_HapticCommand_init_zero;
                bool pb_ok = true;
                if (dlen > 0u) {
                    pb_istream_t is = pb_istream_from_buffer(decoded, dlen);
                    pb_ok = pb_decode(&is, alive_HapticCommand_fields, &cmd);
                }
                if (!pb_ok) {
                    wcl_stats.rx_pb_err++;
                } else {
                    /* Lock-free SPSC push: producer only writes tail, drops newest if full */
                    uint8_t tail = rx_q_tail;
                    uint8_t head = rx_q_head;
                    if ((uint8_t)(tail - head) >= WCL_RX_QUEUE_CAP) {
                        wcl_stats.rx_overflow++;
                    } else {
                        rx_queue[tail & WCL_RX_QUEUE_MASK] = cmd;
                        rx_q_tail = (uint8_t)(tail + 1u);
                        wcl_stats.rx_ok++;
                    }
                }
            }
        }
        rx_cobs_len = 0u;
        rx_dropping = false;
        return;
    }

    if (rx_dropping) {
        return;
    }

    if (rx_cobs_len < sizeof(rx_cobs_buf)) {
        rx_cobs_buf[rx_cobs_len++] = byte;
    } else {
        rx_cobs_len = 0u;
        rx_dropping = true;
        wcl_stats.rx_overflow++;
    }
}

bool WCL_PollHapticCommand(uint32_t *event_id, uint32_t *intensity, uint32_t *duration_ms)
{
    uint8_t head = rx_q_head;
    uint8_t tail = rx_q_tail;
    if (head == tail) {
        return false;
    }
    alive_HapticCommand cmd = rx_queue[head & WCL_RX_QUEUE_MASK];
    rx_q_head = (uint8_t)(head + 1u);

    if (event_id)    *event_id    = cmd.event_id;
    if (intensity)   *intensity   = cmd.intensity;
    if (duration_ms) *duration_ms = cmd.duration_ms;
    return true;
}

void WCL_GetStats(wcl_stats_t *out_stats)
{
    if (!out_stats) {
        return;
    }
    *out_stats = wcl_stats;
}
