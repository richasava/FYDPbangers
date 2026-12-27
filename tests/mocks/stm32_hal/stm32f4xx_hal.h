#ifndef STM32F4XX_HAL_H_MOCK
#define STM32F4XX_HAL_H_MOCK

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    HAL_OK      = 0x00U,
    HAL_ERROR   = 0x01U,
    HAL_BUSY    = 0x02U,
    HAL_TIMEOUT = 0x03U
} HAL_StatusTypeDef;

/* Minimal peripheral instance sentinels */
typedef struct { uint32_t dummy; } GPIO_TypeDef;
typedef struct { uint32_t dummy; } USART_TypeDef;

extern GPIO_TypeDef  MOCK_GPIOA;
extern GPIO_TypeDef  MOCK_GPIOB;
extern USART_TypeDef MOCK_USART1;
extern USART_TypeDef MOCK_USART2;

#define GPIOA  (&MOCK_GPIOA)
#define GPIOB  (&MOCK_GPIOB)
#define USART1 (&MOCK_USART1)
#define USART2 (&MOCK_USART2)
#define USART1_IRQn 37

#define GPIO_PIN_8   ((uint16_t)0x0100U)
#define GPIO_PIN_9   ((uint16_t)0x0200U)
#define GPIO_PIN_10  ((uint16_t)0x0400U)

#define GPIO_MODE_AF_PP          0x02U
#define GPIO_PULLUP              0x01U
#define GPIO_SPEED_FREQ_VERY_HIGH 0x03U
#define GPIO_AF7_USART1          0x07U

#define UART_WORDLENGTH_8B       0x00U
#define UART_STOPBITS_1          0x00U
#define UART_PARITY_NONE         0x00U
#define UART_MODE_TX_RX          0x0CU
#define UART_HWCONTROL_NONE      0x00U
#define UART_OVERSAMPLING_16     0x00U

#define __HAL_RCC_GPIOA_CLK_ENABLE()  do { hal_mock_rcc_gpioa_enables++; } while (0)
#define __HAL_RCC_USART1_CLK_ENABLE() do { hal_mock_rcc_usart1_enables++; } while (0)

typedef struct {
    uint32_t Pin;
    uint32_t Mode;
    uint32_t Pull;
    uint32_t Speed;
    uint32_t Alternate;
} GPIO_InitTypeDef;

typedef struct {
    uint32_t BaudRate;
    uint32_t WordLength;
    uint32_t StopBits;
    uint32_t Parity;
    uint32_t Mode;
    uint32_t HwFlowCtl;
    uint32_t OverSampling;
} UART_InitTypeDef;

typedef struct {
    USART_TypeDef   *Instance;
    UART_InitTypeDef Init;
} UART_HandleTypeDef;

extern uint32_t hal_mock_rcc_gpioa_enables;
extern uint32_t hal_mock_rcc_usart1_enables;

void              HAL_GPIO_Init(GPIO_TypeDef *GPIOx, GPIO_InitTypeDef *GPIO_Init);
HAL_StatusTypeDef HAL_UART_Init(UART_HandleTypeDef *huart);
HAL_StatusTypeDef HAL_UART_Transmit(UART_HandleTypeDef *huart, const uint8_t *pData,
                                    uint16_t Size, uint32_t Timeout);
HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *pData, uint16_t Size);
void              HAL_UART_IRQHandler(UART_HandleTypeDef *huart);
void              HAL_NVIC_SetPriority(int IRQn, uint32_t PreemptPriority, uint32_t SubPriority);
void              HAL_NVIC_EnableIRQ(int IRQn);
uint32_t          HAL_GetTick(void);
void              HAL_Delay(uint32_t Delay);

#ifdef __cplusplus
}
#endif

#endif /* STM32F4XX_HAL_H_MOCK */
