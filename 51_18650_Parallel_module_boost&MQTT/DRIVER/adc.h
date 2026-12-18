#ifndef __ADC_H__
#define __ADC_H__

#include "stc8g1k.h"

/* =====================================================================
 * STC8G1K08A 片上 ADC (10 位, 0..1023, 参考电压 = VCC)
 *
 * 引脚/通道分配 (本板, STC8G1K08A 6 通道):
 *   ADC_CH0 = P3.0  ACS712ELCTR-05B-T 电流输出
 *   ADC_CH1 = P3.1  5V 升压分压 (R1=5.1k 上臂 / R2=10k 下臂)
 *   ADC_CH2 = P3.2  18650 电池
 *   ADC_CH3 = P3.3  太阳能 PT 分压 (R1=82k 上臂 / R2=10k 下臂)
 *   ADC_CH4 = P5.4 / ADC_CH5 = P5.5  (OLED 硬件 I2C 占用, 不用作 ADC)
 *
 * ★ STC8G 的 ADC_CONTR 位定义与 STC15 不同 (手册 16.1):
 *     B7 ADC_POWER   B6 ADC_START (完成后硬件自动清 0)
 *     B5 ADC_FLAG    (软件写 0 清零)
 *     B4 ADC_EPWMT   B3~B0 ADC_CHS[3:0] (通道号)
 *   若误按 STC15 的 FLAG=0x10 / START=0x08 写, 转换永远不启动,
 *   while(!(ADC_CONTR & 0x10)) 会死等 -> 主循环卡死, 后续 OLED 初始化全部不执行。
 *
 * ★ ADCTIM (0xFEA8) 在扩展 XDATA SFR 区, 读写前必须 P_SW2 |= 0x80 (EAXFR),
 *   否则写入落到普通 XRAM, ADC 一直用复位默认时序。
 * ===================================================================== */
#define ADC_CH_CURRENT      0
#define ADC_CH_BOOST        1
#define ADC_CH_BATTERY      2
#define ADC_CH_SOLAR        3

#define ADC_POWER           0x80        /* ADC_CONTR.7  ADC 电源 */
#define ADC_START           0x40        /* ADC_CONTR.6  启动转换 */
#define ADC_FLAG            0x20        /* ADC_CONTR.5  转换完成标志(软件清0) */
#define ADC_CHS_MASK        0x0F        /* ADC_CONTR.3:0 通道号 */

#define ADC_TIMEOUT         0xFFFF      /* Adc_Read 超时返回值 (不是有效转换结果) */

void AdcSetRate(void);                  /* 官方速率配置: 394.971KSPS@22.1184MHz */
void Adc_Init(void);
uint16_t Adc_Read(uint8_t ch);          /* 单次转换, 0..1023; 超时返回 ADC_TIMEOUT */
uint16_t Adc_ReadAvg(uint8_t ch, uint8_t times); /* 换通道丢弃首样本 + 去极值平均(去掉最大/最小); 全超时返回 ADC_TIMEOUT */

#endif /* __ADC_H__ */
