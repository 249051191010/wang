/**
 * @file    app_usart_cmd.c
 * @brief   野火指南者 —— 串口命令控制七色灯与蜂鸣器（运用 SysTick 时钟）
 *
 * 说明：
 *   本文件功能与 app_usart_echo.c 完全相同，是应要求新建的独立副本；
 *   原 app_usart_echo.c 保留不动。本文件已在 Keil 工程中接入并参与编译。
 *
 * 功能说明：
 *   串口 USART1(PA9/PA10) 工作于 115200-8N-1。
 *   在野火串口调试助手中发送单个字符命令，控制板载外设：
 *
 *     输入 '0'  -> 七色灯灭 + 蜂鸣器停（全灭）
 *     输入 '1'  -> 七色灯亮（白光）
 *     输入 '2'  -> 七色灯灭
 *     输入 '3'  -> 蜂鸣器响
 *     输入 '4'  -> 蜂鸣器停（不响）
 *
 *   K1(PA0/EXTI0)、K2(PC13/EXTI13) 按键控制仍保留：
 *     K1 翻转七色灯，K2 翻转蜂鸣器。
 *
 * SysTick 时钟信号的运用：
 *   本程序通过 bsp_systick.c 提供的 SysTick_Delay_ms()（基于 Cortex-M3
 *   内核 SysTick 定时器产生 1ms 时基）实现两处延时：
 *     ① 字符间超时：连续 20ms 收不到新字符，才认为一串命令输入结束；
 *     ② 命令执行后的短暂稳定/消抖延时，保证 GPIO 动作可靠。
 *
 * 注意：
 *   本程序自带 main()，不修改、不使用 User\main.c；
 *   Keil 工程中 main.c 与旧程序均设为「不参与编译」，避免 main 重复定义。
 */

#include "stm32f10x.h"      /* 器件头文件 */
#include "bsp_usart.h"      /* 串口驱动：USART1_Init / Usart_SendString / Usart_PopRx */
#include "bsp_led.h"        /* 七色灯驱动：LED_SetColor / LED_AllOff */
#include "bsp_beep.h"       /* 蜂鸣器驱动：BEEP_ON / BEEP_OFF */
#include "bsp_key_exti.h"   /* EXTI 按键驱动与按键标志 */
#include "bsp_systick.h"    /* SysTick 毫秒延时：字符间超时与命令消抖 */

/*-------- 命令字符定义（串口调试助手发送的单个字符） --------*/
#define CMD_ALL_OFF       '0'    /* 灯和蜂鸣器全灭 */
#define CMD_LED_ON        '1'    /* 灯亮 */
#define CMD_LED_OFF       '2'    /* 灯灭 */
#define CMD_BEEP_ON       '3'    /* 蜂鸣器响 */
#define CMD_BEEP_OFF      '4'    /* 蜂鸣器不响 */

#define CMD_STABLE_DELAY  10U    /* 命令执行后的稳定延时(ms)，用 SysTick 产生 */

/**
 * @brief  主函数：初始化外设后循环，解析串口命令控制灯与蜂鸣器
 */
int main(void)
{
    uint8_t led_on  = 0U;    /* 七色灯当前状态：0=灭，1=亮 */
    uint8_t beep_on = 0U;    /* 蜂鸣器当前状态：0=停，1=响 */
    char    cmd;             /* 从串口取出的命令字符 */

    /* ---------- 外设初始化 ---------- */
    LED_GPIO_Config();   /* 七色灯 PB5/PB0/PB1 */
    BEEP_Init();         /* 蜂鸣器 PA8 */
    KEY_EXTI_Init();     /* K1=PA0/EXTI0、K2=PC13/EXTI13 外部中断 */
    USART1_Init();       /* USART1：115200-8N-1，使能接收中断 */

    /* ---------- 上电默认状态 ---------- */
    LED_AllOff();
    BEEP_OFF();

    /* 打印命令菜单：串口助手设为 115200、8N1，打开串口即可看到 */
    Usart_SendString("\r\nUSART1 CMD Control Ready, baud=115200\r\n");
    Usart_SendString("0:ALL OFF  1:LED ON  2:LED OFF  3:BEEP ON  4:BEEP OFF\r\n");

    /* ---------- 主循环 ---------- */
    while (1)
    {
        /* ===== 串口命令解析 ===== */
        if (g_rx_flag)
        {
            /* 用 SysTick 延时等待「连续 20ms 无新字符」，判断一串输入结束。
             * 期间若又收到字符，中断会清零 g_rx_idle_ms，这里继续等待，
             * 直到整串收齐、静默足够久，才取出最后一个字符作为命令。 */
            while (g_rx_idle_ms < RX_IDLE_TIMEOUT_MS)
            {
                SysTick_Delay_ms(1U);       /* SysTick 产生 1ms 时基 */
                g_rx_idle_ms++;             /* 每 1ms 累加，新字符会清零重新计时 */
            }

            cmd = Usart_PopRx();            /* 取出命令字符（临界区保护） */

            /* 命令执行后用 SysTick 做短暂稳定延时，保证 GPIO 动作可靠 */
            SysTick_Delay_ms(CMD_STABLE_DELAY);

            /* 根据命令字符控制灯和蜂鸣器 */
            switch (cmd)
            {
                case CMD_ALL_OFF:           /* '0'：灯和蜂鸣器全灭 */
                    LED_AllOff();
                    BEEP_OFF();
                    led_on  = 0U;
                    beep_on = 0U;
                    Usart_SendString("CMD 0: ALL OFF\r\n");
                    break;

                case CMD_LED_ON:            /* '1'：灯亮（白光） */
                    LED_SetColor(LED_COLOR_WHITE);
                    led_on = 1U;
                    Usart_SendString("CMD 1: LED ON\r\n");
                    break;

                case CMD_LED_OFF:           /* '2'：灯灭 */
                    LED_AllOff();
                    led_on = 0U;
                    Usart_SendString("CMD 2: LED OFF\r\n");
                    break;

                case CMD_BEEP_ON:           /* '3'：蜂鸣器响 */
                    BEEP_ON();
                    beep_on = 1U;
                    Usart_SendString("CMD 3: BEEP ON\r\n");
                    break;

                case CMD_BEEP_OFF:          /* '4'：蜂鸣器不响 */
                    BEEP_OFF();
                    beep_on = 0U;
                    Usart_SendString("CMD 4: BEEP OFF\r\n");
                    break;

                default:                    /* 非法字符：提示无效命令 */
                    Usart_SendString("Invalid CMD\r\n");
                    break;
            }
        }

        /* ===== K1：翻转七色灯（按键控制保留） ===== */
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

        /* ===== K2：翻转蜂鸣器（按键控制保留） ===== */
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
