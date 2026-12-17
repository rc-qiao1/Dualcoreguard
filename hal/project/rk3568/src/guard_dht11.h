#ifndef GUARD_DHT11_H
#define GUARD_DHT11_H
#include <stdint.h>
void GuardDHT11_Start(void);
int GuardDHT11_Finish(uint8_t *humidity, uint8_t *temperature);
int GuardDHT11_Read(uint8_t *humidity, uint8_t *temperature);
void GuardDHT11_Test(void);
#endif
