#ifndef __I2C_HW_H__
#define __I2C_HW_H__

/* ============================================================================
 * i2c_hw.h — STC8 硬件 I2C 主机（SCL=P3.2 / SDA=P3.3）
 *
 * 寄存器要点（stc8g1k.h / 手册第 19 章）
 *   I2CCFG  (FE80H): b7 ENI2C, b6 MSSL(1=主机), b5..b0 MSSPEED
 *                    f_SCL = FOSC / 2 / (MSSPEED*2 + 4)
 *   I2CMSCR (FE81H): b3..b0 命令 1=START 2=SEND 3=RECV_ACK 4=RECV 5=SEND_ACK 6=STOP
 *   I2CMSST (FE82H): b7 MSBUSY, b6 MSIF(命令完成), b1 MSACKI(1=NACK), b0 MSACKO(1=NACK)
 *
 * ★ I2CCFG 必须写成 `0xC0 | MSSPEED`：写 0xE0|MSSPEED 时 bit5 会被当成
 *   MSSPEED 的最高位，速度算错。
 * ★ 8 脚封装 I2C_S 必须为 00 才是 P3.2/P3.3（20 脚封装才是 11），详见 board.h。
 * ========================================================================== */

#include "board.h"

#define I2C_ERR_NONE     0
#define I2C_ERR_ADDR     1   /* 器件地址 NACK：片子没接/地址不对/SDA 被拉死 */
#define I2C_ERR_DATA     2   /* 数据字节 NACK */
#define I2C_ERR_TIMEOUT  3   /* MSIF 一直不来：I2C 外设没使能或引脚组选错 */

extern uint8_t i2c_err;      /* 最近一次事务的错误码 */

void i2c_init(void);                                  /* 总线恢复 + 使能主机 */

bit  i2c_write(uint8_t addr7, const uint8_t *buf, uint8_t len);   /* 1=成功 */
bit  i2c_read(uint8_t addr7, uint8_t *buf, uint8_t len);          /* 1=成功 */
bit  i2c_probe(uint8_t addr7);                        /* 只探 ACK */

/* 空闲时采样总线电平：bit0=SCL bit1=SDA，1=高。
 * 正常应为 3；为 0/1/2 说明对应线被拉死或上拉缺失 → 上电自检用。 */
uint8_t i2c_bus_levels(void);

#endif /* __I2C_HW_H__ */
