/**
 * @file    main.c
 * @brief   野火指南者 STM32F103ZET6 —— FreeRTOS V9.0.0 五任务综合程序
 *
 * 五个功能各由一个独立任务完成，由 FreeRTOS 抢占式内核调度（1ms 节拍）：
 *
 *   任务          优先级   栈(字)   职责
 *   -----------   ------   ------   ---------------------------------------------
 *   Led_Task        2       128     七色灯循环（500ms 换一种颜色），可被命令开关
 *   Beep_Task       3       128     蜂鸣器 SOS（··· --- ···）循环，可被命令开关
 *   Key_Task        4       128     K1(PA0)/K2(PC13) 按键消抖与分发
 *   Uart_Task       4       256     USART1 命令解析：0/1/2/3/4
 *   Dht11_Task      1       192     每 2.5s 读取 DHT11 温湿度并通过串口打印
 *
 * 任务间通信（全部使用 FreeRTOS 原生对象）：
 *   xLedQueue     : Key/Uart 任务 -> Led_Task  发送 LED 控制命令
 *   xBeepQueue    : Key/Uart 任务 -> Beep_Task 发送蜂鸣器控制命令
 *   xKeyQueue     : EXTI 中断     -> Key_Task  按键边沿事件（1=K1，2=K2）
 *   xUartRxQueue  : USART1 中断   -> Uart_Task 收到的字节
 *   xUartMutex    : 多任务串口打印互斥量，防止输出字符交错
 *
 * 串口命令（USART1，115200-8-N-1）：
 *   '0' = 全部关闭（灯灭 + 蜂鸣器停）
 *   '1' = 灯亮（七色循环）      '2' = 灯灭
 *   '3' = 蜂鸣器播放 SOS        '4' = 蜂鸣器关闭
 *
 * 硬件引脚：
 *   RGB 七色灯（共阳，低电平亮）：R=PB5，G=PB0，B=PB1
 *   蜂鸣器（高电平响，经三极管驱动）：PA8
 *   USART1：TX=PA9，RX=PA10
 *   按键：K1=PA0（EXTI0），K2=PC13（EXTI13），按下为高电平
 *   DHT11：DATA=PE6（驱动见 bsp_dht11.c，TIM4 作为 1us 时基）
 */

#include "stm32f10x.h"
#include "misc.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "bsp_dht11.h"

/* ====================================================================
 * 一、参数配置
 * ==================================================================== */
#define LED_CYCLE_MS        500U    /* 七色灯每种颜色保持时间(ms) */
#define KEY_DEBOUNCE_MS     20U     /* 按键消抖时间(ms) */
#define DHT11_BOOT_MS       2000U   /* 上电后等待 DHT11 稳定时间(ms) */
#define DHT11_START_LOW_MS  20U     /* 起始信号低电平时间(ms)，规格 18~30ms */
#define DHT11_PERIOD_MS     2500U   /* 温湿度采样周期(ms) */

/* SOS 摩尔斯码时序（单位 150ms）：
 *   点(·)=1 单位，划(—)=3 单位；码内间隔 1 单位，字母间间隔 3 单位，
 *   一轮结束后的字间停顿 7 单位。S = · · ·   O = — — —   S = · · · */
#define SOS_UNIT_MS         150U
#define SOS_DOT_MS          (SOS_UNIT_MS * 1U)
#define SOS_DASH_MS         (SOS_UNIT_MS * 3U)
#define SOS_ELEM_GAP_MS     (SOS_UNIT_MS * 1U)
#define SOS_LETTER_GAP_MS   (SOS_UNIT_MS * 3U)
#define SOS_WORD_GAP_MS     (SOS_UNIT_MS * 7U)

/* 队列命令编码 */
#define LED_CMD_ON          1U      /* 开启七色循环 */
#define LED_CMD_OFF         2U      /* 熄灭 */
#define LED_CMD_TOGGLE      3U      /* 翻转（亮 <-> 灭） */

#define BEEP_CMD_ON         1U      /* 开始 SOS 循环 */
#define BEEP_CMD_OFF        2U      /* 停止静音 */
#define BEEP_CMD_TOGGLE     3U      /* 翻转（响 <-> 停） */

/* 按键事件编码（与 stm32f10x_it.c 中保持一致） */
#define KEY_EVENT_K1        1U
#define KEY_EVENT_K2        2U

