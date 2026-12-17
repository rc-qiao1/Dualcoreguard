
/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Copyright (c) 2022 Rockchip Electronics Co., Ltd.
 */

#include "hal_bsp.h"
#include "hal_base.h"
#include "task_ipc.h"

#include "test_gpio.h"
#include "test_pwm.h"
#include "test_uart.h"
#include "test_spi.h"
#include "guard_tick.h"
#include "guard_dht11.h"

/********************* Private Structure Definition **************************/

static struct GIC_AMP_IRQ_INIT_CFG irqsConfig[] = {
#ifdef HAL_GIC_WAIT_LINUX_INIT_ENABLED
    GIC_AMP_IRQ_CFG_ROUTE(AMP_CPUOFF_REQ_IRQ(3), 0xd0, CPU_GET_AFFINITY(3, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(TIMER3_IRQn, 0xd0, CPU_GET_AFFINITY(3, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(UART7_IRQn, 0xd0, CPU_GET_AFFINITY(3, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(222, 0xd0, CPU_GET_AFFINITY(3, 0)),
#ifdef HAL_GIC_PREEMPT_FEATURE_ENABLED
    GIC_AMP_IRQ_CFG_ROUTE(GIC_TOUCH_REQ_IRQ(3), 0xd0, CPU_GET_AFFINITY(3, 0)),
#endif
#else
    GIC_AMP_IRQ_CFG_ROUTE(AMP_CPUOFF_REQ_IRQ(0), 0xd0, CPU_GET_AFFINITY(0, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(AMP_CPUOFF_REQ_IRQ(1), 0xd0, CPU_GET_AFFINITY(1, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(AMP_CPUOFF_REQ_IRQ(2), 0xd0, CPU_GET_AFFINITY(2, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(AMP_CPUOFF_REQ_IRQ(3), 0xd0, CPU_GET_AFFINITY(3, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(TIMER3_IRQn, 0xd0, CPU_GET_AFFINITY(3, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(UART7_IRQn, 0xd0, CPU_GET_AFFINITY(3, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(222, 0xd0, CPU_GET_AFFINITY(3, 0)),

#ifdef HAL_GIC_PREEMPT_FEATURE_ENABLED
    GIC_AMP_IRQ_CFG_ROUTE(GIC_TOUCH_REQ_IRQ(0), 0xd0, CPU_GET_AFFINITY(0, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(GIC_TOUCH_REQ_IRQ(1), 0xd0, CPU_GET_AFFINITY(1, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(GIC_TOUCH_REQ_IRQ(2), 0xd0, CPU_GET_AFFINITY(2, 0)),
    GIC_AMP_IRQ_CFG_ROUTE(GIC_TOUCH_REQ_IRQ(3), 0xd0, CPU_GET_AFFINITY(3, 0)),
#endif
#endif

    GIC_AMP_IRQ_CFG_ROUTE(0, 0, 0),   /* sentinel */
};

static struct GIC_IRQ_AMP_CTRL irqConfig = {
    .cpuAff = CPU_GET_AFFINITY(0, 0),
    .defPrio = 0xd0,
    .defRouteAff = CPU_GET_AFFINITY(0, 0),
    .irqsCfg = &irqsConfig[0],
};

/********************* Private Variable Definition ***************************/

/* 默认主核使用 UART2，远程核使用 UART4。 */
static struct UART_REG *pUart = UART4;

/********************* Private Function Definition ***************************/

static void HAL_IOMUX_Uart4M1Config(void)
{
    /* UART4 M1 RX-3B1 TX-3B2 */
    HAL_PINCTRL_SetIOMUX(GPIO_BANK3,
                         GPIO_PIN_B1 |
                         GPIO_PIN_B2,
                         PIN_CONFIG_MUX_FUNC4);
    HAL_PINCTRL_IOFuncSelForUART4(IOFUNC_SEL_M1);
}

/********************* Public Function Definition ****************************/

#ifdef __GNUC__
int _write(int fd, char *ptr, int len);
#else
int fputc(int ch, FILE *f);
#endif

#ifdef __GNUC__
int _write(int fd, char *ptr, int len)
{
    int i = 0;

    if (fd > 2) {
        return -1;
    }

    while (*ptr && (i < len)) {
        if (*ptr == '\n') {
            HAL_UART_SerialOutChar(pUart, '\r');
        }
        HAL_UART_SerialOutChar(pUart, *ptr);
        i++;
        ptr++;
    }

    return i;
}
#else
int fputc(int ch, FILE *f)
{
    if (ch == '\n') {
        HAL_UART_SerialOutChar(pUart, '\r');
    }

    HAL_UART_SerialOutChar(pUart, (char)ch);

    return 0;
}
#endif

int rk_printf(const char *fmt, ...)
{
    va_list args;
    uint64_t cnt64;
    uint32_t cpu_id, sec, ms, us;

    HAL_SPINLOCK_Lock(RK_PRINTF_SPINLOCK_ID);

    cpu_id = HAL_CPU_TOPOLOGY_GetCurrentCpuId();
    /* SYS_TIMER is 24MHz */
    cnt64 = HAL_GetSysTimerCount();
    us = (uint32_t)((cnt64 / (PLL_INPUT_OSC_RATE / 1000000)) % 1000);
    ms = (uint32_t)((cnt64 / (PLL_INPUT_OSC_RATE / 1000)) % 1000);
    sec = (uint32_t)(cnt64 / PLL_INPUT_OSC_RATE);
    printf("[(%d) %d.%03d.%03d]", cpu_id, sec, ms, us);

    va_start(args, fmt);
    vprintf(fmt, args);
    va_end(args);

    HAL_SPINLOCK_Unlock(RK_PRINTF_SPINLOCK_ID);

    return 0;
}

/************************************************/
/*                    MAIN                      */
/************************************************/
void main(void)
{
#ifdef HAL_SPINLOCK_MODULE_ENABLED
    uint32_t ownerID;
#endif
    uint32_t cpu_id, irq;
    HAL_Status ret;

    struct HAL_UART_CONFIG hal_uart_config = {
        .baudRate = UART_BR_115200,
        .dataBit = UART_DATA_8B,
        .stopBit = UART_ONE_STOPBIT,
        .parity = UART_PARITY_DISABLE,
    };

    /* HAL BASE Init */
    HAL_Init();

    /* BSP Init */
    BSP_Init();

    /* Interrupt Init */
    HAL_GIC_Init(&irqConfig);

    HAL_IOMUX_Uart4M1Config();
    HAL_UART_Init(&g_uart4Dev, &hal_uart_config);

    /* SPINLOCK Init */
#ifdef HAL_SPINLOCK_MODULE_ENABLED
    ownerID = HAL_CPU_TOPOLOGY_GetCurrentCpuId() << 1 | 1;
    HAL_SPINLOCK_Init(ownerID);
#endif

    /* CPU Off Support */
    cpu_id = HAL_CPU_TOPOLOGY_GetCurrentCpuId();
    irq = AMP_CPUOFF_REQ_IRQ(cpu_id);
    HAL_IRQ_HANDLER_SetIRQHandler(irq, HAL_SMCCC_SIP_AmpCpuOffIrqHandler, NULL);
    HAL_GIC_Enable(irq);

#ifdef HAL_GIC_PREEMPT_FEATURE_ENABLED
    irq = GIC_TOUCH_REQ_IRQ(cpu_id);
    HAL_GIC_Enable(irq);
#endif

    printf("\n");
    printf("****************************************\n");
    printf("  Hello RK3568 Bare-metal using RK_HAL! \n");
    printf("       Rockchip Electronics Co.Ltd      \n");
    printf("              CPI_ID(%d)                \n", HAL_CPU_TOPOLOGY_GetCurrentCpuId());
    printf("****************************************\n");
    rk_printf(" CPU(%d) Initial OK!\n", HAL_CPU_TOPOLOGY_GetCurrentCpuId());
    printf("\n");

    /* 初始化 TIMER3 Tick 和 LED9。 */
    GuardDHT11_Test();
    ret = GuardTick_Init();
    if (ret != HAL_OK) {
        printf("GuardTick initialization failed: ret=%d\n", ret);
        while (1) {
            asm volatile ("wfi");
        }
    }

    /* 主循环处理 Tick，不进入 WFI，确保 LED 和统计任务持续执行。 */
    while (1) {
        GuardTick_Process();
    }
}

void _start(void)
{
    main();
}

