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
#include <stdint.h>

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <stdbool.h>
#include "bms_regs.h"
#include "bms_types.h"
#include "bms_rdwr.h"
#include "bms_init.h"
#include "CAN26.h"
#include "bms_soc.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

COM_InitTypeDef BspCOMInit;
FDCAN_HandleTypeDef hfdcan1;

I2C_HandleTypeDef hi2c1;

/* USER CODE BEGIN PV */
bool soc_initialized = false;

// I2C RX and TX buffers
uint8_t rx_buf[100];
uint8_t tx_buf[100];

// Stores the measured cell voltages in millivolts
uint32_t cell_voltages_mV[6];

// Stores the I2C read status
HAL_StatusTypeDef voltage_status[6];

HAL_StatusTypeDef last_scan_status;
uint32_t scan_failure_count;
uint32_t cell_read_failure_count[6];

// Stores the last read fault flags and the status of the read operation
FT_STS1_faults last_fault_flags;
HAL_StatusTypeDef last_fault_read_status = HAL_ERROR;

// State of charge measurements
int32_t pack_current_mA;
float battery_soc_percent;
HAL_StatusTypeDef current_read_status = HAL_ERROR;

uint32_t last_soc_update_ms;
bool previous_current_valid = false;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_FDCAN1_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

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
  MX_FDCAN1_Init();
  /* USER CODE BEGIN 2 */

  // Initialize the BMS IC
  if (BMS_Init(&hi2c1) != HAL_OK)
    Error_Handler();

  // TODO: configure
  CANDevice_t this_device = {
    .powerDomain      = 1,
    .motorDomain      = 0,
    .peripheralDomain = 0,
    .deviceUUID       = 0x01,
  };
  if (CANInit(&hfdcan1, &this_device) != HAL_OK)
    Error_Handler();


  /* USER CODE END 2 */

  /* Initialize led */
  BSP_LED_Init(LED_GREEN);

  /* Initialize USER push-button, will be used to trigger an interrupt each time it's pressed.*/
  BSP_PB_Init(BUTTON_USER, BUTTON_MODE_EXTI);

  /* Initialize COM1 port (115200, 8 bits (7-bit data + 1 stop bit), no parity */
  BspCOMInit.BaudRate   = 115200;
  BspCOMInit.WordLength = COM_WORDLENGTH_8B;
  BspCOMInit.StopBits   = COM_STOPBITS_1;
  BspCOMInit.Parity     = COM_PARITY_NONE;
  BspCOMInit.HwFlowCtl  = COM_HWCONTROL_NONE;
  if (BSP_COM_Init(COM1, &BspCOMInit) != BSP_ERROR_NONE)
  {
    Error_Handler();
  }

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  HAL_StatusTypeDef ret;
  uint32_t last_fault_poll_ms = HAL_GetTick();

  // Initialize SoC measurement timing
  last_soc_update_ms = HAL_GetTick();

  while (1) {
    // Reset watchdog timer
    ret = WDT_Reset(&hi2c1);
    if (ret != HAL_OK) Error_Handler();

    uint32_t now_ms = HAL_GetTick();

    const bool report_due = now_ms - last_fault_poll_ms >= 1000U;

    if (report_due) {
        last_fault_poll_ms = now_ms;

        // Fault diagnostics
        last_fault_read_status = Read_FT_STS1(&hi2c1, &last_fault_flags);

        if (last_fault_read_status != HAL_OK) {
            printf("BMS: fault status read failed\r\n");
        } else if (last_fault_flags.cell_uv) {
            printf("BMS: cell undervoltage fault\r\n");
        } else {
            printf("BMS: no cell undervoltage fault reported\r\n");
        }

        // Current and SoC diagnostics
        if (current_read_status == HAL_OK) {
            printf("BMS: pack current (mA): %ld\r\n",
                  (long)pack_current_mA);

            if (soc_initialized) {
                printf("BMS: estimated SoC: %lu%%\r\n",
                      (unsigned long)battery_soc_percent);
            } else {
                printf("BMS: SoC not initialized\r\n");
            }
        } else {
            printf("BMS: current read failed\r\n");
        }
    }

    last_scan_status = BMS_ScanCellVoltages(&hi2c1, 100);
    if (last_scan_status != HAL_OK) {
      scan_failure_count++;

      current_read_status = last_scan_status;
      previous_current_valid = false;

      if (report_due) {
        printf("BMS: cell voltage scan failed\r\n");
      }

      // Mark every cell sample invalid when the scan fails.
      for (uint8_t cell = 0; cell < 6; cell++) {
        voltage_status[cell] = last_scan_status;
      }
      HAL_Delay(50);
      continue;
    }

    // Read fresh pack current after a successful ADC scan
    current_read_status =
        Read_RD_ITOP(&hi2c1, &pack_current_mA);

    uint32_t sample_ms = HAL_GetTick();
    uint32_t elapsed_ms = sample_ms - last_soc_update_ms;

    if (current_read_status == HAL_OK) {
        if (soc_initialized &&
            previous_current_valid &&
            elapsed_ms <= 500U) {

            SOC_Update(pack_current_mA, elapsed_ms);
        }

        battery_soc_percent = SOC_Get();
        previous_current_valid = true;
    } else {
        previous_current_valid = false;
    }

    last_soc_update_ms = sample_ms;

    // Read all six cell voltages
    for (uint8_t cell = 1; cell <= 6; cell++) {
      voltage_status[cell - 1] = Read_CellVoltage(&hi2c1, cell, &cell_voltages_mV[cell - 1]);
      // TODO: error handling
      if (voltage_status[cell - 1] != HAL_OK) {
        cell_read_failure_count[cell - 1]++;
      }
    }

    if (report_due) {
      if (current_read_status == HAL_OK) {
          printf("BMS: pack current (mA): %ld\r\n",
                (long)pack_current_mA);

          printf("BMS: estimated SoC: %lu%%\r\n",
                (unsigned long)battery_soc_percent);
      } else {
          printf("BMS: current read failed\r\n");
      }

      printf("BMS: cell voltages (mV): ");
      for (uint8_t cell = 0; cell < 6; cell++) {
        if (voltage_status[cell] == HAL_OK) {
          printf("%lu ", (unsigned long)cell_voltages_mV[cell]);
        } else {
          printf(" ERR");
        }
      }
      printf("\r\n");
    }

    // Compute the average of the cell voltages
    uint32_t sum_mV = 0;
    for (uint8_t i = 0; i < 6; i++)
      sum_mV += cell_voltages_mV[i];
    float cell_v_avg = (float) sum_mV / (6000.0f);

    // Check that all six cell voltage readings are valid
    bool all_cells_valid = true;

    for (uint8_t i = 0; i < 6; i++) {
        if (voltage_status[i] != HAL_OK ||
            cell_voltages_mV[i] < 3000U ||
            cell_voltages_mV[i] > 4250U) {
            all_cells_valid = false;
            break;
        }
    }

    // Initialize SoC once using the average cell voltage
    // Prototype only: assumes the battery was rested before startup
    if (!soc_initialized && all_cells_valid &&
        current_read_status == HAL_OK &&
        pack_current_mA >= -100 &&
        pack_current_mA <= 100) {

        uint32_t average_mV = sum_mV / 6U;

        SOC_Init(SOC_EstimateFromVoltage(average_mV));

        battery_soc_percent = SOC_Get();
        soc_initialized = true;

        last_soc_update_ms = HAL_GetTick();
        previous_current_valid = false;
    }

    // Send current stats
    CANDevice_t jetson = {
      .deviceUUID = CAN_UUID_JETSON
    };
    if (soc_initialized && all_cells_valid &&
        current_read_status == HAL_OK) {

        float pack_current_A = pack_current_mA / 1000.0f;
        float soc_normalized = battery_soc_percent / 100.0f;

        CANPacket_t stats_packet = CANPowerPacket_PowerStatus(
            this_device,
            jetson,
            cell_v_avg,
            pack_current_A,
            soc_normalized,
            0
        );

        CANSend(&hfdcan1, &stats_packet);
    }

    // Wait 10ms before repeating. Keep the total delay significantly lower than watchdog timeout.
    HAL_Delay(10);
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */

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
  HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = RCC_PLLM_DIV4;
  RCC_OscInitStruct.PLL.PLLN = 85;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;
  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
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
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief FDCAN1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_FDCAN1_Init(void)
{

  /* USER CODE BEGIN FDCAN1_Init 0 */

  /* USER CODE END FDCAN1_Init 0 */

  /* USER CODE BEGIN FDCAN1_Init 1 */

  /* USER CODE END FDCAN1_Init 1 */
  hfdcan1.Instance = FDCAN1;
  hfdcan1.Init.ClockDivider = FDCAN_CLOCK_DIV1;
  hfdcan1.Init.FrameFormat = FDCAN_FRAME_CLASSIC;
  hfdcan1.Init.Mode = FDCAN_MODE_NORMAL;
  hfdcan1.Init.AutoRetransmission = DISABLE;
  hfdcan1.Init.TransmitPause = DISABLE;
  hfdcan1.Init.ProtocolException = DISABLE;
  hfdcan1.Init.NominalPrescaler = 16;
  hfdcan1.Init.NominalSyncJumpWidth = 1;
  hfdcan1.Init.NominalTimeSeg1 = 1;
  hfdcan1.Init.NominalTimeSeg2 = 1;
  hfdcan1.Init.DataPrescaler = 1;
  hfdcan1.Init.DataSyncJumpWidth = 1;
  hfdcan1.Init.DataTimeSeg1 = 1;
  hfdcan1.Init.DataTimeSeg2 = 1;
  hfdcan1.Init.StdFiltersNbr = 0;
  hfdcan1.Init.ExtFiltersNbr = 0;
  hfdcan1.Init.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
  if (HAL_FDCAN_Init(&hfdcan1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN FDCAN1_Init 2 */

  /* USER CODE END FDCAN1_Init 2 */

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
  hi2c1.Init.Timing = 0x40B285C2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Analogue filter
  */
  if (HAL_I2CEx_ConfigAnalogFilter(&hi2c1, I2C_ANALOGFILTER_ENABLE) != HAL_OK)
  {
    Error_Handler();
  }

  /** Configure Digital filter
  */
  if (HAL_I2CEx_ConfigDigitalFilter(&hi2c1, 0) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2C1_Init 2 */

  /* USER CODE END I2C1_Init 2 */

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
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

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
  while (1) {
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
  /* User can add his own implementation to report the file name and line
     number, ex: printf("Wrong parameters value: file %s on line %d\r\n", file,
     line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
