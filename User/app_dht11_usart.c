/**
 * @file    app_dht11_usart.c
 * @brief   野火指南者 —— DHT11 温湿度采集 + 串口显示 + K1/K2 控制灯和蜂鸣器
 *
 * 硬件连接（依据《野火_指南者原理图_2020-05-06》）：
 *   DHT11/DS18B20 接口的 DATA 脚 -> PE6（板载 R71 4.7k 上拉到 3V3）
 *   DHT11 的 VDD 接 3V3，GND 接 GND（该接口默认不焊传感器，需外接 DHT11）
 *   USART1_TX -> PA9、USART1_RX -> PA10，经板载 CH340G 转 USB 到电脑
 *   K1 -> PA0（EXTI0），K2 -> PC13（EXTI13）
 *   七色灯 -> PB5/PB0/PB1（共阳，低电平点亮），蜂鸣器 -> PA8（高电平响）
 *
 * 串口助手参数：115200 波特率、8 数据位、1 停止位、无校验、无流控。
 * 功能：每 2.5s 输出一次温湿度；按 K1 翻转七色灯，按 K2 翻转蜂鸣器。
 *
 * 说明：
 *   1) 本程序自带 main()，不修改、不编译 User\main.c，避免 main 重复定义；
 *   2) DHT11 的 us 级计时使用 TIM2，不占用 SysTick —— 因为按键驱动在中断里
 *      用 SysTick_Delay_ms() 做消抖，会重配并关闭 SysTick，若共用会导致测温错乱。
 */

#include "stm32f10x.h"      /* 器件头文件（SystemCoreClock、寄存器定义） */
#include "stm32f10x_tim.h"  /* TIM2 时基：DHT11 微秒计时 */
#include "misc.h"           /* NVIC：读 DHT11 时短暂屏蔽按键中断 */
#include "bsp_usart.h"      /* USART1：USART1_Init / Usart_SendString / Usart_SendByte */
#include "bsp_led.h"        /* 七色灯：LED_GPIO_Config / LED_SetColor / LED_AllOff */
#include "bsp_beep.h"       /* 蜂鸣器：BEEP_Init / BEEP_ON / BEEP_OFF */
#include "bsp_key_exti.h"   /* K1/K2：KEY_EXTI_Init / g_key1_pressed / g_key2_pressed */

/*====================================================================
 * DHT11 引脚：PE6
 * 采用开漏输出(OD)：输出 1 时引脚高阻，由板载 4.7k 上拉电阻拉高，
 * DHT11 与 MCU 都能拉低总线；读 IDR 即可得到总线实际电平。
 *====================================================================*/
#define DHT11_GPIO_PORT        GPIOE
#define DHT11_GPIO_PIN         GPIO_Pin_6
#define DHT11_GPIO_CLK         RCC_APB2Periph_GPIOE

#define DHT11_WAIT_TIMEOUT_US  200U    /* 应答/数据位等待超时(us) */
#define DHT11_BIT_THRESHOLD_US 50U     /* 高电平 >50us 判为 1，否则为 0 */

/*====================================================================
 * TIM2 时基：72MHz / (71+1) = 1MHz，即 1 个计数 = 1us
 * 计数上限 0xFFFF(65535us)，所有单次等待均小于该值。
 *====================================================================*/
static void DHT11_Tick_Init(void)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM2, ENABLE);

    TIM_TimeBaseStructInit(&TIM_TimeBaseStructure);
    TIM_TimeBaseStructure.TIM_Prescaler = 72U - 1U;     /* 72MHz -> 1MHz */
    TIM_TimeBaseStructure.TIM_Period    = 0xFFFFU;      /* 65535us 后回绕 */
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM2, &TIM_TimeBaseStructure);

    TIM_SetCounter(TIM2, 0U);
    TIM_Cmd(TIM2, ENABLE);
}

/**
 * @brief  计算从 start 时刻到现在经过的微秒数（16 位回绕用强制转换处理）
 */
static uint16_t DHT11_Elapsed_us(uint16_t start)
{
    return (uint16_t)(TIM2->CNT - start);
}

/**
 * @brief  微秒延时（基于 TIM2）
 */
static void DHT11_Delay_us(uint16_t us)
{
    uint16_t start = (uint16_t)TIM2->CNT;
    while (DHT11_Elapsed_us(start) < us)
    {
        /* 空转等待 */
    }
}

/**
 * @brief  毫秒延时（拆成多个 1ms，避免超过 TIM2 一次计数周期）
 */
