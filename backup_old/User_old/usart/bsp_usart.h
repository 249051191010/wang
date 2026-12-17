#ifndef __BSP_USART_H
#define __BSP_USART_H

#include "stm32f10x.h"

/*====================================================================
 * 串口模块（野火指南者开发板）—— USART1
 *
 * 硬件连接（依据原理图 "USB转串口" 部分）：
 *   USART1_TX -> PA9  -> CH340G 的 RXD(3脚)
 *   USART1_RX -> PA10 -> CH340G 的 TXD(2脚)
 *   CH340G 的 USB 口接电脑，于是电脑串口助手 ↔ 单片机 USART1 双向通信。
 *
 * 通信参数：115200 波特率、8 位数据、1 位停止位、无校验、无硬件流控。
 *
 * 回响（Echo）功能说明：
 *   电脑上发什么字符，单片机就原样发回什么字符。
 *   实现方式：使能 USART1「接收中断(RXNE)」，每收到 1 字节就进入中断服务程序，
 *   在中断里读出该字节、再立刻通过串口发送回去。
 *====================================================================*/

/* ---------- USART1 硬件相关定义 ---------- */
#define DEBUG_USARTx              USART1                       /* 使用 USART1 */
#define DEBUG_USART_CLK           RCC_APB2Periph_USART1        /* USART1 时钟（挂 APB2 总线）*/
#define DEBUG_USART_GPIO_CLK      RCC_APB2Periph_GPIOA         /* PA9/PA10 所属 GPIOA 时钟 */
#define DEBUG_USART_BAUDRATE      115200                       /* 波特率 */

#define DEBUG_USART_TX_GPIO_PORT  GPIOA                        /* TX 所在端口 */
#define DEBUG_USART_TX_GPIO_PIN   GPIO_Pin_9                   /* TX -> PA9 */
#define DEBUG_USART_RX_GPIO_PORT  GPIOA                        /* RX 所在端口 */
#define DEBUG_USART_RX_GPIO_PIN   GPIO_Pin_10                  /* RX -> PA10 */

#define DEBUG_USART_IRQn          USART1_IRQn                  /* USART1 中断向量号 */

/* 字符间超时时间(ms)：收到一个字符后，若连续这么久没有新字符，
 * 就认为「一串输入结束」，此时只回显最后收到的那个字符。
 *   - 手动逐字输入：两次按键间隔远大于 20ms，所以每输一个就回显一个；
 *   - 一次发送多个字符（间隔远小于 20ms）：整串结束后只回显最后一个。 */
#define RX_IDLE_TIMEOUT_MS        20U

/*====================================================================
 * 全局接收缓冲区 / 标志（中断与主循环通信用）
 *
 * 中断只负责接收：把收到的字符存进 g_rx_byte、置位 g_rx_flag 并清零空闲计数；
 * 真正的回显放到主循环，用「字符间超时」判断一串输入是否结束。
 * volatile：变量会被中断异步修改，必须防止编译器优化掉读取。
 *====================================================================*/
extern volatile uint8_t g_rx_flag;    /* 收到新字节标志：1=有未处理字符（标志位，仍用 uint8_t） */
extern volatile char    g_rx_byte;    /* 最近一次接收到的字符（char 类型） */
extern volatile uint16_t g_rx_idle_ms;/* 字符间空闲计数：中断收到字符清零，主循环累加 */

/**
 * @brief  初始化 USART1：GPIO(PA9/PA10) + 串口参数 + 接收中断 + NVIC
 * @note   115200-8-N-1，使能 RXNE 接收中断；初始化后即可收发
 */
void USART1_Init(void);

/**
 * @brief  通过 USART1 发送单个字符（阻塞等待发送完成）
 * @param  ch 要发送的字符（char 类型）
 */
void Usart_SendByte(char ch);

/**
 * @brief  通过 USART1 发送字符串（阻塞方式，遇到 '\0' 结束）
 * @param  str 指向以 '\0' 结尾的字符串
 */
void Usart_SendString(const char *str);

/**
 * @brief  取出本串输入最后收到的字符并清除标志（临界区保护）
 * @retval char 最后一个收到的字符
 */
char Usart_PopRx(void);

/**
 * @brief  查询接收环形缓冲区里是否有待读字符（供 RTOS 任务按序读取整串）
 * @retval 1=有数据，0=空
 */
uint8_t Usart_RxAvailable(void);

/**
 * @brief  从接收环形缓冲区取出最早收到的一个字符（先进先出）
 * @retval 取到的字符；缓冲区空时返回 0
 */
char Usart_RxGet(void);

/**
 * @brief  清空接收环形缓冲区
 */
void Usart_RxFlush(void);

#endif /* __BSP_USART_H */
