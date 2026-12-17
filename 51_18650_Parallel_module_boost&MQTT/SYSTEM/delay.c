/* =====================================================================
 * delay.c — 软件延时 (STC8G1K08A @22.1184MHz, 1T)
 *   Delay100us : 官方 STC-ISP 生成的精确 100us 基准
 *   delay_ms   : 10 x Delay100us
 * ===================================================================== */
#include "delay.h"

void Delay100us(void)		//@22.1184MHz
{
	unsigned char data i, j;

	i = 3;
	j = 221;
	do
	{
		while (--j);
	} while (--i);
}

void delay_ms(uint16_t ms)
{
	uint8_t i;

	while (ms--)
	{
		for (i = 0; i < 10; i++)
		{
			Delay100us();
		}
	}
}
