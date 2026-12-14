/**
 * @file    bsp_key_exti.c
 * @brief   K1(PA0/EXTI0)、K2(PC13/EXTI13) 外部中断驱动
 *
 * 工作机制：
 *   按键 GPIO 配置为「下拉输入」——没有按下时 IO 被外部/内部下拉电阻拉到低电平，
 *   按下后接到 3.3V 变为高电平。把 EXTI 配成上升沿触发，电平由低变高的那一瞬间
 *   就进入中断服务程序。服务程序内先清中断标志、再延时 20ms 消抖，然后再次读
 *   取 IO 确认确实处于按下状态，才置位全局标志，交给主循环处理。
 *
 * 为什么在中断里做延时消抖？
 *   机械按键在按下/弹起的瞬间会产生若干个快速跳变的毛刺（通常持续几毫秒到十几
 *   毫秒），如果直接当作有效动作会误触发多次。这里先延时 20ms 跳过抖动的
 *   不稳定期，再读一次电平确认，是简单可靠的软件消抖方法。
 *   （说明：在中断里做延时属于教学示例的简单做法；实际工程中更推荐在中断里
 *   只置标志、用定时器在主循环中消抖，以保持 ISR「快进快出」。）
 */

#include "bsp_key_exti.h"   /* 本模块头文件：引脚/中断线宏定义、全局标志声明 */
#include "bsp_systick.h"    /* 提供 SysTick_Delay_ms()，用于 20ms 消抖延时 */
#include "misc.h"           /* STM32F10x 标准库：NVIC 配置相关函数 */

/*====================================================================
 * 全局按键标志：中断写、主循环读，故用 volatile 防止编译器优化
 *   0 = 没有待处理的按键事件
 *   1 = 有一次按键按下事件等待主循环响应
 *====================================================================*/
volatile uint8_t g_key1_pressed = 0U;    /* K1（PA0 / EXTI0）按下标志 */
volatile uint8_t g_key2_pressed = 0U;    /* K2（PC13 / EXTI13）按下标志 */

/**
 * @brief  初始化 K1、K2 的 GPIO、EXTI 与 NVIC
 *
 * 配置步骤：
 *   ① 打开 GPIOA、GPIOC 和 AFIO 的时钟（使用 EXTI 必须开 AFIO 时钟）；
 *   ② 把 PA0、PC13 配置为下拉输入（GPIO_Mode_IPD）；
 *   ③ 用 GPIO_EXTILineConfig() 把引脚映射到对应 EXTI 线；
 *   ④ 配置 EXTI：中断模式、上升沿触发、使能中断线；
 *   ⑤ 配置 NVIC：设置优先级并使能中断通道。
 */
void KEY_EXTI_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;    /* GPIO 初始化结构体：模式、速度、引脚 */
    EXTI_InitTypeDef EXTI_InitStructure;    /* EXTI 初始化结构体：中断线、触发方式等 */
    NVIC_InitTypeDef NVIC_InitStructure;    /* NVIC 初始化结构体：中断通道、优先级 */

    /* ① 使能时钟：
     *  - GPIOA：K1 所在端口；
     *  - GPIOC：K2 所在端口；
     *  - AFIO ：复用功能 IO 时钟，配置 GPIO 与 EXTI 线的映射关系时必须打开。 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO | KEY1_GPIO_CLK | KEY2_GPIO_CLK, ENABLE);

    /* ② 配置按键 GPIO 为下拉输入：
     *  GPIO_Mode_IPD = Internal Pull-Down（内部下拉）。
     *  按键另一端接 3.3V，未按时被下拉为低电平，按下时变为高电平。
     *  （原理图上外部已有 4.7K 下拉，这里再开内部下拉更稳妥，防止悬空。） */
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IPD;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;  /* 输入模式下此参数影响不大，保持默认 */

    GPIO_InitStructure.GPIO_Pin = KEY1_GPIO_PIN;       /* K1 -> PA0 */
    GPIO_Init(KEY1_GPIO_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = KEY2_GPIO_PIN;       /* K2 -> PC13 */
    GPIO_Init(KEY2_GPIO_PORT, &GPIO_InitStructure);

    /* ③~④ K1：把 PA0 映射到 EXTI0，并配置为上升沿中断 */
    GPIO_EXTILineConfig(KEY1_EXTI_PORT_SOURCE, KEY1_EXTI_PIN_SOURCE);  /* PA0 -> EXTI0 */
    EXTI_InitStructure.EXTI_Line    = KEY1_EXTI_LINE;         /* 选择中断线：LINE0 */
    EXTI_InitStructure.EXTI_Mode    = EXTI_Mode_Interrupt;    /* 中断模式（而非事件模式） */
    EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Rising;    /* 上升沿触发：低->高的瞬间 */
    EXTI_InitStructure.EXTI_LineCmd = ENABLE;                 /* 使能该中断线 */
    EXTI_Init(&EXTI_InitStructure);                           /* 写入寄存器生效 */

    /* ④ K2：把 PC13 映射到 EXTI13，其余配置与 K1 相同（上升沿中断） */
    GPIO_EXTILineConfig(KEY2_EXTI_PORT_SOURCE, KEY2_EXTI_PIN_SOURCE);  /* PC13 -> EXTI13 */
    EXTI_InitStructure.EXTI_Line    = KEY2_EXTI_LINE;         /* 选择中断线：LINE13 */
    EXTI_Init(&EXTI_InitStructure);                           /* Mode/Trigger/Cmd 复用上一组设置 */

    /* ⑤ 配置 NVIC 中断优先级：
     *   STM32F10x 使用 4 位优先级分组，这里抢占优先级和子优先级都设为 0（最高）。
     *   本程序只有两个按键中断，优先级相同不会互相嵌套，设为 0 简单直观。 */
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0x00;   /* 抢占优先级：最高 */
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0x00;   /* 子优先级：最高 */
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE; /* 使能该中断通道 */

    NVIC_InitStructure.NVIC_IRQChannel = KEY1_EXTI_IRQn;    /* 使能 EXTI0 中断 */
    NVIC_Init(&NVIC_InitStructure);

    NVIC_InitStructure.NVIC_IRQChannel = KEY2_EXTI_IRQn;    /* 使能 EXTI15_10 中断 */
    NVIC_Init(&NVIC_InitStructure);
}

