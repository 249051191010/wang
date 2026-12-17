/**
 * @file    bsp_key_exti_rtos.c
 * @brief   FreeRTOS 版按键外部中断驱动（K1=PA0/EXTI0，K2=PC13/EXTI13）
 *
 * 与裸机版 bsp_key_exti.c 的区别：
 *   1) 中断服务程序只清中断标志并置位按键标志，不做任何延时（快进快出）；
 *   2) 20ms 消抖和翻转动作放到 Key 任务里，用 vTaskDelay() 完成——
 *      裸机版在中断里调用 SysTick_Delay_ms() 会重配置 SysTick，在 FreeRTOS
 *      下会直接破坏系统节拍，所以这里绝不能再用它。
 *
 * 接口与 bsp_key_exti.h 完全一致，FreeRTOS 工程用它替代 bsp_key_exti.c 编译。
 */

#include "bsp_key_exti.h"
#include "misc.h"

/* 与 bsp_key_exti.h 中 extern 声明对应：1 = 有按键事件待处理 */
volatile uint8_t g_key1_pressed = 0U;
volatile uint8_t g_key2_pressed = 0U;

/**
 * @brief  初始化 K1/K2 的 GPIO、EXTI 与 NVIC
 */
void KEY_EXTI_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    EXTI_InitTypeDef EXTI_InitStructure;
    NVIC_InitTypeDef NVIC_InitStructure;

    /* ① 打开 GPIOA、GPIOC、AFIO 时钟 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO | KEY1_GPIO_CLK | KEY2_GPIO_CLK, ENABLE);

    /* ② 按键引脚：下拉输入（未按为低，按下为高） */
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IPD;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

    GPIO_InitStructure.GPIO_Pin = KEY1_GPIO_PIN;    /* K1 -> PA0 */
    GPIO_Init(KEY1_GPIO_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = KEY2_GPIO_PIN;    /* K2 -> PC13 */
    GPIO_Init(KEY2_GPIO_PORT, &GPIO_InitStructure);

    /* ③ K1：PA0 -> EXTI0，上升沿触发 */
    GPIO_EXTILineConfig(KEY1_EXTI_PORT_SOURCE, KEY1_EXTI_PIN_SOURCE);
    EXTI_InitStructure.EXTI_Line    = KEY1_EXTI_LINE;
    EXTI_InitStructure.EXTI_Mode    = EXTI_Mode_Interrupt;
    EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Rising;
    EXTI_InitStructure.EXTI_LineCmd = ENABLE;
    EXTI_Init(&EXTI_InitStructure);

    /* ③ K2：PC13 -> EXTI13，上升沿触发 */
    GPIO_EXTILineConfig(KEY2_EXTI_PORT_SOURCE, KEY2_EXTI_PIN_SOURCE);
    EXTI_InitStructure.EXTI_Line    = KEY2_EXTI_LINE;
    EXTI_Init(&EXTI_InitStructure);

    /* ④ NVIC：抢占优先级 11（数值越小越高；11 位于 FreeRTOS 可管理范围
     *    configMAX_SYSCALL_INTERRUPT_PRIORITY=191 即优先级 11 之内，仍高于
     *    任务与 SysTick(15)，且任务可用 taskENTER_CRITICAL() 屏蔽它来原子清标志） */
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 11;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;

    NVIC_InitStructure.NVIC_IRQChannel = KEY1_EXTI_IRQn;
    NVIC_Init(&NVIC_InitStructure);

    NVIC_InitStructure.NVIC_IRQChannel = KEY2_EXTI_IRQn;
    NVIC_Init(&NVIC_InitStructure);
}

/**
 * @brief  EXTI0 中断服务程序：K1 按下，只置标志
 */
void EXTI0_IRQHandler(void)
{
    if (EXTI_GetITStatus(KEY1_EXTI_LINE) != RESET)
    {
        EXTI_ClearITPendingBit(KEY1_EXTI_LINE);
        g_key1_pressed = 1U;
    }
}

/**
 * @brief  EXTI15_10 中断服务程序：K2 (EXTI13) 按下，只置标志
 */
void EXTI15_10_IRQHandler(void)
{
    if (EXTI_GetITStatus(KEY2_EXTI_LINE) != RESET)
    {
        EXTI_ClearITPendingBit(KEY2_EXTI_LINE);
        g_key2_pressed = 1U;
    }
}
