# 18650 并组模块 · ADC 采集 + OLED 显示（STC8G1K08A @22.1184MHz）

MCU：**STC8G1K08A**（1T，内部 IRC 22.1184MHz，8K Flash / 256B idata / 1K xdata）
编译：Keil C51（`p18650.uvproj`，直接 Build 即可）
OLED 接口：**STC8G 硬件 I2C 主机**（`P_SW2.I2C_S=01` → SCL=P5.4 / SDA=P5.5）

当前构建结果（`UV4 -r`，**正式模式 `CFG_DEBUG_UART=0` 为默认**）：

```
Program Size: data=99.1  xdata=224  code=6730      (hex 末地址 0x19F5)
0 Error(s), 0 Warning(s)
```

调试串口模式（`CFG_DEBUG_UART=1`，P3.0/P3.1 改 UART1、停两路 ADC）：`data=89.1  xdata=224  code=8071`，同样 0 Error 0 Warning。OLED 已实板点亮验证通过。

产物：`Objects\p18650.hex`

---

## 0. 调试串口模式（默认已关闭，排查时可再打开）

> OLED 已点亮、I2C 已修复后，`USER/config.h` 已改回 `CFG_DEBUG_UART=0`（正式模式，四路 ADC 全开）。
> 下面内容保留作后续排查手册：把开关改 1 重新编译即可启用诊断日志。

### 0.1 开关

`USER/config.h`：

```c
#define CFG_DEBUG_UART  0   /* 0 = 正式: P3.0/P3.1 作 ADC0/ADC1 采 ACS712 与 5V 升压 (当前)
                               1 = 调试: P3.0/P3.1 作 UART1 调试串口 115200，停上述两路 ADC */
```

| 功能 | `CFG_DEBUG_UART=1`（调试） | `CFG_DEBUG_UART=0`（正式） |
| --- | --- | --- |
| P3.0 | UART1 **RXD**（ACS712 ADC 关闭，屏上 `CUR ... DBG`） | ADC0：ACS712 电流 |
| P3.1 | UART1 **TXD**（5V 升压 ADC 关闭，屏上 `BOOST ... [N/A]`） | ADC1：5V 升压分压 |
| P3.2 / P3.3 | 正常：18650 / 太阳能 两路 ADC | 同左 |
| P5.4 / P5.5 | 硬件 I2C OLED（不变） | 同左 |
| 串口 | 115200 8N1 输出诊断日志 + 每秒状态 | 无输出 |

接线：USB-TTL 模块 **TXD→P3.0(RXD)、RXD→P3.1(TXD)、GND↔GND**，串口助手 115200 8N1。
（STC-ISP 下载完程序后，把同一个串口给串口助手打开即可；我校验过波特率发生器与 `51_24Cxx_Copier` 相同：定时器1 12T 重装 0xFFFC，误差 0%。）

### 0.2 上电日志样例与逐行判读

```
==== 18650 BOOST MON DEBUG ====
UART1 115200: P3.0=RXD P3.1=TXD
ADC ON: P3.2=18650 P3.3=SOLAR | P3.0/P3.1=UART (ADC0/ADC1 OFF)
OLED: HW-I2C, SCL=P5.4 SDA=P5.5 (I2C_S=1), addr auto 0x3C/0x3D
[PIN] drv-low readback: P5.4(SCL)=OK P5.5(SDA)=OK | idle SCL=1 SDA=1 (expect 1 1)
[SCAN] probe 0x3C/0x3D per I2C_S group:
   I2C_S=0 3C=NACK 3D=NACK
   I2C_S=1 3C=ACK 3D=NACK
   I2C_S=2 3C=NACK 3D=NACK
   I2C_S=3 3C=NACK 3D=NACK
[SWI2C] bit-bang P5.4=SCL P5.5=SDA: 3C=ACK 3D=NACK
[REG] SW2=90 I2CCFG=D4 I2CMSST=00 I2CMSCR=00 P5M1=00 P5M0=00 P5=30 P3M1=0C P3M0=00
[OLED] init OK, addr=0x3C
[ADC] ADCCFG=20 ADCTIM=2C ADC_CONTR=80 S_RAW=266 S_mV=12340 B_RAW=792 B_mV=3870 err=0
[T0s] OLED=OK@3C SW2=90 I2CCFG=D4 I2CMSST=00 S=266 B=792 err=0
```

