/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "wcl.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define MPU_ADDR        (0x68 << 1)
#define REG_WHO_AM_I    0x75
#define REG_PWR_MGMT1   0x6B
#define REG_PWR_MGMT2   0x6C
#define REG_SIGNAL_RST  0x68        // signal path reset
#define REG_ACCEL_XOUT  0x3B
#define REG_GYRO_XOUT   0x43

#define ACCEL_LSB_PER_G   16384.0f  // AFS_SEL=0 -> +/-2g
#define GYRO_LSB_PER_DPS  131.0f    // FS_SEL=0  -> +/-250 deg/s

/* MAX30102 PPG / pulse-oximeter (I2C, shares bus with MPU) */
#define MAX_ADDR        (0x57 << 1) // HAL 8-bit address = 0xAE
#define MAX_REG_PARTID  0xFF        // Part ID register (WHO_AM_I equivalent)
#define MAX_PARTID      0x15        // expected Part ID value
#define MAX_REG_REV     0xFE        // Revision ID register

#define SAMPLE_PERIOD_MS  10        // 100 Hz IMU (N2: minimum 100 Hz)
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;

UART_HandleTypeDef huart2;  /* USART2: debug output to ST-Link VCP */
/* USART1 (PA9/PA10 @ 115200) is owned entirely by wcl.c / WCL_Init() */

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_USART2_UART_Init(void);
/* USART1 init handled inside wcl.c / WCL_Init() */
/* USER CODE BEGIN PFP */
void i2c_bus_recover(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
#include <stdio.h>
#include <math.h>
#include <string.h>

/* Debug output → USART2 (ST-Link VCP). Never touches the ESP32 link. */
int __io_putchar(int ch) {
    HAL_UART_Transmit(&huart2, (uint8_t *)&ch, 1, HAL_MAX_DELAY);
    return ch;
}

/**
 * @brief  Full MPU-6050 init sequence.
 *         - Resets signal paths
 *         - Clears sleep bit
 *         - Selects gyro PLL clock (more stable than the RC default)
 *         - Disables temperature sensor (not needed, reduces noise on bus)
 * @return HAL_OK if WHO_AM_I confirms 0x68
 */
static HAL_StatusTypeDef mpu_init(void)
{
    uint8_t val;
    HAL_StatusTypeDef st;

    // 1. Reset signal paths (clears any latched fault from a power glitch)
    val = 0x07;
    st = HAL_I2C_Mem_Write(&hi2c1, MPU_ADDR, REG_SIGNAL_RST, 1, &val, 1, 20);
    if (st != HAL_OK) return st;
    HAL_Delay(10);

    // 2. Wake from sleep, select gyro PLL clock source (CLKSEL = 1)
    //    Bit7=0 (no sleep), Bit2:0=001 (PLL with X-gyro reference)
    val = 0x01;
    st = HAL_I2C_Mem_Write(&hi2c1, MPU_ADDR, REG_PWR_MGMT1, 1, &val, 1, 20);
    if (st != HAL_OK) return st;
    HAL_Delay(30);  // PLL needs ~30 ms to stabilise

    // 3. Confirm identity
    val = 0;
    HAL_I2C_Mem_Read(&hi2c1, MPU_ADDR, REG_WHO_AM_I, 1, &val, 1, 20);
    if (val != 0x68) return HAL_ERROR;

    return HAL_OK;
}

/**
 * @brief  Read accel + gyro in one 14-byte I2C burst from 0x3B.
 *         Layout: AX AY AZ (6) | TEMP (2) | GX GY GZ (6).
 * @return 1 on success, 0 on I2C error or all-zero (sensor asleep).
 */
static int mpu_read_all(int16_t *ax, int16_t *ay, int16_t *az,
                        int16_t *gx, int16_t *gy, int16_t *gz)
{
    uint8_t buf[14];
    HAL_StatusTypeDef st = HAL_I2C_Mem_Read(
        &hi2c1, MPU_ADDR, REG_ACCEL_XOUT, 1, buf, 14, 20);
    if (st != HAL_OK) return 0;

    if (!buf[0] && !buf[1] && !buf[2] && !buf[3] && !buf[4] && !buf[5])
        return 0;   // accel all-zero => sensor reset to sleep

    *ax = (int16_t)((buf[0]  << 8) | buf[1]);
    *ay = (int16_t)((buf[2]  << 8) | buf[3]);
    *az = (int16_t)((buf[4]  << 8) | buf[5]);
    // buf[6],buf[7] = temperature (unused)
    *gx = (int16_t)((buf[8]  << 8) | buf[9]);
    *gy = (int16_t)((buf[10] << 8) | buf[11]);
    *gz = (int16_t)((buf[12] << 8) | buf[13]);
    return 1;
}

/* ---- I2C bus scanner (diagnostic) ---------------------------------------- */

/**
 * @brief  Probe every 7-bit I2C address and print which ones ACK.
 *         Use during bring-up to confirm a sensor is physically on the bus.
 *         Expect 0x68 (MPU-6050) and 0x57 (MAX30102) when both are wired.
 */
static void i2c_scan(void)
{
    printf("I2C scan:");
    for (uint8_t addr = 1; addr < 128; addr++) {
        if (HAL_I2C_IsDeviceReady(&hi2c1, (uint16_t)(addr << 1), 2, 5) == HAL_OK) {
            printf(" 0x%02X", addr);
        }
    }
    printf("  (done)\r\n");
}

/* ---- MAX30102 PPG bring-up ----------------------------------------------- */

/**
 * @brief  Probe the MAX30102 by reading its Part ID register (WHO_AM_I).
 *         Confirms the sensor is present and responding on I2C before any
 *         streaming/FIFO configuration is added.
 * @return 1 if PART_ID reads the expected 0x15, else 0.
 */
static int max30102_probe(void)
{
    uint8_t id = 0, rev = 0;
    HAL_StatusTypeDef st =
        HAL_I2C_Mem_Read(&hi2c1, MAX_ADDR, MAX_REG_PARTID, 1, &id, 1, 100);
    if (st != HAL_OK) {
        printf("MAX30102 I2C error (no ACK at 0x57) - check wiring/pullups\r\n");
        return 0;
    }
    HAL_I2C_Mem_Read(&hi2c1, MAX_ADDR, MAX_REG_REV, 1, &rev, 1, 100);
    printf("MAX30102 PART_ID=0x%02X (expect 0x15), REV_ID=0x%02X\r\n", id, rev);
    return (id == MAX_PARTID);
}

/* ---- IMU conditioning: calibration + complementary filter (F4, F8) ------- */

/* Per-session accel zero-offset (roll/pitch) captured at rest. */
static float roll_offset  = 0.0f;
static float pitch_offset = 0.0f;

/* Per-session gyro zero-rate bias (deg/s) captured at rest. Critical for yaw:
 * without it, the ~20 deg/s datasheet bias integrates to 1200 deg/min of drift
 * (doc 3.1.5), so this bias-estimation step is mandatory, not optional. */
static float gx_bias = 0.0f;
static float gy_bias = 0.0f;
static float gz_bias = 0.0f;

/* Fused orientation state, held between samples (degrees). */
static float roll_filt  = 0.0f;
static float pitch_filt = 0.0f;
static float yaw_filt   = 0.0f;   /* short-term-relative, starts at 0 */

/* Complementary-filter weight. The gyro gives fast, smooth response; the
 * accelerometer (gravity) is drift-free and corrects roll/pitch back to truth.
 * At 10 Hz, 0.98 corrects too slowly (~5 s constant) so residual gyro bias makes
 * roll creep while still. 0.95 anchors roll/pitch to gravity ~2.6x faster and
 * cuts the steady-state bias offset by the same factor, so the stream is stable
 * at rest while still tracking real motion. Lower further (0.90) if it still
 * creeps; raise toward 0.98 only if accel noise during motion is a problem. */
#define COMP_ALPHA  0.95f

/* Yaw zero-rate deadband (deg/s). Yaw has no absolute reference (doc 3.1.5), so
 * residual gyro bias would make it creep while stationary. Below this threshold
 * the rate is treated as noise and NOT integrated, so yaw holds steady at rest
 * and only tracks deliberate turns. Trade-off: rotations slower than this are
 * ignored - fine for gesture/turn input, which is yaw's scoped use. */
#define YAW_DEADBAND_DPS  1.5f

/* Compute gravity-referenced roll/pitch from one accel sample (degrees). */
static void mpu_accel_to_tilt(int16_t ax, int16_t ay, int16_t az,
                              float *roll, float *pitch)
{
    float axg = ax / ACCEL_LSB_PER_G;
    float ayg = ay / ACCEL_LSB_PER_G;
    float azg = az / ACCEL_LSB_PER_G;
    *roll  = atan2f(ayg, azg)                        * 57.2958f;
    *pitch = atan2f(-axg, sqrtf(ayg*ayg + azg*azg))  * 57.2958f;
}

/**
 * @brief  Baseline calibration (F4). At rest, averages N samples to capture:
 *           - accel roll/pitch zero-offset (so rest reads 0 deg)
 *           - gyro X/Y/Z zero-rate bias (so integration doesn't drift)
 *         Seeds the fused state to 0. Must be held still during this window.
 * @return 1 on success.
 */
static int imu_calibrate(uint16_t samples)
{
    float roll_sum = 0.0f, pitch_sum = 0.0f;
    float gx_sum = 0.0f, gy_sum = 0.0f, gz_sum = 0.0f;
    uint16_t got = 0;

    printf("Calibrating IMU - hold still...\r\n");
    for (uint16_t i = 0; i < samples; i++) {
        int16_t ax, ay, az, gx, gy, gz;
        if (mpu_read_all(&ax, &ay, &az, &gx, &gy, &gz)) {
            float r, p;
            mpu_accel_to_tilt(ax, ay, az, &r, &p);
            roll_sum  += r;
            pitch_sum += p;
            gx_sum += gx;
            gy_sum += gy;
            gz_sum += gz;
            got++;
        }
        HAL_Delay(5);
    }
    if (got < (samples * 9u) / 10u || got == 0u) return 0;

    roll_offset  = roll_sum  / got;
    pitch_offset = pitch_sum / got;
    gx_bias = (gx_sum / got) / GYRO_LSB_PER_DPS;   /* deg/s */
    gy_bias = (gy_sum / got) / GYRO_LSB_PER_DPS;
    gz_bias = (gz_sum / got) / GYRO_LSB_PER_DPS;

    roll_filt = 0.0f;
    pitch_filt = 0.0f;
    yaw_filt = 0.0f;

    printf("Calib done: roll_off=%.1f pitch_off=%.1f  gz_bias=%.2f deg/s (%u)\r\n",
           roll_offset, pitch_offset, gz_bias, got);
    return 1;
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_I2C1_Init();
  MX_USART2_UART_Init();
  /* USART1 comes up in WCL_Init() below */
  /* USER CODE BEGIN 2 */
  printf("\r\n--- ALIVE BAU bring-up ---\r\n");

  // Attempt MPU init; retry until it succeeds (handles cold-start I2C issues).
  while (mpu_init() != HAL_OK) {
      printf("MPU unavailable - check wiring and pullups\r\n");
      i2c_bus_recover();
      HAL_Delay(1000);
  }
  printf("MPU-6050 OK (WHO_AM_I=0x68, gyro PLL clock)\r\n");

  // Scan the I2C bus - shows every device that ACKs (expect 0x68 and 0x57).
  i2c_scan();

  // MAX30102 PPG bring-up: confirm the sensor answers on I2C (Part ID = 0x15).
  if (max30102_probe()) {
      printf("MAX30102 OK (PPG sensor detected)\r\n");
  } else {
      printf("MAX30102 not found - check wiring / 0x57 address\r\n");
  }

  while (!WCL_Init()) {
      printf("WCL init failed - retrying\r\n");
      HAL_Delay(1000);
  }

  // Avoid publishing a valid pose after an interrupted startup calibration.
  while (!imu_calibrate(100)) {
      printf("Insufficient rest samples - check sensor and hold still\r\n");
      i2c_bus_recover();
      HAL_Delay(1000);
      (void)mpu_init();
  }

  printf("Streaming calibrated + filtered frames over USART1 -> ESP32\r\n");
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  uint32_t consec_failures = 0;
  uint32_t last_tick = HAL_GetTick();
  uint32_t last_tx_error_log = 0;
  uint32_t next_sample = last_tick;
  uint32_t last_fault_log = 0u;

  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    int16_t ax, ay, az, gx, gy, gz;

    // Include I2C and transmission in the 10 ms budget. Drop missed slots
    // after a stall instead of sending a burst of back-to-back samples.
    const uint32_t start = HAL_GetTick();
    if ((int32_t)(start - next_sample) < 0) {
        __WFI();
        continue;
    }
    next_sample = start + SAMPLE_PERIOD_MS;

    if (!mpu_read_all(&ax, &ay, &az, &gx, &gy, &gz)) {
        if (consec_failures++ == 0u || start - last_fault_log >= 1000u) {
            last_fault_log = start;
            (void)WCL_SendBiometricFrame(0,0,0,false,0,false,0,false);
            printf("IMU unavailable - retrying\r\n");
        }
        i2c_bus_recover();
        HAL_Delay(10);
        (void)mpu_init();
        HAL_Delay(5);
        last_tick = HAL_GetTick();
        continue;
    }
    const bool resumed = consec_failures != 0u;
    consec_failures = 0;

    // Elapsed time since last sample (seconds) for gyro integration.
    uint32_t now = HAL_GetTick();
    float dt = (now - last_tick) / 1000.0f;
    last_tick = now;
    if (dt <= 0.0f) dt = SAMPLE_PERIOD_MS / 1000.0f;

    // 1. Accelerometer: absolute gravity-referenced tilt, calibrated to rest=0
    float accel_roll, accel_pitch;
    mpu_accel_to_tilt(ax, ay, az, &accel_roll, &accel_pitch);
    accel_roll  -= roll_offset;
    accel_pitch -= pitch_offset;

    if (resumed) {
        // Old tilt is stale. Preserve the original rest calibration.
        roll_filt = accel_roll;
        pitch_filt = accel_pitch;
    }

    // 2. Gyro: bias-corrected angular rates (deg/s)
    float gyro_roll_rate  = (gx / GYRO_LSB_PER_DPS) - gx_bias;
    float gyro_pitch_rate = (gy / GYRO_LSB_PER_DPS) - gy_bias;
    float gyro_yaw_rate   = (gz / GYRO_LSB_PER_DPS) - gz_bias;

    // 3. Complementary filter (F8): gyro gives fast, drift-free-short-term
    //    response; accel slowly corrects roll/pitch so they never drift.
    roll_filt  = COMP_ALPHA * (roll_filt  + gyro_roll_rate  * dt)
               + (1.0f - COMP_ALPHA) * accel_roll;
    pitch_filt = COMP_ALPHA * (pitch_filt + gyro_pitch_rate * dt)
               + (1.0f - COMP_ALPHA) * accel_pitch;

    // 4. Yaw: gyro integration with a zero-rate deadband. No gravity reference
    //    exists on a 6-axis IMU (doc 3.1.5), so residual bias would creep at
    //    rest; ignoring sub-threshold rates keeps yaw steady when still and
    //    only integrates real turns. Still short-term-relative over long spins.
    if (fabsf(gyro_yaw_rate) > YAW_DEADBAND_DPS) {
        yaw_filt += gyro_yaw_rate * dt;
    }

    // 5. Send fused frame to ESP32 (protobuf + COBS). All motion now live.
    if (!WCL_SendBiometricFrame(roll_filt, pitch_filt, yaw_filt, /*imu_valid=*/true,
                                0.0f, /*hr_valid=*/false,
                                0.0f, /*gsr_valid=*/false)) {
        if ((now - last_tx_error_log) >= 1000u) {
            printf("WCL tx unavailable; retrying\r\n");
            last_tx_error_log = now;
        }
    }

  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE2);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 84;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2C1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2C1_Init(void)
{

  /* USER CODE BEGIN I2C1_Init 0 */

  /* USER CODE END I2C1_Init 0 */

  /* USER CODE BEGIN I2C1_Init 1 */

  /* USER CODE END I2C1_Init 1 */
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 100000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

}

/**
  * @brief USART2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{

  /* USER CODE BEGIN USART2_Init 0 */

  /* USER CODE END USART2_Init 0 */

  /* USER CODE BEGIN USART2_Init 1 */

  /* USER CODE END USART2_Init 1 */
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART2_Init 2 */

  /* USER CODE END USART2_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
void i2c_bus_recover(void) {
    __HAL_RCC_GPIOB_CLK_ENABLE();
    HAL_I2C_DeInit(&hi2c1);
    GPIO_InitTypeDef g = {0};
    g.Pin = GPIO_PIN_8 | GPIO_PIN_9;
    g.Mode = GPIO_MODE_OUTPUT_OD;
    g.Pull = GPIO_PULLUP;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOB, &g);
    for (int i = 0; i < 9; i++) {
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_RESET);
        HAL_Delay(1);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_8, GPIO_PIN_SET);
        HAL_Delay(1);
    }
    MX_I2C1_Init();
}
/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
