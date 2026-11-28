/**
 * @file    main.c
 * @brief   自动量程峰值辅助仪 —— 1 s 全窗口连续采集
 *
 * 与原版的核心区别：
 *   原版：每秒抽 20 个点，每点又是 16 次转换的平均，剩余 950ms 在 Delay
 *        → 等效 20 SPS，占空比 0.46%，测不到峰值
 *   现版：ADC 连续转换 + DMA 循环搬运，硬件自由运行整 1 s，
 *        DMA 半满/全满中断里对 512 点做 min/max 归并
 *        → 1 s 内约 46 万个转换点全部参与比较，无空窗
 *
 * 工作流（每个窗口）：
 *   ADC_StartWindow(当前挡位) → 连续采集 1 s（期间每 200ms 刷新一次运行峰值）
 *   → ADC_StopWindow → 取 raw 最大值/最小值 → 换算 → 显示 → 量程决策 → 换挡
 *
 * 量程决策只看本窗口的实测峰值，不再需要 800V 侦察通道参与：
 *   - 饱和（raw >= SAT_RAW）        → 立即升挡，并放弃本窗口提前重采
 *   - peak < 0.50 × 低一挡满量程    → 立即降挡（把握很大）
 *   - peak < 0.85 × 低一挡满量程    → 连续 2 个窗口确认后降挡
 *   - 换挡后锁定 2 个窗口，避免临界来回跳
 * 换挡只发生在窗口边界，保证 peak / valley 来自同一个分压比。
 */
#include "ADC.h"
#include "Channel_Ctl.h"
#include "Delay.h"
#include "Display.h"
#include "LED.h"
#include "MAX7219.h"
#include "TM1637.h"
#include "UART.h"
#include "stm32f10x.h"

/* ==================================================================
 * 配置
 * ================================================================== */

/** 挡位数量：0=5V 1=36V 2=250V 3=600V */
#define RANGE_NUM 4

/** 测量窗口长度（ms）——"1s 内最高/最低电压"的定义长度 */
#define WINDOW_MS 1000

/** 窗口内分成几段刷新显示（段数 × 段长 = 窗口长度） */
#define WINDOW_SLICES 5
#define SLICE_MS (WINDOW_MS / WINDOW_SLICES)

/** TIM3 计数单位是 100us，换算成 tick */
#define WINDOW_TICKS (WINDOW_MS * 10)
#define SLICE_TICKS (SLICE_MS * 10)

/** 原始码 >= 此值视为该挡位饱和 */
#define SAT_RAW 4088

/** 降挡门限系数（相对低一挡的满量程） */
#define DOWN_FACTOR 0.85      /**< 常规降挡：peak < 0.85 × 低挡满量程 */
#define DOWN_FAST_FACTOR 0.50 /**< 大幅降挡：peak < 0.50 × 低挡满量程，不必等消抖 */
#define DEBOUNCE_WINDOWS 2    /**< 常规降挡需要连续确认的窗口数 */
#define LOCK_WINDOWS 2        /**< 换挡后锁定的窗口数 */

/** 开机执行 3.5 秒数码管自检（不需要就改成 0） */
#define BOOT_SELFTEST 1

/* ==================================================================
 * 挡位表
 * ================================================================== */

/** 面板显示用的标称电压 */
static const uint16_t kLabel[RANGE_NUM] = {5, 36, 250, 600};

/** 每个挡位对应的 ADC 通道 */
static const uint8_t kAdcCh[RANGE_NUM] = {ADC_5V_CH, ADC_36V_CH, ADC_240V_CH,
                                          ADC_600V_CH};

/** 每个挡位的实际满量程电压（由分压比算出，运行时填充） */
static double kFullScale[RANGE_NUM];

/* ==================================================================
 * 工具函数
 * ================================================================== */

/**
 * @brief 按电压粗判挡位（仅用于开机侦察）
 */
