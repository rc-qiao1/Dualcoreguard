/* SPDX-License-Identifier: BSD-3-Clause */

#ifndef __GUARD_TICK_H__
#define __GUARD_TICK_H__

#include <stdint.h>
#include "hal_def.h"

/* 初始化 TIMER3、IRQ 和 LED9，返回初始化状态。 */
HAL_Status GuardTick_Init(void);

/* 获取当前中断累计的 Tick 数。 */
uint32_t GuardTick_Get(void);

/* 在主循环中处理 Tick、LED 和统计信息。 */
void GuardTick_Process(void);
typedef struct { uint32_t tick; uint8_t temp_c; uint8_t humidity; uint8_t state; uint16_t modbus_fail; } GuardSnapshot;
void GuardTick_GetSnapshot(GuardSnapshot *out);
int GuardTick_SetThresholds(uint16_t warn_c, uint16_t fault_c);

#endif
