#include "leg_id.h"
#define SETTLE 6400         // the wheel turns to the new direction and stops swinging, 0.4 s
#define FIRST 3200          // before: 60 degrees before the first direction, 0.2 s, else a wheel just opposite to it can stay there and jump later
#define DEAF 4              // periods without current loop after a leg is closed again
#define STEP 160            // one current; its second half is measured
#define STEPS 16            // steps per direction
#define VECTORS 6           // each 60 degrees after the last: A to B, A to C, B to C, B to A, C to A, C to B
#define VMAX 8000           // a quarter of the bus voltage per phase
enum { FULL, HALF, LOW, KINDS };   // full current; full current, switching one period out of two; half of the current
typedef int32_t i32; typedef int64_t i64;
static const uint8_t from[VECTORS] = {0, 0, 1, 1, 2, 2}, to[VECTORS] = {1, 2, 2, 0, 0, 1};
static leg_config cfg;
static i32 k, integ, step_v;
static struct { i64 v, i[2]; i32 n, lo, hi; } acc[VECTORS][KINDS];         // sums: voltage per phase, reading of the phase it enters, of the one it leaves; smallest and largest step

void leg_start(const leg_config *c) {
  cfg = *c; k = -FIRST; integ = step_v = 0;
  for (int a = 0; a < VECTORS; a++) for (int b = 0; b < KINDS; b++) acc[a][b].v = acc[a][b].i[0] = acc[a][b].i[1] = acc[a][b].n = 0, acc[a][b].lo = 0x7fffffff, acc[a][b].hi = -0x7fffffff;
}
int leg_period(const i32 i[3], i32 duty[3], int *open) {
  static const uint8_t order[4] = {FULL, HALF, LOW, HALF};
  duty[0] = duty[1] = duty[2] = 0; *open = 0;
  int s = k < 0 ? VECTORS - 1 : k / (SETTLE + STEPS * STEP); i32 t = k < 0 ? -1 : k % (SETTLE + STEPS * STEP) - SETTLE; if (s >= VECTORS) return LEG_DONE;
  int p = from[s], n = to[s], fresh = t < DEAF - SETTLE && k >= 0;
  if (k < DEAF - FIRST) fresh = 1;
  // the node of an open leg floats: its sensor reads anything, up to full scale (seen on the circuit, not on the motor model)
  if (!fresh) for (int x = 0; x < 3; x++) if (x != 3 - p - n && (cfg.sensed >> x & 1) && (i[x] > cfg.trip || i[x] < -cfg.trip)) return LEG_TRIP;
  int sp = cfg.sensed >> p & 1, sn = cfg.sensed >> n & 1, kind = t < 0 ? FULL : order[t / STEP & 3];
  if (!sp && !sn) return LEG_FAILED;
  if (t == -SETTLE || k == -FIRST) integ = 0;
  i32 now = fresh ? 0 : sp && sn ? (i[p] - i[n]) / 2 : sp ? i[p] : -i[n], e = (kind == LOW ? cfg.level / 2 : cfg.level) - now;
  if (fresh) e = 0;
  integ += e * cfg.ki; if (integ > VMAX << 12) integ = VMAX << 12; if (integ < -(VMAX << 12)) integ = -(VMAX << 12);
  i32 v = (e * cfg.kp + integ) >> 12; v = v > VMAX ? VMAX : v < -VMAX ? -VMAX : v;
  if (kind == HALF) { if (!(t & 1)) { duty[p] = 16384 + 2 * v; duty[n] = 16384 - 2 * v; } else v = 0; }   // one period out of two: both low sides on, no switching
  else { duty[p] = 16384 + v; duty[n] = 16384 - v; }
  if (t >= 0 && t % STEP >= STEP / 2) {
    i32 x = kind == HALF ? 2 * v : v; acc[s][kind].v += x; step_v += x; acc[s][kind].i[0] += i[p]; acc[s][kind].i[1] -= i[n]; acc[s][kind].n++;
    if (t % STEP == STEP - 1) { if (step_v < acc[s][kind].lo) acc[s][kind].lo = step_v; if (step_v > acc[s][kind].hi) acc[s][kind].hi = step_v; step_v = 0; }
  }
  *open = 3 - p - n; k++; return LEG_BUSY;
}
// x + y, y + z, z + x of the pairs AB, BC, CA -> value of each phase
static void split(const float pair[3], float out[3]) {
  out[0] = (pair[0] + pair[2] - pair[1]) / 2; out[1] = (pair[0] + pair[1] - pair[2]) / 2; out[2] = (pair[1] + pair[2] - pair[0]) / 2;
}
int leg_finish(float vbus, float ts, leg_result *r) {
  static const uint8_t ways[3][2] = {{0, 3}, {2, 5}, {4, 1}};        // vectors of the pairs AB, BC, CA, one per direction
  float v[3][KINDS], i[3][KINDS][2], shift[3], ratio[3] = {1, 1, 1};   // both directions together: the zero errors of the sensors go out
  for (int p = 0; p < 3; p++) {
    for (int c = 0; c < KINDS; c++) {
      float a = 0, b[2] = {0, 0}, d = 0;
      for (int w = 0; w < 2; w++) {
        int s = ways[p][w]; if (!acc[s][c].n) return LEG_FAILED; float n = acc[s][c].n, x = (float)acc[s][c].v / n / 32768.f;
        a += x / 2; d += w ? -x : x; b[w] += (float)acc[s][c].i[0] / n / 1024.f; b[!w] += (float)acc[s][c].i[1] / n / 1024.f;
      }
      v[p][c] = 2 * a; i[p][c][0] = b[0]; i[p][c][1] = b[1]; if (c == FULL) shift[p] = d;   // voltage between the two phases / bus voltage
    }
    int q = (p + 1) % 3; if ((cfg.sensed >> p & 1) && (cfg.sensed >> q & 1)) {
      if (i[p][FULL][0] <= 0 || i[p][FULL][1] <= 0) return LEG_FAILED;
      ratio[p] = (i[p][FULL][0] + i[p][HALF][0]) / (i[p][FULL][1] + i[p][HALF][1]);     // gain of phase p / gain of the next one
    }
  }
  // gains: three sensors, least squares on the three ratios (small differences)
  if (cfg.sensed == 7) {
    float loop = ratio[0] * ratio[1] * ratio[2] - 1; r->closure[1] = loop;
    for (int p = 0; p < 3; p++) ratio[p] /= 1 + loop / 3;
    r->gain[0] = 1; r->gain[1] = 1 / ratio[0]; r->gain[2] = ratio[2];
  } else {
    int a = cfg.sensed == 6 ? 1 : cfg.sensed == 5 ? 2 : 0, b = (a + 1) % 3; r->closure[1] = 0;
    r->gain[0] = r->gain[1] = r->gain[2] = 0; r->gain[a] = 1; r->gain[b] = 1 / ratio[a];
  }
  float mean = 0; int n = 0; for (int p = 0; p < 3; p++) if (cfg.sensed >> p & 1) { mean += r->gain[p]; n++; }
  for (int p = 0; p < 3; p++) r->gain[p] *= n / mean;
  // each pair: 2 x (half the switchings) - (all) = R i alone, see motor_id.c
  float rr[3], full[3], low[3];
  for (int p = 0; p < 3; p++) {
    int q = (p + 1) % 3; float amps[KINDS];
    for (int c = 0; c < KINDS; c++) {
      float s = 0; int m = 0;
      if (r->gain[p] > 0) { s += i[p][c][0] / r->gain[p]; m++; }
      if (r->gain[q] > 0) { s += i[p][c][1] / r->gain[q]; m++; }
      amps[c] = s / m;
    }
    rr[p] = (2 * v[p][HALF] - v[p][FULL]) / (2 * amps[HALF] - amps[FULL]);
    full[p] = v[p][FULL] - rr[p] * amps[FULL]; low[p] = v[p][LOW] - rr[p] * amps[LOW];
  }
  i32 worst = 0; for (int s = 0; s < VECTORS; s++) for (int c = 0; c < KINDS; c++) if (acc[s][c].hi - acc[s][c].lo > worst) worst = acc[s][c].hi - acc[s][c].lo;
  r->scatter = 2.f * worst / (STEP / 2) / 32768.f * ts;
  split(rr, r->r); split(full, r->dead); split(low, r->dead_low);
  float sum = shift[0] + shift[1] + shift[2]; r->closure[0] = sum * ts;
  for (int p = 0; p < 3; p++) shift[p] -= sum / 3;
  r->shift[0] = (shift[0] - shift[2]) / 3; r->shift[1] = (shift[1] - shift[0]) / 3; r->shift[2] = (shift[2] - shift[1]) / 3;
  for (int p = 0; p < 3; p++) { r->r[p] *= vbus; r->dead[p] *= ts; r->dead_low[p] *= ts; r->shift[p] *= ts; }
  return LEG_DONE;
}
