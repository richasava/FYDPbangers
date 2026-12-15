#ifndef ALIVE_HAL_MOCK_H
#define ALIVE_HAL_MOCK_H

#include "stm32f4xx_hal.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HAL_MOCK_TX_BUF_CAP 65536u

typedef void (*hal_mock_uart_tx_hook_t)(USART_TypeDef *inst,
                                        const uint8_t *data,
                                        size_t len,
                                        void *ctx);

void     hal_mock_reset(void);
void     hal_mock_set_tick(uint32_t tick_ms);
void     hal_mock_advance_tick(uint32_t delta_ms);
void     hal_mock_set_uart_init_status(HAL_StatusTypeDef status);
void     hal_mock_set_uart_tx_status(HAL_StatusTypeDef status);
void     hal_mock_set_uart_tx_hook(hal_mock_uart_tx_hook_t hook, void *ctx);

/* Inspection helpers */
bool     hal_mock_uart_inited(void);
uint32_t hal_mock_uart_baud(void);
uint32_t hal_mock_gpio_pins(void);
uint32_t hal_mock_gpio_alt(void);

size_t         hal_mock_tx_len(void);
const uint8_t *hal_mock_tx_data(void);
void           hal_mock_tx_clear(void);
uint32_t       hal_mock_tx_calls(void);

#ifdef __cplusplus
}
#endif

#endif /* ALIVE_HAL_MOCK_H */
