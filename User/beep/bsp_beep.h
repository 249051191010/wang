#ifndef __BSP_BEEP_H
#define __BSP_BEEP_H

#include "stm32f10x.h"

/*====================================================================
 * 蜂鸣器模块（整理自 User\main.c.sos_backup）
 *   BEEP -> PA8，经 R19(1K) 驱动 NPN Q4，高电平响、低电平停
 *====================================================================*/
#define BEEP_GPIO_PORT      GPIOA
#define BEEP_GPIO_CLK       RCC_APB2Periph_GPIOA
#define BEEP_GPIO_PIN       GPIO_Pin_8

#define BEEP_ON()           GPIO_SetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)
#define BEEP_OFF()          GPIO_ResetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)

void BEEP_Init(void);
void BEEP_BeepTimes(uint16_t times, uint16_t on_ms, uint16_t off_ms);

#endif /* __BSP_BEEP_H */
