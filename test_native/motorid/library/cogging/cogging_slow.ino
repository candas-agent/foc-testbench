// A motor with an angle sensor turned slowly forward then back by the usual velocity loop of SimpleFOC (trial, Candas1/simplefoc-work#139).
// Angle and mean iq of each ms go to a file, cogging_slow.py finds the cogging torque in them. SENSOR_KIND 1 encoder, 2 magnetic SPI.
#include <SimpleFOC.h>
static float given(const char* name, float usual) { const char* v = getenv(name); return v ? atof(v) : usual; }
const int PP = given("PP", 7); const float SPEED = given("SPEED", 1), TURNS = given("TURNS", 1.2), WAIT = given("WAIT", .3);
BLDCMotor motor = BLDCMotor(PP, NOT_SET, given("KV", 294));
BLDCDriver3PWM driver = BLDCDriver3PWM(9, 5, 6, 8);
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, A0, A2);
#if SENSOR_KIND == 1
Encoder sensor = Encoder(2, 3, 2048);
void doA() { sensor.handleA(); }
void doB() { sensor.handleB(); }
#else
MagneticSensorSPI sensor = MagneticSensorSPI(AS5147_SPI, 10);
#endif
FILE* out;
void setup() {
  Serial.begin(115200);
  sensor.init();
#if SENSOR_KIND == 1
  sensor.enableInterrupts(doA, doB);
#endif
  motor.linkSensor(&sensor);
  driver.voltage_power_supply = given("SUPPLY", 12); driver.pwm_frequency = 16000; driver.init(); motor.linkDriver(&driver);
  current_sense.linkDriver(&driver); current_sense.init(); current_sense.skip_align = true; motor.linkCurrentSense(&current_sense);
  motor.phase_resistance = given("R", .031); motor.axis_inductance = {given("L", 25e-6), given("L", 25e-6)}; motor.inertia = given("J", 8.2e-5);
  motor.voltage_sensor_align = given("ALIGN", .5); motor.current_limit = given("LIMIT", 5);
  motor.torque_controller = TorqueControlType::foc_current; motor.controller = MotionControlType::velocity;
  motor.init(); motor.tuneCurrentController(given("CBW", 200)); motor.LPF_velocity.Tf = given("TF", .005f); motor.initFOC();
  motor.updateCurrentLimit(given("LIMIT", 5));
  out = fopen(getenv("LOG"), "w");
}
void loop() {
  static uint32_t start = micros(), last = start; static float sum = 0; static int count = 0, stage = 0;
  motor.loopFOC();
  sum += motor.current.q; count++;
  const uint32_t now = micros();
  static const float leg = WAIT + TURNS * _2PI / SPEED;
  const float t = (now - start) * 1e-6f - 1;
  if (!stage && t > -.5f) { stage = 1; Serial.print("tuned "); Serial.println(motor.tuneVelocityController(given("BW", 0))); }
  motor.move(t < 0 ? 0 : t < leg ? SPEED : -SPEED);
  if (now - last >= 1000) {
    last += 1000;
    if (t > 0) fprintf(out, "%.6f %.6f %.5f\n", now * 1e-6, motor.sensor_direction * sensor.getAngle(), sum / count);
    sum = count = 0;
    if (t > 2 * leg) { fclose(out); exit(0); }
  }
}
