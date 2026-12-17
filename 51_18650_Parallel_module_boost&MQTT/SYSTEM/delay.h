#ifndef __DELAY_H__
#define __DELAY_H__

#include "stc8g1k.h"

/* 官方 @22.1184MHz 100us 软件延时 (STC-ISP 生成) */
void Delay100us(void);
void delay_ms(uint16_t ms);

#endif /* __DELAY_H__ */
