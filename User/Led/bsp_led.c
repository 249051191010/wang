#include "bsp_led.h"

/* 七色表：每项为"需要拉低(点亮)的引脚"组合，低电平有效 */
static const uint16_t s_color_mask[LED_COLOR_NUM] = {
    RGB_PIN_R,                         /* 红   R     */
    RGB_PIN_G,                         /* 绿   G     */
    RGB_PIN_B,                         /* 蓝   B     */
    RGB_PIN_R | RGB_PIN_G,             /* 黄   R+G   */
    RGB_PIN_G | RGB_PIN_B,             /* 青   G+B   */
    RGB_PIN_R | RGB_PIN_B,             /* 品红 R+B   */
    RGB_PIN_R | RGB_PIN_G | RGB_PIN_B  /* 白   R+G+B */
};

/**
 * @brief  初始化 RGB 彩灯引脚：GPIOB 的 PB5/PB0/PB1
 *         推挽输出，50MHz；初始全灭（共阳，输出高）
 */
void LED_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(RGB_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = RGB_PINS;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;   /* 推挽输出 */
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;   /* 50MHz */
    GPIO_Init(RGB_GPIO_PORT, &GPIO_InitStructure);

    LED_AllOff();
}

/**
 * @brief  输出指定颜色（先全灭再点亮，避免拖影）
 */
void LED_SetColor(LED_ColorTypeDef color)
{
    if (color >= LED_COLOR_NUM)
    {
        return;
    }

    LED_OFF(RGB_GPIO_PORT, RGB_PINS);                 /* 全灭 */
    LED_ON(RGB_GPIO_PORT, s_color_mask[color]);       /* 点亮对应 R/G/B 组合 */
}

/**
 * @brief  全部熄灭
 */
void LED_AllOff(void)
{
    LED_OFF(RGB_GPIO_PORT, RGB_PINS);
}
