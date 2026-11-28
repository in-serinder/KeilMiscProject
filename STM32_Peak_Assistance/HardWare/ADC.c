#include "ADC.h"

/* ==================================================================
 * 采集核心状态
 * ------------------------------------------------------------------
 * s_buf 由 DMA 循环写入，半区各 512 点；
 * s_max / s_min / s_cnt 在 DMA 中断里归并，窗口结束时由主循环读取。
 * 都是 16/32 位单次访问，读写天然原子，无需临界区。
 * ================================================================== */
static volatile uint16_t s_buf[ADC_BUF_LEN];
static volatile uint16_t s_max;
static volatile uint16_t s_min;
static volatile uint32_t s_cnt;

/* 分压电阻表，下标 = ADC 通道号 */
static const double s_r1[5] = {5100.0, 100000.0, 750000.0, 1800000.0, 2400000.0};
static const double s_r2[5] = {10000.0, 10000.0, 10000.0, 10000.0, 10000.0};

/* ==================================================================
 * 初始化
 * ================================================================== */
void VoltageADC_Init(void) {
  GPIO_InitTypeDef GPIO_InitStructure;
  ADC_InitTypeDef ADC_InitStructure;
  DMA_InitTypeDef DMA_InitStructure;
  NVIC_InitTypeDef NVIC_InitStructure;

  RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_ADC1, ENABLE);
  RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);

  GPIO_InitStructure.GPIO_Pin =
      GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2 | GPIO_Pin_3 | GPIO_Pin_4;
  GPIO_InitStructure.GPIO_Mode = GPIO_Mode_AIN;
  GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(GPIOA, &GPIO_InitStructure);

  RCC_ADCCLKConfig(RCC_PCLK2_Div6); /* 72MHz / 6 = 12MHz，F103 上限 14MHz */

  /* ---------------- DMA1 通道1 <== ADC1->DR ---------------- */
  DMA_DeInit(DMA1_Channel1);
  DMA_InitStructure.DMA_PeripheralBaseAddr = (uint32_t)&ADC1->DR;
  DMA_InitStructure.DMA_MemoryBaseAddr = (uint32_t)s_buf;
  DMA_InitStructure.DMA_DIR = DMA_DIR_PeripheralSRC;
  DMA_InitStructure.DMA_BufferSize = ADC_BUF_LEN;
  DMA_InitStructure.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
  DMA_InitStructure.DMA_MemoryInc = DMA_MemoryInc_Enable;
  DMA_InitStructure.DMA_PeripheralDataSize = DMA_PeripheralDataSize_HalfWord;
  DMA_InitStructure.DMA_MemoryDataSize = DMA_MemoryDataSize_HalfWord;
  DMA_InitStructure.DMA_Mode = DMA_Mode_Circular;
  DMA_InitStructure.DMA_Priority = DMA_Priority_High;
  DMA_InitStructure.DMA_M2M = DMA_M2M_Disable;
  DMA_Init(DMA1_Channel1, &DMA_InitStructure);

  /* ---------------- ADC1：单通道 + 连续转换 ---------------- */
  ADC_DeInit(ADC1);
  ADC_InitStructure.ADC_Mode = ADC_Mode_Independent;
  ADC_InitStructure.ADC_ScanConvMode = DISABLE;
  ADC_InitStructure.ADC_ContinuousConvMode = ENABLE; /* 关键：硬件自由运行 */
  ADC_InitStructure.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
  ADC_InitStructure.ADC_DataAlign = ADC_DataAlign_Right;
  ADC_InitStructure.ADC_NbrOfChannel = 1;
  ADC_Init(ADC1, &ADC_InitStructure);

  ADC_RegularChannelConfig(ADC1, ADC_600V_CH, 1, ADC_SAMPLE_TIME);
  ADC_DMACmd(ADC1, ENABLE);
  ADC_Cmd(ADC1, ENABLE);

  ADC_ResetCalibration(ADC1);
  while (ADC_GetResetCalibrationStatus(ADC1))
    ;
  ADC_StartCalibration(ADC1);
  while (ADC_GetCalibrationStatus(ADC1))
    ;

  /* ---------------- DMA 中断 ---------------- */
  NVIC_InitStructure.NVIC_IRQChannel = DMA1_Channel1_IRQn;
  NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
  NVIC_InitStructure.NVIC_IRQChannelSubPriority = 0;
  NVIC_InitStructure.NVIC_IRQChannelCmd = ENABLE;
  NVIC_Init(&NVIC_InitStructure);

  s_max = 0;
  s_min = 0xFFFF;
  s_cnt = 0;
}

/* ==================================================================
 * 窗口控制
 * ================================================================== */

/**
 * @brief 在新的 ADC 通道上开始一个连续采集窗口
 *
 * 注意：连续模式下清 SWSTART 并不能停止转换，必须先关 ADON，
 * 因此这里走「关 ADON → 换通道 → 开 ADON → 重新校准 → 启动」的
 * 完整流程。关 ADON 会丢掉校准值，所以每次都要重新校准（约 14us）。
 */
void ADC_StartWindow(uint8_t ch) {
  DMA_Cmd(DMA1_Channel1, DISABLE);
  DMA_ITConfig(DMA1_Channel1, DMA_IT_HT | DMA_IT_TC, DISABLE);

  ADC_Cmd(ADC1, DISABLE);
  ADC_RegularChannelConfig(ADC1, ch, 1, ADC_SAMPLE_TIME);
  ADC_Cmd(ADC1, ENABLE);

  ADC_ResetCalibration(ADC1);
  while (ADC_GetResetCalibrationStatus(ADC1))
    ;
  ADC_StartCalibration(ADC1);
  while (ADC_GetCalibrationStatus(ADC1))
    ;

  /* 统计量清零必须放在启动 DMA 之前，否则会把上一窗口的残值算进来 */
  s_max = 0;
  s_min = 0xFFFF;
  s_cnt = 0;

  DMA_ClearFlag(DMA1_FLAG_GL1);
  DMA_SetCurrDataCounter(DMA1_Channel1, ADC_BUF_LEN);
  DMA_ITConfig(DMA1_Channel1, DMA_IT_HT | DMA_IT_TC, ENABLE);
  DMA_Cmd(DMA1_Channel1, ENABLE);

  ADC_SoftwareStartConvCmd(ADC1, ENABLE);
}

