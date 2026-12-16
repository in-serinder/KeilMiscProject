#include "board.h"
#include "delay.h"
#include "i2c_hw.h"
#include "ir_nec.h"
#include "pcf8574.h"
#include "relay.h"
#include "uart.h"

/* ============================================================================
 * main.c — 4 路红外遥控高压隔离继电器板
 *
 * 上电顺序（顺序本身是设计的一部分）：
 *   1. board_init()  : 放开 P5.4、定死引脚/复用、关看门狗
 *   2. delay_init()  : T1 做 1ms 基准
 *   3. i2c_init()    : 总线恢复 + 硬件 I2C 使能
 *   4. relay_init()  : **立刻**把 PCF8574 写成 0x00，4 路继电器全断开
 *   5. 串口 + 红外初始化，最后（可选）逐路自检
 * ========================================================================== */

/* 上电是否做继电器逐路自检（会真的吸合/断开 4 路，约 3.6 秒）。
 * 开关在 board.h 的 CFG_RELAY_SELF_TEST —— 默认 0（已关闭）。*/

/* ---------------------------------------------------------------- 键值映射 ---
 * 与旧工程 51_high_voltage_isolator 实测到的遥控器码值完全一致
 * （[DBG] 00 FF 30 CF 这类日志里的第 3 字节）：
 *
 *   0x30 → CH1 翻转     0x18 → CH2 翻转
 *   0x7A → CH3 翻转     0x10 → CH4 翻转
 *   0x90 / 0xA8 → 流水灯“开”：先全断，再一路一路吸合
 *   0x02 / 0xC2 → 流水灯“关”：先全吸合，再一路一路断开
 *   0x22 → 4 路整体翻转
 *   0xA2 → “开关机”键：4 路全部断开（实测 IR 00 FF A2 5D）
 * -------------------------------------------------------------------------- */
static void on_key(uint8_t key)
{
    switch (key)
    {
    case 0x30U:
        relay_toggle(1);
        LOG_CRLF("CH1 toggle");
        break;
    case 0x18U:
        relay_toggle(2);
        LOG_CRLF("CH2 toggle");
        break;
    case 0x7AU:
        relay_toggle(3);
        LOG_CRLF("CH3 toggle");
        break;
    case 0x10U:
        relay_toggle(4);
        LOG_CRLF("CH4 toggle");
        break;
    case 0x90U:
    case 0xA8U:
        LOG_CRLF("running light ON");
        relay_run_light_on();
        break;
    case 0x02U:
    case 0xC2U:
        LOG_CRLF("running light OFF");
        relay_run_light_off();
        break;
    case 0x22U:
        relay_toggle_all();
        LOG_CRLF("toggle all");
        break;
    case 0xA2U:                    /* 遥控器“开关机”键（实测 IR 00 FF A2 5D）*/
        relay_all_off();
        LOG_CRLF("all OFF (power key)");
        break;
    default:
        LOG_CRLF("unknown key");
        break;
    }
}

