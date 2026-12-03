#include "bms_init.h"
#include "bms_rdwr.h"
#include "bms_regs.h"
#include "stm32g4xx_hal.h"

// The I2C handle for the BMS IC. Call BMS_Init first to populate this.
static I2C_HandleTypeDef* bms_i2c;

static HAL_StatusTypeDef Config_Cell_Count() {
  return Write_Uint16(bms_i2c, CELLS_CTRL_REG, 0x0005);
}

static HAL_StatusTypeDef Enable_Watchdog() {
  uint16_t cfg = 0;

  // set timeouts (setting * 25 + 25)
  cfg |= 0b0100111 << 9;  // bite timeout: 1000 ms
  cfg |= 0b0010011 << 2;  // bark timeout: 500 ms

  cfg |= 0b1;  // enable watchdog

  return Write_Uint16(bms_i2c, WDT_CFG_REG, cfg);
}

static HAL_StatusTypeDef Config_UV_Threshold() {
  uint16_t cfg = 0;

  cfg |= 0b10011010;  // undervoltage threshold: 3008 mV
  cfg |= 0xF << 8;    // deglitch: 16 protection cycles (highest delay)

  return Write_Uint16(bms_i2c, CELL_UV_REG, cfg);
}

static HAL_StatusTypeDef Config_UV_Hysteresis() {
  uint16_t cfg = 0;

  cfg |= 0x8 << 4;  // UV hysteresis: 156 mV

  return Write_Uint16(bms_i2c, CELL_HYST, cfg);
}

static HAL_StatusTypeDef Config_UV_Handling() {
  uint16_t cfg = 0;

  cfg |= 1U << 7;    // automatic recovery for cell undervoltage
  cfg |= 0b01 << 4;  // keep defaults for recovery logic

  return Write_Uint16(bms_i2c, FT0_CFG_REG, cfg);
}

static HAL_StatusTypeDef Enable_UV() {
  uint16_t cfg = 0;  // disable OV protection

  cfg |= 0b01 << 7;  // CELL_UV_INT_TYPE: interrupt on rising edge
  cfg |= 0b110;      // CELL_UV_FAULT_EN & CELL_UV_EN_CTRL: enable protection

  return Write_Uint16(bms_i2c, CELLFT_CTRL, cfg);
}

// Sets the overcurrent threshold to 100 A
static HAL_StatusTypeDef Config_OC_Threshold() {
  uint16_t cfg = 0;

  cfg |= 1UL << 5;  // OC1_DCHG_RNG: 3x
  cfg |= 0b1101;    // OC1_DCHG_LIM: 0b1101 * 7.5 + 7.5 ≈ 100 mV -> 100 A

  return Write_Uint16(bms_i2c, DSGOC_LIM_REG, cfg);
}

// Sets overcurrent deglitch threshold to 1600 ms
static HAL_StatusTypeDef Config_OC_Deglitch() {
  uint16_t cfg = 0;

  cfg |= 1UL << 6;  // OC1_DCHG_DGL_RNG: 1
  cfg |= 0b101000;  // OC1_DCHG_DGL: 1600 ms

  return Write_Uint16(bms_i2c, DSGOC_DEG_REG, cfg);
}

static HAL_StatusTypeDef Enable_OC() {
  uint16_t cfg = 0;

  cfg |= 1UL << 6;  // OC1_DCHG_FAULT_EN: OC1 faults
  cfg |= 1UL << 3;  // OC1_DCHG_INT_EN
  cfg |= 1UL;       // OC1_DCHG_EN_CTRL: OC1 monitoring

  return Write_Uint16(bms_i2c, OCFT_CTRL_REG, cfg);
}

// Sets the short-circuit threshold to 200 A with 15 ms deglitch period
static HAL_StatusTypeDef Config_SC() {
  uint16_t cfg = 0;

  cfg |= 0b1001011 << 8;  // SC_DCHG_DG: 15 ms deglitch
  cfg |= 1UL << 5;        // SC_DCHG_RNG: 3x range
  cfg |= 0b01011;         // SC_DCHG_LIM: 200 A short-circuit threshold

  return Write_Uint16(bms_i2c, DSGSC_CFG_REG, cfg);
}

static HAL_StatusTypeDef Enable_SC() {
  uint16_t cfg = 0;

  cfg |= 1UL << 4;  // SC_DCHG_FAULT_EN
  cfg |= 1UL << 2;  // SC_DCHG_INT_EN
  cfg |= 1UL;       // SC_DCHG_EN_CTRL

  return Write_Uint16(bms_i2c, SCFT_CTRL_REG, cfg);
}

static HAL_StatusTypeDef Enable_Interrupts() {
  uint16_t cfg = 0;

  cfg |= 1UL << 12;  // coulomb counting accumulation
  cfg |= 1UL << 11;  // high resolution ADC scan
  cfg |= 1UL << 9;   // fault recovery
  cfg |= 1UL << 8;   // watchdog
  cfg |= 1UL << 5;   // short-circuit
  cfg |= 1UL << 4;   // over-current
  cfg |= 1UL << 2;   // pack under-voltage
  cfg |= 1UL << 1;   // cell under-voltage

  return Write_Uint16(bms_i2c, INT0_EN_REG, cfg);
}

static HAL_StatusTypeDef Enable_Mosfets() {
  uint16_t cfg = 0;

  cfg = 0b00;        //  internal logic controls mosfets
  cfg |= 0b01 << 3;  // turn on mosfets

  return Write_Uint16(bms_i2c, ACT_CFG_REG, cfg);
}

static HAL_StatusTypeDef Enable_Cell_V_Scans() {
  uint16_t scan_config;

  // Enable ADC scans for cells 1-6
  HAL_StatusTypeDef ret = Write_Uint16(bms_i2c, HR_SCAN1_REG, 0x003F);
  if (ret != HAL_OK) return ret;

  // Enable cell voltage scanning
  ret = Read_Uint16(bms_i2c, HR_SCAN0_REG, &scan_config);
  if (ret != HAL_OK) return ret;

  scan_config = (scan_config & 0x0B7F)
              | (1U << 9)
              | (1U << 1)
              | (1U << 0);

  ret = Write_Uint16(bms_i2c, HR_SCAN0_REG, scan_config);
  return ret;
}

HAL_StatusTypeDef BMS_Init(I2C_HandleTypeDef* i2c_handle) {
  HAL_StatusTypeDef ret;

  if (!i2c_handle) return HAL_ERROR;
  bms_i2c = i2c_handle;

  ret = Config_Cell_Count();
  if (ret != HAL_OK) return ret;

  ret = Config_UV_Threshold();
  if (ret != HAL_OK) return ret;

  ret = Config_UV_Hysteresis();
  if (ret != HAL_OK) return ret;

  ret = Config_UV_Handling();
  if (ret != HAL_OK) return ret;

  ret = Enable_UV();
  if (ret != HAL_OK) return ret;

  ret = Config_OC_Threshold();
  if (ret != HAL_OK) return ret;

  ret = Config_OC_Deglitch();
  if (ret != HAL_OK) return ret;

  ret = Enable_OC();
  if (ret != HAL_OK) return ret;

  ret = Config_SC();
  if (ret != HAL_OK) return ret;

  ret = Enable_SC();
  if (ret != HAL_OK) return ret;

  ret = Enable_Interrupts();
  if (ret != HAL_OK) return ret;

  ret = Enable_Watchdog();
  if (ret != HAL_OK) return ret;

  ret = Enable_Mosfets();
  if (ret != HAL_OK) return ret;

  ret = Enable_Cell_V_Scans();
  if (ret != HAL_OK) return ret;

  return HAL_OK;
}