| 日志现象 | 结论 / 下一步 |
| --- | --- |
| `[PIN] ... =FAIL` | P5.4/P5.5 没被 CPU 控制：STC-ISP 必须勾"复位脚用作普通 I/O 口"（P5.4）；或该脚未引出/外部强拉 |
| `idle SCL=0 或 SDA=0` | 无上拉 / 线对地短路 / 模块没供电 / 接反 |
| `I2C_S=1` 那行 `3C=ACK`（或 `3D=ACK`） | 硬件 I2C 引脚组与 OLED 匹配，总线通；继续看 `[OLED] init` |
| 只有 `I2C_S=0` 行 ACK | 说明这块芯片/批次硬件 I2C 选组与手册不同或 OLED 实际接在 P3.2/P3.3 → 把 `ssd13xx.h` 的 `CFG_OLED_I2C_SEL` 改 0（但这会与 18650/太阳能 ADC 冲突，需硬件核对） |
| 四组全 NACK，但 `[SWI2C] ... 3C=ACK` | 同一对 P5.4/P5.5 软件位操作能通、硬件 I2C 不通 → 硬件 I2C 外设配置/时序问题（把日志发我）；可把 `CFG_OLED_I2C_MSSPEED` 改 53（100kHz）再试 |
| 四组全 NACK 且 `[SWI2C]` 也 NACK，`full 0x08..0x77: none` | 总线上没有任何应答：查模块供电、SCL/SDA 是否接反、上拉电阻、模块好坏 |
| `full ...` 列出了别的地址（如 `0x3D`） | 模块地址不是 0x3C/0x3D（少见）；若是 7 位地址可改 `SSD13XX_I2C_ADDRESS` 并告知 |
| `[OLED] init FAIL, err=1` | 0x3C/0x3D 都无 ACK（同 `[SCAN]` 结论） |
| `[OLED] init FAIL, err=2` | 地址有 ACK 但初始化命令被 NACK：上拉弱/干扰/速度高 → `CFG_OLED_I2C_MSSPEED` 改 53 |
| `[OLED] init OK` 但屏不亮 | I2C 通了但屏不显示：看 `[REG] SW2=90 I2CCFG=D4` 是否正常；查模块 VCC（模块需 5V 或 3.3V LDO 正常）、对比度/电荷泵；若模块是 SH1106（1.3" 128×64）则需换 SH1106 初始化序列（见第 7 节） |
| `[REG] SW2` 的 bit7 不是 8（如 10）或 `I2CCFG≠D4` | EAXFR/I2C 配置没生效（本固件已在 `Board_Init`/`I2C_Init` 置位，若出现说明写寄存器被打断，反馈日志） |
| `[ADC] ADCTIM=2C` | 说明 `P_SW2.7=1` 生效、`ADCTIM` 写入成功；若 `ADCTIM=00` 则是 EAXFR 问题 |
| `[ADC] err=1` / 滚动条 `ADC TIMEOUT!` | ADC 没转换：确认芯片丝印带 **A**（STC8G1K08A 有 ADC，无 A 的 1K08 没有 ADC 寄存器） |
| 日志每秒一行 `[Tns]` | 正常运行时每秒状态；`SW2/I2CCFG/I2CMSST` 可看 I2C 是否仍处于使能/空闲状态 |

> `[REG] P5=` 读的是引脚电平：准双向下 P5.4/P5.5 释放为高时 bit4/bit5 为 1（常见 `0x30`）。

### 0.2.1 实板日志定位到的硬件 I2C bug（本轮已修）

实板反馈（调试模式日志）：

```
[OLED] init FAIL, err=1 (1=no ACK 2=cmd NACK)
[T2s] OLED=FAIL SW2=90 I2CCFG=D4 I2CMSST=02 S=0 B=967 err=0
```

* `SW2=90`（EAXFR=1，I2C_S=01）、`I2CCFG=D4`（ENI2C=1 MSSL=1，MSSPEED=20）
  → **寄存器配置正确**，不是 EAXFR/选脚/速度问题。
