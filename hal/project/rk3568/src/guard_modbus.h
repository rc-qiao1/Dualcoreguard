#ifndef GUARD_MODBUS_H
#define GUARD_MODBUS_H
#include <stdint.h>
void GuardModbus_Init(void);
void GuardModbus_Step(uint32_t tick);
uint32_t GuardModbus_Offline(void);
uint16_t GuardModbus_Value(uint32_t idx);
uint32_t GuardModbus_OkCount(void);
uint32_t GuardModbus_TimeoutCount(void);
uint32_t GuardModbus_CrcErrCount(void);
#endif
