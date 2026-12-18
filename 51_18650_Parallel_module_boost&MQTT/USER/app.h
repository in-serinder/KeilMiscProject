#ifndef __APP_H__
#define __APP_H__

#include "stc8g1k.h"
#include "config.h"

/* =====================================================================
 * app.h — 采样换算 (ADC 原始值 -> 电压 / 电流 / 电量)
 *
 * 换算公式 (VREF = VCC = 5000mV, ADC 10 位):
 *   太阳能 : V = Vadc * (R1+R2)/R2 = Vadc * 92/10      (R1=82k, R2=10k)
 *   电池   : V = Vadc                                   (P3.2 直接接 18650)
 *   升压   : V = Vadc * (5.1+10)/10 = Vadc * 1.51      (R1=5.1k, R2=10k)
 *   ACS712 : I = (Vadc - Vzero) / 0.185V/A
 *            Vzero = CFG_ACS_ZERO_RAW * VREF / 1023
 * ===================================================================== */

/* ---------------- 硬件参数 (换板/换分压只改这里) ---------------- */
#ifndef CFG_VREF_MV
#define CFG_VREF_MV             5000UL  /* ADC 参考 = MCU VCC = 5.00V */
#endif

#define CFG_SOLAR_R1            82      /* 太阳能分压上臂 (k) */
#define CFG_SOLAR_R2            10      /* 太阳能分压下臂 (k) */

#define CFG_BOOST_R1_X10        51      /* 升压分压上臂 5.1k (x10 定点) */
#define CFG_BOOST_R2            10      /* 升压分压下臂 (k) */

#define CFG_ACS_ZERO_RAW        512     /* ACS712 0A 零点 ADC 值; 用屏底 RAW 的 Z / I 微调 */
#define CFG_ACS_MV_PER_A        185     /* ACS712ELCTR-05B-T 灵敏度 185mV/A */
#define CFG_ACS_RANGE_MA        5000    /* 量程 ±5A */
#define CFG_CUR_DEADBAND_MA     40      /* |I| < 40mA 判为空载 (零点抖动/噪声) */

/* 电流方向 (ACS712 输出相对零点 raw 的大小):
 *   0 = 取反 (本板实测默认):
 *         ADC > 零点 -> 负 / OUT (电池对外输出, "-x.xxA [OUT]")
 *         ADC < 零点 -> 正 / IN  (流入电池充电, "+x.xxA [ IN ]")
 *   1 = 不取反:
 *         ADC > 零点 -> 正 / IN,  ADC < 零点 -> 负 / OUT
 * 若换了 ACS712 的 IP+/IP- 接线方向或检流电阻位置, 改此宏即可 */
#ifndef CFG_CUR_POS_IS_IN
#define CFG_CUR_POS_IS_IN       0
#endif

#define CFG_SAMPLE_TIMES        8       /* 单次测量: 每通道采样次数 (<=16, 去极值平均) */

/* ---- 电流显示抗尖峰 (帧层, App_Measure 约 250ms/帧) ----
 * 采样层: Adc_ReadAvg 已"去极值平均"(去掉最大/最小再平均), 单个异常样本不进均值。
 * 帧层:
 *   1) |新值 - 当前显示值| <= CFG_CUR_SPIKE_MA: 认为正常波动, 轻平滑跟随 (CFG_CUR_IIR_SHIFT)
 *   2) 超过阈值: 先按"疑似尖峰"处理, 保持上一次显示值; 若连续 2 帧都停在新值附近,
 *      判定为真实变化 (如负载通断) 立即切换 -> 真实跳变约 0.5s 内跟上, 单帧尖峰不显示。
 * 调参: CFG_CUR_SPIKE_MA 越小越抑噪但真实小变化确认更慢; 0 不可用(回落为全确认)。
 *       CFG_CUR_IIR_SHIFT=2 即 /4 平滑 (0=不平滑)。 */
#define CFG_CUR_SPIKE_MA        300
#define CFG_CUR_IIR_SHIFT       2
/* 太阳能 / 18650 显示值的慢速平均窗口: App_Measure 每约 250ms 调用一次,
 * 24 次 ≈ 6s 发布一次均值, 屏上电压/电量不再快速跳字 (5~10s 范围可调) */
#define CFG_SLOW_AVG_TICKS      24

/* 5V 升压合格窗口 (屏上 OK / LO / HI 徽标) */
#define CFG_BOOST_OK_LO_MV      4750
#define CFG_BOOST_OK_HI_MV      5250

/* ---------------- 测量结果 ---------------- */
typedef struct
{
    uint16_t solar_raw;     /* P3.3/ADC3 原始值 0..1023 */
    uint16_t bat_raw;       /* P3.2/ADC2 原始值 */
    uint16_t boost_raw;     /* P3.1/ADC1 原始值 */
    uint16_t cur_raw;       /* P3.0/ADC0 原始值 */
    uint16_t solar_mv;      /* 太阳能输入电压 mV */
    uint16_t bat_mv;        /* 18650 电压 mV */
    uint16_t boost_mv;      /* 升压输出电压 mV */
    uint8_t  bat_pct;       /* 18650 电量 0..100 % */
    long     cur_ma;        /* 带符号电流 mA: 正 = IN(充), 负 = OUT(放), 空载强制 0 */
    signed char cur_dir;    /* +1 = IN, -1 = OUT, 0 = IDLE */
    uint8_t  adc_err;       /* 1 = 至少一路 ADC 转换超时 (检查 ADCTIM/EAXFR/芯片型号) */
} AppData;

extern AppData g_app;

void App_Init(void);
void App_Measure(void);
uint8_t App_BatPercent(uint16_t mv);

#endif /* __APP_H__ */
