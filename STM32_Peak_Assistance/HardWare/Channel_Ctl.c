#include "Channel_Ctl.h"
#include "Delay.h"

#define ROUTE_PORT GPIOB
#define ROUTE_PIN GPIO_Pin_0
#define HV_ROUTE_PORT GPIOA
#define HV_ROUTE_PIN GPIO_Pin_7
#define LV_ROUTE_PORT GPIOB
#define LV_ROUTE_PIN GPIO_Pin_1

#define ROUTE_NO() GPIO_SetBits(ROUTE_PORT, ROUTE_PIN)
#define ROUTE_NC() GPIO_ResetBits(ROUTE_PORT, ROUTE_PIN)
#define HV_ROUTE_NO() GPIO_SetBits(HV_ROUTE_PORT, HV_ROUTE_PIN)
#define HV_ROUTE_NC() GPIO_ResetBits(HV_ROUTE_PORT, HV_ROUTE_PIN)
#define LV_ROUTE_NO() GPIO_SetBits(LV_ROUTE_PORT, LV_ROUTE_PIN)
#define LV_ROUTE_NC() GPIO_ResetBits(LV_ROUTE_PORT, LV_ROUTE_PIN)

void ChannelSet_Init(void) {
  GPIO_InitTypeDef GPIO_InitStructure;

  RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);

  GPIO_InitStructure.GPIO_Pin = ROUTE_PIN;
  GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
  GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
  GPIO_Init(ROUTE_PORT, &GPIO_InitStructure);
  GPIO_ResetBits(ROUTE_PORT, ROUTE_PIN);

  GPIO_InitStructure.GPIO_Pin = HV_ROUTE_PIN;
  GPIO_Init(HV_ROUTE_PORT, &GPIO_InitStructure);
  GPIO_ResetBits(HV_ROUTE_PORT, HV_ROUTE_PIN);

  GPIO_InitStructure.GPIO_Pin = LV_ROUTE_PIN;
  GPIO_Init(LV_ROUTE_PORT, &GPIO_InitStructure);
  GPIO_ResetBits(LV_ROUTE_PORT, LV_ROUTE_PIN);
}

// PB0=0(NC)=高压继电器, PB0=1(NO)=低压继电器
void ChannelSet_Route_HV(void) { ROUTE_NC(); }

void ChannelSet_Route_LV(void) { ROUTE_NO(); }

// PA7=0(NC)=600V, PA7=1(NO)=250V
void ChannelSet_HV_600V(void) { HV_ROUTE_NC(); }

void ChannelSet_HV_250V(void) { HV_ROUTE_NO(); }

// PB1=0(NC)=36V, PB1=1(NO)=5V
void ChannelSet_LV_36V(void) { LV_ROUTE_NC(); }

void ChannelSet_LV_5V(void) { LV_ROUTE_NO(); }

// 600V通道: PB0=0(高压继电器) + PA7=0(600V)
void ChannelSet_600V(void) {
  ROUTE_NC();
  HV_ROUTE_NC();
}

// 250V通道: PB0=0(高压继电器) + PA7=1(250V)
void ChannelSet_250V(void) {
  ROUTE_NC();
  HV_ROUTE_NO();
}

// 36V通道: PB0=1(低压继电器) + PB1=0(36V)
void ChannelSet_36V(void) {
  ROUTE_NO();
  LV_ROUTE_NC();
}

// 5V通道: PB0=1(低压继电器) + PB1=1(5V)
void ChannelSet_5V(void) {
  ROUTE_NO();
  LV_ROUTE_NO();
}

/* ==================================================================
 * 安全换挡时序（替代直接调用 ChannelSet_xxx）
 * ------------------------------------------------------------------
 * 硬件只有三个继电器：
 *   PB0 主路由   0=高压支路(1.8M / 750k)  1=低压支路(100k / 5.1k)
 *   PA7 高压子路 0=600V(1.8M)             1=250V(750k)
 *   PB1 低压子路 0=36V(100k)              1=5V(5.1k)
 *
 * 危险点：输入存在时，任何一次"把还没选对的分压器接到输入上"都会
 * 让引脚电压瞬间超过 VDDA。典型场景：
 *   - 600V 输入，主路由从高压跳到低压，而 PB1 还停在 5V → 引脚 397V
 *   - 36V 输入，低压支路内部 PB1 从 36V 改到 5V → 引脚 23.8V
 *   - 40V 输入，从低压支路回到高压支路，而 PA7 停在 250V → 引脚 0.5V(可接受)
 *     但若 PA7 停在 600V 之外的位置就不一定了 —— 所以统一先选中 1.8M
 *
 * 因此规则只有一条：**任何一次接入，都必须先把该支路的子继电器预置到位**；
 * 低压支路因为本身不耐压，必须借"高压支路 + 600V(1.8M) 分压"做中转站。
 *
 * 时序：
 *   目标为低压(5V/36V)：
 *     PA7=0(600V 分压) → 等 12ms → 主路由接高压 → 等 12ms
 *     → 预置 PB1（此刻低压支路是断开的，预置不产生电流）→ 等 12ms
 *     → 主路由接低压
 *   目标为高压(250V/600V)：
 *     预置 PA7 → 等 12ms → 主路由接高压
 *     （若当前在低压支路，预置时高压支路是断开的；若已在高压支路，
 *       输入必然在 250V/600V 量程之内，直接切也是安全的）
 *   最后统一等 25ms 让继电器和分压器 RC 稳定。
 *
 * 注意：软件只能保证"换挡瞬间输入不高于当前实测值"（降挡必须先测到
 * 低电压）。若测量过程中输入从 5V 突然跳到 600V，5.1k/10k 分压器仍会
 * 被打穿 —— 必须靠硬件（串阻 + 钳位二极管/TVS）兜底，软件无法替代。
 * ================================================================== */
void ChannelApplyCode(uint8_t code) {
  if (code <= 1) {
    /* ---- 目标在低压支路：经高压支路的 600V 分压中转 ---- */
    HV_ROUTE_NC(); /* PA7 = 0 → 1.8M/10k，最耐压的一路 */
    Delay_ms(12);
    ROUTE_NC(); /* PB0 = 0 → 输入接到高压支路 */
    Delay_ms(12);

    if (code == 0) {
      LV_ROUTE_NO(); /* PB1 = 1 → 5V 分压器（此刻低压支路断开） */
    } else {
      LV_ROUTE_NC(); /* PB1 = 0 → 36V 分压器（此刻低压支路断开） */
    }
    Delay_ms(12);

    ROUTE_NO(); /* PB0 = 1 → 输入接到低压支路，此时子路已就位 */
  } else {
    /* ---- 目标在高压支路 ---- */
    if (code == 2) {
      HV_ROUTE_NO(); /* PA7 = 1 → 750k/10k (250V) */
    } else {
      HV_ROUTE_NC(); /* PA7 = 0 → 1.8M/10k (600V) */
    }
    Delay_ms(12);

    ROUTE_NC(); /* PB0 = 0 → 输入接到高压支路 */
  }

  Delay_ms(25); /* 继电器稳定 + 分压器 RC 建立 */
}