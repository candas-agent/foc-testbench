/**
 * Candas1/simplefoc-work#11: cost and accuracy on the target of the square root of SimpleFOC, dev / with one Newton step
 * (_sqrtApprox and _invSqrtApprox of the library under test) / sqrtf / trials: integers only, or a Newton step with other constants. Calculation only, NO PERIPHERAL: nothing can move.
 * Results: text in fixcheck_log, read by SWD with tools/fixcheck.py --end END; also on Serial with -D FIXCHECK_SERIAL.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <math.h>

float sqrt_dev(float x);
float sqrt_libm(float x);
float inv_sqrt_libm(float x);
float sqrt_int(float x);
float inv_sqrt_int(float x);
float sqrt_tuned(float x);
float sqrt_auto(float x);
float inv_sqrt_auto(float x);

extern "C" {
volatile uint32_t fixcheck_magic = 0;
volatile uint32_t fixcheck_len = 0;
char fixcheck_log[3000];
}
class LogPrint : public Print {
 public:
  size_t write(uint8_t c) override {
    if (fixcheck_len < sizeof(fixcheck_log) - 1) { fixcheck_log[fixcheck_len] = c; fixcheck_len = fixcheck_len + 1; }
    return 1;
  }
} logp;

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
typedef float (*F1)(float);
static const int N = 512;
static float in[N];
static volatile float sink;

// cycles per call without the measurement itself (an empty measurement is subtracted), interrupts off
static void time1(const char* name, F1 volatile fn) {
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // the probe clears it when it disconnects
  *(volatile uint32_t*)0xE0001000 |= 1u;
  uint32_t mn = 0xFFFFFFFFu, mx = 0, sum = 0, empty = 0xFFFFFFFFu;
  F1 f = fn;
  noInterrupts();
  for (int i = 0; i < 32; i++) { float x = in[i]; uint32_t t0 = cycles(); sink = x; uint32_t t = cycles() - t0; if (t < empty) empty = t; }
  for (int i = 0; i < N; i++) {
    float x = in[i];
    uint32_t t0 = cycles();
    sink = f(x);
    uint32_t t = cycles() - t0 - empty;
    if (t < mn) mn = t;
    if (t > mx) mx = t;
    sum += t;
  }
  interrupts();
  if (sum == 0) logp.print("BAD cycle counter stopped ");
  logp.print("cycles "); logp.print(name); logp.print(": min "); logp.print(mn);
  logp.print(" mean "); logp.print((float)sum / N, 1); logp.print(" max "); logp.println(mx);
}

// signed error [%] against the double precision square root, all the mantissas by steps on 1..4 (the error repeats every x4)
static void error1(const char* name, F1 fn, bool inverse) {
  double lo = 1, hi = -1;
  for (uint32_t i = 0x3F800000u; i < 0x40800000u; i += 257) {
    float x; memcpy(&x, &i, 4);
    double r = sqrt((double)x), e = (inverse ? fn(x) * r : fn(x) / r) - 1;
    if (e < lo) lo = e;
    if (e > hi) hi = e;
  }
  logp.print("error "); logp.print(name); logp.print(" [%]: "); logp.print(100 * lo, 4); logp.print(" .. "); logp.println(100 * hi, 4);
}

void setup() {
  delay(2000);  // the probe disconnects after the flash
  logp.print("fixcheck, library "); logp.print(FIXCHECK_LIB); logp.print(", "); logp.print(SystemCoreClock / 1000000); logp.println(" MHz");
  for (int i = 0; i < N; i++) in[i] = 0.0001f * powf(10.0f, 6.0f * ((i * 197) % N) / N);  // 0.0001 .. 100 A^2, mixed
  for (int pass = 0; pass < 2; pass++) {
    time1("_sqrtApprox dev", sqrt_dev);
    time1("_sqrtApprox new", _sqrtApprox);
    time1("sqrtf", sqrt_libm);
    time1("_invSqrtApprox new", _invSqrtApprox);
    time1("1 / sqrtf", inv_sqrt_libm);
    time1("sqrt integers", sqrt_int);
    time1("1 / sqrt integers", inv_sqrt_int);
    time1("sqrt float, other constants", sqrt_tuned);
    time1("sqrt, FPU or integers", sqrt_auto);
    time1("1 / sqrt, FPU or integers", inv_sqrt_auto);
  }
  error1("_sqrtApprox dev", sqrt_dev, false);
  error1("_sqrtApprox new", _sqrtApprox, false);
  error1("_invSqrtApprox new", _invSqrtApprox, true);
  error1("sqrt integers", sqrt_int, false);
  error1("1 / sqrt integers", inv_sqrt_int, true);
  error1("sqrt float, other constants", sqrt_tuned, false);
  error1("sqrt, FPU or integers", sqrt_auto, false);
  error1("1 / sqrt, FPU or integers", inv_sqrt_auto, true);
  logp.print("_sqrtApprox new of 0, -1: "); logp.print(_sqrtApprox(0.0f)); logp.print(" "); logp.println(_sqrtApprox(-1.0f));
  logp.println("END");
  fixcheck_magic = 0xF1C5C4ECu;
#ifdef FIXCHECK_SERIAL
  Serial.begin(115200);
#endif
}

void loop() {
#ifdef FIXCHECK_SERIAL
  Serial.write(fixcheck_log, fixcheck_len);
  delay(5000);
#endif
}
