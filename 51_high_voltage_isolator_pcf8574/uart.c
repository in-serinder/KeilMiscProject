#include "uart.h"

#if CFG_DEBUG_UART

/* ============================================================================
 * uart.c — UART1 + T2 波特率发生器
 *
 *   baud = FOSC / 4 / (65536 - [T2H,T2L])        （T2 1T 模式）
 *   115200 = 11059200 / 4 / 24                   → reload = 0xFFE8（误差 0%）
 *
 * 8266/STC 的老坑：AUXR 的 bit7=T0x12、bit6=T1x12，
 * 想把 T1 改成 12T 却写 `AUXR &= 0xBF` 会去清 bit6 之外的位置；
 * 这里统一写 `AUXR &= 0x3F`（T0/T1 都 12T）。
 * ========================================================================== */

void uart_init(void)
{
    SCON = 0x50;            /* 方式 1，8 位可变波特率，REN=1 */
    AUXR &= 0x3F;           /* T0/T1 保持 12T（红外用 T0 的 12T 计数） */
    AUXR |= 0x15;           /* bit4 T2R=1 启动 T2；bit2 T2x12=1；bit0 S1ST2=1 选 T2 */
    T2H = 0xFF;
    T2L = 0xE8;             /* 11059200/4/(65536-0xFFE8=24) = 115200 */
    TI = 0;
}

void uart_putc(uint8_t c)
{
    uint16_t guard;

    /* 有超时保护：波特率没配好 / T2 没跑起来时不会把系统卡死在第一个字节上 */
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

#endif /* CFG_DEBUG_UART */
