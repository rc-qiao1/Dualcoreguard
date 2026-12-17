#include <stdint.h>
#include <stdio.h>
#include "hal_base.h"
#include "hal_gpio.h"
#include "hal_pinctrl.h"
#include "guard_dht11.h"

/* DHT11 DATA = J40 = GPIO3_A2, board 10K pull-up to 3.3V. */
static int dht_wait_level(eGPIO_pinLevel level, uint32_t timeout_us)
{
    uint32_t t = 0;
    while (HAL_GPIO_GetPinLevel(GPIO3, GPIO_PIN_A2) != level) {
        if (++t > timeout_us) return -1;
        HAL_DelayUs(1);
    }
    return 0;
}

/* Non-blocking phase 1: pull DATA low, return immediately.
 * Caller waits >=18ms (tick-scheduled), then calls Finish. */
void GuardDHT11_Start(void)
{
    HAL_PINCTRL_SetIOMUX(GPIO_BANK3, GPIO_PIN_A2, PIN_CONFIG_MUX_FUNC0);
    HAL_GPIO_SetPinDirection(GPIO3, GPIO_PIN_A2, GPIO_OUT);
    HAL_GPIO_SetPinLevel(GPIO3, GPIO_PIN_A2, GPIO_LOW);
}

/* Non-blocking phase 2: release bus and read 40 bits (~4ms). */
int GuardDHT11_Finish(uint8_t *humidity, uint8_t *temperature)
{
    uint8_t data[5] = {0};
    int i, j;

    HAL_GPIO_SetPinLevel(GPIO3, GPIO_PIN_A2, GPIO_HIGH);
    HAL_DelayUs(30);
    HAL_GPIO_SetPinDirection(GPIO3, GPIO_PIN_A2, GPIO_IN);

    /* Sensor response: 80us low + 80us high. */
    if (dht_wait_level(GPIO_LOW, 200) != 0) return -1;
    if (dht_wait_level(GPIO_HIGH, 200) != 0) return -2;
    if (dht_wait_level(GPIO_LOW, 200) != 0) return -3;

    for (i = 0; i < 5; i++) {
        for (j = 0; j < 8; j++) {
            if (dht_wait_level(GPIO_HIGH, 100) != 0) return -4;
            HAL_DelayUs(40);
            data[i] <<= 1;
            if (HAL_GPIO_GetPinLevel(GPIO3, GPIO_PIN_A2) == GPIO_HIGH) {
                data[i] |= 1;
                if (dht_wait_level(GPIO_LOW, 100) != 0) return -5;
            }
        }
    }

    if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4])
        return -6;

    *humidity = data[0];
    *temperature = data[2];
    return 0;
}

int GuardDHT11_Read(uint8_t *humidity, uint8_t *temperature)
{
    GuardDHT11_Start();
    HAL_DelayMs(20);
    return GuardDHT11_Finish(humidity, temperature);
}

void GuardDHT11_Test(void)
{
    uint8_t hum = 0, temp = 0;
    int ret, try;

    HAL_DelayMs(1000); /* DHT11 needs ~1s after power-on. */
    for (try = 0; try < 3; try++) {
        ret = GuardDHT11_Read(&hum, &temp);
        printf("DHT11 try=%d ret=%d humidity=%u%% temperature=%uC\n",
               try, ret, hum, temp);
        if (ret == 0) break;
        HAL_DelayMs(2000);
    }
}
