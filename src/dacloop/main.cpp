// Simulated motor on the B-G431B-ESC1 (proof of concept): the unmodified library runs with its real timer, ADC and DMA,
// the current of phase A is a voltage of the internal DAC3 instead of the shunt. Envs dacloop_esc1*, 'R' on Serial.
//
//  1 zero, gain, first read of the start-up offset calibration, for a known DAC voltage
//  2 instant of the sample in the PWM cycle: the DAC steps at a programmed instant, moved over the whole cycle
//  3 closed loop: the motor model runs in an interrupt once per PWM cycle, reads the timer's duty cycles
//  4 (DACLOOP_TIMES, instead of step 2) time of loopFOC() and move() apart, per torque mode and angle source, called from
//    loop() then from an interrupt (simplefoc-work #54)
//
// The motor cannot be driven: PinMap_TIM below replaces the core's table, so the six gate pins are never connected to
// TIM1. They stay plain outputs at 0 (both MOSFETs of each leg off). Checked before each step, with the bus voltage.
//
// On the STM32G431 the DAC reaches OPAMP1 only (RM0440 table 204: DAC3_CH1; DAC3_CH2 to OPAMP3 is for category 3/4).
// In step 3, phases B and C are written in the library's DMA buffer in place of ADC2's results.
#include <Arduino.h>
#include <SimpleFOC.h>
#include "PeripheralPins.h"
#include "current_sense/hardware_api.h"
#ifdef DACLOOP_TIMES
#include "encoders/smoothing/SmoothingSensor.h"
#include "encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.h"
#endif
// DACLOOP_CORDIC: sine and cosine by the CORDIC of the STM32G4. 1 = SimpleFOCDrivers' functions, 2 = the ones of cordic.cpp,
// with the arc tangent, safe when an interrupt uses them too
#if DACLOOP_CORDIC == 1
#include "utilities/stm32math/STM32G4CORDICTrigFunctions.h"
#elif DACLOOP_CORDIC == 2
void cordicInit();
#endif

#define GATE(ch, inv) STM_PIN_DATA_EXT(STM_MODE_OUTPUT_PP, GPIO_NOPULL, 0, ch, inv)
extern const PinMap PinMap_TIM[];
const PinMap PinMap_TIM[] = {
  {PA_8,  TIM1, GATE(1, 0)}, {PA_9,  TIM1, GATE(2, 0)}, {PA_10, TIM1, GATE(3, 0)},
  {PC_13, TIM1, GATE(1, 1)}, {PA_12, TIM1, GATE(2, 1)}, {PB_15, TIM1, GATE(3, 1)},
  {NC, NP, 0}};

extern "C" {
// The library selects the shunt pin as op-amp input; OPAMP1 gets the DAC instead (linker option --wrap)
HAL_StatusTypeDef __real_HAL_OPAMP_Init(OPAMP_HandleTypeDef* h);
HAL_StatusTypeDef __wrap_HAL_OPAMP_Init(OPAMP_HandleTypeDef* h) {
  if (h->Instance == OPAMP1) h->Init.NonInvertingInput = OPAMP_NONINVERTINGINPUT_DAC;
  return __real_HAL_OPAMP_Init(h);
}
}

static const int GATES[6] = {A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL};
BLDCDriver6PWM driver(A_PHASE_UH, A_PHASE_UL, A_PHASE_VH, A_PHASE_VL, A_PHASE_WH, A_PHASE_WL);
LowsideCurrentSense cs(0.003f, -64.0f / 7.0f, A_OP1_OUT, A_OP2_OUT, A_OP3_OUT);
// 6427 hoverboard wheel, values of the simulator's ESC1 / F103 profile
static const float M_R = 0.155f, M_L = 0.37e-3f, M_KV = 16.97f, M_J = 0.0058f, M_TC = 0.186f, M_B = 0.00273f;
static const int M_PP = 15;
static const float M_FLUX = 60.0f / (_2PI * _SQRT3 * M_KV * M_PP), VSUPPLY = 12.0f;
BLDCMotor motor(M_PP, M_R);

static const float LSB = 3.3f / 4096.0f;

// ---- safety ----
static void stopForever(const char* why) {
  TIM1->BDTR &= ~TIM_BDTR_MOE;
  while (true) { Serial.print("DACLOOP STOP: "); Serial.println(why); delay(2000); }
}
static void checkSafe(float vbus) {
  if (!(vbus < 8.0f)) stopForever("bus voltage present");
  for (int pin : GATES) {
    PinName p = digitalPinToPinName(pin);
    GPIO_TypeDef* g = get_GPIO_Port(STM_PORT(p));
    uint32_t n = STM_PIN(p);
    if (((g->MODER >> (2 * n)) & 3) != 1 || ((g->ODR >> n) & 1)) stopForever("a gate pin is not an output at 0");
  }
}
static float vbusOf(float v) { return v * (169.0f + 18.0f) / 18.0f; }
static float libV(int pin) { return _readADCVoltageLowSide(pin, cs.params); }
static void checkSafe() { checkSafe(vbusOf(libV(A_VBUS))); }

// ---- output ----
static void out(const char* name, float v, int digits = 3) { Serial.print(name); Serial.print('='); Serial.print(v, digits); Serial.print(' '); }