/* ====================================================================
 * 二、内核对象句柄（非 static：stm32f10x_it.c 的中断服务程序要用）
 * ==================================================================== */
QueueHandle_t     xLedQueue    = NULL;   /* LED 控制命令队列 */
QueueHandle_t     xBeepQueue   = NULL;   /* 蜂鸣器控制命令队列 */
QueueHandle_t     xKeyQueue    = NULL;   /* 按键事件队列（中断 -> Key_Task） */
QueueHandle_t     xUartRxQueue = NULL;   /* 串口接收字节队列（中断 -> Uart_Task） */
SemaphoreHandle_t xUartMutex   = NULL;   /* 串口打印互斥量 */

/* ====================================================================
 * 三、RGB 七色灯驱动（PB5=红，PB0=绿，PB1=蓝，共阳接法：低电平点亮）
 * ==================================================================== */
#define RGB_GPIO_PORT       GPIOB
#define RGB_GPIO_CLK        RCC_APB2Periph_GPIOB
#define RGB_PIN_R           GPIO_Pin_5
#define RGB_PIN_G           GPIO_Pin_0
#define RGB_PIN_B           GPIO_Pin_1
#define RGB_ALL_PINS        (RGB_PIN_R | RGB_PIN_G | RGB_PIN_B)

/* 共阳：输出低电平点亮，输出高电平熄灭 */
#define RGB_LED_DRIVE_ON(pins)      GPIO_ResetBits(RGB_GPIO_PORT, (pins))
#define RGB_LED_DRIVE_OFF(pins)     GPIO_SetBits(RGB_GPIO_PORT, (pins))

/* 七种颜色枚举 */
typedef enum
{
    RGB_COLOR_RED = 0,      /* 红   R     */
    RGB_COLOR_GREEN,        /* 绿     G   */
    RGB_COLOR_BLUE,         /* 蓝       B */
    RGB_COLOR_YELLOW,       /* 黄   R+G   */
    RGB_COLOR_CYAN,         /* 青     G+B */
    RGB_COLOR_MAGENTA,      /* 品红 R+B   */
    RGB_COLOR_WHITE,        /* 白   R+G+B */
    RGB_COLOR_NUM
} RGB_ColorTypeDef;

/* 七色点亮掩码表：每项表示需要拉低的引脚组合 */
static const uint16_t s_rgb_color_mask[RGB_COLOR_NUM] =
{
    RGB_PIN_R,
    RGB_PIN_G,
    RGB_PIN_B,
    (uint16_t)(RGB_PIN_R | RGB_PIN_G),
    (uint16_t)(RGB_PIN_G | RGB_PIN_B),
    (uint16_t)(RGB_PIN_R | RGB_PIN_B),
    (uint16_t)(RGB_PIN_R | RGB_PIN_G | RGB_PIN_B)
};

/**
 * @brief  初始化 RGB 七色灯：PB5/PB0/PB1 推挽输出，初始全灭
 */
void RGB_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(RGB_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = RGB_ALL_PINS;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(RGB_GPIO_PORT, &GPIO_InitStructure);

    RGB_LED_DRIVE_OFF(RGB_ALL_PINS);        /* 上电全灭 */
}

/**
 * @brief  点亮指定颜色（先全灭再点亮对应引脚，避免混色拖影）
 */
static void RGB_SetColor(RGB_ColorTypeDef color)
{
    if ((uint32_t)color >= (uint32_t)RGB_COLOR_NUM)
    {
        return;
    }

    RGB_LED_DRIVE_OFF(RGB_ALL_PINS);
    RGB_LED_DRIVE_ON(s_rgb_color_mask[color]);
}

/**
 * @brief  熄灭全部 RGB 灯
 */
static void RGB_AllOff(void)
{
    RGB_LED_DRIVE_OFF(RGB_ALL_PINS);
}

/* ====================================================================
 * 四、蜂鸣器驱动（PA8，高电平经 NPN 三极管导通鸣叫，低电平静音）
 * ==================================================================== */
#define BEEP_GPIO_PORT      GPIOA
#define BEEP_GPIO_CLK       RCC_APB2Periph_GPIOA
#define BEEP_GPIO_PIN       GPIO_Pin_8

#define BEEP_ON()           GPIO_SetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)
#define BEEP_OFF()          GPIO_ResetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)

