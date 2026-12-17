// Model of a 6PWM power stage + hoverboard motor. Defaults: GD32F130 split board, calibrated on the bench log of
// 2026-11-18 (docs/test-log.md); other boards set their own values (benchfw: board profiles). Units: SI.
#pragma once
#include <vector>
#include <cstdint>

struct PlantParams {
  double vbus = 25.8;        // supply voltage (the firmware assumes SUPPLY_VOLTAGE 26)
  // bus: capacitor cbus fed by the supply through rsup; the supply sources up to isrc (0: no limit) and absorbs at
  // most isink (a lab supply absorbs ~nothing: braking energy charges the capacitor). cbus = 0: ideal bus at vbus
  double cbus = 0, rsup = 0.1, isink = 0, isrc = 0;
  double fpwm = 16000;       // center-aligned PWM
  double td = 0.83e-6;       // dead time (DEAD_ZONE, 60 cycles)
  double tsw = 0.75e-6;      // turn-on minus turn-off delay, adds to the dead time (fitted)
  double vf = 0.8;           // body diode drop
  double rds = 0.005;        // MOSFET on resistance
  double coss = 5e-9;        // phase node capacitance, sets the commutation time during the dead time (fitted)
  double R = 0.48;           // real phase resistance incl. wiring (fitted, calibration gives ~0.50)
  double Ld = 0.36858e-3, Lq = 0.36858e-3;
  // magnetic saturation: both inductances drop by the fraction lsat at the current isat [A] (L / (1 + x lsat /
  // (1 - lsat)), x = (|i| / isat)^2: smooth, keeps falling above isat), lsat = 0: linear
  double lsat = 0, isat = 10;
  // back-EMF harmonics 5 and 7 (fractions of the fundamental, phase back-EMF sin + h5 sin 5x + h7 sin 7x): a 6th
  // harmonic ripple of the d/q back-EMF and of the torque at constant current
  double h5 = 0, h7 = 0;
  double kv = 17;            // rpm/V (SimpleFOC convention, back-EMF ~0.324 V per rad/s)
  int pp = 15;
  double J = 0.01, B = 0.002, tc = 0.05;  // wheel inertia, viscous and dry friction (estimates)
  double ts = 0, vs = 0.05;  // static friction (breakaway torque, 0: = tc) and Stribeck velocity [rad/s]: the dry
                             // friction falls from ts at rest to tc in motion, tc + (ts - tc) exp(-(w / vs)^2)
  // cogging: torque cog * sin(ncog * mechanical angle + cogph) [Nm], zero mean, holds the rotor at rest up to its
  // amplitude (on top of the dry friction). ncog = LCM(slots, poles) per turn: 270 for 27 slots / 30 poles
  double cog = 0, ncog = 270, cogph = 0;
  double tl = 0, tload = 0;  // load torque [Nm] from time tload [s]
  bool brake = true;         // load opposes the motion (true) or constant torque (false)
  bool locked = false;       // rotor held (calibration, static vector)
  double th0 = 20.0 * 3.14159265358979 / 180;  // initial electrical angle
  // current sense errors left after the start-up offset calibration (R_ds_on sensing drifts with temperature and
  // switching): offset [A] and relative gain error of the two measured phases
  double offa = 0, offb = 0, gaina = 0, gainb = 0;  // (3rd phase, when measured: no error)
  double noise = 0.20;       // current sense noise sigma [A] (R_ds_on sensing, fitted: benchfw/noise_check.py)
  // current sense settling: the reading of a phase starts from 0 when its low side turns on and settles with this
  // time constant [s]; sampled in the middle of the low side window, so a short window (high duty) reads low
  // (0: ideal sense)
  double tset = 0;
  // ADC sampling instant and window (all 0 / sp 1: one ideal sample at the top of the carrier, the old model).
  // sp: trigger as the driver's sampling_point (fraction of the period, timer counting down: (1 - sp) Ts / 2 after
  // the top); conversion k (a, b, c) samples during [trigger + k tconv, + tsamp] and holds the value at its end.
  // Effective values (sampling time + delays of the gate and the amplifier), GD32 sweep of 2026-11-22: tsamp 1.25 us,
  // tconv 0.31 us (benchfw/sampling_sim.py); valid while the window ends before the compare (duty) edge, where the
  // low side gate turns off.
  // A window that reaches past the low side turn-off reads the node (dead time: diode, then high side on): the
  // amplifier rail, +-rail [A]. tau: sample-and-hold input time constant (0: follows the input; > 0: the cap starts
  // from the previous conversion of the ADC, i.e. cross-talk between channels with a short tsamp). ring [A], ring_t
  // [s]: additive error after the low side turn-on decaying exp(-t / ring_t) (switching transient, recovery of the
  // amplifier from its rail): an offset that depends on the duty, not seen by a calibration at 50 %.
  double adc_sp = 1, adc_tsamp = 0, adc_tconv = 0, adc_tau = 0, adc_rail = 80, adc_ring = 0, adc_ring_t = 1e-6;
  bool adc3 = false;         // 3rd phase current measured too (adc_c)
  uint32_t seed = 12345;
  // hall sensors (GD32 bench alignment: zero_electric_angle 2.09, CCW, sequence 2-6-4-5-1-3 forward)
  double hoff = 0;           // common hall offset [electrical deg]
  double hea = 0, heb = 0, hec = 0;  // individual placement errors of A, B, C [electrical deg] (rising edge)
  double hda = 0, hdb = 0, hdc = 0;  // duty errors of A, B, C: high for 180 + hd [electrical deg] (falling edge)
  double hhyst = 0;          // hysteresis of each hall [electrical deg]
  double hjit = 0;           // edge jitter: each hall edge moves by a new random offset, sd hjit [electrical deg]
  double ppr = 0;            // incremental encoder lines per turn (A/B quadrature, 4 x ppr counts; 0: none)
  double rec_dt = 0;         // record the true state every rec_dt [s] (0: off)
};