* `I2CMSST=02`（MSACKI=1 = NACK）且 `err=1`（0x3C/0x3D 都判无 ACK）。
* `S=0 B=967 err=0` → ADC 转换正常（18650 路 raw=967 ≈ 4.73V@P3.2；太阳能路 0V，
  查输入/分压；两路与 OLED 无关）。

**根因：硬件 I2C `0x02 SEND` 后没有发 `0x03 RECV_ACK`（第 9 个时钟）。**

STC8 硬件 I2C 主机写 1 字节必须两步：

```
I2CTXD = b;  I2CMSCR = 0x02; 等 MSIF;    // 只发 8 位
I2CMSCR = 0x03; 等 MSIF;                  // 第 9 个时钟, 从机 ACK 收进 MSACKI
```

旧 `i2c_send()` 发完 `0x02` 就直接读 `MSACKI`：

1. 第 9 个时钟从未产生 → 从机一直被晾着、拉住 SDA 等应答时钟，后续字节/STOP 全部异常，
   SSD1306 实际上**从未收到完整命令**；
2. `MSACKI` 读到的不是本次应答 → 探针永远误判 NACK（`err=1`），`[SCAN]` 四组全 NACK。

**修复（本轮）**：`i2c_send()` 改为 `0x02 SEND` → 等 MSIF → `0x03 RECV_ACK` → 等 MSIF → 读 `MSACKI`；
`SSD13XX_FlushPage()` 的 128 字节数据流也改走 `i2c_send()`（原来手写循环同样漏了 `0x03`）。
对照 `51_24Cxx_Copier` / `51_Capsa` 的 `I2C_WaitAck()` 都是单独发 `0x03`。

重烧后预期日志：`[SCAN] I2C_S=1 3C=ACK`、`[OLED] init OK, addr=0x3C`，屏幕点亮。
若 `[SCAN] I2C_S=0` 行才 ACK、或 `[SWI2C]` 与硬件结果不一致，请把上电头几行（`[PIN]/[SCAN]/[SWI2C]/[REG]`）完整发回。

### 0.3 调试相关文件

* `USER/config.h`：`CFG_DEBUG_UART` 开关与说明
* `SYSTEM/uart.c/h`：UART1 115200（查询发送，无中断；`CFG_DEBUG_UART=0` 时编译为空）
* `USER/dbg.c/h`：上电诊断与周期日志（`CFG_DEBUG_UART=0` 时编译为空）
* `DRIVER/ssd13xx.c/h`：新增 `I2C_SetPinGroup()`（诊断切组）、`SSD13XX_Addr()` / `SSD13XX_LastErr()`（调试查询）；`SSD13XX_Init` 现逐条检查命令 ACK

---

## 1. 已修复的根因（为什么上一版 OLED 不亮、I2C 无动作）

| # | 问题 | 说明 | 修正 |
| --- | --- | --- | --- |
| 1 | **ADC_CONTR 用成了 STC15 位定义** | STC8G：`POWER=0x80 / START=0x40 / FLAG=0x20 / CHS=3:0`；旧代码写 `START=0x08, FLAG=0x10` → 转换不启动，`while(!(ADC_CONTR & 0x10))` 死等，主循环卡在 `App_Init()`，`Display_Init()` 从未执行 | `DRIVER/adc.h` 改正位定义；等待加 4000 次超时保护 |
| 2 | **ADCTIM 未开 EAXFR** | `ADCTIM(0xFEA8)` 在扩展 XDATA SFR，写前须 `P_SW2 |= 0x80` | `Board_Init()` / `Adc_Init()` / `I2C_Init()` 均先置位 |
| 3 | **ADCCFG 对齐位** | `RESFMT` 是 bit5：`ADCCFG=0x20` 右对齐；官方 `AdcSetRate()` 清 SPEED、`ADCTIM=0x2c` | 读数 `((ADC_RES & 0x0F)<<8) | ADC_RESL` |
| 4 | **改用硬件 I2C** | 不再用软件位操作；`I2C_S=01` → P5.4=SCL / P5.5=SDA；硬件 I2C 寄存器同样需 EAXFR=1 | `ssd13xx.c` 用 `I2CMSCR/I2CMSST/I2CTXD` 主机模式，251kHz |
| 5 | **初始化顺序/健壮性** | 先把 OLED 点亮再做 ADC；OLED 不在线不阻塞，主循环每约 0.5s 重试 | `main.c` / `display.c` 增加就绪状态与重试 |
| 6 | **新增调试串口** | P3.0/P3.1 在调试模式下改作 UART1，输出诊断日志定位 SSD1306 驱动失败原因 | 见第 0 节 |
| 7 | **硬件 I2C 发字节漏了第 9 个时钟** | `0x02 SEND` 只发 8 位，旧 `i2c_send()` 没发 `0x03 RECV_ACK` 就读 `MSACKI` → 从机卡在应答位、SSD1306 从未收到命令，探针恒 NACK（实板 `err=1`、`I2CMSST=02` 定位） | `i2c_send()` 补 `0x03 RECV_ACK` 并等待；`FlushPage` 数据流改走 `i2c_send()`（见 0.2.1） |

