/**
 * Candas1/simplefoc-work#11: cost and accuracy on the target of the square root of SimpleFOC, dev /
 * library under test (_sqrtApprox, _invSqrtApprox) / sqrtf, and the special values (0, negative, infinity, NaN, denormal). Calculation only, NO PERIPHERAL: nothing can move.
 * Results: text in fixcheck_log, read by SWD with tools/fixcheck.py --end END; also on Serial with -D FIXCHECK_SERIAL.
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include <math.h>

float sqrt_dev(float x);
float sqrt_libm(float x);
float inv_sqrt_libm(float x);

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

static void hex(const char* name, float y) {
  uint32_t b; memcpy(&b, &y, 4);
  logp.print(" "); logp.print(name); logp.print(" "); logp.print(b, HEX);
}
// bits of the results: 0 = 0, 80000000 = -0, 7F800000 = infinity, 7FC00000 = NaN
static void special(const char* name, uint32_t bits) {
  float x; memcpy(&x, &bits, 4);
  logp.print("special "); logp.print(name); logp.print(":");
  hex("dev", sqrt_dev(x)); hex("new", _sqrtApprox(x)); hex("inv", _invSqrtApprox(x)); hex("sqrtf", sqrt_libm(x)); hex("1/sqrtf", inv_sqrt_libm(x));
  logp.println();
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
  }
  error1("_sqrtApprox dev", sqrt_dev, false);
  error1("_sqrtApprox new", _sqrtApprox, false);
  error1("_invSqrtApprox new", _invSqrtApprox, true);
  special("0", 0);
  special("-0", 0x80000000u);
  special("-1", 0xBF800000u);
  special("-infinity", 0xFF800000u);
  special("+infinity", 0x7F800000u);
  special("NaN", 0x7FC00000u);
  special("1e-40 (denormal)", 71362);
  special("smallest normal", 0x00800000u);
  special("largest", 0x7F7FFFFFu);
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
