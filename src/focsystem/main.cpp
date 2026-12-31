// Size of FocSystem.h (Candas1/simplefoc-work#147): the same program with it (FOCSYSTEM_OBJECT) or with the plain library.
// On the B-G431B-ESC1: FOCSYSTEM_BOARD, with the object of this board too (Esc1Board.h).
// To compile only: everything waits behind a flag that nothing sets, no pin is touched if it is flashed.
#include "FocSystem.h"
#ifdef FOCSYSTEM_BOARD
#include "Esc1Board.h"
#endif

static volatile bool go = false;

BLDCMotor motor = BLDCMotor(15);
#ifdef FOCSYSTEM_BOARD
Esc1Board board;
#elif defined(ARDUINO_B_G431B_ESC1)
BLDCDriver6PWM driver = BLDCDriver6PWM(A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL);
LowsideCurrentSense current_sense = LowsideCurrentSense(0.003f, -64.0f / 7.0f, A_OP1_OUT, A_OP2_OUT, A_OP3_OUT);
#else
BLDCDriver3PWM driver = BLDCDriver3PWM(PA8, PA9, PA10, PB12);
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, PA0, PA1);
#endif
HallSensor sensor = HallSensor(PB6, PB7, PB8, 15);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
void doC() { sensor.handleC(); }
void startSensor() { sensor.init(); sensor.enableInterrupts(doA, doB, doC); }
Commander command = Commander(Serial);
void doMotor(char* cmd) { command.motor(&motor, cmd); }
#ifdef FOCSYSTEM_BOARD
FocSystem foc(motor, board, Serial);
#elif defined(FOCSYSTEM_OBJECT)
FocSystem foc(motor, driver, Serial);
#endif

void setup() {
  while (!go) {}
  Serial.begin(115200);
#ifndef FOCSYSTEM_BOARD
  driver.voltage_power_supply = 26;
#endif
  motor.voltage_limit = 4;
  motor.current_limit = 3;
  motor.voltage_sensor_align = 0.8f;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.controller = MotionControlType::velocity;
#ifdef FOCSYSTEM_OBJECT
  foc.linkSensor(sensor, startSensor);
#ifndef FOCSYSTEM_BOARD
  foc.linkCurrentSense(current_sense);
#endif
  foc.begin();
#else
  motor.useMonitoring(Serial);
  startSensor();
  motor.linkSensor(&sensor);
  driver.init();
  motor.linkDriver(&driver);
  current_sense.linkDriver(&driver);
  current_sense.init();
#ifdef ARDUINO_B_G431B_ESC1
  current_sense.skip_align = true;
#endif
  motor.linkCurrentSense(&current_sense);
  motor.init();
  motor.initFOC();
#endif
  command.add('M', doMotor, "motor");
}

void loop() {
#ifdef FOCSYSTEM_OBJECT
  foc.run();
#else
  motor.loopFOC();
  motor.move();
#endif
  command.run();
}