void main(void)
{
    uint8_t key;
    uint8_t bus;
    bit present;
    bit ok;
#if CFG_IR_DEBUG
    uint16_t hb;                   /* 心跳用：约每 0.1s 溢出一次 */
    uint8_t  hb8;
#endif

#if CFG_IR_DEBUG
    hb = 0;
    hb8 = 0;
#endif

    /* ---- 第 0 段：最先只配串口，打一行。只要看到 [B1] 就证明：
     *      芯片在跑用户程序（没卡在 ISP/复位里） + 串口 + 波特率 都对。
     *      之后每一段再打 [B2]/[B3]/[B4]，卡在哪一步一目了然。 ---- */
    P3M1 = 0x00;
    P3M0 = 0x00;
    P30 = 1;
    P31 = 1;
    LOG_INIT();
#if CFG_IR_DEBUG
    LOG_EOL();
    LOG_CRLF("[B1] uart alive: 115200 8N1, FOSC=22.1184MHz");
#else
    LOG_EOL();
#endif

    board_init();
    delay_init();
#if CFG_IR_DEBUG
    LOG_CRLF("[B2] board_init + delay_init ok");
#endif

    i2c_init();
#if CFG_IR_DEBUG
    LOG_CRLF("[B3] i2c_init ok");
#endif

    /* ---- 第一优先：让 4 路继电器处于断开状态 ---- */
    present = i2c_probe(PCF8574_ADDR7);     /* 只探 ACK，不会改变输出 */
    ok = relay_init();
    bus = i2c_bus_levels();
#if CFG_IR_DEBUG
    LOG_CRLF("[B4] probe + relay_init + bus_levels ok");
#endif

    /* 空闲时 SCL/SDA 必须都是高（0x03）。不是的话整条链路不可信，
     * 后面既不打流水灯自检，也不在按键时反复写一个没接好的总线。 */
    if (bus != 0x03U || !present)
    {
        ok = 0;
    }

    /* ---- 之后才是调试输出 ---- */
    LOG_EOL();
    LOG_CRLF("HVI-4CH  STC8G1K08A-36I-SOP8 + PCF8574 @0x20  [fw=1216-pwroff]");

    LOG_S("pcf8574 ");
    LOG_CRLF(present ? "ACK" : "NACK");

    LOG_S("bus level=0x");
    LOG_HEX(bus);
    LOG_S(" i2c_err=");
    LOG_HEX(i2c_err);
    LOG_EOL();

    if (ok)
    {
        LOG_CRLF("relay expander OK, all channels OFF");
    }
    else
    {
        LOG_CRLF("relay expander FAULT (check SCL/SDA pull-ups & A2A1A0)");
    }

    ir_init();
    LOG_CRLF("IR ready (INT2/P5.4)");

#if CFG_IR_DEBUG
    /* 三个寄存器/引脚回读，确认配置真的写进去了：
     *   p54 正常空闲应为 1（1838B 无信号时输出高）
     *   rstcfg 应为 00（P54RST 已清、LVD 已关）
     *   intclko 应含 0x10（EX2 已开）*/
    LOG_S("dbg p54=");
    LOG_HEX((uint8_t)PIN_IR);
    LOG_S(" rstcfg=");
    LOG_HEX(RSTCFG);
    LOG_S(" intclko=");
    LOG_HEX(INTCLKO);
    LOG_S(" ir_dbgbuf=");
    LOG_DEC((uint8_t)IR_DBG_MAX);
    LOG_EOL();
    LOG_CRLF("IRdbg ON: line 'IR33: 194 32 16..' unit=128 tick (~69us)");
#endif

#if CFG_RELAY_SELF_TEST
    if (ok)
    {
        LOG_CRLF("self test start");
        relay_self_check();
        LOG_S("self test done, state=0x");
        LOG_HEX(relay_state());
        LOG_EOL();
    }
#endif

    while (1)
    {
        relay_poll();

#if CFG_IR_DEBUG
        /* 一段原始边沿录完了 → 打成一行：
         *   数值 = (边沿间隔 tick 数) >> 7，@22.1184MHz 1 单位 ≈ 69.4us
         *   正常 NEC：引导 ≈194，位1 ≈32，位0 ≈16，一整帧共 33 个数 */
        if (ir_dbg_done)
        {
            uint8_t i;

            LOG_S("IR");
            LOG_DEC(ir_dbg_cnt);
            LOG_S(":");
            for (i = 0; i < ir_dbg_cnt; i++)
            {
                LOG_S(" ");
                LOG_DEC(ir_dbg_buf[i]);
            }
            LOG_EOL();
            ir_dbg_release();
        }

        /* 心跳：证明串口活着 + 看 INT2 有没有被打到 + 看 P5.4 空闲电平 */
        hb++;
        if (hb == 0U)
        {
            hb8++;
            if (hb8 >= 8U)
            {
                hb8 = 0;
                LOG_S("hb p54=");
                LOG_DEC((uint8_t)PIN_IR);
                LOG_S(" edges=");
                LOG_HEX((uint8_t)(ir_edge_cnt >> 8));
                LOG_HEX((uint8_t)ir_edge_cnt);
                LOG_S(" keys=");
                LOG_HEX((uint8_t)(ir_key_cnt >> 8));
                LOG_HEX((uint8_t)ir_key_cnt);
                LOG_EOL();
            }
        }
#endif

        if (ir_read_key(&key))
        {
            LOG_S("IR ");
            LOG_HEX(ir_raw[0]);
            LOG_S(" ");
            LOG_HEX(ir_raw[1]);
            LOG_S(" ");
            LOG_HEX(ir_raw[2]);
            LOG_S(" ");
            LOG_HEX(ir_raw[3]);
            LOG_S("  key=0x");
            LOG_HEX(key);
            LOG_EOL();

            on_key(key);

            relay_poll();              /* 立刻生效，不等下一轮 */
            LOG_S("state=0x");
            LOG_HEX(relay_state());
#if CFG_IR_DEBUG
            /* 回读 PCF8574 实际引脚 + I2C 错误码：
             * 用来区分“写没发出去”（err/NACK）还是“写出了但外面没动作”（硬件驱动）*/
            LOG_S(" err=");
            LOG_HEX(i2c_err);
            LOG_S(" pcf=");
            if (pcf_read(&bus))
            {
                LOG_HEX(bus);
            }
            else
            {
                LOG_S("NACK");
            }
#endif
            LOG_EOL();
        }
    }
}
