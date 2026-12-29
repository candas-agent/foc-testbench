// Arithmetic of the integer FOC firmware (src/intfoc) against the same calculation in double. Built with IFOC_CHECK:
// every integer function also verifies that its inputs are in the range that fits 32 bit.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include "../../src/intfoc/intfoc.h"
using namespace ifoc;

static int g_fail = 0;
static void report(const char* what, double value, double limit, const char* unit) {
  const bool ok = value <= limit;
  if (!ok) g_fail++;
  std::printf("%-58s %10.4f %-12s (limit %g)  %s\n", what, value, unit, limit, ok ? "ok" : "FAILED");
}

static void hallTable(int32_t lower[8]) {  // codes 4 6 2 3 1 5 forward, sectors of 60 degrees from 30 degrees
  static const int order[6] = {4, 6, 2, 3, 1, 5};
  for (int c = 0; c < 8; c++) lower[c] = HALL_UNUSED;
  for (int k = 0; k < 6; k++) lower[order[k]] = (30 + 60 * k) * 65536 / 360;
}
static int codeAt(double deg) {
  static const int order[6] = {4, 6, 2, 3, 1, 5};
  double x = std::fmod(deg - 30, 360); if (x < 0) x += 360;
  return order[(int)(x / 60) % 6];
}
static double wrapDeg(double d) { d = std::fmod(d + 180, 360); if (d < 0) d += 360; return d - 180; }

