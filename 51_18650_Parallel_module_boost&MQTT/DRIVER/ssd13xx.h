#ifndef __SSD13XX_H__
#define __SSD13XX_H__

#include "stc8g1k.h"
#include "config.h"
#include <string.h>

/* =====================================================================
 * ssd13xx.h — SSD1306 / SSD1315 128x64 OLED 驱动 (STC8G 硬件 I2C 主机)
 *
 *   MCU : STC8G1K08A @22.1184MHz
 *   I2C : STC8G 硬件 I2C 外设 (非软件位操作)
 *         P_SW2.I2C_S = 01 -> SCL = P5.4, SDA = P5.5   (08A 专用表)
 *         (P3.0~P3.3 已全部分配给 ADC, 所以选 01 组)
 *         注意: I2CCFG/I2CMSCR 等在 XDATA SFR 区, 访问前必须 P_SW2 |= 0x80 (EAXFR)
 *   上电自动探测 0x3C / 0x3D 两个地址, 找不到返回 0 (可周期重试)
 * ===================================================================== */

/* 硬件 I2C 速度: f_SCL = FOSC / 2 / (MSSPEED*2 + 4)
 *   20 -> 251kHz @22.1184MHz (默认, 与 24Cxx 工程一致)
 *   53 -> 100kHz (线长/干扰大时更稳)  12 -> 395kHz */
#ifndef CFG_OLED_I2C_MSSPEED
#define CFG_OLED_I2C_MSSPEED    20
#endif

/* 引脚组: STC8G1K08A 只能选 0 (P3.2/P3.3) 或 1 (P5.4/P5.5) */
#ifndef CFG_OLED_I2C_SEL
#define CFG_OLED_I2C_SEL        1
#endif

#define OLED_SCL_BIT            P54     /* I2C_S=1 时: SCL = P5.4 */
#define OLED_SDA_BIT            P55     /* I2C_S=1 时: SDA = P5.5 */

/* OLED 屏幕参数 */
#define SSD13XX_WIDTH           128
#define SSD13XX_HEIGHT          64
#define SSD13XX_PAGE_NUM        8
#define SSD13XX_PAGE_WIDTH      128

/* 默认 I2C 地址 (实际 0x3C/0x3D 自动探测) */
#define SSD13XX_I2C_ADDRESS     0x3C

/* 控制字节 */
#define SSD13XX_CTRL_CMD        0x00    /* 后续字节全为命令 (命令流) */
#define SSD13XX_CTRL_DATA       0x40    /* 后续字节全为数据 (数据流) */

/* 常用命令 */
#define SSD13XX_CMD_DISPLAY_OFF         0xAE
#define SSD13XX_CMD_DISPLAY_ON          0xAF
#define SSD13XX_CMD_SET_DISPLAY_CLOCK_DIV 0xD5
#define SSD13XX_CMD_SET_MULTIPLEX       0xA8
#define SSD13XX_CMD_SET_DISPLAY_OFFSET  0xD3
#define SSD13XX_CMD_SET_START_LINE      0x40
#define SSD13XX_CMD_CHARGE_PUMP         0x8D
#define SSD13XX_CMD_MEMORY_MODE         0x20
#define SSD13XX_CMD_SEGREMAP            0xA1
#define SSD13XX_CMD_COMSCAN_DEC         0xC8
#define SSD13XX_CMD_SET_COMPINS         0xDA
#define SSD13XX_CMD_SET_CONTRAST        0x81
#define SSD13XX_CMD_SET_PRECHARGE       0xD9
#define SSD13XX_CMD_SET_VCOMDETECT      0xDB
#define SSD13XX_CMD_DISPLAYALLON_RESUME 0xA4
#define SSD13XX_CMD_NORMAL_DISPLAY      0xA6
#define SSD13XX_CMD_DEACTIVATE_SCROLL   0x2E
#define SSD13XX_CMD_COLUMN_ADDR         0x21
#define SSD13XX_CMD_PAGE_ADDR           0x22

/* ---------------- 底层硬件 I2C ---------------- */
void I2C_Init(void);                    /* 总线恢复 + 引脚组 + EAXFR + I2CCFG */
void I2C_SetPinGroup(uint8_t sel);      /* 切 I2C_S 引脚组(诊断扫描用): 0=P3.2/P3.3, 1=P5.4/P5.5 */
bit  I2C_Probe(uint8_t addr7);          /* START + addr+W + 看 ACK + STOP */

/* ---------------- 页管理 ----------------
 * 寻址方式: 水平寻址 (0x20,0x00) + 显式窗口 (0x21 列范围 / 0x22 页范围)
 * FlushPage: 每页 2 次硬件 I2C 事务:
 *   1) 0x00 + 0x21 0x00 0x7F + 0x22 page page
 *   2) 0x40 + 128 字节页缓冲 (SSD13XX_PageBuffer)
 */
void SSD13XX_FlushPage(unsigned char page);

/* ---------------- 页缓冲绘制 (推荐用法) ----------------
 * 坐标: x = 0..127 (列), row = 0..7 (页内行, 0 在上)
 * 所有 BufXxx 只改 xdata 里的 SSD13XX_PageBuffer, 不产生 I2C 通信;
 * 画完一页调用 SSD13XX_FlushPage(page) 即可整页刷新。
 * 例:
 *     SSD13XX_BufClear();
 *     SSD13XX_BufString(0, "HELLO");
 *     SSD13XX_FlushPage(2);
 */
void SSD13XX_BufClear(void);
void SSD13XX_BufSetAll(unsigned char value);
void SSD13XX_BufPixel(unsigned char x, unsigned char row, unsigned char color);
void SSD13XX_BufRect(unsigned char x1, unsigned char x2, unsigned char row1,
                     unsigned char row2, unsigned char color);
void SSD13XX_BufBitmap(unsigned char x, const unsigned char *bitmap,
                       unsigned char width);
void SSD13XX_BufChar(unsigned char x, char c);       /* 8x8 正显, 覆盖 8 列 */
void SSD13XX_BufCharInv(unsigned char x, char c);    /* 8x8 反显 (黑字, 用于白底) */
void SSD13XX_BufString(unsigned char x, const char *str);
void SSD13XX_BufStringInv(unsigned char x, const char *str);
void SSD13XX_BufTicker(int offset, const char *msg); /* 1px 平滑滚动文字 */

/* ---------------- 初始化 ----------------
 * 返回 1 = 探测到 OLED 并完成初始化; 0 = 总线上无应答 (未接/供电/接线/地址问题)
 * 初始化内容: 探测 0x3C/0x3D -> 关显示 -> 128x64 配置 -> 清 8 页 -> 开显示 */
uint8_t SSD13XX_Init(void);

#if CFG_DEBUG_UART
/* 调试诊断: 已探测到的 7 位地址(未就绪返回 0), 上次 Init 失败原因(0=OK 1=无ACK 2=命令NACK) */
uint8_t SSD13XX_Addr(void);
uint8_t SSD13XX_LastErr(void);
#endif

#endif /* __SSD13XX_H__ */