/**
 * @brief  初始化蜂鸣器：PA8 推挽输出，初始静音
 */
void Beep_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_GPIO_PORT, &GPIO_InitStructure);

    BEEP_OFF();
}

/* ====================================================================
 * 五、USART1 驱动（PA9=TX，PA10=RX，115200-8-N-1）
 * ==================================================================== */
#define USART1_TX_PIN       GPIO_Pin_9
#define USART1_RX_PIN       GPIO_Pin_10

/**
 * @brief  初始化 USART1 硬件（只初始化外设，接收中断留给 Uart_Task 打开）
 */
void USART1_Init(void)
{
    GPIO_InitTypeDef  GPIO_InitStructure;
    USART_InitTypeDef USART_InitStructure;

    /* 打开 GPIOA 与 USART1 时钟 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);

    /* PA9：复用推挽输出（TX） */
    GPIO_InitStructure.GPIO_Pin   = USART1_TX_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    /* PA10：浮空输入（RX） */
    GPIO_InitStructure.GPIO_Pin   = USART1_RX_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    /* 115200 波特率，8 位数据，1 位停止位，无校验，无硬件流控，收发全开 */
    USART_InitStructure.USART_BaudRate            = 115200U;
    USART_InitStructure.USART_WordLength          = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits            = USART_StopBits_1;
    USART_InitStructure.USART_Parity              = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode                = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART1, &USART_InitStructure);

    USART_Cmd(USART1, ENABLE);
}

/**
 * @brief  发送单个字符（等待 TXE 置位后写数据寄存器）
 */
static void USART1_SendByte(char ch)
{
    while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET)
    {
    }
    USART_SendData(USART1, (uint16_t)(uint8_t)ch);
}

/**
 * @brief  发送以 '\0' 结尾的字符串
 */
static void USART1_SendString(const char *str)
{
    while (*str != '\0')
    {
        USART1_SendByte(*str);
        str++;
    }
}

/**
 * @brief  打开 USART1 接收中断与 NVIC 通道（在 Uart_Task 启动后调用）
 * @note   抢占优先级 11：位于 FreeRTOS 可调用 FromISR API 的范围内
 *         （configMAX_SYSCALL_INTERRUPT_PRIORITY = 191 对应优先级数值 >= 11）
 */
static void USART1_RxIRQEnable(void)
{
    NVIC_InitTypeDef NVIC_InitStructure;

    USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

    NVIC_InitStructure.NVIC_IRQChannel                   = USART1_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 11;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&NVIC_InitStructure);
}

/**
 * @brief  发送无符号十进制整数（不带锁的原始函数）
 */
static void Uart_SendUintRaw(uint32_t value)
{
    char    buf[11];
    uint8_t len = 0U;

    if (value == 0U)
    {
        USART1_SendByte('0');
        return;
    }

    while ((value > 0U) && (len < 10U))
    {
        buf[len++] = (char)('0' + (value % 10U));
        value /= 10U;
    }

    while (len > 0U)
    {
        USART1_SendByte(buf[--len]);
    }
}

/**
 * @brief  线程安全的串口打印（自动获取/释放 xUartMutex）
 */
static void Uart_Print(const char *str)
{
    if (xUartMutex != NULL)
    {
        (void)xSemaphoreTake(xUartMutex, portMAX_DELAY);
    }

    USART1_SendString(str);

    if (xUartMutex != NULL)
    {
        (void)xSemaphoreGive(xUartMutex);
    }
}

/* ====================================================================
 * 六、按键驱动（K1=PA0/EXTI0，K2=PC13/EXTI13；下拉输入，按下为高电平）
 * ==================================================================== */
#define KEY1_GPIO_PORT      GPIOA
#define KEY1_GPIO_PIN       GPIO_Pin_0
#define KEY2_GPIO_PORT      GPIOC
#define KEY2_GPIO_PIN       GPIO_Pin_13

/**
 * @brief  初始化按键 GPIO 与 EXTI（双边沿触发），NVIC 留给 Key_Task 打开
 */
