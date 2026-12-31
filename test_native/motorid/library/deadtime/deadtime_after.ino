// The motor measured, then turned slowly with the dead-time compensation set by the measurement (trial, #7 and #139). Encoder.
// Needs the library with _deadTimeLoss(). COMP 0 none, 1 values of the measurement, 2 U and HALF; TARGET [rad/s]; SCALE on U.
#include "MotorCharacteriser.h"
#include "MotorCharacteriser.cpp"
static float given(const char* name, float usual) { const char* v = getenv(name); return v ? atof(v) : usual; }
BLDCMotor motor = BLDCMotor(15);
BLDCDriver3PWM driver = BLDCDriver3PWM(9, 5, 6, 8);
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, A0, A2);
Encoder sensor = Encoder(2, 3, 2048);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
MotorCharacteriser meter(motor);
void setup() {
  Serial.begin(115200);
  sensor.init(); sensor.enableInterrupts(doA, doB); motor.linkSensor(&sensor);
  driver.voltage_power_supply = 26; driver.pwm_frequency = 16000; driver.init(); motor.linkDriver(&driver);
  current_sense.linkDriver(&driver); current_sense.init(); motor.linkCurrentSense(&current_sense);
  motor.voltage_sensor_align = 1; motor.current_limit = 5; motor.init(); motor.initFOC();
  meter.start(PERIODS / 16000.0f);
}
void loop() {
  static bool turning = false;
  if (turning) { motor.loopFOC(); motor.move(given("TARGET", 2)); return; }
  if (meter.step()) return;
  turning = true;
  Serial.print("result "); Serial.print((int)meter.refusal_cause); Serial.print(" "); Serial.print(meter.phase_resistance, 4); Serial.print(" "); Serial.print(motor.KV_rating, 3); Serial.print(" ");
  Serial.print(meter.deadtime_voltage, 4); Serial.print(" "); Serial.print(meter.deadtime_threshold, 4); Serial.print(" ");
#ifdef LINKED
  Serial.print(motor.deadtime_compensation, 4); Serial.print(" ");
#endif
  Serial.println(millis() / 1000.0f, 3);
  const int comp = given("COMP", 0);
  motor.deadtime_compensation = comp == 1 ? meter.deadtime_voltage * given("SCALE", 1) : comp == 2 ? given("U", .43f) : 0;
  motor.deadtime_comp_threshold = comp == 1 ? meter.deadtime_threshold : given("HALF", .13f);
  motor.torque_controller = TorqueControlType::foc_current;
  motor.controller = MotionControlType::velocity;
  motor.tuneCurrentController(given("BW", 60));
  motor.PID_velocity.P = .2f; motor.PID_velocity.I = .3f; motor.LPF_velocity.Tf = .05f; motor.current_limit = 1.5f; motor.PID_velocity.limit = 1.5f;
  motor.enable();
}