// ---- DAC ----
static void dacInit() {
  RCC->AHB2ENR |= RCC_AHB2ENR_DAC3EN;
  (void)RCC->AHB2ENR;
  DAC3->MCR = (3u << DAC_MCR_MODE1_Pos) | DAC_MCR_HFSEL_1;  // internal connection, no buffer; bus clock above 160 MHz
  DAC3->CR = DAC_CR_EN1;
  delay(1);
}
static inline void dac(uint32_t code) { DAC3->DHR12R1 = code; }

// ---- one PWM cycle, in TIM2 ticks (TIM1 and TIM2 have the same clock) ----
static uint32_t period, phase;  // position in TIM1's cycle = TIM2->CNT + phase; 0 = counter at 0, ARR = middle of the low side
static uint32_t tim1Pos() {
  uint32_t c = TIM1->CNT, cr = TIM1->CR1;
  return (cr & TIM_CR1_DIR) ? (2 * TIM1->ARR - c) % period : c;
}
static bool clockInit() {
  if (TIM1->PSC != 0) return false;
  period = 2 * TIM1->ARR;
  RCC->APB1ENR1 |= RCC_APB1ENR1_TIM2EN;
  (void)RCC->APB1ENR1;
  TIM2->CR1 = 0; TIM2->PSC = 0; TIM2->ARR = period - 1; TIM2->CCMR1 = 0; TIM2->CCMR2 = 0;
  TIM2->EGR = TIM_EGR_UG;
  TIM2->CR1 = TIM_CR1_CEN;
  return true;
}
static void measurePhase() {
  uint32_t lo = 0xFFFFFFFF, hi = 0, ref = 0;
  for (int i = 0; i < 2000; i++) {
    noInterrupts();
    uint32_t a = TIM2->CNT, p = tim1Pos(), b = TIM2->CNT;
    interrupts();
    if (b < a || b - a > 60) continue;
    uint32_t ph = (p + period - (a + b) / 2) % period;
    if (hi == 0) ref = ph;
    uint32_t rel = (ph + period + period / 2 - ref) % period;  // away from the wrap
    lo = min(lo, rel); hi = max(hi, rel);
    delayMicroseconds(i % 7);
  }
  phase = (ref + (lo + hi) / 2 + period - period / 2) % period;
  out("pwm_kHz", SystemCoreClock / 1000.0f / period, 3); out("phase_ticks", phase, 0); out("phase_spread_ticks", hi - lo, 0);
  Serial.println();
}
static void waitCycles(int n) {
  while (n--) {
    uint32_t prev = TIM2->CNT, e = 0;
    while (e < period) { uint32_t c = TIM2->CNT; e += (c + period - prev) % period; prev = c; }
  }
}
static float meanA(int n, float* sd = nullptr) {  // raw ADC steps, as the library reads them
  float s = 0, s2 = 0;
  for (int i = 0; i < n; i++) { waitCycles(1); float r = libV(A_OP1_OUT) / LSB; s += r; s2 += r * r; }
  s /= n;
  if (sd) *sd = sqrtf(max(0.0f, s2 / n - s * s));
  return s;
}

// ---- step 1 ----
static float fitA, fitB;  // raw = fitA + fitB * code
static float fitGain(int step, int maxCode, bool print) {
  float x[64], y[64], sx = 0, sy = 0, sxx = 0, sxy = 0; int n = 0;
  for (int code = 0; code <= maxCode; code += step) {
    dac(code); delay(1);
    float sd, m = meanA(64, &sd), ia = cs.getPhaseCurrents().a;
    if (print) { Serial.print("SWEEP "); out("code", code, 0); out("raw", m, 2); out("sd", sd, 2); out("ia", ia); Serial.println(); }
    if (m > 150 && m < 3900 && n < 64) { x[n] = code; y[n] = m; sx += x[n]; sy += y[n]; n++; }
  }
  if (n < 5) return 1e9f;
  sx /= n; sy /= n;
  for (int i = 0; i < n; i++) { sxx += (x[i] - sx) * (x[i] - sx); sxy += (x[i] - sx) * (y[i] - sy); }
  fitB = sxy / sxx; fitA = sy - fitB * sx;
  float worst = 0;
  for (int i = 0; i < n; i++) worst = max(worst, fabsf(y[i] - fitA - fitB * x[i]));
  return worst;
}
static void step1() {
  checkSafe();
  dac(128); delay(5);
  float after = meanA(2000), offs = cs.offset_ia / LSB;
  Serial.print("OFFSET "); out("calibration", offs); out("mean_after", after); out("difference", offs - after);
  out("one_zero_read_in_2000", -after / 2000.0f); out("difference_mA", (offs - after) * LSB * cs.gain_a * 1000, 1); Serial.println();
  float worst = fitGain(6, 252, true);
  Serial.print("GAIN "); out("gain", fitB, 4); out("raw_at_0", fitA, 2); out("worst_residual", worst, 2);
  out("A_per_code", fitB * LSB * cs.gain_a, 4); Serial.println();
  if (!(fabsf(fitB / 16.0f - 1) < 0.05f && worst < 20)) stopForever("step 1: the library does not read the DAC");
  Serial.println("STEP1 ok");
}

