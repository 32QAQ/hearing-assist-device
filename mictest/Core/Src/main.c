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
#include "dma.h"
#include "i2c.h"
#include "i2s.h"
#include "OLED.h"
#include "key.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdint.h>
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define NOISE_ENTER_THRESHOLD 55000
#define NOISE_EXIT_THRESHOLD  5500
#define DENOISE_GATE_THRESHOLD 3000
#define AUDIO_SAMPLE_LIMIT    8388607L
/* 噪音状态下自动使用的音量档位 */
#define NOISE_AUTO_VOLUME_LEVEL 0U
#define BUZZER_PORT GPIOD
#define BUZZER_PIN  GPIO_PIN_15
#define BUZZER_BEEP_MS 120U

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
uint16_t i2s_rx_dma[8];
uint16_t i2s_tx_dma[8];
volatile uint32_t cb_cnt;
volatile uint8_t sample_ready;
volatile int32_t latest_sample;
volatile int32_t latest_left_sample;
volatile int32_t latest_right_sample;
volatile int32_t latest_amplitude;
uint32_t amplitude_filtered;
uint8_t oled_noise_state;
uint8_t volume_level;
uint8_t audio_mode;
int32_t denoise_history;
int32_t latest_output_sample;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
static void I2S_UpdateSamples(uint32_t offset);
static void OLED_DrawVolumeBlocks(uint8_t level);
static void OLED_UpdateUi(void);
static int32_t Audio_ApplyModeAndGain(int32_t sample);
static void I2S_Pack24ToTx(uint32_t offset, int32_t sample);
static void Buzzer_BeepTwice(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static int32_t i2s_unpack_24bit(uint16_t high_word, uint16_t low_word)
{
  uint32_t value_24bit;

  value_24bit = (high_word << 8) | (low_word >> 8);
  if ((value_24bit & 0x800000U) != 0U)
  {
    return (int32_t)(0xFF000000U | value_24bit);
  }

  return (int32_t)value_24bit;
}

static int32_t i2s_abs_32(int32_t value)
{
  if (value < 0)
  {
    return -value;
  }

  return value;
}

static int32_t Audio_ApplyModeAndGain(int32_t sample)
{
  int32_t processed_sample;
  int32_t scaled_sample;

  processed_sample = sample;
  if (audio_mode != 0U)
  {
    if (i2s_abs_32(processed_sample) < DENOISE_GATE_THRESHOLD)
    {
      processed_sample = 0;
    }

    denoise_history = (denoise_history * 3 + processed_sample) / 4;
    processed_sample = denoise_history;
  }
  else
  {
    denoise_history = processed_sample;
  }

  switch (volume_level)
  {
    /* 音量档位到增益的映射，尽量使用整数运算 */
    case 0U:
      scaled_sample = 0;
      break;

    case 1U:
      scaled_sample = processed_sample ;
      break;

    case 2U:
      scaled_sample = (processed_sample*3) / 2;
      break;

    case 3U:
      scaled_sample =  processed_sample * 2;
      break;

    case 4U:
      scaled_sample = (processed_sample*5) / 2;
      break;

    default:
      scaled_sample = processed_sample *3;
      break;
  }

  if ((int64_t)scaled_sample > AUDIO_SAMPLE_LIMIT)
  {
    scaled_sample = AUDIO_SAMPLE_LIMIT;
  }
  else if ((int64_t)scaled_sample < -AUDIO_SAMPLE_LIMIT)
  {
    scaled_sample = -AUDIO_SAMPLE_LIMIT;
  }

  return (int32_t)scaled_sample;
}

static void I2S_Pack24ToTx(uint32_t offset, int32_t sample)
{
  uint32_t sample_24bit;

  sample_24bit = ((uint32_t)sample) & 0x00FFFFFFU;
  i2s_tx_dma[offset] = (uint16_t)(sample_24bit >> 8);
  i2s_tx_dma[offset + 1U] = (uint16_t)((sample_24bit & 0xFFU) << 8);
  i2s_tx_dma[offset + 2U] = (uint16_t)(sample_24bit >> 8);
  i2s_tx_dma[offset + 3U] = (uint16_t)((sample_24bit & 0xFFU) << 8);
}

static void OLED_DrawVolumeBlocks(uint8_t level)
{
  uint8_t block_index;
  uint8_t page;
  uint8_t column;
  uint8_t filled;

  for (block_index = 0U; block_index < VOLUME_LEVEL_MAX; block_index++)
  {
    page = (uint8_t)(5U - block_index);
    filled = (uint8_t)(block_index < level);
    OLED_Set_Pos(120, page);
    OLED_WR_DATA(0xFF);
    for (column = 0U; column < 6U; column++)
    {
      OLED_WR_DATA((filled != 0U) ? 0xFF : 0x81);
    }
    OLED_WR_DATA(0xFF);
  }
}

static void OLED_UpdateUi(void)
{
  static uint8_t last_mode = 0xFFU;
  static uint8_t last_volume = 0xFFU;
  static uint8_t last_noise_state = 0xFFU;

  if ((last_mode == audio_mode) && (last_volume == volume_level) && (last_noise_state == oled_noise_state))
  {
    return;
  }

  last_mode = audio_mode;
  last_volume = volume_level;
  last_noise_state = oled_noise_state;
  OLED_Clear();
  if (audio_mode == 0U)
  {
    OLED_ShowString(0, 3, (uint8_t *)"NORMAL", 8);
  }
  else
  {
    OLED_ShowString(0, 3, (uint8_t *)"DENOISE", 8);
  }

  if (oled_noise_state == 0U)
  {
    OLED_ShowString(0, 7, (uint8_t *)"COMFORT", 8);
  }
  else
  {
    OLED_ShowString(0, 7, (uint8_t *)"NOISEY", 8);
  }

  OLED_DrawVolumeBlocks(volume_level);
}

static void I2S_UpdateSamples(uint32_t offset)
{
  int32_t output_sample;
  int32_t left_sample;
  int32_t right_sample;
  int32_t abs_left;
  int32_t abs_right;

  /* 从DMA半字缓冲中还原24bit左右声道数据 */
  left_sample = i2s_unpack_24bit(i2s_rx_dma[offset], i2s_rx_dma[offset + 1U]);
  right_sample = i2s_unpack_24bit(i2s_rx_dma[offset + 2U], i2s_rx_dma[offset + 3U]);
  latest_left_sample = left_sample;
  latest_right_sample = right_sample;
  abs_left = i2s_abs_32(left_sample);
  abs_right = i2s_abs_32(right_sample);

  /* INMP441是单声道，避免在L/R间频繁切换导致噪声 */
  if (abs_left > (abs_right + 1024))
  {
    latest_sample = left_sample;
  }
  else if (abs_right > (abs_left + 1024))
  {
    latest_sample = right_sample;
  }
  else
  {
    latest_sample = (left_sample + right_sample) / 2;
  }
  latest_amplitude = i2s_abs_32(latest_sample);
  /* 依次执行：降噪/增益 -> 限幅 -> 打包回I2S发送缓冲 */
  output_sample = Audio_ApplyModeAndGain(latest_sample);
  latest_output_sample = output_sample;
  I2S_Pack24ToTx(offset, output_sample);

  cb_cnt++;
  if ((cb_cnt % 10U) == 0U)
  {
    sample_ready = 1U;
  }
}

static void Buzzer_BeepTwice(void)
{
  /* D15低电平有效：进入噪音状态时连响两声 */
  HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_RESET);
  HAL_Delay(BUZZER_BEEP_MS);
  HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_SET);
  HAL_Delay(BUZZER_BEEP_MS);
  HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_RESET);
  HAL_Delay(BUZZER_BEEP_MS);
  HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_SET);
}

