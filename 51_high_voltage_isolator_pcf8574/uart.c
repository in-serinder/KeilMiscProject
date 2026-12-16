#include "uart.h"

#if CFG_DEBUG_UART

/* ============================================================================
 * uart.c — UART1，T1 做波特率发生器
 *
 * ★★ STC8G1K08-8Pin / 8Pin-A 只有 T0、T1 两个定时器，**没有 T2**！
 *    （手册 1.4 产品线表“定时器”列 = 2；中断源清单也只有“定时器0、定时器1”，共 11 个源）
 *    若把 UART1 的波特率发生器选成 T2（AUXR.S1ST2=1 + T2H/T2L/T2R），T2 不存在：
 *    SBUF 永远不发送，TI 永远不置位 —— 现象就是“串口一点输出都没有”，
 *    没报错、没乱码，极易误判成芯片没跑/接线问题。（T2 的 SFR 写进去也不报错）
 *
 *   T1：模式 0（STC8 里是 16 位自动重装），12T
 *       baud = FOSC / 12 / 4 / (65536 - reload)
 *       22.1184MHz / 115200 → 4 → reload 0xFFFC（误差 0%）
 *       11.0592MHz / 115200 → 2 → reload 0xFFFE（误差 0%）
 *   ★ 重装值由 FOSC_HZ 自动算出；FOSC_HZ 必须与 STC-ISP 的“用户设定频率”一致。
 *   ★ AUXR：bit7 = T0x12，bit6 = T1x12，bit0 = S1ST2（0=T1, 1=T2）。
 *     `AUXR &= 0xBF` 清的是 bit6（T1x12 → T1 走 12T），别再记反。
 * ========================================================================== */

#define UART_T1_RELOAD   ((uint16_t)(65536UL - (FOSC_HZ / 12UL / 4UL / CFG_UART_BAUD)))

void uart_init(void)
{
    uint16_t reload;

    SCON = 0x50;                     /* 方式 1，8 位可变波特率，REN=1 */
    AUXR &= 0xBF;                    /* T1x12=0 → T1 走 12T */
    AUXR &= 0xFE;                    /* S1ST2=0 → 串口1 选 T1（T2 在本片不存在）*/
    TMOD = (uint8_t)(TMOD & 0x0F);   /* T1：模式 0 = 16 位自动重装 */
    reload = UART_T1_RELOAD;
    TH1 = (uint8_t)(reload >> 8);
    TL1 = (uint8_t)reload;
    ET1 = 0;                         /* 定时器1 不需要中断 */
    TI = 0;
    RI = 0;
    TR1 = 1;                         /* 启动 T1 */
}

void uart_putc(uint8_t c)
{
    uint16_t guard;

    /* 有超时保护：波特率没配好 / T1 没跑起来时不会把系统卡死在第一个字节上 */
    guard = 3000U;
    SBUF = c;
    while (!TI)
    {
        if (--guard == 0U)
        {
            break;
        }
    }
    TI = 0;
}

void uart_puts(const char code *s)
{
    while (*s)
    {
        uart_putc((uint8_t)(*s));
        s++;
    }
}

void uart_put_hex(uint8_t b)
{
    uint8_t hi;
    uint8_t lo;

    hi = (uint8_t)(b >> 4);
    lo = (uint8_t)(b & 0x0F);
    uart_putc((uint8_t)(hi < 10 ? ('0' + hi) : ('A' + hi - 10)));
    uart_putc((uint8_t)(lo < 10 ? ('0' + lo) : ('A' + lo - 10)));
}

#if CFG_IR_DEBUG
void uart_put_u8_dec(uint8_t v)
{
    if (v >= 100U)
    {
        uart_putc((uint8_t)('0' + (uint8_t)(v / 100U)));
    }
    if (v >= 10U)
    {
        uart_putc((uint8_t)('0' + (uint8_t)((v / 10U) % 10U)));
    }
    uart_putc((uint8_t)('0' + (uint8_t)(v % 10U)));
}
#endif /* CFG_IR_DEBUG */

#endif /* CFG_DEBUG_UART */