static void DHT11_Delay_ms(uint32_t ms)
{
    while (ms--)
    {
        DHT11_Delay_us(1000U);
    }
}

/**
 * @brief  初始化 PE6 为开漏输出，并释放总线（输出高）
 */
static void DHT11_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(DHT11_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = DHT11_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_OD;   /* 开漏，配合外部4.7k上拉 */
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_GPIO_PORT, &GPIO_InitStructure);

    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);      /* 释放总线，空闲为高 */
}

/**
 * @brief  读取 DHT11 一次（40bit），带校验
 * @param  data 5 字节缓冲区：湿度整数/湿度小数/温度整数/温度符号+小数/校验和
 * @retval  0 成功；-1 超时无响应；-2 校验和错误或数值超出量程
 */
static int DHT11_Read(uint8_t *data)
{
    uint16_t start;
    uint16_t high_us;
    uint32_t i;

    data[0] = data[1] = data[2] = data[3] = data[4] = 0U;

    /* ① 主机起始信号：拉低 20ms（规格要求 18~30ms），然后释放 30us */
    GPIO_ResetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);
    DHT11_Delay_ms(20U);
    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);
    DHT11_Delay_us(30U);

    /* ② 等待 DHT11 应答低电平（典型 83us） */
    start = (uint16_t)TIM2->CNT;
    while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != 0U)
    {
        if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US) return -1;
    }

    /* ③ 等待应答低电平结束 -> 总线变高（应答高电平开始） */
    start = (uint16_t)TIM2->CNT;
    while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == 0U)
    {
        if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US) return -1;
    }

    /* ④ 再等应答高电平结束 -> 总线变低（第 1 位数据的低电平开始）
     * 注意：应答高电平约 87us，与数据位“1”的高电平(约 71us)宽度接近，
     * 若漏掉这一步，会把应答高电平误读成第 1 位，导致 40bit 整体错位。 */
    start = (uint16_t)TIM2->CNT;
    while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != 0U)
    {
        if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US) return -1;
    }

    /* ⑤ 逐位读取 40bit：每位 = 约 54us 低电平 + 24us(0)/71us(1) 高电平 */
    for (i = 0U; i < 40U; i++)
    {
        /* 等本位的低电平结束，变高 */
        start = (uint16_t)TIM2->CNT;
        while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == 0U)
        {
            if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US) return -1;
        }

        /* 测量高电平宽度，区分 0 和 1 */
        start = (uint16_t)TIM2->CNT;
        while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != 0U)
        {
            if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US) return -1;
        }
        high_us = DHT11_Elapsed_us(start);

        if (high_us >= DHT11_BIT_THRESHOLD_US)
        {
            data[i >> 3] |= (uint8_t)(1U << (7U - (i & 7U)));  /* 高位先传 */
        }
    }

    /* ⑥ 校验：校验字节 = 湿度高+湿度低+温度高+温度低 */
    if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4])
    {
        return -2;
    }

    /* 数值合理性检查：DHT11 湿度 5~95%RH、温度 -20~60℃
     * 即使校验偶然通过，超出量程也视为无效，避免显示 141%RH 这类错误值 */
    if ((data[0] > 95U) || (data[2] > 60U))
    {
        return -2;
    }

    return 0;
}

/**
 * @brief  读 DHT11，期间短暂屏蔽 K1/K2 外部中断
 * @note   按键 ISR 里有 20ms 消抖延时，若恰好在 DHT11 单总线读取过程中触发，
 *         会打断严格时序；屏蔽约 25ms 不会丢失按键（NVIC 挂起位会保留）。
 */
static int DHT11_Read_WithKeyMask(uint8_t *data)
{
    int ret;

    NVIC_DisableIRQ(KEY1_EXTI_IRQn);
    NVIC_DisableIRQ(KEY2_EXTI_IRQn);

    ret = DHT11_Read(data);

    NVIC_EnableIRQ(KEY1_EXTI_IRQn);
    NVIC_EnableIRQ(KEY2_EXTI_IRQn);

    return ret;
}

/**
 * @brief  通过 USART1 发送无符号十进制整数（避免引入 printf 浮点库）
 */
static void Usart_SendUint(uint32_t value)
{
    char buf[11];
    uint8_t len = 0U;

    if (value == 0U)
    {
        Usart_SendByte('0');
        return;
    }

    while ((value > 0U) && (len < 10U))
    {
        buf[len++] = (char)('0' + (value % 10U));
        value /= 10U;
    }
    while (len > 0U)
    {
        Usart_SendByte(buf[--len]);
    }
}

/**
 * @brief  主函数：温湿度循环采集 + K1/K2 按键控制
 */
