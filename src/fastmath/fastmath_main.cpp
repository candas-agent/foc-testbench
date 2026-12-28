/**
 * Where the time of the current loop goes on a board without FPU, and what lighter calculations would save (fastfoc.h).
 * NO PERIPHERAL: no PWM, ADC or pin is configured, the motor cannot move. The driver, the current sense and the hall
 * sensor are the library's formulas on variables in RAM (LowsideCurrentSense::getPhaseCurrents, BLDCDriver6PWM::setPwm and
 * the duty to compare value conversion of _writeDutyCycle6PWM are copied, HallSensor::update is the real one).
 * Not counted: register accesses, look-up of the ADC channel, interrupts.
 *  1. parts of the library, cycles per call;  2. variants of the functions, cycles;  3. whole loopFOC, cycles;
 *  4. compare values of each loop against dev on the same inputs (fixed dt).
 * The two last loops take the position from a hall estimator in integers (interpolated, with the speed; an edge every 16
 * calls), the last one with a fixed time step and no clock: the content of a six-step firmware's FOC. Their position is
 * not the one of dev: their difference of compare values means nothing.
 * Results in the global `fm`, read by tools/fastmath_read.py.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include "fastfoc.h"
using namespace fast;

#define FM_MAGIC 0x5E2F0F02u
enum Part { P_MICROS, P_HALL_UPDATE, P_EL_ANGLE, P_PHASE_CURRENTS, P_CLARKE, P_PARK, P_LPF, P_PID, P_SET_PHASE_VOLTAGE,
            P_SET_PWM, P_MOVE_VELOCITY, P_HALL_VELOCITY, N_PARTS };
enum Fn { F_SC_DEV, F_SC_TABLE, F_SC_BITS, F_SC_POLY, F_SC_ROT, F_SC_FIXED, F_SC_LIBM, F_AT_DEV, F_AT_BITS, F_AT_SMALL,
          F_AT_FIXED, F_AT_LIBM, F_NORM_DEV, F_NORM_FAST, F_SQRT_DEV, F_SQRT_NEWTON, F_SQRT_LIBM, F_CONS_DEV, F_CONS_BITS,
          F_ABS_LIB, F_ABS_BITS, F_HALF_MUL, F_HALF_BITS, F_ADD, F_MUL, F_DIV, F_LESS_FLOAT, F_LESS_BITS, N_FNS };
enum LoopKind { L_DEV, L_FLOAT, L_BITS, L_FIXED, L_FIXED_INT, L_FIXED_EST, L_FIXED_EST_DT, N_LOOPS };

struct Results {
  uint32_t magic, state, cpu_hz, sizes;       // sizes: N_PARTS | N_FNS << 8 | N_LOOPS << 16
  uint32_t part[N_PARTS][2];                  // mean, max
  uint32_t fn[N_FNS][2];
  uint32_t loop[N_LOOPS][2];
  uint32_t loop_voltage;                      // dev, torque mode voltage, mean
  uint32_t range_ok;
  int32_t diff_max[N_LOOPS];                  // [ticks] against dev
  uint32_t diff_sum[N_LOOPS], diff_n;         // [ticks], sum over the three phases
} fm;

#ifdef FM_HOST  // PC check of the results, no cycle counter
static inline uint32_t cycles() { return 0; }
#else
static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
#endif
static uint32_t empty_cost;
static volatile float sink;
static volatile int32_t isink;

#define N_IN 256
static float in_a[N_IN], in_x[N_IN], in_y[N_IN], in_big[N_IN];
static int32_t in_xi[N_IN], in_yi[N_IN], in_ra[N_IN], in_rb[N_IN];
static volatile int32_t adc_a, adc_b;        // what the injected ADC registers would hold
static volatile int32_t ccr[3];              // what the timer compare registers would hold

struct Stat {
  uint32_t sum = 0, mx = 0, n = 0;
  void add(uint32_t t) { t -= empty_cost; sum += t; if (t > mx) mx = t; n++; }
  void to(uint32_t* out) { out[0] = sum / n; out[1] = mx; }
};
#define TIME(st, code) do { const uint32_t t0_ = cycles(); code; const uint32_t t1_ = cycles(); st.add(t1_ - t0_); } while (0)

// ---------- library side, on RAM
#define ARR 2000
#define VBUS 26.0f
struct RamDriver : BLDCDriver {
  int init() override { voltage_power_supply = voltage_limit = VBUS; pwm_frequency = 16000; return initialized = true; }
  void enable() override {}
  void disable() override {}
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
  __attribute__((noinline)) void setPwm(float Ua, float Ub, float Uc) override {  // BLDCDriver6PWM::setPwm of dev
    Ua = _constrain(Ua, 0, voltage_limit);
    Ub = _constrain(Ub, 0, voltage_limit);
    Uc = _constrain(Uc, 0, voltage_limit);
    dc_a = _constrain(Ua / voltage_power_supply, 0.0f, 1.0f);
    dc_b = _constrain(Ub / voltage_power_supply, 0.0f, 1.0f);
    dc_c = _constrain(Uc / voltage_power_supply, 0.0f, 1.0f);
    write(dc_a, dc_b, dc_c);
  }
  volatile uint32_t arr = ARR - 1;
  __attribute__((noinline)) void write(float a, float b, float c) {
    ccr[0] = (uint32_t)(a * (arr + 1));
    ccr[1] = (uint32_t)(b * (arr + 1));
    ccr[2] = (uint32_t)(c * (arr + 1));
  }
} driver;

static const float ADC_CONV = 3.3f / 4096.0f;
__attribute__((noinline)) static float readAdc(int pin, const void*) { return (pin == 1 ? adc_a : adc_b) * ADC_CONV; }
struct RamCurrentSense : CurrentSense {
  float offset_ia = 2040 * ADC_CONV, offset_ib = 2055 * ADC_CONV, gain_a, gain_b;
  int pinA = 1, pinB = 2, pinC = _NC;
  RamCurrentSense() { gain_a = 1.0f / 0.0108f / -2.5f; gain_b = 1.0f / 0.0114f / -2.5f; initialized = true; }
  int init() override { return 1; }
  int driverAlign(float, bool) override { return 1; }
  __attribute__((noinline)) PhaseCurrent_s getPhaseCurrents() override {  // LowsideCurrentSense of dev
    PhaseCurrent_s current;
    current.a = (!_isset(pinA)) ? 0 : (readAdc(pinA, nullptr) - offset_ia) * gain_a;
    current.b = (!_isset(pinB)) ? 0 : (readAdc(pinB, nullptr) - offset_ib) * gain_b;
    current.c = (!_isset(pinC)) ? 0 : (readAdc(pinC, nullptr) - offset_ia) * gain_a;
    return current;
  }
} cs;

// the real update(); getVelocity() of dev copied, with the time between two edges that the pins would have given
struct RamHall : HallSensor {
  RamHall() : HallSensor(1, 2, 3, 15) {}
  volatile long edge_ts = 0, edge_diff = 35000;
  float getVelocity() override {
    noInterrupts();
    long last_pulse_timestamp = edge_ts;
    long last_pulse_diff = edge_diff;
    interrupts();
    if (last_pulse_diff == 0 || ((long)(_micros() - last_pulse_timestamp) > last_pulse_diff * 2)) return 0;
    return direction * (_2PI / (float)cpr) / (last_pulse_diff / 1000000.0f);
  }
} hall;

struct RamHw : Hw {
  void raw(int32_t* a, int32_t* b) override { *a = adc_a; *b = adc_b; }
  void ticks(int32_t a, int32_t b, int32_t c) override { ccr[0] = a; ccr[1] = b; ccr[2] = c; }
  bool phase(uint32_t* p) override { *p = hall.electric_sector * 10923u; return true; }
  volatile int hall_code = 1;
  int halls() override { return hall_code; }
} hw;

BLDCMotor dev(15);
FastFloat<false> light(15);
FastFloat<true> bits(15);
FastFixed fixed(15), fixed_int(15), fixed_est(15), fixed_est_dt(15);
static HallEstimator est[2];
BLDCMotor* const motors[N_LOOPS] = {&dev, &light, &bits, &fixed, &fixed_int, &fixed_est, &fixed_est_dt};
FastMotor* const fasts[N_LOOPS] = {nullptr, &light, &bits, &fixed, &fixed_int, &fixed_est, &fixed_est_dt};

static void setupMotor(BLDCMotor& m) {
  m.linkDriver(&driver);
  m.linkSensor(&hall);
  m.linkCurrentSense(&cs);
  m.torque_controller = TorqueControlType::foc_current;
  m.controller = MotionControlType::torque;
  m.foc_modulation = FOCModulationType::SpaceVectorPWM;
  m.sensor_direction = Direction::CCW;
  m.zero_electric_angle = 2.09f;
  m.voltage_limit = VBUS / _SQRT3;
  m.current_limit = 2;
  m.current_sp = 0.8f;
  const float bw = 100;  // [Hz], as on the bench
  m.PID_current_q.P = m.PID_current_d.P = 0.4e-3f * _2PI * bw;
  m.PID_current_q.I = m.PID_current_d.I = 0.17f * _2PI * bw;
  m.PID_current_q.limit = m.PID_current_d.limit = m.voltage_limit;
  m.LPF_current_q.Tf = m.LPF_current_d.Tf = 1 / (_2PI * bw * 5);
  m.PID_velocity.limit = m.current_limit;
  m.enabled = 1;
  m.motor_status = FOCMotorStatus::motor_ready;
}
static void restart(int l) {
  BLDCMotor& m = *motors[l];
  m.PID_current_q.reset(); m.PID_current_d.reset();
  m.LPF_current_q = LowPassFilter(m.LPF_current_q.Tf, m.LPF_current_q.Ts);
  m.LPF_current_d = LowPassFilter(m.LPF_current_d.Tf, m.LPF_current_d.Ts);
  m.PID_current_q(0); m.PID_current_d(0);
  if (fasts[l]) fasts[l]->restart();
}
// input i: the hall position moves on, the ADC codes give a current close to the target, in phase with the angle
static void input(int i) {
  hall.electric_sector = i % 6;
  hall.electric_rotations = 40 + i / 6;
  static const uint8_t CODE[6] = {1, 3, 2, 6, 4, 5};
  hw.hall_code = CODE[(i / 16) % 6];
  adc_a = in_ra[i]; adc_b = in_rb[i];
}

template <class F> static void fn1(int id, const float* in, F f) {
  Stat st;
  for (int i = 0; i < N_IN; i++) { const float a = in[i]; TIME(st, sink = f(a)); }
  st.to(fm.fn[id]);
}
template <class F> static void fn2(int id, F f) {
  Stat st;
  for (int i = 0; i < N_IN; i++) { const float y = in_y[i], x = in_x[i]; TIME(st, sink = f(y, x)); }
  st.to(fm.fn[id]);
}
template <class F> static void sc(int id, F f) {
  Stat st;
  for (int i = 0; i < N_IN; i++) { float s, c; const float a = in_a[i]; TIME(st, f(a, &s, &c)); sink = s; sink = c; }
  st.to(fm.fn[id]);
}
#define NI __attribute__((noinline)) static float
NI consDev(float x) { return _constrain(x, -5.0f, 5.0f); }
NI consBits(float x) { return limitBits(x, 5.0f); }
NI absLib(float x) { return fabsf(x); }
NI absTrick(float x) { return absBits(x); }
NI halfMul(float x) { return 0.5f * x; }
NI halfBits(float x) { return scale2(x, -1); }
NI fAdd(float x, float y) { return x + y; }
NI fMul(float x, float y) { return x * y; }
NI fDiv(float x, float y) { return x / y; }
NI lessFloat(float x, float y) { return x < y ? x : y; }
NI lessBits(float x, float y) { return key(x) < key(y) ? x : y; }
NI sqrtLibm(float x) { return sqrtf(x); }

static void functions() {
  sc(F_SC_DEV, _sincos); sc(F_SC_TABLE, sincosTable); sc(F_SC_BITS, sincosTableBits); sc(F_SC_POLY, sincosPoly);
  static Rotation rot;
  sc(F_SC_ROT, [](float, float* s, float* c) { rot.turn(0.0531f); *s = rot.s; *c = rot.c; });
  sc(F_SC_LIBM, [](float a, float* s, float* c) { *s = sinf(a); *c = cosf(a); });
  Stat f, g;
  for (int i = 0; i < N_IN; i++) {
    const uint32_t p = i * 257u;
    int32_t s, c;
    TIME(f, sincosFixed(p, &s, &c));
    isink = s; isink = c;
    const int32_t y = in_yi[i], x = in_xi[i];
    TIME(g, isink = atan2Fixed(y, x));
  }
  f.to(fm.fn[F_SC_FIXED]); g.to(fm.fn[F_AT_FIXED]);
  fn2(F_AT_DEV, _atan2); fn2(F_AT_BITS, atan2Bits); fn2(F_AT_SMALL, atan2Small); fn2(F_AT_LIBM, atan2f);
  fn1(F_NORM_DEV, in_big, _normalizeAngle); fn1(F_NORM_FAST, in_big, normalizeFast);
  static float pos[N_IN];
  for (int i = 0; i < N_IN; i++) pos[i] = 0.01f + in_a[i] * in_a[i];
  fn1(F_SQRT_DEV, pos, _sqrtApprox); fn1(F_SQRT_NEWTON, pos, sqrtNewton); fn1(F_SQRT_LIBM, pos, sqrtLibm);
  fn1(F_CONS_DEV, in_x, consDev); fn1(F_CONS_BITS, in_x, consBits);
  fn1(F_ABS_LIB, in_x, absLib); fn1(F_ABS_BITS, in_x, absTrick);
  fn1(F_HALF_MUL, in_x, halfMul); fn1(F_HALF_BITS, in_x, halfBits);
  fn2(F_ADD, fAdd); fn2(F_MUL, fMul); fn2(F_DIV, fDiv); fn2(F_LESS_FLOAT, lessFloat); fn2(F_LESS_BITS, lessBits);
}

static void parts() {
  Stat st[N_PARTS];
  for (int i = 0; i < N_IN; i++) {
    if (i % 32 == 0) restart(L_DEV);
    input(i);
    TIME(st[P_MICROS], isink = _micros());
    TIME(st[P_HALL_UPDATE], hall.update());
    float el;
    TIME(st[P_EL_ANGLE], el = dev.electricalAngle());
    PhaseCurrent_s ph; ABCurrent_s ab; DQCurrent_s dq;
    TIME(st[P_PHASE_CURRENTS], ph = cs.getPhaseCurrents());
    TIME(st[P_CLARKE], ab = cs.getABCurrents(ph));
    TIME(st[P_PARK], dq = cs.getDQCurrents(ab, el));
    float q, u;
    TIME(st[P_LPF], q = dev.LPF_current_q(dq.q));
    TIME(st[P_PID], u = dev.PID_current_q(0.8f - q));
    TIME(st[P_SET_PHASE_VOLTAGE], dev.setPhaseVoltage(u, 0.1f, el));
    const float a = dev.Ua, b = dev.Ub, c = dev.Uc;
    TIME(st[P_SET_PWM], driver.setPwm(a, b, c));
    hall.edge_ts = _micros();
    TIME(st[P_HALL_VELOCITY], sink = hall.getVelocity());
    dev.controller = MotionControlType::velocity;
    TIME(st[P_MOVE_VELOCITY], dev.move(2.0f));
    dev.controller = MotionControlType::torque;
    dev.current_sp = 0.8f;
  }
  for (int p = 0; p < N_PARTS; p++) st[p].to(fm.part[p]);
}

static void loops() {
  fixed_est_dt.dt_fixed = 62;  // [us] 16 kHz
  for (int l = 0; l < N_LOOPS; l++) {
    Stat st;
    for (int k = 0; k < 8; k++)
      for (int i = 0; i < N_IN; i++) {
        if (i % 32 == 0) restart(l);
        input(i);
        TIME(st, motors[l]->loopFOC());
      }
    st.to(fm.loop[l]);
  }
  Stat st;
  dev.torque_controller = TorqueControlType::voltage;
  for (int i = 0; i < N_IN; i++) { input(i); TIME(st, dev.loopFOC()); }
  dev.torque_controller = TorqueControlType::foc_current;
  uint32_t r[2];
  st.to(r);
  fm.loop_voltage = r[0];
}

static void compare() {
  const float ts = 354e-6f;
  dev.PID_current_q.Ts = dev.PID_current_d.Ts = dev.LPF_current_q.Ts = dev.LPF_current_d.Ts = ts;
  for (int l = 0; l < N_LOOPS; l++) { if (fasts[l]) fasts[l]->dt_fixed = 354; restart(l); }
  for (int n = 0; n < 2048; n++) {
    if (n % 128 == 0) for (int l = 0; l < N_LOOPS; l++) restart(l);
    input(n % N_IN);
    int32_t ref[3];
    for (int l = 0; l < N_LOOPS; l++) {
      motors[l]->loopFOC();
      for (int j = 0; j < 3; j++) {
        if (l == 0) { ref[j] = ccr[j]; continue; }
        const int32_t d = abs(ccr[j] - ref[j]);
        if (d > fm.diff_max[l]) fm.diff_max[l] = d;
        fm.diff_sum[l] += d;
      }
    }
    fm.diff_n += 3;
  }
}

void setup() {
#ifndef FM_HOST
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  fm.cpu_hz = SystemCoreClock;
#endif
  fm.magic = FM_MAGIC;
  fm.sizes = N_PARTS | N_FNS << 8 | N_LOOPS << 16;
  empty_cost = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty_cost) empty_cost = t; }

  uint32_t g = 1;
  for (int i = 0; i < N_IN; i++) {
    g ^= g << 13; g ^= g >> 17; g ^= g << 5;
    const float mag = 0.01f + 0.01f * (g % 1000), ang = i * (_2PI / N_IN) - _PI;
    in_y[i] = mag * sinf(ang); in_x[i] = mag * cosf(ang);
    in_yi[i] = (int32_t)(30000 * sinf(ang)); in_xi[i] = (int32_t)(30000 * cosf(ang));
    in_a[i] = ((i * 97) % N_IN) * (_2PI / N_IN);
    in_big[i] = -100.0f + 0.79f * i;
    // 0.8 A on q at the angle of input(i), seen by the two sensors, with a few codes of noise
    const float el = -(float)(i % 6) * _PI_3 - 2.09f;
    const float ia = -0.8f * sinf(el), ib = -0.8f * sinf(el - _120_D2R);
    in_ra[i] = 2040 + (int32_t)(ia * 0.0108f * -2.5f / ADC_CONV) + (int32_t)(g >> 8) % 5 - 2;
    in_rb[i] = 2055 + (int32_t)(ib * 0.0114f * -2.5f / ADC_CONV) + (int32_t)(g >> 12) % 5 - 2;
  }
  driver.init();
  hall.direction = Direction::CW;
  hall.use_interrupt = true;  // update() copies the state, reads no pin
  hw.offset_a = 2040; hw.offset_b = 2055;
  hw.amps_a = ADC_CONV * cs.gain_a; hw.amps_b = ADC_CONV * cs.gain_b;
  hw.arr = ARR;
  for (int l = 0; l < N_LOOPS; l++) {
    setupMotor(*motors[l]);
    if (fasts[l]) { fasts[l]->hw = &hw; fasts[l]->config(); }
  }
  fixed_int.int_angle = true;
  fixed_est.est = &est[0]; fixed_est_dt.est = &est[1];
  fm.range_ok = fixed.range_ok;
  fm.state = 1; parts();
  fm.state = 2; functions();
  fm.state = 3; loops();
  fm.state = 4; compare();
  fm.state = 5;
}

void loop() {}
