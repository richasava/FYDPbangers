#include "hal_mock.h"
#include <string.h>

GPIO_TypeDef  MOCK_GPIOA  = {1};
GPIO_TypeDef  MOCK_GPIOB  = {2};
USART_TypeDef MOCK_USART1 = {1};
USART_TypeDef MOCK_USART2 = {2};

uint32_t hal_mock_rcc_gpioa_enables  = 0;
uint32_t hal_mock_rcc_usart1_enables = 0;

static uint32_t          g_tick_ms       = 0;
static HAL_StatusTypeDef g_uart_init_st  = HAL_OK;
static HAL_StatusTypeDef g_uart_tx_st    = HAL_OK;
static bool              g_uart_inited   = false;
static uint32_t          g_uart_baud     = 0;
static uint32_t          g_gpio_pins     = 0;
static uint32_t          g_gpio_alt      = 0;

static uint8_t           g_tx_buf[HAL_MOCK_TX_BUF_CAP];
static size_t            g_tx_len        = 0;
static uint32_t          g_tx_calls      = 0;
static uint8_t          *g_uart_rx_ptr   = NULL;
static uint16_t          g_uart_rx_size  = 0;

static hal_mock_uart_tx_hook_t g_tx_hook = NULL;
static void                   *g_tx_ctx  = NULL;

void hal_mock_reset(void)
{
    hal_mock_rcc_gpioa_enables  = 0;
    hal_mock_rcc_usart1_enables = 0;
    g_tick_ms      = 0;
    g_uart_init_st = HAL_OK;
    g_uart_tx_st   = HAL_OK;
    g_uart_inited  = false;
    g_uart_baud    = 0;
    g_gpio_pins    = 0;
    g_gpio_alt     = 0;
    g_tx_len       = 0;
    g_tx_calls     = 0;
    g_uart_rx_ptr  = NULL;
    g_uart_rx_size = 0;
    g_tx_hook      = NULL;
    g_tx_ctx       = NULL;
}

void hal_mock_set_tick(uint32_t tick_ms) { g_tick_ms = tick_ms; }
void hal_mock_advance_tick(uint32_t delta_ms) { g_tick_ms += delta_ms; }
void hal_mock_set_uart_init_status(HAL_StatusTypeDef status) { g_uart_init_st = status; }
void hal_mock_set_uart_tx_status(HAL_StatusTypeDef status) { g_uart_tx_st = status; }
void hal_mock_set_uart_tx_hook(hal_mock_uart_tx_hook_t hook, void *ctx)
{
    g_tx_hook = hook;
    g_tx_ctx  = ctx;
}

bool           hal_mock_uart_inited(void) { return g_uart_inited; }
uint32_t       hal_mock_uart_baud(void)   { return g_uart_baud; }
uint32_t       hal_mock_gpio_pins(void)   { return g_gpio_pins; }
uint32_t       hal_mock_gpio_alt(void)    { return g_gpio_alt; }
size_t         hal_mock_tx_len(void)      { return g_tx_len; }
const uint8_t *hal_mock_tx_data(void)     { return g_tx_buf; }
void           hal_mock_tx_clear(void)    { g_tx_len = 0; }
uint32_t       hal_mock_tx_calls(void)    { return g_tx_calls; }

void HAL_GPIO_Init(GPIO_TypeDef *GPIOx, GPIO_InitTypeDef *GPIO_Init)
{
    (void)GPIOx;
    if (GPIO_Init) {
        g_gpio_pins = GPIO_Init->Pin;
        g_gpio_alt  = GPIO_Init->Alternate;
    }
}

HAL_StatusTypeDef HAL_UART_Init(UART_HandleTypeDef *huart)
{
    if (!huart) {
        return HAL_ERROR;
    }
    if (g_uart_init_st == HAL_OK) {
        g_uart_inited = true;
        g_uart_baud   = huart->Init.BaudRate;
    }
    return g_uart_init_st;
}

HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *huart, const uint8_t *pData,
                                    uint16_t Size, uint32_t Timeout)
{
    (void)Timeout;
    g_tx_calls++;
    if (g_uart_tx_st != HAL_OK) {
        return g_uart_tx_st;
    }
    if (pData && Size > 0) {
        if (g_tx_len + Size <= HAL_MOCK_TX_BUF_CAP) {
            memcpy(g_tx_buf + g_tx_len, pData, Size);
            g_tx_len += Size;
        }
        if (g_tx_hook) {
            g_tx_hook(huart ? huart->Instance : NULL, pData, Size, g_tx_ctx);
        }
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *pData, uint16_t Size)
{
    if (!huart || !pData || Size == 0u || g_uart_init_st != HAL_OK) {
        return HAL_ERROR;
    }
    g_uart_rx_ptr = pData;
    g_uart_rx_size = Size;
    return HAL_OK;
}

void HAL_UART_IRQHandler(UART_HandleTypeDef *huart)
{
    (void)huart;
}

void HAL_NVIC_SetPriority(int IRQn, uint32_t PreemptPriority, uint32_t SubPriority)
{
    (void)IRQn;
    (void)PreemptPriority;
    (void)SubPriority;
}

void HAL_NVIC_EnableIRQ(int IRQn)
{
    (void)IRQn;
}

uint32_t HAL_GetTick(void) { return g_tick_ms; }
void HAL_Delay(uint32_t Delay) { g_tick_ms += Delay; }
