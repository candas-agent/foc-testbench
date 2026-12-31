// The motor measured, then its velocity loop tuned from the values (trial, Candas1/simplefoc-work#139). Needs the library with tuneVelocityController().
// SENSOR_KIND 0 Halls, 1 encoder, 2 magnetic SPI. TUNE 0: PID_velocity by default, 1: tuneVelocityController(BW).
// From T0: target TARGET, at T0 + 3 s the opposite; the load of the simulator comes later.
#include "../deadtime/MotorCharacteriser.h"
#include "../deadtime/MotorCharacteriser.cpp"
static float given(const char* name, float usual) { const char* v = getenv(name); return v ? atof(v) : usual; }
const int PP = given("PP", 15); const float SUPPLY = given("SUPPLY", 26), LIMIT = given("LIMIT", 5);
BLDCMotor motor = BLDCMotor(PP);
BLDCDriver3PWM driver = BLDCDriver3PWM(9, 5, 6, 8);
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, A0, A2);
#if SENSOR_KIND == 0
HallSensor sensor = HallSensor(2, 3, 4, PP);
void doC() { sensor.handleC(); }
#elif SENSOR_KIND == 1
Encoder sensor = Encoder(2, 3, 2048);
#else
MagneticSensorSPI sensor = MagneticSensorSPI(AS5147_SPI, 10);
#endif
#if SENSOR_KIND < 2
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
#endif
MotorCharacteriser meter(motor);
void setup() {
  Serial.begin(115200);
  sensor.init();
#if SENSOR_KIND == 0
  sensor.enableInterrupts(doA, doB, doC);
#elif SENSOR_KIND == 1
  sensor.enableInterrupts(doA, doB);
#endif
  motor.linkSensor(&sensor);
  driver.voltage_power_supply = SUPPLY; driver.pwm_frequency = 16000; driver.init(); motor.linkDriver(&driver);
  current_sense.linkDriver(&driver); current_sense.init(); current_sense.skip_align = true; motor.linkCurrentSense(&current_sense);
  motor.voltage_sensor_align = given("ALIGN", 1); motor.current_limit = LIMIT; motor.init(); motor.initFOC();
  meter.start(PERIODS / 16000.0f);
}
void loop() {
  static int stage = 0; static float goal = given("TARGET", 2); const float t = millis() / 1000.0f - given("T0", 18);
  if (stage) {
    motor.loopFOC(); motor.move(t < 0 ? 0 : t < 3 ? goal : -goal);
    if (stage == 1 && t > -.5f) {     // the loop time is known
      stage = 2; int code = -1;
      motor.inertia *= given("WRONG", 1);  // as if the load had changed since the measurement
      if (given("TUNE", 0) > 0) code = motor.tuneVelocityController(given("BW", 0));
      Serial.print("result 0 "); Serial.print(code); Serial.print(" "); Serial.print(motor.PID_velocity.P, 6); Serial.print(" "); Serial.println(motor.PID_velocity.I, 6);
    }
    return;
  }
  if (meter.step()) return;
  if (meter.refusal_cause || t > -1) { Serial.print("result "); Serial.println((int)meter.refusal_cause ? (int)meter.refusal_cause : 99); exit(0); }
  stage = 1;
  motor.torque_controller = TorqueControlType::foc_current; motor.controller = MotionControlType::velocity;
  motor.tuneCurrentController(given("CBW", 200)); motor.LPF_velocity.Tf = given("TF", .005f);
  motor.PID_velocity.P = given("P", motor.PID_velocity.P); motor.PID_velocity.I = given("I", motor.PID_velocity.I);
  motor.updateCurrentLimit(LIMIT * .8f); motor.enable();
}