int main(void)
{
    uint8_t data[5];
    int ret;
    uint8_t led_on  = 0U;    /* 七色灯状态：0=灭，1=亮 */
    uint8_t beep_on = 0U;    /* 蜂鸣器状态：0=停，1=响 */
    uint16_t last_cnt;
    uint16_t now_cnt;
    uint32_t acc_us = 0U;

    DHT11_Tick_Init();      /* TIM2：DHT11 的 us 时基 */
    DHT11_GPIO_Config();
    USART1_Init();          /* USART1 115200-8N-1，PA9=TX / PA10=RX */
    LED_GPIO_Config();      /* 七色灯 PB5/PB0/PB1 */
    LED_AllOff();
    BEEP_Init();            /* 蜂鸣器 PA8 */
    BEEP_OFF();
    KEY_EXTI_Init();        /* K1=PA0/EXTI0，K2=PC13/EXTI13 */

    Usart_SendString("\r\n=== DHT11 Monitor + K1/K2 Control (115200-8N-1) ===\r\n");
    Usart_SendString("K1: toggle RGB LED   K2: toggle BEEP\r\n");

    /* 蜂鸣器自检：上电响 100ms，用于确认 PA8 硬件正常 */
    Usart_SendString("BEEP self-test 100ms...\r\n");
    BEEP_ON();
    DHT11_Delay_ms(100U);
    BEEP_OFF();

    Usart_SendString("DHT11 DATA = PE6, waiting 2s for sensor stable...\r\n");

    /* DHT11 上电后至少等待 2s 才稳定；先空读一次触发采样 */
    DHT11_Delay_ms(2000U);
    ret = DHT11_Read_WithKeyMask(data);
    (void)ret;
    DHT11_Delay_ms(2000U);

    last_cnt = (uint16_t)TIM2->CNT;

    /* 主循环不再使用阻塞延时：每次循环都检查按键，
     * 只有累计到 2.5s 才做一次 DHT11 读取，从而按键即时响应。 */
    while (1)
    {
        now_cnt = (uint16_t)TIM2->CNT;
        acc_us += (uint32_t)(uint16_t)(now_cnt - last_cnt);   /* TIM2 每计数=1us */
        last_cnt = now_cnt;

        /* ===== K1：翻转七色灯（白光 / 熄灭） ===== */
        if (g_key1_pressed)
        {
            g_key1_pressed = 0U;
            led_on ^= 1U;
            if (led_on)
            {
                LED_SetColor(LED_COLOR_WHITE);
                Usart_SendString("K1: LED ON\r\n");
            }
            else
            {
                LED_AllOff();
                Usart_SendString("K1: LED OFF\r\n");
            }
        }

        /* ===== K2：翻转蜂鸣器（响 / 停） ===== */
        if (g_key2_pressed)
        {
            g_key2_pressed = 0U;
            beep_on ^= 1U;
            if (beep_on)
            {
                BEEP_ON();
                Usart_SendString("K2: BEEP ON\r\n");
            }
            else
            {
                BEEP_OFF();
                Usart_SendString("K2: BEEP OFF\r\n");
            }
        }

        /* ===== 每 2.5s 采集一次温湿度并输出 ===== */
        if (acc_us >= 2500000UL)
        {
            acc_us = 0U;

            ret = DHT11_Read_WithKeyMask(data);   /* 内部阻塞约 25ms，期间按键中断被屏蔽 */

            if (ret == 0)
            {
                Usart_SendString("Humidity    : ");
                Usart_SendUint(data[0]);                /* 湿度整数 */
                Usart_SendByte('.');
                Usart_SendUint(data[1]);                /* 湿度小数(十分位) */
                Usart_SendString(" %RH\r\n");

                Usart_SendString("Temperature : ");
                if ((data[3] & 0x80U) != 0U)            /* Bit7=1 表示负温度 */
                {
                    Usart_SendByte('-');
                }
                Usart_SendUint(data[2]);                /* 温度整数 */
                Usart_SendByte('.');
                Usart_SendUint(data[3] & 0x7FU);        /* 温度小数(十分位) */
                Usart_SendString(" C\r\n\r\n");
            }
            else if (ret == -2)
            {
                Usart_SendString("DHT11 checksum error, retrying...\r\n\r\n");
            }
            else
            {
                Usart_SendString("DHT11 no response, check PE6 wiring.\r\n\r\n");
            }

            /* 读传感器阻塞了约 25ms，重新同步计时基准 */
            last_cnt = (uint16_t)TIM2->CNT;
        }
    }
}
