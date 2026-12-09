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

    board_init();
    delay_init();
    i2c_init();

    /* ---- 第一优先：让 4 路继电器处于断开状态 ---- */
    present = i2c_probe(PCF8574_ADDR7);     /* 只探 ACK，不会改变输出 */
    ok = relay_init();
    bus = i2c_bus_levels();

    /* 空闲时 SCL/SDA 必须都是高（0x03）。不是的话整条链路不可信，
     * 后面既不打流水灯自检，也不在按键时反复写一个没接好的总线。 */
    if (bus != 0x03U || !present)
    {
        ok = 0;
    }

    /* ---- 之后才是调试输出 ---- */
    LOG_INIT();
    LOG_EOL();
    LOG_CRLF("HVI-4CH  STC8G1K08A-36I-SOP8 + PCF8574 @0x20");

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
            LOG_EOL();
        }
    }
}
