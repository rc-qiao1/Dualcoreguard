/* SPDX-License-Identifier: BSD-3-Clause */

#include <stdint.h>
#include <stdio.h>

#include "hal_base.h"
#include "hal_timer.h"
#include "hal_gic.h"
#include "hal_irq_handler.h"
#include "hal_gpio.h"
#include "hal_pinctrl.h"

#include "guard_tick.h"

#define GUARD_TIMER3_COUNT       (240000U)
#define GUARD_PRINT_INTERVAL     (100U)
#define GUARD_LED_NORMAL_INTERVAL  (50U)
#define GUARD_LED_WARNING_INTERVAL (10U)

/* 节点 G 模拟注入时间线，单位为 10ms Tick。 */
#define GUARD_SIM_WARNING_START  (500U)
#define GUARD_SIM_FAULT_START    (1000U)
#define GUARD_SIM_CLEAR_REJECT   (1500U)
#define GUARD_SIM_FAULT_END      (1600U)
#define GUARD_SIM_CLEAR_ACCEPT   (2000U)

typedef enum {
    GUARD_STATE_NORMAL = 0,
    GUARD_STATE_WARNING,
    GUARD_STATE_FAULT_LATCHED,
} GuardState;

/* ISR 与主循环共享的 Tick 计数器。 */
static volatile uint32_t g_tick = 0;

/* 主循环维护 LED 当前电平。 */
static eGPIO_pinLevel g_led_level = GPIO_LOW;

/* 主循环上一次处理到的 Tick。 */
static uint32_t g_last_tick = 0;

/* 主循环未逐拍处理的 Tick 数。 */
static uint32_t g_missed_ticks = 0;

/* 下一次打印统计信息的 Tick 阈值。 */
static uint32_t g_next_print_tick = GUARD_PRINT_INTERVAL;

/* 故障状态机状态，仅由主循环访问。 */
static GuardState g_guard_state = GUARD_STATE_NORMAL;
static uint32_t g_state_since_tick = 0;
static uint32_t g_clear_reject_done = 0;
static uint32_t g_clear_accept_done = 0;
static uint32_t g_fault_gone_logged = 0;

/* 初始化 LED9：GPIO0_B7。 */
static HAL_Status GuardTick_LED_Init(void)
{
    HAL_Status ret;

    ret = HAL_PINCTRL_SetIOMUX(GPIO_BANK0,
                               GPIO_PIN_B7,
                               PIN_CONFIG_MUX_FUNC0);
    if (ret != HAL_OK) {
        return ret;
    }

    ret = HAL_GPIO_SetPinDirection(GPIO0, GPIO_PIN_B7, GPIO_OUT);
    if (ret != HAL_OK) {
        return ret;
    }

    ret = HAL_GPIO_SetPinLevel(GPIO0, GPIO_PIN_B7, GPIO_LOW);
    if (ret != HAL_OK) {
        return ret;
    }

    g_led_level = GPIO_LOW;

    return HAL_OK;
}

/* TIMER3 ISR：清中断、结束 GIC 中断并累计 Tick。 */
static HAL_Status GuardTick_TIMER3_IRQHandler(uint32_t irq, void *args)
{
    HAL_Status timer_ret;

    (void)irq;
    (void)args;

    /* 先清除 TIMER3 的中断状态。 */
    timer_ret = HAL_TIMER_ClrInt(TIMER3);

    /* 无论 Timer 清除是否成功，都结束本次 GIC 中断。 */
    HAL_GIC_EndOfInterrupt(TIMER3_IRQn);

    /* 清中断失败时不累计 Tick，避免产生虚假计数。 */
    if (timer_ret != HAL_OK) {
        return timer_ret;
    }

    g_tick++;

    return HAL_OK;
}


