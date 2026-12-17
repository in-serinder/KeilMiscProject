/* =====================================================================
 * main.c — 18650 并组模块 ADC 采集 + OLED 显示
 *
 * MCU : STC8G1K08A (1T, 22.1184MHz 内部 IRC, 8K Flash / 256B idata / 1K xdata)
 *
 * 引脚分配:
 *   P3.0 : ADC0 ACS712ELCTR-05B-T 电流 (正式模式)
 *          RXD 调试串口 UART1      (CFG_DEBUG_UART=1, 当前默认)
 *   P3.1 : ADC1 5V 升压分压 R1=5.1k / R2=10k (正式模式)
 *          TXD 调试串口 UART1      (CFG_DEBUG_UART=1, 当前默认)
 *   P3.2 / ADC2 : 18650 电池 ADC (直接接入)                      -> V = Vadc
 *   P3.3 / ADC3 : 太阳能 PT 输入分压 (R1=82k 上臂, R2=10k 下臂) -> V = Vadc*9.2
 *   P5.4 / P5.5 : OLED 硬件 I2C (P_SW2.I2C_S = 01: SCL=P5.4, SDA=P5.5)
 *
 * 调试模式 (CFG_DEBUG_UART=1, USER/config.h):
 *   P3.0/P3.1 改作 UART1 115200 8N1; ACS712/5V 升压两路 ADC 暂时关闭;
 *   串口输出寄存器回读 / P5.4-P5.5 驱动测试 / I2C_S 四组扫描 / OLED 初始化结果 /
 *   ADC 回读 / 每秒状态, 用来定位 I2C 驱动 SSD1306 失败的原因。
 *
 * 烧录注意: STC-ISP 里 IRC 频率选 22.1184MHz; P5.4 保持"复位脚用作 I/O 口"
 * ===================================================================== */
#include "stc8g1k.h"
#include "delay.h"
#include "adc.h"
#include "app.h"
#include "display.h"
#if CFG_DEBUG_UART
#include "dbg.h"
#include "uart.h"
#endif

#define CFG_TICK_MS          50     /* 滚动条每 1 像素的节拍 (ms) */
#define CFG_UI_TICKS         5      /* 每 5 拍 (约 250ms) 刷新一次测量值 */
#define CFG_OLED_RETRY_TICKS 10     /* OLED 无应答时每 10 拍 (约 0.5s) 重试一次 */
#define CFG_DBG_STATUS_TICKS 20     /* 调试状态行周期: 20 拍 ≈ 1s */

static void Board_Init(void)
{
    /* 允许访问 XDATA 区的扩展 SFR (ADCTIM 0xFEA8 / I2CCFG 0xFE80 等)
     * 这一位置 1 只是打开窗口, 不影响普通 XRAM, 一直开着即可 */
    P_SW2 |= 0x80;

#if CFG_DEBUG_UART
    /* 调试模式: P3.0/P3.1 留给 UART1 (准双向), 只有 P3.2/P3.3 作 ADC 高阻输入 */
    P3M1 &= (uint8_t)~0x03;
    P3M0 &= (uint8_t)~0x03;
    P30 = 1;
    P31 = 1;
    P3M1 |= 0x0c;
    P3M0 &= (uint8_t)~0x0c;
#else
    /* 正式模式: P3.0~P3.3 四路 ADC 模拟输入 -> 高阻输入 (P3M1=1, P3M0=0) */
    P3M1 |= 0x0f;
    P3M0 &= (uint8_t)~0x0f;
#endif

    /* P5.4/P5.5: OLED I2C -> 准双向口 (I2C_Init 里还会再配一次) */
    P5M1 &= (uint8_t)~0x30;
    P5M0 &= (uint8_t)~0x30;
    P54 = 1;
    P55 = 1;
}

void main(void)
{
    uint8_t tick = 0;
    uint8_t retry = 0;
#if CFG_DEBUG_UART
    uint16_t sec = 0;
    uint8_t sec_cnt = 0;
#endif

    Board_Init();

#if CFG_DEBUG_UART
    /* ---- 调试串口 + 上电诊断 ---- */
    Dbg_Init();
    Dbg_PinTest();          /* P5.4/P5.5 推挽拉低回读 + 空闲电平 */
    Dbg_ScanI2C();          /* I2C_S=0..3 四组探 0x3C/0x3D (+全地址扫描) */
    Dbg_Regs();             /* P_SW2/I2CCFG/I2CMSST/PxM/P5 回读 */
#endif

    /* 先点屏: 硬件 I2C 探测 0x3C/0x3D 并初始化 128x64
     * 即使 OLED 暂时不在线也不会阻塞后续 ADC 流程, 主循环周期重试 */
    (void)Display_Init();
#if CFG_DEBUG_UART
    Dbg_Oled(Display_Ready());
#endif

    App_Init();                     /* ADC 初始化 + 首次测量 (带超时保护) */
#if CFG_DEBUG_UART
    Dbg_Adc();              /* ADCCFG/ADCTIM/ADC_CONTR 回读 + 首帧采样 */
#endif

    for (;;)
    {
        if (!Display_Ready())
        {
            if (++retry >= CFG_OLED_RETRY_TICKS)
            {
                retry = 0;
                (void)Display_Init();   /* 热插/上电慢: 重新探测并初始化 */
#if CFG_DEBUG_UART
                Dbg_Oled(Display_Ready());
#endif
            }
        }
        else
        {
            retry = 0;
        }

        if (tick == 0)
        {
            App_Measure();          /* ADC 平均 + 换算 */
            Display_Update();       /* 刷新 Page1..6 */
        }
        Display_TickerStep();       /* Page7 滚动前进 1 像素 */

        delay_ms(CFG_TICK_MS);
        if (++tick >= CFG_UI_TICKS)
        {
            tick = 0;
        }

#if CFG_DEBUG_UART
        if (++sec_cnt >= CFG_DBG_STATUS_TICKS)
        {
            sec_cnt = 0;
            Dbg_Status(sec++);
        }
#endif
    }
}
