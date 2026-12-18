#include "plant.h"
#include <cmath>
#include <algorithm>

static const double S3 = 1.7320508075688772;

Plant::Plant(const PlantParams& p) : P(p) {
  Ts = 1.0 / P.fpwm;
  tdf = (P.td + P.tsw) / Ts;
  th = P.locked ? 0 : P.th0;
  vb = P.vbus;
  th_start = th;  // the encoder counts from the power-up position
  if (P.cog > 0 && !P.locked) {  // at rest the rotor sits in the nearest cogging detent (ncog*mech + cogph = pi)
    double k = std::round((P.ncog * th / P.pp + P.cogph - M_PI) / (2 * M_PI));
    th = (M_PI - P.cogph + 2 * M_PI * k) * P.pp / P.ncog;
  }
  seed = P.seed ? P.seed : 1;
  updateHall();
}

double Plant::gauss() {
  auto rnd = [&]() { seed = (uint32_t)((uint64_t)seed * 16807 % 2147483647); return seed / 2147483647.0; };
  double u1 = rnd() + 1e-12, u2 = rnd();
  return std::sqrt(-2 * std::log(u1)) * std::cos(2 * M_PI * u2);
}

void Plant::setDuty(double a, double b, double c) { Dp[0] = a; Dp[1] = b; Dp[2] = c; }

void Plant::phaseCurrents(double& a, double& b, double& c) const {
  double cs = std::cos(th), sn = std::sin(th);
  a = id * cs - iq * sn;
  b = -a / 2 + S3 / 2 * (id * sn + iq * cs);
  c = -a - b;
}

// Hall signals as square waves on the true electrical angle. Edges placed so that the library with the bench
// settings (HallSensor + SmoothingSensor, zero_electric_angle 2.09 = 2pi/3, Direction::CCW) sees the sector centres
// at the true angle: A high on [30, 210) deg, B on [270, 90), C on [150, 330), i.e. forward (theta rising)
// 2-6-4-5-1-3. Each bit switches with an optional hysteresis (a bit only changes once the angle is hhyst/2 past
// its nominal edge, in the direction of travel). hea/heb/hec move the rising edge of A/B/C, hda/hdb/hdc the falling
// one (duty error). hjit: each edge moves by a random offset (sd hjit); after crossing a rising edge the falling edge
// gets a new offset and vice versa (the edge just crossed keeps its own, so a new draw cannot switch the bit back).
void Plant::updateHall() {
  auto m = [](double x) { x = std::fmod(x, 360.0); return x < 0 ? x + 360 : x; };
  const double d = th * 180 / M_PI, hy = P.hhyst / 2;
  const double ph[3] = {30 + P.hoff + P.hea + hjr[0], 270 + P.hoff + P.heb + hjr[1], 150 + P.hoff + P.hec + hjr[2]};
  const double hd[3] = {P.hda, P.hdb, P.hdc};
  int code = 0;
  for (int k = 0; k < 3; k++) {
    int bit = 4 >> k, old = hall < 0 ? -1 : (hall & bit) ? 1 : 0;
    double x = m(d - ph[k]), fall = 180 + hd[k] + hjf[k] - hjr[k];
    int on = x < fall;
    if (old >= 0 && on != old && hy > 0) {  // inside the hysteresis band of an edge: keep the old level
      double dist = std::min(std::fabs(x), std::min(std::fabs(x - fall), std::fabs(x - 360)));
      if (dist < hy) on = old;
    }
    code |= on ? bit : 0;
  }
  if (hall < 0) { hall = code; return; }
  int ch = code ^ hall;
  hall = code;
  if (ch) edges.push_back({t, code});
  for (int k = 0; k < 3; k++) if (ch & (4 >> k)) {
    if (P.hjit > 0) {  // only drawn when used: same random sequence without jitter
      bool rising = ((code & (4 >> k)) != 0) == (w >= 0);  // the edge just crossed (backward: on at the falling edge)
      if (rising) hjf[k] = P.hjit * gauss(); else hjr[k] = P.hjit * gauss();
    }
    hall_edges++; if (onHall) onHall(k);
  }
}

