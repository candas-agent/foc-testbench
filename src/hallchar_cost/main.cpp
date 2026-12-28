/**
 * Time of HallMotorCharacteriser (experimental class of the Arduino-FOC fork, Candas1/simplefoc-work#139) on a board.
 * NO PERIPHERAL: the driver and the current sense below do the same calculations as BLDCDriver6PWM and LowsideCurrentSense
 * but write to memory; no PWM, ADC or pin is configured, the motor cannot move. The currents and halls come from the small wheel
 * model of src/motorid_cost, calculated between the timed calls, so the test runs slower than real time.
 * Not counted: ADC and timer registers, interrupt entry. Results in `hall_cost`, read by tools/hallchar_cost_read.py.
 * The same file is a sketch for Arduino-FOC-sim, to get the check sum of a PC: test_native/motorid/library/cost_on_pc.py.
 */
#include <SimpleFOC.h>
#define private public  // to know the phase of each step; does not change the class
#include <characterisation/HallMotorCharacteriser.h>
#undef private

#ifdef HALL_COST_PC
static uint32_t cycles() { return 0; }
#else
static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }  // DWT_CYCCNT
#endif

#define COST_MAGIC 0x31DC0C1Au
#define PHASES 9
struct Results {
  uint32_t magic, state, cpu_hz, status;                       // state 1: running, 5: done; status of the class at the end
  uint32_t n[PHASES], step_mean[PHASES], step_max[PHASES];     // step() by phase of the test [cycles]
  uint32_t io_mean;                                            // part of step() in getPhaseCurrents() and setPwm()
  uint32_t poll_mean, poll_max, poll_periods;                  // poll() in the free wheel test: per step, longest call and its steps
  uint32_t solve[3];                                           // poll() that ends the voltage steps, the halls, the test
  uint32_t sum;                                                // check sum of the duty cycles
  float r, l, kv, dead, phase[3], hall[3];
} hall_cost;

static uint32_t io;
static float ia, ib;                                           // stationary axes

struct MemoryDriver : public BLDCDriver {
  int init() override { return 1; }
  void enable() override {}
  void disable() override {}
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
  void setPwm(float Ua, float Ub, float Uc) override {
    const uint32_t t = cycles();
    Ua = _constrain(Ua, 0, voltage_limit); Ub = _constrain(Ub, 0, voltage_limit); Uc = _constrain(Uc, 0, voltage_limit);
    dc_a = _constrain(Ua / voltage_power_supply, 0.0f, 1.0f);
    dc_b = _constrain(Ub / voltage_power_supply, 0.0f, 1.0f);
    dc_c = _constrain(Uc / voltage_power_supply, 0.0f, 1.0f);
    compare[0] = (uint32_t)(2000 * dc_a); compare[1] = (uint32_t)(2000 * dc_b); compare[2] = (uint32_t)(2000 * dc_c);  // 64 MHz, 16 kHz, centred
    io += cycles() - t;
  }
  volatile uint32_t compare[3];
} driver;

static const float CONV = 3.3f / 4096.0f, AMPS_PER_VOLT = 37.0f;  // 1 ADC step = 0.030 A
struct MemorySense : public CurrentSense {
  int init() override { return 1; }
  PhaseCurrent_s getPhaseCurrents() override {
    const uint32_t t = cycles();
    PhaseCurrent_s c;
    c.a = (!_isset(pinA)) ? 0 : (adc[0] * CONV - offset_ia) * gain_a;
    c.b = (!_isset(pinB)) ? 0 : (adc[1] * CONV - offset_ib) * gain_b;
    c.c = (!_isset(pinC)) ? 0 : (adc[2] * CONV - offset_ic) * gain_c;
    io += cycles() - t;
    return c;
  }
  volatile uint32_t adc[3];
} sense;

HallSensor sensor = HallSensor(2, 3, 4, 15);                   // init() never called: no pin configured
HallMotorCharacteriser meter = HallMotorCharacteriser(driver, sense, sensor);

// sine without the C library, to calculate the same bits on the board and on the PC
static float sine(float x) {                                   // x in turns
  x -= (float)(int32_t)x; if (x < 0) x += 1.f;
  float s = 1.f; if (x >= .5f) { x -= .5f; s = -1.f; }
  const float y = x * (.5f - x);
  return s * 16.f * y * 4.f / (5.f - 16.f * y);
}
static const float TS = 62.5e-6f, VBUS = 26.f, R = .198f, L = .43e-3f, FLUX = .0214f, DEAD = .8e-6f, J = .0057f, TC = .177f;
static float turn = .3f, w;                                    // electrical turns; mechanical speed
static uint32_t seed = 12345;
static int32_t noise() { seed = seed * 1664525u + 1013904223u; return (int32_t)((seed >> 24) % 5) - 2; }  // +-2 ADC steps

