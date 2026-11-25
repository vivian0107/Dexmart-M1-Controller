#ifndef M1_BATTERY_BOARD_H
#define M1_BATTERY_BOARD_H
#include "m1_battery.h"
void M1_BatteryBoard_Init(void);
void M1_BatteryBoard_Poll(void);
M1_BatterySample M1_BatteryBoard_Sample(void);
#endif
