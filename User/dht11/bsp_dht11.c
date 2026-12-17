/**
 * @file    bsp_dht11.c
 * @brief   DHT11 温湿度传感器驱动（PE6 单总线，TIM4 做 1us 时基）
 *
 * 说明：
 *   - TIM4 挂在 APB1 上，APB1 定时器时钟 = 72MHz（APB1 预分频 2，定时器倍频 x2），
 *     预分频 72-1 得到 1MHz 计数频率，即 1 个计数 = 1us。
 *   - PE6 配置为开漏输出（Out_OD），输出 1 时由板载 4.7k 电阻上拉到高电平，
 *     输出 0 时由 MCU 拉低；读取 IDR 可得到总线实际电平。
 */

#include "bsp_dht11.h"
#include "stm32f10x_tim.h"

/*====================================================================
 * 引脚与参数定义
 *====================================================================*/
#define DHT11_GPIO_PORT        GPIOE
#define DHT11_GPIO_PIN         GPIO_Pin_6
#define DHT11_GPIO_CLK         RCC_APB2Periph_GPIOE

#define DHT11_TIMx             TIM4
#define DHT11_TIM_CLK          RCC_APB1Periph_TIM4

#define DHT11_WAIT_TIMEOUT_US  200U    /* 单次等待超时(us) */
#define DHT11_BIT_THRESHOLD_US 50U     /* 高电平 >50us 判为 1，否则为 0 */

/*====================================================================
 * 内部函数
 *====================================================================*/

/**
 * @brief  TIM4 时基初始化：72MHz / (71+1) = 1MHz，1 个计数 = 1us
 */
static void DHT11_Tick_Init(void)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;

    RCC_APB1PeriphClockCmd(DHT11_TIM_CLK, ENABLE);

    TIM_TimeBaseStructInit(&TIM_TimeBaseStructure);
    TIM_TimeBaseStructure.TIM_Prescaler     = 72U - 1U;
    TIM_TimeBaseStructure.TIM_Period        = 0xFFFFU;
    TIM_TimeBaseStructure.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(DHT11_TIMx, &TIM_TimeBaseStructure);

    TIM_SetCounter(DHT11_TIMx, 0U);
    TIM_Cmd(DHT11_TIMx, ENABLE);
}

/**
 * @brief  计算从 start 时刻到现在的微秒数（16 位计数器回绕自动处理）
 */
static uint16_t DHT11_Elapsed_us(uint16_t start)
{
    return (uint16_t)(DHT11_TIMx->CNT - start);
}

/**
 * @brief  基于 TIM4 的微秒延时
 */
static void DHT11_Delay_us(uint16_t us)
{
    uint16_t start = (uint16_t)DHT11_TIMx->CNT;

    while (DHT11_Elapsed_us(start) < us)
    {
        /* 空转等待 */
    }
}

/**
 * @brief  初始化 PE6 为开漏输出并释放总线（输出高）
 */
static void DHT11_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(DHT11_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = DHT11_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_OD;   /* 开漏，配合外部 4.7k 上拉 */
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_GPIO_PORT, &GPIO_InitStructure);

    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);      /* 释放总线 */
}

/*====================================================================
 * 对外接口
 *====================================================================*/

/**
 * @brief  初始化 DHT11：时基 + GPIO
 */
void DHT11_Init(void)
{
    DHT11_Tick_Init();
    DHT11_GPIO_Config();
}

/**
 * @brief  起始信号第一步：主机拉低总线
 */
void DHT11_StartSignal(void)
{
    GPIO_ResetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);
}

/**
 * @brief  读取 DHT11 一次（40bit），带校验
 * @param  data 5 字节缓冲区
 * @retval  0 成功；-1 超时无响应；-2 校验和错误或数值超出量程
 */
int DHT11_ReadAfterStart(uint8_t *data)
{
    uint16_t start;
    uint16_t high_us;
    uint32_t i;

    data[0] = data[1] = data[2] = data[3] = data[4] = 0U;

    /* ① 主机释放总线（起始低电平已由 DHT11_StartSignal 完成），等待 30us */
    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);
    DHT11_Delay_us(30U);

    /* ② 等待 DHT11 应答低电平 */
    start = (uint16_t)DHT11_TIMx->CNT;
    while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != 0U)
    {
        if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US)
        {
            return -1;
        }
    }

    /* ③ 等待应答低电平结束 */
    start = (uint16_t)DHT11_TIMx->CNT;
    while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == 0U)
    {
        if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US)
        {
            return -1;
        }
    }

    /* ④ 等待应答高电平结束（漏掉这一步会把应答高电平当成第 1 位） */
    start = (uint16_t)DHT11_TIMx->CNT;
    while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != 0U)
    {
        if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US)
        {
            return -1;
        }
    }

    /* ⑤ 逐位读取 40bit：每位 = 约 54us 低电平 + 24us(0)/71us(1) 高电平 */
    for (i = 0U; i < 40U; i++)
    {
        start = (uint16_t)DHT11_TIMx->CNT;
        while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == 0U)
        {
            if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US)
            {
                return -1;
            }
        }

        start = (uint16_t)DHT11_TIMx->CNT;
        while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != 0U)
        {
            if (DHT11_Elapsed_us(start) >= DHT11_WAIT_TIMEOUT_US)
            {
                return -1;
            }
        }
        high_us = DHT11_Elapsed_us(start);

        if (high_us >= DHT11_BIT_THRESHOLD_US)
        {
            data[i >> 3] |= (uint8_t)(1U << (7U - (i & 7U)));  /* 高位先传 */
        }
    }

    /* ⑥ 校验：校验字节 = 湿度整数 + 湿度小数 + 温度整数 + 温度小数 */
    if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4])
    {
        return -2;
    }

    /* 丢弃全 0 帧（总线异常/传感器未就绪时可能恰好校验通过） */
    if ((data[0] == 0U) && (data[1] == 0U) && (data[2] == 0U) && (data[3] == 0U))
    {
        return -2;
    }

    /* 数值合理性检查：湿度 0~95%RH，温度 0~60℃，小数字节 0~9 */
    if ((data[0] > 95U) || (data[2] > 60U) || (data[1] > 9U) || (data[3] > 9U))
    {
        return -2;
    }

    return 0;
}