void Key_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    EXTI_InitTypeDef EXTI_InitStructure;

    /* 打开 GPIOA、GPIOC 与 AFIO（外部中断需要 AFIO 复用）时钟 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO | RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOC, ENABLE);

    /* 按键引脚：下拉输入（未按为低电平，按下被拉到高电平） */
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IPD;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

    GPIO_InitStructure.GPIO_Pin = KEY1_GPIO_PIN;
    GPIO_Init(KEY1_GPIO_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = KEY2_GPIO_PIN;
    GPIO_Init(KEY2_GPIO_PORT, &GPIO_InitStructure);

    /* K1：PA0 -> EXTI0，双边沿触发 */
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOA, GPIO_PinSource0);
    EXTI_InitStructure.EXTI_Line    = EXTI_Line0;
    EXTI_InitStructure.EXTI_Mode    = EXTI_Mode_Interrupt;
    EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Rising_Falling;
    EXTI_InitStructure.EXTI_LineCmd = ENABLE;
    EXTI_Init(&EXTI_InitStructure);

    /* K2：PC13 -> EXTI13，双边沿触发 */
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource13);
    EXTI_InitStructure.EXTI_Line    = EXTI_Line13;
    EXTI_Init(&EXTI_InitStructure);

    EXTI_ClearITPendingBit(EXTI_Line0 | EXTI_Line13);
}

/**
 * @brief  打开 K1/K2 的 NVIC 通道（在 Key_Task 启动后调用）
 * @note   抢占优先级 11（处于 FreeRTOS 可管理范围，详见 USART1_RxIRQEnable）
 */
static void Key_IRQEnable(void)
{
    NVIC_InitTypeDef NVIC_InitStructure;

    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 11;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0;
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;

    NVIC_InitStructure.NVIC_IRQChannel = EXTI0_IRQn;
    NVIC_Init(&NVIC_InitStructure);

    NVIC_InitStructure.NVIC_IRQChannel = EXTI15_10_IRQn;
    NVIC_Init(&NVIC_InitStructure);
}

/* ====================================================================
 * 七、任务：LED 七色灯循环（优先级 2，栈 128 字）
 *   - 亮：每 500ms 超时切换到下一种颜色（红->绿->蓝->黄->青->品红->白）
 *   - 灭：无限等待命令，不占 CPU
 *   - 命令：ON / OFF / TOGGLE
 * ==================================================================== */
static void Led_Task(void *pvParameters)
{
    uint8_t    led_on = 1U;     /* 上电默认七色循环 */
    uint8_t    color  = 0U;
    uint8_t    cmd;
    TickType_t wait;

    (void)pvParameters;

    RGB_SetColor(RGB_COLOR_RED);

    for (;;)
    {
        /* 亮：等 500ms 超时换色；灭：一直等命令 */
        wait = (led_on != 0U) ? pdMS_TO_TICKS(LED_CYCLE_MS) : portMAX_DELAY;

        if (xQueueReceive(xLedQueue, &cmd, wait) == pdTRUE)
        {
            switch (cmd)
            {
                case LED_CMD_ON:
                    led_on = 1U;
                    break;
                case LED_CMD_OFF:
                    led_on = 0U;
                    break;
                case LED_CMD_TOGGLE:
                    led_on ^= 1U;
                    break;
                default:
                    break;
            }

            if (led_on != 0U)
            {
                color = 0U;
                RGB_SetColor((RGB_ColorTypeDef)color);
                Uart_Print("LED: ON (7-color cycle)\r\n");
            }
            else
            {
                RGB_AllOff();
                Uart_Print("LED: OFF\r\n");
            }
        }
        else
        {
            /* 500ms 超时：切换到下一种颜色 */
            color = (uint8_t)((color + 1U) % (uint8_t)RGB_COLOR_NUM);
            RGB_SetColor((RGB_ColorTypeDef)color);
        }
    }
}

/* ====================================================================
 * 八、任务：蜂鸣器 SOS（优先级 3，栈 128 字）
 *   把一轮 SOS 拆成「响/停」片段表，用 xQueueReceive 的超时时长逐段推进，
 *   这样播放期间也能立即响应 OFF 命令。
 * ==================================================================== */
typedef struct
{
    uint8_t  on;        /* 1=响，0=停 */
    uint16_t ms;        /* 本段持续时间(ms) */
} Beep_Segment_t;