// ---- step 2 ----
static uint32_t dmaHigh, dmaLow;
static void dmaCopy(DMA_Channel_TypeDef* ch, DMAMUX_Channel_TypeDef* mux, uint32_t request, uint32_t* from, volatile uint32_t* to, bool irq) {
  ch->CCR = 0;
  mux->CCR = request;
  ch->CNDTR = 1; ch->CMAR = (uint32_t)from; ch->CPAR = (uint32_t)to;
  ch->CCR = DMA_CCR_DIR | DMA_CCR_CIRC | DMA_CCR_MSIZE_1 | DMA_CCR_PSIZE_1 | DMA_CCR_PL | (irq ? DMA_CCR_TCIE : 0) | DMA_CCR_EN;
}
static float levelAt(uint32_t d, uint32_t width) {  // 1: the library's sample saw the high level; high from d to d + width
  TIM2->CCR1 = d % period; TIM2->CCR2 = (d + width) % period;
  waitCycles(6);
  float lo = fitA + fitB * dmaLow, hi = fitA + fitB * dmaHigh;
  return (meanA(16) - lo) / (hi - lo);
}
// last instant at which an edge still changes the sample; rising = edge low -> high
static float edge(bool rising, uint32_t width) {
  uint32_t shift = rising ? 0 : period - width;  // for the falling edge, d is the instant of the fall
  auto seen = [&](uint32_t d) { float v = levelAt((d + shift) % period, width); return rising ? v : 1 - v; };
  const int N = 50;
  bool prev = seen(0) > 0.5f; int found = -1, count = 0;
  for (int i = 1; i <= N; i++) {
    bool now = seen((i % N) * period / N) > 0.5f;
    if (prev && !now) { found = i; count++; }
    prev = now;
  }
  if (count != 1) return -1;
  uint32_t a = (found - 1) * period / N, b = found * period / N;
  while (b - a > 2) { uint32_t m = (a + b) / 2; (seen(m % period) > 0.5f ? a : b) = m; }
  return a;
}
static void step2() {
  checkSafe();
  dmaLow = lroundf((1200 - fitA) / fitB); dmaHigh = lroundf((2800 - fitA) / fitB);
  TIM2->CCR1 = 0; TIM2->CCR2 = period / 2;
  dmaCopy(DMA1_Channel3, DMAMUX1_Channel2, DMA_REQUEST_TIM2_CH1, &dmaHigh, &DAC3->DHR12R1, false);
  dmaCopy(DMA1_Channel4, DMAMUX1_Channel3, DMA_REQUEST_TIM2_CH2, &dmaLow, &DAC3->DHR12R1, false);
  TIM2->DIER = TIM_DIER_CC1DE | TIM_DIER_CC2DE;
  float us = 1e6f / SystemCoreClock, up = edge(true, period / 2), down = edge(false, period / 2);
  bool ok = up >= 0 && down >= 0;
  for (int k = 0; ok && k < 2; k++) {
    float d = k ? down : up;
    int pos = (int)(d + phase) % period;             // in TIM1's cycle
    Serial.print("SAMPLE "); Serial.print(k ? "falling " : "rising ");
    out("last_edge_seen_us", pos * us); out("from_middle_of_low_side_us", (pos - (int)TIM1->ARR) * us); Serial.println();
  }
  for (int i = -20; ok && i <= 20; i++) {  // shape of the edge: 50 ns steps around it
    int d = (int)up + i * (int)(SystemCoreClock / 20000000);
    Serial.print("EDGE "); out("ns", i * 50, 0); out("level", levelAt((d + period) % period, period / 2)); Serial.println();
  }
  TIM2->DIER = 0;
  DMA1_Channel3->CCR = 0; DMA1_Channel4->CCR = 0;
  if (!ok) stopForever("step 2: no single sampling instant in the PWM cycle");
  Serial.println("STEP2 ok");
}

// ---- step 3 ----
static volatile bool modelOn = false;
static volatile float mAlpha, mBeta, mOmega, mTheta, mIq, mId;  // currents, mechanical speed and angle
static float nextB, nextC, rest;
static volatile uint32_t isrCycles, isrMax, isrCount;
static uint32_t tick;
static volatile uint16_t* adc2;  // library's DMA buffer: OPAMP2 (B), OPAMP3 (C)

class ModelSensor : public Sensor {
 public:
  void init() override { Sensor::init(); }
  float getSensorAngle() override { return mTheta; }
} sensor;

#ifdef DACLOOP_TIMES
static void afterModel();
#endif

#ifdef DACLOOP_TIMES
// Sine table of the library, copied: the model must not use the CORDIC in the middle of a calculation of loopFOC()
static float modelSin(float a) {
  static float table[257];
  if (table[64] == 0) for (int i = 0; i <= 256; i++) table[i] = sinf(i * _2PI / 256);
  float x = a * (256 / _2PI); int i = (int)x;
  return table[i & 255] + (x - i) * (table[(i & 255) + 1] - table[i & 255]);
}
static void modelSincos(float a, float* s, float* c) { *s = modelSin(a); *c = modelSin(a + _PI_2); }
static volatile bool mixTest = false;  // the interrupt calls the library's _sincos, whatever loop() is doing
static volatile float mixSink;
#else
static void modelSincos(float a, float* s, float* c) { _sincos(a, s, c); }
#endif

