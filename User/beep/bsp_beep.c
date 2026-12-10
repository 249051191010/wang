#include "bsp_beep.h"
#include "bsp_systick.h"

/**
 * @brief  初始化 PA8 为推挽输出，初始关闭蜂鸣器
 */
void BEEP_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_GPIO_PORT, &GPIO_InitStructure);

    BEEP_OFF();
}

/**
 * @brief  蜂鸣器响 times 次
 * @param  times  响的次数
 * @param  on_ms  每次响的毫秒数
 * @param  off_ms 两次响之间的间隔毫秒数
 */
void BEEP_BeepTimes(uint16_t times, uint16_t on_ms, uint16_t off_ms)
{
    uint16_t i;

    if (times == 0U)
    {
        return;
    }

    for (i = 0; i < times; i++)
    {
        BEEP_ON();
        SysTick_Delay_ms(on_ms);
        BEEP_OFF();

        if (i < (uint16_t)(times - 1U))
        {
            SysTick_Delay_ms(off_ms);
        }
    }
}
