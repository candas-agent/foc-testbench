/**
 * Known bugs of SimpleFOC, checked on the real microcontroller WITHOUT power and without a motor: the same firmware
 * is built with the library as it is (dev) and with all the fixes (test/all-known-fixes).
 *
 * The motor cannot be driven: the BLDC driver, its current sense and its angle sensor are fakes (plain variables), no
 * gate pin is ever configured. Real hardware used: clock, interrupts, pulseIn(), and three free pins that the board
 * drives and reads itself (no wire): a timer makes the PWM signal of an angle sensor, pull-ups make Hall signals.
 *
 * Results: text in fixcheck_log (RAM, tools/fixcheck.py reads it by SWD); also on Serial with -D FIXCHECK_SERIAL.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <PeripheralPins.h>

#if defined(STM32F1xx)
// gen 1 hoverboard mainboard: PB8, PB9, PB11 are not wired. PA2 (grounded on 3946) and the gate pins: never touched
#define PIN_1 PB8
#define PIN_2 PB9
#define PIN_3 PB11
#define SELF_HOLD_PIN PA5
#else
// B-G431B-ESC1: J8 solder pads (Hall / encoder inputs), nothing connected
#define PIN_1 PB6
#define PIN_2 PB7
#define PIN_3 PB8
// the core leaves PB6 out of its table (weak) for this board; with this one no gate pin can be given to a timer either
extern const PinMap PinMap_TIM[];
const PinMap PinMap_TIM[] = {{PB_6, TIM4, STM_PIN_DATA_EXT(STM_MODE_AF_PP, GPIO_NOPULL, GPIO_AF2_TIM4, 1, 0)}, {NC, NP, 0}};
#endif

#define FIXCHECK_MAGIC 0xF1C5C4ECu
extern "C" {
volatile uint32_t fixcheck_magic = 0;  // FIXCHECK_MAGIC once all the checks are done
volatile uint32_t fixcheck_len = 0;
char fixcheck_log[6000];
}

class LogPrint : public Print {
 public:
  size_t write(uint8_t c) override {
    if (fixcheck_len < sizeof(fixcheck_log) - 1) { fixcheck_log[fixcheck_len] = c; fixcheck_len = fixcheck_len + 1; }
    return 1;
  }
} logp;

class NullPrint : public Print {
 public:
  size_t write(uint8_t) override { return 1; }
} nullp;

static int n_ok = 0, n_bad = 0;
static void check(const char* name, float v, float lo, float hi) {
  bool ok = v >= lo && v <= hi;  // NaN: false
  if (ok) n_ok++; else n_bad++;
  logp.print(ok ? "ok   " : "BAD  "); logp.print(name); logp.print(" = "); logp.print(v, 4);
  logp.print("  ["); logp.print(lo, 4); logp.print(" .. "); logp.print(hi, 4); logp.println("]");
}
static void info(const char* name, float v) {
  logp.print("info "); logp.print(name); logp.print(" = "); logp.println(v, 2);
}

// ---- fakes ----
class FakeDriver : public BLDCDriver {
 public:
  PhaseState s[3] = {PHASE_OFF, PHASE_OFF, PHASE_OFF};
  int init() override { initialized = true; return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float a, float b, float c) override { dc_a = a; dc_b = b; dc_c = c; }
  void setPhaseState(PhaseState a, PhaseState b, PhaseState c) override { s[0] = a; s[1] = b; s[2] = c; }
};
class FakeSense : public CurrentSense {
 public:
  PhaseCurrent_s i = {0, 0, 0};
  int init() override { initialized = true; return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return i; }
};
class FakeAngle : public Sensor {
 public:
  float a = 0;
  float getSensorAngle() override { return a; }
};
struct Rig {  // a new motor for each check
  FakeDriver drv; FakeSense cs; FakeAngle ang; BLDCMotor m;
  Rig(float R = NOT_SET, float KV = NOT_SET, float L = NOT_SET) : m(7, R, KV, L) {
    drv.voltage_power_supply = 12; drv.voltage_limit = 12; drv.init();
    cs.linkDriver(&drv); cs.init();
    m.linkDriver(&drv); m.linkSensor(&ang);
    m.voltage_limit = 6; m.current_limit = 2; m.velocity_limit = 20;
    m.init(); m.enable();
    m.zero_electric_angle = 0; m.sensor_direction = Direction::CW;
    m.motor_status = FOCMotorStatus::motor_ready;
  }
};

static float spread(FakeDriver& d) { return max(d.dc_a, max(d.dc_b, d.dc_c)) - min(d.dc_a, min(d.dc_b, d.dc_c)); }

// ---- calculations and control ----
static void checksMath() {
  float worst = 0;
  for (float x = 0.001f; x < 1000.0f; x *= 1.013f) worst = max(worst, fabsf(_sqrt(x) / sqrtf(x) - 1.0f));
  check("sqrt: worst error [%]", 100 * worst, 0, 0.3f);
  check("sine of -1 rad", _sin(-1.0f), -0.8425f, -0.8405f);
  check("atan2(0, 0)", _atan2(0.0f, 0.0f), 0, 0);
  { LowPassFilter f(0.01f); check("low-pass filter: first output for 5", f(5.0f), 4.99f, 5.01f); }
  { PIDController p(0, 100, 0, 0, 1000);
    p(1.0f); delay(300); p.reset(); check("PID: output just after a reset, 0.3 s off", p(1.0f), 0, 0.5f); }
}

static void checksControl() {
  { Rig r; r.m.updateCurrentLimit(-1); check("current limit after a request of -1 (2 before)", r.m.current_limit, 2, 2);
    r.m.updateVoltageLimit(NAN); check("voltage limit after a request of NaN (6 before)", r.m.voltage_limit, 6, 6);
    r.m.updateVelocityLimit(-5); check("speed limit after a request of -5 (20 before)", r.m.velocity_limit, 20, 20); }
  { Rig r; Commander c; char bad[] = "WT9\n"; c.motor(&r.m, bad);
    check("modulation after the command WT9 (0 before)", (int)r.m.foc_modulation, 0, 3);
    r.m.monitor_decimals = 4; char get[] = "M#\n"; c.motor(&r.m, get);
    check("monitor decimals after a read (4 before)", r.m.monitor_decimals, 4, 4); }
  { Rig r; r.cs.i = {0, -0.8660254f, 0.8660254f};  // -1 A on q at angle 0
    check("DC current at the angle 0, -1 A on q", r.cs.getDCCurrent(0.0f), -1.05f, -0.95f); }
  { Rig r; r.m.foc_modulation = FOCModulationType::Trapezoid_120; r.m.setPhaseVoltage(2, 0, 0.1f);
    int off = 0; for (PhaseState s : r.drv.s) off += s != PHASE_ON;
    check("trapezoid: phases off", off, 1, 1);
    r.m.foc_modulation = FOCModulationType::SinePWM; r.m.setPhaseVoltage(2, 0, 0.1f);
    off = 0; for (PhaseState s : r.drv.s) off += s != PHASE_ON;
    check("sine after a trapezoid: phases still off", off, 0, 0); }
  { Rig r; r.m.foc_modulation = FOCModulationType::Trapezoid_150; r.m.modulation_centered = 0;
    float low = 100;
    for (int k = 0; k < 24; k++) {
      r.m.setPhaseVoltage(k & 1 ? 2 : -2, 0, 0.13f + k * 0.26f);
      low = min(low, min(r.drv.dc_a, min(r.drv.dc_b, r.drv.dc_c)));
    }
    check("trapezoid not centred: lowest phase voltage", low, -0.001f, 0.001f); }
  { Rig r(1.0f); r.m.torque_controller = TorqueControlType::voltage; r.m.controller = MotionControlType::torque;
    r.m.move(3); r.m.loopFOC(); float before = spread(r.drv);
    r.m.torque_controller = TorqueControlType::foc_current;  // no current sense linked
    r.m.move(1); r.m.loopFOC();
    check("voltage applied before a mode that cannot work [V]", before, 4.0f, 6.5f);
    check("current mode without a current sense: voltage left [V]", spread(r.drv), 0, 0.01f); }
  { Rig r(1.0f); r.m.torque_controller = TorqueControlType::estimated_current; r.m.controller = MotionControlType::torque;
    r.m.feed_forward_current.q = 0.2f; r.m.current_sp = 1.0f;
    for (int k = 0; k < 10; k++) r.m.loopFOC();
    check("current target after 10 loops, feed forward 0.2 A (1 before)", r.m.current_sp, 1, 1); }
  { Rig r(1.0f); r.m.torque_controller = TorqueControlType::estimated_current; r.m.controller = MotionControlType::torque;
    r.m.linkCurrentSense(&r.cs); r.cs.i = {0, 8.66f, -8.66f}; r.m.LPF_current_q.Tf = 0.005f;
    r.m.monitor_port = &nullp; r.m.monitor_downsample = 1; r.m.monitor_variables = _MON_CURR_Q; r.m.current_sp = 1.0f;
    for (int k = 0; k < 100; k++) { r.m.loopFOC(); delayMicroseconds(500); }
    float before = r.m.voltage.q; delay(3); r.m.monitor(); r.m.loopFOC();
    check("voltage changed by the monitoring [V]", fabsf(r.m.voltage.q - before), 0, 0.02f); }
  { Rig r(1.0f, 100.0f); r.m.motor_status = FOCMotorStatus::motor_ready; r.m.tuneCurrentController(0);
    check("status after a refused tuning (4 = ready)", (int)r.m.motor_status, 4, 4); }
  { Rig r(1.0f); r.m.axis_inductance.q = 0.001f; r.m.tuneCurrentController(100);
    check("tuning with the q inductance only: P gain of d", r.m.PID_current_d.P, 0.6f, 0.66f); }
  { Rig r(1.0f, 100.0f); r.m.torque_controller = TorqueControlType::estimated_current;
    r.m.controller = MotionControlType::velocity_openloop; float v[2];
    for (int d = 0; d < 2; d++) {
      for (int k = 0; k < 200; k++) { r.m.move(d ? -10 : 10); r.m.loopFOC(); delayMicroseconds(300); }
      v[d] = r.m.voltage.q;
    }
    check("open loop: voltage backward - forward [V]", v[1] - v[0], -0.05f, 0.05f); }
  { Rig r; r.m.controller = MotionControlType::angle_openloop; r.m.velocity_limit = 5;
    r.m.move(-100); delay(1); r.m.move(-100);
    check("open loop angle: speed shown while turning back", r.m.shaft_velocity, -5.01f, -4.99f); }
}

// ---- Hall sensors, real pins and interrupts ----
static void level(int pin, bool up) {  // up: pull-up, down: driven low (an open Hall output does the same)
  if (up) pinMode(pin, INPUT_PULLUP);
  else { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
}
static void halls(int state) { level(PIN_1, state & 4); level(PIN_2, state & 2); level(PIN_3, state & 1); delayMicroseconds(500); }
HallSensor hall1(PIN_1, PIN_2, PIN_3, 15), hall2(PIN_1, PIN_2, PIN_3, 15);
static void h1a() { hall1.handleA(); }
static void h1b() { hall1.handleB(); }
static void h1c() { hall1.handleC(); }
static uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }

static void checksHall() {
  static const int SEQ[6] = {1, 5, 4, 6, 2, 3};  // sectors 0 to 5
  hall2.init(); halls(1); hall2.update(); halls(5); hall2.update();
  check("halls: pins read back (5)", hall2.hall_state, 5, 5);
  float a0 = hall2.getSensorAngle();
  halls(7); hall2.update();
  check("halls: angle moved by the impossible state 111 [rad]", hall2.getSensorAngle() - a0, 0, 0);
  halls(5); hall2.update();
  // one edge not seen: it comes before the interrupts are enabled (or while two edges share one interrupt)
  hall1.init(); halls(1); hall1.update();
  level(PIN_1, true); delayMicroseconds(500);
  hall1.enableInterrupts(h1a, h1b, h1c);
  level(PIN_1, true); level(PIN_2, false);
  level(PIN_3, true); delayMicroseconds(500);
  hall1.hall_state = 1; hall1.electric_sector = 0; hall1.electric_rotations = 0;
  long n0 = hall1.total_interrupts;
  level(PIN_3, false); delayMicroseconds(500);  // 101 -> 100
  hall1.update();
  check("halls: interrupts received", hall1.total_interrupts - n0, 1, 3);
  check("halls: state after a missed interrupt (4)", hall1.hall_state, 4, 4);
  // normal rotation, one electrical turn forward and back
  for (int k = 3; k <= 8; k++) halls(SEQ[k % 6]);
  hall1.update(); check("halls: sectors after one more turn (8)", hall1.electric_rotations * 6 + hall1.electric_sector, 8, 8);
  for (int k = 7; k >= 2; k--) halls(SEQ[k % 6]);
  hall1.update(); check("halls: sectors after the turn back (2)", hall1.electric_rotations * 6 + hall1.electric_sector, 2, 2);
  uint32_t sum = 0;
  for (int k = 0; k < 60; k++) {
    noInterrupts();
    int st = SEQ[k % 6], old = SEQ[(k + 5) % 6], ch = st ^ old;
    level(PIN_1, st & 4); level(PIN_2, st & 2); level(PIN_3, st & 1); delayMicroseconds(200);
    uint32_t t = cycles();
    if (ch & 4) hall1.handleA(); else if (ch & 2) hall1.handleB(); else hall1.handleC();
    sum += cycles() - t;
    interrupts();
  }
  info("cycles of a Hall interrupt handler", sum / 60.0f);
  detachInterrupt(digitalPinToInterrupt(PIN_1)); detachInterrupt(digitalPinToInterrupt(PIN_2)); detachInterrupt(digitalPinToInterrupt(PIN_3));
}

// ---- PWM angle sensor (AS5600 type), real signal from a timer on PIN_1, real pulseIn() ----
#define PWM_HZ 920
static HardwareTimer* tim; static uint32_t tim_ch;
static float turn; static bool lost;
static void applyTurn() {
  uint32_t top = tim->getOverflow(TICK_FORMAT);
  tim->setCaptureCompare(tim_ch, lost ? 0 : (uint32_t)(top * (128.0f + 4096.0f * turn) / 4351.0f), TICK_COMPARE_FORMAT);
}
static void signalOn() { tim->setMode(tim_ch, TIMER_OUTPUT_COMPARE_PWM1, PIN_1); applyTurn(); tim->resume(); }
static float angleError(float a) {
  float e = fmodf(a - turn * _2PI, _2PI);
  if (e > _PI) e -= _2PI; else if (e < -_PI) e += _2PI;
  return fabsf(e);
}
MagneticSensorPWM pwm1(PIN_1, PWM_HZ, 4351, 128, 4223), pwm2(PIN_1, PWM_HZ, 4351, 128, 4223);
static void onEdge() { pwm2.handlePWM(); }

static void checksPwm() {
  PinName pn = digitalPinToPinName(PIN_1);
  tim = new HardwareTimer((TIM_TypeDef*)pinmap_peripheral(pn, PinMap_TIM));
  tim_ch = STM_PIN_CHANNEL(pinmap_function(pn, PinMap_TIM));
  tim->setOverflow(PWM_HZ, HERTZ_FORMAT);
  turn = 0.5f; lost = false;
  pwm1.init(); signalOn(); delay(5);
  float worst = 0; int bad = 0; uint32_t longest = 0;
  for (int k = 0; k < 100; k++) {
    turn = 0.03f + 0.0094f * k; applyTurn(); delay(3); delayMicroseconds(137 * (k % 8));
    uint32_t t = micros(); pwm1.update(); longest = max(longest, micros() - t);
    float e = angleError(pwm1.getMechanicalAngle());
    if (e > 0.06f) bad++; worst = max(worst, e);
  }
  check("PWM sensor: wrong readings of 100, at any instant", bad, 0, 0);
  info("PWM sensor: worst error [rad]", worst);
  info("PWM sensor: longest reading [us]", longest);
  // 4 pulses lost
  turn = 0.6f; applyTurn(); delay(5);
  for (int k = 0; k < 50; k++) { pwm1.update(); if (angleError(pwm1.getMechanicalAngle()) < 0.06f) break; delayMicroseconds(271); }
  check("PWM sensor: angle error before the lost pulses [rad]", angleError(pwm1.getMechanicalAngle()), 0, 0.06f);
  float a0 = pwm1.getAngle(), jump = 0; longest = 0;
  lost = true; applyTurn(); uint32_t t0 = millis();
  while (millis() - t0 < 5) { uint32_t t = micros(); pwm1.update(); longest = max(longest, micros() - t); jump = max(jump, fabsf(pwm1.getAngle() - a0)); }
  lost = false; applyTurn(); delay(3);
  check("PWM sensor: angle jump when 4 pulses are lost [rad]", jump, 0, 0.06f);
  info("PWM sensor: longest reading without a signal [us]", longest);
  // turning at 100 rad/s. No interrupt here: at an edge of the signal it would shift what pulseIn() measures. The next
  // duty cycle is computed before the reading and written just after the falling edge, for the next period.
  const float turn_step = 100.0f / _2PI / PWM_HZ;
  const uint32_t top = tim->getOverflow(TICK_FORMAT);
  float vmax = 0, vmin = 1e6f; double vsum = 0; int n = 0;
  for (int k = 0; k < PWM_HZ + 40; k++) {
    turn += turn_step; if (turn >= 1) turn -= 1;
    uint32_t ticks = top * (128.0f + 4096.0f * turn) / 4351.0f;
    pwm1.update(); tim->setCaptureCompare(tim_ch, ticks, TICK_COMPARE_FORMAT);
    float v = pwm1.getVelocity();
    if (k < 40) { t0 = millis(); continue; }
    vmax = max(vmax, v); vmin = min(vmin, v); vsum += v; n++;
  }
  info("PWM sensor: time of these readings [ms]", millis() - t0);
  info("PWM sensor: readings in 1 s", n);
  check("PWM sensor, 100 rad/s: highest speed read", vmax, 95, 130);
  check("PWM sensor, 100 rad/s: lowest speed read", vmin, 70, 105);
  check("PWM sensor, 100 rad/s: mean speed read", vsum / n, 97, 103);
  // read by interrupt, magnet at rest
  turn = 0.5f; applyTurn();
  pwm2.init(); pwm2.enableInterrupt(onEdge); signalOn(); delay(10);
  for (int k = 0; k < 20; k++) { pwm2.update(); pwm2.getVelocity(); delay(3); }  // the start is not counted
  float vabs = 0; t0 = millis();
  while (millis() - t0 < 1000) { pwm2.update(); vabs = max(vabs, fabsf(pwm2.getVelocity())); delayMicroseconds(1000000 / PWM_HZ); }
  info("PWM sensor by interrupt: highest speed read at rest", vabs);
  detachInterrupt(digitalPinToInterrupt(PIN_1));
  tim->pause(); pinMode(PIN_1, INPUT_PULLUP);
}

// ---- time ----
template <typename F> static float cost(F f) {
  uint32_t sum = 0;
  for (int k = 0; k < 256; k++) { noInterrupts(); uint32_t t = cycles(); f(k); sum += cycles() - t; interrupts(); }
  return sum / 256.0f;
}
static volatile float sink;
static void times() {
  info("CPU clock [MHz]", SystemCoreClock / 1e6f);
  info("cycles sqrt", cost([](int k) { sink = _sqrt(0.01f + k); }));
  info("cycles sine", cost([](int k) { sink = _sin(k * 0.0245f); }));
  info("cycles atan2", cost([](int k) { sink = _atan2(k - 100.0f, 57.0f); }));
  level(PIN_2, false);
  info("cycles of 3 digitalWrite (enable pins of a 3PWM driver)", cost([](int) { digitalWrite(PIN_2, LOW); digitalWrite(PIN_2, LOW); digitalWrite(PIN_2, LOW); }));
  static const char* const NAMES[4] = {"cycles loopFOC, voltage", "cycles loopFOC, dc_current", "cycles loopFOC, foc_current", "cycles loopFOC, estimated_current"};
  for (int mode = 0; mode < 4; mode++) {
    Rig r(1.0f, 100.0f, 0.001f); r.m.linkCurrentSense(&r.cs); r.cs.i = {0.5f, 0.2f, -0.7f};
    r.m.foc_modulation = FOCModulationType::SpaceVectorPWM;
    r.m.controller = MotionControlType::torque; r.m.torque_controller = (TorqueControlType)mode; r.m.current_sp = 0.5f;
    info(NAMES[mode], cost([&](int k) { r.ang.a = k * 0.0245f; r.m.loopFOC(); }));
  }
}

void setup() {
#ifdef SELF_HOLD_PIN
  pinMode(SELF_HOLD_PIN, OUTPUT); digitalWrite(SELF_HOLD_PIN, HIGH);
#endif
#ifdef FIXCHECK_SERIAL
  Serial.begin(115200);
#endif
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  delay(100);
  logp.print("fixcheck, library "); logp.println(FIXCHECK_LIB);
  checksMath(); checksControl(); checksHall(); checksPwm(); times();
  logp.print("TOTAL ok "); logp.print(n_ok); logp.print(", BAD "); logp.println(n_bad);
  fixcheck_magic = FIXCHECK_MAGIC;
}

void loop() {
#ifdef FIXCHECK_SERIAL
  Serial.write((const uint8_t*)fixcheck_log, fixcheck_len);
#endif
  delay(5000);
}