参考：`51_24Cxx_Copier` 硬件 I2C 写法（`I2CCFG = 0xC0|MSSPEED`、`MSACKI` 判 NACK）；`51_Capsa` 实测点亮的 OLED 流程（20ms 上电延时、自动探测 0x3C/0x3D、水平寻址 + `0x21/0x22` 窗口、`0x40+128B` 一页）；`51_MQ-DG-Alarm` 的 STC8G ADC 位定义/EAXFR 记录。Capsa 屏为 128×32（`A8=0x1F, DA=0x02`），本项目 128×64 用 `A8=0x3F, DA=0x12`。

---

## 2. 引脚分配

| 引脚 | 正式模式 (`CFG_DEBUG_UART=0`) | 调试模式 (`CFG_DEBUG_UART=1`) | 配置 |
| --- | --- | --- | --- |
| P3.0 | ADC0：ACS712ELCTR-05B-T 电流 | UART1 RXD | 高阻输入 / 准双向 |
| P3.1 | ADC1：5V 升压分压（R1=5.1k，R2=10k → ×1.51） | UART1 TXD | 高阻输入 / 准双向 |
| P3.2 | ADC2：18650 电池（直接接入 → V=Vadc） | 同左 | 高阻输入 |
| P3.3 | ADC3：太阳能 PT 分压（R1=82k，R2=10k → ×9.2） | 同左 | 高阻输入 |
| P5.4 | 硬件 I2C SCL（`I2C_S=01`） | 同左 | 准双向 |
| P5.5 | 硬件 I2C SDA（`I2C_S=01`） | 同左 | 准双向 |
| VCC/GND | 5V；ADC 参考 = VCC = 5.00V（`CFG_VREF_MV`） | 同左 | — |

> 08A 的 `I2C_S` 表：**00→P3.2/P3.3，01→P5.4/P5.5，10/11 保留**。本板 P3.0~P3.3 给 ADC，所以 `CFG_OLED_I2C_SEL=1`。

---

## 3. 换算公式（10 位 ADC，0~1023，VREF=5000mV）

| 通道 | 换算 | 量程 |
| --- | --- | --- |
| 太阳能 PT | `V = raw × VREF / 1023 × 92 / 10` | 0 ~ 46.0V |
| 18650 | `V = raw × VREF / 1023` | 0 ~ 5.0V |
| 5V 升压 | `V = raw × VREF / 1023 × 151 / 100` | 0 ~ 7.55V |
| ACS712 电流 | `I = (raw − 512) × VREF / 1023 / 0.185` | ±5.0A |

* 每通道 8 次平均（`CFG_SAMPLE_TIMES`），换通道丢弃首样本，单次转换带超时。
* 电流 `+` = IN（流入电池/充电），`−` = OUT（流出/放电）；`|I| < 40mA` 为 IDLE（15mA 回差）。
* 18650 电量：12 点电压曲线（3000mV=0% … 4200mV=100%）线性插值。

---

## 4. OLED 界面（128×64，8×8 英文点阵，8 页）

预览图（真实字模/相同坐标离线渲染，正式模式）：`docs/oled_preview_A_in.png`、`oled_preview_B_out.png`、`oled_preview_C_idle.png`

