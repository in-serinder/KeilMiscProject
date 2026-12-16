#include "delay.h"

/* ============================================================================
 * delay.c — 借 T0 的“自由运行计数”做毫秒延时
 *
 * 为什么不用专用定时器：STC8G1K08-8Pin 只有 T0、T1 两个定时器（没有 T2）——
 *   T1 交给串口做波特率发生器后，就不能再拿去轮询超时；
 *   T0 本来就被红外模块以“12T、自由运行、谁都不写 TH0/TL0”的方式占用，
 *   delay_ms 只是读两次 T0 求差，和红外的用法完全兼容（互不干扰）。
 *
 *   T0 12T：1ms = FOSC/12/1000 个计数，22.1184MHz 下 1843.2 → 取 1843（-0.01%）
 *   16 位计数器 35.6ms 回绕一次，但差值只有 1843 << 65536，
 *   用 uint16 减法天然处理回绕。
 * ========================================================================== */

#define DELAY_1MS_CNT      ((uint16_t)(((FOSC_HZ / 12UL) + 500UL) / 1000UL))   /* 1843 @22.1184M */

static uint16_t delay_t0_now(void)
{
    uint8_t h;
    uint8_t l;

    /* 与红外 ISR 相同的安全读法：TH0 → TL0 → 再确认 TH0 */
    h = TH0;
    l = TL0;
    if (TH0 != h)
    {
        h = TH0;
        l = TL0;
    }
    return (uint16_t)(((uint16_t)h << 8) | l);
}

void delay_init(void)
{
    TMOD = (uint8_t)((TMOD & 0xF0) | 0x01);   /* T0：16 位定时器，不重装（保留 T1 的模式位）*/
    AUXR &= (uint8_t)~0x80;                   /* T0x12=0 → T0 走 12T */
    TH0 = 0;
    TL0 = 0;
    TF0 = 0;
    TR0 = 1;                                  /* 启动 T0，之后一直自由运行 */
}

void delay_ms(uint16_t ms)
{
    uint16_t start;

    while (ms--)
    {
        start = delay_t0_now();
        while ((uint16_t)(delay_t0_now() - start) < DELAY_1MS_CNT)
        {
        }
    }
}

void delay_us(uint8_t us)
{
    while (us--)
    {
        _nop_(); _nop_(); _nop_(); _nop_();
        _nop_(); _nop_(); _nop_(); _nop_();
    }
}
