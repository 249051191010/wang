/**
  * @file    app_k1k2_led_beep.c
  * @brief   野火指南者 STM32F103VET6：K1 控制七色灯亮灭，K2 控制蜂鸣器响停
  *
  * 本程序引用同工程已有代码：
  *   User\Led\bsp_led.c/h      —— 七色 RGB 灯（PB5/PB0/PB1，共阳低电平点亮）
  *   User\SysTick\bsp_systick.c/h —— 毫秒延时
  *   User\beep\bsp_beep.c/h    —— 蜂鸣器（PA8 高电平响，整理自 main.c.sos_backup）
  *
  * 按键（野火_指南者原理图_2020-05-06.pdf）：
  *   K1 -> PA0，按下为高电平（外部 4.7K 下拉）
  *   K2 -> PC13，按下为高电平
  *
  * 说明：本文件是新增文件，不修改 User\main.c 的内容。
  */

#include "stm32f10x.h"
#include "bsp_led.h"
#include "bsp_systick.h"
#include "bsp_beep.h"

/* ---------------- 按键定义 ---------------- */
#define KEY1_GPIO_PORT      GPIOA
#define KEY1_GPIO_CLK       RCC_APB2Periph_GPIOA
#define KEY1_GPIO_PIN       GPIO_Pin_0

#define KEY2_GPIO_PORT      GPIOC
#define KEY2_GPIO_CLK       RCC_APB2Periph_GPIOC
#define KEY2_GPIO_PIN       GPIO_Pin_13

#define KEY_PRESSED         1U
#define KEY_DEBOUNCE_MS     20U

static void KEY_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(KEY1_GPIO_CLK | KEY2_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IPD;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

    GPIO_InitStructure.GPIO_Pin = KEY1_GPIO_PIN;
    GPIO_Init(KEY1_GPIO_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = KEY2_GPIO_PIN;
    GPIO_Init(KEY2_GPIO_PORT, &GPIO_InitStructure);
}

static uint8_t KEY1_IsPressed(void)
{
    return (GPIO_ReadInputDataBit(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == Bit_SET) ? KEY_PRESSED : 0U;
}

static uint8_t KEY2_IsPressed(void)
{
    return (GPIO_ReadInputDataBit(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == Bit_SET) ? KEY_PRESSED : 0U;
}

/**
 * @brief  主程序：K1 翻转七色灯（白光/灭），K2 翻转蜂鸣器（响/停）
 */
int main(void)
{
    uint8_t key1_last = 0U;
    uint8_t key2_last = 0U;
    uint8_t key1_now;
    uint8_t key2_now;
    uint8_t led_on = 0U;
    uint8_t beep_on = 0U;

    LED_GPIO_Config();     /* 七色灯：PB5/PB0/PB1 */
    BEEP_Init();           /* 蜂鸣器：PA8 */
    KEY_GPIO_Config();     /* 按键：PA0 / PC13 */

    LED_AllOff();
    BEEP_OFF();

    while (1)
    {
        /* ---- K1：翻转七色灯 ---- */
        key1_now = KEY1_IsPressed();
        if (key1_now != key1_last)
        {
            SysTick_Delay_ms(KEY_DEBOUNCE_MS);
            key1_now = KEY1_IsPressed();
            if (key1_now != key1_last)
            {
                key1_last = key1_now;
                if (key1_now == KEY_PRESSED)
                {
                    led_on ^= 1U;
                    if (led_on)
                    {
                        LED_SetColor(LED_COLOR_WHITE);   /* 七色灯白光 */
                    }
                    else
                    {
                        LED_AllOff();
                    }
                }
            }
        }

        /* ---- K2：翻转蜂鸣器 ---- */
        key2_now = KEY2_IsPressed();
        if (key2_now != key2_last)
        {
            SysTick_Delay_ms(KEY_DEBOUNCE_MS);
            key2_now = KEY2_IsPressed();
            if (key2_now != key2_last)
            {
                key2_last = key2_now;
                if (key2_now == KEY_PRESSED)
                {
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

        SysTick_Delay_ms(5U);
    }
}