/**
 * @brief 结束采集窗口
 */
void ADC_StopWindow(void) {
  ADC_SoftwareStartConvCmd(ADC1, DISABLE);
  ADC_Cmd(ADC1, DISABLE); /* 连续模式只有关 ADON 才停得下来 */
  DMA_ITConfig(DMA1_Channel1, DMA_IT_HT | DMA_IT_TC, DISABLE);
  DMA_Cmd(DMA1_Channel1, DISABLE);

  /* 清掉残留标志与 NVIC 挂起位，避免窗口结束后再触发一次归并
     （重复归并对 min/max 无害，但会污染 s_cnt 统计） */
  DMA_ClearFlag(DMA1_FLAG_GL1);
  NVIC_ClearPendingIRQ(DMA1_Channel1_IRQn);
}

uint16_t ADC_GetWindowMax(void) { return s_max; }
uint16_t ADC_GetWindowMin(void) { return s_min; }
uint32_t ADC_GetWindowCount(void) { return s_cnt; }

/* ==================================================================
 * DMA 半满 / 全满中断：512 点归并
 * ------------------------------------------------------------------
 * 512 点 × 461kSPS ≈ 1.11 ms 来一次，中断内耗时约 40us，占用率 <5%。
 * ================================================================== */
void DMA1_Channel1_IRQHandler(void) {
  const uint16_t *p;
  uint16_t n, i, v, mx, mn;

  if (DMA_GetITStatus(DMA1_IT_HT1) != RESET) {
    DMA_ClearITPendingBit(DMA1_IT_HT1);
    p = (const uint16_t *)&s_buf[0];
  } else if (DMA_GetITStatus(DMA1_IT_TC1) != RESET) {
    DMA_ClearITPendingBit(DMA1_IT_TC1);
    p = (const uint16_t *)&s_buf[ADC_BUF_LEN / 2];
  } else {
    return;
  }

  n = ADC_BUF_LEN / 2;
  mx = 0;
  mn = 0xFFFF;

  for (i = 0; i < n; i++) {
    v = p[i];
    if (v > mx) {
      mx = v;
    }
    if (v < mn) {
      mn = v;
    }
  }

  if (mx > s_max) {
    s_max = mx;
  }
  if (mn < s_min) {
    s_min = mn;
  }
  s_cnt += n;
}

/* ==================================================================
 * 单次阻塞读取（仅可在窗口停止后调用）
 * ================================================================== */
uint16_t ADC_ReadOnceRaw(uint8_t ch) {
  uint16_t v;

  DMA_ITConfig(DMA1_Channel1, DMA_IT_HT | DMA_IT_TC, DISABLE);
  DMA_Cmd(DMA1_Channel1, DISABLE);

  ADC_Cmd(ADC1, DISABLE);
  ADC_RegularChannelConfig(ADC1, ch, 1, ADC_SAMPLE_TIME);
  ADC_Cmd(ADC1, ENABLE);

  ADC_ResetCalibration(ADC1);
  while (ADC_GetResetCalibrationStatus(ADC1))
    ;
  ADC_StartCalibration(ADC1);
  while (ADC_GetCalibrationStatus(ADC1))
    ;

  ADC_SoftwareStartConvCmd(ADC1, ENABLE);
  while (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET)
    ;
  v = ADC_GetConversionValue(ADC1);

  ADC_Cmd(ADC1, DISABLE);
  return v;
}

/* ==================================================================
 * 换算
 * ================================================================== */
double ADC_ConvertVoltage(uint16_t raw, double r1, double r2) {
  // V_adc = raw / 4095 * 3.3V
  // V_actual = V_adc * (R1 + R2) / R2
  double v_adc = (double)raw * ADC_VREF / ADC_MAX_VALUE;
  return v_adc * (r1 + r2) / r2;
}

/** 原始码 → 实际电压（按通道号自动取分压比） */
double ADC_RawToVolts(uint16_t raw, uint8_t ch) {
  if (ch > 4) {
    return 0.0;
  }
  return ADC_ConvertVoltage(raw, s_r1[ch], s_r2[ch]);
}

/** 该通道在 3.3V 满量程时对应的实际输入电压 */
double ADC_ChFullScale(uint8_t ch) {
  if (ch > 4) {
    return 0.0;
  }
  return ADC_VREF * (s_r1[ch] + s_r2[ch]) / s_r2[ch];
}

double ADC_Get800V(void) {
  return ADC_RawToVolts(ADC_ReadOnceRaw(ADC_800V_CH), ADC_800V_CH) -
         ADC_800V_OFFSET;
}

double ADC_Get600V(void) {
  return ADC_RawToVolts(ADC_ReadOnceRaw(ADC_600V_CH), ADC_600V_CH);
}

double ADC_Get240V(void) {
  return ADC_RawToVolts(ADC_ReadOnceRaw(ADC_240V_CH), ADC_240V_CH);
}

double ADC_Get36V(void) {
  return ADC_RawToVolts(ADC_ReadOnceRaw(ADC_36V_CH), ADC_36V_CH);
}

double ADC_Get5V(void) {
  return ADC_RawToVolts(ADC_ReadOnceRaw(ADC_5V_CH), ADC_5V_CH);
}
