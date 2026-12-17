/* =====================================================================
 * display.c — 18650 并组模块 OLED 界面 (128x64, SSD1306, 8x8 英文点阵)
 *
 * 页布局 (每页 8 像素高, 每行 16 字符):
 *   Page0 : 反白标题栏        "18650 BOOST MON"
 *   Page1 : 太阳能             [太阳] SOLAR ...... 12.34V
 *   Page2 : 18650 电池         [电池] BAT   3.87V  78%
 *   Page3 : 电池电量条         10 段格栅 + 正极帽
 *   Page4 : 5V 升压            [闪电] BOOST  5.02V [OK]
 *   Page5 : 电流 + 方向        [双向] CUR  +1.25A [IN] / [OUT] / IDLE
 *   Page6 : 双向电流条         中心 0 轴, 向右 IN, 向左 OUT, ±5A 满量程
 *   Page7 : 1px 平滑滚动条     RAW ADC 原始值 (调试/校准用)
 * ===================================================================== */
#include "display.h"
#include "ssd13xx.h"
#include "app.h"

/* ---------------- 8x8 图标 (列位图: 每字节一列, bit0 最上行) ---------------- */
/* 太阳 (太阳能) */
static const unsigned char code ico_sun[8] = {
    0x18, 0x42, 0x3C, 0xFF, 0xFF, 0x3C, 0x42, 0x18
};
/* 电池 (18650) */
static const unsigned char code ico_bat[8] = {
    0x7E, 0x42, 0x42, 0x42, 0x42, 0x7E, 0x3C, 0x00
};
/* 闪电 (升压) */
static const unsigned char code ico_bolt[8] = {
    0x00, 0x00, 0x88, 0x4C, 0x6E, 0x3B, 0x19, 0x08
};
/* 双向箭头 (充/放电电流) */
static const unsigned char code ico_cur[8] = {
    0xE4, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x4E
};

/* ---------------- 滚动条状态 ---------------- */
static int  tick_off = 128;          /* 文字像素偏移, 从屏幕右侧外开始 */
static char xdata tick_msg[96];      /* 滚动文本 (xdata, 放得下~95字符) */
static uint8_t s_ready = 0;          /* 1 = OLED 已探测并初始化成功 */

/* =====================================================================
 * 数字格式化 (不调用 printf / sprintf, 省 Flash)
 * ===================================================================== */

/* 2 位整数 + 2 位小数的电压, 固定 6 字符: "12.34V" / " 5.02V" 四舍五入 */
static void fmt_volt2(char *out, uint16_t mv)
{
    uint16_t c;
    uint8_t whole, frac;

    c = (uint16_t)((mv + 5u) / 10u);         /* 0.01V 单位 */
    if (c > 9999u)
        c = 9999u;
    whole = (uint8_t)(c / 100u);
    frac = (uint8_t)(c % 100u);

    out[0] = (whole >= 10) ? (char)('0' + whole / 10) : ' ';
    out[1] = (char)('0' + whole % 10);
    out[2] = '.';
    out[3] = (char)('0' + frac / 10);
    out[4] = (char)('0' + frac % 10);
    out[5] = 'V';
    out[6] = '\0';
}

/* 电量百分比, 固定 4 字符: " 78%" / "100%" */
static void fmt_pct4(char *out, uint8_t pct)
{
    if (pct > 100)
        pct = 100;
    if (pct >= 100)
    {
        out[0] = '1';
        out[1] = '0';
        out[2] = '0';
        out[3] = '%';
    }
    else
    {
        out[0] = ' ';
        out[1] = (pct >= 10) ? (char)('0' + pct / 10) : ' ';
        out[2] = (char)('0' + pct % 10);
        out[3] = '%';
    }
    out[4] = '\0';
}

/* 带符号电流, 固定 6 字符: "+1.25A" / "-0.42A" / " 0.00A" */
static void fmt_cur(char *out, long ma)
{
    unsigned long a;
    uint16_t ca;
    uint8_t whole, frac;
    char sign;

    if (g_app.cur_dir > 0)
    {
        sign = '+';
        a = (unsigned long)ma;
    }
    else if (g_app.cur_dir < 0)
    {
        sign = '-';
        a = (unsigned long)(-ma);
    }
    else
    {
        sign = ' ';
        a = 0;
    }

    ca = (uint16_t)((a + 5u) / 10u);         /* mA -> 0.01A, 四舍五入 */
    if (ca > 999u)
        ca = 999u;
    whole = (uint8_t)(ca / 100u);
    frac = (uint8_t)(ca % 100u);

    out[0] = sign;
    out[1] = (char)('0' + whole);
    out[2] = '.';
    out[3] = (char)('0' + frac / 10);
    out[4] = (char)('0' + frac % 10);
    out[5] = 'A';
    out[6] = '\0';
}

/* =====================================================================
 * Page3: 18650 电量条 (10 段格栅 + 正极帽)
 * ===================================================================== */