extern "C" void DMA1_Channel5_IRQHandler(void) {  // once per PWM cycle, just after the library's sample
  uint32_t t0 = DWT->CYCCNT;
  DMA1->IFCR = DMA_IFCR_CGIF5;
  if (modelOn) {
    const float dt = period / (float)SystemCoreClock, arr = TIM1->ARR + 1;
    adc2[0] = nextB; adc2[1] = nextC;  // same instant as the sample of phase A that has just been taken
    float a = TIM1->CCR1, b = TIM1->CCR2, c = TIM1->CCR3, k = VSUPPLY / arr;
    float ua = k * (2 * a - b - c) / 3, ub = k * (b - c) * _1_SQRT3;
    float s, co; modelSincos(_normalizeAngle(mTheta * M_PP), &s, &co);
    float we = mOmega * M_PP;
    mAlpha += dt / M_L * (ua - M_R * mAlpha + we * M_FLUX * s);
    mBeta += dt / M_L * (ub - M_R * mBeta - we * M_FLUX * co);
    mId = mAlpha * co + mBeta * s; mIq = mBeta * co - mAlpha * s;
    float torque = 1.5f * M_PP * M_FLUX * mIq, w = mOmega + dt / M_J * (torque - M_B * mOmega), f = dt / M_J * M_TC;
    mOmega = w > f ? w - f : w < -f ? w + f : 0;  // dry friction
    mTheta = _normalizeAngle(mTheta + dt * mOmega);
    float ib = -0.5f * mAlpha + _SQRT3_2 * mBeta, ic = -0.5f * mAlpha - _SQRT3_2 * mBeta;
    float code = (cs.offset_ia / LSB + mAlpha / cs.gain_a / LSB - fitA) / fitB + rest;
    int n = lroundf(code); rest = code - n;  // the rounding error goes to the next cycle
    dac(constrain(n, 0, 4095));
    nextB = constrain((cs.offset_ib + ib / cs.gain_b) / LSB + 0.5f, 0.0f, 4095.0f);
    nextC = constrain((cs.offset_ic + ic / cs.gain_c) / LSB + 0.5f, 0.0f, 4095.0f);
#ifdef DACLOOP_TIMES
    afterModel();
#endif
  }
#ifdef DACLOOP_TIMES
  if (mixTest) { float s, c; _sincos(2.5f, &s, &c); mixSink = s + c; }
#endif
  uint32_t n = DWT->CYCCNT - t0;
  isrCycles += n; isrCount++; if (n > isrMax) isrMax = n;
}

