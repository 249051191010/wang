#ifndef __BSP_DHT11_H
#define __BSP_DHT11_H

#include "stm32f10x.h"

/**
 * @file    bsp_dht11.h
 * @brief   DHT11 温湿度传感器驱动（PE6 单总线，TIM4 做 1us 时基）
 *
 * 硬件连接（野火指南者 STM32F103ZET6）：
 *   DHT11 的 DATA 脚 -> PE6（板载 4.7k 上拉到 3V3）
 *   VDD -> 3V3，GND -> GND
 *
 * 时序要点：
 *   主机起始信号 = 拉低总线至少 18ms（本工程用 20ms），再释放总线；
 *   DHT11 应答后连续输出 40bit 数据（湿度整数/小数、温度整数/小数、校验和）。
 */

/**
 * @brief  初始化 DHT11：TIM4 1MHz 时基 + PE6 开漏输出并释放总线
 */
void DHT11_Init(void);

/**
 * @brief  起始信号第一步：主机拉低总线
 * @note   调用后需用 vTaskDelay 保持约 20ms 再调用 DHT11_ReadAfterStart()
 */
void DHT11_StartSignal(void);

/**
 * @brief  起始信号第二步：释放总线并读取 40bit 数据（含校验）
 * @param  data 5 字节缓冲区：湿度整数/湿度小数/温度整数/温度小数/校验和
 * @retval  0  成功
 * @retval -1  无应答（超时）
 * @retval -2  校验和错误或数值超出量程
 * @note   内部为 us 级忙等（正常约 4ms），RTOS 中应放在 vTaskSuspendAll() 内调用
 */
int DHT11_ReadAfterStart(uint8_t *data);

#endif /* __BSP_DHT11_H */
