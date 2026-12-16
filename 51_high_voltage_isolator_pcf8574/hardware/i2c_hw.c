#include "board.h"
#include "i2c_hw.h"
#include "delay.h"

/* ============================================================================
 * i2c_hw.c — STC8 硬件 I2C 主机，纯轮询（不占中断）
 *
 * 三条工程约定：
 *  1) 每一次等 MSIF 都有超时上限。外设没使能时死等会让上电“一声不响”。
 *  2) 初始化先做总线恢复（从机被复位打断时会把 SDA 拉死，不发 9 个时钟就再也起不来）。
 *  3) 事务之间不关总中断 —— 让红外中断能随时插进来，I2C 只是在两条命令之间多等几十 µs。
 * ========================================================================== */

#define I2C_WAIT_GUARD   800U      /* ≈0.7ms；正常一条命令最长 105us（86.4kHz 下 9 个时钟）*/

uint8_t i2c_err = I2C_ERR_NONE;

static void i2c_enable(void)
{
    I2CCFG  = (uint8_t)(0xC0U | (CFG_I2C_MSSPEED & 0x3FU));  /* ENI2C=1 MSSL=1 */
    I2CMSST = 0x00;
    I2CSLCR = 0x00;                                          /* 从机功能不用 */
}

static void i2c_pins_as_gpio(void)
{
    I2CCFG = 0x00;                       /* 关 ENI2C，引脚交回 GPIO */
    P3M1 &= (uint8_t)~0x0C;              /* 准双向（写 1 = 弱上拉释放）*/
    P3M0 &= (uint8_t)~0x0C;
    P3PU |= 0x0C;
    PIN_SCL = 1;
    PIN_SDA = 1;
}

void i2c_init(void)
{
    uint8_t i;

    i2c_pins_as_gpio();
    delay_us(20);

    if (!PIN_SDA)                        /* SDA 被从机拉死：补 9 个时钟 + 手工 STOP */
    {
        for (i = 0; i < 9; i++)
        {
            PIN_SCL = 0;
            delay_us(5);
            PIN_SCL = 1;
            delay_us(5);
        }
        PIN_SDA = 0;
        delay_us(5);
        PIN_SCL = 1;
        delay_us(5);
        PIN_SDA = 1;
        delay_us(5);
    }

    i2c_enable();
    i2c_err = I2C_ERR_NONE;
}

uint8_t i2c_bus_levels(void)
{
    uint8_t v;

    i2c_pins_as_gpio();
    delay_us(20);
    v = 0;
    if (PIN_SCL)
    {
        v |= 0x01;
    }
    if (PIN_SDA)
    {
        v |= 0x02;
    }
    i2c_enable();
    return v;
}

/* 等命令完成：1=完成，0=超时 */
static bit i2c_wait(void)
{
    uint16_t guard;

    guard = I2C_WAIT_GUARD;
    while (!(I2CMSST & 0x40))
    {
        if (--guard == 0U)
        {
            i2c_err = I2C_ERR_TIMEOUT;
            return 0;
        }
    }
    I2CMSST &= (uint8_t)~0x40;           /* MSIF 软件清零 */
    return 1;
}

static bit i2c_start(void)
{
    I2CMSCR = 0x01;
    return i2c_wait();
}

static bit i2c_stop(void)
{
    I2CMSCR = 0x06;
    return i2c_wait();
}

/* 发一个字节：1=收到 ACK，0=NACK 或超时
 * ★★ 必须分两条命令：
 *   0x02 SEND      → 只把 8 位数据移出去，第 9 个 ACK 时钟还没发；
 *   0x03 RECV_ACK  → 才真正放出第 9 个时钟并采样从机 ACK（MSACKI 在 I2CMSST.1）。
 * 旧代码省了 0x03 直接读 MSACKI，读到的只是旧值/0 → 永远“像 ACK”，
 * 实际字节根本没走完（缺第 9 个时钟就 STOP），PCF8574 不会更新输出 →
 * 继电器影子/串口 state 都在变但继电器完全不动。
 * 对照参考工程 51_Capsa/firmware/hardware/i2c_hw.c：
 *   I2C1_SendByte(b); if (I2C1_WaitAck()) ...   （WaitAck 就是 0x03）
 * 错误码沿用 I2C_ERR_*：超时→I2C_ERR_TIMEOUT（由 i2c_wait 设），NACK→由调用方设 ADDR/DATA。 */
static bit i2c_send(uint8_t b)
{
    I2CTXD  = b;
    I2CMSCR = 0x02;                 /* SEND：8 位数据 */
    if (!i2c_wait())
    {
        return 0;
    }
    I2CMSCR = 0x03;                 /* RECV_ACK：第 9 个时钟 + 采样从机 ACK */
    if (!i2c_wait())
    {
        return 0;
    }
    return (bit)((I2CMSST & 0x02) ? 0 : 1);   /* MSACKI=1 → NACK */
}

bit i2c_write(uint8_t addr7, const uint8_t *buf, uint8_t len)
{
    uint8_t i;

    i2c_err = I2C_ERR_NONE;
    if (!i2c_start())
    {
        return 0;
    }
    if (!i2c_send((uint8_t)(addr7 << 1)))
    {
        if (i2c_err == I2C_ERR_NONE)
        {
            i2c_err = I2C_ERR_ADDR;
        }
        i2c_stop();
        return 0;
    }
    for (i = 0; i < len; i++)
    {
        if (!i2c_send(buf[i]))
        {
            if (i2c_err == I2C_ERR_NONE)
            {
                i2c_err = I2C_ERR_DATA;
            }
            i2c_stop();
            return 0;
        }
    }
    i2c_stop();
    return 1;
}

bit i2c_read(uint8_t addr7, uint8_t *buf, uint8_t len)
{
    uint8_t i;

    i2c_err = I2C_ERR_NONE;
    if (!i2c_start())
    {
        return 0;
    }
    if (!i2c_send((uint8_t)((addr7 << 1) | 0x01)))
    {
        if (i2c_err == I2C_ERR_NONE)
        {
            i2c_err = I2C_ERR_ADDR;
        }
        i2c_stop();
        return 0;
    }
    for (i = 0; i < len; i++)
    {
        I2CMSCR = 0x04;                  /* RECV */
        if (!i2c_wait())
        {
            i2c_stop();                  /* 别把总线丢在半个字节上 */
            return 0;
        }
        buf[i] = I2CRXD;

        if ((uint8_t)(i + 1) < len)
        {
            I2CMSST = 0x00;              /* 还要继续读 → ACK */
        }
        else
        {
            I2CMSST = 0x01;              /* 最后一字节 → NACK */
        }
        I2CMSCR = 0x05;                  /* SEND_ACK */
        if (!i2c_wait())
        {
            i2c_stop();
            return 0;
        }
    }
    i2c_stop();
    return 1;
}

bit i2c_probe(uint8_t addr7)
{
    i2c_err = I2C_ERR_NONE;
    if (!i2c_start())
    {
        return 0;
    }
    if (!i2c_send((uint8_t)(addr7 << 1)))
    {
        if (i2c_err == I2C_ERR_NONE)
        {
            i2c_err = I2C_ERR_ADDR;
        }
        i2c_stop();
        return 0;
    }
    i2c_stop();
    return 1;
}
