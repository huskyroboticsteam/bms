#include "stm32g4xx_hal.h"

#include <stdint.h>
#include "bms_init.h"
#include "bms_rdwr.h"
#include "bms_regs.h"
#include "stm32g4xx_hal_i2c.h"


static HAL_StatusTypeDef Config_Cell_Count(I2C_HandleTypeDef* hi2c) {
  return Write_Uint16(hi2c, CELLS_CTRL_REG, 0x0005);
}

static HAL_StatusTypeDef Enable_Watchdog(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  // set timeouts (setting * 25 + 25)
  cfg |= 0b0100111 << 9;  // bite timeout: 1000 ms
  cfg |= 0b0010011 << 2;  // bark timeout: 500 ms

  cfg |= 0b1;  // enable watchdog

  return Write_Uint16(hi2c, WDT_CFG_REG, cfg);
}

static HAL_StatusTypeDef Config_UV_Threshold(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 0b10011010;  // undervoltage threshold: 3008 mV
  cfg |= 0xF << 8;    // deglitch: 16 protection cycles (highest delay)

  return Write_Uint16(hi2c, CELL_UV_REG, cfg);
}

static HAL_StatusTypeDef Config_UV_Hysteresis(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 0x8 << 4;  // UV hysteresis: 156 mV

  return Write_Uint16(hi2c, CELL_HYST, cfg);
}

static HAL_StatusTypeDef Config_UV_Handling(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;
  
  cfg |= 1U << 7;    // automatic recovery for cell undervoltage
  cfg |= 0b01 << 4;  // keep defaults for recovery logic
  
  return Write_Uint16(hi2c, FT0_CFG_REG, cfg);
}

static HAL_StatusTypeDef Enable_UV(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;  // disable OV protection

  cfg |= 0b01 << 7;  // CELL_UV_INT_TYPE: interrupt on rising edge
  cfg |= 0b110;      // CELL_UV_FAULT_EN & CELL_UV_EN_CTRL: enable protection

  return Write_Uint16(hi2c, CELLFT_CTRL, cfg);
}

// Sets the overcurrent threshold to 100 A
static HAL_StatusTypeDef Config_OC_Threshold(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 1UL << 5; // OC1_DCHG_RNG: 3x
  cfg |= 0b1101;   // OC1_DCHG_LIM: 0b1101 * 7.5 + 7.5 ≈ 100 mV -> 100 A

  return Write_Uint16(hi2c, DSGOC_LIM_REG, cfg);
}

// Sets overcurrent deglitch threshold to 1600 ms
static HAL_StatusTypeDef Config_OC_Deglitch(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 1UL << 6;  // OC1_DCHG_DGL_RNG: 1
  cfg |= 0b101000;  // OC1_DCHG_DGL: 1600 ms

  return Write_Uint16(hi2c, DSGOC_DEG_REG, cfg);
}

static HAL_StatusTypeDef Enable_OC(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 1UL << 6;  // OC1_DCHG_FAULT_EN: OC1 faults
  cfg |= 1UL << 3;  // OC1_DCHG_INT_EN
  cfg |= 1UL;       // OC1_DCHG_EN_CTRL: OC1 monitoring

  return Write_Uint16(hi2c, OCFT_CTRL_REG, cfg);
}

// Sets the short-circuit threshold to 200 A with 15 ms deglitch period
static HAL_StatusTypeDef Config_SC(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 0b1001011 << 8;  // SC_DCHG_DG: 15 ms deglitch
  cfg |= 1UL << 5;        // SC_DCHG_RNG: 3x range
  cfg |= 0b01011;         // SC_DCHG_LIM: 200 A short-circuit threshold

  return Write_Uint16(hi2c, DSGSC_CFG_REG, cfg);
}

static HAL_StatusTypeDef Enable_SC(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 1UL << 4;  // SC_DCHG_FAULT_EN
  cfg |= 1UL << 2;  // SC_DCHG_INT_EN 
  cfg |= 1UL;       // SC_DCHG_EN_CTRL

  return Write_Uint16(hi2c, SCFT_CTRL_REG, cfg);
}

static HAL_StatusTypeDef Enable_Interrupts(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 1UL << 12;  // coulomb counting accumulation
  cfg |= 1UL << 11;  // high resolution ADC scan
  cfg |= 1UL << 9;   // fault recovery
  cfg |= 1UL << 8;   // watchdog
  cfg |= 1UL << 5;   // short-circuit
  cfg |= 1UL << 4;   // over-current
  cfg |= 1UL << 2;   // pack under-voltage
  cfg |= 1UL << 1;   // cell under-voltage

  return Write_Uint16(hi2c, INT0_EN_REG, cfg);
}

static HAL_StatusTypeDef Enable_Mosfets(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg = 0b00;        //  internal logic controls mosfets
  cfg |= 0b01 << 3;  // turn on mosfets

  return Write_Uint16(hi2c, ACT_CFG_REG, cfg);
}

static HAL_StatusTypeDef Enable_Cell_V_Scans(I2C_HandleTypeDef* hi2c) {
  uint16_t scan_config;

  // Enable ADC scans for cells 1-6
  HAL_StatusTypeDef ret = Write_Uint16(hi2c, HR_SCAN1_REG, 0x003F);
  if (ret != HAL_OK) return ret;

  // Enable cell voltage scanning
  ret = Read_Uint16(hi2c, HR_SCAN0_REG, &scan_config);
  if (ret != HAL_OK) return ret;

  scan_config = (scan_config & 0x0B7F) | 0x0001;

  ret = Write_Uint16(hi2c, HR_SCAN0_REG, scan_config);
  if (ret != HAL_OK) return ret;
}


HAL_StatusTypeDef BMS_Init(I2C_HandleTypeDef* hi2c) {
  HAL_StatusTypeDef ret;

  ret = Config_Cell_Count(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Config_UV_Threshold(hi2c);
  if (ret != HAL_OK) return ret;
  
  ret = Config_UV_Hysteresis(hi2c);
  if (ret != HAL_OK) return ret;
  
  ret = Config_UV_Handling(hi2c);
  if (ret != HAL_OK) return ret;
  
  ret = Enable_UV(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Config_OC_Threshold(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Config_OC_Deglitch(hi2c);
  if (ret != HAL_OK) return ret;
  
  ret = Config_OC(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Config_SC(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Enable_SC(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Enable_Interrupts(hi2c);
  if (ret != HAL_OK) return ret;  
  
  ret = Enable_Watchdog(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Enable_Mosfets(hi2c);
  if (ret != HAL_OK) return ret;

  ret = Enable_Cell_V_Scans(hi2c);
  if (ret != HAL_OK) return ret;

  return HAL_OK;
}
