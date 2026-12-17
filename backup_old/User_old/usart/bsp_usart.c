/**
 * @file    bsp_usart.c
 * @brief   USART1 串口驱动 —— 115200-8N-1，接收中断实现「回响」
 *
 * 回响(Echo)原理：
 *   电脑串口助手每发一个字节，USART1 的接收数据寄存器非空，产生 RXNE 中断；
 *   CPU 跳到 USART1_IRQHandler()，把收到的字节读出来，再原样写回发送寄存器，
 *   串口助手就会看到「发什么、回什么」。
 *
 *   RXNE 中断标志由「读数据寄存器 DR」这一动作自动清除，所以中断里必须先读、后发。
 */

#include "bsp_usart.h"        /* 本模块头文件：引脚/波特率宏、函数声明、全局标志 */
#include "stm32f10x_usart.h"  /* 标准库：USART 初始化、收发、中断标志相关函数 */
#include "misc.h"             /* 标准库：NVIC 中断优先级配置函数 */

/*====================================================================
 * 全局标志：中断写、主循环读，用 volatile 保证可见性
 *====================================================================*/
volatile uint8_t  g_rx_flag = 0U;    /* 1 = 收到新字符，等待主循环处理（标志位） */
volatile char     g_rx_byte = 0;     /* 缓存最近收到的字符（char 类型） */
volatile uint16_t g_rx_idle_ms = 0U; /* 字符间空闲毫秒计数：每收到一个字符清零 */

/*====================================================================
 * 接收环形缓冲区（单生产者=USART1 中断，单消费者=任务）：
 *   仅追加在原有全局变量之外，旧裸机程序仍用 g_rx_byte/Usart_PopRx()，
 *   行为完全不变；RTOS 任务改用 Usart_RxAvailable()/Usart_RxGet()，
 *   按顺序取走整串字符，因此能忽略串口助手自动附加的 "\r\n"。
 *====================================================================*/
#define USART_RX_BUF_SIZE      32U
#define USART_RX_BUF_MASK      (USART_RX_BUF_SIZE - 1U)

static volatile uint8_t s_rx_buf[USART_RX_BUF_SIZE];
static volatile uint8_t s_rx_head = 0U;   /* 只由中断修改 */
static volatile uint8_t s_rx_tail = 0U;   /* 只由读取方修改 */

/**
 * @brief  初始化 USART1
 *
 * 配置步骤：
 *   ① 使能 GPIOA 与 USART1 的时钟（都在 APB2 总线上）；
 *   ② 配置 PA9 为复用推挽输出（TX，串口的数据输出脚）；
 *      配置 PA10 为浮空输入（RX，串口的数据输入脚）；
 *   ③ 配置串口参数：115200 波特率 / 8 数据位 / 1 停止位 / 无校验 /
 *      无硬件流控 / 全双工（同时使能收发）；
 *   ④ 使能接收中断(RXNE)：每收到 1 字节就进中断；
 *   ⑤ 配置 NVIC 并使能 USART1 中断通道；
 *   ⑥ 使能 USART1，开始工作。
 */
void USART1_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;    /* GPIO 初始化结构体 */
    USART_InitTypeDef USART_InitStructure;  /* USART 初始化结构体 */
    NVIC_InitTypeDef NVIC_InitStructure;    /* NVIC 初始化结构体 */

    /* ① 打开时钟：GPIOA（PA9/PA10）与 USART1 均挂在 APB2 */
    RCC_APB2PeriphClockCmd(DEBUG_USART_GPIO_CLK | DEBUG_USART_CLK, ENABLE);

    /* ② TX(PA9)：复用推挽输出
     *   所谓「复用」是因为该引脚不再由普通 GPIO 控制，而是交给 USART1 外设；
     *   「推挽」保证高低电平都有驱动能力。 */
    GPIO_InitStructure.GPIO_Pin   = DEBUG_USART_TX_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DEBUG_USART_TX_GPIO_PORT, &GPIO_InitStructure);

    /* RX(PA10)：浮空输入
     *   接收脚只需读取外部电平，用浮空输入即可（CH340G 已提供驱动）。 */
    GPIO_InitStructure.GPIO_Pin  = DEBUG_USART_RX_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(DEBUG_USART_RX_GPIO_PORT, &GPIO_InitStructure);

    /* ③ 串口参数：115200, 8N1, 无流控, 收发都使能 */
    USART_InitStructure.USART_BaudRate            = DEBUG_USART_BAUDRATE;
    USART_InitStructure.USART_WordLength          = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits            = USART_StopBits_1;
    USART_InitStructure.USART_Parity              = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode                = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(DEBUG_USARTx, &USART_InitStructure);

    /* ④ 使能接收中断：RXNE = Receive Data Register Not Empty，收到数据时置位 */
    USART_ITConfig(DEBUG_USARTx, USART_IT_RXNE, ENABLE);

    /* ⑤ NVIC：设置 USART1 中断优先级（抢占 0 / 子 0）并使能 */
    NVIC_InitStructure.NVIC_IRQChannel                   = DEBUG_USART_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0x00;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0x00;
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    /* ⑥ 使能 USART1 外设 */
    USART_Cmd(DEBUG_USARTx, ENABLE);
}

