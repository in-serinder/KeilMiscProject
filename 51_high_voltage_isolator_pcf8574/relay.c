#include "board.h"
#include "relay.h"
#include "pcf8574.h"
#include "delay.h"

/* ============================================================================
 * relay.c — 影子状态 + 脏标志 + 失败重试
 * ========================================================================== */

static uint8_t s_state;        /* bit0..3 = CH1..CH4 */
static uint8_t s_dirty;        /* 影子与片子不一致 */
static uint16_t s_retry;       /* 写失败后的冷却计数 */
static uint16_t s_chk;         /* 空闲回读校验的计数 */

bit relay_flush(void)
{
    return pcf_write((uint8_t)(s_state & RELAY_MASK));
}

/* 立即写入；失败则保留脏标志，交给 relay_poll 重试 */
static void relay_commit(void)
{
    if (relay_flush())
    {
        s_dirty = 0;
        s_retry = 0;
        s_chk = 0;
    }
    else
    {
        s_dirty = 1;
        s_retry = RELAY_RETRY_LOOPS;
    }
}

bit relay_init(void)
{
    s_state = 0x00;
    s_dirty = 0;
    s_retry = 0;
    s_chk = 0;

    if (!pcf_init())                       /* 上电第一件事：全部断开 */
    {
        s_dirty = 1;
        s_retry = RELAY_RETRY_LOOPS;
        return 0;
    }

    /* 校验 8 个口确实被强驱动为低（传 0x00 → 校验全部位）*/
    return pcf_verify_low(0x00);
}

void relay_poll(void)
{
    if (s_dirty)
    {
        if (s_retry)
        {
            s_retry--;
            return;
        }
        relay_commit();
        return;
    }

    if (s_retry)
    {
        s_retry--;
        return;
    }

    /* 空闲时的回读巡检：只要“本该断开的通道”读回不是 0，
     * 说明某次写被总线干扰写坏了，立刻按影子重写一遍。
     * （写 1 的位靠弱上拉，会被光耦 LED 拉偏，所以从不校验）*/
    s_chk++;
    if (s_chk < RELAY_VERIFY_LOOPS)
    {
        return;
    }
    s_chk = 0;
    if (!pcf_verify_low(s_state))
    {
        s_dirty = 1;
    }
}

void relay_set(uint8_t ch, uint8_t on)
{
    uint8_t m;

    if (ch < 1U || ch > (uint8_t)RELAY_NUM)
    {
        return;
    }
    m = (uint8_t)(1U << (ch - 1U));
    if (on)
    {
        s_state |= m;
    }
    else
    {
        s_state &= (uint8_t)~m;
    }
    s_dirty = 1;
}

void relay_toggle(uint8_t ch)
{
    uint8_t m;

    if (ch < 1U || ch > (uint8_t)RELAY_NUM)
    {
        return;
    }
    m = (uint8_t)(1U << (ch - 1U));
    relay_set(ch, (s_state & m) ? 0U : 1U);
}

void relay_all_on(void)
{
    s_state |= (uint8_t)RELAY_MASK;
    s_dirty = 1;
}

void relay_all_off(void)
{
    s_state &= (uint8_t)~RELAY_MASK;
    s_dirty = 1;
}

void relay_toggle_all(void)
{
    s_state ^= (uint8_t)RELAY_MASK;
    s_dirty = 1;
}

#if CFG_DEBUG_UART
uint8_t relay_state(void)
{
    return (uint8_t)(s_state & RELAY_MASK);
}
#endif

/* 全断 → 逐路吸合（旧工程“上/下键”的动作） */
void relay_run_light_on(void)
{
    uint8_t i;

    relay_all_off();
    relay_commit();
    delay_ms(RELAY_STEP_MS);

    for (i = 1; i <= (uint8_t)RELAY_NUM; i++)
    {
        relay_set(i, 1);
        relay_commit();
        delay_ms(RELAY_STEP_MS);
    }
}

/* 全吸合 → 逐路断开（旧工程“左/右键”的动作） */
void relay_run_light_off(void)
{
    uint8_t i;

    relay_all_on();
    relay_commit();
    delay_ms(RELAY_STEP_MS);

    for (i = (uint8_t)RELAY_NUM; i >= 1U; i--)
    {
        relay_set(i, 0);
        relay_commit();
        delay_ms(RELAY_STEP_MS);
    }
}

#if CFG_RELAY_SELF_TEST
/* 逐路自检：正走一遍 + 反走一遍 + 全开全断各一次 */
void relay_self_check(void)
{
    uint8_t i;

    for (i = 1; i <= (uint8_t)RELAY_NUM; i++)
    {
        relay_set(i, 1);
        relay_commit();
        delay_ms(RELAY_STEP_MS);
        relay_set(i, 0);
        relay_commit();
        delay_ms(RELAY_STEP_MS);
    }
    for (i = (uint8_t)RELAY_NUM; i >= 1U; i--)
    {
        relay_set(i, 1);
        relay_commit();
        delay_ms(RELAY_STEP_MS);
        relay_set(i, 0);
        relay_commit();
        delay_ms(RELAY_STEP_MS);
    }
    relay_all_on();
    relay_commit();
    delay_ms(RELAY_STEP_MS);
    relay_all_off();
    relay_commit();
    delay_ms(RELAY_STEP_MS);
}
#endif