static const int TRACE = 500;
static float trace[TRACE][4];
static void step3() {
  checkSafe();
  // gain 2 instead of 16: 0.06 A per DAC step instead of 0.47 A
  OPAMP1->CSR &= ~OPAMP_CSR_OPAMPxEN; OPAMP1->CSR &= ~(7u << OPAMP_CSR_PGGAIN_Pos);
  OPAMP1->CSR |= OPAMP_CSR_OPAMPxEN; delay(5);
  float worst = fitGain(60, 2040, false);
  Serial.print("GAIN2 "); out("gain", fitB, 4); out("raw_at_0", fitA, 2); out("worst_residual", worst, 2); Serial.println();
  if (!(fabsf(fitB / 2.0f - 1) < 0.05f && worst < 20)) stopForever("step 3: gain 2 not as expected");

  adc2 = (volatile uint16_t*)DMA1_Channel2->CMAR;
  DMA1_Channel2->CCR &= ~DMA_CCR_EN;
  cs.offset_ia = cs.offset_ib = cs.offset_ic = 2048 * LSB;
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk; DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
  mTheta = 1.0f; modelOn = true;
  int sample = (TIM1->ARR + period - phase) % period;     // middle of the low side, in TIM2 ticks
  TIM2->CCR3 = (sample + 3 * (SystemCoreClock / 1000000)) % period;  // 3 us later: phase A is converted
  static uint32_t dummy;
  dmaCopy(DMA1_Channel5, DMAMUX1_Channel4, DMA_REQUEST_TIM2_CH3, &tick, &dummy, true);
  NVIC_SetPriority(DMA1_Channel5_IRQn, 1); NVIC_EnableIRQ(DMA1_Channel5_IRQn);
  TIM2->DIER = TIM_DIER_CC3DE;
  delay(20);
  if (isrCount < 100) stopForever("step 3: the model does not run");

  motor.linkSensor(&sensor); motor.linkDriver(&driver); motor.linkCurrentSense(&cs);
  motor.torque_controller = TorqueControlType::foc_current; motor.controller = MotionControlType::velocity;
  motor.voltage_sensor_align = 1; motor.voltage_limit = 6; motor.current_limit = 8;
  motor.PID_current_q.P = motor.PID_current_d.P = 0.35f; motor.PID_current_q.I = motor.PID_current_d.I = 146;
  motor.PID_current_q.limit = motor.PID_current_d.limit = 6;
  motor.LPF_current_q.Tf = motor.LPF_current_d.Tf = 0.0005f;
  motor.PID_velocity.P = 0.3f; motor.PID_velocity.I = 2; motor.PID_velocity.output_ramp = 1000; motor.PID_velocity.limit = 8;
  motor.LPF_velocity.Tf = 0.005f;
  sensor.init();
  int i = motor.init(), f = motor.initFOC();
  Serial.print("INIT "); out("init", i, 0); out("initFOC", f, 0); out("zero_electric_angle", motor.zero_electric_angle);
  out("direction", (int)motor.sensor_direction, 0); out("pins", cs.pinA == A_OP1_OUT && cs.pinB == A_OP2_OUT && cs.pinC == A_OP3_OUT, 0);
  out("gain_a", cs.gain_a); Serial.println();
  checkSafe();
  if (!f) stopForever("step 3: initFOC failed");

  const float targets[] = {10, 3, -10};
  int row = 0;
  uint32_t t0 = millis(), tRow = 0;
  for (float target : targets) {
    uint32_t start = millis(), n = 0, loopMax = 0, foc = 0, focMax = 0, m = 0; float sw = 0, sw2 = 0, se = 0, siq = 0, stq = 0, sid = 0;
    float ea = 0, eb = 0;
    uint32_t all0 = DWT->CYCCNT; double all = 0;
    while (millis() - start < 3000) {
#ifdef DACLOOP_PAD_CYCLES  // longer loop, not counted in foc_us: does a result come from the duration of the loop?
      for (uint32_t p0 = DWT->CYCCNT; DWT->CYCCNT - p0 < DACLOOP_PAD_CYCLES;) {}
#endif
      noInterrupts(); uint32_t i0 = isrCycles, c0 = DWT->CYCCNT; interrupts();
      motor.loopFOC(); motor.move(target);
      noInterrupts(); uint32_t c1 = DWT->CYCCNT, i1 = isrCycles; interrupts();
      uint32_t own = (c1 - c0) - (i1 - i0);
      foc += own / 16; focMax = max(focMax, own); n++;
      uint32_t c = DWT->CYCCNT; loopMax = max(loopMax, c - all0); all += c - all0; all0 = c;
      uint32_t t = millis() - t0;
      if (t >= tRow && row < TRACE) { float r[4] = {target, motor.shaft_velocity, motor.current.q, mIq}; memcpy(trace[row++], r, sizeof r); tRow += 18; }
      if (millis() - start > 2000) {
        m++; float w = mOmega; sw += w; sw2 += (w - target) * (w - target); se += motor.shaft_velocity; siq += motor.current.q; stq += mIq; sid += motor.current.d;
        noInterrupts(); float al = mAlpha; interrupts(); ea += al * al; float ia = cs.getPhaseCurrents().a; eb += (ia - al) * (ia - al);
      }
    }
    float expected = (M_TC * (target > 0 ? 1 : -1) + M_B * target) / (1.5f * M_PP * M_FLUX);
    Serial.print("RUN "); out("target", target, 1); out("speed", sw / m); out("speed_rms_error", sqrtf(sw2 / m), 4); out("speed_seen", se / m);
    out("iq_lib", siq / m); out("iq_model", stq / m); out("iq_expected", expected); out("id_lib", sid / m);
    out("ia_rms", sqrtf(ea / m)); out("ia_read_error_rms", sqrtf(eb / m));
    out("loop_us", all / n / (SystemCoreClock / 1e6f), 1); out("loop_max_us", loopMax / (SystemCoreClock / 1e6f), 1);
    out("foc_us", foc * 16.0f / n / (SystemCoreClock / 1e6f), 1); out("foc_max_us", focMax / (SystemCoreClock / 1e6f), 1); Serial.println();
    checkSafe();
  }
  motor.disable();
  Serial.print("MODEL "); out("us", (float)isrCycles / isrCount / (SystemCoreClock / 1e6f), 2); out("max_us", isrMax / (SystemCoreClock / 1e6f), 2);
  out("cpu_percent", 100.0f * isrCycles / isrCount / period, 1); Serial.println();
  for (int r = 0; r < row; r++) {
    Serial.print("TRACE "); Serial.print(r * 0.018f, 3);
    for (float v : trace[r]) { Serial.print(' '); Serial.print(v, 3); }
    Serial.println();
  }
  Serial.println("STEP3 ok");
}

#ifdef DACLOOP_TIMES
// ---- step 4 ----
static float wrapPi(float a) { a = fmodf(a, _2PI); return a > _PI ? a - _2PI : a < -_PI ? a + _2PI : a; }

// Library hall sensor, its state is written by the model's interrupt instead of the edges of three pins
class ModelHall : public HallSensor {
 public:
  ModelHall() : HallSensor(A_HALL1, A_HALL2, A_HALL3, M_PP) { use_interrupt = 1; }
  volatile unsigned long ts = 0;
  volatile long diff = 0;
  void init() override {}
  void update() override { HallSensor::update(); angle_prev_ts = ts; }  // the library's time stamp is private
  float getVelocity() override {
    noInterrupts(); unsigned long t = ts; long d = diff; interrupts();
    if (d == 0 || (long)(_micros() - t) > d * 2) return 0;
    return direction * (_2PI / (float)cpr) / (d / 1000000.0f);
  }
  void set(int sector) {
    if (sector == electric_sector) return;
    int d = sector - electric_sector;
    if (d > 3) electric_rotations--;
    if (d < -3) electric_rotations++;
    unsigned long now = _micros();
    direction = Direction::CW; electric_sector = sector; diff = now - ts; ts = now;
  }
} hall;
SmoothingSensor smooth(hall, motor);
struct Observer : MXLEMMINGObserverSensor {
  using MXLEMMINGObserverSensor::MXLEMMINGObserverSensor;
  void restartAt(float el, float alpha, float beta) {  // locked on the model, instead of waiting for it to converge
    flux_alpha = M_FLUX * _cos(el); flux_beta = M_FLUX * _sin(el); i_alpha_prev = alpha; i_beta_prev = beta;
    electrical_angle_prev = electrical_angle = el; angle_track = 0; angle_prev_ts = _micros();
  }
} observer(motor);

