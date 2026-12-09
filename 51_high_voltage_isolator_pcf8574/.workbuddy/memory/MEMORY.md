# MEMORY.md — 51_high_voltage_isolator_pcf8574 项目长期记忆

## 硬件事实（改动前先看这里）
- MCU：**STC8G1K08A-36I-SOP8**，IRC 11.0592MHz（STC-ISP 下载时别改 IRC，否则波特率/延时/I2C 速率全错）
- 引脚：1=P5.4(IR/INT2, 出厂 nRST) 2=Vcc 3=P5.5(空) 4=Gnd 5=P3.0(RXD) 6=P3.1(TXD) 7=P3.2(SCL) 8=P3.3(SDA)
- PCF8574 三个地址脚全低 → 7 位地址 **0x20**，P0~P3 → 光耦 → 继电器 CH1~CH4，**写 1 = 吸合**
- 红外：XL-IRM1838B，输出低有效，接 P5.4(INT2)
- 定时器分工：**T0=红外测脉宽(12T, 自由计数) / T1=delay_ms 基准 / T2=UART1 波特率**
- 8 脚封装 I2C_S 必须为 **00** → P3.2=SCL/P3.3=SDA（20 脚封装才是 11，别照搬）；手册 3.1.2 与 20.1 两张表都写明
- **P3.2 必须外部 4.7k~10k 上拉**：上电时 P3.0/P3.1/P3.2 同时为低会进"软件模拟 USB 下载模式"，用户代码不跑；
  且除 P3.0/P3.1 外所有 IO 上电都是高阻输入
- 上电继电器自检默认关闭（`board.h` 的 `CFG_RELAY_SELF_TEST=0`），台架调试时才置 1

## 本工程约定
- 编译验证：`"D:/Keil_v5/UV4/UV4.EXE" -b hvi.uvproj -j0 -o build_check.log`，要求 exit=0 且 0 Error 0 Warning
- Keil 工程 Device 写的是 AT89C52（Keil 没装 STC 器件库），时钟 11059200；只影响仿真，不影响 hex
- 遥控器键值：CH1 0x30 / CH2 0x18 / CH3 0x7A / CH4 0x10 / 流水灯开 0x90,0xA8 / 流水灯关 0x02,0xC2 / 全翻转 0x22
  （NEC 位序按 **MSB 先**装配，与旧工程 51_high_voltage_isolator 完全一致，不要"修正"成 LSB 先）
- 分层：main(业务) → relay(影子/重试) → pcf8574 → i2c_hw → board；ir_nec 独立
- 继电器写入策略：改动只动影子 + 脏标志，`relay_poll()` 落盘，失败按 `RELAY_RETRY_LOOPS` 冷却重试，
  空闲时每 `RELAY_VERIFY_LOOPS` 次回读巡检"本该断开的位"

## 用户偏好（本会话观察）
- 喜欢直接开工、少问问题（"还有什么疑问吗 没有就开始"）
- 旧板子的痛点：0038 数码管干扰红外，所以这次不要显示器件
