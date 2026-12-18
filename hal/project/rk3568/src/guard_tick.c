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
#include "guard_dht11.h"
#include "hal_saradc.h"
#include "hal_pwm.h"
#include "hal_bsp.h"
#include "guard_modbus.h"
#include "guard_ipc.h"

#define GUARD_TIMER3_COUNT       (240000U)
#define GUARD_PRINT_INTERVAL     (100U)
#define GUARD_LED_NORMAL_INTERVAL  (50U)
#define GUARD_LED_WARNING_INTERVAL (10U)

/* DHT11 真实传感器阈值与采样周期。 */
#define GUARD_DHT_INTERVAL       (200U)
static uint16_t g_temp_warning = 25U;
static uint16_t g_temp_fault = 28U;
#define GUARD_DHT_FAIL_LIMIT     (3U)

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
static uint32_t g_next_dht_tick = GUARD_DHT_INTERVAL;
static uint32_t g_dht_finish_tick = 0;
static uint32_t g_heartbeat = 0;
static uint32_t g_phase_min = 0xFFFFFFFFU;
static uint32_t g_phase_max = 0;
static uint64_t g_phase_sum = 0;
static uint32_t g_phase_n = 0;
static uint8_t g_dht_humidity = 0;
static uint8_t g_dht_temperature = 0;
static uint32_t g_dht_fail_count = 0;
static uint32_t g_dht_valid = 0;
static uint32_t g_key_fault = 0;
static uint32_t g_key_candidate = 0;
static uint32_t g_key_stable = 0;
static uint32_t g_key_reported = 0;
#define GUARD_BUZZER_ENABLE (1U)
static struct PWM_HANDLE g_buzzer_handle;
static uint32_t g_beep_until_tick = 0;
static uint32_t g_beep_count = 0;
static uint32_t g_beep_next_tick = 0;
static void GuardBuzzer_Beep(uint32_t tick, uint32_t count);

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

    printf("tick=%lu state %s->%s reason=%s\n",
           (unsigned long)tick,
           GuardState_Name(g_guard_state),
           GuardState_Name(new_state),
           reason);

    g_guard_state = new_state;
    g_state_since_tick = tick;
    if (new_state == GUARD_STATE_FAULT_LATCHED) GuardBuzzer_Beep(tick, 3U);
    else if (new_state == GUARD_STATE_WARNING) GuardBuzzer_Beep(tick, 1U);
}

/*
 * 人工清除请求。将来由 Linux 经 RPMsg 下发时，只替换调用方，
 * “无故障 + 人工确认”的双条件语义保持不变。
 */