// phases whose MOSFETs are both off (driver disabled, not the dead time): the current only flows through a body
// diode, so it decays to zero and stays there (below the back-EMF that would rectify into the bus: > V + 2 vf
// line to line, ~46 rad/s here). Without this the explicit step lets the inductance ring with the node
// capacitance and the current grows with the driver off.
// Same in the dead time without node capacitance (the diode clamps at once): a current crossing zero would switch
// the clamp from one rail to the other at each step and pump energy into the bus; it stops at zero instead (the node
// floats, as the real one does once the diode stops conducting).
void Plant::blockOff(const double* old, const int* st) {
  double nw[3];
  phaseCurrents(nw[0], nw[1], nw[2]);
  bool ch = false;
  for (int x = 0; x < 3; x++) {
    if (!(en >> x & 1) && (old[x] * nw[x] <= 0 || std::fabs(nw[x]) > std::fabs(old[x]))) { nw[x] = 0; ch = true; }
    else if ((en >> x & 1) && st[x] == 2 && P.coss <= 0 && old[x] * nw[x] <= 0 && nw[x] != 0) { nw[x] = 0; ch = true; }
  }
  if (!ch) return;
  const double al = (2 * nw[0] - nw[1] - nw[2]) / 3, be = (nw[1] - nw[2]) / S3, cs = std::cos(th), sn = std::sin(th);
  id = al * cs + be * sn; iq = -al * sn + be * cs;
}

// incremental encoder: one count per quarter line from the power-up position, one edge (A or B) per count
void Plant::updateEnc() {
  const long c = (long)std::floor((th - th_start) / P.pp * 4 * P.ppr / (2 * M_PI));
  while (enc_count != c) {
    enc_count += c > enc_count ? 1 : -1;
    const int a0 = encA();
    enc_q = (int)(((enc_count % 4) + 4) % 4);
    if (onEnc) onEnc(encA() != a0 ? 0 : 1);
  }
}