// Same sensors as in the simulation (Arduino-FOC-sim sketches/angle_delay): observer alone, halls mixed with the observer
struct ElectricalSensor : Sensor {
  float el = 0;
  virtual float compute() = 0;
  void update() override {
    const float next = compute();
    float mech = angle_prev + wrapPi(next - el) / motor.pole_pairs;
    el = next;
    if (mech >= _2PI) { mech -= _2PI; full_rotations++; }
    if (mech < 0) { mech += _2PI; full_rotations--; }
    angle_prev = mech;
    angle_prev_ts = _micros();
  }
  float getSensorAngle() override { return angle_prev; }
  void restart() { el = angle_prev = vel_angle_prev = 0; full_rotations = vel_full_rotations = 0; angle_prev_ts = vel_angle_prev_ts = _micros(); }
};
static const float OBSERVER_SHIFT = 50e-6f;
static float observerAngle() {
  observer.update();
  return observer.electrical_angle - motor.shaft_velocity * motor.pole_pairs * OBSERVER_SHIFT;
}
struct ObserverSensor : ElectricalSensor {
  float compute() override { return observerAngle(); }
} observerOnly;
struct HallObserver : ElectricalSensor {
  float lo = 5, hi = 8;  // below the speed of the test: the check of the halls runs too (longest path)
  bool hallBad = false;
  float gap = 0;
  unsigned long gapTs = 0;
  float compute() override {
    const float o = observerAngle();
    smooth.update();
    const float h = smooth.getMechanicalAngle() * motor.pole_pairs + _PI_6;
    float w = _constrain((fabsf(motor.shaft_velocity) - lo) / (hi - lo), 0.0f, 1.0f);
    const float diff = wrapPi(o - h);
    const unsigned long now = _micros();
    if (w >= 1) {
      gap += (_constrain(fabsf(diff), 0.0f, _PI_3) - gap) * _constrain((now - gapTs) / 20e3f, 0.0f, 1.0f);
      if (gap > 0.35f) hallBad = true;
      if (gap < 0.17f) hallBad = false;
    }
    gapTs = now;
    if (hallBad) w = 1;
    return h + w * diff;
  }
} both;

// Time of a piece of code without the model's interrupt
struct Timer {
  uint32_t n = 0, most = 0; uint64_t sum = 0;
  template <class F> __attribute__((always_inline)) void run(F f) {
    noInterrupts(); uint32_t i0 = isrCycles, c0 = DWT->CYCCNT; interrupts();
    f();
    noInterrupts(); uint32_t c1 = DWT->CYCCNT, i1 = isrCycles; interrupts();
    uint32_t own = (c1 - c0) - (i1 - i0);
    sum += own; n++; if (own > most) most = own;
  }
  float mean() const { return n ? (float)((double)sum / n / (SystemCoreClock / 1e6)) : 0; }
  float max_() const { return most / (SystemCoreClock / 1e6f); }
};
static Timer tFoc, tMove;
static const int FOC_EVERY = 3, MOVE_EVERY = 5;  // interrupt mode: loopFOC every 3 PWM cycles (the model leaves 36 us of each)
static volatile bool focIrq = false, counting = false;
static volatile uint32_t asked, served;
static const float TARGET = 10;

static void afterModel() {
  static int k = 0;
  hall.set(min(5, (int)(_normalizeAngle(mTheta * M_PP) / _PI_3)));
  if (focIrq && ++k >= FOC_EVERY) { k = 0; asked++; NVIC_SetPendingIRQ(DMA1_Channel6_IRQn); }
}
static void focStep(bool withMove) {
  if (counting) { tFoc.run([] { motor.loopFOC(); }); if (withMove) tMove.run([] { motor.move(TARGET); }); }
  else { motor.loopFOC(); if (withMove) motor.move(TARGET); }
}
extern "C" void DMA1_Channel6_IRQHandler(void) {  // software request only, below the model and SysTick
  static int k = 0;
  served++;
  bool m = ++k >= MOVE_EVERY;
  if (m) k = 0;
  focStep(m);
}

struct Result { float foc, focMax, move, moveMax, speed, angleErr; uint32_t asked, served; };
static const char* const MODES[] = {"voltage", "estimated_current", "foc_current"};
static const char* const SOURCES[] = {"ideal", "smoothed_halls", "observer", "halls+observer"};
static Result results[2][3][4];

static Result timeCase(bool irq, int mode, int source) {
  Sensor* const s[] = {&sensor, &smooth, &observerOnly, &both};
  motor.enable();
  noInterrupts();
  observer.restartAt(_normalizeAngle(mTheta * M_PP), mAlpha, mBeta);
  hall.electric_rotations = 0;
  observerOnly.restart(); both.restart(); both.hallBad = false; both.gap = 0;
  interrupts();
  motor.sensor_direction = Direction::CW;
  motor.zero_electric_angle = source == 1 ? _2PI - _PI_6 : 0;  // the library puts the smoothed halls 30 deg behind
  motor.torque_controller = mode == 0 ? TorqueControlType::voltage : mode == 1 ? TorqueControlType::estimated_current : TorqueControlType::foc_current;
  motor.voltage_delay = mode == 2 ? 0 : 75e-6f;  // the advance is of no use with the current loop
  motor.PID_velocity.reset(); motor.PID_current_q.reset(); motor.PID_current_d.reset();
  motor.linkSensor(s[source]);
  tFoc = Timer(); tMove = Timer();
  counting = false; asked = served = 0; focIrq = irq;
  float sw = 0, se = 0; uint32_t m = 0, start = millis();
  while (millis() - start < 2500) {
    if (!irq) focStep(true); else delayMicroseconds(100);
    if (!counting && millis() - start > 1500) counting = true;
    if (counting) {
      noInterrupts(); float th = mTheta, w = mOmega; interrupts();
      m++; sw += w; se += fabsf(wrapPi(th * M_PP - motor.electrical_angle));  // includes the age of the angle
    }
  }
  focIrq = false; delay(2); counting = false;
  motor.disable();
  return {tFoc.mean(), tFoc.max_(), tMove.mean(), tMove.max_(), sw / m, se / m * 57.29578f, asked, served};
}

