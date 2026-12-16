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
#define GUARD_LED_INTERVAL       (50U)
#define GUARD_PRINT_INTERVAL     (100U)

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
    uint32_t old_slot;
    uint32_t new_slot;

    current_tick = GuardTick_Get();
    previous_tick = g_last_tick;

    /* 计算本次主循环调用期间新增的 Tick 数。 */
    delta = current_tick - previous_tick;

    if (delta == 0U) {
        return;
    }

    /* 记录主循环没有逐拍处理的 Tick。 */
    if (delta > 1U) {
        g_missed_ticks += delta - 1U;
    }

    /* 计算本次跨过了多少个 LED 翻转边界。 */
    old_slot = previous_tick / GUARD_LED_INTERVAL;
    new_slot = current_tick / GUARD_LED_INTERVAL;

    /* 跨过奇数个边界，LED 最终电平才需要翻转。 */
    if (((new_slot - old_slot) & 1U) != 0U) {
        if (g_led_level == GPIO_LOW) {
            g_led_level = GPIO_HIGH;
        } else {
            g_led_level = GPIO_LOW;
        }

        HAL_GPIO_SetPinLevel(GPIO0, GPIO_PIN_B7, g_led_level);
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