// start of a PWM period: update event (new duties), ADC sample (old model: at the top, here), switching segments
void Plant::newPeriod() {
  if (scope_on) { scope_on = false; scope_ready = true; }
  double a, b, c;
  const bool win = adcWindow();
  if (!win) {
    phaseCurrents(a, b, c);
    if (P.tset > 0) {  // the sample is taken (1 - D - tdf) Ts / 2 after the low side turned on (previous duties)
      double* ph[3] = {&a, &b, &c};
      for (int x = 0; x < 3; x++) {
        const double ton = (1 - D[x] - tdf) * Ts / 2;  // duty 0: low side on all along, settled
        *ph[x] *= D[x] <= 0 ? 1 : ton > 0 ? 1 - std::exp(-ton / P.tset) : 0;
      }
    }
  }
  for (int x = 0; x < 3; x++) { d_prev[x] = D[x]; D[x] = std::min(1.0, std::max(0.0, Dp[x])); }
  en = pend_en;
  if (!win) {
    ev_n = 0;
    nconv++;
    adc_a = (1 + P.gaina) * a + P.offa + P.noise * gauss();
    adc_b = (1 + P.gainb) * b + P.offb + P.noise * gauss();
    if (P.adc3) adc_c = c + P.noise * gauss();  // only drawn when used: same random sequence for 2 phases
  } else {  // conversions at the end of their windows, during this period (advance() stops there)
    const double sp = std::min(1.0, std::max(0.0, P.adc_sp));
    ev_n = P.adc3 ? 3 : 2; ev_i = 0;
    for (int k = 0; k < ev_n; k++) ev_t[k] = per_end + (1 - sp) * Ts / 2 + k * P.adc_tconv + P.adc_tsamp;
  }
  double t0 = per_end;
  per_end = t0 + Ts;
  std::vector<double> pts = {0, Ts};
  double hh[3], ll[3];
  for (int x = 0; x < 3; x++) {
    hh[x] = D[x] - tdf; ll[x] = D[x] + tdf;  // high side on when carrier < hh, low side on when carrier > ll
    // duty exactly 0 or 1: the compare never matches, no edge, so no dead time either: one side on all period
    if (D[x] <= 0) { hh[x] = -1; ll[x] = -1; } else if (D[x] >= 1) { hh[x] = 2; ll[x] = 2; }
    for (double v : {hh[x], ll[x]}) if (v > 0 && v < 1) { pts.push_back((1 - v) * Ts / 2); pts.push_back((1 + v) * Ts / 2); }
  }
  std::sort(pts.begin(), pts.end());
  segs.clear(); si = 0;
  for (size_t i = 0; i + 1 < pts.size(); i++) {
    double s0 = pts[i], s1 = pts[i + 1];
    if (s1 - s0 < 1e-12) continue;
    double tm = (s0 + s1) / 2, cm = tm < Ts / 2 ? 1 - 2 * tm / Ts : 2 * tm / Ts - 1;
    Seg g{t0 + s0, t0 + s1, {0, 0, 0}};
    for (int x = 0; x < 3; x++) g.st[x] = !(en >> x & 1) ? 2 : cm < hh[x] ? 1 : cm > ll[x] ? 0 : 2;
    segs.push_back(g);
  }
  if (scope_req) {
    scope_req = false; scope_on = true; scope_ready = false; scope.clear();
    for (int x = 0; x < 3; x++) scope_D[x] = D[x];
    scope_Ts = Ts; scope_tdf = tdf; scope_vb = vb; scope_en = en;
    if (!win) { scope_nadc = 1; scope_adc[0] = 0; }  // one sample of all phases at the period start
    else { scope_nadc = ev_n; for (int k = 0; k < ev_n; k++) scope_adc[k] = ev_t[k] - t0; }
  }
}
void Plant::scopePush(const double* ii, const int* st) {
  ScopePt q;
  q.t = (float)(t - (per_end - Ts));
  for (int x = 0; x < 3; x++) { q.v[x] = (float)vn[x]; q.i[x] = (float)ii[x]; q.st[x] = (int8_t)st[x]; }
  scope.push_back(q);
}

