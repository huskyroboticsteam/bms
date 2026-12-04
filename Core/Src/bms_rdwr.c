
#include <stdint.h>

#include "stm32g4xx_hal.h"

#include "bms_rdwr.h"
#include "bms_regs.h"

// Read a 16-bit value from BMS IC
HAL_StatusTypeDef Read_Uint16(I2C_HandleTypeDef* hi2c, uint16_t reg_addr, uint16_t* out) {
  uint8_t data[2];
  HAL_StatusTypeDef ret = HAL_I2C_Mem_Read(hi2c, IC_ADDRESS << 1, reg_addr, I2C_MEMADD_SIZE_8BIT, data, 2, 100);
  if (ret != HAL_OK) return ret;

  *out = (uint16_t)((data[1] << 8) | data[0]);
  return HAL_OK;
}

// Write a 16-bit register
HAL_StatusTypeDef Write_Uint16(I2C_HandleTypeDef* hi2c, uint16_t reg_addr, uint16_t value) {
  // Stores the two bytes to be transmitted
  uint8_t data[2];

  // Store the low byte first
  data[0] = (uint8_t)(value & 0xFF);
  // Store the high byte second
  data[1] = (uint8_t)(value >> 8);

  // Write the two bytes through I2C
  HAL_StatusTypeDef ret = HAL_I2C_Mem_Write(hi2c, IC_ADDRESS << 1, reg_addr, I2C_MEMADD_SIZE_8BIT, data, 2, 100);
  return ret;
}

HAL_StatusTypeDef Read_OC_SC_Faults(I2C_HandleTypeDef* hi2c, bool* over_current, bool* short_circuit) {
  uint16_t data;

  HAL_StatusTypeDef ret = Read_Uint16(hi2c, FT_STS1_REG, &data);
  if (ret != HAL_OK) return ret;

  *short_circuit = data & (1U << 13);
  *over_current = data & (1U << 10);

  return HAL_OK;
}

HAL_StatusTypeDef Clear_OC_SC_Faults(I2C_HandleTypeDef* hi2c) {
  uint16_t cfg = 0;

  cfg |= 1U << 13;  // clear discharge SC fault
  cfg |= 1U << 10;  // clear discharge OC1 fault

  return Write_Uint16(hi2c, FT_CLR_REG, cfg);
}

// Read RD_ITOP for the live pack current (mA)
HAL_StatusTypeDef Read_Pack_Current(I2C_HandleTypeDef* hi2c, int32_t* current_mA) {
  uint16_t raw;
  HAL_StatusTypeDef ret = Read_Uint16(hi2c, RD_ITOP_REG, &raw);
  if (ret != HAL_OK) return ret;

  int16_t data = (int16_t)raw;
  *current_mA = (int32_t)(((int64_t)data * 100000) / 32768 / RSENSE);

  return HAL_OK;
}
// Start one high-resolution scan and wait for the selected channels.
HAL_StatusTypeDef BMS_ScanCellVoltages(I2C_HandleTypeDef* hi2c, uint32_t timeout_ms) {
  const uint16_t scan_go = 1U << 0;
  const uint16_t scan_done = 1U << 1;
  const uint16_t scan_error = 1U << 2;
  uint16_t status;

  HAL_StatusTypeDef ret = Write_Uint16(hi2c, ADC_CTRL, scan_go);
  if (ret != HAL_OK) return ret;

  uint32_t start_ms = HAL_GetTick();
  do {
    ret = Read_Uint16(hi2c, ADC_CTRL, &status);
    if (ret != HAL_OK) return ret;
    if (status & scan_error) return HAL_ERROR;
    if (status & scan_done) return HAL_OK;

    HAL_Delay(1);
  } while (HAL_GetTick() - start_ms < timeout_ms);

  return HAL_TIMEOUT;
}

// Read an individual cell voltage (1-6) in millivolts
HAL_StatusTypeDef Read_CellVoltage(I2C_HandleTypeDef* hi2c, uint8_t cell, uint32_t* voltage_mV) {
  // Check that the cell number is valid for a 6S battery
  if (cell < 1 || cell > 6) return HAL_ERROR;

  uint16_t raw;
  uint16_t reg_addr = RD_VCELL1_REG + (cell - 1) * 2;
  HAL_StatusTypeDef ret = Read_Uint16(hi2c, reg_addr, &raw);
  if (ret != HAL_OK) return ret;

  *voltage_mV = ((uint32_t)(raw & 0x7FFF) * 5000) / 32768;
  return HAL_OK;
}

HAL_StatusTypeDef WDT_Reset(I2C_HandleTypeDef* hi2c) {
   return Write_Uint16(hi2c, WDT_RST_REG, 0x01);
}