int main() {
  std::mt19937 rng(1);
  auto uni = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };

  {  // sine and cosine
    double worst = 0;
    for (int a = 0; a < 65536; a++) {
      const double x = 2 * M_PI * a / 65536;
      worst = std::fmax(worst, std::fabs(sineOf((angle_t)a) / 32767.0 - std::sin(x)));
      worst = std::fmax(worst, std::fabs(cosineOf((angle_t)a) / 32767.0 - std::cos(x)));
    }
    report("sine, cosine: largest error", 100 * worst, 0.65, "% of 1");
  }
  {  // gains
    double worst = 0, worst_apply = 0;
    for (int i = 0; i < 200000; i++) {
      const double ratio = std::exp(uni(std::log(1e-5), std::log(8000.0)));
      const int64_t den = (int64_t)uni(1, 4e17), num = (int64_t)(ratio * den);
      if (num < 1) continue;
      const Gain g = makeGain(num, den);
      if (!g.valid) { worst = 1; continue; }
      const double real = (double)num / den, got = g.mul / std::ldexp(1.0, g.shift);
      worst = std::fmax(worst, std::fabs(got / real - 1));
      const int32_t x = (int32_t)uni(-65536, 65536);
      if (std::fabs(x * real) < 1e9) worst_apply = std::fmax(worst_apply, std::fabs(applyGain(g, x) - x * got));
    }
    report("gain from a ratio: largest relative error", 100 * worst, 0.013, "%");
    report("gain applied: rounding", worst_apply, 0.5001, "unit");
    report("ratio above the range refused", makeGain(20000, 1).valid ? 1 : 0, 0, "");
  }
  {  // space vector PWM against the float formula
    const int32_t period = 2000, top = period * VOLT_PER_TICK;
    double worst = 0;
    for (int i = 0; i < 500000; i++) {
      const double mag = uni(0, 0.62) * top, ang = uni(0, 2 * M_PI);  // up to above the hexagon (0.577)
      const int32_t al = (int32_t)std::lround(mag * std::cos(ang)), be = (int32_t)std::lround(mag * std::sin(ang));
      int32_t cmp[3];
      spaceVector(al, be, top, cmp);
      const double ph[3] = {(double)al, -al / 2.0 + std::sqrt(3.0) / 2 * be, -al / 2.0 - std::sqrt(3.0) / 2 * be};
      const double lo = std::fmin(ph[0], std::fmin(ph[1], ph[2])), hi = std::fmax(ph[0], std::fmax(ph[1], ph[2]));
      for (int k = 0; k < 3; k++) {
        double t = (ph[k] - (lo + hi) / 2 + top / 2.0) / VOLT_PER_TICK;
        t = t < 0 ? 0 : t > period ? period : t;
        worst = std::fmax(worst, std::fabs(cmp[k] - t));
        if (cmp[k] < 0 || cmp[k] > period) worst = 1e9;
      }
    }
    report("space vector PWM: largest gap to the float formula", worst, 1.0, "tick");
  }
  {  // hall angle at constant speed, both directions, against the true angle
    int32_t lower[8];
    hallTable(lower);
    for (double periods_per_sector : {16.0, 28.3, 100.0, 561.7}) {
      for (int dir : {1, -1}) {
        HallAngle h;
        if (!h.configure(lower)) g_fail++;
        double deg = 77, worst = 0, speed_err = 0;
        const double step = dir * 60.0 / periods_per_sector;
        h.reset(codeAt(deg));
        for (int k = 0; k < 40000; k++) {
          deg += step;
          const angle_t a = h.step(codeAt(deg));
          if (k > 4 * periods_per_sector) {
            worst = std::fmax(worst, std::fabs(wrapDeg(a * 360.0 / 65536 - deg)));
            const double real = step / 360 * 65536 * 256;
            speed_err = std::fmax(speed_err, std::fabs(h.speedOfLastSector() / real - 1));
          }
        }
        char what[80];
        std::snprintf(what, sizeof what, "hall angle, %g periods per sector, %s", periods_per_sector, dir > 0 ? "forward" : "backward");
        // one period of travel is the least a sampled hall can know, plus the rounding of the sector time
        report(what, worst, 2.2 * 60.0 / periods_per_sector + 0.1, "deg el.");
        std::snprintf(what, sizeof what, "hall speed, %g periods per sector, %s", periods_per_sector, dir > 0 ? "forward" : "backward");
        report(what, 100 * speed_err, 100 * 1.2 / periods_per_sector + 0.01, "%");
      }
    }
    // stop: middle of the sector, speed 0; reversal: no jump past the edge just crossed
    HallAngle h;
    h.configure(lower);
    double deg = 77;
    h.reset(codeAt(deg));
    for (int k = 0; k < 3000; k++) { deg += 0.6; h.step(codeAt(deg)); }
    angle_t a = 0;
    for (int k = 0; k < 2500; k++) a = h.step(codeAt(deg));
    report("hall stopped: distance to the true angle", std::fabs(wrapDeg(a * 360.0 / 65536 - deg)), 30, "deg el.");
    report("hall stopped: speed", std::abs(h.speedNow()), 0, "");
    h.reset(codeAt(deg));
    for (int k = 0; k < 3000; k++) { deg += 0.6; h.step(codeAt(deg)); }
    double worst = 0;
    for (int k = 0; k < 3000; k++) { deg -= 0.6; a = h.step(codeAt(deg)); worst = std::fmax(worst, std::fabs(wrapDeg(a * 360.0 / 65536 - deg))); }
    report("hall reversal: largest error", worst, 60, "deg el.");
    for (int k = 0; k < 10; k++) h.step(7);
    report("hall code 7 counted", h.bad_codes == 10 ? 0 : 1, 0, "");
  }
  {  // settings in physical units come back the same
    Settings s;
    hallTable(s.hall_lower);
    Controller c;
    if (!c.configure(s)) g_fail++;
    c.setMode(MODE_CURRENT);
    double worst = 0;
    for (int mA = -4000; mA <= 4000; mA += 37) {
      c.setCurrent_mA(mA);
      worst = std::fmax(worst, std::fabs(c.iq_target_ * 29841.0 / 8 / 1000 - mA));
    }
    report("current target: conversion error", worst, 3.8, "mA");
  }
  {  // settings and commands out of range
    Settings s;
    hallTable(s.hall_lower);
    Controller c;
    bool ok = c.configure(s);
    c.setMode(MODE_SPEED);
    for (int32_t w : {1000000000, -1000000000, 2147483647, -2147483647}) {
      c.enable(4);
      c.setSpeed_mrad_s(w);
      int32_t cmp[3];
      for (int k = 0; k < 2100; k++) c.fastStep(2048, 2048, 4, cmp);
      ok = ok && c.ready() && (w > 0 ? c.iq_target_ > 0 : c.iq_target_ < 0);
    }
    report("huge speed command keeps its sign", ok ? 0 : 1, 0, "");
    s.angle_lead_x16 = 128; ok = !c.configure(s);
    s.angle_lead_x16 = -1; ok = ok && !c.configure(s);
    s.angle_lead_x16 = 127; ok = ok && c.configure(s);
    report("angle lead out of range refused", ok ? 0 : 1, 0, "");
  }
  {  // the whole step with random inputs and settings at the ends of their ranges: no range check may fire
    long steps = 0;
    for (int trial = 0; trial < 400; trial++) {
      Settings s;
      hallTable(s.hall_lower);
      s.pwm_period = (int)uni(500, 4095);
      s.bus_mV = (int)uni(10000, 60000);
      s.adc_uA_per_code_a = (trial & 1 ? 1 : -1) * (int)uni(5000, 80000);
      s.adc_uA_per_code_b = (trial & 2 ? 1 : -1) * (int)(std::abs(s.adc_uA_per_code_a) * uni(0.6, 1.6));
      s.cur_kp_mV_per_A = (int)std::exp(uni(std::log(10.0), std::log(20000.0)));
      s.cur_ki_V_per_As = (int)std::exp(uni(std::log(5.0), std::log(20000.0)));
      s.cur_filter_us = trial % 3 ? (int)uni(0, 5000) : 0;
      s.voltage_limit_mV = (int)(s.bus_mV * uni(0.1, 1.0));
      s.current_limit_mA = (int)uni(100, 2040.0 * std::abs(s.adc_uA_per_code_a) / 1000);
      s.trip_mA = 100000000;
      s.speed_kp_mA_per_rad_s = (int)uni(1, 5000);
      s.speed_ki_mA_per_rad = (int)uni(1, 50000);
      s.offset_periods_log2 = 4;
      s.hall_fault_periods = 1 << 30;
      Controller c;
      if (!c.configure(s)) continue;
      c.enable(4);
      double deg = 0, step = uni(-4, 4);
      for (int k = 0; k < 4000; k++) {
        const bool cal = !c.ready();
        if (k % 500 == 499) {
          const Mode m = (Mode)(rng() % 3);
          c.setMode(m);
          c.setCurrent_mA((int)uni(-1e5, 1e5), (int)uni(-1e5, 1e5));
          c.setVoltage_mV((int)uni(-1e5, 1e5), (int)uni(-1e5, 1e5));
          c.setSpeed_mrad_s((int)uni(-2e5, 2e5));
          step = uni(-4, 4);
        }
        deg += step;
        int32_t cmp[3];
        const int adc_a = cal ? 2048 + (int)uni(-390, 390) / 16 * 16 : (int)(rng() % 4096);
        const int adc_b = cal ? 2048 - (int)uni(-390, 390) / 16 * 16 : (int)(rng() % 4096);
        c.fastStep(adc_a, adc_b, rng() % 50 ? codeAt(deg) : (int)(rng() % 8), cmp);
        for (int j = 0; j < 3; j++) if (cmp[j] < 0 || cmp[j] > s.pwm_period) g_fail++;
        steps++;
      }
    }
    report("random steps without a range fault (count)", steps > 1000000 ? 0 : 1, 0, "");
    std::printf("  %ld steps\n", steps);
  }
  std::printf("%s\n", g_fail ? "FAILED" : "all ok");
  return g_fail ? 1 : 0;
}
