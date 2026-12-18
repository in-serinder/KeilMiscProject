/* =====================================================================
 * adc.c — STC8G1K08A 片上 10 位 ADC 驱动
 *
 * 寄存器位 (STC8G 手册 16.1, 注意与 STC15 不同!):
 *   ADC_CONTR : B7 POWER / B6 START / B5 FLAG / B4 EPWMT / B3:0 CHS
 *   ADCCFG    : B5 RESFMT (1=右对齐) / B3:0 SPEED
 *   ADCTIM    : XDATA SFR 0xFEA8, 访问前需 P_SW2 |= 0x80 (EAXFR)
 * ===================================================================== */
#include "adc.h"
#include "config.h"
#include "delay.h"

/* 官方速率配置: 394.971KSPS@22.1184MHz
 *   SPEED(0) -> ADC 时钟 = SYSCLK/2/(0+1) = 11.0592MHz
 *   CSSETUP(0), CSHOLD(1), SMPDUTY(12) */
void AdcSetRate(void)		//394.971KSPS@22.1184MHz
{
	ADCCFG &= ~0x0f;		//SPEED(0)
	ADCTIM = 0x2c;			//CSSETUP(0), CSHOLD(1), SMPDUTY(12)
}

void Adc_Init(void)
{
	/* ADCTIM 在扩展 XDATA SFR 区, 必须先开 EAXFR 才能写入 */
	P_SW2 |= 0x80;

#if CFG_DEBUG_UART
	/* 调试串口模式: P3.0/P3.1 归 UART1, 只把 P3.2/P3.3 设为高阻输入 */
	P3M1 |= 0x0c;
	P3M0 &= (uint8_t)~0x0c;
#else
	/* P3.0~P3.3 作 ADC 输入: 高阻输入 (P3M1=1, P3M0=0) */
	P3M1 |= 0x0f;
	P3M0 &= (uint8_t)~0x0f;
#endif

	/* RESFMT=1 右对齐 (ADC_RES[1:0] 高 2 位, ADC_RESL 低 8 位), SPEED=0 */
	ADCCFG = 0x20;
	AdcSetRate();

	ADC_CONTR = ADC_POWER | ADC_CH_CURRENT;	/* 上电, 先选通道 0 */
	delay_ms(2);							/* 等 ADC 内部模拟电路稳定 (手册 >=1ms) */

	(void)Adc_Read(ADC_CH_CURRENT);			/* 丢弃上电后首次转换 */
}

uint16_t Adc_Read(uint8_t ch)
{
	uint16_t guard = 4000;
	uint16_t res;

	/* 选通道 + 保持上电 + 启动转换 (START 完成后硬件自动清 0) */
	ADC_CONTR = (unsigned char)(ADC_POWER | ADC_START | (ch & ADC_CHS_MASK));
	_nop_(); _nop_(); _nop_(); _nop_();

	while (!(ADC_CONTR & ADC_FLAG))
	{
		/* 正常 ~2.5us 完成; 超时说明 ADC 没在转换, 撤掉 START 并报错,
		 * 绝不无超时死等 (否则后面 OLED 初始化都跑不到) */
		if (--guard == 0)
		{
			ADC_CONTR &= (unsigned char)~ADC_START;
			return ADC_TIMEOUT;
		}
	}
	ADC_CONTR &= (unsigned char)~ADC_FLAG;	/* 软件写 0 清标志 */

	/* 右对齐 10 位结果: ADC_RES 低 2 位 = 高 2 位, ADC_RESL = 低 8 位 */
	res = (uint16_t)((((uint16_t)(ADC_RES & 0x0F)) << 8) | ADC_RESL);
	return res;
}

/* 抗尖峰平均: 采 times 个样本, 去掉 1 个最小值 + 1 个最大值, 其余求均值。
 * 单个异常样本 (如转换读回 0 / 满量程毛刺) 不会把结果拉偏:
 *   8 样本里 1 个 0 时普通平均会从 578 掉到 506, 去极值后仍是 578 不变。
 * times < 3 时退化为普通平均。 */
uint16_t Adc_ReadAvg(uint8_t ch, uint8_t times)
{
	uint16_t sum = 0;
	uint16_t loop_sum = 0;
	uint16_t minv = 0xFFFFu;
	uint16_t maxv = 0;
	uint16_t v;
	uint8_t i, n = 0;

	if (times == 0)
	{
		times = 1;
	}
	if (times > 16)
	{
		times = 16;
	}

	(void)Adc_Read(ch);						/* 换通道后首个样本丢弃 (采样保持电容充电) */
	for (i = 0; i < times; i++)
	{
		v = Adc_Read(ch);
		if (v != ADC_TIMEOUT)
		{
			loop_sum += v;
			if (v < minv)
			{
				minv = v;
			}
			if (v > maxv)
			{
				maxv = v;
			}
			n++;
		}
	}
	if (n == 0)
	{
		return ADC_TIMEOUT;
	}
	if (n <= 2)
	{
		return (uint16_t)((loop_sum + (n >> 1)) / n);
	}

	/* n <= 16 时 sum <= 16368 不溢出 uint16 */
	sum = (uint16_t)(loop_sum - minv - maxv);
	return (uint16_t)((sum + ((n - 2) >> 1)) / (n - 2));	/* 四舍五入 */
}
