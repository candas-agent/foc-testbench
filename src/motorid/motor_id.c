#include "motor_id.h"
#define RING 512            // samples kept until the next Hall edge
#define SLOW 400            // a longer time between two edges is not used
#define BLOCK 8             // periods per line of the regression
#define FIRST 3200          // still test: first another angle, 0.2 s, else a wheel just opposite to phase A can stay there and jump later
#define SETTLE 16000        // the wheel stops swinging, 1 s with the line above
#define STILL 10240         // still test: current goes down and up by steps, 0.64 s
#define LEVELS 5            // its currents: 1, 2/3, 1/2, 1/3 and 1/4 of the level asked
#define PULSE 4000          // small pulses, wheel still held: 0.25 s across (lq), then as long along the current (ld)
#define HALF 20             // time between two pulses, 1.25 ms
#ifndef WAY_MIN             // free wheel test, one way then the other. Each: at least 0.5 s and one turn of the wheel (else the bump once
#define WAY_MIN 8000        // per turn passes for friction), at most 1.5 s (heavy wheel)
#define WAY_MAX 24000
#endif
#define TERMS 9             // iq, change of iq, speed, speed x id, dead time of phases A, B, C, placement of Halls A, B (C: reference)
#define SMALL 102           // 0.2 A: below, the effect of the dead time is not known well
#define VMAX 17000
typedef int32_t i32; typedef int64_t i64;
static mid_config cfg;
static i32 k, integ_d, integ_q, ua, ub, target; static uint32_t lfsr;
static struct { int16_t ia, ib, va, vb; } ring[RING];              // two phase currents, voltage as two axes
static struct { i32 at; uint16_t angle; uint8_t hall; } edge[8]; static volatile uint32_t e_in; static uint32_t e_out;
static i32 last_sector; static uint32_t last_code;
static i32 ways, way_from, pos, pos_far;                            // direction in progress, its first period, Hall steps, where the wheel turned back
static i64 st_v[LEVELS + 1], st_i[LEVELS + 1], st_v2[LEVELS + 1]; static i32 st_n[LEVELS + 1], st_sum;   // still test, per current, last: full current, half of the switchings: sums, squares of the sums of a step, steps
static i64 pu_v[2], pu_i[2], pu_d[2]; static i32 pu_last;           // pulses across, along: sums signed by the pulse, voltage, current x2, change of current
static i64 G[TERMS * (TERMS + 1) / 2], B[TERMS], V2; static i32 lines, sum[TERMS + 1], n_in, iq0, w_prev, dt_prev, off_prev[2];
// mechanics: between two changes of direction, angle = start + speed x t + (torque - dry friction - viscous friction x speed - bump once per turn) summed twice / inertia
#define MECH 5              // current summed twice, t^2 / 2 with the sign of the speed, angle summed once, cosine and sine of the wheel angle summed twice
#define COLS (MECH + 3)     // 1, t, the ones above, angle of the edge
static struct { i32 t, turn, n; i64 v, p, x; double bv[2], bp[2], g[COLS][COLS]; } run_; static double M[MECH + 1][MECH + 1]; static i32 edges, wheel;
static const int16_t quarter[65] = {0,804,1608,2411,3212,4011,4808,5602,6393,7180,7962,8740,9512,10279,11039,11793,12540,13279,14010,14733,15447,16151,16846,17531,18205,18868,19520,20160,20788,21403,22006,22595,23170,23732,24279,24812,25330,25833,26320,26791,27246,27684,28106,28511,28899,29269,29622,29957,30274,30572,30853,31114,31357,31581,31786,31972,32138,32286,32413,32522,32610,32679,32729,32758,32767};
static i32 sine(uint32_t a) {
  uint32_t x = a & 0x7fff; if (x > 0x4000) x = 0x8000 - x;
  i32 j = x >> 8, y = quarter[j]; if (j < 64) y += ((quarter[j + 1] - y) * (i32)(x & 255)) >> 8;
  return a & 0x8000 ? -y : y;
}
static i32 third(i32 x) { return (x * 21845 + 32768) >> 16; }
static i32 inv_sqrt3(i32 x) { return (x * 9459 + 8192) >> 14; }
static i32 clamp(i32 x, i32 m) { return x > m ? m : x < -m ? -m : x; }