/**
 * @brief  EXTI0 中断服务程序：处理 K1 按下事件
 * @note   函数名必须与启动文件 startup_stm32f10x_hd.s 中的中断向量表一致，
 *         不能随意改名，否则中断触发后找不到入口。
 *
 * 执行流程：
 *   ① 判断 EXTI0 的中断标志是否真的置位（防止误入）；
 *   ② 立即清除中断挂起位，避免退出中断时反复触发；
 *   ③ 延时 20ms 等待按键抖动过去；
 *   ④ 再次读取 PA0 电平，确认仍为高（确实按住了），才置位 g_key1_pressed；
 *   ⑤ 再次清中断标志（消抖期间可能又产生边沿），保证干净退出。
 */
void EXTI0_IRQHandler(void)
{
    if (EXTI_GetITStatus(KEY1_EXTI_LINE) != RESET)   /* 判断 EXTI0 是否产生中断 */
    {
        /* 先清中断标志：EXTI 的挂起位需软件写 1 清除，不清会导致退出后反复进中断 */
        EXTI_ClearITPendingBit(KEY1_EXTI_LINE);

        SysTick_Delay_ms(20U);   /* 20ms 软件消抖，跳过机械抖动的不稳定期 */

        /* 消抖后再确认：如果 PA0 仍为高电平，说明是一次真实、有效的按键按下 */
        if (GPIO_ReadInputDataBit(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == Bit_SET)
        {
            g_key1_pressed = 1U;  /* 置位标志，通知主循环去翻转七色灯 */
        }

        /* 再次清标志：消抖延时期间可能又产生了新的边沿，清掉以免残留挂起 */
        EXTI_ClearITPendingBit(KEY1_EXTI_LINE);
    }
}

/**
 * @brief  EXTI15_10 中断服务程序：本程序只处理其中的 K2(EXTI13)
 * @note   EXTI10~EXTI15 共用一个中断向量，所以进入后必须用 EXTI_GetITStatus()
 *         判断具体是哪根线触发；这里只有 PC13/EXTI13 被使能，故只判断 LINE13。
 *         流程与 EXTI0_IRQHandler 完全相同：清标志 -> 消抖 -> 确认 -> 置位标志 -> 清标志。
 */
void EXTI15_10_IRQHandler(void)
{
    if (EXTI_GetITStatus(KEY2_EXTI_LINE) != RESET)   /* 判断是否是 EXTI13 触发 */
    {
        EXTI_ClearITPendingBit(KEY2_EXTI_LINE);      /* 清 EXTI13 挂起位 */

        SysTick_Delay_ms(20U);                       /* 20ms 消抖 */

        /* 确认 PC13 仍为高电平，才认为 K2 被有效按下 */
        if (GPIO_ReadInputDataBit(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == Bit_SET)
        {
            g_key2_pressed = 1U;                     /* 置位标志，通知主循环去翻转蜂鸣器 */
        }

        EXTI_ClearITPendingBit(KEY2_EXTI_LINE);      /* 再次清标志，干净退出 */
    }
}