static volatile float sink;
template <class F> static void bench(const char* name, F f) {
  Timer t;
  for (int i = 0; i < 1000; i++) t.run([&] { f(i * 0.006f); });
  Serial.print("PART "); out(name, t.mean(), 2); out("max", t.max_(), 2); Serial.println();
}

// Errors of _sincos and _atan2 against the double precision functions, by range of angles
static void precision() {
  static const struct { const char* name; float from, to; } R[] = {{"0..2pi", 0, _2PI}, {"-2pi..0", -_2PI, 0}, {"-pi..pi", -_PI, _PI},
    {"+-10_turns", -10 * _2PI, 10 * _2PI}, {"+-1000_turns", -1000 * _2PI, 1000 * _2PI}};
  for (auto& q : R) {
    double worst = 0, sum = 0; float at = 0; const int N = 4000;
    for (int i = 0; i <= N; i++) {
      float a = q.from + (q.to - q.from) * i / N, s, c;
      _sincos(a, &s, &c);
      double e = max(fabs(s - sin((double)a)), fabs(c - cos((double)a)));
      e = max(e, max(fabs(_sin(a) - sin((double)a)), fabs(_cos(a) - cos((double)a))));
      sum += e * e; if (!(e <= worst)) { worst = e; at = a; }
    }
    Serial.print("SINCOS range="); Serial.print(q.name); Serial.print(' ');
    out("max_error", worst, 7); out("rms", sqrt(sum / (N + 1)), 7); out("at", at, 5); Serial.println();
  }
  for (float r : {0.0005f, 0.0217f, 1.0f, 50.0f}) {
    double worst = 0, sum = 0; float at = 0; const int N = 4000;
    for (int i = 0; i <= N; i++) {
      float a = -_PI + _2PI * i / N, y = r * sinf(a), x = r * cosf(a);
      double e = fabs(remainder(_atan2(y, x) - atan2((double)y, (double)x), 2 * M_PI));
      sum += e * e; if (!(e <= worst)) { worst = e; at = a; }
    }
    Serial.print("ATAN2 "); out("radius", r, 4); out("max_error_deg", worst * 57.29578, 5); out("rms_deg", sqrt(sum / (N + 1)) * 57.29578, 5);
    out("at", at, 5); Serial.println();
  }
  Serial.print("ATAN2 "); out("of_0_0", _atan2(0, 0)); Serial.println();
}

// loop() and the interrupt calculate at the same time: number of wrong results in loop()
static void mix() {
  for (int on = 0; on < 2; on++) {
    mixTest = on; uint32_t n = 0, bad = 0; float worst = 0;
    const float a = 1.0f, s0 = sinf(a), c0 = cosf(a);
    for (uint32_t t0 = millis(); millis() - t0 < 2000; n++) {
      float s, c; _sincos(a, &s, &c);
      float e = max(fabsf(s - s0), fabsf(c - c0));
      if (e > 0.01f) bad++;
      worst = max(worst, e);
    }
    mixTest = false;
    Serial.print("MIX "); out("interrupt_uses_it_too", on, 0); out("calls", n, 0); out("wrong", bad, 0); out("worst_error", worst, 4); Serial.println();
  }
}

