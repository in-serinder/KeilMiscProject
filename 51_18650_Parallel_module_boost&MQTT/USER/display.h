#ifndef __DISPLAY_H__
#define __DISPLAY_H__

#include "stc8g1k.h"

/* =====================================================================
 * display.h — 128x64 OLED 界面 (8x8 英文点阵, 8 页)
 * ===================================================================== */
uint8_t Display_Init(void);       /* OLED 硬件 I2C 初始化 + 标题栏; 1=找到屏 */
uint8_t Display_Ready(void);      /* 1 = OLED 已探测并初始化 */
void Display_Update(void);        /* 刷新 Page1..6: 电压/电量/电流/方向 */
void Display_TickerStep(void);    /* Page7 底部滚动信息条前进 1 像素 */

#endif /* __DISPLAY_H__ */
