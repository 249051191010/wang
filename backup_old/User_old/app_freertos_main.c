/**
 * @file    app_freertos_main.c
 * @brief   野火指南者 STM32F103VET6 —— FreeRTOS V9.0.0 五任务综合程序
 *
 * 五个功能各交给一个独立任务，由 FreeRTOS 内核调度（抢占式，1ms 节拍）：
 *
 *   任务        优先级   职责
 *   ----------  ------   -------------------------------------------------
 *   Key_Task      3      K1/K2 外部中断标志消抖 -> 发消息给 LED / BEEP 任务
 *   Usart_Task    3      串口命令解析（0~4）-> 发消息给 LED / BEEP 任务
 *   Dht11_Task    2      每 2.5s 读 DHT11 温湿度并通过串口打印
 *   Led_Task      1      七色灯循环（收到翻转命令则在「七色循环/熄灭」间切换）
 *   Beep_Task     1      蜂鸣器 SOS 响应（收到翻转命令则在「循环鸣叫 SOS / 静音」间切换）
 *
 * 任务间通信：
 *   - Key/Usart 任务 -> Led 任务：队列 s_led_queue   （命令：TOGGLE/ON/OFF）
 *   - Key/Usart 任务 -> Beep 任务：队列 s_beep_queue （命令：TOGGLE/ON/OFF）
 *   - Dht11 任务 / 其他任务的串口输出：互斥信号量 s_usart_mutex，避免多任务
 *     同时调用 Usart_SendString() 导致字符交错。
 *
 * 和裸机版的关键区别：
 *   - 原来 while(1) 里轮询标志、软件延时；现在每个功能是独立任务，阻塞等待
 *     用 vTaskDelay()（让出 CPU），不再用 SysTick_Delay_ms()（会破坏系统节拍）；
 *   - 按键消抖在 Key 任务里用 vTaskDelay(20ms) 完成，EXTI 中断只置标志；
 *   - DHT11 起始低电平用 vTaskDelay(20ms) 保持，只有约 4ms 的位读取时序
 *     才短暂挂起调度器（中断不关，串口/按键中断照常接收）；
 *   - 串口接收走环形缓冲区，收齐一串后取最后一个非空白字符作为命令，
 *     自动忽略串口助手附加的 "\r\n"。
 */

#include "stm32f10x.h"
#include "misc.h"

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

#include "bsp_led.h"
#include "bsp_beep.h"
#include "bsp_usart.h"
#include "bsp_key_exti.h"
#include "bsp_dht11.h"

/* ---------------- 参数 ---------------- */
#define LED_CYCLE_MS        500U    /* 七色灯每种颜色停留时间 */
#define KEY_DEBOUNCE_MS     20U     /* 按键消抖时间 */
#define DHT11_BOOT_MS       2000U   /* 上电稳定等待 */
#define DHT11_START_LOW_MS  20U     /* DHT11 起始低电平时间(18~30ms) */
#define DHT11_PERIOD_MS     2500U   /* 温湿度采样周期 */

/* SOS 摩尔斯码时序（单位 150ms）：
 *   点(·)=1 单位，划(—)=3 单位；码内间隔 1 单位，字母间间隔 3 单位，
 *   一轮结束后的字间停顿 7 单位。
 *   S = · · ·   O = — — —   S = · · · */
#define SOS_UNIT_MS         150U
#define SOS_DOT_MS          (SOS_UNIT_MS * 1U)
#define SOS_DASH_MS         (SOS_UNIT_MS * 3U)
#define SOS_ELEM_GAP_MS     (SOS_UNIT_MS * 1U)
#define SOS_LETTER_GAP_MS   (SOS_UNIT_MS * 3U)
#define SOS_WORD_GAP_MS     (SOS_UNIT_MS * 7U)

/* ---------------- 队列命令定义 ---------------- */
typedef enum
{
    LED_CMD_TOGGLE = 0,     /* 翻转：七色循环 <-> 熄灭 */
    LED_CMD_ON,             /* 七色循环亮 */
    LED_CMD_OFF             /* 熄灭 */
} Led_Cmd_t;

typedef enum
{
    BEEP_CMD_TOGGLE = 0,    /* 翻转：响 <-> 停 */
    BEEP_CMD_ON,            /* 响 */
    BEEP_CMD_OFF            /* 停 */
} Beep_Cmd_t;

