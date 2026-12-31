// MotorCharacteriser (trial, Candas1/simplefoc-work#139): the setup() of a usual SimpleFOC program, then one line.
// -DSENSOR_KIND 0 Halls, 1 encoder, 2 magnetic SPI, 3 magnetic I2C, 4 no sensor; -DPERIODS PWM periods per step; -DBLOCKING: run() instead of step() in loop(); -DMOTOR_KIND 0 three phases, 1 stepper on two H-bridges (4PWM, inline sense), 2 stepper on a three phase driver; -DSIX: 6PWM driver and three current sensors, as the B-G431B-ESC1
#ifndef PERIODS
#define PERIODS 1
#endif
#include "MotorCharacteriser.h"
#include "MotorCharacteriser.cpp"
// the simulated motor of the run (PC only): pole pairs, supply, current limit, alignment voltage
static float given(const char* name, float usual) { const char* v = getenv(name); return v ? atof(v) : usual; }
const int POLE_PAIRS = given("PP", 15); const float SUPPLY = given("SUPPLY", 26), LIMIT = given("LIMIT", 5), ALIGN = given("ALIGN", 1);
#if MOTOR_KIND == 1
using Motor = StepperMotor;
#elif MOTOR_KIND == 2
using Motor = HybridStepperMotor;
#else
using Motor = BLDCMotor;
#endif
Motor motor = Motor(POLE_PAIRS, given("GIVEN_R", NOT_SET), given("GIVEN_KV", NOT_SET));
#ifdef FAULTS
#include "faults.h"
#else
BLDCDriver3PWM driver = BLDCDriver3PWM(9, 5, 6, 8);
LowsideCurrentSense current_sense = LowsideCurrentSense(100.0f, A0, A2);
#define FROZEN false
#endif
#if SENSOR_KIND == 0
HallSensor sensor = HallSensor(2, 3, 4, POLE_PAIRS);
void doA() { if (!FROZEN) sensor.handleA(); }
void doB() { if (!FROZEN) sensor.handleB(); }
void doC() { if (!FROZEN) sensor.handleC(); }
#elif SENSOR_KIND == 1
Encoder sensor = Encoder(2, 3, given("PPR", 2048));
void doA() { if (!FROZEN) sensor.handleA(); }
void doB() { if (!FROZEN) sensor.handleB(); }
#elif SENSOR_KIND == 2
// -DLATE=n: a sensor that says what it saw n readings ago (test of sensor_lag)
#ifndef LATE
#define LATE 0
#endif
int late = LATE;
struct LateSensor : MagneticSensorSPI { using MagneticSensorSPI::MagneticSensorSPI; float seen[LATE + 1] = {}; int n = 0; float getSensorAngle() override { const float now = MagneticSensorSPI::getSensorAngle(); if (!late) return now; seen[n % (LATE + 1)] = now; n++; return n <= LATE ? now : seen[n % (LATE + 1)]; } };
LateSensor sensor = LateSensor(AS5147_SPI, 10);
#elif SENSOR_KIND == 3
MagneticSensorI2C sensor = MagneticSensorI2C(AS5600_I2C);
#endif
MotorCharacteriser meter(motor);
float started;

void setup() {
  Serial.begin(115200);
#if SENSOR_KIND == 3
  Wire.setClock(400000);
#endif
#if SENSOR_KIND < 4
  sensor.init();
#endif
#if SENSOR_KIND == 0
  sensor.enableInterrupts(doA, doB, doC);
#elif SENSOR_KIND == 1
  sensor.enableInterrupts(doA, doB);
#endif
#if SENSOR_KIND < 4
  motor.linkSensor(&sensor);
#else
  motor.controller = MotionControlType::velocity_openloop;
#endif
  driver.voltage_power_supply = SUPPLY; driver.pwm_frequency = 16000; driver.init(); motor.linkDriver(&driver);
  current_sense.linkDriver(&driver); current_sense.init(); motor.linkCurrentSense(&current_sense);
  motor.voltage_sensor_align = ALIGN; motor.current_limit = LIMIT; motor.init();
#ifdef FAULTS
  current_sense.skip_align = given("SKIP", 0) > 0;
#endif
  // initFOC() wants to see 1/101 of a turn: refused with 100 pole pairs, which turn by 1/100 less what the friction holds back. The direction given skips it
  if (POLE_PAIRS >= 100) motor.sensor_direction = SENSOR_KIND == 1 ? Direction::CCW : Direction::CW;
  for (int n = given("DRAW", 0); n > 0; n--) current_sense.getPhaseCurrents();  // other values of the noise, on the simulator
  motor.initFOC();
  if (given("SPIN", 0) != 0) {  // the rotor already turns when the measurement starts
    motor.enable(); float angle = 0;
    for (const uint32_t from = millis(); millis() - from < 2500;) {
      const float speed = given("SPIN", 0) * min(1.f, (millis() - from) / 2000.0f);
      angle = _normalizeAngle(angle + speed * POLE_PAIRS * 1e-4f);
      motor.setPhaseVoltage(ALIGN + speed * POLE_PAIRS * given("SPIN_FLUX", .037f), 0, angle); delayMicroseconds(100);
    }
    motor.disable(); _delay(20);
  }
  started = millis() / 1000.0f;
#ifdef BLOCKING
  meter.run();
#else
  meter.start(PERIODS / 16000.0f);
#endif
}
void loop() {
  static bool said = false;
#ifdef FAULTS
  fault_time += PERIODS / 16000.0f; open_phase();
#endif
  if (meter.step() || said) return;
  said = true;
  const float x[] = {(float)meter.refusal_cause, meter.phase_resistance, meter.axis_inductance.q * 1000, meter.axis_inductance.d * 1000, motor.KV_rating, meter.inertia, meter.dry_friction, meter.viscous_friction, meter.deadtime_voltage, meter.deadtime_threshold, meter.held_seconds, meter.seconds, (float)meter.tries, _isset(meter.zero_shift) ? meter.zero_shift * 57.29578f : 0, started,
    meter.phase_resistance_margin, meter.axis_inductance_margin.q * 1000, meter.axis_inductance_margin.d * 1000, meter.flux_linkage_margin / meter.flux_linkage * motor.KV_rating, meter.inertia_margin, meter.dry_friction_margin, meter.viscous_friction_margin, meter.sensing_delay, (float)sizeof meter, meter.supply_scale, meter.sense_scale};
  SimpleFOCDebug::enable(&Serial); meter.print();
  Serial.print("result"); for (float v : x) { Serial.print(" "); Serial.print(v, 10); } Serial.println();
#if defined(CHECK_ZERO) && SENSOR_KIND < 4
  // is the zero right? the wheel is turned slowly by more than one turn; the simulator knows the real angle at each of these times
#if SENSOR_KIND == 2
  late = 0;
#endif
  motor.enable(); Serial.print("lag "); Serial.println(meter.sensor_lag * 1e6f, 1);
  const uint32_t from = _micros(); uint32_t told = 0;
  while (_micros() - from < 4500000) {
    const uint32_t t = _micros() - from; motor.setPhaseVoltage(0, 1.2f, _normalizeAngle(t * 30e-6f)); sensor.update();
    if (t - told > 2000) { told = t; Serial.print("angle "); Serial.print(_micros() * 1e-6, 6); Serial.print(" "); Serial.println(motor.electricalAngle(), 5); }
    delayMicroseconds(100);
  }
  motor.disable();
#endif
  if (getenv("PP")) exit(0);     // one of many motors: no need to go on
}
