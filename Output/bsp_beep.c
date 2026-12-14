/**
 * @file    bsp_beep.c
 * @brief   蜂鸣器驱动（PA8 控制，高电平响、低电平停）
 *
 * 硬件回顾：
 *   PA8 经 R19(1K) 接 NPN 三极管 Q4 基极，三极管驱动蜂鸣器。
 *   PA8=1 时 Q4 导通、蜂鸣器响；PA8=0 时 Q4 截止、蜂鸣器停。
 */

#include "bsp_beep.h"       /* 本模块头文件：引脚宏、BEEP_ON/OFF 控制宏、函数声明 */
#include "bsp_systick.h"    /* 毫秒延时 SysTick_Delay_ms()，供 BEEP_BeepTimes 使用 */

/**
 * @brief  初始化蜂鸣器控制引脚 PA8
 *
 * 配置要点：
 *   ① 先使能 GPIOA 时钟（APB2 总线），否则对 GPIOA 寄存器的操作无效；
 *   ② PA8 设为推挽输出(GPIO_Mode_Out_PP)：可稳定输出高/低电平驱动三极管；
 *   ③ 输出速度 50MHz（对蜂鸣器这类低速设备足够）；
 *   ④ 初始化后立即 BEEP_OFF()，保证上电默认不响。
 */
void BEEP_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;   /* GPIO 初始化结构体 */

    /* ① 使能 PA8 所在端口 GPIOA 的时钟 */
    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK, ENABLE);

    /* ②~③ 配置 PA8 为 50MHz 推挽输出 */
    GPIO_InitStructure.GPIO_Pin   = BEEP_GPIO_PIN;       /* 引脚：PA8 */
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;    /* 推挽输出 */
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;    /* 输出速度 */
    GPIO_Init(BEEP_GPIO_PORT, &GPIO_InitStructure);      /* 写入配置生效 */

    /* ④ 初始状态：关闭蜂鸣器（PA8 输出低电平） */
    BEEP_OFF();
}

/**
 * @brief  让蜂鸣器按「响-停-响-停…」的节奏鸣叫指定的次数
 * @param  times  鸣叫次数；0 表示不响直接返回
 * @param  on_ms  每次「响」持续的毫秒数
 * @param  off_ms 两次响之间的「停」间隔毫秒数
 * @note   本函数是阻塞式的：内部的延时期间 CPU 原地等待，不能同时做别的事；
 *         适合简单的提示音场景，若需要后台鸣叫应改用定时器。
 *
 * 执行流程：
 *   循环 times 次：置 PA8 高（响）-> 延时 on_ms -> 置 PA8 低（停）；
 *   若不是最后一次，再延时 off_ms 作为间隔；最后一次响完直接进入停止，不多等。
 */
void BEEP_BeepTimes(uint16_t times, uint16_t on_ms, uint16_t off_ms)
{
    uint16_t i;

    /* 边界处理：次数为 0 时无需任何动作，直接返回 */
    if (times == 0U)
    {
        return;
    }

    for (i = 0; i < times; i++)
    {
        BEEP_ON();                  /* PA8 高电平：三极管导通，蜂鸣器响 */
        SysTick_Delay_ms(on_ms);    /* 保持响 on_ms 毫秒 */
        BEEP_OFF();                 /* PA8 低电平：三极管截止，蜂鸣器停 */

        /* 只有前面还有下一次响时，才插入 off_ms 的间隔；
         * 最后一次响完不再空等，让函数尽快返回。 */
        if (i < (uint16_t)(times - 1U))
        {
            SysTick_Delay_ms(off_ms);
        }
    }
}