/**
 * @brief  发送单个字符（阻塞方式）
 * @param  ch 要发送的字节（char 类型）
 * @note   循环等待 TXE(发送寄存器空) 置位，再写入数据寄存器，保证上一字节已搬走
 */
void Usart_SendByte(char ch)
{
    while (USART_GetFlagStatus(DEBUG_USARTx, USART_FLAG_TXE) == RESET)
    {
        /* 等待发送数据寄存器为空 */
    }
    USART_SendData(DEBUG_USARTx, (uint16_t)(uint8_t)ch);
}

/**
 * @brief  发送以 '\0' 结尾的字符串
 * @param  str 字符串首地址
 */
void Usart_SendString(const char *str)
{
    while (*str != '\0')
    {
        Usart_SendByte(*str);
        str++;
    }
}

/**
 * @brief  USART1 接收中断服务程序：只接收、不回显
 * @note   函数名必须与启动文件 startup_stm32f10x_hd.s 向量表中的名字一致
 *
 * 流程：
 *   ① 判断 RXNE(接收寄存器非空) 标志是否置位；
 *   ② 读取 DR（读出数据的同时会自动清除 RXNE 标志），把字符存进 g_rx_byte；
 *   ③ 把「字符间空闲计数」清零 —— 表示刚刚收到字符，重新开始计时；
 *   ④ 置位 g_rx_flag，通知主循环有字符待处理。
 *
 * 回显不放这里做：主循环会等一串字符全部到齐（静默超时）后，
 * 调用 Usart_PopRx() 取出最后一个字符再发送，从而实现「只回响最后一位」。
 */
void USART1_IRQHandler(void)
{
    char    ch;
    uint8_t next;

    if (USART_GetITStatus(DEBUG_USARTx, USART_IT_RXNE) != RESET)
    {
        ch           = (char)USART_ReceiveData(DEBUG_USARTx);  /* 读走数据并清 RXNE，存为 char */
        g_rx_byte    = ch;   /* 旧接口：保存最后一个字符 */
        g_rx_idle_ms = 0U;   /* 收到新字符，空闲计时从头开始 */
        g_rx_flag    = 1U;   /* 通知主循环：有新字符到达 */

        /* 新接口：写入环形缓冲区；缓冲区满则丢弃新字符（已有数据保留） */
        next = (uint8_t)((s_rx_head + 1U) & USART_RX_BUF_MASK);
        if (next != s_rx_tail)
        {
            s_rx_buf[s_rx_head] = (uint8_t)ch;
            s_rx_head = next;   /* 先写数据、后移动写指针，读取方不会读到未写入的数据 */
        }
    }
}

/**
 * @brief  取出本串输入最后收到的字符，并清除相关标志
 * @retval char 最后一个收到的字符
 * @note   用关/开接收中断包住临界区，保证「读字符+清标志」不会被新字符打断，
 *         避免重复回显或漏字符；临界区极短，不会影响正常接收。
 */
char Usart_PopRx(void)
{
    char ch;

    USART_ITConfig(DEBUG_USARTx, USART_IT_RXNE, DISABLE);  /* 关接收中断，进入临界区 */

    ch           = g_rx_byte;   /* 取走最后一个字符 */
    g_rx_flag    = 0U;          /* 清标志：本串已处理 */
    g_rx_idle_ms = 0U;          /* 清零空闲计数，准备下一串 */

    USART_ITConfig(DEBUG_USARTx, USART_IT_RXNE, ENABLE);   /* 开接收中断，退出临界区 */

    return ch;
}

/**
 * @brief  接收环形缓冲区是否有待读字符
 * @retval 1=有，0=空
 */
uint8_t Usart_RxAvailable(void)
{
    return (s_rx_head != s_rx_tail) ? 1U : 0U;
}

/**
 * @brief  从接收环形缓冲区取一个字符（先进先出）
 * @retval 取到的字符；缓冲区空返回 0
 */
char Usart_RxGet(void)
{
    char ch;

    if (s_rx_head == s_rx_tail)
    {
        return 0;
    }

    ch = (char)s_rx_buf[s_rx_tail];
    s_rx_tail = (uint8_t)((s_rx_tail + 1U) & USART_RX_BUF_MASK);  /* 读完再移动读指针 */
    return ch;
}

/**
 * @brief  清空接收环形缓冲区
 */
void Usart_RxFlush(void)
{
    s_rx_tail = s_rx_head;
}