static void run_open(void) { i32 *z = (i32 *)&run_; for (unsigned a = 0; a < sizeof run_ / 4; a++) z[a] = 0; }
static void run_point(void) {
  double t = run_.t * (1 / 1024.), c[COLS] = {1, t, run_.p * (1 / 1073741824.), (run_.turn < 0 ? -.5 : .5) * t * t, run_.x * (1 / 67108864.), run_.bp[0], run_.bp[1], run_.turn * (1 / 65536.)};
  for (int a = 0; a < COLS; a++) for (int b = a; b < COLS; b++) run_.g[a][b] += c[a] * c[b];
  run_.n++;
}
// End of a stretch: its own start angle and speed are eliminated, the rest is added to the sums of the whole test.
static void run_close(void) {
  if (run_.n >= 6) {
    for (int p = 0; p < 2; p++) for (int a = p + 1; a < COLS; a++) { double f = run_.g[p][a] / run_.g[p][p]; for (int b = a; b < COLS; b++) run_.g[a][b] -= f * run_.g[p][b]; }
    for (int a = 0; a <= MECH; a++) for (int b = a; b <= MECH; b++) M[a][b] += run_.g[a + 2][b + 2];
    edges += run_.n - 2;
  }
  run_.n = 0;
}
void mid_start(const mid_config *c) {
  ways = way_from = pos = pos_far = 0; run_open(); edges = wheel = 0; for (int a = 0; a <= MECH; a++) for (int b = 0; b <= MECH; b++) M[a][b] = 0;
  cfg = *c; k = integ_d = integ_q = ua = ub = target = 0; lfsr = 0xACE1; e_in = e_out = 0; last_sector = -1; st_sum = 0; pu_last = 0;
  for (int a = 0; a < 2; a++) pu_v[a] = pu_i[a] = pu_d[a] = 0;
  for (int a = 0; a <= LEVELS; a++) st_v[a] = st_i[a] = st_v2[a] = st_n[a] = 0;
  lines = n_in = iq0 = w_prev = dt_prev = 0;
  V2 = 0; for (int a = 0; a < TERMS * (TERMS + 1) / 2; a++) G[a] = 0;
  for (int a = 0; a < TERMS; a++) B[a] = 0;
  for (int a = 0; a <= TERMS; a++) sum[a] = 0;
}
int mid_period(const i32 i[3], uint32_t halls, i32 duty[3]) {
  duty[0] = duty[1] = duty[2] = 0;
  for (int p = 0; p < 3; p++) if (i[p] > cfg.trip || i[p] < -cfg.trip) return MID_TRIP;
  if (ways == 2) return MID_DONE;
  i32 mean = third(i[0] + i[1] + i[2]), a = i[0] - mean, b = inv_sqrt3(i[1] - i[2]);
  i32 sector = cfg.hall_lower[halls & 7]; if (sector < 0) return MID_FAILED;
  uint32_t th; i32 t = k - SETTLE; int still = t < STILL + 2 * PULSE, sign = 0, along = 0, across = 0, half = 0;
  if (still) {                                                       // current along phase A, the wheel aligns itself
    static const uint8_t order[8] = {0, 1, 2, 3, 4, 3, 2, 1}, part[LEVELS + 1] = {12, 8, 6, 4, 3, 12};
    int l = t < 0 || t >= STILL ? 0 : t < STILL / 2 ? order[t / 160 & 7] : (t / 160 & 7) < 5 ? LEVELS : 0, at = t < 0 ? 0 : t % 160; th = t < FIRST - SETTLE ? 0x9555 : 0xC000; half = l == LEVELS; target = cfg.level * part[l] / 12;
    if (t >= STILL) {                                                // small pulses to one side then the other
      i32 u = t - STILL, n, up, now; along = u >= PULSE; u -= along * PULSE; n = u / HALF; up = n & 1 ? 1 : -1; now = along ? a : b;
      if (along) target = (3 * cfg.level + up * cfg.level) >> 2; else { target = cfg.level; across = -(up * cfg.level) >> 2; }   // along: half to full current; across: +- 1/4 of it
      if (n >= 4 && n < PULSE / HALF - 2) sign = up;                 // as many pulses of each side: the constant part goes out
      i32 before = u % HALF ? sign : n > 4 && n < PULSE / HALF - 1 ? -up : 0;       // side of the period that this reading ends
      pu_i[along] += (before + sign) * now; if (u % HALF == 0) { pu_d[along] += before * (now - pu_last); pu_last = now; }
    } else if (at >= 80) { st_sum += ua; st_i[l] += a; }                    // second half of a step
    if (at == 159 && t < STILL) { st_v[l] += st_sum; st_v2[l] += (i64)st_sum * st_sum; st_n[l]++; st_sum = 0; }
  } else {                                                           // free wheel: random current jumps every 2.5 ms
    t -= STILL + 2 * PULSE; th = sector + 5461;
    if (t % 40 == 0) { for (int n = 0; n < 8; n++) lfsr = (lfsr >> 1) ^ (-(lfsr & 1) & 0xB400u); target = ((i32)(lfsr & 1023) * 5 / 4 - 256) * cfg.level >> 10; if (ways) target = -target; }
    uint32_t at = t & (RING - 1);
    if (sector != last_sector && last_sector >= 0) {
      int up = (int16_t)(sector - last_sector) > 0; uint32_t e = e_in; edge[e & 7].at = t; edge[e & 7].angle = up ? sector : last_sector; edge[e & 7].hall = halls ^ last_code; e_in = e + 1;
      pos += up ? 1 : -1; if (ways ? pos > pos_far : pos < pos_far) pos_far = pos;
    }
    i32 went = pos - pos_far, spent = t - way_from; if (went < 0) went = -went;
    if ((spent >= WAY_MIN && went >= 6 * cfg.pole_pairs) || spent >= WAY_MAX) { ways++; way_from = t; pos_far = pos; }
    last_sector = sector; last_code = halls; ring[at].ia = a; ring[at].ib = i[1] - mean;
  }
  i32 s = sine(th), c = sine(th + 0x4000), id = (a * c + b * s) >> 15, iq = (b * c - a * s) >> 15;
  i32 ed = across - id, eq = target - iq;
  integ_d = clamp(integ_d + ed * cfg.ki, VMAX << 12); integ_q = clamp(integ_q + eq * cfg.ki, VMAX << 12);
  i32 vd = clamp((ed * cfg.kp + integ_d) >> 12, VMAX), vq = clamp((eq * cfg.kp + integ_q) >> 12, VMAX);
  i32 va = (vd * c - vq * s) >> 15, vb = (vd * s + vq * c) >> 15, h = (vb * 28378) >> 15, v[3] = {va, h - va / 2, -h - va / 2}, lo = v[0], hi = v[0];
  for (int p = 1; p < 3; p++) { if (v[p] < lo) lo = v[p]; if (v[p] > hi) hi = v[p]; }
  for (int p = 0; p < 3; p++) { i32 d = v[p] + 16384 - (lo + hi) / 2; duty[p] = d < 0 ? 0 : d > 32768 ? 32768 : d; }
  if (half) for (int p = 0; p < 3; p++) { i32 d = 2 * duty[p] - 16384; duty[p] = t & 1 ? 0 : d < 0 ? 0 : d > 32768 ? 32768 : d; }   // no switching one period out of two, twice the voltage in the other
  i32 dm = third(duty[0] + duty[1] + duty[2]); va = duty[0] - dm; vb = inv_sqrt3(duty[1] - duty[2]);         // what is really asked, after the limits
  if (sign) pu_v[along] += sign * (along ? va + ((ua - va) * cfg.late >> 15) : vb + ((ub - vb) * cfg.late >> 15));
  if (!still) { uint32_t at = t & (RING - 1); ring[at].va = va + ((ua - va) * cfg.late >> 15); ring[at].vb = vb + ((ub - vb) * cfg.late >> 15); }
  ua = va; ub = vb; k++; return MID_BUSY;
}
// One period: th = angle at the reading (32 bit), w = its change per period.
// off: change of the speed if Hall A or B moves by 1/6 turn.
static void add(i32 n, uint32_t th, i32 w, const i32 off[2]) {
  i32 a0 = ring[n & (RING - 1)].ia, b0 = ring[n & (RING - 1)].ib, a1 = ring[(n + 1) & (RING - 1)].ia, b1 = ring[(n + 1) & (RING - 1)].ib;
  if (n_in == 0 || n_in == BLOCK) {                                  // both ends of a line: the change of iq
    i32 iq = ((inv_sqrt3(a0 + 2 * b0)) * sine((th >> 16) + 0x4000) - a0 * sine(th >> 16)) >> 13;
    if (n_in == BLOCK) {
      sum[1] = iq - iq0; i64 *g = G;
      for (int p = 0; p < TERMS; p++) { for (int q = p; q < TERMS; q++) *g++ += (i64)sum[p] * sum[q]; B[p] += (i64)sum[p] * sum[TERMS]; }
      V2 += (i64)sum[TERMS] * sum[TERMS]; lines++; for (int p = 0; p <= TERMS; p++) sum[p] = 0;
      n_in = 0;
    }
    iq0 = iq;
  }
  i32 pa = a0 + a1, pb = b0 + b1, pc = -pa - pb;                      // twice the mean current of the period
  uint32_t m = (th + w / 2) >> 16; i32 s = sine(m), c = sine(m + 0x4000), y = inv_sqrt3(pa + 2 * pb), iq = (y * c - pa * s) >> 15;
  run_.p += run_.v + iq / 2; run_.v += iq;
  if ((pa < 0 ? -pa : pa) < 2 * SMALL || (pb < 0 ? -pb : pb) < 2 * SMALL || (pc < 0 ? -pc : pc) < 2 * SMALL) { n_in = 0; for (int p = 0; p <= TERMS; p++) sum[p] = 0; return; }
  i32 id = (pa * c + y * s) >> 15;
  sum[0] += iq; sum[2] += w >> 10; sum[3] += ((w >> 10) * id) >> 12;
  i32 da = -s >> 5, half = c * 887 >> 15, db = half - da / 2, dc = -half - da / 2;             // share of each phase in the q voltage, x1024, x3/2
  sum[4] += pa > 0 ? da : -da; sum[5] += pb > 0 ? db : -db; sum[6] += pc > 0 ? dc : -dc;
  sum[7] += off[0] >> 10; sum[8] += off[1] >> 10;
  sum[TERMS] += (ring[n & (RING - 1)].vb * c - ring[n & (RING - 1)].va * s) >> 15; n_in++;
}
void mid_poll(void) {
  while (e_in - e_out >= 2) {
    i32 from = edge[e_out & 7].at, to = edge[(e_out + 1) & 7].at, dt = to - from; int16_t step = edge[(e_out + 1) & 7].angle - edge[e_out & 7].angle;
    uint32_t th = (uint32_t)edge[e_out & 7].angle << 16; e_out++; wheel += step; if (cfg.pole_pairs && (wheel >= 65536 * cfg.pole_pairs || wheel <= -65536 * cfg.pole_pairs)) wheel -= (wheel > 0 ? 65536 : -65536) * cfg.pole_pairs;
    if (dt >= SLOW || (step < 7000 && step > -7000) || step > 15000 || step < -15000) { n_in = 0; for (int p = 0; p <= TERMS; p++) sum[p] = 0; dt_prev = 0; run_close(); continue; }
    if (run_.n && (run_.turn ^ step) < 0) run_close();
    if (run_.n == 0) { run_open(); run_point(); }
    int fresh = dt_prev == 0; i32 w = (i32)step * 65536 / dt, span = (dt + dt_prev) / 2, dw = fresh ? 0 : (w - w_prev) / span; w_prev = w; dt_prev = dt;
    i32 off[2], doff[2], size = w < 0 ? -w : w;                       // the same straight line for the effect of a badly placed Hall
    for (int p = 0; p < 2; p++) {
      i32 x = (edge[e_out & 7].hall >> p & 1) * size - (edge[(e_out - 1) & 7].hall >> p & 1) * size;
      doff[p] = fresh ? 0 : (x - off_prev[p]) / span; off_prev[p] = x; off[p] = x - doff[p] * (dt / 2);
    }
    th += w / 2; i32 now = w - dw * (dt / 2);                         // speed: straight line; angle: even steps between the two edges
    for (i32 n = from; n < to; n++) { add(n, th, now, off); th += w; now += dw; off[0] += doff[0]; off[1] += doff[1]; }
    if (cfg.pole_pairs) {                                             // force of the bump taken as constant between two edges
      uint32_t at = (uint32_t)((wheel - step / 2) / cfg.pole_pairs); double d = dt * (1 / 1024.);
      for (int a = 0; a < 2; a++) { double f = sine(at + (a ? 0 : 0x4000)) * (1 / 32768.); run_.bp[a] += (run_.bv[a] + f * d / 2) * d; run_.bv[a] += f * d; }
    }
    run_.t += dt; run_.x += (i64)run_.turn * dt + (i64)step * dt / 2; run_.turn += step; run_point();
  }
}
// Straight line y = a + b x through sums of n, x, y, x^2, x y.
static int line(const float g[5], float *a, float *b) {
  float d = g[0] * g[3] - g[1] * g[1]; if (d <= 0) return 0;
  *b = (g[0] * g[4] - g[1] * g[2]) / d; *a = (g[2] - *b * g[1]) / g[0]; return 1;
}
// Still test. Voltage = R i + loss of the switching. Half as many switchings: half the loss, same R. So 2 x (half) - (all) is R i alone,
// whatever the shape of the loss. Only at the full current: at low current the loss of one switching is not the same in both.
// Then loss = voltage - R i at each current, fitted by dead time - Q / i (at low current the phase node moves slowly).
static int still_fit(float volt, mid_result *r) {
  float i[LEVELS + 1], v[LEVELS + 1], s2[LEVELS + 1], sum[5] = {0};
  for (int l = 0; l <= LEVELS; l++) {
    i32 c = st_n[l]; if (c == 0 || st_i[l] <= 0) return 0;
    i[l] = (float)st_i[l] / (c * 80 * 512.f); v[l] = (float)st_v[l] / (c * 80) * volt;
    s2[l] = c < 2 ? 0 : (float)(st_v2[l] - st_v[l] * st_v[l] / c) * (volt / 80) * (volt / 80) / (c - 1) / c;      // variance of the mean
  }
  const float amps = 2 * i[LEVELS] - i[0];
  r->r = (2 * v[LEVELS] - v[0]) / amps; r->r_margin = 2 * __builtin_sqrtf(4 * s2[LEVELS] + s2[0]) / amps;
  for (int l = 0; l < LEVELS; l++) {
    float n = st_n[l], u = -1 / i[l], y = v[l] - r->r * i[l]; r->still[l].amps = i[l]; r->still[l].loss = y;
    sum[0] += n; sum[1] += n * u; sum[2] += n * y; sum[3] += n * u * u; sum[4] += n * u * y;
  }
  return line(sum, &r->dead, &r->q);
}
// acceleration = current x a - dry friction / inertia - speed x viscous friction / inertia - bump / inertia, electrical angle.
static void mechanics(float ts, mid_result *r) {
  run_close(); double inv[MECH][MECH], m[MECH][MECH + 1], x[MECH], k[MECH], c[MECH]; if (edges < 12 || cfg.pole_pairs == 0) return;
  for (int a = 0; a < MECH; a++) { for (int b = 0; b <= MECH; b++) m[a][b] = a <= b ? M[a][b] : M[b][a]; for (int b = 0; b < MECH; b++) inv[a][b] = a == b; }
  for (int p = 0; p < MECH; p++) {
    if (m[p][p] <= 0) return;
    for (int q = 0; q < MECH; q++) if (q != p) { double f = m[q][p] / m[p][p]; for (int b = p; b <= MECH; b++) m[q][b] -= f * m[p][b]; for (int b = 0; b < MECH; b++) inv[q][b] -= f * inv[p][b]; }
  }
  double rest = M[MECH][MECH]; for (int p = 0; p < MECH; p++) { x[p] = m[p][MECH] / m[p][p]; rest -= x[p] * M[p][MECH]; }
  if (x[0] <= 0) return;
  // current summed twice: unit 1/1024 A (two readings), 2^30 of them; time in 1024 periods; angle in turns
  const double T = 1024. * ts, pp = cfg.pole_pairs, two_pi = 6.283185307, torque = 1.5 * pp * r->flux, s2 = rest > 0 && edges > MECH ? rest / (edges - MECH) : 0;
  for (int p = 0; p < MECH; p++) {                                     // in amperes: ratio to the effect of the current; its spread
    k[p] = p ? x[p] / x[0] : 0; double v = inv[p][p] / m[p][p] + (p ? -2 * k[p] * inv[p][0] / m[p][p] + k[p] * k[p] * inv[0][0] / m[0][0] : 0);
    c[p] = v > 0 ? 8 * __builtin_sqrt(v * s2) / x[0] : 0;               // 8 instead of 2: errors of neighbouring edges look alike (set on 199 simulated motors)
  }
  const double visc = torque * pp * T / two_pi;                         // ampere per (electrical turn / T) -> N.m.s/rad
  r->inertia = torque * pp * T * T / two_pi / x[0]; r->dry = -k[1] * torque; r->viscous = -k[2] * visc;
  r->bump = __builtin_sqrt(k[3] * k[3] + k[4] * k[4]) * torque;
  const double fl = .012;                                              // error of the flux, common to the three
  r->inertia_margin = (c[0] + fl) * r->inertia; r->dry_margin = c[1] * torque + fl * r->dry; r->viscous_margin = c[2] * visc + fl * r->viscous;
}
int mid_finish(float vbus, float ts, mid_result *r) {
  float m[TERMS][TERMS + 1], volt = vbus / 32768.f; if (lines < 100 || pu_d[0] <= 0 || pu_d[1] <= 0 || !still_fit(volt, r)) return MID_FAILED;
  r->dead *= .75f / vbus * ts;
  i64 *g = G; G[TERMS] -= (i64)lines * cfg.noise * 16 * 4 / 3;           // noise of the readings taken out of the square of the current change
  float size[TERMS]; { int at = 0; for (int p = 0; p < TERMS; p++) { size[p] = G[at] > 0 ? 1.f / __builtin_sqrtf((float)G[at]) : 0; at += TERMS - p; } }
  for (int p = 0; p < TERMS; p++) { for (int q = p; q < TERMS; q++) m[p][q] = m[q][p] = (float)*g++ * size[p] * size[q]; m[p][TERMS] = (float)B[p] * size[p]; }
  for (int p = 0; p < TERMS; p++) {                                       // plain elimination
    if (m[p][p] < 1e-6f) return MID_FAILED;
    for (int q = 0; q < TERMS; q++) if (q != p) { float f = m[q][p] / m[p][p]; for (int c = p; c <= TERMS; c++) m[q][c] -= f * m[p][c]; }
  }
  float rest = (float)V2; for (int p = 0; p < TERMS; p++) rest -= m[p][TERMS] / m[p][p] * (float)B[p] * size[p];   // least squares: what is left
  r->left = rest > 0 ? __builtin_sqrtf(rest / lines) / BLOCK * volt : 0;
  // free wheel, sums over 8 periods: voltage unit; iq x2 (two readings), change of iq x4, speed in 2^-22 turn per period
  // inductances: over a pulse, voltage - R i = L x change of current; signed sums, so that noise, dead time and Hall errors go out.
  // R as the pulse sees it: dead time that grows with the current included (along: measured between the same two currents).
  float amps = cfg.level / 512.f, seen[2] = {r->r + 2 * r->q / (amps * amps),
    r->r + (r->still[0].loss - r->still[2].loss) / (r->still[0].amps - r->still[2].amps)}, l[2];
  for (int p = 0; p < 2; p++) l[p] = ((float)pu_v[p] * volt - seen[p] * (float)pu_i[p] / 1024.f) / ((float)pu_d[p] / 512.f) * ts;
  r->lq = l[0]; r->ld = l[1];
  float shift = r->dead; for (int p = 0; p < 3; p++) { r->phase[p] = m[4 + p][TERMS] / m[4 + p][4 + p] * size[4 + p] * 1024.f * 1.5f / 32768.f * ts; shift -= r->phase[p] * (p ? .25f : .5f); }
  for (int p = 0; p < 3; p++) r->phase[p] += shift;                   // differences: free wheel; level: still test, more exact (phase A counts for half there)
  float speed = m[2][TERMS] / m[2][2] * size[2], ha = m[7][TERMS] / m[7][7] * size[7] / speed * 60.f, hb = m[8][TERMS] / m[8][8] * size[8] / speed * 60.f;
  r->hall[0] = ha - (ha + hb) / 3; r->hall[1] = hb - (ha + hb) / 3; r->hall[2] = -(ha + hb) / 3;
  r->flux = m[2][TERMS] / m[2][2] * size[2] * volt * 4194304.f / 6.2831853f * ts;
  mechanics(ts, r); return MID_DONE;
}
