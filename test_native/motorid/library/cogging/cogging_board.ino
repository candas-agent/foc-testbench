// The board measures the cogging in one turn (CoggingMeter.h, trial, Candas1/simplefoc-work#139), then turns at SPEED: OFF s without the compensation,
// then with it. SENSOR_KIND 1 encoder, 2 magnetic SPI. Prints the waves found and the time when the compensation comes on.
#include "CoggingMeter.h"
static float given(const char* name, float usual) { const char* v = getenv(name); return v ? atof(v) : usual; }
const int PP = given("PP", 7); const float SPEED = given("SPEED", 1), PHASE = given("OFF", 3);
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
CoggingMeter cogging(motor);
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
}
void loop() {
  static uint32_t start = millis(); static int stage = 0;
  motor.loopFOC();
  motor.move(!stage ? 0 : cogging.running ? cogging.speed : SPEED);
  cogging.update();
  if (stage == 3) motor.feed_forward_current.q = cogging.compensation();
  const float t = (millis() - start) * 1e-3f;
  if (!stage && t > .5f) {
    stage = 1;
    if (given("BW", 0) >= 0) motor.tuneVelocityController(given("BW", 0));      // below 0: the default gains
    cogging.speed = given("MEASURE", 8);
    cogging.start();
  } else if (stage == 1 && !cogging.running) {
    stage = 2; start = millis();
    Serial.print("result "); Serial.print(millis()); Serial.print(" "); Serial.print(cogging.friction, 6);
    for (int i = 0; i < cogging.found; i++) { Serial.print(" "); Serial.print(cogging.wave[i].per_turn); Serial.print(" "); Serial.print(cogging.wave[i].cosine, 6); Serial.print(" "); Serial.print(cogging.wave[i].sine, 6); }
    Serial.println();
  } else if (stage == 2 && t > PHASE) stage = 3;
  else if (stage == 3 && t > 2 * PHASE) exit(0);
}
