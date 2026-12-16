# MEMORY.md — 51_high_voltage_isolator_pcf8574 项目长期记忆

## 硬件事实（改动前先看这里）
- MCU：实板上是 **STC8G1K08-8PIN**（不带 A！无 ADC/无 PCA；手册核对过 I2C 仍在，本工程够用）。
  **IRC 实测出厂 22.116MHz，STC-ISP 用户设定频率 22.118MHz** → 固件 `FOSC_HZ = 22118400UL`
- 引脚：1=P5.4(IR/INT2, 出厂 nRST) 2=Vcc 3=P5.5(空) 4=Gnd 5=P3.0(RXD) 6=P3.1(TXD) 7=P3.2(SCL) 8=P3.3(SDA)
- PCF8574 三个地址脚全低 → 7 位地址 **0x20**，P0~P3 → 光耦 → 继电器 CH1~CH4，**写 1 = 吸合**
- 红外：XL-IRM1838B，输出低有效，接 P5.4(INT2)
- 定时器分工：**T0=红外测脉宽(12T, 自由计数，T0 溢出中断扩展 32 位时间轴)+delay_ms / T1=UART1 波特率**
  （本片无 T2！T0 每 35.57ms 回绕，长间隔只能用 32 位时间戳之差判断，不能看 TF0 或回绕次数）
- PCF8574 高电平只是 ~100µA 弱上拉，直接高电平驱动光耦 LED 会被拉到 ~1.7V 不动作（硬件需加缓冲或改低边灌电流）
- 8 脚封装 I2C_S 必须为 **00** → P3.2=SCL/P3.3=SDA（20 脚封装才是 11，别照搬）；手册 3.1.2 与 20.1 两张表都写明
- **P3.2 必须外部 4.7k~10k 上拉**：上电时 P3.0/P3.1/P3.2 同时为低会进"软件模拟 USB 下载模式"，用户代码不跑；
  且除 P3.0/P3.1 外所有 IO 上电都是高阻输入
- 上电继电器自检默认关闭（`board.h` 的 `CFG_RELAY_SELF_TEST=0`），台架调试时才置 1

## 本工程约定
- 编译验证：`"D:/Keil_v5/UV4/UV4.EXE" -b hvi.uvproj -j0 -o build_check.log`，要求 exit=0 且 0 Error 0 Warning
- **所有时序常量都由 `board.h` 的 `FOSC_HZ` 推导**（串口 T1 重装、I2C MSSPEED、T0 延时计数、红外窗口）；
  改主频只改这一行，但必须与 STC-ISP 的"用户设定频率"一致。22.1184MHz: 串口 T1 重装 0xFFFC、
  MSSPEED=59(90.6kHz)、延时 1843/ms、红外 tick 1843/ms；11.0592MHz: 0xFFFE / 28 / 922 / 921。
  Keil 工程里的时钟 11059200 只影响仿真
- 遥控器键值：CH1 0x30 / CH2 0x18 / CH3 0x7A / CH4 0x10 / 开关机 0xA2(4路全断) /
  流水灯开 0x90,0xA8 / 流水灯关 0x02,0xC2 / 全翻转 0x22
  （NEC 位序按 **MSB 先**装配，与旧工程 51_high_voltage_isolator 完全一致，不要"修正"成 LSB 先）
- 第二台设备副本（`F:\SYSFILE\DeskTop\Misc.file\51_high_voltage_isolator_pcf8574`，不进 git）：
  同一只遥控器 5~8 键 → 本板 CH1~CH4：5=0x38 / 6=0x5A / 7=0x42 / 8=0x4A；不再响应 1~4 键
- 硬件 I2C 主机：`i2c_send()` 发完 8 位后必须再发 `I2CMSCR=0x03`(RECV_ACK) 才放第 9 个时钟并采样 ACK；
  少了它读 I2CMSST.1 永远是旧的 ACK，写入假成功（继电器完全不动）
- 分层：main(业务) → relay(影子/重试) → pcf8574 → i2c_hw → board；ir_nec 独立
- 继电器写入策略：改动只动影子 + 脏标志，`relay_poll()` 落盘，失败按 `RELAY_RETRY_LOOPS` 冷却重试，
  空闲时每 `RELAY_VERIFY_LOOPS` 次回读巡检"本该断开的位"

## 用户偏好（本会话观察）
- 喜欢直接开工、少问问题（"还有什么疑问吗 没有就开始"）
- 旧板子的痛点：0038 数码管干扰红外，所以这次不要显示器件
