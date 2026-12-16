#include "ir_nec.h"

/* ============================================================================
 * ir_nec.c — NEC 协议解码（下降沿间隔法）
 *
 * T0 走 12T：1 tick = 12 / FOSC，1ms = FOSC/12000 tick
 *   22.1184MHz → 1843 tick/ms      11.0592MHz → 921 tick/ms
 *   NEC 引导码  9ms 低 + 4.5ms 高 = 13.5ms
 *   位 1        0.56ms 低 + 1.69ms 高        = 2.25ms
 *   位 0        0.56ms 低 + 0.56ms 高        = 1.12ms
 *   重复码      9ms 低 + 2.25ms 高           = 11.25ms → 落在窗口之外，当无效丢弃
 *
 * ★ 窗口用“毫秒”定义、由 FOSC_HZ 自动换算成 tick —— 换主频（22.1184 ↔ 11.0592）
 *   只改 board.h 的 FOSC_HZ，这里不用动；两种主频下实测窗口覆盖率一致。
 *   窗口上下界（ms）：引导 11.9~15.2，位1 1.70~3.05，位0 0.70~1.50。
 *
 * ★★ 为什么必须有 T0 溢出中断（ET0=1）来扩展时间轴：
 *    T0 是 16 位自由计数器，每 65536 tick（35.57ms @22.1184MHz）就回绕一次，
 *    这是计数器自身的绝对相位，**跟两次下降沿隔了多久毫无关系**。
 *    - 不能把“读到的 TF0=1”当成长间隔（两次沿可能只隔 0.5ms 正好跨在回绕点上）；
 *    - 也不能把“溢出次数增加了”当成长间隔（同上，回绕发生时实际间隔可能只有 1ms）。
 *    正确做法：把时间戳扩成 32 位 = 溢出次数*65536 + T0，用**两个 32 位时间戳之差**
 *    才是真正经过的 tick 数；只有这个差值 ≥ IR_GAP_TICKS(20ms) 才算帧间空闲。
 *    之前两种错法都会让一帧 NEC（~67.5ms）被凭空切成好几段、丢位、永远凑不满 32 位。
 * ========================================================================== */

#define IR_TPM          (FOSC_HZ / 12000UL)             /* tick / ms */
#define IR_TICKS_US(us) ((uint16_t)(((unsigned long)IR_TPM * (unsigned long)(us)) / 1000UL))

#define IR_LEAD_MIN     IR_TICKS_US(11900U)
#define IR_LEAD_MAX     IR_TICKS_US(15200U)
#define IR_ONE_MIN      IR_TICKS_US(1700U)
#define IR_ONE_MAX      IR_TICKS_US(3050U)
#define IR_ZERO_MIN     IR_TICKS_US(700U)
#define IR_ZERO_MAX     IR_TICKS_US(1500U)

/* 帧间空闲判定：≥20ms。大于引导窗口上限(15.2ms)，小于 NEC 帧间隔(~40ms)。
 * 按住不放时每 108ms 一个重复码，靠它把上一段收尾。 */
#define IR_GAP_TICKS    IR_TICKS_US(20000U)

#define IR_STATE_IDLE   0       /* 等引导码 */
#define IR_STATE_DATA   1       /* 收 32 个数据位 */

uint8_t ir_raw[4];

static uint8_t  s_state;
static uint8_t  s_bit;          /* 已收位数 0..32 */
static uint8_t  s_key;          /* 解码出的键值 */
static uint8_t  s_new;          /* 有新键未取走 */
static uint16_t s_last;         /* 上一次下降沿的 T0 低 16 位 */
static uint16_t s_last_wrap;    /* 上一次下降沿时的 T0 溢出次数 */
static uint16_t s_t0_wrap;      /* T0 溢出次数（T0 中断累加）→ 32 位时间轴的高 16 位 */

/* T0 溢出中断：只做累加（TF0 进中断时硬件自动清零；delay_ms 只读 T0 不碰 TF0） */
void t0_ovf_isr(void) interrupt 1
{
    s_t0_wrap++;
}

#if CFG_IR_DEBUG
/* ---- 原始边沿记录：调试用，一眼看出“有没有信号 / 信号长什么样” ---- */
#define IR_DBG_SCALE(x)   ((uint8_t)(((x) >> 7) > 255UL ? 255U : ((x) >> 7)))

