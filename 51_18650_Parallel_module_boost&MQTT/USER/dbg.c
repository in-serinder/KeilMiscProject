/* =====================================================================
 * dbg.c — 调试串口诊断日志 (仅 CFG_DEBUG_UART=1 时编译)
 *
 * 用来定位 "OLED 不亮 / I2C 没驱动 SSD1306" 的原因:
 *   1) [PIN]  P5.4/P5.5 推挽拉低回读 -> 引脚是否真在 CPU 手上 (P5.4 复位脚选项)
 *   2) [SCAN] I2C_S=0..3 四组引脚分别探 0x3C/0x3D -> 引脚组选对没 / 有无 ACK
 *            配置组无应答时再全扫 0x08..0x77 -> 是否地址不对 / 总线上什么都没有
 *   3) [REG]  P_SW2/I2CCFG/I2CMSST/PxM/P5 回读 -> EAXFR、ENI2C 是否写进去了
 *   4) [OLED] SSD13XX_Init 结果: OK@addr 或 FAIL err=1(无ACK)/2(命令NACK)
 *   5) [ADC]  ADCCFG/ADCTIM/ADC_CONTR 回读 + 采样 -> ADC 是否正常转换
 *   6) [Tns]  每秒状态: OLED/寄存器/采样
 * ===================================================================== */
#include "config.h"

#if CFG_DEBUG_UART

#include "dbg.h"
#include "uart.h"
#include "ssd13xx.h"
#include "display.h"
#include "adc.h"
#include "app.h"
#include "delay.h"

static void put_reg(const char *name, uint8_t v)
{
    Uart1_SendStr(name);
    Uart1_SendHex8(v);
    Uart1_SendByte(' ');
}

/* ---- 软件 I2C 探针 (只做 START + addr+W + 读 ACK + STOP) ----
 * 与硬件 I2C 用同一对引脚 P5.4(SCL)/P5.5(SDA), 用来区分:
 *   硬件探针 NACK 而软件 ACK -> 硬件 I2C 外设配置/时序问题
 *   两者都 NACK              -> 接线/供电/上拉/器件地址问题 */
static void sw_dly(void)
{
    uint8_t i = 24;
    while (--i)
    {
        _nop_();
    }
}

static uint8_t sw_i2c_probe(uint8_t addr7)
{
    uint8_t i, b, ack;

    P5M1 &= (uint8_t)~0x30;
    P5M0 &= (uint8_t)~0x30;
    P54 = 1;
    P55 = 1;
    sw_dly();

    /* START: SCL 高时 SDA 高->低 */
    P55 = 0;
    sw_dly();
    P54 = 0;
    sw_dly();

    /* 发 addr+W (8 位) */
    b = (uint8_t)(addr7 << 1);
    for (i = 0; i < 8; i++)
    {
        P55 = (b & 0x80) ? 1 : 0;
        b = (uint8_t)(b << 1);
        sw_dly();
        P54 = 1;
        sw_dly();
        P54 = 0;
        sw_dly();
    }

    /* 释放 SDA, 第 9 个时钟读 ACK (低电平 = ACK) */
    P55 = 1;
    sw_dly();
    P54 = 1;
    sw_dly();
    ack = (P55 == 0) ? 1 : 0;
    P54 = 0;
    sw_dly();

    /* STOP: SCL 高时 SDA 低->高 */
    P55 = 0;
    sw_dly();
    P54 = 1;
    sw_dly();
    P55 = 1;
    sw_dly();

    return ack;
}

void Dbg_Init(void)
{
    Uart1_Init();
    delay_ms(2);
    Uart1_SendStr("\r\n==== 18650 BOOST MON DEBUG ====\r\n");
    Uart1_SendStr("UART1 115200: P3.0=RXD P3.1=TXD\r\n");
    Uart1_SendStr("ADC ON: P3.2=18650 P3.3=SOLAR | P3.0/P3.1=UART (ADC0/ADC1 OFF)\r\n");
    Uart1_SendStr("OLED: HW-I2C, SCL=P5.4 SDA=P5.5 (I2C_S=1), addr auto 0x3C/0x3D\r\n");
}

void Dbg_PinTest(void)
{
    uint8_t scl_ok, sda_ok, lvl;

    /* 先关硬件 I2C, 把 P5.4/P5.5 交回 GPIO */
    P_SW2 |= 0x80;
    I2CCFG = 0x00;

    /* 推挽输出 0 读回: 读回 0 = 引脚真在 CPU 手上; 读回 1 = 复位脚/未引出 */
    P5M1 &= (uint8_t)~0x30;
    P5M0 |= 0x30;
    P54 = 0;
    P55 = 0;
    delay_ms(1);
    scl_ok = (P54 == 0) ? 1 : 0;
    sda_ok = (P55 == 0) ? 1 : 0;

    /* 恢复准双向, 释放为高, 看空闲电平 (上拉是否把线拉起来) */
    P5M1 &= (uint8_t)~0x30;
    P5M0 &= (uint8_t)~0x30;
    P54 = 1;
    P55 = 1;
    delay_ms(1);
    lvl = 0;
    if (P54)
        lvl |= 0x01;
    if (P55)
        lvl |= 0x02;

    Uart1_SendStr("[PIN] drv-low readback: P5.4(SCL)=");
    Uart1_SendStr(scl_ok ? "OK" : "FAIL");
    Uart1_SendStr(" P5.5(SDA)=");
    Uart1_SendStr(sda_ok ? "OK" : "FAIL");
    Uart1_SendStr(" | idle SCL=");
    Uart1_SendByte((lvl & 0x01) ? '1' : '0');
    Uart1_SendStr(" SDA=");
    Uart1_SendByte((lvl & 0x02) ? '1' : '0');
    Uart1_SendStr(" (expect 1 1)\r\n");
}

