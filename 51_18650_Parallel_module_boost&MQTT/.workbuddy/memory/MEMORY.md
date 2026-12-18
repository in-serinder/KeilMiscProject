# MEMORY.md

## 项目：51_18650_Parallel_module_boost&MQTT（p18650.uvproj）
- MCU：STC8G1K08A @22.1184MHz（1T，8K Flash，Keil C51 V9.59）。器件型号在 uvproj 里仍为 AT89C52 占位，可编译。
- 引脚：P3.0/ADC0 ACS712-05B 电流；P3.1/ADC1 5V 升压分压(5.1k/10k)；P3.2/ADC2 18650；P3.3/ADC3 太阳能分压(82k/10k)；P5.4=硬件 I2C SCL，P5.5=SDA（P_SW2.I2C_S=01，08A 专用表；00=P3.2/P3.3）。
- STC8G ADC 要点（与 STC15 不同！）：ADC_CONTR POWER=0x80/START=0x40/FLAG=0x20/CHS=3:0；ADCCFG bit5=RESFMT(1=右对齐)、SPEED=3:0；ADCTIM(0xFEA8) 需 P_SW2|=0x80(EAXFR)；读右对齐 `((ADC_RES&0x0F)<<8)|ADC_RESL`。曾因误用 STC15 位定义导致死等、OLED 不初始化。
- STC8 硬件 I2C 铁律：每发 1 字节必须 `I2CMSCR=0x02`(SEND,8位)+等 MSIF，再 `I2CMSCR=0x03`(RECV_ACK,第9时钟)+等 MSIF，才能读 `I2CMSST&0x02`(MSACKI=1 NACK)；漏 0x03 会从机卡应答位、探测恒 NACK（本工程实板 err=1 根因，已修）。
- OLED 驱动用 STC8G 硬件 I2C（参考 51_Capsa 实测做法）：上电 20ms、自动探测 0x3C/0x3D、水平寻址+0x21/0x22 窗口、每页 2 次事务；未探测到返回 0，主循环 0.5s 重试，先点屏再采 ADC。
- 目录约定：`DRIVER/`（adc、ssd13xx）、`SYSTEM/`（delay）、`USER/`（main、app、display）；硬件参数宏集中在 `USER/app.h`、`DRIVER/ssd13xx.h` 顶部。
- 构建：`"D:/Keil_v5/UV4/UV4.exe" -r "<abs>/p18650.uvproj" -j0 -o "<abs>/build.log"`，exit 0=无警告无错误。当前默认 `CFG_DEBUG_UART=0`（正式版）：`data=99.1 xdata=224 code=6730`（hex 末 0x19F5）；调试可选 `=1`：code=8071。OLED 已实板点亮验证。
- 慢速平均：`app.h` 的 `CFG_SLOW_AVG_TICKS=24`（App_Measure 约 250ms/次 → 约 6s 窗口）用于太阳能/18650 显示，抑制跳字；升压/电流 250ms 快更新。
- 注意：正式版 P3.0 是 ACS712 模拟输入，调试后须拔掉接在 P3.0/P3.1 的 USB-TTL（TX 空闲高电平会把 P3.0 拉到 3.3~3.6V 误报 +6A）；ACS712 FILTER 悬空只影响噪声不影响零点。
- 调试开关：`CFG_DEBUG_UART=1` 时 P3.0/P3.1 改作 UART1 115200（RXD/TXD），ACS712(P3.0)/5V升压(P3.1) 两路 ADC 关闭；日志由 `USER/dbg.c` + `SYSTEM/uart.c` 输出：P5.4/P5.5 推挽回读、I2C_S=0..3 四组探 0x3C/0x3D、软 I2C 对照探针、寄存器回读、OLED err=1/2、每秒状态。
- 其它可用参考：`../51_MQ-DG-Alarm`（STC8G1K08A ADC 位定义/EAXFR 实测记录）、`../51_Capsa/firmware`（128x32 OLED 实测点亮，地址探测+水平寻址）。
- OLED 界面只做英文 8x8（用户明确不需要中文），装饰风格：反白标题/徽标、格栅电量条、中心 0 轴双向电流条、底部 1px 滚动 RAW 条。
- 参考实现风格沿用 `../51_24Cxx_Copier/firmware`（分层、中文注释、README 含构建数据与踩坑记录）。
- 用户偏好：直接动手实现、给可编译验证的结果；驱动放 `DRIVER/`。
- 已入库：`.gitignore` 忽略 Objects/Listings/uvopt/uvgui/hex/build.log；commit `b4eb044` 已推送到 origin/master（2026-12-17）。实板结论：OLED 硬件 I2C 正常；ACS712 6A 误报根因是模块输出跳线帽未插（后插上正常，FILTER 装 56nF）；18650 raw≈806≈3.94V。
- 电流方向：实板默认 `CFG_CUR_POS_IS_IN=0`（取反）：对外输出=负/OUT，流入充电=正/IN。
- 电流抗尖峰：Adc_ReadAvg 去极值平均（去 1 min/1 max）+ app.c cur_filter() 帧层（CFG_CUR_SPIKE_MA=300，大跳变连续2帧确认；CFG_CUR_IIR_SHIFT=2 轻平滑）。
