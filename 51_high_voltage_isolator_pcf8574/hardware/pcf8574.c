#include "board.h"
#include "pcf8574.h"
#include "i2c_hw.h"

/* pcf8574.c — 只做三件事：一次写、一次读、（可选）低位回读校验。
 * PCF8574 没有寄存器地址阶段：写就是 START+地址+1 字节+STOP；读就是 START+地址R+读 1 字节。 */

bit pcf_write(uint8_t v)
{
    return i2c_write(PCF8574_ADDR7, &v, 1);
}

bit pcf_read(uint8_t *v)
{
    return i2c_read(PCF8574_ADDR7, v, 1);
}

bit pcf_verify_low(uint8_t v)
{
    uint8_t back;
    uint8_t low;

    if (!pcf_read(&back))
    {
        return 0;
    }
    low = (uint8_t)(~v);                        /* v 里为 0 的位 = 被强驱动为低 */
    return (bit)((back & low) == 0);
}

bit pcf_init(void)
{
    return pcf_write(0x00);                     /* 全断开 */
}
