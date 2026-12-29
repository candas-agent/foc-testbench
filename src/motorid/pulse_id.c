#include "pulse_id.h"
#define RISE 1600           // the current rises, 0.1 s
#define HOLD 6400           // the wheel stops swinging, 0.4 s with the line above
#define CYCLE (2 * PULSE_HALF)
#define WARM (32 * CYCLE)   // first pulses not used
#define PULSES (480 * CYCLE)   // 0.24 s per axis
typedef int32_t i32; typedef int64_t i64;
static pulse_config cfg; static i32 k, integ[2], mean[2], hold[2], blind; static i64 bin[2][CYCLE];
static i32 clamp(i32 x, i32 m) { return x > m ? m : x < -m ? -m : x; }

i32 pulse_volts(float ts, float vbus, float l, float amps) { return (i32)(2 * amps * l / (PULSE_HALF * ts) / vbus * 32768); }
void pulse_start(const pulse_config *c) { cfg = *c; k = integ[0] = integ[1] = mean[0] = mean[1] = hold[0] = hold[1] = blind = 0; for (int a = 0; a < CYCLE; a++) bin[0][a] = bin[1][a] = 0; }
int pulse_period(const i32 i[3], i32 duty[3]) {
  duty[0] = duty[1] = duty[2] = 0; for (int p = 0; p < 3; p++) if (i[p] > cfg.trip || i[p] < -cfg.trip) return PULSE_TRIP;
  const i32 all = WARM + PULSES; i32 now[2] = {(2 * i[0] - i[1] - i[2]) / 3, (i[1] - i[2]) * 9459 >> 14}, v[2], t = k - HOLD, d = t < all, at = t % CYCLE;
  if (t >= 2 * all) return PULSE_DONE;
  i32 level = cfg.level; if (k < RISE) level = level * (k >> 4) / (RISE / 16);
  if (t >= 0 && d) level = level * 5 >> 3;                          // along the magnets: swing around 5/8 of the current
  if (t < 0) {
    i32 off = 0; for (int a = 0; a < 2; a++) { i32 e = (a ? 0 : level) - now[a]; off += e < 0 ? -e : e; integ[a] = clamp(integ[a] + e * cfg.ki, cfg.volt_max << 12); v[a] = clamp((e * cfg.kp + integ[a]) >> 12, cfg.volt_max); }
    blind = off * 8 > level * 5 && level > cfg.level >> 3 ? blind + 1 : 0; if (blind > (k < RISE ? 48 : 160)) return PULSE_BLIND;
  } else {                                                           // the loop only holds the mean of whole cycles, the square is not disturbed
    if (t % all >= WARM) bin[!d][at] += now[!d];
    for (int a = 0; a < 2; a++) {
      mean[a] += now[a]; if (at == CYCLE - 1) { i32 e = (a ? 0 : level) * CYCLE - mean[a]; integ[a] = clamp(integ[a] + (e >> 2) * cfg.ki, cfg.volt_max << 12); hold[a] = (e / CYCLE * cfg.kp) >> 3; mean[a] = 0; }
      v[a] = clamp((integ[a] + hold[a]) >> 12, cfg.volt_max);
    }
    v[!d] += (at + PULSE_HALF / 2) % CYCLE < PULSE_HALF ? (d ? cfg.dv_d : cfg.dv_q) : -(d ? cfg.dv_d : cfg.dv_q);
  }
  i32 h = v[1] * 28378 >> 15, u[3] = {v[0], h - v[0] / 2, -h - v[0] / 2}, lo = u[0], hi = u[0];
  for (int p = 1; p < 3; p++) { if (u[p] < lo) lo = u[p]; if (u[p] > hi) hi = u[p]; }
  for (int p = 0; p < 3; p++) duty[p] = clamp(u[p] - (lo + hi) / 2, 16384) + 16384;
  k++; return PULSE_BUSY;
}
int pulse_finish(float ts, float vbus, float r, pulse_result *res) {
  if (k < HOLD + 2 * (WARM + PULSES)) return PULSE_BUSY;
  float shift = 0; const float unit = CYCLE / (float)PULSES / 512; float l[2][PULSE_HALF], at[2][PULSE_HALF];
  for (int a = 0; a < 2; a++) {
    float y[CYCLE], mid = 0, dv = (a ? cfg.dv_q : cfg.dv_d) / 32768.f * vbus; for (int n = 0; n < CYCLE; n++) { y[n] = bin[a][n] * unit; mid += y[n] / CYCLE; }
    // the reading n + 1 follows the duty cycle n; the corner of the triangle falls between two readings: that interval is left out
    int s = 0; for (int n = 1; n < CYCLE; n++) if (y[n] - y[(n + PULSE_HALF) % CYCLE] < y[s] - y[(s + PULSE_HALF) % CYCLE]) s = n;       // lowest reading, near the corner
    // slope of each interval of the way up and of the same one on the way down; the ones next to the corners only if whole
    float up[PULSE_HALF]; for (int j = 0; j < PULSE_HALF; j++) { int n = (s + j) % CYCLE, m = (n + 1) % CYCLE; up[j] = (y[m] - y[n] - y[(m + PULSE_HALF) % CYCLE] + y[(n + PULSE_HALF) % CYCLE]) / 2; }
    for (int j = 0; j < PULSE_HALF; j += PULSE_HALF - 1) { int n = (s + j) % CYCLE, m = (n + 1) % CYCLE, h = PULSE_HALF; up[j] /= dv - r * (y[n] + y[m] - y[(n + h) % CYCLE] - y[(m + h) % CYCLE]) / 4; }   // what the resistance takes
    int first = up[0] > up[3] ? 0 : 1;                                               // three whole intervals out of four
    // where the way up crosses the middle: half a side after the corner
    float cross = 0; for (int side = 0; side < 2; side++) {
      for (int j = 0; j < PULSE_HALF; j++) { float g = side ? -1 : 1, p = g * (y[(s + side * PULSE_HALF + j) % CYCLE] - mid), q = g * (y[(s + side * PULSE_HALF + j + 1) % CYCLE] - mid); if (p <= 0 && q > 0) { cross += (j - p / (q - p)) / 2; break; } }
    }
    float late = s + cross; while (late < 0) late += CYCLE; while (late >= CYCLE) late -= CYCLE;
    shift += late / 2 + PULSE_HALF * PULSE_HALF * r * (up[1] + up[2]) / (32 * dv);   // the sides of the triangle are bent by the resistance
    for (int j = 0; j < PULSE_HALF - 1; j++) {
      int n = (s + first + j) % CYCLE, m = (n + 1) % CYCLE; float i0 = y[n], i1 = y[m], mean = (i0 + i1) / 2;
      at[a][j] = mean; l[a][j] = (dv - r * (mean - mid)) * ts / (i1 - i0);
    }
  }
  res->delay = shift; for (int j = 0; j < PULSE_HALF - 1; j++) { res->ld[j] = l[0][j]; res->id[j] = at[0][j]; }
  float best = 1e9f, far = 0; for (int j = 0; j < PULSE_HALF - 1; j++) { float z = at[1][j] < 0 ? -at[1][j] : at[1][j]; if (z < best) { best = z; res->lq0 = l[1][j]; } if (z > far) { far = z; res->lq1 = l[1][j]; res->iq = z; } }
  return PULSE_DONE;
}
