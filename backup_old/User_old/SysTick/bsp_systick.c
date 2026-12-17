#include "bsp_systick.h"

/**
 * @brief  毫秒延时（SysTick，系统时钟 SystemCoreClock=72MHz）
 *         采用查询 COUNTFLAG 方式，不占用中断
 */
void SysTick_Delay_ms(uint32_t ms)
{
    uint32_t reload = SystemCoreClock / 1000UL - 1UL;   /* 1ms 重载值 = 71999 */

    SysTick->LOAD = reload;
    SysTick->VAL  = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    while (ms--)
    {
        while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0U)
        {
        }
    }

    SysTick->CTRL = 0UL;   /* 关闭 SysTick */
}
