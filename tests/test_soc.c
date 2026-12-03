#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../Core/Inc/bms_soc.h"

static void check_soc(float expected) {
    assert(fabsf(SOC_Get() - expected) < 0.001f);
}

int main(void) {
    // Test 1: Discharging
    SOC_Init(100.0f);
    SOC_Update(1000, 3600000);
    check_soc(90.0f);

    // Test 2: Charging
    SOC_Init(50.0f);
    SOC_Update(-1000, 3600000);
    check_soc(60.0f);

    // Test 3: Zero current
    SOC_Init(50.0f);
    SOC_Update(0, 3600000);
    check_soc(50.0f);

    // Test 4: Lower limit
    SOC_Init(5.0f);
    SOC_Update(1000, 3600000);
    check_soc(0.0f);

    // Test 5: Upper limit
    SOC_Init(95.0f);
    SOC_Update(-1000, 3600000);
    check_soc(100.0f);

    // Test 6: Voltage interpolation
    assert(fabsf(
        SOC_EstimateFromVoltage(3950) - 67.5f
    ) < 0.001f);

    // Test 7: Voltage boundaries
    assert(SOC_EstimateFromVoltage(3300) == 0.0f);
    assert(SOC_EstimateFromVoltage(4200) == 100.0f);

    // Test 8: Repeated 100ms updates
    SOC_Init(100.0f);

    for (int i = 0; i < 36000; i++) {
        SOC_Update(1000, 100);
    }

    check_soc(90.0f);

    printf("All SoC tests passed!\n");

    return 0;
}