| Page | 内容 | 示例（正式） |
| --- | --- | --- |
| 0 | 反白标题栏（静态） | `18650 BOOST MON` |
| 1 | 太阳能 | `☀ SOLAR ······ 12.34V` |
| 2 | 18650 电压 / 电量 | `BAT  3.87V  78%` |
| 3 | 10 段格栅电量条 + 正极帽 | 按 % 填充 |
| 4 | 5V 升压 + 徽标（反白） | `BOOST  5.02V [OK]` / `[LO]` / `[HI]`；调试模式 `[N/A]` |
| 5 | 电流 + 方向徽标（反白） | `CUR  +1.25A [IN]` / `-0.84A [OUT]` / `IDLE`；调试模式 ` DBG` |
| 6 | 双向电流条（中心 0 轴，右 IN 左 OUT，±5A） | 刻度 ±2.5A / ±5A |
| 7 | 底部 1px 平滑滚动条 | `RAW ADC S:266 B:792 V:678 I:512 Z:512 \| ACS712-05B` |

刷新节奏：每 50ms 滚动条 1 像素；每 5 拍（约 250ms）重测并刷新 Page1~6；整页 128 字节一次覆盖，无闪烁。

---

## 5. 目录结构

```
p18650.uvproj         Keil 工程（USER/SYSTEM/DRIVER 三组 + 包含路径，Device=AT89C52 占位）
stc8g1k.h             官方 STC8G 寄存器头文件（未改动）
DRIVER/
  adc.h / adc.c       STC8G1K08A ADC 驱动（STC8G 位定义 + 超时 + 官方 394.971KSPS 配置）
  ssd13xx.h / .c      SSD1306/SSD1315 128x64 驱动（硬件 I2C + 页缓冲绘制 + 1px 滚动 + 诊断接口）
SYSTEM/
  delay.h / delay.c   官方 Delay100us @22.1184MHz + delay_ms()
  uart.h / uart.c     UART1 115200 调试串口（仅调试模式编译）
USER/
  config.h            CFG_DEBUG_UART 开关（P3.0/P3.1 功能二选一）
  main.c              引脚初始化 + 调试诊断调用 + 主循环（OLED 掉线重试）
  app.h / app.c       采样、换算、电量曲线、方向回差、ADC 超时标志（调试模式跳过 P3.0/P3.1 两路）
  display.h / display.c  OLED 界面排版与格式化（不调用 printf）
  dbg.h / dbg.c       调试日志：引脚测试 / I2C 组扫描 / 软硬 I2C 对照 / 寄存器回读 / 周期状态
docs/                 OLED 预览图
```

---

## 6. 驱动要点与接口

**硬件 I2C 配置（`DRIVER/ssd13xx.c`）**

```c
P_SW2 |= 0x80;                                     /* EAXFR: 访问 I2CCFG 等 XDATA SFR */
P_SW2 = (P_SW2 & ~0x30) | (CFG_OLED_I2C_SEL << 4); /* 01 -> SCL=P5.4, SDA=P5.5 */
I2CCFG  = 0xC0 | CFG_OLED_I2C_MSSPEED;             /* ENI2C=1 MSSL=1, MSSPEED=20 -> 251kHz */
I2CMSST = 0x00;
/* 命令: I2CMSCR 0x01 START / 0x02 SEND / 0x06 STOP; 等 I2CMSST.MSIF(0x40);
 * 写 I2CTXD 后发 0x02, I2CMSST.MSACKI(0x02)=1 表示 NACK */
```

* 上电：`i2c_bus_recover()`（SDA 卡死时补 9 个 SCL + STOP）→ 设引脚组 → `delay_ms(20)` → 探测 `0x3C`/`0x3D`（各 3 次）→ 逐条发初始化命令（每条检查 ACK）→ 清 8 页 → `0xAF` 开显示。
* 寻址：水平模式（`0x20,0x00`），每页 2 次事务：`[0x00] 0x21 0x00 0x7F 0x22 page page` + `[0x40] + 128B`（`I2CTXD` 逐字节喂硬件，无需 129B 发送缓冲）。
* 初始化序列：`AE / D5 80 / A8 3F / D3 00 / 40 / 8D 14 / 20 00 / A1 / C8 / DA 12 / 81 CF / D9 F1 / DB 40 / A4 / A6 / 2E` → 清屏 → `AF`。
* 速度调节：`CFG_OLED_I2C_MSSPEED`（20=251kHz，53=100kHz 更稳，12=395kHz）。

