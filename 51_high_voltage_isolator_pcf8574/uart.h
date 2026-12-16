#ifndef __UART_H__
#define __UART_H__

#include "board.h"

/* 调试串口：P3.1(TXD)/P3.0(RXD)，115200 8N1，**T1** 做波特率发生器
 * （8 脚 STC8G1K08 只有 T0/T1，没有 T2，别用 T2 做波特率）。
 * 整块代码由 CFG_DEBUG_UART 控制，置 0 时连字符串常量都不会进 hex。 */

#if CFG_DEBUG_UART

void uart_init(void);
void uart_putc(uint8_t c);
void uart_puts(const char code *s);
void uart_put_hex(uint8_t b);          /* 两位大写，不带 0x 前缀 */
#if CFG_IR_DEBUG
void uart_put_u8_dec(uint8_t v);       /* 十进制 0..255，不补零（只给红外调试用） */
#define LOG_DEC(v)      uart_put_u8_dec(v)
#endif

#define LOG_INIT()      uart_init()
#define LOG_S(s)        uart_puts(s)
#define LOG_HEX(b)      uart_put_hex(b)
#define LOG_EOL()       uart_puts("\r\n")
#define LOG_CRLF(s)     do { uart_puts(s); uart_puts("\r\n"); } while (0)

#else

#define LOG_INIT()      do { } while (0)
#define LOG_S(s)        do { } while (0)
#define LOG_HEX(b)      do { } while (0)
#define LOG_DEC(v)      do { } while (0)
#define LOG_EOL()       do { } while (0)
#define LOG_CRLF(s)     do { } while (0)

#endif /* CFG_DEBUG_UART */

#endif /* __UART_H__ */