static void step4() {
  checkSafe();
  motor.KV_rating = M_KV; motor.phase_resistance = M_R; motor.phase_inductance = M_L; motor.axis_inductance = {M_L, M_L};
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  NVIC_SetPriority(DMA1_Channel6_IRQn, 2); NVIC_EnableIRQ(DMA1_Channel6_IRQn);
  for (int irq = 0; irq < 2; irq++) for (int m = 0; m < 3; m++) for (int s = 0; s < 4; s++) {
    results[irq][m][s] = timeCase(irq, m, s);
    checkSafe();
  }
  for (int irq = 0; irq < 2; irq++) for (int m = 0; m < 3; m++) for (int s = 0; s < 4; s++) {
    const Result& r = results[irq][m][s];
    Serial.print("TIME from="); Serial.print(irq ? "interrupt" : "loop"); Serial.print(" mode="); Serial.print(MODES[m]);
    Serial.print(" angle="); Serial.print(SOURCES[s]); Serial.print(' ');
    out("loopFOC_us", r.foc, 1); out("max", r.focMax, 1); out("move_us", r.move, 1); out("max", r.moveMax, 1);
    out("speed", r.speed, 2); out("angle_error_deg", r.angleErr, 1);
    if (irq) { out("asked", r.asked, 0); out("served", r.served, 0); }
    Serial.println();
  }
  // parts, one by one, model stopped
  modelOn = false; delay(1);
  motor.enable();
  bench("nothing", [](float) {});
  bench("micros", [](float) { sink = _micros(); });
  bench("sincos", [](float a) { float s, c; _sincos(a, &s, &c); sink = s + c; });
  bench("atan2", [](float a) { sink = _atan2(a - 3, 1.5f); });
  bench("normalizeAngle", [](float a) { sink = _normalizeAngle(a - 3); });
  bench("getPhaseCurrents", [](float) { sink = cs.getPhaseCurrents().a; });
  bench("getFOCCurrents", [](float a) { sink = cs.getFOCCurrents(a).q; });
  bench("one_current_PID_and_filter", [](float a) { sink = motor.PID_current_q(motor.LPF_current_q(a)); });
  bench("update_ideal", [](float) { sensor.update(); });
  bench("update_halls", [](float) { hall.update(); });
  bench("update_smoothed_halls", [](float) { smooth.update(); });
  bench("update_observer_library", [](float) { observer.update(); });
  bench("update_observer", [](float) { observerOnly.update(); });
  bench("update_halls_and_observer", [](float) { both.update(); });
  bench("setPhaseVoltage_SVPWM", [](float a) { motor.setPhaseVoltage(1, 0.1f, a); });
  motor.foc_modulation = FOCModulationType::SinePWM;
  bench("setPhaseVoltage_sine", [](float a) { motor.setPhaseVoltage(1, 0.1f, a); });
  bench("driver_setPwm", [](float) { driver.setPwm(3, 4, 5); });
  motor.disable();
  checkSafe();
  precision();
  mix();
  checkSafe();
  Serial.println("STEP4 ok");
}
#endif

// pull-up of the pin (about 40 kOhm) against what the board connects to it: could DAC1 drive OPAMP2 through PA5 ?
static void probePA5() {
  int r = analogRead(A_CURR2_L);
  LL_GPIO_SetPinMode(GPIOA, LL_GPIO_PIN_5, LL_GPIO_MODE_INPUT);
  LL_GPIO_SetPinPull(GPIOA, LL_GPIO_PIN_5, LL_GPIO_PULL_UP);
  delay(2);
  ADC_HandleTypeDef h = {};
  h.Instance = ADC2;
  __HAL_RCC_ADC12_CLK_ENABLE();
  h.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4; h.Init.Resolution = ADC_RESOLUTION_12B; h.Init.NbrOfConversion = 1;
  h.Init.EOCSelection = ADC_EOC_SINGLE_CONV; h.Init.ExternalTrigConv = ADC_SOFTWARE_START;
  HAL_ADC_Init(&h);
  ADC_ChannelConfTypeDef c = {};
  c.Channel = ADC_CHANNEL_13; c.Rank = ADC_REGULAR_RANK_1; c.SamplingTime = ADC_SAMPLETIME_640CYCLES_5;
  c.SingleDiff = ADC_SINGLE_ENDED; c.OffsetNumber = ADC_OFFSET_NONE;
  HAL_ADC_ConfigChannel(&h, &c);
  HAL_ADCEx_Calibration_Start(&h, ADC_SINGLE_ENDED);
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) { HAL_ADC_Start(&h); HAL_ADC_PollForConversion(&h, 10); sum += HAL_ADC_GetValue(&h); }
  HAL_ADC_Stop(&h); HAL_ADC_DeInit(&h);
  LL_GPIO_SetPinPull(GPIOA, LL_GPIO_PIN_5, LL_GPIO_PULL_NO);
  LL_GPIO_SetPinMode(GPIOA, LL_GPIO_PIN_5, LL_GPIO_MODE_ANALOG);
  float raw = sum / 16.0f;
  Serial.print("PA5 "); out("raw_alone", r, 0); out("raw_pullup", raw, 1); out("ohm_to_ground", raw >= 4090 ? 1e9f : 40000 * raw / (4095 - raw), 0); Serial.println();
}

void setup() {
  for (int pin : GATES) { digitalWrite(pin, LOW); pinMode(pin, OUTPUT); }
  Serial.begin(115200);
  analogReadResolution(12);
#if DACLOOP_CORDIC == 1
  SimpleFOC_CORDIC_Config();
#elif DACLOOP_CORDIC == 2
  cordicInit();
#endif
  while (Serial.read() != 'R') { Serial.println("DACLOOP ready " DACLOOP_LIB ", send R"); delay(1000); }
  float vbus = vbusOf(analogRead(A_VBUS) * LSB);
  Serial.print("BEGIN " DACLOOP_LIB " "); out("vbus", vbus, 2); Serial.println();
  checkSafe(vbus);
  probePA5();
  SimpleFOCDebug::enable(&Serial);
  dacInit();
  dac(128);
  driver.voltage_power_supply = VSUPPLY; driver.pwm_frequency = 20000;
  if (!driver.init()) stopForever("driver.init");
  checkSafe(vbus);
  driver.enable();
  cs.linkDriver(&driver);
  if (!cs.init()) stopForever("current sense init");
  Serial.print("VBUS_LIB "); out("vbus", vbusOf(libV(A_VBUS)), 2); Serial.println();
  if (!clockInit()) stopForever("TIM1 has a prescaler");
  measurePhase();
  step1();
#ifdef DACLOOP_TIMES
  step3();
  step4();
#else
  step2();
  step3();
#endif
}

void loop() {
  checkSafe();
  Serial.println("DACLOOP END");
  delay(2000);
  if (Serial.read() == 'X') NVIC_SystemReset();
}