**页缓冲绘制 API（`display.c` 使用）**

```c
if (SSD13XX_Init()) {                 /* 硬件 I2C 探测 0x3C/0x3D + 初始化 + 清屏; 1=成功 */
    SSD13XX_BufClear();               /* 清 128 字节页缓冲 */
    SSD13XX_BufString(0, "HELLO");    /* x=0, 8x8 字符, 每字 8 像素 */
    SSD13XX_BufRect(0, 127, 6, 7, 1); /* 列 0..127, 页内行 6..7 填亮 */
    SSD13XX_FlushPage(2);             /* 写到第 2 页 */

    SSD13XX_BufSetAll(0xFF);          /* 整页填白 */
    SSD13XX_BufStringInv(4, "INVERTED"); /* 黑字反白 */
    SSD13XX_FlushPage(4);
}
```

其余接口：`SSD13XX_BufPixel / BufBitmap / BufChar(Inv) / BufString(Inv) / BufTicker`；调试查询：`SSD13XX_Addr()`、`SSD13XX_LastErr()`、`I2C_SetPinGroup()`、`I2C_Probe()`。

---

## 7. 编译与烧录

1. 打开 `p18650.uvproj` → Build（或 `UV4 -r p18650.uvproj -j0 -o build.log`）。
2. STC-ISP 下载 `Objects\p18650.hex`：IRC 22.1184MHz；勾选"复位脚用作普通 I/O 口"；5V 供电。
3. 调试：接 USB-TTL 到 P3.0/P3.1，115200 8N1，按第 0.2 节判读日志；定位后把 `CFG_DEBUG_UART` 改回 0 重新编译即恢复四路 ADC 全功能。

### 校准（正式模式 / 看滚动条）

* **ACS712 零点**：空载时看滚动条 `I:` 的 RAW，把 `app.h` 的 `CFG_ACS_ZERO_RAW` 改成该值。
* **方向**：`CFG_CUR_POS_IS_IN`（默认 **0**：本板实测输出电流为 `OUT` 负号、充电为 `IN` 正号；若反了改成 1）。
* **电压偏差**：按实测 VCC 改 `CFG_VREF_MV`；分压按实际改 `CFG_SOLAR_R1/R2`、`CFG_BOOST_R1_X10/R2`。
* **18650/太阳能显示慢速平均**：`app.h` 的 `CFG_SLOW_AVG_TICKS`（默认 24 ≈ 6s）：
  每次 `App_Measure()`（约 250ms）采 8 样本均值并累加，满 24 次才发布新的电压/电量，
  中间屏上数值保持不变（不跳字）；上电时先连采满一窗，首帧即为平均值。
  想更快/更慢改这个宏（如 16≈4s、40≈10s）。5V 升压与电流保持 250ms 快响应。

---

## 8. 电流显示异常（如 0A 却显示 ±6A）排查

> **实板最终结论（2026-12-17）**：误报 ±6A 的根因是 **ACS712 模块的输出跳线帽没插** ——
> 传感器 VIOUT 根本没有接到 MCU 的 P3.0，ADC 读到的是悬空/被拉高到约 3.6V 的电平，
> 按 26.4mA/LSB 换算正好是 +6A 左右。插上跳线帽后电流显示正常（实测 0.035A 正常）。
> 另：FILTER 脚手头没有 1nF，实装 **56nF 对地**（fc = 1/(2π·1.7k·56nF) ≈ 1.7kHz），电流读数稳定。
> 电池 18650 路实测 raw≈806（≈3.94V），符合 1S 锂电；太阳能/18650 经约 6s 慢速平均后显示稳定不跳字。

先确认是不是**软件换算**问题：看屏底滚动条的 `I:` 原始值（`CFG_ACS_ZERO_RAW=512` 对应 0A）：

