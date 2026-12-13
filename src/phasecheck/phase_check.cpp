// GD32F130 split board (and gen 1 F103 board, BOARD_STM32F103_SPLIT): PhaseState check of the 6PWM driver (PHASE_ON / OFF / HI / LO per phase).
// No motor control: the driver only. tools/phase_hilo.py writes the requested states into req_state / req_duty
// over SWD and reads back the TIMER0 output enable bits (CHCTL2) and the pin levels.
// SAFETY: only with the main supply OFF (board on the ST-Link 3.3 V, gate drivers unpowered). The driver is never
// initialised if the bus voltage is above 10 V.
#include <Arduino.h>
#include <SimpleFOC.h>

#ifdef BOARD_STM32F103_SPLIT
// gen 1 hoverboard mainboard (STM32F103RC / GD32F103RC), pins from include/board_stm32f103_split.h
#define SELF_HOLD_PIN PA5
#define VBUS_PIN PC2
#define VBUS_GAIN 29.3f
#else
#define SELF_HOLD_PIN PB2
#define VBUS_PIN PA4
#define VBUS_GAIN 31.0f
#endif
#define VBUS_MAX 10.0f

#if defined(PHASECHECK_SW6PWM)
// Candas1/simplefoc-work#61: high / low pairs that are NOT complementary channels, so the driver uses software
// 6PWM: TIM1 CH1 / CH2, TIM8 CH1 / CH2 (high side inputs of both motors, gate drivers unpowered on 3.3 V) and
// TIM4 CH3 / CH4 (PB8 / PB9, not wired on the 6427 board: they follow an internal pull-up and pull-down).
BLDCDriver6PWM driver = BLDCDriver6PWM(PA8, PA9, PC6, PC7, PB8, PB9);
#else
BLDCDriver6PWM driver = BLDCDriver6PWM(PA10, PB15, PA9, PB14, PA8, PB13);
#endif

// written by the tool: PhaseState values (0 OFF, 1 ON, 2 HI, 3 LO) and duty cycle [0..1]
volatile uint8_t req_state[3] = {1, 1, 1};
volatile float req_duty = 0.3f;
// read by the tool: 1 running, 2 refused (bus voltage too high), 3 driver init failed; applied counter
volatile uint32_t status = 0;
volatile float vbus_measured = 0;
volatile uint32_t applied = 0;
// Candas1/simplefoc-work#62 (-D PHASECHECK_INIT_WAIT): stop after driver.init() (status 4) until the tool writes
// go = 1, so the outputs can be read in the state init leaves them in, before enable().
#if defined(PHASECHECK_INIT_WAIT)
volatile uint32_t go = 0;
#else
volatile uint32_t go = 1;
#endif

void setup() {
  pinMode(SELF_HOLD_PIN, OUTPUT);
  digitalWrite(SELF_HOLD_PIN, HIGH);
  vbus_measured = analogRead(VBUS_PIN) * 3.3f / 1023.0f * VBUS_GAIN;
  if (vbus_measured > VBUS_MAX) {
    status = 2;
    return;
  }
  driver.voltage_power_supply = 1.0f;  // duty cycle = voltage
  driver.pwm_frequency = 16000;
  driver.dead_zone = 0.01335f;
  if (!driver.init()) {
    status = 3;
    return;
  }
  status = 4;
  while (!go) {}
  driver.enable();
  status = 1;
}

void loop() {
  if (status != 1) return;
  driver.setPhaseState((PhaseState)req_state[0], (PhaseState)req_state[1], (PhaseState)req_state[2]);
  driver.setPwm(req_duty, req_duty, req_duty);
  applied++;
  delay(1);
}
