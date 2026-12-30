#include "angle_id.h"
#include "motor_id.h"       // mid_sine
#define RISE 3200           // the current rises, 0.2 s
// the rest goes with the time of a turn, chosen for the motor (angle_turn)
#define RUN (cfg.turn * 5 / 16)      // speed from 0 to full, 0.15 s
#define CALM (cfg.turn < 32768 ? cfg.turn * 5 / 16 : 10240)     // the lag settles, 0.15 s
#define CALM2 (2 * CALM)     // at half the current, slower
#define DAMP (cfg.turn < 16384 ? cfg.turn >> 10 : 16)        // nothing brakes a rotor that swings around the vector: the vector moves against the swing (8 x 1 ms ahead of it)
#define SPARSE ANGLE_WAVES          // one wave per period, in turn
#define TRIES 3             // turns forward to find the pole pairs
typedef int32_t i32; typedef int64_t i64;
enum { UP, START, FORWARD, STOP, BACK, END };
static angle_config cfg;
static i32 state, t, step, speed, low, integ_d, integ_q, travel, base, bad, blind, tries, poles, dir, e0, slow, lead, widest; static uint32_t last, skew;
static i64 total;                                                  // angle of the vector / pole pairs, 2^32 per turn of the rotor
static struct { i64 sum, c[ANGLE_WAVES], s[ANGLE_WAVES]; } acc[2];
static i32 clamp(i32 x, i32 m) { return x > m ? m : x < -m ? -m : x; }

