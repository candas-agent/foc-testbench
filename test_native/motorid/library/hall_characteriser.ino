// HallMotorCharacteriser (experimental class, branch of the Arduino-FOC fork, Candas1/simplefoc-work#139): the motor measured with the driver, the
// low-side current sense and the hall sensor of the library, no motor object. Results printed on Serial.
// STEP_IN_LOOP: step() once per loop() (loop_us = one PWM period, as an interrupt would call it); else run().
#include <SimpleFOC.h>
#include <characterisation/HallMotorCharacteriser.h>
#ifndef PERIODS
#define PERIODS 1
#endif
#ifndef CURRENT
#define CURRENT 3
#endif
#ifndef PWM_HZ
#define PWM_HZ 16000
#endif
#ifndef POLE_PAIRS
#define POLE_PAIRS 15
#endif
#ifndef SUPPLY
#define SUPPLY 26
#endif
BLDCDriver3PWM driver = BLDCDriver3PWM(9, 5, 6, 8);
HallSensor sensor = HallSensor(2, 3, 4, POLE_PAIRS);
#ifdef THREE_SENSORS
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, A0, A1, A2);
#else
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, A0, A2);
#endif
HallMotorCharacteriser meter = HallMotorCharacteriser(driver, current_sense, sensor);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }

void print() {
  Serial.print("status "); Serial.print((int)meter.status());
  Serial.print(" R "); Serial.print(meter.phase_resistance, 5);
  Serial.print(" L_mH "); Serial.print(meter.phase_inductance * 1000, 5);
  Serial.print(" KV "); Serial.print(meter.KV(POLE_PAIRS), 3);
  Serial.print(" dead_us "); Serial.print(meter.dead_time * 1e6f, 3);
  for (int p = 0; p < 3; p++) { Serial.print(" "); Serial.print(meter.dead_time_phase[p] * 1e6f, 3); }
  Serial.print(" halls "); for (int p = 0; p < 3; p++) { Serial.print(meter.hall_error[p], 2); Serial.print(" "); }
  Serial.print(" delay "); Serial.print(meter.delay_steps, 3);
  Serial.print(" V "); Serial.print(meter.test_voltage, 3);
  Serial.print(" edges"); for (int c = 1; c < 7; c++) { Serial.print(" "); Serial.print(meter.hall_edge[c], 1); }
  Serial.println();
}

void setup() {
  Serial.begin(115200);
  sensor.init();
  sensor.enableInterrupts(doA, doB, doC);
  driver.voltage_power_supply = SUPPLY;
  driver.pwm_frequency = PWM_HZ;
  driver.init();
  driver.enable();
  current_sense.linkDriver(&driver);
  current_sense.init();
#ifdef STEP_IN_LOOP
  meter.start(CURRENT, (float)PERIODS / PWM_HZ);
#else
  meter.run(CURRENT, PERIODS);
  print();
#endif
}

void loop() {
#ifdef STEP_IN_LOOP
  static bool said = false;
  if (meter.step() == HallMotorCharacteriser::BUSY) meter.poll();
  else if (!said) { said = true; print(); }
#endif
}