/* 完整一轮 SOS 的 响/停 片段表：S(···) O(---) S(···) */
static const Beep_Segment_t s_sos_pattern[] =
{
    { 1U, SOS_DOT_MS },         { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },         { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },         { 0U, SOS_LETTER_GAP_MS },
    { 1U, SOS_DASH_MS },        { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DASH_MS },        { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DASH_MS },        { 0U, SOS_LETTER_GAP_MS },
    { 1U, SOS_DOT_MS },         { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },         { 0U, SOS_ELEM_GAP_MS },
    { 1U, SOS_DOT_MS },         { 0U, SOS_WORD_GAP_MS }
};

#define SOS_SEG_NUM     ((uint16_t)(sizeof(s_sos_pattern) / sizeof(s_sos_pattern[0])))

static void Beep_Task(void *pvParameters)
{
    uint8_t    beep_on = 0U;    /* 上电默认静音 */
    uint8_t    cmd;
    uint16_t   seg = 0U;
    TickType_t wait;

    (void)pvParameters;

    BEEP_OFF();

    for (;;)
    {
        wait = (beep_on != 0U) ? pdMS_TO_TICKS(s_sos_pattern[seg].ms) : portMAX_DELAY;

        if (xQueueReceive(xBeepQueue, &cmd, wait) == pdTRUE)
        {
            switch (cmd)
            {
                case BEEP_CMD_ON:
                    beep_on = 1U;
                    break;
                case BEEP_CMD_OFF:
                    beep_on = 0U;
                    break;
                case BEEP_CMD_TOGGLE:
                    beep_on ^= 1U;
                    break;
                default:
                    break;
            }

            if (beep_on != 0U)
            {
                seg = 0U;               /* 从头开始播放 SOS */
                BEEP_ON();
                Uart_Print("BEEP: SOS (... --- ...)\r\n");
            }
            else
            {
                BEEP_OFF();
                seg = 0U;
                Uart_Print("BEEP: OFF\r\n");
            }
        }
        else
        {
            /* 当前片段结束：切到下一段，输出对应电平；一轮结束从头循环 */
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
 * 九、任务：按键扫描（优先级 4，栈 128 字）
 *   收到 EXTI 中断投递的事件后延时 20ms 消抖，再读取引脚真实电平：
 *   仍为高电平说明是有效按下，才产生动作；松开边沿及抖动一律忽略。
 * ==================================================================== */
static void Key_Task(void *pvParameters)
{
    uint8_t event;
    uint8_t discard;
    uint8_t cmd;

    (void)pvParameters;

    Key_IRQEnable();    /* 进入任务后再开中断，此时队列已创建、调度器已启动 */

    for (;;)
    {
        if (xQueueReceive(xKeyQueue, &event, portMAX_DELAY) == pdTRUE)
        {
            vTaskDelay(pdMS_TO_TICKS(KEY_DEBOUNCE_MS));

            /* 丢弃消抖期间重复进入队列的边沿事件 */
            while (xQueueReceive(xKeyQueue, &discard, (TickType_t)0) == pdTRUE)
            {
            }

            /* K1(PA0) 仍为高电平：有效按下 -> 翻转七色灯 */
            if (GPIO_ReadInputDataBit(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == Bit_SET)
            {
                cmd = LED_CMD_TOGGLE;
                (void)xQueueSend(xLedQueue, &cmd, (TickType_t)0);
                Uart_Print("K1 pressed: toggle LED\r\n");
            }

            /* K2(PC13) 仍为高电平：有效按下 -> 翻转蜂鸣器 SOS */
            if (GPIO_ReadInputDataBit(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == Bit_SET)
            {
                cmd = BEEP_CMD_TOGGLE;
                (void)xQueueSend(xBeepQueue, &cmd, (TickType_t)0);
                Uart_Print("K2 pressed: toggle BEEP (SOS)\r\n");
            }

            (void)event;
        }
    }
}

/* ====================================================================
 * 十、任务：串口命令解析（优先级 4，栈 256 字）
 *   逐个取出 xUartRxQueue 里的字符并解析命令，忽略 \r \n 空格 制表符：
 *     '0' 全部关闭   '1' 灯亮（七色循环）  '2' 灯灭
 *     '3' 蜂鸣器 SOS '4' 蜂鸣器关
 * ==================================================================== */
static void Uart_Task(void *pvParameters)
{
    uint8_t ch;
    uint8_t cmd;

    (void)pvParameters;

    USART1_RxIRQEnable();   /* 进入任务后再开串口接收中断 */

    for (;;)
    {
        if (xQueueReceive(xUartRxQueue, &ch, portMAX_DELAY) != pdTRUE)
        {
            continue;
        }

        /* 忽略回车、换行、空格，兼容串口助手自动附加 "\r\n" */
        if ((ch == '\r') || (ch == '\n') || (ch == ' ') || (ch == '\t'))
        {
            continue;
        }

        switch (ch)
        {
            case '0':   /* 全部关闭 */
                cmd = LED_CMD_OFF;
                (void)xQueueSend(xLedQueue, &cmd, (TickType_t)0);
                cmd = BEEP_CMD_OFF;
                (void)xQueueSend(xBeepQueue, &cmd, (TickType_t)0);
                Uart_Print("CMD 0: ALL OFF\r\n");
                break;

            case '1':   /* 灯亮：七色循环 */
                cmd = LED_CMD_ON;
                (void)xQueueSend(xLedQueue, &cmd, (TickType_t)0);
                Uart_Print("CMD 1: LED ON\r\n");
                break;

            case '2':   /* 灯灭 */
                cmd = LED_CMD_OFF;
                (void)xQueueSend(xLedQueue, &cmd, (TickType_t)0);
                Uart_Print("CMD 2: LED OFF\r\n");
                break;

            case '3':   /* 蜂鸣器播放 SOS */
                cmd = BEEP_CMD_ON;
                (void)xQueueSend(xBeepQueue, &cmd, (TickType_t)0);
                Uart_Print("CMD 3: BEEP SOS ON\r\n");
                break;

            case '4':   /* 蜂鸣器关闭 */
                cmd = BEEP_CMD_OFF;
                (void)xQueueSend(xBeepQueue, &cmd, (TickType_t)0);
                Uart_Print("CMD 4: BEEP OFF\r\n");
                break;

            default:
                Uart_Print("Invalid CMD (0~4)\r\n");
                break;
        }
    }
}

/* ====================================================================
 * 十一、任务：DHT11 温湿度采集（优先级 1，栈 192 字）
 *   上电等 2s -> 每 2.5s 读一次并通过串口打印。
 *   起始低电平 20ms 用 vTaskDelay 保持（让出 CPU），
 *   仅约 4ms 的位读取期间用 vTaskSuspendAll() 保护时序。
 * ==================================================================== */
static void Dht11_PrintResult(int ret, const uint8_t *data)
{
    if (xUartMutex != NULL)
    {
        (void)xSemaphoreTake(xUartMutex, portMAX_DELAY);
    }

    if (ret == 0)
    {
        USART1_SendString("Humidity    : ");
        Uart_SendUintRaw(data[0]);
        USART1_SendByte('.');
        Uart_SendUintRaw(data[1]);
        USART1_SendString(" %RH\r\n");

        USART1_SendString("Temperature : ");
        Uart_SendUintRaw(data[2]);
        USART1_SendByte('.');
        Uart_SendUintRaw(data[3]);
        USART1_SendString(" C\r\n\r\n");
    }
    else if (ret == -2)
    {
        USART1_SendString("DHT11 checksum error, retrying...\r\n\r\n");
    }
    else
    {
        USART1_SendString("DHT11 no response, check PE6 wiring.\r\n\r\n");
    }

    if (xUartMutex != NULL)
    {
        (void)xSemaphoreGive(xUartMutex);
    }
}

static void Dht11_Task(void *pvParameters)
{
    uint8_t data[5];
    int     ret;

    (void)pvParameters;

    vTaskDelay(pdMS_TO_TICKS(DHT11_BOOT_MS));    /* 上电稳定等待 */

    for (;;)
    {
        DHT11_StartSignal();
        vTaskDelay(pdMS_TO_TICKS(DHT11_START_LOW_MS));

        /* 仅位读取时序（约 4ms）挂起任务调度，中断仍可正常响应 */
        vTaskSuspendAll();
        ret = DHT11_ReadAfterStart(data);
        (void)xTaskResumeAll();

        Dht11_PrintResult(ret, data);

        vTaskDelay(pdMS_TO_TICKS(DHT11_PERIOD_MS));
    }
}

/* ====================================================================
 * 十二、FreeRTOS 错误钩子（栈溢出 / 堆分配失败）
 * ==================================================================== */
void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;

    USART1_SendString("\r\n[FATAL] Stack overflow in task: ");
    USART1_SendString((pcTaskName != NULL) ? pcTaskName : "unknown");
    USART1_SendString("\r\n");

    __disable_irq();
    for (;;)
    {
    }
}

void vApplicationMallocFailedHook(void)
{
    USART1_SendString("\r\n[FATAL] Heap allocation failed (configTOTAL_HEAP_SIZE)\r\n");

    __disable_irq();
    for (;;)
    {
    }
}

/* ====================================================================
 * 十三、主函数
 *   顺序：中断优先级分组 -> 创建队列/互斥量 -> 外设初始化
 *         -> 创建五个任务 -> 启动调度器
 * ==================================================================== */
int main(void)
{
    /* 1. 中断优先级分组：4 位全部用作抢占优先级（FreeRTOS 要求最先设置） */
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);

    /* 2. 先创建队列和互斥量：后面的中断服务程序和任务都要用 */
    xLedQueue    = xQueueCreate(4, sizeof(uint8_t));
    xBeepQueue   = xQueueCreate(4, sizeof(uint8_t));
    xKeyQueue    = xQueueCreate(8, sizeof(uint8_t));
    xUartRxQueue = xQueueCreate(16, sizeof(uint8_t));
    xUartMutex   = xSemaphoreCreateMutex();

    if ((xLedQueue == NULL) || (xBeepQueue == NULL) || (xKeyQueue == NULL) ||
        (xUartRxQueue == NULL) || (xUartMutex == NULL))
    {
        USART1_SendString("[FATAL] Create queue/mutex failed\r\n");
        for (;;)
        {
        }
    }

    /* 3. 外设初始化（调度器还没启动，这里不调用任何会阻塞的 FreeRTOS API） */
    RGB_Init();             /* PB5/PB0/PB1 七色灯，上电全灭 */
    Beep_Init();            /* PA8 蜂鸣器，上电静音 */
    USART1_Init();          /* 115200-8-N-1（接收中断留给 Uart_Task 开） */
    DHT11_Init();           /* PE6 单总线 + TIM4 1us 计时 */
    Key_Init();             /* PA0 / PC13 双边沿 EXTI（NVIC 留给 Key_Task 开） */

    /* 上电提示 */
    USART1_SendString("\r\n=== FreeRTOS 5-Task Demo (STM32F103ZET6) ===\r\n");
    USART1_SendString("Tasks: LED(7-color) / BEEP(SOS) / KEY / UART / DHT11\r\n");
    USART1_SendString("CMD: 0=ALL OFF  1=LED ON  2=LED OFF  3=BEEP SOS ON  4=BEEP OFF\r\n");
    USART1_SendString("K1: toggle LED   K2: toggle BEEP (SOS)\r\n\r\n");

    /* 4. 创建五个任务（栈大小单位：字，1 字 = 4 字节） */
    if (xTaskCreate(Led_Task,   "LED",   128, NULL, 2, NULL) != pdPASS)
    {
        USART1_SendString("[FATAL] Create LED task failed\r\n");
        for (;;)
        {
        }
    }
    if (xTaskCreate(Beep_Task,  "BEEP",  128, NULL, 3, NULL) != pdPASS)
    {
        USART1_SendString("[FATAL] Create BEEP task failed\r\n");
        for (;;)
        {
        }
    }
    if (xTaskCreate(Key_Task,   "KEY",   128, NULL, 4, NULL) != pdPASS)
    {
        USART1_SendString("[FATAL] Create KEY task failed\r\n");
        for (;;)
        {
        }
    }
    if (xTaskCreate(Uart_Task,  "UART",  256, NULL, 4, NULL) != pdPASS)
    {
        USART1_SendString("[FATAL] Create UART task failed\r\n");
        for (;;)
        {
        }
    }
    if (xTaskCreate(Dht11_Task, "DHT",   192, NULL, 1, NULL) != pdPASS)
    {
        USART1_SendString("[FATAL] Create DHT task failed\r\n");
        for (;;)
        {
        }
    }

    /* 5. 启动调度器（正常情况下不会返回） */
    vTaskStartScheduler();

    /* 堆空间不足导致调度器启动失败时会走到这里 */
    while (1)
    {
    }
}