static void clear(int w) { acc[w].sum = 0; for (int h = 0; h < ANGLE_WAVES; h++) acc[w].c[h] = acc[w].s[h] = 0; }
void angle_start(const angle_config *c) {
  cfg = *c; if (cfg.turn < 1024) cfg.turn = 8192;
  cfg.turn &= -SPARSE; step = (i32)(0x100000000ll / cfg.turn);
  for (int h = 0; h < ANGLE_WAVES; h++) if (cfg.order[h] <= 0) cfg.order[h] = h + 1;
  state = UP; t = speed = low = integ_d = integ_q = travel = base = bad = blind = tries = e0 = slow = lead = dir = widest = 0; skew = 0xEAAAAAAAu;   // at -30 degrees the current goes through A and B: a dead sensor shows while the current is small
  total = 0;
  poles = cfg.pole_pairs > 0 ? cfg.pole_pairs : 7; clear(0); clear(1);
}
int angle_period(const i32 i[3], uint32_t raw, i32 duty[3]) {
  duty[0] = duty[1] = duty[2] = 0;
  for (int p = 0; p < 3; p++) if (i[p] > cfg.trip || i[p] < -cfg.trip) return ANGLE_TRIP;
  if (state == END) return bad ? ANGLE_FAILED : ANGLE_DONE;
  if (state == UP && t == 0) travel = last = raw;
  if (!dir && state != UP) { i32 j = (int16_t)(raw - last); if (j < 0) j = -j; if (j > widest) widest = j; }   // Halls: steps too large to see a swing, no damping
  travel += (int16_t)(raw - last); last = raw;                       // sensor, all turns counted
  i32 level = cfg.level, went = (i32)(total >> 16), e = dir * travel - went - e0; 
  if (state == UP) {
    level = level * (t >> 4) / (RISE / 16);
    if (++t == RISE) { state = START; t = 0; base = travel; }
  } else if (state == START || state == STOP) {                        // smooth change of speed, 3 x^2 - 2 x^3; the current goes down to half with it
    i32 whole = state == START ? RUN : 2 * RUN, x = t < whole ? (t << 12) / whole : 4096, y = (x * x >> 12) * (3 * 4096 - 2 * x) >> 12;
    if (state == START) speed = y; else { speed = 4096 - 2 * y; low = y; }
    // the rotor starts up to half an electrical turn away and can jump to the vector either way: direction told after 3/4 of a turn
    if (dir == 0) { if (t > whole) t = whole; if (went * poles > 49152) { dir = travel < base ? -1 : 1; e0 = dir * travel - went; e = slow = 0; } }
    if (++t == whole + (state == START ? CALM : CALM2)) {
      state = state == START ? FORWARD : BACK; t = 0;
    }
  } else {                                                           // one whole turn
    int w = state == BACK, h = t & (SPARSE - 1); i32 y = e * poles - lead; uint32_t at = (uint32_t)went * cfg.order[h];
    if (t == 0) base = e;
    acc[w].sum += y; acc[w].c[h] += (i64)y * mid_sine(at + 0x4000); acc[w].s[h] += (i64)y * mid_sine(at);   // against the vector really applied
    if (++t == cfg.turn) {
      i32 gone = 65536 + (w ? base - e : e - base), gap = gone < 65536 ? 65536 - gone : gone - 65536;      // travel of the sensor for one turn asked
      t = 0; state = w ? END : STOP;
      if (gap > 65536 / (widest * poles < 8000 ? 4 : 2) / poles) {                                 // not one turn: other pole pairs, or a rotor that slips
        i32 p = gone > 1024 ? (65536 * poles + gone / 2) / gone : 0;
        if (w || cfg.pole_pairs > 0 || ++tries >= TRIES || p < 1 || p > 63) { bad = 1; state = END; }
        else {                                                       // again at the same speed of the rotor; the vector does not jump
          skew += (uint32_t)total * (uint32_t)(poles - p); poles = p; clear(0); state = START; t = RUN;
        }
      }
    }
  }
  if (dir && widest * poles < 8000) { lead = clamp(-DAMP * poles * (e - (slow >> 8)), 65536 / 6); slow += (e << 4) - (slow >> 4); }
  total += (i64)step * speed >> 12;
  uint32_t th = ((uint32_t)total * (uint32_t)poles + skew + ((uint32_t)lead << 16)) >> 16;
  level -= (level >> 1) * low >> 12;
  i32 a = (2 * i[0] - i[1] - i[2]) / 3, b = (i[1] - i[2]) * 9459 >> 14, s = mid_sine(th), c = mid_sine(th + 0x4000);
  i32 ed = level - ((a * c + b * s) >> 15), eq = (a * s - b * c) >> 15, m = cfg.volt_max + ((speed < 0 ? -speed : speed) * cfg.volt_speed >> 12);
  if (state == UP) m = (m >> 1) + (m >> 1) * (t >> 4) / (RISE / 16);
  integ_d = clamp(integ_d + ed * cfg.ki, m << 12); integ_q = clamp(integ_q + eq * cfg.ki, m << 12);
  i32 vd = clamp((ed * cfg.kp + integ_d) >> 12, m), vq = clamp((eq * cfg.kp + integ_q) >> 12, m);
  i32 off = (ed < 0 ? -ed : ed) + (eq < 0 ? -eq : eq);                // the current asked does not come: dead sensor, open phase
  blind = off * 8 > level * 5 && level > cfg.level >> 3 ? blind + 1 : 0; if (blind > (state == UP ? 48 : 160)) return ANGLE_BLIND;   // 3 ms, then 10
  i32 va = (vd * c - vq * s) >> 15, h = ((vd * s + vq * c) >> 15) * 28378 >> 15, v[3] = {va, h - va / 2, -h - va / 2}, lo = v[0], hi = v[0];
  for (int p = 1; p < 3; p++) { if (v[p] < lo) lo = v[p]; if (v[p] > hi) hi = v[p]; }
  for (int p = 0; p < 3; p++) duty[p] = clamp(v[p] - (lo + hi) / 2, 16384) + 16384;
  return ANGLE_BUSY;
}
// Dry friction F, bump L (parts of the torque of the full current). Forward: reading = error - asin(F) + L; back: error + asin(2F) + 2L (in electrical angle).
static float arcsine(float x) { float y = x; for (int n = 0; n < 6; n++) { float a = y * (1 - y * y / 6 * (1 - y * y / 20)), c = 1 - y * y / 2 * (1 - y * y / 12); y -= (a - x) / c; } return y; }
static float arctangent(float y, float x) {                            // 0.01 rad
  float a = y < 0 ? -y : y, b = x < 0 ? -x : x, q = a > b ? b / a : a > 0 || b > 0 ? a / b : 0, z = q * (1.0584f - .273f * q);
  if (a > b) z = 1.5707963f - z;
  if (x < 0) z = 3.1415927f - z;
  return y < 0 ? -z : z;
}
int angle_finish(angle_result *r) {
  if (state != END || bad) return ANGLE_FAILED;
  const float unit = 65536 / 6.2831853f, n = cfg.turn; float ends = (float)(acc[1].sum - acc[0].sum) / n / unit, f = ends / 3;
  for (int k = 0; k < 8; k++) f -= (arcsine(f) + arcsine(2 * f > .95f ? .95f : 2 * f) - ends) / 3.3f;
  if (f > .35f || f < -.05f) return ANGLE_FAILED;
  float d1 = arcsine(f), g1 = 1 / __builtin_sqrtf(1 - f * f), g2 = 2 / __builtin_sqrtf(1 - 4 * f * f), worst = 0;   // the vector holds less when it already leads
  float o = ((float)acc[0].sum / n + d1 * unit) / poles + e0;           // dir x reading - angle of the vector / pole pairs
  i32 off = (i32)(o < 0 ? o - .5f : o + .5f);
  r->direction = dir; r->pole_pairs = poles; r->friction = f;
  // the vector itself was at (angle / pole pairs + skew / pole pairs)
  i32 more = (i32)(skew >> 16) / poles; r->zero = (uint32_t)(off - more) & 0xffff;
  const float scale = 2.f * SPARSE / n / 32767.f / poles; float wc[ANGLE_WAVES], ws[ANGLE_WAVES];
  for (int h = 0; h < ANGLE_WAVES; h++) {
    float c1 = acc[0].c[h] * scale, s1 = acc[0].s[h] * scale, c2 = acc[1].c[h] * scale, s2 = acc[1].s[h] * scale;
    // the waves follow the rotor, not the vector: turned by the lag, one way then the other
    const int m = cfg.order[h]; float w1 = m * d1 / poles, w2 = -m * arcsine(2 * f) / poles, x1 = c1, x2 = c2; float k1 = mid_sine((i32)(w1 * unit) + 0x4000) / 32767.f, z1 = mid_sine((i32)(w1 * unit)) / 32767.f, k2 = mid_sine((i32)(w2 * unit) + 0x4000) / 32767.f, z2 = mid_sine((i32)(w2 * unit)) / 32767.f;
    c1 = x1 * k1 + s1 * z1; s1 = s1 * k1 - x1 * z1; c2 = x2 * k2 + s2 * z2; s2 = s2 * k2 - x2 * z2;
    float c = (g2 * c1 - g1 * c2) / (g2 - g1), s = (g2 * s1 - g1 * s2) / (g2 - g1), lc = (c2 - c1) / (g2 - g1), ls = (s2 - s1) / (g2 - g1);
    r->bump[h] = __builtin_sqrtf(lc * lc + ls * ls) * poles / unit;
    // waves of the angle of the vector -> of the angle of the rotor from phase A
    uint32_t turn = (uint32_t)more * m; float x = mid_sine(turn + 0x4000) / 32767.f, y = mid_sine(turn) / 32767.f;
    wc[h] = c * x - s * y; ws[h] = s * x + c * y; r->order[h] = m; r->bump_at[h] = arctangent(ls * x + lc * y, lc * x - ls * y);
    r->c[h] = (i32)(wc[h] * 16); r->s[h] = (i32)(ws[h] * 16);
  }
  for (uint32_t a = 0; a < 64; a++) {
    float y = 0; for (int h = 0; h < ANGLE_WAVES; h++) y += (wc[h] * mid_sine((a << 10) * cfg.order[h] + 0x4000) + ws[h] * mid_sine((a << 10) * cfg.order[h])) / 32767.f;
    if (y < 0) y = -y;
    if (y > worst) worst = y;
  }
  r->peak = worst * 360 / 65536; return ANGLE_DONE;
}
int32_t angle_turn(float ts, float amps, int pole_pairs, float flux, float inertia) {
  float w = __builtin_sqrtf(1.5f * pole_pairs * pole_pairs * flux * amps / inertia), n = 44 / w / ts;     // the rotor swings around the vector at w; a turn: 7 swings
  i32 most = 2 / ts, least = .25f / ts; return n > most ? most : n < least ? least : (i32)n;
}
static i32 wave(const angle_result *r, uint32_t at) {
  i32 y = 0; for (int h = 0; h < ANGLE_WAVES; h++) y += (r->c[h] * (mid_sine(at * r->order[h] + 0x4000) >> 3) + r->s[h] * (mid_sine(at * r->order[h]) >> 3)) >> 12;
  return y >> 4;
}
uint32_t angle_true(const angle_result *r, uint32_t raw) {
  uint32_t x = r->direction * (i32)raw - (i32)r->zero; return (x - wave(r, x - wave(r, x))) & 0xffff;
}
uint32_t angle_halls(const angle_result *r, uint32_t raw) {
  uint32_t e = angle_true(r, raw) * r->pole_pairs; return (~e >> 15 & 1) | (~(e - 21845) >> 15 & 1) << 1 | (~(e - 43691) >> 15 & 1) << 2;
}
