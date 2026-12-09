#include "ir_nec.h"

/* ============================================================================
 * ir_nec.c — NEC 协议解码（下降沿间隔法）
 *
 * T0 走 12T：1 tick = 12 / 11059200 = 1.0850694us
 *   NEC 引导码  9ms 低 + 4.5ms 高 = 13.5ms  → 12442 tick  → 窗口 11000..14000
 *   位 1        0.56ms 低 + 1.69ms 高       →  2074 tick  → 窗口  1550..2800
 *   位 0        0.56ms 低 + 0.56ms 高       →  1032 tick  → 窗口   700..1450
 *   重复码      9ms 低 + 2.25ms 高 = 11.25ms → 10366 tick  → 落在三个窗口之外，当无效丢弃
 * ========================================================================== */

#define IR_LEAD_MIN     11000U
#define IR_LEAD_MAX     14000U
#define IR_ONE_MIN       1550U
#define IR_ONE_MAX       2800U
#define IR_ZERO_MIN       700U
#define IR_ZERO_MAX      1450U

#define IR_STATE_IDLE   0       /* 等引导码 */
#define IR_STATE_DATA   1       /* 收 32 个数据位 */

uint8_t ir_raw[4];

static uint8_t  s_state;
static uint8_t  s_bit;          /* 已收位数 0..32 */
static uint8_t  s_key;          /* 解码出的键值 */
static uint8_t  s_new;          /* 有新键未取走 */
static uint16_t s_last;         /* 上一次下降沿的 T0 值 */

void ir_init(void)
{
    TMOD = (uint8_t)((TMOD & 0xF0) | 0x01);   /* T0：16 位定时器，不重装 */
    AUXR &= (uint8_t)~0x80;                   /* T0x12=0 → 12T */
    TH0  = 0;
    TL0  = 0;
    TF0  = 0;
    TR0  = 1;                                 /* 自由计数 */

    PIN_IR = 1;                               /* 准双向 + 弱上拉，1838B 拉低 */

    s_state = IR_STATE_IDLE;
    s_bit   = 0;
    s_new   = 0;
    s_last  = 0;
    ir_raw[0] = 0;
    ir_raw[1] = 0;
    ir_raw[2] = 0;
    ir_raw[3] = 0;

    INTCLKO |= 0x10;                          /* EX2（INTCLKO.4）使能 INT2，下降沿 */
    EA = 1;
}

/* INT2 中断服务：只做“量间隔 + 推进状态机”，不做任何阻塞动作。
 * using 1：本 ISR 用寄存器组 1，不会覆盖主程序在组 0 里的寄存器。 */
void ir_isr(void) interrupt 10 using 1
{
    uint8_t  h;
    uint8_t  l;
    uint8_t  ovf;
    uint8_t  mask;
    uint16_t now;
    uint16_t d;

    /* 安全读 T0：TH0 → TL0 → 再确认 TH0，两次不同说明低字节期间跨了 0 */
    h = TH0;
    l = TL0;
    if (TH0 != h)
    {
        h = TH0;
        l = TL0;
    }
    now = (uint16_t)(((uint16_t)h << 8) | l);

    d = (uint16_t)(now - s_last);
    s_last = now;

    ovf = TF0;
    TF0 = 0;

    if (ovf)                       /* 间隔 > 71ms：上一帧早就结束了 */
    {
        s_state = IR_STATE_IDLE;
        return;
    }

    if (d >= IR_LEAD_MIN && d <= IR_LEAD_MAX)
    {
        ir_raw[0] = 0;
        ir_raw[1] = 0;
        ir_raw[2] = 0;
        ir_raw[3] = 0;
        s_bit   = 0;
        s_state = IR_STATE_DATA;
        return;
    }

    if (s_state != IR_STATE_DATA)
    {
        return;                    /* 重复码/噪声：没收到引导码之前一律不理 */
    }

    mask = (uint8_t)(0x80U >> (s_bit & 0x07));      /* 与旧工程一致：MSB 先 */
    if (d >= IR_ONE_MIN && d <= IR_ONE_MAX)
    {
        ir_raw[s_bit >> 3] |= mask;
    }
    else if (d >= IR_ZERO_MIN && d <= IR_ZERO_MAX)
    {
        ir_raw[s_bit >> 3] &= (uint8_t)~mask;
    }
    else
    {
        s_state = IR_STATE_IDLE;   /* 坏脉冲或重复码：整帧作废，等下一个引导码 */
        return;
    }

    s_bit++;
    if (s_bit >= 32U)
    {
        s_state = IR_STATE_IDLE;
        /* 地址与地址反码、数据与数据反码都必须互补，否则当干扰丢弃 */
        if ((uint8_t)(ir_raw[0] ^ ir_raw[1]) == 0xFFU &&
            (uint8_t)(ir_raw[2] ^ ir_raw[3]) == 0xFFU)
        {
            s_key = ir_raw[2];
            s_new = 1;
        }
    }
}

bit ir_read_key(uint8_t *key)
{
    if (!s_new)
    {
        return 0;
    }
    EA = 0;                        /* 只在取走时短暂临界，避免读到半个状态 */
    *key = s_key;
    s_new = 0;
    EA = 1;
    return 1;
}