static void Draw_BatBar(uint8_t pct)
{
    uint8_t i, xs, seg, fw;

    if (pct > 100)
        pct = 100;
    SSD13XX_BufClear();

    for (i = 0; i < 10; i++)
    {
        xs = (uint8_t)(3 + i * 12);          /* 每格 11px 宽, 间隔 1px */
        seg = 0;
        if (pct > (uint8_t)(i * 10))
        {
            seg = (uint8_t)(pct - i * 10);
            if (seg > 10)
                seg = 10;
        }

        /* 格子外框: 11 x 6 (行 1..6) */
        SSD13XX_BufRect(xs, (uint8_t)(xs + 10), 1, 1, 1);
        SSD13XX_BufRect(xs, (uint8_t)(xs + 10), 6, 6, 1);
        SSD13XX_BufRect(xs, xs, 1, 6, 1);
        SSD13XX_BufRect((uint8_t)(xs + 10), (uint8_t)(xs + 10), 1, 6, 1);

        /* 内芯 9 x 4 (行 2..5) 按电量比例填充 */
        if (seg)
        {
            fw = (uint8_t)((seg * 9u + 5u) / 10u);
            if (fw)
                SSD13XX_BufRect((uint8_t)(xs + 1), (uint8_t)(xs + fw), 2, 5, 1);
        }
    }

    /* 正极帽 */
    SSD13XX_BufRect(124, 126, 2, 5, 1);
    SSD13XX_FlushPage(3);
}

/* =====================================================================
 * Page6: 双向电流条 (中心 0 轴, ±5A 满量程)
 *   正电流(IN) 向右柱, 负电流(OUT) 向左柱
 * ===================================================================== */
static void Draw_CurBar(long ma, signed char dir)
{
    uint8_t x, len;
    long m;
    unsigned long mag;

    m = (ma >= 0) ? ma : -ma;
    if (m > (long)CFG_ACS_RANGE_MA)
        m = (long)CFG_ACS_RANGE_MA;
    mag = (unsigned long)m;
    len = (uint8_t)((mag * 55UL + (CFG_ACS_RANGE_MA / 2UL)) / CFG_ACS_RANGE_MA);
    if (len > 55)
        len = 55;

    SSD13XX_BufClear();

    /* 零位虚线基线 (行 4) */
    for (x = 9; x <= 119; x += 4)
        SSD13XX_BufPixel(x, 4, 1);

    /* 顶部刻度: -5A / -2.5A / 0 / +2.5A / +5A */
    SSD13XX_BufRect(9, 9, 0, 1, 1);
    SSD13XX_BufRect(36, 36, 0, 1, 1);
    SSD13XX_BufRect(64, 64, 0, 1, 1);
    SSD13XX_BufRect(92, 92, 0, 1, 1);
    SSD13XX_BufRect(119, 119, 0, 1, 1);

    /* 电流柱: 行 2..6, 右 = IN(+) 左 = OUT(-) */
    if (len)
    {
        if (dir > 0)
            SSD13XX_BufRect(65, (uint8_t)(65 + len - 1), 2, 6, 1);
        else if (dir < 0)
            SSD13XX_BufRect((uint8_t)(64 - len), 63, 2, 6, 1);
    }

    /* 中心 0 轴 */
    SSD13XX_BufRect(64, 64, 0, 7, 1);
    SSD13XX_FlushPage(6);
}

/* =====================================================================
 * Page7: 底部滚动信息条 (原始 ADC 值)
 * ===================================================================== */
static uint8_t s_pos;

static void msg_ch(char c)
{
    if (s_pos < (uint8_t)(sizeof(tick_msg) - 1))
        tick_msg[s_pos++] = c;
}

static void msg_str(const char *s)
{
    while (*s)
        msg_ch(*s++);
}

