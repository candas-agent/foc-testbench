/**
 * Known bugs of SimpleFOC that src/fixcheck does not cover, tried on the real microcontroller WITHOUT power and without a
 * motor. A line BAD = the library does not do what it should. Same rules as src/fixcheck: the drivers, the current senses
 * and the angle sensors of the motors are fakes (variables), no gate pin is ever configured.
 *
 * Real: the processor and its float unit, 32-bit pointers, clock, interrupts, pulseIn(), a timer, three free pins the
 * board drives and reads itself, and the I2C peripheral (nothing answers on the bus).
 * Not real (each line says so): motors are equations; SPI and one I2C answer are given in place of the transfer; the
 * clock is moved forward for the tests that last minutes; `--wrap` of the linker does it, the library is not changed.
 *
 * Results: text in fixcheck_log, read as src/fixcheck (tools/fixcheck.py --end END). After "TOTAL": a real wait of 36
 * minutes, then a command that may stop the program (its fault is caught and written). "END" is the last line.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <SPI.h>
#include <Wire.h>
#include <encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.h>

#ifndef FC_HOST
#include <PeripheralPins.h>
#endif

#if defined(FC_HOST)
#define PIN_1 5
#define PIN_2 6
#define PIN_3 7
#elif defined(STM32F1xx)
// gen 1 hoverboard mainboard: PB8, PB9, PB11 are not wired. PA2 (grounded on 3946) and the gate pins: never touched
#define PIN_1 PB8
#define PIN_2 PB9
#define PIN_3 PB11
#define SELF_HOLD_PIN PA5
#define I2C_SDA PB9
#define I2C_SCL PB8
#else
// B-G431B-ESC1: J8 solder pads (Hall / encoder inputs), nothing connected
#define PIN_1 PB6
#define PIN_2 PB7
#define PIN_3 PB8
#define I2C_SDA PB7
#define I2C_SCL PB8
extern const PinMap PinMap_TIM[];
const PinMap PinMap_TIM[] = {{PB_6, TIM4, STM_PIN_DATA_EXT(STM_MODE_AF_PP, GPIO_NOPULL, GPIO_AF2_TIM4, 1, 0)}, {NC, NP, 0}};
#endif
#ifndef WAIT_S
#define WAIT_S 2170  // 36 min 10 s: just above 2^31 us
#endif

#define FIXCHECK_MAGIC 0xF1C5C4ECu
extern "C" {
volatile uint32_t fixcheck_magic = 0;
volatile uint32_t fixcheck_len = 0;
char fixcheck_log[8000];
}
class LogPrint : public Print {
 public:
  size_t write(uint8_t c) override {
#ifdef FC_HOST
    { char t[2] = {(char)c, 0}; Serial.write((const uint8_t*)t, 1); }
#endif
    if (fixcheck_len < sizeof(fixcheck_log) - 1) { fixcheck_log[fixcheck_len] = c; fixcheck_len = fixcheck_len + 1; }
    return 1;
  }
  using Print::write;
} logp;

static int n_ok = 0, n_bad = 0;
static void check(const char* name, float v, float lo, float hi) {
  bool ok = v >= lo && v <= hi;  // NaN: false
  if (ok) n_ok++; else n_bad++;
  logp.print(ok ? "ok   " : "BAD  "); logp.print(name); logp.print(" = "); logp.print(v, 4);
  logp.print("  ["); logp.print(lo, 4); logp.print(" .. "); logp.print(hi, 4); logp.println("]");
}
static void info(const char* name, float v) { logp.print("info "); logp.print(name); logp.print(" = "); logp.println(v, 3); }

// ---- functions replaced at link time (-Wl,--wrap=...), only while a test asks for it ----
static bool clock_fake = false, delay_skip = false, bus_fake = false;
static unsigned long clock_us = 0, clock_ahead = 0;
static float adc_volts = 0, adc_a = 0, adc_b = 0;
static int pins_fake = -1;  // Hall state given in place of the pins, for the constructor's init()
static uint16_t spi_answer = 0;
extern "C" {
unsigned long __real__Z7_microsv();
unsigned long __wrap__Z7_microsv() { return clock_fake ? clock_us : __real__Z7_microsv() + clock_ahead; }
void __real__Z6_delaym(unsigned long);
void __wrap__Z6_delaym(unsigned long ms) { if (!delay_skip) __real__Z6_delaym(ms); }
float __wrap__Z21_readADCVoltageInlineiPKv(int, const void*) { return adc_volts; }
void* __wrap__Z19_configureADCInlinePKviii(const void*, int, int, int) { return (void*)1; }
float __wrap__Z22_readADCVoltageLowSideiPKv(int pin, const void*) { return pin ? adc_b : adc_a; }
void __wrap__Z30_startADC3PinConversionLowSidev() {}
#ifndef FC_HOST
int __real_digitalRead(uint32_t);
int __wrap_digitalRead(uint32_t pin) {
  if (pins_fake < 0) return __real_digitalRead(pin);
  return (pins_fake >> (pin == PIN_1 ? 2 : pin == PIN_2 ? 1 : 0)) & 1;
}
void __wrap__ZN8SPIClass5beginE13SPIDeviceMode(void*, int) {}
void __wrap__ZN8SPIClass16beginTransactionE11SPISettings(void*, SPISettings) {}
void __wrap__ZN8SPIClass14endTransactionEv(void*) {}
uint16_t __wrap__ZN8SPIClass10transfer16Etb(void*, uint16_t, bool) { return spi_answer; }
uint8_t __real__ZN7TwoWire15endTransmissionEh(void*, uint8_t);
uint8_t __wrap__ZN7TwoWire15endTransmissionEh(void* w, uint8_t stop) { return bus_fake ? 0 : __real__ZN7TwoWire15endTransmissionEh(w, stop); }
uint8_t __real__ZN7TwoWire11requestFromEhh(void*, uint8_t, uint8_t);
uint8_t __wrap__ZN7TwoWire11requestFromEhh(void* w, uint8_t a, uint8_t n) { return bus_fake ? n : __real__ZN7TwoWire11requestFromEhh(w, a, n); }
#endif
}

// ---- fakes ----
static uint32_t draw = 1;
static float noise(float size) { draw = draw * 1664525u + 1013904223u; return size * ((draw >> 8) * (2.0f / 16777216.0f) - 1.0f); }

class Port : public Stream {  // a serial port the test writes to and reads
 public:
  char in_buf[48] = "", out[200] = "";
  unsigned head = 0, n = 0;
  int available() override { return strlen(in_buf + head); }
  int read() override { return in_buf[head] ? in_buf[head++] : -1; }
  int peek() override { return in_buf[head] ? in_buf[head] : -1; }
  void flush() {}
  size_t write(uint8_t c) override { if (n < sizeof(out) - 1) { out[n++] = c; out[n] = 0; } return 1; }
  using Print::write;
  void send(const char* s) { strncpy(in_buf, s, sizeof(in_buf) - 1); head = n = 0; out[0] = 0; }
};

struct FakeAngle : Sensor {
  using Sensor::init;
  float a = 0;
  bool dead = false;
  float getSensorAngle() override { return dead ? -1.0f : a; }
};
static float positive(float x) { x = fmodf(x, _2PI); return x < 0 ? x + _2PI : x; }

// three legs and a star of three coils (R, L): the currents, and the angle a rotor without load takes
class FakeLegs : public BLDCDriver {
 public:
  PhaseState s[3] = {PHASE_ON, PHASE_ON, PHASE_ON};
  float R = 1, L = 0, i[3] = {0, 0, 0}, vmax = -1e6f, vmin = 1e6f;
  bool two_coils = false;  // hybrid stepper: coil A on A-C, coil B on B-C
  uint32_t last = 0;
  FakeLegs() { voltage_power_supply = voltage_limit = 12; dc_a = dc_b = dc_c = 0; initialized = true; }
  int init() override { return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b, float c) override {
    advance();
    dc_a = a; dc_b = b; dc_c = c;
    vmax = max(vmax, max(a, max(b, c))); vmin = min(vmin, min(a, min(b, c)));
  }
  void setPhaseState(PhaseState a, PhaseState b, PhaseState c) override { s[0] = a; s[1] = b; s[2] = c; }
  void target(float* t) {
    const float v[3] = {dc_a, dc_b, dc_c};
    if (two_coils) { t[0] = (v[0] - v[2]) / R; t[1] = (v[1] - v[2]) / R; t[2] = -t[0] - t[1]; return; }
    float mid = 0; int n = 0;
    for (int k = 0; k < 3; k++) if (s[k] == PHASE_ON) { mid += v[k]; n++; }
    for (int k = 0; k < 3; k++) t[k] = s[k] == PHASE_ON && n ? (v[k] - mid / n) / R : 0;
  }
  void advance() {
    uint32_t now = micros();
    float t[3]; target(t);
    const float k = L > 0 ? 1 - expf(-1e-6f * (float)(now - last) * R / L) : 1;
    for (int p = 0; p < 3; p++) i[p] += k * (t[p] - i[p]);
    last = now;
  }
};
class FakeCoils : public StepperDriver {
 public:
  float R = 1, L = 0, v[2] = {0, 0}, i[2] = {0, 0};
#ifdef FIXCHECK_FIXED
  void keep(float a, float b) { Ua = a; Ub = b; }
#else
  void keep(float, float) {}
#endif
  uint32_t last = 0;
  FakeCoils() { voltage_power_supply = voltage_limit = 12; initialized = true; }
  int init() override { return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b) override { advance(); v[0] = _constrain(a, -12, 12); v[1] = _constrain(b, -12, 12); keep(a, b); }
  void setPhaseState(PhaseState, PhaseState) override {}
  void advance() {
    uint32_t now = micros();
    const float k = L > 0 ? 1 - expf(-1e-6f * (float)(now - last) * R / L) : 1;
    for (int p = 0; p < 2; p++) i[p] += k * (v[p] / R - i[p]);
    last = now;
  }
};
// slot A, B, C reads the leg whose number is the "pin", with the gain the alignment changes; zero: small error of the zeros
class FakeSense : public CurrentSense {
 public:
  FakeLegs* legs = nullptr;
  FakeCoils* coils = nullptr;
  float zero = 0;
  PhaseCurrent_s given = {0, 0, 0};
  FakeSense() { pinA = 0; pinB = 1; pinC = 2; gain_a = gain_b = gain_c = 1; offset_ia = offset_ib = offset_ic = 0; initialized = true; driver_type = DriverType::BLDC; }
  int init() override { return 1; }
  float one(int pin, float gain) {
    if (!_isset(pin)) return 0;
    return gain * ((legs ? legs->i[pin] : coils->i[pin]) + zero + noise(0.001f));
  }
  PhaseCurrent_s getPhaseCurrents() override {
    if (legs) legs->advance(); else if (coils) coils->advance(); else return given;
    return {one(pinA, gain_a), one(pinB, gain_b), one(pinC, gain_c)};
  }
};
// a rotor that follows the field at once
struct Follower : Sensor {
  FakeLegs* legs; int pp; float el = 1.0f;  // rotor angle, electrical, within one mechanical turn
  float getSensorAngle() override {
    float t[3]; legs->target(t);
    const float al = t[0], be = (t[1] - t[2]) * _1_SQRT3;
    if (al * al + be * be > 1e-4f) {
      float d = fmodf(atan2f(be, al) - el, _2PI);
      if (d > _PI) d -= _2PI; else if (d < -_PI) d += _2PI;
      el = fmodf(el + d + _2PI * pp, _2PI * pp);
    }
    return positive(el / pp);
  }
};
static void ready(FOCMotor& m) {
  m.zero_electric_angle = 0; m.sensor_direction = Direction::CW; m.motor_status = FOCMotorStatus::motor_ready;
}

// ---- current sense ----
static void checksCurrentSense() {
  { FakeSense cs;  // 1 A on d, 0.02 A then -0.02 A on q, electrical angle 1 rad
    float v[2];
    for (int k = 0; k < 2; k++) {
      const float q = k ? -0.02f : 0.02f, al = cosf(1) - q * sinf(1), be = sinf(1) + q * cosf(1);
      cs.given = {al, -al / 2 + _SQRT3_2 * be, -al / 2 - _SQRT3_2 * be};
      v[k] = cs.getDCCurrent(1.0f);
    }
    check("dc_current: jump when q goes from 0.02 to -0.02 A, 1 A on d [A]", fabsf(v[0] - v[1]), 0, 0.1f); }
  { FakeSense cs; cs.pinB = NOT_SET; cs.given = {1, 0, 0};  // A and C measured, C is exactly 0: B is -1 A
#ifdef FIXCHECK_FIXED
    cs.phases = CurrentPhases::PhasesAC;
#endif
    check("phase C reads exactly 0 A (A = 1, B not measured): beta current", cs.getABCurrents(cs.given).beta, -0.5774f, -0.5773f); }
  { FakeLegs drv; FakeSense cs; cs.legs = &drv; cs.linkDriver(&drv); cs.pinA = 1; cs.pinB = 0;  // A and B swapped
    const int flag = cs.driverAlign(1.0f, true);
    info("BLDC, sensors A and B swapped: answer of the alignment (2 = swapped, 0 = failed)", flag);
    drv.setPwm(7, 5.5f, 5.5f);  // 1 A on A
    check("BLDC, sensors A and B swapped: current A read after the alignment, 1 A", cs.readAverageCurrents(5).a, 0.95f, 1.05f); }
  { FakeCoils drv; FakeSense cs; cs.coils = &drv; cs.linkDriver(&drv); cs.pinC = NOT_SET; cs.pinA = 1; cs.pinB = 0;
    cs.zero = -0.005f;  // zeros 5 mA off, as on a real board
    const int flag = cs.driverAlign(1.0f);
    info("stepper, sensors swapped: answer of the alignment (2 = swapped)", flag);
    drv.setPwm(1, 0);
    check("stepper, sensors swapped: current A read after the alignment, 1 A", cs.readAverageCurrents(5).a, 0.95f, 1.05f); }
  { FakeLegs drv; drv.two_coils = true; FakeSense cs; cs.legs = &drv; cs.linkDriver(&drv); cs.driver_type = DriverType::Hybrid;
    cs.pinA = 1; cs.pinB = 0; cs.zero = 0.005f;
    const int flag = cs.driverAlign(1.0f);
    drv.setPwm(1, 0, 0);
    const float a = cs.readAverageCurrents(5).a;
    info("hybrid stepper, sensors swapped: answer of the alignment (0 = failed)", flag);
    info("hybrid stepper, sensors swapped: current A read after it, 1 A", a);
    check("hybrid stepper: wrong current with a success announced", flag > 0 && fabsf(a - 1) > 0.05f, 0, 0); }
  { FakeCoils drv; drv.R = 2; drv.L = 0.002f; FakeAngle ang; ang.a = 1.0f;  // one shunt under each bridge: size of the current only
    LowsideCurrentSense cs(1.0f, 1.0f, 0, 1); cs.linkDriver(&drv);
    cs.offset_ia = cs.offset_ib = 0; cs.initialized = true; cs.skip_align = true;
    StepperMotor m(1, 2.0f); m.linkDriver(&drv); m.linkSensor(&ang); m.linkCurrentSense(&cs);
    m.voltage_limit = 6; m.current_limit = 2; m.controller = MotionControlType::torque; m.torque_controller = TorqueControlType::foc_current;
    m.PID_current_q.P = m.PID_current_d.P = 1; m.PID_current_q.I = m.PID_current_d.I = 200;
    m.init(); ready(m);
    for (int k = 0; k < 2000; k++) { drv.advance(); adc_a = fabsf(drv.i[0]); adc_b = fabsf(drv.i[1]); m.loopFOC(); m.move(0.5f); delayMicroseconds(100); }
    check("stepper, low side sensing, 0.5 A asked: size of the real current [A]", sqrtf(drv.i[0] * drv.i[0] + drv.i[1] * drv.i[1]), 0.4f, 0.6f); }
  { InlineCurrentSense cs(1.0f, 1.0f, 0, 1); delay_skip = true; float worst = 0;  // readings without noise: the mean is the reading
    for (int code = 37; code < 4096; code += 74) {
      adc_volts = code * (3.3f / 4096.0f); cs.init();
      worst = max(worst, fabsf(cs.offset_ia - adc_volts) / (3.3f / 4096.0f));
    }
    delay_skip = false;
    check("current offsets, readings without noise: worst error [ADC steps]", worst, 0, 0.001f); }
}

// ---- motors ----
static void run(Commander& c, Port& p, const char* line) { p.send(line); c.run(p, '\n'); }
static FOCMotor* commanded; static Commander* commander;
static void onMotor(char* t) { commander->motor(commanded, t); }
static int answered;
static void onA(char*) { answered++; }

static void checksMotor() {
  { FakeLegs drv; drv.R = 1; drv.L = 0.001f; FakeSense cs; cs.legs = &drv; cs.linkDriver(&drv);
    BLDCMotor m(7); m.linkDriver(&drv); m.linkCurrentSense(&cs); m.voltage_limit = 6; m.controller = MotionControlType::velocity_openloop;
    m.init(); m.characteriseMotor(1.0f);
    check("characteriseMotor(): resistance [ohm], 1 expected", m.phase_resistance, 0.95f, 1.05f);
    check("characteriseMotor(): inductance [mH], 1 expected", 1000 * m.phase_inductance, 0.9f, 1.1f); }
  { FakeCoils drv; drv.R = 2; drv.L = 0.002f; FakeSense cs; cs.coils = &drv; cs.pinC = NOT_SET; cs.linkDriver(&drv);
    StepperMotor m(50); m.linkDriver(&drv); m.linkCurrentSense(&cs); m.voltage_limit = 6; m.controller = MotionControlType::velocity_openloop;
    m.init(); m.characteriseMotor(1.0f); const float own = m.phase_resistance;
    Port p; Commander c(p); commander = &c; commanded = &m; c.add('M', onMotor);
    run(c, p, "MFP1\n");
    check("stepper: resistance by the command MFP / by its own function", m.phase_resistance / own, 0.97f, 1.03f); }
  for (int k = 0; k < 2; k++) {
    FakeLegs drv; Follower rotor; rotor.legs = &drv; rotor.pp = 7;
    BLDCMotor m(7); m.linkDriver(&drv); m.linkSensor(&rotor); m.voltage_limit = 6; m.voltage_sensor_align = 1;
    m.foc_modulation = k ? FOCModulationType::Trapezoid_150 : FOCModulationType::SinePWM;
    m.init(); const int flag = m.initFOC();
    check(k ? "Trapezoid_150: the alignment works" : "SinePWM: the alignment works", flag, 1, 1);
    float e = remainderf(m.zero_electric_angle, _2PI);
    check(k ? "Trapezoid_150: error of the angle found [deg]" : "SinePWM: error of the angle found [deg]", e * 57.3f, -16, 16);
  }
  { FakeLegs drv; Follower rotor; rotor.legs = &drv; rotor.pp = 7;
    BLDCMotor m(7); m.linkDriver(&drv); m.linkSensor(&rotor); m.voltage_limit = 6; m.voltage_sensor_align = 1;
    m.controller = MotionControlType::velocity; m.PID_velocity.P = 0; m.PID_velocity.I = 5;
    m.init(); m.initFOC();
    for (int k = 0; k < 200; k++) { m.move(20); delay(1); }  // the motor pushes against a stop
    info("second calibration: torque asked before it [V]", m.current_sp);
    Port p; Commander c(p); commander = &c; commanded = &m; c.add('M', onMotor);
    run(c, p, "MFR\n");
    check("second calibration: it works", (int)m.motor_status, 4, 4);
    for (int k = 0; k < 20; k++) { rotor.update(); m.move(); delay(2); }
    check("second calibration: torque asked after it, target 0, at rest [V]", m.current_sp, -0.1f, 0.1f);
    m.disable(); m.enable(); m.move();
    check("same after ME0, ME1 [V]", m.current_sp, -0.1f, 0.1f); }
  { FakeLegs drv; FakeAngle ang;  // the shaft does not move: no calibration
    BLDCMotor m(7); m.linkDriver(&drv); m.linkSensor(&ang); m.voltage_limit = 6; m.voltage_sensor_align = 1; m.init();
    Port p; Commander c(p); commander = &c; commanded = &m; c.add('M', onMotor);
    run(c, p, "MFR\n");
    check("calibration that fails: status (14 = failed)", (int)m.motor_status, 14, 14);
    check("calibration that fails: the answer is \"done\"", strstr(p.out, "done") != nullptr, 0, 0); }
  { FakeLegs drv; FakeAngle ang;
    BLDCMotor m(7); m.linkDriver(&drv); m.linkSensor(&ang); m.voltage_limit = 6; m.controller = MotionControlType::velocity_openloop;
    m.init(); ready(m);
    float cum = 0, prev = m.shaft_angle;
    for (int k = 0; k < 1400; k++) {  // 5 turns backward, the shaft follows
      m.move(-45); const float d = remainderf(m.shaft_angle - prev, _2PI); prev = m.shaft_angle;
      cum += d; ang.a = positive(cum); m.loopFOC(); delayMicroseconds(500);
    }
    Port p; Commander c(p); commander = &c; commanded = &m; c.add('M', onMotor);
    info("open loop: turns made by the shaft", m.shaftAngle() / _2PI);
    run(c, p, "MC2\n");
    check("open loop then position control: way to the new target [turns]", (m.target - m.shaftAngle()) / _2PI, -0.05f, 0.05f); }
  { FakeLegs drv; HybridStepperMotor m(50); m.linkDriver(&drv); m.voltage_limit = 12; m.foc_modulation = FOCModulationType::SpaceVectorPWM;
    m.controller = MotionControlType::velocity_openloop; m.init(); drv.vmax = -1e6f; drv.vmin = 1e6f;
    for (int k = 0; k < 64; k++) m.setPhaseVoltage(m.voltage_limit, 0, k * _2PI / 64);
    check("hybrid stepper at its voltage limit: volts above the supply of 12 V", drv.vmax - 12, -12, 0.01f); }
}

// ---- small functions ----
static BLDCMotor* example_motor;
static void doLimit(char* cmd) { commander->scalar(&example_motor->voltage_limit, cmd); }
static void doVelocity(char* cmd) { commander->scalar(&example_motor->velocity_limit, cmd); }
struct Counting : Commander { using Commander::Commander; };

static void checksSmall() {
  { PIDController pid(1, 0, 0, 0, 10); pid(NAN); delay(1); const float y = pid(1.0f), z = pid(1.0f); (void)y;
    check("PID, P = 1: output 2 calls after an input that is not a number", z, 0.99f, 1.01f); }
  { LowPassFilter f(0.001f); f(1.0f); delay(1); f(NAN); for (int k = 0; k < 20; k++) { delay(1); f(1.0f); }
    check("low-pass filter: output 20 ms after an input that is not a number", f(1.0f), 0.99f, 1.01f); }
  { FakeAngle s; s.a = 5.5f; s.dead = true; s.init(); s.dead = false; delay(1); s.update(); const float v = s.getVelocity();
    check("reading that fails at power-up: position, 5.5 rad", s.getAngle(), 5.49f, 5.51f);
    check("reading that fails at power-up: first speed, shaft at rest [rad/s]", v, -0.1f, 0.1f); }
  { static Commander c; Port p; answered = 0;
    for (int k = 0; k < 20; k++) c.add('A' + k, onA);
    run(c, p, "A\n"); run(c, p, "B\n"); run(c, p, "T\n");
    check("Commander, 20 commands: 3 sent, answered", answered, 3, 3);
    c.add('U', onA); answered = 0;
    run(c, p, "A\n"); run(c, p, "B\n"); run(c, p, "T\n");
    check("Commander, a 21st command added: 3 of the first sent, answered", answered, 3, 3); }
  { FakeLegs drv; BLDCMotor m(7); m.linkDriver(&drv); m.voltage_limit = 3; m.velocity_limit = 5; example_motor = &m;
    Port p; Commander c(p); commander = &c;
    // the lines of the example open_loop_position_example of the library tested
    c.add('L', doLimit, "voltage limit");
#ifdef FIXCHECK_FIXED
    c.add('V', doVelocity, "movement velocity");
#else
    c.add('V', doLimit, "movement velocity");
#endif
    (void)doVelocity;
    run(c, p, "V9\n");
    check("example open_loop_position: speed limit after V9", m.velocity_limit, 9, 9);
    check("example open_loop_position: voltage limit after V9 (3 before)", m.voltage_limit, 3, 3); }
}

// ---- MXLEMMING observer: voltages and currents of a motor that turns at a constant speed, the clock is given ----
struct Turning {
  const float R, L, psi; const int pp;
  BLDCMotor motor; MXLEMMINGObserverSensor* observer; FakeSense sense;
  float c = 1, s = 0, al = 0, be = 0;
  Turning(int pp, float R, float L, float KV, bool late) : R(R), L(L), psi(60 / (_SQRT3 * _PI * KV * pp * 2)), pp(pp), motor(pp) {
    if (!late) motor.KV_rating = KV;
    motor.phase_resistance = R; motor.phase_inductance = L; motor.axis_inductance = {L, L};
    observer = new MXLEMMINGObserverSensor(motor);
    motor.KV_rating = KV;
    motor.linkCurrentSense(&sense);
    clock_fake = true; observer->init();
  }
  ~Turning() { clock_fake = false; delete observer; }
  float dt, w, cr, sr;
  void speed(float mech, uint32_t us) { step_us = us; dt = us * 1e-6f; w = mech * pp; cr = cosf(w * dt); sr = sinf(w * dt); }
  uint32_t step_us;
  void step(float amps, float noise_a) {
    float nc = c * cr - s * sr, ns = s * cr + c * sr;
    const float fix = 1.5f - 0.5f * (nc * nc + ns * ns); nc *= fix; ns *= fix;
    const float mean_c = (ns - s) / (w * dt), mean_s = -(nc - c) / (w * dt), al1 = -amps * ns, be1 = amps * nc;
    motor.Ualpha = -R * amps * mean_s + (L * (al1 - al) + psi * (nc - c)) / dt;
    motor.Ubeta = R * amps * mean_c + (L * (be1 - be) + psi * (ns - s)) / dt;
    al = al1; be = be1; c = nc; s = ns;
    const float a = al, b = -al / 2 + _SQRT3_2 * be;
    sense.given = {a + noise(noise_a), b + noise(noise_a), -a - b + noise(noise_a)};
    clock_us += step_us;
    observer->update();
  }
  float error() { return fabsf(remainderf(observer->electrical_angle - atan2f(s, c), _2PI)); }
};
static void checksObserver() {
  for (int late = 0; late < 2; late++) {
    Turning t(15, 0.155f, 0.4e-3f, 17.17f, late); t.speed(10, 100); float worst = 0;
    for (int k = 0; k < 20000; k++) { t.step(1, 0.001f); if (k > 10000) worst = max(worst, t.error()); }
    check(late ? "observer, KV given after the constructor: worst angle error [rad]" : "observer, KV given before: worst angle error [rad]", worst, 0, 0.1f);
  }
  { Turning t(7, 0.030f, 14e-6f, 294, false); float worst = 0;
    t.speed(520, 330); for (int k = 0; k < 3000; k++) t.step(20, 0.01f);
    check("observer, 69 degrees between two calls: speed read, 520", t.observer->getVelocity(), 500, 540);
    float low = 1e6f;
    t.speed(680, 330); for (int k = 0; k < 3000; k++) {
      t.step(20, 0.01f); const float v = t.observer->getVelocity();
      if (k > 2000) { worst = max(worst, t.error()); low = min(low, v); }
    }
    check("observer, 90 degrees between two calls: lowest speed read, 680", low, 640, 720);
    info("observer, 90 degrees between two calls: worst angle error [rad]", worst); }
  { Turning t(7, 0.030f, 14e-6f, 294, false); t.speed(733, 230);
    auto gap = [&] { return remainderf(t.observer->angle_track - t.observer->electrical_angle, _2PI); };
    for (int k = 0; k < 4000; k++) t.step(20, 0.1f);
    const float before = gap(); const uint32_t t0 = millis();
    for (long k = 0; k < 2600000; k++) t.step(20, 0.1f);  // 10 minutes of the motor
    info("observer, many turns: time of this test [s]", (millis() - t0) / 1000.0f);
    check("observer, 10 min at 7000 rpm, 7 pole pairs: drift of the angle [deg]", (gap() - before) * 57.3f, -0.5f, 0.5f); }
}

#ifndef FC_HOST
// ---- buses ----
class FakeWire : public TwoWire {  // the bytes are given when bus_fake, else what the peripheral received
 public:
  uint8_t bytes[2] = {0, 0}; int at = 0;
  FakeWire(uint32_t sda, uint32_t scl) : TwoWire(sda, scl) {}
  int read() override { return bus_fake ? bytes[at++ & 1] : TwoWire::read(); }
};
static void checksBus() {
  { static FakeWire w(I2C_SDA, I2C_SCL);
    MagneticSensorI2C own(0x06, 14, 0x03, 8, false), ready_made(MT6701_I2C);
    bus_fake = true; own.init(&w); ready_made.init(&w);
    w.bytes[0] = 0x55; w.bytes[1] = 0xA7;  // 01010101 101001|11: the angle is 0x1569 of 16384
    w.at = 0; const float a = own.getSensorAngle(); w.at = 0; const float b = ready_made.getSensorAngle();
    check("I2C, answer given: MT6701_I2C [steps]", b / _2PI * 16384, 5480.9f, 5481.1f);
    check("I2C, answer given: same sensor by its own values [steps]", a / _2PI * 16384, 5480.9f, 5481.1f);
    MagneticSensorI2C s(MT6701_I2C); w.at = 0; w.bytes[0] = 0x33; w.bytes[1] = 0; s.init(&w);  // 0.2 turn
    w.at = 0; s.update(); const float a0 = s.getAngle();
    bus_fake = false;  // the real peripheral, no sensor on the wires
    const uint32_t t0 = micros(); s.update(); const uint32_t t = micros() - t0;
    check("I2C, real bus, no sensor answers: jump of the angle [rad]", s.getAngle() - a0, -0.01f, 0.01f);
    info("I2C, real bus, no sensor answers: time of the reading [ms]", t / 1000.0f);
    info("I2C, real bus, no sensor answers: error code of the library", s.currWireError);
    w.end(); }
  { MagneticSensorSPI first(PIN_3, 12, 0x3FFF), second(AS5147_SPI, PIN_3); static SPIClass spi;
    spi_answer = 0x3000;  // 0.75 turn, for both
    first.init(&spi); const float a = first.getSensorAngle(); second.init(&spi); const float b = second.getSensorAngle();
    check("SPI, answer given: first sensor, 12 bits [turn]", a / _2PI, 0.749f, 0.751f);
    check("SPI, answer given: second sensor, 14 bits [turn]", b / _2PI, 0.749f, 0.751f); }
}

// ---- real pins, interrupts and timer ----
static void level(int pin, bool up) {  // up: pull-up, down: driven low (an open Hall output does the same)
  if (up) pinMode(pin, INPUT_PULLUP);
  else { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
}
static void halls(int state) { level(PIN_1, state & 4); level(PIN_2, state & 2); level(PIN_3, state & 1); delayMicroseconds(500); }
static StepDirListener steps(PIN_2, PIN_3), both(PIN_2, PIN_3);
static void onStep() { steps.handle(); }
static void onBoth() { both.handle(); }
static HallSensor still(PIN_1, PIN_2, PIN_3, 15);
static const int SEQ[6] = {1, 5, 4, 6, 2, 3};  // sectors 0 to 5
static void turnHalls() {  // 6 positions, one every 10 ms: 7 rad/s, then rest
  still.init();
  for (int k = 0; k < 6; k++) { halls(SEQ[k]); still.update(); delay(10); }
}

static void checksPins() {
  { // PIN_2 is an output here and only its level is written: on the F103, each change between output and pull-up made one more edge
    auto hundred = [] {
      digitalWrite(PIN_2, LOW); pinMode(PIN_2, OUTPUT); delay(2); steps.count = both.count = 0;
      for (int k = 0; k < 100; k++) { digitalWrite(PIN_2, HIGH); delayMicroseconds(200); digitalWrite(PIN_2, LOW); delayMicroseconds(200); }
      detachInterrupt(digitalPinToInterrupt(PIN_2));
    };
    steps.init(); level(PIN_3, true); steps.enableInterrupt(onStep); hundred();
    check("steps and direction, interrupt on the rising edge: 100 steps sent", steps.count, 100, 100);
    both.init(); level(PIN_3, true); attachInterrupt(digitalPinToInterrupt(PIN_2), onBoth, CHANGE);  // as PciManager does on an Uno
    hundred();
    check("steps and direction, interrupt at both edges: 100 steps sent", both.count, 100, 100); }
  { int wrong = 0;
    for (int k = 0; k < 6; k++) {  // the rotor in each of the 6 positions at power-up. The levels are given: init() sets the pins as inputs
      HallSensor* h = new HallSensor(PIN_1, PIN_2, PIN_3, 15);
      h->electric_sector = 0; h->hall_state = 0;
      pins_fake = SEQ[k]; h->init(); h->update(); pins_fake = -1;
      if (h->electric_rotations != 0) wrong++;
      delete h;
    }
    check("halls: positions at power-up that start one electrical turn off, of 6", wrong, 0, 0); }
  { turnHalls(); const float v = still.getVelocity();
    check("halls: speed while turning at 7 rad/s", v, 6.0f, 7.5f);
    delay(200); check("halls: speed after 0.2 s at rest", still.getVelocity(), 0, 0);
    clock_ahead = 2160000000ul;
    check("halls: speed after 36 min at rest, clock moved forward", still.getVelocity(), 0, 0);
    clock_ahead = 0; }
}

static HardwareTimer* tim; static uint32_t tim_ch;
static void pwmSignal(int hz, float turn) {
  tim->setOverflow(hz, HERTZ_FORMAT);
  tim->setCaptureCompare(tim_ch, (uint32_t)(tim->getOverflow(TICK_FORMAT) * (128.0f + 4096.0f * turn) / 4351.0f), TICK_COMPARE_FORMAT);
}
MagneticSensorPWM slow(PIN_1, 115, 4351, 128, 4223), exact(PIN_1, 920, 4351, 128, 4223);
static void onEdge() { exact.handlePWM(); }
static void checksPwm() {
  PinName pn = digitalPinToPinName(PIN_1);
  tim = new HardwareTimer((TIM_TypeDef*)pinmap_peripheral(pn, PinMap_TIM));
  tim_ch = STM_PIN_CHANNEL(pinmap_function(pn, PinMap_TIM));
  pwmSignal(115, 0.5f); slow.init(); tim->setMode(tim_ch, TIMER_OUTPUT_COMPARE_PWM1, PIN_1); pwmSignal(115, 0.5f); tim->resume(); delay(30);
  int bad = 0;
  for (int k = 0; k < 100; k++) {
    const float turn = 0.03f + 0.0094f * k;
    pwmSignal(115, turn); delay(20); delayMicroseconds(937 * (k % 8));
    slow.update();
    if (fabsf(remainderf(slow.getMechanicalAngle() - turn * _2PI, _2PI)) > 0.06f) bad++;
  }
  check("PWM sensor at 115 Hz: wrong readings of 100", bad, 0, 0);
  // interrupt, magnet at rest, a sensor whose frequency is within 0.1 % of the one given. The timer output after enableInterrupt(),
  // which makes the pin an input
  float worst = 0, off = 0, at_hz = 0; int moved = 0, n_bad_mean = 0, n_all = 0;
  exact.init(); exact.enableInterrupt(onEdge); tim->setMode(tim_ch, TIMER_OUTPUT_COMPARE_PWM1, PIN_1);
  for (int d = -20; d <= 20; d += 10) for (int part = 0; part < 6; part++) {
    const float turn = 0.31f + part * 0.0631f;
    pwmSignal(920, turn);
    const uint32_t top = tim->getOverflow(TICK_FORMAT) * (1 + d * 5e-5f);
    tim->setOverflow(top, TICK_FORMAT); tim->setCaptureCompare(tim_ch, (uint32_t)(top * (128.0f + 4096.0f * turn) / 4351.0f), TICK_COMPARE_FORMAT);
    delay(20);
    exact.update(); exact.getVelocity(); delay(5); exact.update(); exact.getVelocity();
    off = max(off, fabsf(remainderf(exact.getMechanicalAngle() - turn * _2PI, _2PI)));
    float sum = 0; const uint32_t t0 = micros(); uint32_t before = t0, now = t0; bool any = false;
    while (now - t0 < 1000000) {
      exact.update(); const float v = exact.getVelocity(); any |= v != 0;
      now = micros(); sum += v * (now - before); before = now; delayMicroseconds(50);
    }
    const float mean = fabsf(sum / (now - t0));
    n_all++; moved += any; n_bad_mean += mean > 0.02f;
    if (mean > worst) { worst = mean; at_hz = d * 0.005f; }
  }
  check("PWM sensor by interrupt, control: worst angle error [rad]", off, 0, 0.03f);
  info("PWM sensor by interrupt, at rest: situations (angle, frequency) tried", n_all);
  info("PWM sensor by interrupt, at rest: situations where a speed is read at times", moved);
  info("PWM sensor by interrupt, at rest: situations with a wrong mean speed", n_bad_mean);
  info("PWM sensor by interrupt, at rest: frequency of the worst, difference [%]", at_hz);
  check("PWM sensor by interrupt, frequency within 0.1 %, at rest: worst mean speed [rad/s]", worst, 0, 0.02f);
  detachInterrupt(digitalPinToInterrupt(PIN_1)); tim->pause(); pinMode(PIN_1, INPUT_PULLUP);
}

// ---- last: MST without a sensor uses the address 0. A fault ends the program: it is written, then the text is sent for ever ----
extern "C" void HardFault_Handler() {
  logp.println("BAD  command MST without a sensor: the processor stops (hard fault)"); logp.println("END");
  fixcheck_magic = FIXCHECK_MAGIC;
  for (;;) {
#if defined(FIXCHECK_SERIAL) && defined(USART_ISR_TXE)
    for (uint32_t k = 0; k < fixcheck_len; k++) { while (!(USART2->ISR & USART_ISR_TXE)) {} USART2->TDR = fixcheck_log[k]; }
#endif
    for (volatile uint32_t k = 0; k < 20000000; k++) {}
  }
}
static void commandWithoutSensor() {
  static FakeLegs drv; static BLDCMotor m(7); m.linkDriver(&drv);
  static Port p; static Commander c(p); commander = &c; commanded = &m; c.add('M', onMotor);
  logp.println("info MST (read) without a sensor: sent");
  run(c, p, "MST\n"); logp.print("info MST (read) without a sensor, answer: "); logp.println(p.out);
  logp.println("info MST0.01 without a sensor: sent");
  run(c, p, "MST0.01\n"); delay(5); logp.print("info MST0.01 without a sensor, answer: "); logp.println(p.out);
  logp.println("BAD  command MST without a sensor: no fault, it reads and writes near the address 0");
}
#endif

void setup() {
#ifdef SELF_HOLD_PIN
  pinMode(SELF_HOLD_PIN, OUTPUT); digitalWrite(SELF_HOLD_PIN, HIGH);
#endif
#if defined(FIXCHECK_SERIAL) || defined(FC_HOST)
  Serial.begin(115200);
#endif
  delay(100);
  logp.print("fixcheck, library "); logp.println(FIXCHECK_LIB);
#ifdef FC_PINS_ONLY
  checksPins(); checksPwm();
#else
  checksCurrentSense(); checksMotor(); checksSmall(); checksObserver();
#endif
#if !defined(FC_HOST) && !defined(FC_PINS_ONLY)
  checksBus(); checksPins(); checksPwm();
#endif
  logp.print("TOTAL ok "); logp.print(n_ok); logp.print(", BAD "); logp.println(n_bad);
  fixcheck_magic = FIXCHECK_MAGIC;
#ifdef FC_HOST
  sim_end();
#else
  turnHalls();
#endif
}

void loop() {
#ifndef FC_HOST
  static bool finished = false; static const uint32_t t0 = millis();
  if (!finished && millis() - t0 > WAIT_S * 1000ul) {
    finished = true;
    check("halls: speed after 36 min at rest, real wait", still.getVelocity(), 0, 0);
    commandWithoutSensor();
    logp.println("END");
  }
#ifdef FIXCHECK_SERIAL
  Serial.write((const uint8_t*)fixcheck_log, fixcheck_len);
#endif
  delay(5000);
#endif
}
