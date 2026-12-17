/* =====================================================================
 * uart.c — 调试串口 UART1 (P3.0=RXD / P3.1=TXD, 115200 8N1 @22.1184MHz)
 *   仅在 CFG_DEBUG_UART=1 时编译; 只用查询方式发送, 不打开串口中断。
 *   波特率做法与已验证的 51_24Cxx_Copier 工程一致:
 *     SCON=0x50, AUXR 选定时器1 + 12T, TMOD 定时器1 STC 16位自动重装, 0xFFFC。
 * ===================================================================== */
#include "config.h"

#if CFG_DEBUG_UART

#include "uart.h"

void Uart1_Init(void)
{
    /* P3.0(RXD)/P3.1(TXD): 准双向口, 写 1 释放 */
    P3M1 &= (uint8_t)~0x03;
    P3M0 &= (uint8_t)~0x03;
    P30 = 1;
    P31 = 1;

    SCON = 0x50;            /* 8 位数据, 可变波特率, REN=1 */
    AUXR &= 0xBF;           /* 定时器1 时钟 12T */
    AUXR &= 0xFE;           /* 串口1 选择定时器1 为波特率发生器 */
    TMOD &= 0x0F;           /* 定时器1: STC8 模式0 = 16 位自动重装 */
    TL1 = 0xFC;
    TH1 = 0xFF;
    ET1 = 0;
    TR1 = 1;                /* 启动定时器1 */
    TI = 0;
    RI = 0;
    ES = 0;                 /* 不用串口中断 */
}

void Uart1_SendByte(uint8_t dat)
{
    TI = 0;
    SBUF = dat;
    while (!TI);
    TI = 0;
}

void Uart1_SendStr(const char *s)
{
    while (*s != '\0')
    {
        Uart1_SendByte((uint8_t)(*s));
        s++;
    }
}

void Uart1_SendHex8(uint8_t v)
{
    const char code HEX[17] = "0123456789ABCDEF";

    Uart1_SendByte((uint8_t)HEX[(v >> 4) & 0x0F]);
    Uart1_SendByte((uint8_t)HEX[v & 0x0F]);
}

void Uart1_SendU16(uint16_t v)
{
    char buf[6];
    uint8_t n = 0;

    do
    {
        buf[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0 && n < 6);

    while (n > 0)
    {
        Uart1_SendByte((uint8_t)buf[--n]);
    }
}

#endif /* CFG_DEBUG_UART */
