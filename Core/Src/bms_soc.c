#include "bms_soc.h"

static double soc_percent;

// Initialize the battery state of charge
void SOC_Init(float initial_soc) {
    if (initial_soc > 100.0f) {
        initial_soc = 100.0f;
    } else if (initial_soc < 0.0f) {
        initial_soc = 0.0f;
    }

    soc_percent = initial_soc;
}

// Update SoC using coulomb counting
void SOC_Update(int32_t discharge_current_mA,
                uint32_t elapsed_ms) {

    double charge_used_mAh =
        ((double)discharge_current_mA * elapsed_ms)
        / 3600000.0;

    soc_percent -=
        (charge_used_mAh / BATTERY_CAPACITY_MAH)
        * 100.0;

    // Keep SoC between 0% and 100%
    if (soc_percent > 100.0) {
        soc_percent = 100.0;
    } else if (soc_percent < 0.0) {
        soc_percent = 0.0;
    }
}

// Return the current estimated SoC
float SOC_Get(void) {
    return (float)soc_percent;
}

// Approximate LiPo resting-voltage lookup table
static const uint32_t voltage_table[] = {
    3300, 3500, 3700, 3750, 3800,
    3850, 3900, 4000, 4100, 4200
};

static const float soc_table[] = {
    0.0f, 5.0f, 15.0f, 25.0f, 40.0f,
    50.0f, 60.0f, 75.0f, 90.0f, 100.0f
};

// Estimate initial SoC using linear interpolation
float SOC_EstimateFromVoltage(uint32_t voltage_mV) {
    const uint32_t count =
        sizeof(voltage_table) / sizeof(voltage_table[0]);

    if (voltage_mV <= voltage_table[0]) {
        return 0.0f;
    }

    if (voltage_mV >= voltage_table[count - 1]) {
        return 100.0f;
    }

    for (uint32_t i = 1; i < count; i++) {
        if (voltage_mV <= voltage_table[i]) {

            float fraction =
                (float)(voltage_mV - voltage_table[i - 1]) /
                (voltage_table[i] - voltage_table[i - 1]);

            return soc_table[i - 1] +
                fraction * (soc_table[i] - soc_table[i - 1]);
        }
    }

    return 0.0f;
}