#ifndef __DELAY_H
#define __DELAY_H

#include "stm32f10x.h"

void Delay_us(uint32_t us);
void Delay_ms(uint32_t ms);
void Delay_s(uint32_t s);

/* ---- 10kHz 自由运行计数器（TIM3），用于精确的测量窗口计时 ---- */
void Tick_Init(void);
uint16_t Tick_10kHz(void);                       /* 单位 100us */
uint8_t Tick_Elapsed(uint16_t start, uint16_t ticks);

#endif