static const char *GuardState_Name(GuardState state)
{
    switch (state) {
    case GUARD_STATE_NORMAL:
        return "NORMAL";
    case GUARD_STATE_WARNING:
        return "WARNING";
    case GUARD_STATE_FAULT_LATCHED:
        return "FAULT_LATCHED";
    default:
        return "UNKNOWN";
    }
}

static void GuardState_Enter(GuardState new_state,
                             uint32_t tick,
                             const char *reason)
{
    if (g_guard_state == new_state) {
        return;
    }

    printf("tick=%lu state %s->%s reason=%s (simulated)\n",
           (unsigned long)tick,
           GuardState_Name(g_guard_state),
           GuardState_Name(new_state),
           reason);

    g_guard_state = new_state;
    g_state_since_tick = tick;
}

/*
 * 人工清除请求。将来由 Linux 经 RPMsg 下发时，只替换调用方，
 * “无故障 + 人工确认”的双条件语义保持不变。
 */
static void Guard_RequestClear(uint32_t tick, uint32_t fault_present)
{
    if (g_guard_state != GUARD_STATE_FAULT_LATCHED) {
        printf("tick=%lu clear ignored: state=%s (simulated)\n",
               (unsigned long)tick,
               GuardState_Name(g_guard_state));
        return;
    }

    if (fault_present != 0U) {
        printf("tick=%lu clear rejected: fault still present (simulated)\n",
               (unsigned long)tick);
        return;
    }

    printf("tick=%lu clear accepted: FAULT_LATCHED->NORMAL (simulated)\n",
           (unsigned long)tick);
    g_guard_state = GUARD_STATE_NORMAL;
    g_state_since_tick = tick;
}

static void GuardLED_Update(uint32_t tick)
{
    eGPIO_pinLevel level;
    uint32_t elapsed;
    uint32_t interval;

    if (g_guard_state == GUARD_STATE_FAULT_LATCHED) {
        level = GPIO_HIGH;
    } else {
        interval = (g_guard_state == GUARD_STATE_WARNING) ?
                   GUARD_LED_WARNING_INTERVAL :
                   GUARD_LED_NORMAL_INTERVAL;
        elapsed = tick - g_state_since_tick;
        level = (((elapsed / interval) & 1U) != 0U) ?
                GPIO_HIGH : GPIO_LOW;
    }

    if (level != g_led_level) {
        g_led_level = level;
        HAL_GPIO_SetPinLevel(GPIO0, GPIO_PIN_B7, g_led_level);
    }
}

/*
 * 每拍顺序固定：采样模拟输入 -> 处理清除请求 -> 状态迁移 -> LED 输出。
 * 故障优先级高于预警；FAULT_LATCHED 不因故障消失自动退出。
 */
static void GuardState_Step(uint32_t tick)
{
    uint32_t warning_present;
    uint32_t fault_present;

    warning_present =
        (tick >= GUARD_SIM_WARNING_START &&
         tick < GUARD_SIM_FAULT_START) ? 1U : 0U;
    fault_present =
        (tick >= GUARD_SIM_FAULT_START &&
         tick < GUARD_SIM_FAULT_END) ? 1U : 0U;

    if (tick >= GUARD_SIM_CLEAR_REJECT &&
        g_clear_reject_done == 0U) {
        g_clear_reject_done = 1U;
        Guard_RequestClear(tick, fault_present);
    }

    if (tick >= GUARD_SIM_CLEAR_ACCEPT &&
        g_clear_accept_done == 0U) {
        g_clear_accept_done = 1U;
        Guard_RequestClear(tick, fault_present);
    }

    if (fault_present != 0U) {
        GuardState_Enter(GUARD_STATE_FAULT_LATCHED,
                         tick,
                         "fault_injected");
    } else if (g_guard_state == GUARD_STATE_FAULT_LATCHED) {
        if (tick >= GUARD_SIM_FAULT_END &&
            g_fault_gone_logged == 0U) {
            g_fault_gone_logged = 1U;
            printf("tick=%lu fault cleared but state remains "
                   "FAULT_LATCHED (simulated)\n",
                   (unsigned long)tick);
        }
    } else if (warning_present != 0U) {
        GuardState_Enter(GUARD_STATE_WARNING,
                         tick,
                         "warning_injected");
    } else {
        GuardState_Enter(GUARD_STATE_NORMAL,
                         tick,
                         "warning_cleared");
    }

    GuardLED_Update(tick);
}