void HAL_I2SEx_TxRxCpltCallback(I2S_HandleTypeDef *hi2s)
{
  if (hi2s == &hi2s2)
  {
    I2S_UpdateSamples(4U);
  }
}

void HAL_I2SEx_TxRxHalfCpltCallback(I2S_HandleTypeDef *hi2s)
{
  if (hi2s == &hi2s2)
  {
    I2S_UpdateSamples(0U);
  }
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
  MX_DMA_Init();
  MX_I2S2_Init();
  MX_UART4_Init();
  MX_UART5_Init();
  MX_USART1_UART_Init();
  MX_I2C1_Init();
  /* USER CODE BEGIN 2 */
  USART_PrintfInit(&huart1);

  volume_level = 2U;
  audio_mode = 0U;
  /* 将按键模块与业务变量绑定，按键直接修改这两个状态量 */
  KEY_Init(&volume_level, &audio_mode);

  oled_noise_state = 0U;
  /* 上电默认关闭蜂鸣器（低电平才响） */
  HAL_GPIO_WritePin(BUZZER_PORT, BUZZER_PIN, GPIO_PIN_SET);
  amplitude_filtered = 0U;
  denoise_history = 0;
  latest_output_sample = 0;
  for (cb_cnt = 0U; cb_cnt < 8U; cb_cnt++)
  {
    i2s_tx_dma[cb_cnt] = 0U;
    i2s_rx_dma[cb_cnt] = 0U;
  }
  cb_cnt = 0U;
  OLED_Init();
  OLED_Clear();
  OLED_UpdateUi();
  if (HAL_I2SEx_TransmitReceive_DMA(&hi2s2, i2s_tx_dma, i2s_rx_dma, 4) != HAL_OK)
  {
    Error_Handler();
  }

  if (UART5_StartReceiveIT() != HAL_OK)
  {
    Error_Handler();
  }

  printf("i2s dma start\r\n");

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* 前台轮询任务：按键、蓝牙命令、UI */
    KEY_Process();
    UART5_Poll();
    OLED_UpdateUi();

    if (sample_ready != 0U)
    {
      sample_ready = 0U;
      amplitude_filtered = (amplitude_filtered * 7U + (uint32_t)latest_amplitude) / 8U;

      /* 噪音状态机：双阈值抑制抖动 */
      if (oled_noise_state == 0U)
      {
        if (amplitude_filtered >= NOISE_ENTER_THRESHOLD)
        {
          /* 进入噪音状态：切换自动音量并鸣叫提示 */
          oled_noise_state = 1U;
          volume_level = NOISE_AUTO_VOLUME_LEVEL;
          Buzzer_BeepTwice();
        }
      }
      else
      {
        if (amplitude_filtered <= NOISE_EXIT_THRESHOLD)
        {
          /* 退出噪音状态：恢复到默认2档 */
          oled_noise_state = 0U;
          volume_level = 2U;
        }
        else
        {
          /* 处于噪音状态时持续保持自动音量 */
          volume_level = NOISE_AUTO_VOLUME_LEVEL;
        }
      }

		OLED_UpdateUi();

					printf("L:%ld R:%ld Out:%ld Amp:%ld Avg:%lu State:%s Mode:%s Vol:%u\r\n",
					 (long)latest_left_sample,
					 (long)latest_right_sample,
					 (long)latest_output_sample,
					 (long)latest_amplitude,
					 (unsigned long)amplitude_filtered,
						(oled_noise_state != 0U) ? "NOISY" : "NORMAL",
						(audio_mode == 0U) ? "NORMAL" : "DENOISE",
						(unsigned)volume_level);
    }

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

  /** Macro to configure the PLL multiplication factor
  */
  __HAL_RCC_PLL_PLLM_CONFIG(16);

  /** Macro to configure the PLL clock source
  */
  __HAL_RCC_PLL_PLLSOURCE_CONFIG(RCC_PLLSOURCE_HSI);

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_NONE;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_0) != HAL_OK)
  {
    Error_Handler();
  }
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
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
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
