#ifndef __DELAY_H__
#define __DELAY_H__

#include "board.h"

/* delay_init()：用 T1 的 16 位自动重装模式做 1ms 基准，必须先于任何 delay_ms()。
 * 分工：T0 归红外测脉宽、T2 归串口波特率，T1 空闲，正好拿来做延时。 */
void delay_init(void);

/* 最长 65535ms。基于硬件定时器，误差 < 0.1%，不受编译优化级别影响 */
void delay_ms(uint16_t ms);

/* 粗略延时，1 单位 ≈ 1us（±30%）。只用于 I2C 总线恢复这类对时间不敏感的场合，
 * 不要拿它做协议时序。 */
void delay_us(uint8_t us);

#endif /* __DELAY_H__ */
