#ifndef __RELAY_H__
#define __RELAY_H__

/* ============================================================================
 * relay.h — 4 路继电器业务层（PCF8574 的 P0~P3，写 1 = 光耦导通 = 继电器吸合）
 *
 * 设计要点：所有操作只改“影子状态”，真正的 I2C 写在 relay_poll() 里完成。
 *   - 主循环每轮调 relay_poll()，脏了就刷，写失败自动隔一会儿重试；
 *   - 流水灯/自检这类需要立刻生效的动作，内部用 relay_commit() 同步刷；
 *   - 这样即使某次 I2C 被干扰打断，状态也不会永久错位（开关量最怕这个）。
 * ========================================================================== */

#include "board.h"

#define RELAY_NUM          4
#define RELAY_MASK         0x0F        /* PCF8574 的 P0..P3 */
#define RELAY_STEP_MS      300         /* 流水灯 / 自检每步时长 */
#define RELAY_RETRY_LOOPS  20000U      /* 写失败后隔多少次主循环再试（≈100ms）*/
#define RELAY_VERIFY_LOOPS 30000U      /* 空闲时每隔多少次主循环回读校验一次 */

bit  relay_init(void);                 /* 写 0x00 全断开并回读校验，1=总线正常 */
void relay_poll(void);                 /* 主循环调用 */
bit  relay_flush(void);                /* 立刻把影子写进 PCF8574，1=成功 */

void relay_set(uint8_t ch, uint8_t on);   /* ch = 1..4 */
void relay_toggle(uint8_t ch);
void relay_all_on(void);
void relay_all_off(void);
void relay_toggle_all(void);

/* 返回当前影子状态：bit0..bit3 = CH1..CH4，1=吸合。
 * 只有调试输出会用它，CFG_DEBUG_UART=0 时整段不编译（否则会报 L16）。 */
#if CFG_DEBUG_UART
uint8_t relay_state(void);
#endif

/* 旧工程（51_high_voltage_isolator）的业务动作，语义完全保留 */
void relay_run_light_on(void);         /* 全断 → 逐路吸合 */
void relay_run_light_off(void);        /* 全吸合 → 逐路断开 */

#if CFG_RELAY_SELF_TEST
void relay_self_check(void);           /* 逐路自检（默认不编译，见 board.h）*/
#endif

#endif /* __RELAY_H__ */
