// Gen 1 F103 hoverboard board: hardware break of the STM32 6PWM driver (TIM1, BKIN = PB12, active low),
// Candas1/simplefoc-work#66. tools/break_check.py writes cmd over SWD and reads the registers and pins.
// ONLY with the main supply OFF (board on the ST-Link 3.3 V): refuses to start the driver above 10 V.
#include <Arduino.h>
#include <SimpleFOC.h>
#include "drivers/hardware_specific/stm32/stm32_mcu.h"

#define SELF_HOLD_PIN PA5
#define VBUS_PIN PC2
#define VBUS_GAIN 29.3f
#define VBUS_MAX 10.0f
#define BREAK_PIN PB12   // TIM1_BKIN (stm32f103xe.h AFIO_MAPR_TIM1_REMAP_NOREMAP)

BLDCDriver6PWM driver = BLDCDriver6PWM(PA10, PB15, PA9, PB14, PA8, PB13);
TIM_HandleTypeDef* tim = NULL;

// written by the tool: 1 enableBreak, 2 software break (EGR.BG), 3 rearm, 4 PB12 output low, 5 PB12 back to input
volatile uint32_t cmd = 0;
// read by the tool: 1 running, 2 refused (bus voltage), 3 driver init failed; last result; isBroken; commands done
volatile uint32_t status = 0;
volatile float vbus_measured = 0;
volatile uint32_t result = 0;
volatile uint32_t broken = 0;
volatile uint32_t done = 0;

void setup() {
  pinMode(SELF_HOLD_PIN, OUTPUT);
  digitalWrite(SELF_HOLD_PIN, HIGH);
  vbus_measured = analogRead(VBUS_PIN) * 3.3f / 1023.0f * VBUS_GAIN;
  if (vbus_measured > VBUS_MAX) { status = 2; return; }
  driver.voltage_power_supply = 1.0f;
  driver.pwm_frequency = 16000;
  driver.dead_zone = 0.01335f;
  if (!driver.init()) { status = 3; return; }
  driver.enable();
  driver.setPwm(0.3f, 0.3f, 0.3f);   // all phases equal: no current even if powered
  tim = ((STM32DriverParams*)driver.params)->timers_handle[0];
  status = 1;
}

void loop() {
  if (status != 1) return;
  uint32_t c = cmd;
  if (c != 0) {
    switch (c) {
      case 1: result = stm32_enableBreak(tim, BREAK_PIN, LOW); break;
      case 2: tim->Instance->EGR = TIM_EGR_BG; result = 1; break;
      case 3: result = stm32_rearmBreak(tim); break;
      case 4: pinMode(BREAK_PIN, OUTPUT); digitalWrite(BREAK_PIN, LOW); result = 1; break;
      case 5: pinMode(BREAK_PIN, INPUT_PULLUP); result = 1; break;
      default: result = 0xFF;
    }
    cmd = 0;
    done++;
  }
  broken = stm32_isBroken(tim);
  delay(1);
}
