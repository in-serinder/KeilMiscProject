#ifndef __DELAY_H__
#define __DELAY_H__

#include "board.h"

/* delay_init()：配置并启动 T0（12T 自由运行）作为 1ms 基准，必须先于任何 delay_ms()。
 * 分工（本 8 脚片子只有 T0/T1 两个定时器，没有 T2）：
 *   T1 = 串口波特率发生器（uart.c）；T0 = 红外测脉宽 + 毫秒延时（都只读 T0 的差值）。 */
void delay_init(void);

/* 最长 65535ms。基于硬件定时器，误差 < 0.1%，不受编译优化级别影响 */
void delay_ms(uint16_t ms);

/* 粗略延时，1 单位 ≈ 1us（±30%）。只用于 I2C 总线恢复这类对时间不敏感的场合，
 * 不要拿它做协议时序。 */
void delay_us(uint8_t us);

#endif /* __DELAY_H__ */
