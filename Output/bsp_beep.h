#ifndef __BSP_BEEP_H
#define __BSP_BEEP_H

#include "stm32f10x.h"

/*====================================================================
 * 蜂鸣器模块（整理自 User\main.c.sos_backup）
 *
 * 硬件连接与驱动原理：
 *   BEEP 信号 -> PA8 -> 串联电阻 R19(1K) -> NPN 三极管 Q4 基极；
 *   三极管集电极接蜂鸣器，蜂鸣器另一端接电源。
 *
 *   驱动逻辑（注意是「高电平响」）：
 *     PA8 输出高电平 -> Q4 导通 -> 蜂鸣器通电 -> 响；
 *     PA8 输出低电平 -> Q4 截止 -> 蜂鸣器断电 -> 停。
 *
 *   之所以要用三极管而不是 GPIO 直接驱动，是因为蜂鸣器工作电流较大，
 *   超出 GPIO 的驱动能力；GPIO 只负责给三极管提供基极控制电流。
 *====================================================================*/

/* ---------- 蜂鸣器相关硬件定义 ---------- */
#define BEEP_GPIO_PORT      GPIOA                    /* 蜂鸣器控制信号所在端口 */
#define BEEP_GPIO_CLK       RCC_APB2Periph_GPIOA     /* 端口时钟（APB2 总线） */
#define BEEP_GPIO_PIN       GPIO_Pin_8               /* 控制信号引脚 PA8 */

/* ---------- 控制宏：直接置位/复位 PA8，简化代码 ---------- */
/* GPIO_SetBits 输出高电平 -> 三极管导通 -> 蜂鸣器响 */
#define BEEP_ON()           GPIO_SetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)
/* GPIO_ResetBits 输出低电平 -> 三极管截止 -> 蜂鸣器停 */
#define BEEP_OFF()          GPIO_ResetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)

/**
 * @brief  初始化蜂鸣器 GPIO：PA8 推挽输出，初始关闭
 * @note   推挽输出(Out_PP)能同时输出高、低电平并有较强驱动能力，适合驱动三极管基极
 */
void BEEP_Init(void);

/**
 * @brief  让蜂鸣器连续响 times 次（阻塞式，delay 期间 CPU 在此等待）
 * @param  times  响的次数；为 0 时函数直接返回，不动作
 * @param  on_ms  每次响的持续时间（毫秒）
 * @param  off_ms 相邻两次响之间的间隔时间（毫秒）；最后一次响完后不再等待
 */
void BEEP_BeepTimes(uint16_t times, uint16_t on_ms, uint16_t off_ms);

#endif /* __BSP_BEEP_H */