struct PlantSample { float t, ia, ib, ic, id, iq, w, th, te; };

class Plant {
 public:
  explicit Plant(const PlantParams& p);
  void setDuty(double a, double b, double c);  // applied at the next PWM update event
  void setEnabled(bool e) { pend_en = e ? 7 : 0; }
  void setPhaseEnable(int mask) { pend_en = mask & 7; }  // bit x: phase x switching (0: both MOSFETs off)
  bool enabled() const { return en != 0; }
  bool phaseEnabled(int x) const { return en >> x & 1; }
  double duty(int x) const { return D[x]; }    // duty applied in the current period (0..1)
  // PWM frequency and dead time as configured by the driver (takes effect at the next period)
  void configure(double fpwm, double td) { P.fpwm = fpwm; P.td = td; Ts = 1.0 / fpwm; tdf = (P.td + P.tsw) / Ts; }
  void retime() { tdf = (P.td + P.tsw) / Ts; }  // after a change of P.tsw
  void advance(double dt);                     // run the model for dt seconds
  double time() const { return t; }
  // current sense: phase currents sampled at the start of the period (low sides on) + noise
  double adc_a = 0, adc_b = 0, adc_c = 0;
  long nconv = 0;  // ADC conversions made so far (one per period, or one per adc window event)
  // true state
  double id = 0, iq = 0, th = 0, w = 0, te = 0;
  double iq_acc = 0, i2_acc = 0;  // integrals of iq and id^2 + iq^2 over time (averages over any interval)
  double vb = 0, isup = 0, isup_acc = 0;  // bus voltage, supply current (+: from the supply) and its integral
  void phaseCurrents(double& a, double& b, double& c) const;
  double mechAngle() const { return th / P.pp; }
  int hallCode() const { return hall; }      // bits A=4, B=2, C=1
  int encA() const { return enc_q >= 2; }    // quadrature A B per count mod 4: 00 01 11 10
  int encB() const { return enc_q == 1 || enc_q == 2; }
  void (*onEnc)(int which) = nullptr;        // called at each encoder edge, which = 0 (A), 1 (B)
  long enc_count = 0;
  void (*onHall)(int which) = nullptr;       // called at the edge time, which = 0 (A), 1 (B), 2 (C)
  long hall_edges = 0;
  struct Edge { double t; int code; };
  std::vector<Edge> edges;  // every hall code change (time, new code)
  std::vector<PlantSample> rec;
  PlantParams P;
  // scope: one whole PWM period recorded on request (page view of the half-bridges); read only, no effect on the
  // model. scope_req: record the next period; scope_ready once it is complete. Times from the period start [s].
  struct ScopePt { float t, v[3], i[3]; int8_t st[3]; };  // node voltages, phase currents, 1 high / 0 low / 2 both off
  bool scope_req = false, scope_on = false, scope_ready = false;
  std::vector<ScopePt> scope;
  double scope_D[3] = {0, 0, 0}, scope_Ts = 0, scope_tdf = 0, scope_vb = 0, scope_adc[3] = {0, 0, 0};
  int scope_en = 0, scope_nadc = 0;

 private:
  void newPeriod();
  void scopePush(const double* ii, const int* st);
  bool adcWindow() const { return P.adc_sp < 1 || P.adc_tsamp > 0 || P.adc_tconv > 0 || P.adc_tau > 0 || P.adc_ring != 0; }
  void adcSample(int k);
  double ev_t[3] = {0, 0, 0}, d_prev[3] = {.5, .5, .5}, adc_hold = 0;
  int ev_n = 0, ev_i = 0;
  void sub(double h, const int* st);
  void busStep(double h, double ibus);
  void blockOff(const double* old, const int* st);
  double t = 0, Ts, tdf, per_end = 0, rec_next = 0;
  double D[3] = {.5, .5, .5}, Dp[3] = {.5, .5, .5}, vn[3] = {0, 0, 0};
  int en = 0, pend_en = 0;
  struct Seg { double a, b; int st[3]; };
  std::vector<Seg> segs;
  size_t si = 0;
  uint32_t seed;
  double gauss();
  int hall = -1;
  double hjr[3] = {0, 0, 0}, hjf[3] = {0, 0, 0};  // random offsets of the next rising / falling edge of each hall (hjit)
  void updateHall();
  void updateEnc();
  double th_start = 0;
  int enc_q = 0;
};