static void Guard_RequestClear(uint32_t tick, uint32_t fault_present)
{
    if (g_guard_state != GUARD_STATE_FAULT_LATCHED) {
        printf("tick=%lu clear ignored: state=%s\n",
               (unsigned long)tick,
               GuardState_Name(g_guard_state));
        return;
    }

    if (fault_present != 0U) {
        printf("tick=%lu clear rejected: fault still present\n",
               (unsigned long)tick);
        return;
    }

    printf("tick=%lu clear accepted: FAULT_LATCHED->NORMAL\n",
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



/* 蜂鸣器 B1: GPIO3_B5/PWM10_M0 = PWM2 channel 2, 2kHz 方波。 */
static void GuardBuzzer_Init(void)
{
    struct HAL_PWM_CONFIG cfg = {
        .channel = 2, .periodNS = 500000, .dutyNS = 50000,
        .polarity = true,
    };
    HAL_PINCTRL_SetIOMUX(GPIO_BANK3, GPIO_PIN_B5, PIN_CONFIG_MUX_FUNC5);
    HAL_PINCTRL_IOFuncSelForPWM10(IOFUNC_SEL_M0);
    HAL_PWM_Init(&g_buzzer_handle, g_pwm2Dev.pReg, 100000000);
    HAL_CRU_ClkSetFreq(g_pwm2Dev.clkID, 100000000);
    HAL_PWM_SetConfig(&g_buzzer_handle, 2, &cfg);
    HAL_PWM_Disable(&g_buzzer_handle, 2);
}

static void GuardBuzzer_Beep(uint32_t tick, uint32_t count)
{
#if GUARD_BUZZER_ENABLE
    g_beep_count = count;
    g_beep_next_tick = tick;
    g_beep_until_tick = 0;
#else
    (void)tick; (void)count;
#endif
}

static void GuardBuzzer_Step(uint32_t tick)
{
    if (g_beep_until_tick != 0U && tick >= g_beep_until_tick) {
        HAL_PWM_Disable(&g_buzzer_handle, 2);
        g_beep_until_tick = 0;
        g_beep_next_tick = tick + 10U;
    }
    if (g_beep_count != 0U && g_beep_until_tick == 0U &&
        tick >= g_beep_next_tick) {
        HAL_PWM_Enable(&g_buzzer_handle, 2, HAL_PWM_CONTINUOUS);
        g_beep_until_tick = tick + 10U;
        g_beep_count--;
    }
}

/* SARADC_VIN0 按键: HOME=457 故障注入, BACK=683 人工清除。 */
static uint32_t GuardKey_Read(void)
{
    uint32_t val, key = 0;
    HAL_SARADC_Start(SARADC, SARADC_POL_MOD, 0);
    HAL_DelayUs(100);
    val = HAL_SARADC_GetRaw(SARADC, 0);
    HAL_SARADC_Stop(SARADC);
    if (val > 350U && val < 560U) key = 1U;       /* HOME */
    else if (val >= 560U && val < 820U) key = 2U; /* BACK */
    return key;
}

static void GuardKey_Step(uint32_t tick, uint32_t fault_present)
{
    uint32_t key;
    if ((tick % 5U) != 0U) return;
    key = GuardKey_Read();
    if (key == g_key_candidate) {
        if (g_key_stable < 3U) g_key_stable++;
    } else {
        g_key_candidate = key;
        g_key_stable = 1U;
    }
    if (g_key_stable < 3U || key == g_key_reported) return;
    g_key_reported = key;
    if (key == 1U) {
        g_key_fault = 1U;
        printf("tick=%lu key HOME: fault injected (key)\n",
               (unsigned long)tick);
    } else if (key == 2U) {
        printf("tick=%lu key BACK: clear requested\n",
               (unsigned long)tick);
        if (fault_present == 0U) g_key_fault = 0U;
        Guard_RequestClear(tick, fault_present);
    }
}

/*
 * 每拍顺序固定：采样真实传感器 -> 状态迁移 -> LED 输出。
 * 故障优先级高于预警；FAULT_LATCHED 不因故障消失自动退出，
 * 人工清除由按键（节点 H2）触发。
 */
static void GuardState_Step(uint32_t tick)
{
    {
        uint32_t phase = GUARD_TIMER3_COUNT -
            (uint32_t)HAL_TIMER_GetCount(TIMER3);
        if (phase < GUARD_TIMER3_COUNT) {
            if (phase < g_phase_min) g_phase_min = phase;
            if (phase > g_phase_max) g_phase_max = phase;
            g_phase_sum += phase;
            g_phase_n++;
        }
    }
    uint32_t warning_present = 0U;
    uint32_t fault_present = 0U;
    const char *fault_reason = "over_temperature";

    if (g_dht_finish_tick == 0U && tick >= g_next_dht_tick) {
        GuardDHT11_Start();
        g_dht_finish_tick = tick + 3U;
    }
    if (g_dht_finish_tick != 0U && tick >= g_dht_finish_tick) {
        uint8_t hum = 0, temp = 0;
        int ret = GuardDHT11_Finish(&hum, &temp);
        g_dht_finish_tick = 0;
        g_next_dht_tick = tick + GUARD_DHT_INTERVAL;
        if (ret == 0) {
            g_dht_humidity = hum;
            g_dht_temperature = temp;
            g_dht_fail_count = 0;
            g_dht_valid = 1U;
            printf("tick=%lu DHT11 humidity=%u%% temperature=%uC\n",
                   (unsigned long)tick, hum, temp);
        } else {
            g_dht_fail_count++;
            printf("tick=%lu DHT11 read failed ret=%d fail_count=%lu\n",
                   (unsigned long)tick, ret,
                   (unsigned long)g_dht_fail_count);
        }
    }

    GuardModbus_Step(tick);
    GuardIPC_Step(tick);
    GuardKey_Step(tick, (g_dht_valid != 0U &&
                         g_dht_temperature >= g_temp_fault) ? 1U : 0U);

    if (GuardModbus_Offline()) {
        fault_present = 1U;
        fault_reason = "modbus_offline";
    } else if (g_key_fault != 0U) {
        fault_present = 1U;
        fault_reason = "key_injected";
    } else if (g_dht_fail_count >= GUARD_DHT_FAIL_LIMIT) {
        fault_present = 1U;
        fault_reason = "sensor_offline";
    } else if (g_dht_valid != 0U) {
        if (g_dht_temperature >= g_temp_fault) {
            fault_present = 1U;
        } else if (g_dht_temperature >= g_temp_warning) {
            warning_present = 1U;
        }
    }

    if (fault_present != 0U) {
        GuardState_Enter(GUARD_STATE_FAULT_LATCHED, tick, fault_reason);
    } else if (g_guard_state == GUARD_STATE_FAULT_LATCHED) {
        /* 故障消失仍锁定，等待人工清除。 */
    } else if (warning_present != 0U) {
        GuardState_Enter(GUARD_STATE_WARNING, tick, "temperature_warning");
    } else {
        GuardState_Enter(GUARD_STATE_NORMAL, tick, "temperature_normal");
    }

    GuardLED_Update(tick);
    GuardBuzzer_Step(tick);
}

/* 初始化 LED、TIMER3 和对应的 GIC 中断。 */
HAL_Status GuardTick_Init(void)
{
    GuardBuzzer_Init();
    GuardModbus_Init();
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
        g_heartbeat++;
        printf("heartbeat=%lu tick=%lu state=%s missed=%lu phase_us min=%lu max=%lu avg=%lu n=%lu\n",
               (unsigned long)g_heartbeat,
               (unsigned long)current_tick,
               GuardState_Name(g_guard_state),
               (unsigned long)g_missed_ticks,
               (unsigned long)(g_phase_min / 24U),
               (unsigned long)(g_phase_max / 24U),
               (unsigned long)(g_phase_n ? (g_phase_sum / g_phase_n / 24U) : 0U),
               (unsigned long)g_phase_n);

        g_next_print_tick = current_tick + GUARD_PRINT_INTERVAL;
    }
}

void GuardTick_GetSnapshot(GuardSnapshot *out)
{
    out->tick = g_tick;
    out->temp_c = g_dht_temperature;
    out->humidity = g_dht_humidity;
    out->state = (uint8_t)g_guard_state;
    out->modbus_fail = (uint16_t)GuardModbus_TimeoutCount();
}
int GuardTick_SetThresholds(uint16_t warn_c, uint16_t fault_c)
{
    if (warn_c < 5U || fault_c <= warn_c || fault_c > 80U) return -1;
    g_temp_warning = warn_c;
    g_temp_fault = fault_c;
    printf("config thresholds warn=%u fault=%u\n", warn_c, fault_c);
    return 0;
}
