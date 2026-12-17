#ifndef GUARD_IPC_H
#define GUARD_IPC_H
#include <stdint.h>
void GuardIPC_Init(void);
void GuardIPC_Step(uint32_t tick);
uint32_t GuardIPC_RxCount(void);
#endif
