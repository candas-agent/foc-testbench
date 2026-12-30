// B-G431B-ESC1 and the hoverboard wheel 6427: the bench session of Candas1/simplefoc-work#139 (session.h, tools/motor_session.py). MOVES THE MOTOR after "GO".
#include <Arduino.h>
#include <SimpleFOC.h>

BLDCMotor motor = BLDCMotor(15);
BLDCDriver6PWM driver = BLDCDriver6PWM(A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL);
LowsideCurrentSense current_sense = LowsideCurrentSense(.003f, -64.0f / 7.0f, A_OP1_OUT, A_OP2_OUT, A_OP3_OUT);
HallSensor sensor = HallSensor(A_HALL1, A_HALL2, A_HALL3, 15);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }

// divider 169k + 18k. The low side current sensing of the library converts it with the currents, at each trigger
float busVolts() { return _readADCVoltageLowSide(A_VBUS, current_sense.params) * (187.0f / 18.0f); }
int hallState() { return digitalRead(A_HALL1) | digitalRead(A_HALL2) << 1 | digitalRead(A_HALL3) << 2; }
void useHalls() {
  sensor.init();
  sensor.enableInterrupts(doA, doB, doC);
  motor.linkSensor(&sensor);
  motor.controller = MotionControlType::torque;
  motor.sensor_direction = Direction::UNKNOWN;  // set by the first initFOC(), without sensor
  motor.zero_electric_angle = NOT_SET;
  motor.torque_controller = TorqueControlType::voltage;
}

#include "session.h"

void setup() {
  Serial.begin(115200);
  SimpleFOCDebug::enable(&Serial);
  for (int pin : {A_HALL1, A_HALL2, A_HALL3}) pinMode(pin, INPUT_PULLUP);
  driver.voltage_power_supply = 12;
  driver.pwm_frequency = 25000;
  driver.dead_zone = .02f;  // 0.8 us, as the bench firmware
  const bool ready = driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  if (!ready || !current_sense.init()) {
    Serial.println("FAILED init");
    while (true) {}
  }
  motor.linkCurrentSense(&current_sense);
  sessionSetup();
}

void loop() { sessionLoop(); }