/* ---------------- 内核对象句柄 ---------------- */
static QueueHandle_t     s_led_queue   = NULL;   /* LED 任务命令队列 */
static QueueHandle_t     s_beep_queue  = NULL;   /* 蜂鸣器任务命令队列 */
static SemaphoreHandle_t s_usart_mutex = NULL;   /* 串口打印互斥锁 */

/* ====================================================================
 * 串口打印辅助函数
 * ==================================================================== */

/**
 * @brief  线程安全的字符串打印（获取/释放互斥锁）
 */
static void App_Print(const char *str)
{
    (void)xSemaphoreTake(s_usart_mutex, portMAX_DELAY);
    Usart_SendString(str);
    (void)xSemaphoreGive(s_usart_mutex);
}

/**
 * @brief  发送无符号整数（不带锁的原始函数，调用时需已持有串口互斥锁）
 * @note   避免引入 printf 浮点库；十进制逐位拆出再发送
 */
static void Usart_SendUintRaw(uint32_t value)
{
    char    buf[11];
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

/* ---------------- 发送命令到任务 ---------------- */
static void Led_SendCmd(uint8_t cmd)
{
    (void)xQueueSend(s_led_queue, &cmd, (TickType_t)0);
}

static void Beep_SendCmd(uint8_t cmd)
{
    (void)xQueueSend(s_beep_queue, &cmd, (TickType_t)0);
}

/* ====================================================================
 * 任务 1：按键控制任务（K1 翻转七色灯，K2 翻转蜂鸣器）
 * ==================================================================== */
static void Key_Task(void *pvParameters)
{
    uint8_t cmd;
    uint8_t pressed;

    (void)pvParameters;

    for (;;)
    {
        /* ---- K1：翻转七色灯 ---- */
        pressed = 0U;
        taskENTER_CRITICAL();
        if (g_key1_pressed != 0U)
        {
            pressed = 1U;
            g_key1_pressed = 0U;        /* 与中断置位互斥，避免丢事件 */
        }
        taskEXIT_CRITICAL();

        if (pressed != 0U)
        {
            vTaskDelay(pdMS_TO_TICKS(KEY_DEBOUNCE_MS));   /* 任务里消抖，让出 CPU */

            taskENTER_CRITICAL();
            g_key1_pressed = 0U;        /* 丢弃抖动期间重复置位的标志 */
            taskEXIT_CRITICAL();

            if (GPIO_ReadInputDataBit(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == Bit_SET)
            {
                cmd = (uint8_t)LED_CMD_TOGGLE;
                Led_SendCmd(cmd);
                App_Print("K1 pressed: toggle LED\r\n");
            }
        }

        /* ---- K2：翻转蜂鸣器 ---- */
        pressed = 0U;
        taskENTER_CRITICAL();
        if (g_key2_pressed != 0U)
        {
            pressed = 1U;
            g_key2_pressed = 0U;
        }
        taskEXIT_CRITICAL();

        if (pressed != 0U)
        {
            vTaskDelay(pdMS_TO_TICKS(KEY_DEBOUNCE_MS));
            taskENTER_CRITICAL();
            g_key2_pressed = 0U;
            taskEXIT_CRITICAL();

            if (GPIO_ReadInputDataBit(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == Bit_SET)
            {
                cmd = (uint8_t)BEEP_CMD_TOGGLE;
                Beep_SendCmd(cmd);
                App_Print("K2 pressed: toggle BEEP (SOS)\r\n");
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

/* ====================================================================
 * 任务 2：串口控制任务（解析 0~4 命令，发消息给 LED / BEEP 任务）
 * ==================================================================== */

/**
 * @brief  取走环形缓冲区里当前所有字符，返回最后一个非空白字符
 * @param  last_cmd 输出：最后一个非空白字符
 * @retval 1=取到了有效命令字符，0=全是空白/缓冲区为空
 */
static uint8_t Usart_DrainRx(char *last_cmd)
{
    uint8_t got = 0U;
    char    c;

    while (Usart_RxAvailable() != 0U)
    {
        c = Usart_RxGet();
        /* 忽略回车/换行/空格：串口助手发送 "1\r\n" 也能正确识别为命令 '1' */
        if ((c != '\r') && (c != '\n') && (c != ' ') && (c != '\t'))
        {
            *last_cmd = c;
            got = 1U;
        }
    }
    return got;
}

static void Usart_Task(void *pvParameters)
{
    char       cmd      = 0;
    uint8_t    has_cmd  = 0U;
    TickType_t last_rx;

    (void)pvParameters;

    for (;;)
    {
        if (Usart_RxAvailable() == 0U)
        {
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        /* 收齐一串：持续取走新字符，直到连续 20ms 无新字符才认为本串结束。
         * 用 1 tick(1ms) 的 vTaskDelay 让出 CPU，其他任务照常运行。 */
        has_cmd = Usart_DrainRx(&cmd);
        last_rx = xTaskGetTickCount();

        while ((TickType_t)(xTaskGetTickCount() - last_rx) < pdMS_TO_TICKS(RX_IDLE_TIMEOUT_MS))
        {
            vTaskDelay(pdMS_TO_TICKS(1));
            if (Usart_RxAvailable() != 0U)
            {
                if (Usart_DrainRx(&cmd) != 0U)
                {
                    has_cmd = 1U;
                }
                last_rx = xTaskGetTickCount();      /* 收到新字符，重新计时 */
            }
        }

        if (has_cmd == 0U)
        {
            continue;               /* 只收到空白字符，不当作命令 */
        }

        {
            uint8_t qcmd;

            switch (cmd)
            {
                case '0':           /* 灯和蜂鸣器全灭 */
                    qcmd = (uint8_t)LED_CMD_OFF;
                    Led_SendCmd(qcmd);
                    qcmd = (uint8_t)BEEP_CMD_OFF;
                    Beep_SendCmd(qcmd);
                    App_Print("CMD 0: ALL OFF\r\n");
                    break;

                case '1':           /* 七色灯循环亮 */
                    qcmd = (uint8_t)LED_CMD_ON;
                    Led_SendCmd(qcmd);
                    App_Print("CMD 1: LED ON (7-color cycle)\r\n");
                    break;

                case '2':           /* 灯灭 */
                    qcmd = (uint8_t)LED_CMD_OFF;
                    Led_SendCmd(qcmd);
                    App_Print("CMD 2: LED OFF\r\n");
                    break;

                case '3':           /* 蜂鸣器响 */
                    qcmd = (uint8_t)BEEP_CMD_ON;
                    Beep_SendCmd(qcmd);
                    App_Print("CMD 3: BEEP SOS ON\r\n");
                    break;

                case '4':           /* 蜂鸣器停 */
                    qcmd = (uint8_t)BEEP_CMD_OFF;
                    Beep_SendCmd(qcmd);
                    App_Print("CMD 4: BEEP OFF\r\n");
                    break;

                default:
                    App_Print("Invalid CMD\r\n");
                    break;
            }
        }
    }
}

/* ====================================================================
 * 任务 3：LED 七色灯循环任务
 *   - 七色循环模式：每 500ms 换一种颜色（红/绿/蓝/黄/青/品红/白）
 *   - 熄灭模式：等待命令
 *   - 用 xQueueReceive 带超时等待：超时=换色，收到命令=处理命令
 * ==================================================================== */
static void Led_Task(void *pvParameters)
{
    uint8_t led_on = 1U;    /* 上电默认运行七色循环（灭/亮由 K1 或串口命令切换） */
    uint8_t color  = 0U;
    uint8_t cmd;
    TickType_t wait;

    (void)pvParameters;

    LED_SetColor((LED_ColorTypeDef)color);   /* 先点亮第一种颜色 */

    for (;;)
    {
        wait = (led_on != 0U) ? pdMS_TO_TICKS(LED_CYCLE_MS) : portMAX_DELAY;

        if (xQueueReceive(s_led_queue, &cmd, wait) == pdTRUE)
        {
            switch (cmd)
            {
                case LED_CMD_TOGGLE: led_on ^= 1U; break;
                case LED_CMD_ON:     led_on  = 1U; break;
                case LED_CMD_OFF:    led_on  = 0U; break;
                default: break;
            }

            if (led_on != 0U)
            {
                color = 0U;
                LED_SetColor((LED_ColorTypeDef)color);
                App_Print("LED: ON (7-color cycle)\r\n");
            }
            else
            {
                LED_AllOff();
                App_Print("LED: OFF\r\n");
            }
        }
        else
        {
            /* 500ms 超时：切到下一种颜色 */
            color = (uint8_t)((color + 1U) % (uint8_t)LED_COLOR_NUM);
            LED_SetColor((LED_ColorTypeDef)color);
        }
    }
}

/* ====================================================================
 * 任务 4：蜂鸣器 SOS 响应任务
 *   收到 ON/TOGGLE 后循环播放 SOS（··· ——— ···），收到 OFF 立即静音。
 *   每一段「响/停」时长由队列接收超时实现，等待命令的同时推进节奏，
 *   期间可随时被新命令打断，不阻塞其他任务。
 * ==================================================================== */
typedef struct
{
    uint8_t  on;    /* 1=响，0=停 */
    uint16_t ms;    /* 本段持续时间 */
} Beep_Seg_t;

/* 完整一轮 SOS 的 响/停 片段表 */
static const Beep_Seg_t s_sos_pattern[] =
{
    /* S: · · · */
    { 1U, SOS_DOT_MS },        { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },        { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },        { 0U, SOS_LETTER_GAP_MS },
    /* O: — — — */
    { 1U, SOS_DASH_MS },       { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DASH_MS },       { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DASH_MS },       { 0U, SOS_LETTER_GAP_MS },
    /* S: · · · */
    { 1U, SOS_DOT_MS },        { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },        { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },        { 0U, SOS_WORD_GAP_MS }
};

#define SOS_SEG_NUM     (sizeof(s_sos_pattern) / sizeof(s_sos_pattern[0]))

static void Beep_Task(void *pvParameters)
{
    uint8_t    beep_on = 0U;   /* 上电默认静音 */
    uint8_t    cmd;
    uint16_t   seg = 0U;
    TickType_t wait;

    (void)pvParameters;

    BEEP_OFF();

    for (;;)
    {
        /* 循环中：本次等待时长=当前片段剩余时长；静音时无限等待命令 */
        wait = (beep_on != 0U) ? pdMS_TO_TICKS(s_sos_pattern[seg].ms) : portMAX_DELAY;

        if (xQueueReceive(s_beep_queue, &cmd, wait) == pdTRUE)
        {
            switch (cmd)
            {
                case BEEP_CMD_TOGGLE: beep_on ^= 1U; break;
                case BEEP_CMD_ON:     beep_on  = 1U; break;
                case BEEP_CMD_OFF:    beep_on  = 0U; break;
                default: break;
            }

            if (beep_on != 0U)
            {
                seg = 0U;               /* 从头开始播放 SOS */
                BEEP_ON();
                App_Print("BEEP: SOS (··· --- ···)\r\n");
            }
            else
            {
                BEEP_OFF();
                seg = 0U;
                App_Print("BEEP: OFF\r\n");
            }
        }
        else
        {
            /* 当前片段结束，切到下一段；一轮播完从头循环 */
            seg++;
            if (seg >= SOS_SEG_NUM)
            {
                seg = 0U;
            }

            if (s_sos_pattern[seg].on != 0U)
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

/* ====================================================================
 * 任务 5：DHT11 温湿度采集任务
 *   上电等待 2s 稳定 -> 先空读一次 -> 之后每 2.5s 读一次并串口输出
 *   起始低电平 20ms 用 vTaskDelay 保持（不占 CPU、不阻塞其他任务），
 *   仅释放总线后的约 4ms 位读取期间挂起调度器保护时序。
 * ==================================================================== */
static void Dht11_Task(void *pvParameters)
{
    uint8_t data[5];
    int     ret;

    (void)pvParameters;

    vTaskDelay(pdMS_TO_TICKS(DHT11_BOOT_MS));    /* 上电后 DHT11 需要约 2s 稳定 */

    /* 空读一次，触发首次采样（起始低电平由任务延时保持） */
    DHT11_StartSignal();
    vTaskDelay(pdMS_TO_TICKS(DHT11_START_LOW_MS));
    vTaskSuspendAll();
    (void)DHT11_ReadAfterStart(data);
    (void)xTaskResumeAll();
    vTaskDelay(pdMS_TO_TICKS(2000));

    for (;;)
    {
        DHT11_StartSignal();
        vTaskDelay(pdMS_TO_TICKS(DHT11_START_LOW_MS));

        /* 只有这一段 us 级位时序不能被任务抢占（正常约 4ms，中断保持开启） */
        vTaskSuspendAll();
        ret = DHT11_ReadAfterStart(data);
        (void)xTaskResumeAll();

        /* 打印整段输出期间持有串口互斥锁，避免与 Usart_Task 的字符交错 */
        (void)xSemaphoreTake(s_usart_mutex, portMAX_DELAY);

        if (ret == 0)
        {
            Usart_SendString("Humidity    : ");
            Usart_SendUintRaw(data[0]);             /* 湿度整数 */
            Usart_SendByte('.');
            Usart_SendUintRaw(data[1]);             /* 湿度小数(十分位) */
            Usart_SendString(" %RH\r\n");

            Usart_SendString("Temperature : ");
            Usart_SendUintRaw(data[2]);             /* 温度整数 */
            Usart_SendByte('.');
            Usart_SendUintRaw(data[3]);             /* 温度小数(十分位) */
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

        (void)xSemaphoreGive(s_usart_mutex);

        vTaskDelay(pdMS_TO_TICKS(DHT11_PERIOD_MS));
    }
}

/* ====================================================================
 * FreeRTOS 错误钩子（configCHECK_FOR_STACK_OVERFLOW=2、
 * configUSE_MALLOC_FAILED_HOOK=1）：串口报告后停机，便于定位问题
 * ==================================================================== */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;

    Usart_SendString("\r\n[FATAL] Stack overflow in task: ");
    Usart_SendString((pcTaskName != NULL) ? pcTaskName : "unknown");
    Usart_SendString("\r\n");

    __disable_irq();
    for (;;) { }
}

void vApplicationMallocFailedHook(void)
{
    Usart_SendString("\r\n[FATAL] Heap allocation failed (configTOTAL_HEAP_SIZE)\r\n");

    __disable_irq();
    for (;;) { }
}

/* ====================================================================
 * main：初始化外设 -> 创建内核对象和任务 -> 启动调度器
 * ==================================================================== */
int main(void)
{
    /* 中断优先级分组：4 位全部用于抢占优先级（FreeRTOS 在 Cortex-M3 上的要求） */
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

    /* ---------- 外设初始化（调度器启动前按顺序完成，避免时钟使能竞争） ---------- */
    LED_GPIO_Config();      /* 七色灯 PB5/PB0/PB1 */
    LED_AllOff();
    BEEP_Init();            /* 蜂鸣器 PA8 */
    BEEP_OFF();
    KEY_EXTI_Init();        /* K1=PA0/EXTI0，K2=PC13/EXTI13（RTOS 版，只置标志） */
    DHT11_Init();           /* TIM2 + PE6 */
    USART1_Init();          /* USART1 115200-8N-1，PA9/PA10 */

    /* ---------- 创建队列与互斥锁 ---------- */
    s_led_queue   = xQueueCreate(5, sizeof(uint8_t));
    s_beep_queue  = xQueueCreate(5, sizeof(uint8_t));
    s_usart_mutex = xSemaphoreCreateMutex();

    if ((s_led_queue == NULL) || (s_beep_queue == NULL) || (s_usart_mutex == NULL))
    {
        Usart_SendString("[FATAL] Create queue/mutex failed\r\n");
        for (;;) { }        /* 堆空间不足，停在这里便于排查 */
    }

    /* ---------- 上电提示 ---------- */
    Usart_SendString("\r\n=== FreeRTOS 5-Task Demo (STM32F103VET6) ===\r\n");
    Usart_SendString("Tasks: KEY / USART / LED(7-color cycle) / BEEP / DHT11\r\n");
    Usart_SendString("CMD: 0=ALL OFF  1=LED ON  2=LED OFF  3=BEEP SOS ON  4=BEEP OFF\r\n");
    Usart_SendString("K1: toggle LED   K2: toggle BEEP (SOS loop)\r\n\r\n");

    /* ---------- 创建五个任务 ----------
     * xTaskCreate(入口函数, 任务名, 栈深度(字), 参数, 优先级, 句柄) */
    if (xTaskCreate(Key_Task,   "KEY",   192, NULL, 3, NULL) != pdPASS)
    {
        Usart_SendString("[FATAL] Create KEY task failed\r\n");
        for (;;) { }
    }
    if (xTaskCreate(Usart_Task, "USART", 256, NULL, 3, NULL) != pdPASS)
    {
        Usart_SendString("[FATAL] Create USART task failed\r\n");
        for (;;) { }
    }
    if (xTaskCreate(Dht11_Task, "DHT11", 256, NULL, 2, NULL) != pdPASS)
    {
        Usart_SendString("[FATAL] Create DHT11 task failed\r\n");
        for (;;) { }
    }
    if (xTaskCreate(Led_Task,   "LED",   128, NULL, 1, NULL) != pdPASS)
    {
        Usart_SendString("[FATAL] Create LED task failed\r\n");
        for (;;) { }
    }
    if (xTaskCreate(Beep_Task,  "BEEP",  128, NULL, 1, NULL) != pdPASS)
    {
        Usart_SendString("[FATAL] Create BEEP task failed\r\n");
        for (;;) { }
    }

    /* 启动调度器：正常情况下不会返回 */
    vTaskStartScheduler();

    for (;;) { }    /* 堆空间不足导致调度器启动失败时会执行到这里 */
}