void Plant::sub(double h, const int* st) {
  double cs = std::cos(th), sn = std::sin(th), ii[3], vv[3];
  phaseCurrents(ii[0], ii[1], ii[2]);
  if (scope_on && scope.empty()) scopePush(ii, st);
  if (P.cbus <= 0) vb = P.vbus;
  const double V = vb, Cn = P.coss;
  double ibus = 0;  // inverter input current: phases tied to the + rail (high side on or upper diode)
  for (int x = 0; x < 3; x++) {
    if (st[x] == 1) {  // hard turn-on: the bus charges the node capacitance to V (half of that energy is lost)
      if (Cn > 0 && vn[x] < V) ibus += Cn * (V - vn[x]) / h;
      vv[x] = V - ii[x] * P.rds; vn[x] = V; ibus += ii[x];
    }
    else if (st[x] == 0) { vv[x] = -ii[x] * P.rds; vn[x] = 0; }
    else {  // both off: the current charges the node capacitance until a body diode clamps it
      double v0 = vn[x];
      if (Cn <= 0) { vv[x] = vn[x] = ii[x] > 0 ? -P.vf : ii[x] < 0 ? V + P.vf : v0; if (ii[x] < 0) ibus += ii[x]; }
      else {
        double sl = -ii[x] / Cn;
        if (sl == 0) vv[x] = v0;
        else {
          double vc = sl < 0 ? -P.vf : V + P.vf, tr = (vc - v0) / sl;  // clamp voltage
          if (tr <= 0) { vv[x] = vn[x] = vc; if (sl > 0) ibus += ii[x]; }
          else if (tr >= h) { vv[x] = v0 + sl * h / 2; vn[x] = v0 + sl * h; }
          else { vv[x] = ((v0 + vc) / 2 * tr + vc * (h - tr)) / h; vn[x] = vc; if (sl > 0) ibus += ii[x] * (h - tr) / h; }
        }
      }
    }
  }
  double al = (2 * vv[0] - vv[1] - vv[2]) / 3, be = (vv[1] - vv[2]) / S3;
  double vd = al * cs + be * sn, vq = -al * sn + be * cs;
  double psi = 1 / (P.kv * S3 * 0.104719755) / P.pp, we = w * P.pp;
  double Ld = P.Ld, Lq = P.Lq;
  if (P.lsat > 0 && P.lsat < 1) {
    const double x = (id * id + iq * iq) / (P.isat * P.isat), f = 1 / (1 + x * P.lsat / (1 - P.lsat));
    Ld *= f; Lq *= f;
  }
  // back-EMF per unit of we*psi in d/q (fundamental: 0, 1); harmonics 5, 7 in the phases
  double gd = 0, gq = 1;
  if (P.h5 != 0 || P.h7 != 0) {
    double g[3];
    for (int x = 0; x < 3; x++) { const double a = th - x * 2 * M_PI / 3; g[x] = -(std::sin(a) + P.h5 * std::sin(5 * a) + P.h7 * std::sin(7 * a)); }
    const double ga = (2 * g[0] - g[1] - g[2]) / 3, gb = (g[1] - g[2]) / S3;
    gd = ga * cs + gb * sn; gq = -ga * sn + gb * cs;
  }
  double did = (vd - P.R * id + we * Lq * iq - we * psi * gd) / Ld, diq = (vq - P.R * iq - we * Ld * id - we * psi * gq) / Lq;
  te = 1.5 * P.pp * (psi * (gd * id + gq * iq) + (Ld - Lq) * id * iq);
  double dw = 0;
  if (!P.locked) {
    double tl = t >= P.tload ? P.tl : 0, fr = P.tc + (P.brake ? tl : 0), net = te - (P.brake ? 0 : tl) - P.B * w + (P.cog != 0 ? P.cog * std::sin(P.ncog * th / P.pp + P.cogph) : 0);
    if (P.ts > P.tc) { const double x = P.vs > 0 ? w / P.vs : 1e9; fr += (P.ts - P.tc) * std::exp(-x * x); }
    if (std::fabs(w) < 1e-4) { if (std::fabs(net) <= fr) { dw = 0; w = 0; } else dw = (net - fr * (net > 0 ? 1 : -1)) / P.J; }
    else { dw = (net - fr * (w > 0 ? 1 : -1)) / P.J; if ((w + dw * h) * w < 0) { w = 0; dw = 0; } }
  }
  iq_acc += iq * h; i2_acc += (id * id + iq * iq) * h;
  busStep(h, ibus);
  id += did * h; iq += diq * h; th += we * h; w += dw * h; t += h;
  if (scope_on) scopePush(ii, st);
  if (en != 7 || (Cn <= 0 && (st[0] == 2 || st[1] == 2 || st[2] == 2))) blockOff(ii, st);
  updateHall();
  if (P.ppr > 0) updateEnc();
  if (P.rec_dt > 0) while (t >= rec_next) {
    double a, b, c; phaseCurrents(a, b, c);
    rec.push_back({(float)t, (float)a, (float)b, (float)c, (float)id, (float)iq, (float)w, (float)th, (float)te});
    rec_next += P.rec_dt;
  }
}

// bus capacitor: C dvb/dt = isup - ibus, isup = (vbus - vb) / rsup (implicit: rsup * cbus can be shorter than h),
// clamped to [-isink, isrc]
void Plant::busStep(double h, double ibus) {
  if (P.cbus <= 0) { isup = ibus; vb = P.vbus; }
  else {
    const double rs = std::max(P.rsup, 1e-4), k = h / P.cbus;
    double vn = (vb + k * (P.vbus / rs - ibus)) / (1 + k / rs), is = (P.vbus - vn) / rs;
    if (P.isrc > 0 && is > P.isrc) is = P.isrc;
    else if (is < -P.isink) is = -P.isink;
    else { vb = std::max(0.0, vn); isup = is; isup_acc += is * h; return; }
    vb = std::max(0.0, vb + k * (is - ibus));
    isup = is;
  }
  isup_acc += isup * h;
}