void Dbg_Regs(void)
{
    Uart1_SendStr("[REG] ");
    put_reg("SW2=", P_SW2);
    put_reg("I2CCFG=", I2CCFG);
    put_reg("I2CMSST=", I2CMSST);
    put_reg("I2CMSCR=", I2CMSCR);
    put_reg("P5M1=", P5M1);
    put_reg("P5M0=", P5M0);
    put_reg("P5=", P5);
    put_reg("P3M1=", P3M1);
    put_reg("P3M0=", P3M0);
    Uart1_SendStr("\r\n");
}

void Dbg_ScanI2C(void)
{
    uint8_t sel, a, i;

    Uart1_SendStr("[SCAN] probe 0x3C/0x3D per I2C_S group:\r\n");
    for (sel = 0; sel < 4; sel++)
    {
        I2C_SetPinGroup(sel);
        delay_ms(1);

        Uart1_SendStr("   I2C_S=");
        Uart1_SendU16(sel);
        Uart1_SendStr(" 3C=");
        if (I2C_Probe(0x3C))
            Uart1_SendStr("ACK");
        else
            Uart1_SendStr("NACK");
        Uart1_SendStr(" 3D=");
        if (I2C_Probe(0x3D))
            Uart1_SendStr("ACK");
        else
            Uart1_SendStr("NACK");
        Uart1_SendStr("\r\n");
    }

    /* 恢复本工程配置的引脚组 */
    I2C_SetPinGroup(CFG_OLED_I2C_SEL);
    delay_ms(1);

    /* 配置组上两个地址都不应答: 全地址扫描, 看总线上到底有没有器件 */
    if (!I2C_Probe(0x3C) && !I2C_Probe(0x3D))
    {
        a = 0;
        Uart1_SendStr("[SCAN] 3C/3D NACK -> full 0x08..0x77:");
        for (i = 0x08; i <= 0x77; i++)
        {
            if (I2C_Probe(i))
            {
                Uart1_SendStr(" 0x");
                Uart1_SendHex8(i);
                a++;
            }
        }
        if (a == 0)
            Uart1_SendStr(" none");
        Uart1_SendStr("\r\n");
    }

    /* 参考对照: 关掉硬件 I2C, 用软件位操作在同一对 P5.4/P5.5 上再探一次 */
    I2CCFG = 0x00;                          /* 关 ENI2C, 引脚交回 GPIO */
    P5M1 &= (uint8_t)~0x30;
    P5M0 &= (uint8_t)~0x30;
    P54 = 1;
    P55 = 1;
    delay_ms(1);
    Uart1_SendStr("[SWI2C] bit-bang P5.4=SCL P5.5=SDA: 3C=");
    if (sw_i2c_probe(0x3C))
        Uart1_SendStr("ACK");
    else
        Uart1_SendStr("NACK");
    Uart1_SendStr(" 3D=");
    if (sw_i2c_probe(0x3D))
        Uart1_SendStr("ACK");
    else
        Uart1_SendStr("NACK");
    Uart1_SendStr("\r\n");

    /* 恢复本工程配置的硬件 I2C, 后续 Display_Init 使用 */
    I2C_SetPinGroup(CFG_OLED_I2C_SEL);
}

void Dbg_Oled(uint8_t ok)
{
    Uart1_SendStr("[OLED] init ");
    if (ok)
    {
        Uart1_SendStr("OK, addr=0x");
        Uart1_SendHex8(SSD13XX_Addr());
        Uart1_SendStr("\r\n");
    }
    else
    {
        Uart1_SendStr("FAIL, err=");
        Uart1_SendU16(SSD13XX_LastErr());
        Uart1_SendStr(" (1=no ACK 2=cmd NACK)\r\n");
    }
}

void Dbg_Adc(void)
{
    Uart1_SendStr("[ADC] ADCCFG=");
    Uart1_SendHex8(ADCCFG);
    Uart1_SendStr(" ADCTIM=");
    Uart1_SendHex8(ADCTIM);
    Uart1_SendStr(" ADC_CONTR=");
    Uart1_SendHex8(ADC_CONTR);
    Uart1_SendStr(" S_RAW=");
    Uart1_SendU16(g_app.solar_raw);
    Uart1_SendStr(" S_mV=");
    Uart1_SendU16(g_app.solar_mv);
    Uart1_SendStr(" B_RAW=");
    Uart1_SendU16(g_app.bat_raw);
    Uart1_SendStr(" B_mV=");
    Uart1_SendU16(g_app.bat_mv);
    Uart1_SendStr(" err=");
    Uart1_SendU16(g_app.adc_err);
    Uart1_SendStr("\r\n");
}

void Dbg_Status(uint16_t sec)
{
    Uart1_SendStr("[T");
    Uart1_SendU16(sec);
    Uart1_SendStr("s] OLED=");
    if (Display_Ready())
    {
        Uart1_SendStr("OK@");
        Uart1_SendHex8(SSD13XX_Addr());
    }
    else
    {
        Uart1_SendStr("FAIL");
    }
    put_reg(" SW2=", P_SW2);
    put_reg("I2CCFG=", I2CCFG);
    put_reg("I2CMSST=", I2CMSST);
    Uart1_SendStr("S=");
    Uart1_SendU16(g_app.solar_raw);
    Uart1_SendStr(" B=");
    Uart1_SendU16(g_app.bat_raw);
    Uart1_SendStr(" err=");
    Uart1_SendU16(g_app.adc_err);
    Uart1_SendStr("\r\n");
}

#endif /* CFG_DEBUG_UART */
