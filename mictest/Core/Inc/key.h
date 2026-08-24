/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    key.h
  * @brief   按键扫描与按键动作接口
  ******************************************************************************
  */
/* USER CODE END Header */
#ifndef __KEY_H__
#define __KEY_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

/* 音量范围定义，供业务层显示与控制复用 */
#define VOLUME_LEVEL_MIN      0U
#define VOLUME_LEVEL_MAX      5U

/**
  * @brief  绑定按键模块需要控制的音量与模式变量
  * @param  volume_ptr 音量变量地址
  * @param  mode_ptr   模式变量地址
  */
void KEY_Init(uint8_t *volume_ptr, uint8_t *mode_ptr);

/**
  * @brief  轮询处理实体按键（需在主循环中调用）
  */
void KEY_Process(void);

/**
  * @brief  执行一次音量增加动作
  */
void KEY_VolumeUp(void);

/**
  * @brief  执行一次音量减小动作
  */
void KEY_VolumeDown(void);

/**
  * @brief  执行一次模式切换动作
  */
void KEY_ToggleMode(void);

#ifdef __cplusplus
}
#endif

#endif /* __KEY_H__ */
