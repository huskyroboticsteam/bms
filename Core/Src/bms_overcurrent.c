#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "bms_rdwr.h"
#include "stm32g4xx_hal.h"

#define MAX_ATTEMPTS 3     // max recovery attempts
#define HEALTHY_MS 10000U  // fault-free time before the counter resets

// exponential recovery backoff times
static const uint32_t backoff_ms[MAX_ATTEMPTS] = {500, 1000, 2000};

static bool waiting = false;     // if waiting between detecting a fault and recovering
static bool locked_out = false;  // if we will no longer try again
static uint8_t attempts = 0;     // recoveries performed so far on faults occurring sooner than HEALTHY_MS
static uint32_t last_event = 0;  // last fault detection or recovery time

void OC_SC_Handler(I2C_HandleTypeDef* hi2c) {
  if (locked_out) return;
  uint32_t now = HAL_GetTick();

  if (!waiting) {
    // no active fault, so check for a new fault
    bool over_current, short_circuit;
    if (Read_OC_SC_Faults(hi2c, &over_current, &short_circuit) != HAL_OK) {
      printf("Failed to read FT_STS1\r\n");
      return;
    }

    if (over_current || short_circuit) {
      if (attempts >= MAX_ATTEMPTS) {
        locked_out = true;  // too many faults in a short period
        printf("Too many OC recoveries\r\n");
        return;
      }
      // start waiting to recover from a new fault
      waiting = true;
      last_event = now;
    } else if (attempts > 0 && now - last_event >= HEALTHY_MS) {
      attempts = 0;  // stable long enough, reset attempt counter
    }
  } else if (now - last_event >= backoff_ms[attempts]) {
    Clear_OC_SC_Faults(hi2c);  // clear faults and attempt recovery

    attempts++;
    waiting = false;
    last_event = now;
  }
}