void Plant::advance(double dt) {
  const double target = t + dt, hmax = Ts / 48;
  while (target - t > 1e-12) {
    if (t >= per_end - 1e-12) { t = per_end; newPeriod(); }
    while (si < segs.size() && segs[si].b <= t + 1e-12) si++;
    if (si >= segs.size()) { t = per_end; continue; }
    const Seg& g = segs[si];
    bool dead = g.st[0] == 2 || g.st[1] == 2 || g.st[2] == 2;
    double hm = dead ? std::min(hmax, (g.b - g.a) / 6) : hmax;
    double h = std::min({hm, g.b - t, target - t});
    if (ev_i < ev_n) h = std::min(h, std::max(0.0, ev_t[ev_i] - t));
    if (h <= 1e-13 && ev_i < ev_n && ev_t[ev_i] - t <= 1e-12) { adcSample(ev_i++); continue; }
    if (h <= 0) { t = g.b; continue; }
    sub(h, g.st);
    while (ev_i < ev_n && ev_t[ev_i] - t <= 1e-12) adcSample(ev_i++);
  }
}

// conversion k (phase a, b, c) ends now: value held by the sample-and-hold over [now - tsamp, now]
void Plant::adcSample(int k) {
  nconv++;
  double ii[3];
  phaseCurrents(ii[0], ii[1], ii[2]);
  const double now = t, t0 = per_end - Ts;
  double v;
  if (!(en >> k & 1)) v = 0;  // phase off (driver disabled): no current (simfw adds the low side off shift)
  else {
    // edges as the timer makes them (the switching segments centre the dead time on the duty edge, right for the
    // volt-seconds only): the low side gate turns off at the compare (duty) edge, the high side one dead time later;
    // the low side turned on one dead time after the compare edge of the previous period
    const double dead = tdf * Ts;
    // duty 0: the low side stays on (no compare edge); previous duty 0: it was already on
    const double off0 = D[k] <= 0 ? 1e30 : t0 + (1 - D[k]) * Ts / 2, hon = off0 + dead;
    const double lon = d_prev[k] <= 0 ? -1e30 : t0 - (1 - d_prev[k]) * Ts / 2 + dead;
    const double ws = now - P.adc_tsamp;
    // valid input: the phase current with the settling and the switching transient since the low side turn-on
    const double ton = std::max(0.0, std::min(now, off0) - lon);
    const double gain = k == 0 ? 1 + P.gaina : k == 1 ? 1 + P.gainb : 1, ofs = k == 0 ? P.offa : k == 1 ? P.offb : 0;
    double vv = ii[k] * gain * (P.tset > 0 ? 1 - std::exp(-ton / P.tset) : 1) + ofs;
    if (P.adc_ring != 0) vv += P.adc_ring * std::exp(-ton / P.adc_ring_t);
    // node after the low side turn-off: body diode of the low side while i > 0 in the dead time (node below ground,
    // reads +rail), else the high side or its diode (node at the bus, reads -rail)
    const bool lowon = D[k] < 1;
    const double d_off = !lowon ? P.adc_tsamp : std::max(0.0, std::min(now - off0, now - ws));
    const double d_on = std::max(0.0, P.adc_tsamp - d_off);
    const double rail = (ii[k] > 0 && now < hon) ? P.adc_rail : -P.adc_rail;
    const bool full_off = !lowon || (P.adc_tsamp <= 0 && now >= off0);
    if (P.adc_tau > 0) {
      double x = adc_hold;
      x = vv + (x - vv) * std::exp(-d_on / P.adc_tau);
      if (d_off > 0) x = rail + (x - rail) * std::exp(-d_off / P.adc_tau);
      v = x;
    } else v = (d_off > 0 || full_off) ? rail : vv;
  }
  adc_hold = v;
  v += P.noise * gauss();
  if (k == 0) adc_a = v; else if (k == 1) adc_b = v; else adc_c = v;
}
