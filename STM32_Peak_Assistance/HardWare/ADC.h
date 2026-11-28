#ifndef __ADC_H__
#define __ADC_H__

#include "stm32f10x.h"

/* ==================================================================
 * 采样架构说明
 * ------------------------------------------------------------------
 * ADC1 配置为「连续转换 + DMA 循环搬运」：
 *   - 一次 SWSTART 之后 ADC 硬件自由运行，永不停止，没有空窗期
 *   - 每个转换结果由 DMA 自动搬进 s_buf[]，CPU 不参与搬运
 *   - DMA 半满/全满各触发一次中断，中断里对 512 个点做 min/max
 *     → 1 s 内 100% 的转换点都参与峰值比较，不是抽样
 *
 * 吞吐量（ADCCLK = PCLK2/6 = 12 MHz）：
 *   采样时间      单点耗时    等效采样率   1 s 内点数
 *   1.5 cycles    1.167 us    857 kSPS    857,000
 *   7.5 cycles    1.667 us    600 kSPS    600,000
 *   13.5 cycles   2.167 us    461 kSPS    461,000   <-- 当前默认
 *   28 cycles     3.333 us    300 kSPS    300,000
 *   55.5 cycles   5.667 us    176 kSPS    176,000   (旧代码单点耗时)
 *
 * 选 13.5 cycles 的理由：10 kΩ 源阻抗下 1.5 cycles(125 ns) 只能充到
 * 78%，13.5 cycles(1.125 us) 约 14 个时间常数，足够 12 bit 稳定。
 * 前端若并了 >=1 nF 的保持电容，可改成 ADC_SampleTime_7Cycles5
 * 或 ADC_SampleTime_1Cycles5 进一步提速。
 * ================================================================== */

// Vref = 3.3V, 12-bit ADC
#define ADC_VREF 3.3
#define ADC_MAX_VALUE 4095.0

// 通道1: 800V  PA4  R1=2.4M R2=10k   (满量程 795.3 V)
#define ADC_800V_CH 4
#define ADC_800V_R1 2400000.0
#define ADC_800V_R2 10000.0

// 通道2: 600V  PA3  R1=1.8M R2=10k   (满量程 597.3 V)
#define ADC_600V_CH 3
#define ADC_600V_R1 1800000.0
#define ADC_600V_R2 10000.0

// 通道3: 250V  PA2  R1=750k R2=10k   (满量程 250.8 V)
#define ADC_240V_CH 2
#define ADC_240V_R1 750000.0
#define ADC_240V_R2 10000.0

// 通道4: 36V   PA1  R1=100k R2=10k   (满量程 36.3 V)
#define ADC_36V_CH 1
#define ADC_36V_R1 100000.0
#define ADC_36V_R2 10000.0

// 通道5: 5V    PA0  R1=5.1k R2=10k   (满量程 4.983 V)
#define ADC_5V_CH 0
#define ADC_5V_R1 5100.0
#define ADC_5V_R2 10000.0

/** 采样时间（见文件头表格） */
#define ADC_SAMPLE_TIME ADC_SampleTime_13Cycles5

/** DMA 循环缓冲长度（半字数），两个半区各 512 点 */
#define ADC_BUF_LEN 1024

/** 800V 侦察通道零点偏移（旧代码遗留的硬件补偿，仅用于开机侦察/调试打印） */
#define ADC_800V_OFFSET (1.2469 - 0.206 - 0.149 - 0.601)

void VoltageADC_Init(void);

/* ---- 连续采集窗口 ---- */
void ADC_StartWindow(uint8_t ch);  /* 停 ADC → 换通道 → 重新校准 → 启动连续采集 */
void ADC_StopWindow(void);         /* 停止采集并关闭 DMA 中断 */
uint16_t ADC_GetWindowMax(void);   /* 本窗口内原始码最大值 */
uint16_t ADC_GetWindowMin(void);   /* 本窗口内原始码最小值 */
uint32_t ADC_GetWindowCount(void); /* 本窗口已采集的转换点数 */

/* ---- 单次阻塞读取（仅可在窗口停止后调用：开机侦察 / 串口调试） ---- */
uint16_t ADC_ReadOnceRaw(uint8_t ch);

/* ---- 换算 ---- */
double ADC_ConvertVoltage(uint16_t raw, double r1, double r2);
double ADC_RawToVolts(uint16_t raw, uint8_t ch);
double ADC_ChFullScale(uint8_t ch);

double ADC_Get800V(void);
double ADC_Get600V(void);
double ADC_Get240V(void);
double ADC_Get36V(void);
double ADC_Get5V(void);

#endif
