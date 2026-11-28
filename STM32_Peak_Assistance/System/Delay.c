#include "Delay.h"

/**
  * @brief  10kHz 自由运行计数器（TIM3）
  *
  * 用途：给"1 秒测量窗口"提供不依赖软件延时的时基。
  * SysTick 被 Delay_us 反复重装，不能用来计时，所以另开 TIM3。
  *
  * TIM3CLK = 72MHz（APB1 分频不为 1 时定时器时钟 = 2 × PCLK1）
  * 预分频 7200 → 10kHz，分辨率 100us，16 位计数 6.55s 回绕一次，
  * 用 (uint16_t)(now - start) 的差值运算可以正确处理回绕。
  *
  * 注意：本函数只做初始化，不产生中断，也不影响 Delay_us/Delay_ms。
  */
void Tick_Init(void)
{
	TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;

	RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM3, ENABLE);

	TIM_TimeBaseStructure.TIM_Prescaler = 7200 - 1;
	TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
	TIM_TimeBaseStructure.TIM_Period = 0xFFFF;
	TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
	TIM_TimeBaseStructure.TIM_RepetitionCounter = 0;
	TIM_TimeBaseInit(TIM3, &TIM_TimeBaseStructure);

	TIM_Cmd(TIM3, ENABLE);
}

/**
  * @brief  读取 10kHz 计数器（单位 100us）
  */
uint16_t Tick_10kHz(void)
{
	return (uint16_t)TIM3->CNT;
}

/**
  * @brief  指定 100us 为单位的间隔是否已经过去
  * @param  start  起始计数值
  * @param  ticks  以 100us 为单位的间隔
  */
uint8_t Tick_Elapsed(uint16_t start, uint16_t ticks)
{
	return ((uint16_t)(Tick_10kHz() - start) >= ticks) ? 1 : 0;
}

/**
  * @brief  微秒级延时
  * @param  xus 延时时长，范围：0~233015
  * @retval 无
  */
void Delay_us(uint32_t xus)
{
	SysTick->LOAD = 72 * xus;				//设置定时器重装值
	SysTick->VAL = 0x00;					//清空当前计数值
	SysTick->CTRL = 0x00000005;				//设置时钟源为HCLK，启动定时器
	while(!(SysTick->CTRL & 0x00010000));	//等待计数到0
	SysTick->CTRL = 0x00000004;				//关闭定时器
}

/**
  * @brief  毫秒级延时
  * @param  xms 延时时长，范围：0~4294967295
  * @retval 无
  */
void Delay_ms(uint32_t xms)
{
	while(xms--)
	{
		Delay_us(1000);
	}
}
 
/**
  * @brief  秒级延时
  * @param  xs 延时时长，范围：0~4294967295
  * @retval 无
  */
void Delay_s(uint32_t xs)
{
	while(xs--)
	{
		Delay_ms(1000);
	}
} 
