#ifndef __DBG_H__
#define __DBG_H__

#include "config.h"

#if CFG_DEBUG_UART

#include "stc8g1k.h"

/* =====================================================================
 * dbg.h — 调试串口日志 (仅 CFG_DEBUG_UART=1 时编译)
 *   UART1 115200 8N1, P3.0=RXD / P3.1=TXD
 *   上电输出: 寄存器回读 / P5.4-P5.5 驱动测试 / 各 I2C_S 组地址扫描 /
 *             OLED 初始化结果 / ADC 寄存器与首帧采样 / 每秒状态
 * ===================================================================== */
void Dbg_Init(void);            /* UART 初始化 + 启动横幅 */
void Dbg_PinTest(void);         /* P5.4/P5.5 推挽拉低回读 + 空闲电平 */
void Dbg_Regs(void);            /* 关键寄存器回读 */
void Dbg_ScanI2C(void);         /* I2C_S=0..3 四组分别探测 0x3C/0x3D + 全地址扫描 */
void Dbg_Oled(uint8_t ok);      /* OLED 初始化结果 (地址 / 失败原因) */
void Dbg_Adc(void);             /* ADC 寄存器回读 + 当前采样值 */
void Dbg_Status(uint16_t sec);  /* 周期状态行 */

#endif /* CFG_DEBUG_UART */

#endif /* __DBG_H__ */
