// Checks of upstream PRs on _sin/_cos (simplefoc#524) and _atan2 (simplefoc#583) against dev, on the PC and on ARM
// (qemu: hard float like a G4/F4 FPU, soft float like the F103). simplefoc-work #9 and #56.
//   ./build.sh <Arduino-FOC checkout> <tag>   ->  out/<tag>_{x86,armhf,armsf}
//   ./sincos_openloop dump <file>   writes _sin/_cos/_atan2 of a fixed grid (bit-exact comparison between builds)
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <float.h>
#include <new>
#define protected public
#include "BLDCMotor.h"
#include "common/base_classes/BLDCDriver.h"

static unsigned long now_us = 1000;
unsigned long micros() { return now_us; }
unsigned long millis() { return now_us / 1000; }
void delay(unsigned long ms) { now_us += ms * 1000; }
void delayMicroseconds(unsigned int us) { now_us += us; }
void pinMode(int, int) {}
void digitalWrite(int, int) {}
int digitalRead(int) { return 0; }
void attachInterrupt(int, void (*)(), int) {}
int analogRead(int) { return 0; }
static Stream serial_stub;
Stream& Serial = serial_stub;

class DummyDriver : public BLDCDriver {
 public:
  float last[3] = {0, 0, 0};
  int init() override { initialized = true; return 1; }
  void enable() override {}
  void disable() override {}
  void setPwm(float Ua, float Ub, float Uc) override { last[0] = Ua; last[1] = Ub; last[2] = Uc; }
  void setPhaseState(PhaseState, PhaseState, PhaseState) override {}
};

// applied voltage vector from the three phase voltages (Clarke), magnitude and angle
static void vec(const float* u, float* mag, float* ang) {
  float al = (2 * u[0] - u[1] - u[2]) / 3.0f, be = (u[1] - u[2]) / sqrtf(3.0f);
  *mag = sqrtf(al * al + be * be); *ang = atan2f(be, al);
}
static float wrap(float a) { return remainderf(a, 2 * (float)M_PI); }

static int sincos_n = 400000;
static void sincos_errors() {
  struct R { const char* name; double lo, hi; } rs[] = {
      {"[0, 2pi]", 0, 2 * M_PI}, {"[-2pi, 0]", -2 * M_PI, 0}, {"[-100, 0]", -100, 0}, {"[2pi, 400]", 2 * M_PI, 400},
      {"[-400, -100]", -400, -100}, {"[4e5, 4.2e5]", 4e5, 4.2e5}, {"[-4.2e5, -4e5]", -4.2e5, -4e5}};
  for (auto& r : rs) {
    double ms = 0, mc = 0, as = 0, ac = 0;
    const int N = sincos_n;
    for (int k = 0; k <= N; k++) {
      float a = (float)(r.lo + (r.hi - r.lo) * k / N);
      double es = fabs(_sin(a) - sin((double)a)), ec = fabs(_cos(a) - cos((double)a));
      if (es > ms) { ms = es; as = a; }
      if (ec > mc) { mc = ec; ac = a; }
    }
    printf("  %-16s _sin max err %.2e (at %.6g)   _cos max err %.2e (at %.6g)\n", r.name, ms, as, mc, ac);
  }
}

// angle_openloop, no sensor, pole pairs 15, voltage limit 2 V: move to a negative target and check the applied vector
static void openloop(float target) {
  // objects in zeroed memory like the firmware globals (the library leaves some members uninitialised)
  alignas(BLDCMotor) static unsigned char mb[sizeof(BLDCMotor)]; alignas(DummyDriver) static unsigned char db[sizeof(DummyDriver)];
  memset(mb, 0, sizeof mb); memset(db, 0, sizeof db);
  BLDCMotor& m = *new (mb) BLDCMotor(15); DummyDriver& d = *new (db) DummyDriver();
  d.voltage_power_supply = 12; d.voltage_limit = 12; d.init();
  m.linkDriver(&d);
  m.voltage_limit = 2; m.velocity_limit = 2;
  m.controller = MotionControlType::angle_openloop;
  m.init(); m.initFOC();
  m.target = target;
  int bad = 0, n = 0; float worst = 0, minmag = 1e9;
  for (int i = 0; i < 20000; i++) {  // 1 kHz, 20 s
    now_us += 1000;
    m.loopFOC(); m.move();
    float mag, ang; vec(d.last, &mag, &ang);
    float expect = wrap(_electricalAngle(m.shaft_angle, 15) + M_PI_2);  // Uq only: vector at el. angle + 90 deg
    float err = fabsf(wrap(ang - expect));
    if (i == 0) continue;  // first loop: target not applied yet
    n++;
    if (mag < minmag) minmag = mag;
    if (mag < 1.5f || err > 0.05f) bad++;
    if (err > worst) worst = err;
  }
  printf("  target %7.3f rad: final shaft_angle %8.4f, %5d/%d loops with |U| < 1.5 V or angle error > 3 deg, min |U| %.3f V, max angle error %.1f deg\n",
         target, m.shaft_angle, bad, n, minmag, worst * 180 / M_PI);
}

static void dump(const char* fn) {
  FILE* f = fopen(fn, "wb");
  for (int k = -2000000; k <= 2000000; k++) {  // angles -2000..2000 rad by 1e-3 and a few large values
    float a = k * 1e-3f;
    float v[2] = {_sin(a), _cos(a)};
    fwrite(v, sizeof v, 1, f);
  }
  uint32_t seed = 12345;
  for (int k = 0; k < 2000000; k++) {  // _atan2 on random floats of all magnitudes, both signs
    float yx[2];
    for (float& q : yx) {
      seed = seed * 1664525u + 1013904223u;
      uint32_t b = seed & 0x807fffffu; seed = seed * 1664525u + 1013904223u;
      b |= ((seed >> 24) % 254 + 1) << 23;  // exponent 1..254: normal floats from ~1e-38 to ~1e38
      memcpy(&q, &b, 4);
    }
    if (k % 7 == 0) yx[1] = yx[0];          // |x| == |y|
    if (k % 11 == 0) yx[1] = -yx[0];
    float r = _atan2(yx[0], yx[1]);
    fwrite(&r, 4, 1, f);
  }
  fclose(f);
}

int main(int argc, char** argv) {
  if (argc == 3 && !strcmp(argv[1], "dump")) { dump(argv[2]); return 0; }
  if (argc == 2) sincos_n = atoi(argv[1]);  // fewer points (qemu)
  printf("== _sin / _cos against libm (double)\n");
  sincos_errors();
  printf("== some values\n");
  float as[] = {-0.1f, -1.0f, -2.0f, -3.0f, -6.0f, -100.0f};
  for (float a : as) printf("  _sin(%g) = %.5f (sin %.5f)   _cos(%g) = %.5f (cos %.5f)\n", a, _sin(a), sinf(a), a, _cos(a), cosf(a));
  printf("  _atan2(0,0) = %g   _atan2(1,1) = %.6f   _atan2(-1,-1) = %.6f   _atan2(NAN,1) = %g   _atan2(1,NAN) = %g\n",
         _atan2(0, 0), _atan2(1, 1), _atan2(-1, -1), _atan2(NAN, 1), _atan2(1, NAN));
  printf("== angle_openloop, 15 pole pairs, Uq 2 V, 2 rad/s\n");
  float ts[] = {0.5f, -0.05f, -0.2f, -1.0f, -10.0f};
  for (float t : ts) { now_us = 1000; openloop(t); }
  return 0;
}
