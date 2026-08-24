/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    key.c
  * @brief   按键扫描与按键动作实现
  ******************************************************************************
  */
/* USER CODE END Header */

#include "key.h"
#include "gpio.h"

#define KEY_DEBOUNCE_MS       120U
#define KEY_PORT              GPIOD
#define KEY_VOL_DOWN_PIN      GPIO_PIN_12
#define KEY_VOL_UP_PIN        GPIO_PIN_13
#define KEY_MODE_PIN          GPIO_PIN_14

static uint8_t *s_volume_level = NULL;
static uint8_t *s_audio_mode = NULL;

void KEY_Init(uint8_t *volume_ptr, uint8_t *mode_ptr)
{
  s_volume_level = volume_ptr;
  s_audio_mode = mode_ptr;
}

void KEY_VolumeUp(void)
{
  if ((s_volume_level != NULL) && (*s_volume_level < VOLUME_LEVEL_MAX))
  {
    (*s_volume_level)++;
  }
}

void KEY_VolumeDown(void)
{
  if ((s_volume_level != NULL) && (*s_volume_level > VOLUME_LEVEL_MIN))
  {
    (*s_volume_level)--;
  }
}

void KEY_ToggleMode(void)
{
  if (s_audio_mode != NULL)
  {
    *s_audio_mode ^= 1U;
  }
}

void KEY_Process(void)
{
  static GPIO_PinState last_vol_down = GPIO_PIN_SET;
  static GPIO_PinState last_vol_up = GPIO_PIN_SET;
  static GPIO_PinState last_mode = GPIO_PIN_SET;
  static uint32_t last_vol_down_tick = 0U;
  static uint32_t last_vol_up_tick = 0U;
  static uint32_t last_mode_tick = 0U;
  GPIO_PinState current_state;
  uint32_t now;

  now = HAL_GetTick();

  current_state = HAL_GPIO_ReadPin(KEY_PORT, KEY_VOL_DOWN_PIN);
  if ((last_vol_down == GPIO_PIN_SET) && (current_state == GPIO_PIN_RESET) && ((now - last_vol_down_tick) >= KEY_DEBOUNCE_MS))
  {
    last_vol_down_tick = now;
    KEY_VolumeDown();
  }
  last_vol_down = current_state;

  current_state = HAL_GPIO_ReadPin(KEY_PORT, KEY_VOL_UP_PIN);
  if ((last_vol_up == GPIO_PIN_SET) && (current_state == GPIO_PIN_RESET) && ((now - last_vol_up_tick) >= KEY_DEBOUNCE_MS))
  {
    last_vol_up_tick = now;
    KEY_VolumeUp();
  }
  last_vol_up = current_state;

  current_state = HAL_GPIO_ReadPin(KEY_PORT, KEY_MODE_PIN);
  if ((last_mode == GPIO_PIN_SET) && (current_state == GPIO_PIN_RESET) && ((now - last_mode_tick) >= KEY_DEBOUNCE_MS))
  {
    last_mode_tick = now;
    KEY_ToggleMode();
  }
  last_mode = current_state;
}