| `I:` RAW | 换算电流 | 对应 P3.0 电压 |
| --- | --- | --- |
| ≈ 512 | 0.00A IDLE | ≈ 2.50V（正常零点） |
| ≈ 530 | +0.47A | 2.59V |
| ≈ 739 | **+6.0A** | ≈ 3.61V |

* **1 LSB ≈ 26.4mA**（5V 参考 / 1023 × 1/0.185A/V）。显示 ±6A 说明 ADC 把 P3.0 读成了约 3.6V（或约 1.4V 的负 6A），
  不是算术错误——如果算术有问题，`I:` 会接近 512。先量电压定位：

| 测量点 | 正常（0A） | 异常时的含义 |
| --- | --- | --- |
| ACS712 第 8 脚 VCC↔GND | 5.0V（4.5~5.5V） | 不是 5V：ACS712 输出比例于 VCC，零点 = VCC/2，会造成巨大零点偏移（例如接 7.2V → 3.6V → 正好误报 +6A） |
| 第 7 脚 VIOUT↔GND | ≈ 2.50V（VCC/2） | ≈3.6V 或漂移：传感器侧问题（见下） |
| MCU P3.0↔GND | ≈ 与 VIOUT 相同 | 与 VIOUT 不一致：走线断/被别的电路拉动 |
| 第 6 脚 FILTER↔GND | 0V；对 GND 可并 1nF | **FILTER 悬空只会让带宽保持在 80kHz、噪声偏大（几 mA~几十 mA 抖动），不会产生 +1.1V 直流偏置 → 不是 6A 的原因** |

* **最常见的板级元凶：P3.0 上还挂着别的东西**。调试阶段 USB-TTL 的 TXD 接在 P3.0(RXD) 上，
  串口空闲时 TX 恒为高电平（3.3V/5V），会与 ACS712 的 2.5V 输出“打架”，ADC 就读到 3.3~3.6V →
  正好显示 +5~+6A。**烧正式版前把 USB-TTL 从 P3.0/P3.1 拔掉**（下载用的串口电路若带电阻上拉/二极管也要断开）。
* 其它硬件检查：ACS712 的 GND 与 MCU 共地、IP+/IP− 串联在电池回路里（不要并在电源两端）、
  模块输出脚是否有对地 4.7k~10k 负载/0.1µF 滤波电容（ACS712 要求 VIOUT 对地负载 ≥4.7k）。
* 若实测 VIOUT=2.50V 且 P3.0 也是 2.50V，但 `I:` 仍约 739 → 检查 P3.0 焊接/是否被其它脚复用（如外部上拉），再反馈日志。
* 如果传感器零点只是略有偏差（VIOUT 在 2.4~2.6V 之间），按上面"ACS712 零点"用 `CFG_ACS_ZERO_RAW` 校准即可；
  若零点偏到 3.6V，先别用改零点去“遮”，按表格查 VCC/接线/USB-TTL 冲突。

> 备注：ACS712 输出是比例式的，零点和灵敏度都随 VCC 变；本固件按 VCC=5.0V、185mV/A、零点 2.5V（raw 512）计算。

### 8.1 电流偶发尖峰/单帧跌落处理（业务层滤波，已实现）

现场现象：稳定输出 1.75A 时，显示偶尔一帧掉到零点几安再回来。原因多半是**单个 ADC 采样毛刺被均值放大**：
8 次普通平均里若混入 1 个 0，均值 = (7×578+0)/8 ≈ 506 < 512，正好被解释成约 −0.2A。
仅靠加长平均或"长期值减去偏差"会拖慢/吞掉真实负载变化，所以在两个尺度分别处理：

| 层 | 位置 | 做法 | 效果 |
| --- | --- | --- | --- |
| 采样层 | `DRIVER/adc.c` `Adc_ReadAvg()` | **去极值平均**：`CFG_SAMPLE_TIMES`(8) 个样本中丢掉 1 个最小 + 1 个最大，其余求均值 | 单个 0/满量程毛刺直接剔除，不污染均值（对四路 ADC 都生效） |
| 帧层 | `USER/app.c` `cur_filter()` | 约 250ms/帧：<br>① `|新值−显示值| ≤ CFG_CUR_SPIKE_MA`(300mA)：按 `CFG_CUR_IIR_SHIFT`(2 → /4) 轻平滑跟随；<br>② 超过阈值：先按"疑似尖峰"保持上次显示；**连续 2 帧**都落在新值附近(±150mA)才确认是真实变化并切换 | 1.75A 单帧掉 0.x 完全不显示；真实 1.75A→0A 断开约 0.5s 内跟上；小波动被平滑，数字不乱跳 |

