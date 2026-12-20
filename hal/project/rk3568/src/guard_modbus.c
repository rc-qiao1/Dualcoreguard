#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "hal_base.h"
#include "hal_gpio.h"
#include "hal_pinctrl.h"
#include "hal_uart.h"
#include "hal_bsp.h"
#include "hal_gic.h"
#include "hal_irq_handler.h"
#include "guard_modbus.h"

/* Modbus RTU master on onboard RS485/UART7, RS485_DIR=GPIO0_C6.
 * Poll slave 1, FC03, addr 0, qty 2, every 100 ticks (1s).
 * RX bytes collected in ISR ring; frame check in main loop. */
#define MB_POLL_INTERVAL 100U
#define MB_TIMEOUT_TICKS 30U
#define MB_FAIL_LIMIT 3U
#define MB_RX_SIZE 64U

static volatile uint8_t g_rx[MB_RX_SIZE];
static volatile uint32_t g_rx_head = 0;
static uint32_t g_rx_tail = 0;
static uint32_t g_next_poll = MB_POLL_INTERVAL;
static uint32_t g_deadline = 0;
static uint32_t g_waiting = 0;
static uint32_t g_fail = 0;
static uint32_t g_ok = 0, g_timeout = 0, g_crc_err = 0;
static uint16_t g_value[2] = {0, 0};
static uint8_t g_frame[MB_RX_SIZE];
static uint32_t g_frame_len = 0;

static uint16_t mb_crc(const uint8_t *buf, uint32_t len)
{
    uint16_t crc = 0xFFFF;
    uint32_t i; int j;
    for (i = 0; i < len; i++) {
        crc ^= buf[i];
        for (j = 0; j < 8; j++)
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
    }
    return crc;
}

static HAL_Status mb_isr(uint32_t irq, void *args)
{
    uint8_t ch;
    (void)irq; (void)args;
    while (HAL_UART_SerialIn(g_uart7Dev.pReg, &ch, 1) > 0) {
        uint32_t next = (g_rx_head + 1U) % MB_RX_SIZE;
        if (next != g_rx_tail) {
            g_rx[g_rx_head] = ch;
            g_rx_head = next;
        }
    }
    HAL_GIC_EndOfInterrupt(UART7_IRQn);
    return HAL_OK;
}

void GuardModbus_Init(void)
{
    struct HAL_UART_CONFIG cfg = {
        .baudRate = UART_BR_9600, .dataBit = UART_DATA_8B,
        .stopBit = UART_ONE_STOPBIT, .parity = UART_PARITY_DISABLE,
    };
    /* RS485_DIR output, low = receive. */
    HAL_PINCTRL_SetIOMUX(GPIO_BANK0, GPIO_PIN_C6, PIN_CONFIG_MUX_FUNC0);
    HAL_GPIO_SetPinDirection(GPIO0, GPIO_PIN_C6, GPIO_OUT);
    HAL_GPIO_SetPinLevel(GPIO0, GPIO_PIN_C6, GPIO_LOW);
    /* UART7 M1: TX=GPIO3_C4 RX=GPIO3_C5 func4. */
    HAL_PINCTRL_SetIOMUX(GPIO_BANK3, GPIO_PIN_C4 | GPIO_PIN_C5,
                         PIN_CONFIG_MUX_FUNC4);
    HAL_PINCTRL_IOFuncSelForUART7(IOFUNC_SEL_M1);
    HAL_UART_Init(&g_uart7Dev, &cfg);
    HAL_IRQ_HANDLER_SetIRQHandler(UART7_IRQn, mb_isr, NULL);
    HAL_GIC_Enable(UART7_IRQn);
    HAL_UART_EnableIrq(g_uart7Dev.pReg, UART_IER_RDI);
    printf("Modbus: UART7 RS485 master 9600 poll slave1 FC03\n");
}

static void mb_send_request(uint32_t tick)
{
    uint8_t req[8] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x02, 0, 0};
    uint16_t crc = mb_crc(req, 6);
    int i;
    req[6] = crc & 0xFF; req[7] = crc >> 8;
    g_frame_len = 0;
    HAL_GPIO_SetPinLevel(GPIO0, GPIO_PIN_C6, GPIO_HIGH);
    for (i = 0; i < 8; i++)
        HAL_UART_SerialOut(g_uart7Dev.pReg, &req[i], 1);
    HAL_DelayUs(10000); /* last byte out at 9600 */
    HAL_GPIO_SetPinLevel(GPIO0, GPIO_PIN_C6, GPIO_LOW);
    g_waiting = 1;
    g_deadline = tick + MB_TIMEOUT_TICKS;
}

static void mb_check_frame(uint32_t tick)
{
    uint16_t crc;
    if (g_frame_len < 5) return;
    if (g_frame[0] != 0x01) { g_frame_len = 0; return; }
    if (g_frame[1] == 0x83 && g_frame_len >= 5) {
        printf("tick=%lu Modbus exception code=%u\n",
               (unsigned long)tick, g_frame[2]);
        g_waiting = 0; g_frame_len = 0; g_fail++;
        return;
    }
    if (g_frame[1] != 0x03) { g_frame_len = 0; return; }
    if (g_frame_len < (uint32_t)(3 + g_frame[2] + 2)) return;
    crc = mb_crc(g_frame, 3 + g_frame[2]);
    if ((crc & 0xFF) != g_frame[3 + g_frame[2]] ||
        (crc >> 8) != g_frame[4 + g_frame[2]]) {
        g_crc_err++; g_fail++;
        printf("tick=%lu Modbus CRC error total=%lu\n",
               (unsigned long)tick, (unsigned long)g_crc_err);
    } else {
        g_value[0] = (g_frame[3] << 8) | g_frame[4];
        g_value[1] = (g_frame[5] << 8) | g_frame[6];
        g_ok++; g_fail = 0;
        printf("tick=%lu Modbus ok reg0=%u reg1=%u ok=%lu\n",
               (unsigned long)tick, g_value[0], g_value[1],
               (unsigned long)g_ok);
    }
    g_waiting = 0; g_frame_len = 0;
}

void GuardModbus_Step(uint32_t tick)
{
    while (g_rx_tail != g_rx_head) {
        if (g_frame_len < MB_RX_SIZE)
            g_frame[g_frame_len++] = g_rx[g_rx_tail];
        g_rx_tail = (g_rx_tail + 1U) % MB_RX_SIZE;
    }
    if (g_waiting) {
        mb_check_frame(tick);
        if (g_waiting && tick >= g_deadline) {
            g_waiting = 0; g_frame_len = 0;
            g_timeout++; g_fail++;
            printf("tick=%lu Modbus timeout total=%lu fail=%lu\n",
                   (unsigned long)tick, (unsigned long)g_timeout,
                   (unsigned long)g_fail);
        }
    }
    if (!g_waiting && tick >= g_next_poll) {
        g_next_poll = tick + MB_POLL_INTERVAL;
        mb_send_request(tick);
    }
}

uint32_t GuardModbus_Offline(void) { return g_fail >= MB_FAIL_LIMIT; }
uint16_t GuardModbus_Value(uint32_t idx) { return g_value[idx & 1]; }
uint32_t GuardModbus_OkCount(void) { return g_ok; }
uint32_t GuardModbus_TimeoutCount(void) { return g_timeout; }
uint32_t GuardModbus_CrcErrCount(void) { return g_crc_err; }