static uint8_t RangeFromVolts(double v) {
  if (v < 4.2) {
    return 0;
  }
  if (v < 30.0) {
    return 1;
  }
  if (v < 200.0) {
    return 2;
  }
  return 3;
}

/**
 * @brief 用当前窗口的运行值刷新显示（窗口进行中调用）
 */
static void ShowLive(uint8_t code) {
  uint16_t rmax, rmin;

  if (ADC_GetWindowCount() == 0) {
    return;
  }
  rmax = ADC_GetWindowMax();
  rmin = ADC_GetWindowMin();

  Display_PeakVoltage(ADC_RawToVolts(rmax, kAdcCh[code]),
                      ADC_RawToVolts(rmin, kAdcCh[code]));
  Display_Channel(kLabel[code]);
}

/**
 * @brief 换挡 + MAX7219 配置看护
 *
 * 继电器线圈动作的瞬间反电动势会拉低 5V，MAX7219 容易因此 POR 回到
 * shutdown —— 表现为整屏熄灭而 TM1637（另一颗芯片）照常显示。
 * 所以每次换挡后立刻重写一次配置寄存器（只写寄存器不动显存，无闪烁）。
 * 旧版靠 main 里"每 5 秒 MAX7219_ReInit()"兜底，重写主循环时被删掉了，
 * 一熄灭就再也回不来，这就是现在 MAX7219 不显示的根因。
 */
static void RangeApply(uint8_t code) {
  ChannelApplyCode(code);
  MAX7219_ReInit();
}

/* ==================================================================
 * 主函数
 * ================================================================== */