* 调参：`CFG_CUR_SPIKE_MA` 默认 300mA（越小越抑噪、确认越保守）；`CFG_CUR_IIR_SHIFT` 默认 2（= /4 平滑，设 0 关闭平滑只留确认逻辑）。
* 为什么不推荐"长期平均值减去尖峰偏差"：那会把真实负载通断/充放电切换也当成误差减掉，响应变慢甚至吞掉真实变化，还会掩盖接触不良等硬件故障。上面的做法只在"单样本 / 单帧"尺度剔除毛刺，**持续 ≥2 帧的真实变化一定会显示**。
* 如果仍看到持续多帧（>0.5s）的大幅跳变，那不是采样毛刺，属于真实电流波动或硬件（负载开关、ACS712 供电/接地、滤波电容、跳线/接触）；应查硬件，别再拉长滤波。

---

## 9. 已知边界

* 固件按 VCC = 5.00V 做 ADC 参考；改 3.3V 供电需改分压或 `CFG_VREF_MV`。
* 当前屏幕初始化按 **SSD1306/SSD1315 128×64**（水平寻址 + `0x21/0x22` 窗口）。若实物是 **SH1106**（常见 1.3" 128×64），它不支持 `0x20/0x21/0x22`，需要改成页寻址（`0xB0|page`、列地址 `0x10|col>>4`、`0x02|col&0x0F` … 带 2 列偏移）并改用 `0xAD,0x8B` 等初始化命令 —— 先用第 0 节日志确认是否 ACK 正常但屏仍黑，再决定是否切换。
* 调试模式占用 P3.0/P3.1，期间 ACS712 与 5V 升压两路不采集（屏上 `N/A`/`DBG`）；调试模式下 Flash 占用 7.8KB/8KB，正式模式 6.2KB。
* 未使用中断（主循环轮询 + `Delay100us` 定时）；`p18650.uvproj` 的 Device 仍是 AT89C52 占位（同参考工程），装了 STC 器件包可改 STC8G1K08A。

---

## 10. 实板验证记录（2026-12-17）

| 项目 | 结果 |
| --- | --- |
| OLED | 硬件 I2C（P5.4=SCL / P5.5=SDA，`I2C_S=01`，251kHz），SSD1306 128×64 正常点亮；8 页界面、反白徽标、电量格栅条、双向电流条、1px 滚动条均正常 |
| ADS712 电流 | 0.035A 实测正常；此前 ±6A 为模块输出跳线帽未插（VIOUT 未接到 P3.0）所致；FILTER 对地 56nF 后读数稳定 |
| 18650 | raw≈806 ≈ 3.94V（1S 锂电正常）；约 6s 慢速平均，电压/电量稳定不闪 |
| 5V 升压 / 太阳能 | 走同一 ADC 驱动（`CFG_SOLAR_R1/R2=82k/10k`、`CFG_BOOST_R1/R2=5.1k/10k`），按需用 `CFG_VREF_MV` / 分压宏校准 |
| 构建 | 正式版 `CFG_DEBUG_UART=0`：`data=99.1 xdata=224 code=6730`，0 Error 0 Warning；调试版 `code=8071` |

**上板小贴士**

* ACS712 模块（常见绿色/蓝色 5A 模块）的 `OUT` 排针与芯片 VIOUT 之间通常有**跳线帽/短接**（有的模块标 `VOUT`/`FILTER`），忘插会读浮空高电平 → 误报 +5~6A。
* 小电流（如 35mA）显示会被默认 40mA 空载死区判为 `IDLE`，需要显示可把 `app.h` 的 `CFG_CUR_DEADBAND_MA` 调小（如 10）。
* 调试串口线（USB-TTL TXD 接 P3.0）在正式版运行时必须拔掉，否则空闲高电平也会拉偏 ACS712 的 2.5V 输出。
