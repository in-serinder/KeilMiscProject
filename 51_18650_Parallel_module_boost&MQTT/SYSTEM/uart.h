#ifndef __UART_H__
#define __UART_H__

#include "config.h"

#if CFG_DEBUG_UART

#include "stc8g1k.h"

/* 调试串口 UART1: P3.0=RXD, P3.1=TXD, 115200 8N1 @22.1184MHz
 * 定时器1: 12T, 16 位自动重装, 0xFFFC -> 22118400/12/4/4 = 115200 (0%) */
void Uart1_Init(void);
void Uart1_SendByte(uint8_t dat);
void Uart1_SendStr(const char *s);
void Uart1_SendHex8(uint8_t v);     /* "3C" */
void Uart1_SendU16(uint16_t v);     /* 十进制, 无前导 0 */

#endif /* CFG_DEBUG_UART */

#endif /* __UART_H__ */