int main(void) {
  uint8_t code;         /* 当前挡位编码 */
  uint8_t i;            /* 循环变量 */
  uint8_t aborted;      /* 本窗口是否因饱和提前放弃 */
  uint8_t saturated;    /* 本窗口是否饱和 */
  uint8_t dn_cnt = 0;   /* 降挡消抖计数 */
  uint8_t lock = 0;     /* 换挡锁定计数 */

  uint16_t rmax, rmin;
  uint16_t t_start, t_slice;
  uint32_t n;
  double peak, valley, scout;

  /* ==============================================================
   * Step 1: 硬件初始化
   * ============================================================== */
  UART_Init();
  UART_SendString("\r\n==== Peak Assistant: 1s continuous capture ====\r\n");

  LED_Init();
  Display_Init();    /* 内部调用 MAX7219_Init + TM1637_Init */
  ChannelSet_Init(); /* 默认所有继电器 NC → 600V 挡位 */
  VoltageADC_Init();
  Tick_Init(); /* TIM3 10kHz，用于精确的 1s 窗口计时 */

  for (i = 0; i < RANGE_NUM; i++) {
    kFullScale[i] = ADC_ChFullScale(kAdcCh[i]);
  }

  /* ==============================================================
   * Step 2: 开机侦察
   * --------------------------------------------------------------
   * 800V 通道串了 2.4M，任何挡位下都安全，可以直接用它测。
   * 这里开一个 40ms 的连续窗口取峰值（覆盖 50Hz 两个周期），
   * 而不是单点读取，避免开机时正好落在交流过零点上。
   * ============================================================== */
  ADC_StartWindow(ADC_800V_CH);
  Delay_ms(40);
  ADC_StopWindow();

  n = ADC_GetWindowCount();
  scout = ADC_RawToVolts(ADC_GetWindowMax(), ADC_800V_CH);
  if (n < 1000) {
    /* DMA 通路没跑起来：宁可停在最安全的挡位并报警 */
    UART_Printf("[FATAL] DMA count=%lu, ADC path dead\r\n", n);
    code = RANGE_NUM - 1;
  } else {
    code = RangeFromVolts(scout);
  }

  RangeApply(code);
  UART_Printf("[BOOT] scout=%.2fV n=%lu -> %uV (FS %.1fV)\r\n", scout, n,
              kLabel[code], kFullScale[code]);

#if BOOT_SELFTEST
  Display_QuickSelfTest(kLabel[code]);
#endif
  Display_Channel(kLabel[code]);

  /* ==============================================================
   * Step 3: 主循环，每个窗口 ≈ 1 s
   * ============================================================== */
  while (1) {
    aborted = 0;

    ADC_StartWindow(kAdcCh[code]);
    t_start = Tick_10kHz();
    t_slice = t_start;

    /* ---- 采集窗口：硬件自由跑，主循环只做饱和监测和显示刷新 ----
     * 窗口长度由 TIM3 计时，和显示刷新耗时完全解耦，
     * 永远是 1.000 s（旧版靠 Delay_ms 累加，会被显示/打印拖长） */
    while (!Tick_Elapsed(t_start, WINDOW_TICKS)) {

      /* 提前发现饱和：不用跑完整个窗口，立刻升挡重采 */
      if (ADC_GetWindowMax() >= SAT_RAW && code < RANGE_NUM - 1) {
        aborted = 1;
        break;
      }

      if (Tick_Elapsed(t_slice, SLICE_TICKS)) {
        t_slice += SLICE_TICKS;
        ShowLive(code);
      }
    }

    ADC_StopWindow();

    /* 兜底自愈：每窗口重写一次 MAX7219 配置寄存器（约 1ms，不碰显存不闪烁）。
     * 即使被工频/继电器干扰打成 shutdown，最多 1 秒就能自己亮回来。 */
    MAX7219_ReInit();

    /* 窗口结束提示：绿灯短闪，表示"这一秒采完了" */
    LED_GREEN_On();
    Delay_ms(10);
    LED_GREEN_Off();

    if (aborted) {
      code++;
      RangeApply(code);
      dn_cnt = 0;
      lock = LOCK_WINDOWS;
      UART_Printf("[SAT_UP] -> %uV\r\n", kLabel[code]);
      continue;
    }

    /* ---- 窗口结束：取极值 ---- */
    rmax = ADC_GetWindowMax();
    rmin = ADC_GetWindowMin();
    n = ADC_GetWindowCount();

    if (n == 0) {
      /* 采集异常：重开窗口，别把 0/65535 当结果用 */
      UART_SendString("[ERR] empty window\r\n");
      continue;
    }

    peak = ADC_RawToVolts(rmax, kAdcCh[code]);
    valley = ADC_RawToVolts(rmin, kAdcCh[code]);
    saturated = (rmax >= SAT_RAW);

    if (saturated) {
      Display_OverRange(); /* 顶挡仍饱和：超量程 */
    } else {
      Display_PeakVoltage(peak, valley);
    }
    Display_Channel(kLabel[code]);

    UART_Printf("[WIN] %uV peak=%.3f min=%.3f n=%lu%s\r\n", kLabel[code], peak,
                valley, n, saturated ? " OVER" : "");

    /* ---- 量程决策（只在窗口边界做） ---- */
    if (lock > 0) {
      lock--;
    }

    if (saturated) {
      /* 已经顶到最高挡就保持，显示 OL */
      if (code < RANGE_NUM - 1) {
        code++;
        RangeApply(code);
        UART_Printf("[UP] sat -> %uV\r\n", kLabel[code]);
      }
      dn_cnt = 0;
      lock = LOCK_WINDOWS;
    } else if (code > 0 && peak < DOWN_FAST_FACTOR * kFullScale[code - 1]) {
      code--;
      RangeApply(code);
      dn_cnt = 0;
      lock = LOCK_WINDOWS;
      UART_Printf("[DOWN] fast -> %uV\r\n", kLabel[code]);
    } else if (code > 0 && peak < DOWN_FACTOR * kFullScale[code - 1]) {
      if (lock == 0) {
        if (++dn_cnt >= DEBOUNCE_WINDOWS) {
          code--;
          RangeApply(code);
          dn_cnt = 0;
          lock = LOCK_WINDOWS;
          UART_Printf("[DOWN] -> %uV\r\n", kLabel[code]);
        }
      } else {
        dn_cnt = 0;
      }
    } else {
      dn_cnt = 0;
    }
  }
}