/* 初始化 LED、TIMER3 和对应的 GIC 中断。 */
HAL_Status GuardTick_Init(void)
{
    HAL_Status ret;

    ret = GuardTick_LED_Init();
    if (ret != HAL_OK) {
        printf("GuardTick: LED init failed, ret=%d\n", ret);
        return ret;
    }

    /* 注册 TIMER3 的中断服务函数。 */
    ret = HAL_IRQ_HANDLER_SetIRQHandler(TIMER3_IRQn,
                                        GuardTick_TIMER3_IRQHandler,
                                        NULL);
    if (ret != HAL_OK) {
        printf("GuardTick: IRQ handler register failed, ret=%d\n", ret);
        return ret;
    }

    /* 配置 TIMER3 为自由运行模式。 */
    ret = HAL_TIMER_Init(TIMER3, TIMER_FREE_RUNNING);
    if (ret != HAL_OK) {
        printf("GuardTick: timer init failed, ret=%d\n", ret);
        return ret;
    }

    /* 24MHz × 10ms = 240000 个时钟周期。 */
    ret = HAL_TIMER_SetCount(TIMER3, GUARD_TIMER3_COUNT);
    if (ret != HAL_OK) {
        printf("GuardTick: timer set count failed, ret=%d\n", ret);
        return ret;
    }

    /* 清除可能残留的中断状态。 */
    ret = HAL_TIMER_ClrInt(TIMER3);
    if (ret != HAL_OK) {
        printf("GuardTick: clear pending failed, ret=%d\n", ret);
        return ret;
    }

    /* 使能 TIMER3 对应的 GIC 中断。 */
    ret = HAL_GIC_Enable(TIMER3_IRQn);
    if (ret != HAL_OK) {
        printf("GuardTick: GIC enable failed, ret=%d\n", ret);
        return ret;
    }

    /* 最后启动定时器及其中断。 */
    ret = HAL_TIMER_Start_IT(TIMER3);
    if (ret != HAL_OK) {
        printf("GuardTick: timer start failed, ret=%d\n", ret);
        return ret;
    }

    printf("GuardTick: TIMER3 started, period=10ms\n");

    return HAL_OK;
}

/* 获取 ISR 累计的 Tick 数。 */
uint32_t GuardTick_Get(void)
{
    return g_tick;
}

/* 在主循环中调用，不要在 ISR 中调用。 */
void GuardTick_Process(void)
{
    uint32_t current_tick;
    uint32_t previous_tick;
    uint32_t delta;
    uint32_t tick;

    current_tick = GuardTick_Get();
    previous_tick = g_last_tick;
    delta = current_tick - previous_tick;

    if (delta == 0U) {
        return;
    }

    /* 记录主循环没有逐拍处理的 Tick。 */
    if (delta > 1U) {
        g_missed_ticks += delta - 1U;
    }

    /*
     * 即使主循环偶尔跨过多个 Tick，也逐拍推进状态机，
     * 保证 1500/2000 的一次性清除事件不会被跳过。
     */
    for (tick = previous_tick + 1U; tick <= current_tick; tick++) {
        GuardState_Step(tick);
    }

    g_last_tick = current_tick;

    /* 到达打印阈值时输出统计信息。 */
    if (current_tick >= g_next_print_tick) {
        printf("GuardTick: tick=%lu missed=%lu\n",
               (unsigned long)current_tick,
               (unsigned long)g_missed_ticks);

        g_next_print_tick = current_tick + GUARD_PRINT_INTERVAL;
    }
}