/* 右对齐无符号数, 不足 width 位补空格 (最多 4 位) */
static void msg_uint(uint16_t v, uint8_t width)
{
    char buf[5];
    uint8_t i;

    i = width;
    do
    {
        i--;
        buf[i] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (i > 0 && v != 0);
    while (i > 0)
    {
        i--;
        buf[i] = ' ';
    }
    for (i = 0; i < width; i++)
        msg_ch(buf[i]);
}

static uint16_t s_tick_px_len;

static void build_ticker(void)
{
    s_pos = 0;
    if (g_app.adc_err)
    {
        msg_str("  ADC TIMEOUT!  CHECK ADCTIM / EAXFR (P_SW2.7)  ");
    }
    else
    {
        msg_str("  RAW ADC  S:");
        msg_uint(g_app.solar_raw, 4);
        msg_str("  B:");
        msg_uint(g_app.bat_raw, 4);
        msg_str("  V:");
        msg_uint(g_app.boost_raw, 4);
        msg_str("  I:");
        msg_uint(g_app.cur_raw, 4);
        msg_str("  Z:");
        msg_uint(CFG_ACS_ZERO_RAW, 4);
        msg_str("  |  ACS712-05B  |  18650 BOOST MON  ");
    }
    tick_msg[s_pos] = '\0';
    s_tick_px_len = (uint16_t)((uint16_t)s_pos * 8u);
}

/* =====================================================================
 * 对外接口
 * ===================================================================== */
uint8_t Display_Init(void)
{
    s_ready = 0;
    if (!SSD13XX_Init())
        return 0;                       /* 总线上无应答: 主循环会周期重试 */

    /* Page0 静态标题栏: 整页反白 + 黑字标题 */
    SSD13XX_BufSetAll(0xFF);
    SSD13XX_BufStringInv(4, "18650 BOOST MON");
    SSD13XX_FlushPage(0);

    tick_off = SSD13XX_WIDTH;
    s_tick_px_len = 0;
    s_ready = 1;
    return 1;
}

uint8_t Display_Ready(void)
{
    return s_ready;
}

void Display_Update(void)
{
    char s[8];
    uint8_t i;

    if (!s_ready)
        return;

    /* ---------------- Page1: 太阳能输入 ---------------- */
    SSD13XX_BufClear();
    SSD13XX_BufBitmap(0, ico_sun, 8);
    SSD13XX_BufString(10, "SOLAR");
    fmt_volt2(s, g_app.solar_mv);
    SSD13XX_BufString(80, s);                       /* 6 字符右对齐到 128 */
    for (i = 54; i <= 76; i += 3)                   /* 点状引导线 */
        SSD13XX_BufPixel(i, 6, 1);
    SSD13XX_FlushPage(1);

    /* ---------------- Page2: 18650 电压 / 电量 ---------------- */
    SSD13XX_BufClear();
    SSD13XX_BufBitmap(0, ico_bat, 8);
    SSD13XX_BufString(10, "BAT");
    fmt_volt2(s, g_app.bat_mv);
    SSD13XX_BufString(40, s);                       /* " 3.87V" */
    fmt_pct4(s, g_app.bat_pct);
    SSD13XX_BufString(96, s);                       /* " 78%" / "100%" */
    SSD13XX_FlushPage(2);

    /* ---------------- Page3: 电量条 ---------------- */
    Draw_BatBar(g_app.bat_pct);

    /* ---------------- Page4: 5V 升压 ---------------- */
    SSD13XX_BufClear();
    SSD13XX_BufBitmap(0, ico_bolt, 8);
    SSD13XX_BufString(10, "BOOST");
    fmt_volt2(s, g_app.boost_mv);
    SSD13XX_BufString(52, s);                       /* " 5.02V" */
#if CFG_DEBUG_UART
    /* 调试串口模式: P3.1 已改作 UART TXD, 升压 ADC 暂停, 徽标显示 N/A */
    SSD13XX_BufRect(104, 127, 0, 7, 1);
    SSD13XX_BufStringInv(104, "N/A");
#else
    {
        const char *st;
        if (g_app.boost_mv < CFG_BOOST_OK_LO_MV)
            st = "LO";
        else if (g_app.boost_mv > CFG_BOOST_OK_HI_MV)
            st = "HI";
        else
            st = "OK";
        SSD13XX_BufRect(104, 127, 0, 7, 1);         /* 反白徽标 */
        SSD13XX_BufStringInv(108, st);
    }
#endif
    SSD13XX_FlushPage(4);

    /* ---------------- Page5: 电流 + 方向 ---------------- */
    SSD13XX_BufClear();
    SSD13XX_BufBitmap(0, ico_cur, 8);
    SSD13XX_BufString(10, "CUR");
    fmt_cur(s, g_app.cur_ma);
    SSD13XX_BufString(40, s);                       /* "+1.25A" */
#if CFG_DEBUG_UART
    /* 调试串口模式: P3.0 已改作 UART RXD, 电流 ADC 暂停 */
    SSD13XX_BufString(96, " DBG");
#else
    if (g_app.cur_dir > 0)
    {
        SSD13XX_BufRect(96, 127, 0, 7, 1);          /* 反白徽标: IN (流入/充电) */
        SSD13XX_BufStringInv(96, " IN ");
    }
    else if (g_app.cur_dir < 0)
    {
        SSD13XX_BufRect(96, 127, 0, 7, 1);          /* 反白徽标: OUT (流出/放电) */
        SSD13XX_BufStringInv(96, " OUT");
    }
    else
    {
        SSD13XX_BufString(96, "IDLE");
    }
#endif
    SSD13XX_FlushPage(5);

    /* ---------------- Page6: 双向电流条 ---------------- */
    Draw_CurBar(g_app.cur_ma, g_app.cur_dir);
}

void Display_TickerStep(void)
{
    if (!s_ready)
        return;

    build_ticker();
    tick_off--;
    if (tick_off < -(int)s_tick_px_len)
        tick_off = SSD13XX_WIDTH;
    SSD13XX_BufTicker(tick_off, tick_msg);
    SSD13XX_FlushPage(7);
}
