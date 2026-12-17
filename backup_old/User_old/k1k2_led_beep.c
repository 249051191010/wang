/**
  * @file    k1k2_led_beep.c
  * @brief   野火指南者 STM32F103VET6：K1 控制 RGB 灯亮灭，K2 控制蜂鸣器响停
  *
  * 原理图连接（野火_指南者原理图_2020-05-06.pdf）：
  *   K1  -> PA0，按下为高电平（外部 4.7K 下拉）
  *   K2  -> PC13，按下为高电平（外部 4.7K 下拉）
  *   RGB LED D3：共阳接 3V3，PB5=LED_R、PB0=LED_G、PB1=LED_B，低电平点亮
  *   BEEP：PA8 经 R19 驱动 NPN Q4，高电平蜂鸣器响
  *
  * 说明：本文件是新增文件，不修改 User\main.c。
  */

#include "stm32f10x.h"
#include "bsp_led.h"

/* ---------------- 按键定义 ---------------- */
#define KEY1_GPIO_PORT      GPIOA
#define KEY1_GPIO_CLK       RCC_APB2Periph_GPIOA
#define KEY1_GPIO_PIN       GPIO_Pin_0

#define KEY2_GPIO_PORT      GPIOC
#define KEY2_GPIO_CLK       RCC_APB2Periph_GPIOC
#define KEY2_GPIO_PIN       GPIO_Pin_13

#define KEY_PRESSED         1U
#define KEY_DEBOUNCE_MS     20U

/* ---------------- 蜂鸣器定义 ---------------- */
#define BEEP_GPIO_PORT      GPIOA
#define BEEP_GPIO_CLK       RCC_APB2Periph_GPIOA
#define BEEP_GPIO_PIN       GPIO_Pin_8

#define BEEP_ON()           GPIO_SetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)
#define BEEP_OFF()          GPIO_ResetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)

/**
 * @brief  毫秒级延时（使用 SysTick 轮询，不占用中断）
 */
static void Delay_ms(uint32_t ms)
{
    uint32_t reload = SystemCoreClock / 1000UL - 1UL;

    SysTick->LOAD = reload;
    SysTick->VAL  = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    while (ms--)
    {
        while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0U)
        {
        }
    }

    SysTick->CTRL = 0UL;
}

/**
 * @brief  初始化 K1(PA0)、K2(PC13) 为下拉输入
 */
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

/**
 * @brief  初始化蜂鸣器 PA8 为推挽输出，初始关闭
 */
static void BEEP_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_GPIO_PORT, &GPIO_InitStructure);

    BEEP_OFF();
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
 * @brief  主程序：K1 每次按下翻转 RGB 灯（白光/灭），K2 每次按下翻转蜂鸣器（响/停）
 */
int main(void)
{
    uint8_t key1_last = 0U;
    uint8_t key2_last = 0U;
    uint8_t key1_now;
    uint8_t key2_now;
    uint8_t led_on = 0U;
    uint8_t beep_on = 0U;

    LED_GPIO_Config();     /* PB5/PB0/PB1，共阳低电平有效 */
    KEY_GPIO_Config();     /* PA0 / PC13，按下为高 */
    BEEP_GPIO_Config();    /* PA8，高电平响 */

    LED_AllOff();
    BEEP_OFF();

    while (1)
    {
        /* ---- K1：翻转灯 ---- */
        key1_now = KEY1_IsPressed();
        if (key1_now != key1_last)
        {
            Delay_ms(KEY_DEBOUNCE_MS);
            key1_now = KEY1_IsPressed();
            if (key1_now != key1_last)
            {
                key1_last = key1_now;
                if (key1_now == KEY_PRESSED)
                {
                    led_on ^= 1U;
                    if (led_on)
                    {
                        LED_SetColor(LED_COLOR_WHITE);   /* RGB 全亮（白光） */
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
            Delay_ms(KEY_DEBOUNCE_MS);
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

        Delay_ms(5U);
    }
}
