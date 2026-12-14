/**
 * @file    app_usart_echo.c
 * @brief   野火指南者 —— 串口回响(Echo)主程序
 *
 * 核心功能：
 *   串口 USART1(PA9/PA10) 工作于 115200-8N-1，实现「只回响最后一位」：
 *     - 手动逐个字符慢慢输入：每输入一个字符就回显一个（间隔 > 20ms）；
 *     - 一次快速发多个字符（间隔 < 20ms）：整串结束后只回显最后一个字符。
 *
 * 实现原理（字符间超时）：
 *   接收中断只把收到的字符存起来、清零空闲计数；主循环检测到有字符后，
 *   等待连续 20ms 没有新字符（说明一串输入已结束），才取出最后一个字符回显。
 *
 * 同时保留上一阶段的成果：
 *   K1(PA0/EXTI0)    按一次翻转七色灯
 *   K2(PC13/EXTI13)  按一次翻转蜂鸣器
 *
 * 上电后通过串口发送一行提示文字，方便确认串口已正常工作。
 *
 * 注意：
 *   本程序自带 main()，不修改、不使用 User\main.c；
 *   Keil 工程中 main.c 与旧程序均设为「不参与编译」，避免 main 重复定义。
 */

#include "stm32f10x.h"      /* 器件头文件 */
#include "bsp_usart.h"      /* 串口驱动：USART1_Init / Usart_SendString */
#include "bsp_led.h"        /* 七色灯驱动 */
#include "bsp_beep.h"       /* 蜂鸣器驱动 */
#include "bsp_key_exti.h"   /* EXTI 按键驱动与按键标志 */
#include "bsp_systick.h"    /* 毫秒延时，用于串口字符间超时判断 */

/**
 * @brief  主函数：初始化外设后进入循环，串口回响由中断自动完成
 */
int main(void)
{
    uint8_t led_on  = 0U;    /* 七色灯当前状态：0=灭，1=亮 */
    uint8_t beep_on = 0U;    /* 蜂鸣器当前状态：0=停，1=响 */

    /* ---------- 外设初始化 ---------- */
    LED_GPIO_Config();   /* 七色灯 PB5/PB0/PB1 */
    BEEP_Init();         /* 蜂鸣器 PA8 */
    KEY_EXTI_Init();     /* K1=PA0/EXTI0、K2=PC13/EXTI13 外部中断 */
    USART1_Init();       /* USART1：115200-8N-1，使能接收中断 */

    /* ---------- 上电默认状态 ---------- */
    LED_AllOff();
    BEEP_OFF();

    /* 打印开机提示：串口助手设置为 115200、8N1，打开串口即可看到 */
    Usart_SendString("\r\nUSART1 Echo Ready, baud=115200\r\n");
    Usart_SendString("Only the LAST char of a string will be echoed.\r\n");

    /* ---------- 主循环 ---------- */
    while (1)
    {
        /* ===== 串口回显：字符间超时后只回显最后一个字符 ===== */
        if (g_rx_flag)
        {
            /* 等待「连续 RX_IDLE_TIMEOUT_MS 毫秒没有新字符」——
             * 期间若又收到字符，中断会把 g_rx_idle_ms 清零，这里就会继续等，
             * 直到整串字符全部到齐、静默足够久，才认为这一串输入结束。 */
            while (g_rx_idle_ms < RX_IDLE_TIMEOUT_MS)
            {
                SysTick_Delay_ms(1U);
                g_rx_idle_ms++;     /* 每过 1ms 累加；若期间收到新字符，中断会清零重新计时 */
            }

            /* 一串输入结束：取出最后收到的字符，原样回显一次 */
            Usart_SendByte(Usart_PopRx());
        }

        /* K1：翻转七色灯 */
        if (g_key1_pressed)
        {
            g_key1_pressed = 0U;            /* 清标志，表示已响应 */
            led_on ^= 1U;                   /* 状态取反 */
            if (led_on)
            {
                LED_SetColor(LED_COLOR_WHITE);  /* 白光 */
            }
            else
            {
                LED_AllOff();                   /* 熄灭 */
            }
        }

        /* K2：翻转蜂鸣器 */
        if (g_key2_pressed)
        {
            g_key2_pressed = 0U;
            beep_on ^= 1U;
            if (beep_on)
            {
                BEEP_ON();
            }
            else
            {
                BEEP_OFF();
            }
        }
    }
}