uint8_t  ir_dbg_buf[IR_DBG_MAX];
uint8_t  ir_dbg_cnt;            /* 已录到的边沿数（录制中也会变） */
uint8_t  ir_dbg_done;           /* 1 = 一段已录完，可打印 */
uint16_t ir_edge_cnt;           /* 开机以来 INT2 触发次数 */
uint16_t ir_key_cnt;            /* 成功解出的键数 */
static uint8_t s_dbg_cap = 1;   /* 1=正在录；0=这一段已录完，等主循环取走 */

void ir_dbg_release(void)
{
    ir_dbg_done = 0;
    ir_dbg_cnt  = 0;
    s_dbg_cap   = 1;
}
#endif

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
    s_last_wrap = 0;
    s_t0_wrap = 0;
    ir_raw[0] = 0;
    ir_raw[1] = 0;
    ir_raw[2] = 0;
    ir_raw[3] = 0;

    ET0 = 1;                                  /* T0 溢出中断：扩展时间轴高位 */
    INTCLKO |= 0x10;                          /* EX2（INTCLKO.4）使能 INT2，下降沿 */
    EA = 1;
}

/* INT2 中断服务：只做“量间隔 + 推进状态机”，不做任何阻塞动作。
 * using 1：本 ISR 用寄存器组 1，不会覆盖主程序在组 0 里的寄存器。 */
void ir_isr(void) interrupt 10 using 1
{
    uint8_t  h;
    uint8_t  l;
    uint8_t  mask;
    uint16_t now;
    uint16_t w;
    uint32_t t_now;
    uint32_t t_last;
    uint32_t d;

    /* 安全读 (T0 溢出次数, TH0, TL0) 快照：
     * 关 ET0 短暂临界；期间若正好溢出（TF0=1），先把这次算上再重读，
     * 保证 w 与 now 是同一时刻的时间戳（T0 不可能在几 us 内溢出两次）。 */
    ET0 = 0;
    if (TF0)
    {
        TF0 = 0;
        s_t0_wrap++;
    }
    h = TH0;
    l = TL0;
    if (TF0 || TH0 != h)
    {
        if (TF0)
        {
            TF0 = 0;
            s_t0_wrap++;
        }
        h = TH0;
        l = TL0;
    }
    w = s_t0_wrap;
    ET0 = 1;

    now = (uint16_t)(((uint16_t)h << 8) | l);
    t_now  = ((uint32_t)w << 16) + (uint32_t)now;
    t_last = ((uint32_t)s_last_wrap << 16) + (uint32_t)s_last;
    d = t_now - t_last;                    /* 真正的 32 位时间差（tick） */
    s_last = now;
    s_last_wrap = w;

    if (d >= (uint32_t)IR_GAP_TICKS)       /* ≥20ms：真正的帧间空闲 */
    {
        s_state = IR_STATE_IDLE;
#if CFG_IR_DEBUG
        if (ir_dbg_cnt)
        {
            s_dbg_cap   = 0;       /* 这一段录完了，等主循环打印 */
            ir_dbg_done = 1;
        }
#endif
        return;
    }

#if CFG_IR_DEBUG
    ir_edge_cnt++;
    if (!s_dbg_cap)
    {
        /* 上一段还没被主循环取走，新边沿直接丢（只影响调试打印，不影响解码） */
    }
    else if (d >= (uint32_t)IR_LEAD_MIN && d <= (uint32_t)IR_LEAD_MAX)
    {
        ir_dbg_cnt = 0;            /* 新的一帧从引导码开始记 */
        ir_dbg_buf[ir_dbg_cnt++] = IR_DBG_SCALE(d);
    }
    else if (ir_dbg_cnt < IR_DBG_MAX)
    {
        ir_dbg_buf[ir_dbg_cnt++] = IR_DBG_SCALE(d);
    }
#endif

    if (d >= (uint32_t)IR_LEAD_MIN && d <= (uint32_t)IR_LEAD_MAX)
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
    if (d >= (uint32_t)IR_ONE_MIN && d <= (uint32_t)IR_ONE_MAX)
    {
        ir_raw[s_bit >> 3] |= mask;
    }
    else if (d >= (uint32_t)IR_ZERO_MIN && d <= (uint32_t)IR_ZERO_MAX)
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
#if CFG_IR_DEBUG
            ir_key_cnt++;
#endif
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
