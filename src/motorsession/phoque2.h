// Phoque2 (STM32G431CB + DRV8323RS) and the 5065 outrunner: motor, driver, current sensing, encoder of the bench session (session.h).
// Pins and settings of include/board_phoque2.h and lib/testbench/src/board_phoque2.cpp, checked on the board in December 2026.
#pragma once
#include <SPI.h>
#include "drv832x/drv832x.h"  // copy of Arduino-FOC-drivers b64e0c6, not in the version of the drivers used here
#include "encoders/sc60228/MagneticSensorSC60228.h"
#include "limits_phoque2.h"

const int DRV_FAULT = PC15, BRAKE_GATE = PB1, LED_OFF_HIGH = PB6, BUS_PIN = PB0;

BLDCMotor motor = BLDCMotor(7);
BLDCDriver6PWM driver = BLDCDriver6PWM(PA10, PB15, PA9, PB14, PA8, PB13);
// phase U is on the other ADC: V and W measured, U = -V - W
LowsideCurrentSense current_sense = LowsideCurrentSense(.003f, 40, _NC, PA7, PC4);
MagneticSensorSC60228 sensor = MagneticSensorSC60228(PC6);
DRV832xDriver gate_driver(PC14, DRV_FAULT);
SPIClass gate_driver_spi(PB5, PB4, PA5);
SPIClass sensor_spi(PB5_ALT1, PC11, PC10);  // MOSI is not connected, but the SPI class needs a pin: PB5, given back to the gate driver below

void prepareBoard() {
  pinMode(BRAKE_GATE, OUTPUT);  // brake resistor not used
  digitalWrite(BRAKE_GATE, LOW);
  pinMode(LED_OFF_HIGH, OUTPUT);
  digitalWrite(LED_OFF_HIGH, HIGH);
  sensor.init(&sensor_spi);
  gate_driver.init(&gate_driver_spi);
  pinmap_pinout(digitalPinToPinName(PB5), PinMap_SPI_MOSI);
  gate_driver.clearFault();
  gate_driver.setCurrentSenseGain(CSAGain_40);
  gate_driver.setHighSideChargeCurrent(IDRIVEP_1000mA);
  gate_driver.setHighSideDischargeCurrent(IDRIVEN_2000mA);
  gate_driver.setLowSideChargeCurrent(IDRIVEP_1000mA);
  gate_driver.setLowSideDischargeCurrent(IDRIVEN_2000mA);
  gate_driver.setDriveTime(TDRIVE_4000ns);
  // short circuit: by default the chip starts again by itself after 4 ms, and only cuts above 333 A in a shunt. Here it stays off, above 83 A.
  // The current of the motor is watched by session.h, far below
  gate_driver.setOCPMode(OCPMode_LATCH_FAULT);
  gate_driver.setCurrentSenseOvercurrentSensitivity(CSAGain_250mV);
  gate_driver.setOvertemperatureReporting(true);  // a hot chip is a fault too: this board has no other temperature that can be read
  gate_driver.calibrate_current_sense();
  // read back: without these settings the currents would be wrong, or the protections missing
  if (gate_driver.getCurrentSenseGain() != CSAGain_40 || gate_driver.getOCPMode() != OCPMode_LATCH_FAULT ||
      gate_driver.getCurrentSenseOvercurrentSensitivity() != CSAGain_250mV || !gate_driver.isOvertemperatureReporting()) {
    while (true) { Serial.println("FAILED gate driver"); delay(1000); }
  }
}

// The bus voltage is on ADC1, the currents on ADC2. Not analogRead(): at its end it resets both. The library sets ADC1 up at the first
// reading, then each call gives the conversion started by the one before, with a longer sampling (247.5 cycles: 6 us)
float _readRegularADCVoltage(const int pin);  // of the library, not in SimpleFOC.h
void prepareReadings() {
  _readRegularADCVoltage(BUS_PIN);
  LL_ADC_Disable(ADC1);  // its zero is not calibrated by the library: 10 steps are 0.2 V of the bus
  while (LL_ADC_IsEnabled(ADC1)) {}
  LL_ADC_StartCalibration(ADC1, LL_ADC_SINGLE_ENDED);
  while (LL_ADC_IsCalibrationOnGoing(ADC1)) {}
  delay(1);
  LL_ADC_ClearFlag_ADRDY(ADC1);
  LL_ADC_Enable(ADC1);
  while (!LL_ADC_IsActiveFlag_ADRDY(ADC1)) {}
  LL_ADC_SetChannelSamplingTime(ADC1, LL_ADC_CHANNEL_15, LL_ADC_SAMPLINGTIME_247CYCLES_5);
  LL_ADC_REG_StartConversion(ADC1);
  delay(1);
}
float busVolts() {
  static float volts = 0;
  if (LL_ADC_IsActiveFlag_EOC(ADC1)) {
    volts = LL_ADC_REG_ReadConversionData12(ADC1) * (3.3f / 4095) * 24.2f;  // divider: multimeter, 2026-12-21
    LL_ADC_REG_StartConversion(ADC1);
  }
  return volts;
}

bool boardFault() { return digitalRead(DRV_FAULT) == LOW; }

// an encoder that does not answer gives always 0 or always 1
bool sensorSeen() {
  const SC60228Angle now = sensor.readRawAngle();
  return !now.err && now.reg != 0 && now.reg != 0xFFFF;
}

// zero and direction found on 2026-12-21, still valid: same magnet, same mount, same motor wires. The measurement tells how far the zero is
void useSensor() {
  motor.linkSensor(&sensor);
  motor.controller = MotionControlType::torque;
  motor.sensor_direction = Direction::CCW;
  motor.zero_electric_angle = 3.7368f;
  motor.torque_controller = TorqueControlType::voltage;
}

// "BOOT": to the USB loader of the chip, to flash without the buttons of the board. Motor off only
void boardCommand(const char* word) {
  if (strcmp(word, "BOOT")) return;
  driver.disable();
  Serial.println("BOOT");
  Serial.flush();
  delay(100);
  USB->BCDR &= ~USB_BCDR_DPPU;  // the PC sees the board leave
  USB->CNTR = USB_CNTR_FRES | USB_CNTR_PDWN;
  delay(200);
  __disable_irq();
  SysTick->CTRL = SysTick->LOAD = SysTick->VAL = 0;
  for (int i = 0; i < 8; i++) { NVIC->ICER[i] = 0xFFFFFFFFu; NVIC->ICPR[i] = 0xFFFFFFFFu; }
  HAL_RCC_DeInit();
  __HAL_RCC_SYSCFG_CLK_ENABLE();
  __HAL_SYSCFG_REMAPMEMORY_SYSTEMFLASH();
  const uint32_t rom = 0x1FFF0000u;
  __set_MSP(*(volatile uint32_t*)rom);
  __enable_irq();
  ((void (*)())(*(volatile uint32_t*)(rom + 4)))();
}
