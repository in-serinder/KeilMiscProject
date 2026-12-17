/* =====================================================================
 * app.c — ADC 采样 + 工程量换算
 * ===================================================================== */
#include "app.h"
#include "adc.h"

AppData g_app;

/* 18650 单节锂电 电压->电量 曲线 (单位 mV / %), 线性插值 */
static const uint16_t code bat_tab_v[12] = {
    3000, 3300, 3500, 3650, 3700, 3750, 3800, 3870, 3950, 4000, 4100, 4200
};
static const uint8_t code bat_tab_p[12] = {
    0, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100
};

uint8_t App_BatPercent(uint16_t mv)
{
    uint8_t i;

    if (mv >= bat_tab_v[11])
        return 100;
    if (mv <= bat_tab_v[0])
        return 0;

    for (i = 1; i < 12; i++)
    {
        if (mv <= bat_tab_v[i])
        {
            /* p0 + (mv-v0)*(p1-p0)/(v1-v0), 最大 1000*10 不溢出 uint16 */
            return (uint8_t)(bat_tab_p[i - 1] +
                             ((uint16_t)(mv - bat_tab_v[i - 1]) *
                              (uint16_t)(bat_tab_p[i] - bat_tab_p[i - 1])) /
                                 (uint16_t)(bat_tab_v[i] - bat_tab_v[i - 1]));
        }
    }
    return 100;
}

static long s_cur_dir;          /* 上次电流方向 (-1/0/+1), 用于回差防抖 */

/* ---- 太阳能 / 18650 慢速平均窗口 (5~10s, 抑制末位跳字) ----
 * App_Measure 约每 250ms 调用一次: 每次采一个 8 样本均值累加进窗口,
 * 满 CFG_SLOW_AVG_TICKS 次 (24 次 ≈ 6s) 才计算并发布新的电压/电量。
 * 窗口中间显示值保持不变 -> 屏上电压/电量稳定不闪。 */
static uint16_t s_solar_sum;
static uint16_t s_bat_sum;
static uint8_t  s_slow_cnt;

/* 读一路 ADC 平均; 转换超时记错误标志并归 0 (OLED 照常刷新, 不会卡死) */
static uint16_t read_adc(uint8_t ch)
{
    uint16_t v = Adc_ReadAvg(ch, CFG_SAMPLE_TIMES);

    if (v == ADC_TIMEOUT)
    {
        g_app.adc_err = 1;
        return 0;
    }
    return v;
}

void App_Init(void)
{
    uint8_t i;

    Adc_Init();
    s_cur_dir = 0;
    s_solar_sum = 0;
    s_bat_sum = 0;
    s_slow_cnt = 0;

    /* 上电连采满一个窗口, 立即得到稳定的首帧平均值 (不会先显示 6s 的 0) */
    for (i = 0; i < CFG_SLOW_AVG_TICKS; i++)
    {
        App_Measure();
    }
}

void App_Measure(void)
{
    uint16_t raw;

    g_app.adc_err = 0;

    /* ---- 1/2. 太阳能 (P3.3/ADC3) 与 18650 (P3.2/ADC2): 先累加到慢速窗口 ---- */
    raw = read_adc(ADC_CH_SOLAR);
    s_solar_sum += raw;
    raw = read_adc(ADC_CH_BATTERY);
    s_bat_sum += raw;
    s_slow_cnt++;

    if (s_slow_cnt >= CFG_SLOW_AVG_TICKS)
    {
        uint16_t sraw;
        uint16_t braw;

        sraw = (uint16_t)((s_solar_sum + (s_slow_cnt >> 1)) / s_slow_cnt);
        braw = (uint16_t)((s_bat_sum + (s_slow_cnt >> 1)) / s_slow_cnt);
        s_solar_sum = 0;
        s_bat_sum = 0;
        s_slow_cnt = 0;

        g_app.solar_raw = sraw;
        g_app.solar_mv = (uint16_t)(((uint32_t)sraw * CFG_VREF_MV *
                                     (CFG_SOLAR_R1 + CFG_SOLAR_R2)) /
                                    (1023UL * CFG_SOLAR_R2));

        g_app.bat_raw = braw;
        g_app.bat_mv = (uint16_t)(((uint32_t)braw * CFG_VREF_MV) / 1023UL);
        g_app.bat_pct = App_BatPercent(g_app.bat_mv);
    }

#if CFG_DEBUG_UART
    /* ---- 调试串口模式: P3.0/P3.1 已改作 UART1, 这两路 ADC 关闭, 显示 0 ---- */
    g_app.boost_raw = 0;
    g_app.boost_mv = 0;
    g_app.cur_raw = 0;
    g_app.cur_ma = 0;
    g_app.cur_dir = 0;
    s_cur_dir = 0;
#else
    {
        long mv10;
        long ma;
        long mag;

        /* ---- 3. 5V 升压输出 (P3.1 / ADC1), 分压 5.1k:10k ---- */
        raw = read_adc(ADC_CH_BOOST);
        g_app.boost_raw = raw;
        g_app.boost_mv = (uint16_t)(((uint32_t)raw * CFG_VREF_MV *
                                     (CFG_BOOST_R1_X10 + CFG_BOOST_R2 * 10UL)) /
                                    (1023UL * CFG_BOOST_R2 * 10UL));

        /* ---- 4. ACS712 电流 (P3.0 / ADC0), 双向 ±5A ---- */
        raw = read_adc(ADC_CH_CURRENT);
        g_app.cur_raw = raw;

        /* 先算到 0.1mV 单位: (raw - zero) * VREF * 10 / 1023
         * 最大 511*5000*10/1023 = 24975, 再 /185 得 mA, 中间值不溢出 32 位 */
        mv10 = ((long)raw - (long)CFG_ACS_ZERO_RAW) * (long)CFG_VREF_MV * 10L / 1023L;
        ma = mv10 * 100L / (long)CFG_ACS_MV_PER_A;

#if (CFG_CUR_POS_IS_IN == 0)
        ma = -ma;
#endif

        /* 方向判定带 15mA 回差: 防止零点附近 IN/OUT/IDLE 跳动 */
        mag = (ma >= 0) ? ma : -ma;
        if (mag < (long)CFG_CUR_DEADBAND_MA)
        {
            s_cur_dir = 0;
        }
        else if (mag > (long)(CFG_CUR_DEADBAND_MA + 15))
        {
            s_cur_dir = (ma > 0) ? 1 : -1;
        }

        g_app.cur_dir = (signed char)s_cur_dir;
        g_app.cur_ma = (s_cur_dir == 0) ? 0L : ma;      /* 空载时显示 0.00A */
    }
#endif
}
