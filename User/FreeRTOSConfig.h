/**
 * @file    FreeRTOSConfig.h
 * @brief   FreeRTOS V9.0.0 配置文件（野火指南者 STM32F103，Cortex-M3，72MHz）
 *
 * 说明：
 *   1) 内核使用 V9.0.0，port 使用 portable/RVDS/ARM_CM3（Keil ARMCC 编译器）；
 *   2) 系统节拍 1ms（configTICK_RATE_HZ = 1000），所有任务延时均以 tick 为单位；
 *   3) 三个内核异常入口通过宏映射到启动文件里的中断向量名，这样就不需要在
 *      stm32f10x_it.c 里重复定义 SVC_Handler / PendSV_Handler / SysTick_Handler。
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#define configUSE_PREEMPTION                    1       /* 抢占式调度 */
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configCPU_CLOCK_HZ                      ((unsigned long)72000000)
#define configTICK_RATE_HZ                      ((TickType_t)1000)   /* 1 tick = 1ms */
#define configMAX_PRIORITIES                    (5)     /* 任务优先级 0~4 */
#define configMINIMAL_STACK_SIZE                ((unsigned short)128) /* 单位：字（4字节） */
#define configTOTAL_HEAP_SIZE                   ((size_t)(10 * 1024)) /* heap_4 堆 10KB */
#define configMAX_TASK_NAME_LEN                 (16)
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TRACE_FACILITY                0
#define configUSE_MUTEXES                       1       /* 串口打印互斥锁需要 */
#define configUSE_RECURSIVE_MUTEXES             0
#define configUSE_COUNTING_SEMAPHORES           0
#define configUSE_QUEUE_SETS                    0
#define configUSE_TASK_NOTIFICATIONS            1
#define configUSE_TIMERS                        0
#define configUSE_CO_ROUTINES                   0

/* 错误检测：任务栈溢出检查 + 堆分配失败钩子 + 内核断言（便于排查死机） */
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1
#define configASSERT( x ) \
    if( ( x ) == 0 ) { portDISABLE_INTERRUPTS(); for( ;; ) { } }

#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1

/* STM32F10x 用 4 位优先级（高 4 位有效）。数值越小优先级越高。 */
#define configKERNEL_INTERRUPT_PRIORITY         255
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    191     /* 0xBF：可调用中断安全 API 的最高优先级 */
#define configLIBRARY_KERNEL_INTERRUPT_PRIORITY 15

/* 内核异常入口映射到 startup_stm32f10x_hd.s 里的向量名 */
#define vPortSVCHandler                         SVC_Handler
#define xPortPendSVHandler                      PendSV_Handler
#define xPortSysTickHandler                     SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
