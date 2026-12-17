/**
 * @file    stm32f10x_it.c
 * @brief   STM32F103ZET6 中断服务程序（FreeRTOS 工程）
 *
 * 说明：
 *   - SVC_Handler / PendSV_Handler / SysTick_Handler 三个内核异常由
 *     FreeRTOS 的 port.c 提供（FreeRTOSConfig.h 中做了宏映射），
 *     本文件不能再定义它们，否则会重复定义；
 *   - 本文件只保留 Cortex-M3 内核异常处理，以及本工程用到的外设中断：
 *       USART1_IRQHandler      : 串口接收 1 字节 -> 写入 xUartRxQueue
 *       EXTI0_IRQHandler       : K1(PA0)  边沿中断 -> 写入 xKeyQueue
 *       EXTI15_10_IRQHandler   : K2(PC13) 边沿中断 -> 写入 xKeyQueue
 *   - 中断服务程序只做最短事情：读数据/清标志 + 发消息到队列，
 *     真正的消抖、命令解析、动作执行都交给对应任务完成。
 */

#include "stm32f10x_it.h"
#include "stm32f10x_usart.h"
#include "stm32f10x_exti.h"
#include "FreeRTOS.h"
#include "queue.h"

/* main.c 中定义的内核对象（非 static，供中断发送消息） */
extern QueueHandle_t xKeyQueue;
extern QueueHandle_t xUartRxQueue;

/* 按键事件编码，与 main.c 中 Key_Task 保持一致 */
#define KEY_EVENT_K1    1U
#define KEY_EVENT_K2    2U

/*====================================================================
 * Cortex-M3 内核异常
 * 注：SVC_Handler / PendSV_Handler / SysTick_Handler 由 FreeRTOS port.c 实现
 *====================================================================*/

/**
 * @brief  NMI 不可屏蔽中断
 */
void NMI_Handler(void)
{
}

/**
 * @brief  HardFault 硬件错误：死循环等待调试器
 */
void HardFault_Handler(void)
{
    while (1)
    {
    }
}

/**
 * @brief  存储器管理错误
 */
void MemManage_Handler(void)
{
    while (1)
    {
    }
}

/**
 * @brief  总线错误
 */
void BusFault_Handler(void)
{
    while (1)
    {
    }
}

/**
 * @brief  用法错误
 */
void UsageFault_Handler(void)
{
    while (1)
    {
    }
}

/**
 * @brief  调试监视器异常
 */
void DebugMon_Handler(void)
{
}

/*====================================================================
 * 外设中断
 *====================================================================*/

/**
 * @brief  USART1 接收中断：每收到 1 个字节就送入 xUartRxQueue
 * @note   队列元素类型 uint8_t；若队列满则丢弃当前字节（不阻塞中断）
 */
void USART1_IRQHandler(void)
{
    uint8_t          ch;
    BaseType_t       xHigherPriorityTaskWoken = pdFALSE;

    if (USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
    {
        ch = (uint8_t)USART_ReceiveData(USART1);   /* 读 DR 同时清 RXNE 标志 */

        if (xUartRxQueue != NULL)
        {
            (void)xQueueSendFromISR(xUartRxQueue, &ch, &xHigherPriorityTaskWoken);
        }

        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

/**
 * @brief  EXTI0 中断服务程序：K1(PA0) 边沿触发
 * @note   双边沿都会进入本函数，按键按下/松开的状态判断与 20ms 消抖在 Key_Task 中完成
 */
void EXTI0_IRQHandler(void)
{
    uint8_t          event = KEY_EVENT_K1;
    BaseType_t       xHigherPriorityTaskWoken = pdFALSE;

    if (EXTI_GetITStatus(EXTI_Line0) != RESET)
    {
        EXTI_ClearITPendingBit(EXTI_Line0);

        if (xKeyQueue != NULL)
        {
            (void)xQueueSendFromISR(xKeyQueue, &event, &xHigherPriorityTaskWoken);
        }

        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

/**
 * @brief  EXTI15_10 中断服务程序：K2(PC13) 经 EXTI13 触发
 */
void EXTI15_10_IRQHandler(void)
{
    uint8_t          event = KEY_EVENT_K2;
    BaseType_t       xHigherPriorityTaskWoken = pdFALSE;

    if (EXTI_GetITStatus(EXTI_Line13) != RESET)
    {
        EXTI_ClearITPendingBit(EXTI_Line13);

        if (xKeyQueue != NULL)
        {
            (void)xQueueSendFromISR(xKeyQueue, &event, &xHigherPriorityTaskWoken);
        }

        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}
