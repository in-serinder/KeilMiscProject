#include "delay.h"

/* ============================================================================
 * delay.c — 硬件定时器做延时（T1，16 位自动重装，12T）
 *
 * 为什么不用软件空循环：C51 的循环耗时随优化级别/编译器版本变化，
 * 换台电脑编译出来的延时就变了。用 T1 数机器周期，误差只有分频比的小数部分。
 *
 *   FOSC/12 = 921600Hz → 1ms = 921.6 个计数，取 922（+0.04%）
 *   T1 模式 0（STC8 里是 16 位自动重装，不是经典 8051 的 13 位！）
 * ========================================================================== */

#define DELAY_1MS_CNT      (((FOSC_HZ / 12UL) + 500UL) / 1000UL)     /* = 922 */
#define DELAY_1MS_RELOAD   (65536UL - DELAY_1MS_CNT)

void delay_init(void)
{
    TMOD &= 0x0F;                     /* T1: GATE=0, C/T=0, M1M0=00 → 16 位自动重装 */
    AUXR &= 0x3F;                     /* T0x12=0, T1x12=0 → T0/T1 都走 12T
                                       * （千万别写成 0xBF，那清的是 T0x12/T1x12 之外的位置）*/
    TH1 = (uint8_t)(DELAY_1MS_RELOAD >> 8);
    TL1 = (uint8_t)(DELAY_1MS_RELOAD);
    TF1 = 0;
    TR1 = 0;
}

void delay_ms(uint16_t ms)
{
    while (ms--)
    {
        TF1 = 0;
        TR1 = 1;
        while (!TF1)
        {
        }
        TR1 = 0;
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
