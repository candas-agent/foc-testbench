// src/motorid/pulse_id: saturation and delay of the current reading (Candas1/simplefoc-work#139). Wheel or 5065 with an inductance that falls:
// L(i) = L0 / (1 + (i / half)^2), own model with dead time, noise, a current filter and a delay of the duty cycles. ./pulses
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../../src/motorid/pulse_id.h"
static const double TS = 62.5e-6; static uint32_t seed; static double gauss() { double x = -6; for (int n = 0; n < 12; n++) { seed = seed * 1664525u + 1013904223u; x += seed / 4294967296.; } return x; }
struct M { double r, ld, lq, flux, j, tc, v, dead, noise, lsb; int pp; };
static const M wheel = {.163, .358e-3, .43e-3, .02141, .0057, .177, 26, .87e-6, .063, .03, 15}, small = {.031, 25e-6, 25e-6, .00268, 8.2e-5, .0162, 12, .3e-6, .03, .02, 7};
static void go(const char* name, const M& m, double amps, double half, double late, double rc) {
  double e[6] = {0}, peak = 0, L1 = 0, D1 = 0, got[4] = {0}; int bad = 0; const double ltrue = m.lq;
  for (int q = 0; q < 8; q++) {
    seed = 5 + 91 * q; const double w = 4000, unit = 64 * 4096 / m.v; double id = 0, iq = 0, th = (q - 3.5) * .3 / m.pp, om = 0, f[3] = {0}, ia[3] = {0}, now[3] = {.5, .5, .5}, next[3] = {.5, .5, .5};
    pulse_config c = {}; c.kp = m.ld * w * unit; c.ki = m.r * w * TS * unit; c.level = amps * 512; c.trip = amps * 512 / .6; c.volt_max = 2 * (m.r * amps + 1.33 * m.v * m.dead / TS + .05) / m.v * 32768; c.dv_d = pulse_volts(TS, m.v, m.ld, .4 * amps); c.dv_q = pulse_volts(TS, m.v, m.lq, .45 * amps);
    pulse_start(&c); int st;
    for (;;) {
      int32_t i[3], d[3]; for (int k = 0; k < 2; k++) i[k] = std::lround(m.lsb * std::lround((f[k] + m.noise * gauss()) / m.lsb) * 512); i[2] = -i[0] - i[1];
      st = pulse_period(i, d); if (st != PULSE_BUSY) break;
      for (int k = 0; k < 3; k++) { now[k] = next[k]; next[k] = d[k] / 32768.; }
      const int N = 50; for (int n = 0; n < N; n++) {
        const double* u = (n + .5) / N < late ? now : next; double el = m.pp * th, v[3], mean = (u[0] + u[1] + u[2]) / 3, h = TS / N;
        for (int k = 0; k < 3; k++) { ia[k] = id * std::cos(el - k * 2 * M_PI / 3) - iq * std::sin(el - k * 2 * M_PI / 3); v[k] = m.v * (u[k] - mean - m.dead / TS * std::tanh(ia[k] / .1)); f[k] += h / rc * (ia[k] - f[k]); peak = std::fmax(peak, std::fabs(ia[k])); }
        const double al = (2 * v[0] - v[1] - v[2]) / 3, be = (v[1] - v[2]) / std::sqrt(3.), vd = al * std::cos(el) + be * std::sin(el), vq = be * std::cos(el) - al * std::sin(el), we = m.pp * om, g = half > 0 ? 1 : 0;
        const double Ld = m.ld / (1 + g * id * id / half / half), Lq = m.lq / (1 + g * iq * iq / half / half); const double nd = id + h / Ld * (vd - m.r * id + we * Lq * iq), nq = iq + h / Lq * (vq - m.r * iq - we * (Ld * id + m.flux)); id = nd; iq = nq;
        const double te = 1.5 * m.pp * m.flux * iq; if (om == 0 && std::fabs(te) <= m.tc) {} else { double s = om != 0 ? (om > 0 ? 1 : -1) : te > 0 ? 1 : -1, nw = om + h / m.j * (te - m.tc * s); om = nw * om < 0 ? 0 : nw; } th += om * h;
      }
    }
    pulse_result r; if (st != PULSE_DONE || pulse_finish(TS, m.v, m.r, &r) != PULSE_DONE) { bad++; continue; }
    if (q == 0 && getenv("WHY")) printf("ld %.4f %.4f %.4f mH at %.2f %.2f %.2f, lq0 %.4f lq1 %.4f, delay %.3f\n", r.ld[0]*1e3, r.ld[1]*1e3, r.ld[2]*1e3, r.id[0], r.id[1], r.id[2], r.lq0*1e3, r.lq1*1e3, r.delay);
    auto L = [&](double l0, double i) { return l0 / (1 + (half > 0 ? i * i / half / half : 0)); }; const double truth = late + rc / TS;
    e[0] += std::pow(r.lq0 / ltrue * 100 - 100, 2); e[1] += std::pow(r.lq1 / L(m.lq, r.iq) * 100 - 100, 2); e[2] += std::pow(r.ld[0] / L(m.ld, r.id[0]) * 100 - 100, 2); e[3] += std::pow(r.ld[2] / L(m.ld, r.id[2]) * 100 - 100, 2); e[4] += std::pow((r.delay - truth) * TS * 1e6, 2); got[0] += r.lq1 / r.lq0; got[1] = r.iq; got[2] += r.ld[2] / r.ld[0]; L1 += L(m.lq, r.iq) / L(m.lq, 0); D1 += L(m.ld, r.id[2]) / L(m.ld, r.id[0]);
  }
  const int ok = 8 - bad; std::printf("%-44s %5.1f A | Lq %4.1f %%, at %4.1f A %4.1f %% (fall found %5.1f %%, true %5.1f) | Ld %4.1f %4.1f %% (fall %5.1f, true %5.1f) | delay error %.2f us of %.1f | %d/8\n", name, peak, std::sqrt(e[0] / ok), got[1], std::sqrt(e[1] / ok), 100 - 100 * got[0] / ok, 100 - 100 * L1 / ok, std::sqrt(e[2] / ok), std::sqrt(e[3] / ok), 100 - 100 * got[2] / ok, 100 - 100 * D1 / ok, std::sqrt(e[4] / ok), (late * TS + rc) * 1e6, ok);
}
int main() {
  std::printf("%-44s peak    | errors rms over 8 runs\n", "");
  go("wheel 3 A, no saturation", wheel, 3, 1e6, 1, 2e-6); go("wheel 3 A, L halved at 10 A", wheel, 3, 10, 1, 2e-6); go("wheel 3 A, L halved at 30 A", wheel, 3, 30, 1, 2e-6); go("wheel 8 A, L halved at 30 A", wheel, 8, 30, 1, 2e-6);
  go("wheel 3 A, duty used at once (0.1 period)", wheel, 3, 1e6, .1, 2e-6); go("wheel 3 A, half a period", wheel, 3, 1e6, .5, 2e-6); go("wheel 3 A, current filter 20 us", wheel, 3, 1e6, 1, 20e-6);
  go("5065 3 A, no saturation", small, 3, 1e6, 1, 2e-6); go("5065 10 A, L halved at 30 A", small, 10, 30, 1, 2e-6);
}
