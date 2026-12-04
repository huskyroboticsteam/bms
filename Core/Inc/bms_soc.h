#pragma once

#include <stdint.h>

#define BATTERY_CAPACITY_MAH 10000.0f

void SOC_Init(float initial_soc);

void SOC_Update(int32_t discharge_current_mA,
                uint32_t elapsed_ms);

float SOC_Get(void);

float SOC_EstimateFromVoltage(uint32_t voltage_mV);