static void wheel(const uint32_t c[3]) {
  const float pa = ia, pb = -.5f * ia + .8660254f * ib, pc = -pa - pb, d = DEAD / TS;
  const float va = VBUS * (c[0] / 2000.f - (pa > 0 ? d : -d)), vb = VBUS * (c[1] / 2000.f - (pb > 0 ? d : -d)),
              vc = VBUS * (c[2] / 2000.f - (pc > 0 ? d : -d));
  const float ua = (2.f * va - vb - vc) / 3.f, ub = (vb - vc) * .57735027f, s = sine(turn), k = sine(turn + .25f), we = w * 15.f;
  ia += TS / L * (ua - R * ia + we * FLUX * s);
  ib += TS / L * (ub - R * ib - we * FLUX * k);
  const float torque = 1.5f * 15.f * FLUX * (ib * k - ia * s), f = w > .05f ? TC : w < -.05f ? -TC : TC * w * 20.f;
  w += TS / J * (torque - f);
  turn += we * TS * .15915494f; if (turn >= 1.f) turn -= 1.f; if (turn < 0) turn += 1.f;
}

void setup() {
#ifndef HALL_COST_PC
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);               // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;                       // DWT_CYCCNT on
  hall_cost.cpu_hz = SystemCoreClock;
#endif
  Results& r = hall_cost;
  r.magic = COST_MAGIC; r.state = 1;
  uint32_t empty = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty) empty = t; }
  driver.voltage_power_supply = driver.voltage_limit = VBUS;
  driver.pwm_frequency = 16000;
  sense.pinA = 1; sense.pinB = 2; sense.pinC = _NC;
  sense.offset_ia = sense.offset_ib = 2048 * CONV; sense.offset_ic = 0;
  sense.gain_a = sense.gain_b = sense.gain_c = AMPS_PER_VOLT;
  meter.start(3, TS);
  uint32_t applied[3] = {1000, 1000, 1000}, last = 0, before = 9;
  uint64_t total[PHASES] = {}, polls = 0, ios = 0; uint32_t steps = 0;
  while (meter.status() == HallMotorCharacteriser::BUSY && steps < 400000) {
    const float x = turn;
    const uint32_t a = x < .5f, b = x >= .33333333f && x < .83333333f, c = x >= .66666667f || x < .16666667f;
    sensor.hall_state = (int8_t)(a << 2 | b << 1 | c);
    sense.adc[0] = (uint32_t)(ia * (1 / (CONV * AMPS_PER_VOLT)) + 2048.5f) + noise();
    sense.adc[1] = (uint32_t)((-.5f * ia + .8660254f * ib) * (1 / (CONV * AMPS_PER_VOLT)) + 2048.5f) + noise();
    int p = meter.phase;
    io = 0;
    noInterrupts(); uint32_t t0 = cycles(); meter.step(); uint32_t t = cycles() - t0 - empty; interrupts();
    r.n[p]++; total[p] += t; ios += io; steps++;
    if (t > r.step_max[p]) r.step_max[p] = t;
    p = meter.phase;
    noInterrupts(); t0 = cycles(); meter.poll(); t = cycles() - t0 - empty; interrupts();
    if (p == HallMotorCharacteriser::FREE) {
      polls += t;
      const uint32_t h = sensor.hall_state;
      if (h != before) { if (t > r.poll_max) { r.poll_max = t; r.poll_periods = steps - last; } last = steps; before = h; }
    } else if (p == HallMotorCharacteriser::SHAKE_SOLVE) r.solve[0] = t;
    else if (p == HallMotorCharacteriser::HALLS_SOLVE) r.solve[1] = t;
    else if (p == HallMotorCharacteriser::SOLVE) r.solve[2] = t;
    wheel(applied);
    for (int q = 0; q < 3; q++) { applied[q] = driver.compare[q]; r.sum = r.sum * 31 + applied[q]; }
  }
  for (int p = 0; p < PHASES; p++) if (r.n[p]) r.step_mean[p] = (uint32_t)(total[p] / r.n[p]);
  if (r.n[HallMotorCharacteriser::FREE]) r.poll_mean = (uint32_t)(polls / r.n[HallMotorCharacteriser::FREE]);
  r.io_mean = (uint32_t)(ios / steps);
  r.status = meter.status();
  r.r = meter.phase_resistance; r.l = meter.phase_inductance; r.kv = meter.KV(15); r.dead = meter.dead_time;
  for (int p = 0; p < 3; p++) { r.phase[p] = meter.dead_time_phase[p]; r.hall[p] = meter.hall_error[p]; }
  r.state = 5;
#ifdef HALL_COST_PC
  Serial.begin(115200);
  Serial.print("status "); Serial.print((int)r.status); Serial.print(" sum "); Serial.print((unsigned long)r.sum);
  Serial.print(" steps"); for (int p = 0; p < PHASES; p++) { Serial.print(" "); Serial.print((unsigned long)r.n[p]); }
  Serial.print(" R "); Serial.print(r.r, 5); Serial.print(" L_mH "); Serial.print(r.l * 1e3f, 4); Serial.print(" KV "); Serial.print(r.kv, 3);
  Serial.print(" dead_us "); Serial.println(r.dead * 1e6f, 3);
#endif
}
void loop() {}
