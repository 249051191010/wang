#ifndef __BSP_LED_H
#define __BSP_LED_H

#include "stm32f10x.h"

/*====================================================================
 * RGB 彩灯 D3 引脚定义（野火指南者原理图）
 *   共阳接法：阳极接 3V3，阴极经限流电阻接 IO -> 低电平点亮
 *   LED_R -> PB5 (TIM3_CH2, 470R)
 *   LED_G -> PB0 (TIM3_CH3, 330R)
 *   LED_B -> PB1 (TIM3_CH4, 100R)
 *====================================================================*/
#define RGB_GPIO_PORT       GPIOB
#define RGB_GPIO_CLK        RCC_APB2Periph_GPIOB
#define RGB_PIN_R           GPIO_Pin_5
#define RGB_PIN_G           GPIO_Pin_0
#define RGB_PIN_B           GPIO_Pin_1
#define RGB_PINS            (RGB_PIN_R | RGB_PIN_G | RGB_PIN_B)

/* 共阳低电平有效 */
#define LED_ON              GPIO_ResetBits
#define LED_OFF             GPIO_SetBits

/* 七色枚举：R/G/B 按位组合 */
typedef enum
{
    LED_COLOR_RED = 0,    /* 红   R     */
    LED_COLOR_GREEN,      /* 绿   G     */
    LED_COLOR_BLUE,       /* 蓝   B     */
    LED_COLOR_YELLOW,     /* 黄   R+G   */
    LED_COLOR_CYAN,       /* 青   G+B   */
    LED_COLOR_MAGENTA,    /* 品红 R+B   */
    LED_COLOR_WHITE,      /* 白   R+G+B */
    LED_COLOR_NUM
} LED_ColorTypeDef;

void LED_GPIO_Config(void);
void LED_SetColor(LED_ColorTypeDef color);
void LED_AllOff(void);

#endif /* __BSP_LED_H */
