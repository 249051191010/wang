#ifndef __BSP_KEY_EXTI_H
#define __BSP_KEY_EXTI_H

#include "stm32f10x.h"

/*====================================================================
 * 按键外部中断模块（野火指南者开发板）
 *
 * 硬件连接与电气特性：
 *   K1 -> PA0  -> 外部中断线 EXTI0   -> 中断向量 EXTI0_IRQn
 *   K2 -> PC13 -> 外部中断线 EXTI13  -> 中断向量 EXTI15_10_IRQn
 *
 *   两个按键一端接 GPIO，另一端接 3.3V；GPIO 外部各有 4.7K 下拉电阻，
 *   因此：未按下时 IO 为低电平，按下后 IO 被拉到高电平。
 *   据此采用「上升沿触发」——电平由低变高的瞬间产生中断，表示按键按下。
 *
 * 使用到的三个关键概念：
 *   1) EXTI（外部中断/事件控制器）：检测指定 GPIO 引脚的电平边沿；
 *   2) AFIO（复用功能 IO）：把某个 GPIO 端口/引脚映射到对应的 EXTI 线；
 *   3) NVIC（嵌套向量中断控制器）：管理中断优先级、使能中断通道。
 *====================================================================*/

/* ---------- K1：PA0 / EXTI0 ---------- */
#define KEY1_GPIO_PORT        GPIOA                    /* K1 所在 GPIO 端口 */
#define KEY1_GPIO_CLK         RCC_APB2Periph_GPIOA     /* K1 端口的时钟（APB2 总线） */
#define KEY1_GPIO_PIN         GPIO_Pin_0               /* K1 对应引脚 PA0 */
#define KEY1_EXTI_LINE        EXTI_Line0               /* PA0 映射到外部中断线 0 */
#define KEY1_EXTI_PORT_SOURCE GPIO_PortSourceGPIOA     /* EXTI0 的端口来源：GPIOA */
#define KEY1_EXTI_PIN_SOURCE  GPIO_PinSource0          /* EXTI0 的引脚来源：Pin0 */
#define KEY1_EXTI_IRQn        EXTI0_IRQn               /* EXTI0 对应的中断向量号 */

/* ---------- K2：PC13 / EXTI13 ---------- */
/* 注意：EXTI10~EXTI15 共用一个中断向量 EXTI15_10_IRQn，
 *       所以 K2 的中断服务函数名是 EXTI15_10_IRQHandler，
 *       在服务函数内部再判断具体是哪一根线（这里只用到 EXTI13）。 */
#define KEY2_GPIO_PORT        GPIOC
#define KEY2_GPIO_CLK         RCC_APB2Periph_GPIOC
#define KEY2_GPIO_PIN         GPIO_Pin_13
#define KEY2_EXTI_LINE        EXTI_Line13
#define KEY2_EXTI_PORT_SOURCE GPIO_PortSourceGPIOC
#define KEY2_EXTI_PIN_SOURCE  GPIO_PinSource13
#define KEY2_EXTI_IRQn        EXTI15_10_IRQn           /* EXTI13 与 EXTI10~15 共用此向量 */

/*====================================================================
 * 按键标志位（中断与主循环之间通信的“邮箱”）
 *
 *   - 由中断服务程序(ISR)在确认按键有效后置 1；
 *   - 由主循环读取并执行动作后清 0。
 *
 * 必须用 volatile 修饰的原因：
 *   这两个变量会在中断中被异步修改，而主循环也在读它们。volatile 告诉
 *   编译器「这个变量随时可能被外部改变，不要把它缓存在寄存器里、也不要
 *   因为看起来没被赋值就优化掉读取」，从而保证主循环每次都读到真实值。
 *====================================================================*/
extern volatile uint8_t g_key1_pressed;    /* K1 按下标志：1=有按键事件待处理 */
extern volatile uint8_t g_key2_pressed;    /* K2 按下标志：1=有按键事件待处理 */

/**
 * @brief  初始化 K1、K2 的 GPIO 与 EXTI 外部中断，并使能 NVIC
 * @note   调用后，按键按下会自动触发中断服务程序；无需在主循环查询按键
 */
void KEY_EXTI_Init(void);

#endif /* __BSP_KEY_EXTI_H */
