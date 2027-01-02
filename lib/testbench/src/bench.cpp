#include <string.h>
#include "bench.h"
#if defined(BENCH_LEG_COMP) && defined(BENCH_SIMULATOR)
#include <cstdio>
#endif
#include "profile.h"
#if defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
#include "current_sense/hardware_specific/stm32/stm32_mcu.h"
#endif

#ifdef BENCH_USE_RTT
#include <RTTStream.h>
static RTTStream rtt;
Stream& bench_io = rtt;
#else
Stream& bench_io = Serial;
#endif

// Ld must be given: with 4 arguments only Lq is set, Ld stays NOT_SET (-12345) and tuneCurrentController()
// then computes PID_current_d.P = -12345 * 2*pi*BW (positive feedback, instant overcurrent in foc_current)
BLDCMotor motor = BLDCMotor(POLE_PAIRS, PHASE_RESISTANCE, KV_RATING, PHASE_INDUCTANCE, PHASE_INDUCTANCE);
#ifdef BENCH_FAST_PWM
FastDriver6PWM driver = FastDriver6PWM(DRIVER_PINS);
#else
BLDCDriver6PWM driver = BLDCDriver6PWM(DRIVER_PINS);
#endif
#ifdef BENCH_FAST_CS
FastLowsideCurrentSense currentSense = FastLowsideCurrentSense(CS_SHUNT, CS_GAIN, CS_PINS);
#else
LowsideCurrentSense currentSense = LowsideCurrentSense(CS_SHUNT, CS_GAIN, CS_PINS);
#endif
Commander command = Commander(bench_io);
MXLEMMINGObserverSensor observer = MXLEMMINGObserverSensor(motor);  // after motor: reads its KV and pole pairs
#ifdef HALL_A_PIN
#ifdef BENCH_HALL_TABLE_LOWER
#include "hall_table.h"
static HallSensorTs hall = HallSensorTs(HALL_A_PIN, HALL_B_PIN, HALL_C_PIN, POLE_PAIRS);
#else
static HallSensor hall = HallSensor(HALL_A_PIN, HALL_B_PIN, HALL_C_PIN, POLE_PAIRS);
#endif
// interpolates between the 6 hall states per electrical revolution (sets its own phase correction)
static SmoothingSensor smooth = SmoothingSensor(hall, motor);
#ifdef BENCH_HALL_TABLE_LOWER
static HallTableSensor hall_table = HallTableSensor(hall, motor, (int8_t)SENSOR_DIRECTION);
static const float hall_table_lower[8] = BENCH_HALL_TABLE_LOWER, hall_table_width[8] = BENCH_HALL_TABLE_WIDTH;
static const float hall_ideal_lower[8] = BENCH_HALL_IDEAL_LOWER, hall_ideal_width[8] = BENCH_HALL_IDEAL_WIDTH;
#endif
// 0 SmoothingSensor, 1 measured table, 2 ideal grid (same class as 1), 5 HallSensor alone (60 deg steps)
static int hall_mode = 0;
// Hall edge log: every sector change timestamped in the interrupt (micros()), read by pyOCD (tools/board_mem.py
// read_hall_edges). Exact edge times, independent of how fast the PC polls dbg (~370 reads/s through the ST-Link).
// Ring buffer: entry k is in hall_edges[k % HALL_EDGE_N], hall_edge_n counts all edges since boot.
#ifdef HALL_EDGE_N
extern "C" {
HallEdge hall_edges[HALL_EDGE_N];
volatile uint32_t hall_edge_n = 0;
#ifdef BENCH_HALL_TABLE_LOWER
ObsEdge obs_log[OBS_LOG_N];
volatile uint32_t obs_log_n = 0;
#endif
}
#ifdef BENCH_HALL_TABLE_LOWER
static void obsLog(const ObsEdge& e) {  // called from loopFOC (not an interrupt): no race with the PC reader
  uint32_t n = obs_log_n;
  obs_log[n % OBS_LOG_N] = e;
  obs_log_n = n + 1;                  // published last
}
#endif
static void hallLog() {
  static int32_t last = 0x7FFFFFFF;
  int32_t c = (int32_t)(hall.electric_rotations * 6 + hall.electric_sector);
  if (c == last) return;              // glitch: interrupt without a sector change
  last = c;
  uint32_t n = hall_edge_n;
  hall_edges[n % HALL_EDGE_N].t_us = micros();
  hall_edges[n % HALL_EDGE_N].count = c;
#ifdef BENCH_BOARD_HOOKS
  board_hall_edge(n % HALL_EDGE_N);  // board extra per edge (Phoque2: last encoder sample)
#endif
  hall_edge_n = n + 1;                // published last: the PC never reads a half written entry as new
}
#else
static inline void hallLog() {}
#endif
// SP1: HallSensor polled (use_interrupt 0: update() reads the pins once per loopFOC, edge times at the loop that sees
// them), SP0: interrupts (default, edge times exact). The interrupts stay attached and are ignored while polled.
static bool hall_poll = false;
// ST6 (virtual bench): HallFusionSensor of the drivers library (trial branch), on the same hall pins
#if defined(BENCH_SIMULATOR) && __has_include("encoders/hall_fusion/HallFusionSensor.h")
#include "encoders/hall_fusion/HallFusionSensor.h"
#define BENCH_HALL_FUSION
static HallFusionSensor fusion = HallFusionSensor(HALL_A_PIN, HALL_B_PIN, HALL_C_PIN, POLE_PAIRS, motor);
#define FUSION_HANDLE(x) fusion.handle##x()
#else
#define FUSION_HANDLE(x)
#endif
static void hallA() { if (!hall_poll) { hall.handleA(); FUSION_HANDLE(A); hallLog(); } }
static void hallB() { if (!hall_poll) { hall.handleB(); FUSION_HANDLE(B); hallLog(); } }
static void hallC() { if (!hall_poll) { hall.handleC(); FUSION_HANDLE(C); hallLog(); } }
#endif
int sensor_aligned = 0;
#ifdef ENCODER_A_PIN
// incremental encoder (simulated board only): global so that the simulation can set its resolution before setup()
Encoder encoder = Encoder(ENCODER_A_PIN, ENCODER_B_PIN, ENCODER_PPR);
static void encA() { encoder.handleA(); }
static void encB() { encoder.handleB(); }
#endif
#ifdef HALL_A_PIN
// XG<state>[,<loops>]: invalid hall state injected for some loops (hall_glitch.cpp, see docs/equiv-tests.md)
void hall_glitch_set(HallSensor& h, int state);
void hall_glitch_restore(HallSensor& h);
static volatile int glitch_pending = 0, glitch_state = 0, glitch_loops = 1, glitch_left = 0;
#endif
#if defined(BENCH_SIMULATOR) && defined(HALL_A_PIN)
// virtual bench only (simfw "turns <n>", motor disabled): as if the wheel had already turned <n> mechanical
// revolutions. Adds them to the hall counter (HallSensor::electric_rotations, as its interrupts would have) and to
// shaft_angle (what the open loop modes use, the closed loop modes read it again from the sensor).
void bench_sim_add_turns(long n) {
  hall.electric_rotations += n * (long)motor.pole_pairs;
  hall.update();
  motor.shaft_angle = (float)((double)motor.shaft_angle + (double)motor.sensor_direction * (double)n * 2.0 * M_PI);
}
#endif

volatile DebugVars dbg;
volatile DebugVars dbg_snap;
volatile uint32_t dbg_snap_req = 0;
float openloop_voltage = OPENLOOP_VOLTAGE;
int equal_amplitude = 0;
int observer_on = OBSERVER_DEFAULT_ON;
#ifdef BENCH_SIMULATOR
#include "tracking_filter.h"
static bool obs_drive = false;  // DO2 (virtual bench): the observer is the motor's sensor
// DO3 (virtual bench): as DO2 through the angle tracking filter (DQ<bw>,<zeta>), which gives the angle and the velocity
class TrackedObserver : public Sensor {
  public:
    TrackingFilter trk;
    void update() override {
      observer.update();
      long now = _micros();
      float dt = (now - _us) * 1e-6f;
      _us = now;
      if (dt <= 0 || dt > 0.05f) dt = 0;
      float before = trk.th;
      if (_first) { trk.reset(observer.electrical_angle, motor.shaft_velocity * motor.pole_pairs); before = trk.th; _el = before; _first = false; }
      else trk.update(observer.electrical_angle, dt);
      _el += TrackingFilter::wrap(trk.th - before);
      const float turn = _2PI * motor.pole_pairs;
      while (_el >= turn) { _el -= turn; full_rotations++; }
      while (_el < 0) { _el += turn; full_rotations--; }
      angle_prev = _el / motor.pole_pairs;
      angle_prev_ts = now;
    }
    float getVelocity() override { return trk.w / motor.pole_pairs; }
    void restart() { _first = true; }
  protected:
    float getSensorAngle() override { return angle_prev; }
    float _el = 0;
    long _us = 0;
    bool _first = true;
};
static TrackedObserver tracked_observer;
static bool hall_err_table = false;
static float hall_err[3] = {0, 0, 0};  // SE (virtual bench): placement error of the halls A, B, C [deg el.]
#endif

uint32_t run_timeout_s = RUN_TIMEOUT_S;
float overcurrent_a = OVERCURRENT_A;
float overspeed_rad_s = OVERSPEED_RAD_S;
int heartbeat_on = 0;
volatile int fault = 0;

static uint32_t enable_ms = 0;
static int8_t was_enabled = 0;
// XJ<A>: d axis current target in closed loop foc_current (feed_forward_current.d), reset when the motor is
// disabled. tools/charac_run.py: coasts at iq = 0 with +-id (no torque) for the flux and the inductance
static float id_target_a = 0;
static int overcurrent_cnt = 0;
static uint32_t last_rx_ms = 0;
static uint32_t overspeed_ms = 0, wrongdir_ms = 0;  // start of the current overspeed / wrong direction episode (0 = none)
static float wrongdir_v = 0;                         // |shaft velocity| at the start of the wrong direction window

// ---------------------------------------------------------------------------
// Dead-time compensation
// ---------------------------------------------------------------------------
// BENCH_NO_DEADTIME: plain SimpleFOC (master/dev) without the dead-time compensation API,
// e.g. to measure a library change on its own. The D commands then only print/set the bench settings.
void computeCompensation(float& ca, float& cb, float& cc) {
  ca = cb = cc = 0;
#ifndef BENCH_NO_DEADTIME
  if (motor.deadtime_compensation <= 0 || motor.motor_status != FOCMotorStatus::motor_ready) return;
  if (motor.foc_modulation != FOCModulationType::SinePWM && motor.foc_modulation != FOCModulationType::SpaceVectorPWM) return;
  float r = (motor.torque_controller == TorqueControlType::voltage && _isset(motor.phase_resistance) && motor.phase_resistance > 0) ? motor.phase_resistance : 1.0f;
  float th = motor.deadtime_comp_threshold > 0 ? motor.deadtime_comp_threshold : 1e-3f;
  float gain = motor.deadtime_compensation / (th * r);
  float s, c;
  _sincos(motor.electrical_angle, &s, &c);
  float Ia = c * motor.deadtime_comp_current.d - s * motor.deadtime_comp_current.q;
  float Ibeta = s * motor.deadtime_comp_current.d + c * motor.deadtime_comp_current.q;
  float Ib = -0.5f * Ia + _SQRT3_2 * Ibeta;
  float Ic = -Ia - Ib;
  float dc = motor.deadtime_compensation;
  ca = _constrain(Ia * gain, -dc, dc);
  cb = _constrain(Ib * gain, -dc, dc);
  cc = _constrain(Ic * gain, -dc, dc);
#endif
}

static bool isOpenLoop() {
  return motor.controller == MotionControlType::velocity_openloop || motor.controller == MotionControlType::angle_openloop;
}

// In open loop (voltage mode) the voltage amplitude is the voltage limit: it is set from openloop_voltage,
// optionally lowered to keep the same fundamental amplitude with and without compensation.
// In the other modes the voltage limit is foc_voltage_limit (FOC_VOLTAGE_LIMIT, settable with MLU in the simulator).
// XR1: plain SimpleFOC behaviour for bug reproduction (docs/equiv-tests.md): the bench no longer sets the voltage
// limit every loop nor forces foc_current in closed loop. XR0 (default) restores the bench behaviour.
static int raw_simplefoc = 0;
// XK<n>: voltage feed-forward in foc_current, computed before each loopFOC (feed_forward_voltage, SimpleFOC dev):
// 0 off, 1 back-EMF (estimateBEMF, from KV), 2 + R * current setpoint, 3 + dq decoupling (L * electrical speed)
static int ff_mode = 0;

// Voltage limit of the current controllers in closed loop. On the board it is the constant FOC_VOLTAGE_LIMIT (never
// raised without asking: ~0.17 Ohm). BENCH_SIMULATOR (virtual bench builds, test_native/benchfw): MLU sets it, so the
// page can go past the speed where the back-EMF reaches 4 V (~10 rad/s with KV 17, 15 pole pairs).
// Not const since 22/12 (#124): bench_set_session_voltage() raises it at run time within a board ceiling (Phoque2 EM).
static float foc_voltage_limit = FOC_VOLTAGE_LIMIT;
float bench_supply_v = SUPPLY_VOLTAGE;
int bench_supply_ok = 1;

static void updateVoltageLimit() {
  if (raw_simplefoc) return;
  if (isOpenLoop() && motor.torque_controller == TorqueControlType::voltage) {
    float u = openloop_voltage;
#ifndef BENCH_NO_DEADTIME
    if (equal_amplitude) u -= (4.0f / _PI) * motor.deadtime_compensation;
#endif
    motor.updateVoltageLimit(u > 0 ? u : 0);
  } else {
    // updateVoltageLimit() and not voltage_limit = : the current PI limits must follow. SimpleFOC copies
    // voltage_limit into them on every motion/torque mode change (MC/MT commands), so after a voltage mode
    // run they kept the small open loop voltage and capped the current controllers.
    motor.updateVoltageLimit(foc_voltage_limit);
  }
}

float bench_foc_voltage_limit() { return foc_voltage_limit; }

// Session voltages set at run time by a board command (Phoque2 EM, #124): closed-loop / calibration voltage limit and
// alignment voltage. The caller checks the board ceiling and that the motor is disabled.
void bench_set_session_voltage(float foc_v, float align_v) {
  foc_voltage_limit = foc_v;
  motor.voltage_sensor_align = align_v;
  updateVoltageLimit();
}

float bench_calibrate(float max_current) {
#ifdef BENCH_NO_DEADTIME
  (void)max_current;
  bench_io.println(F("No dead-time compensation in this build"));
  return NOT_SET;
#else
  if (max_current <= 0) max_current = CALIB_MAX_CURRENT;
  if (max_current > CALIB_MAX_CURRENT_LIMIT) max_current = CALIB_MAX_CURRENT_LIMIT;
  bench_io.print(F("Dead-time calibration, max current [A]: "));
  bench_io.println(max_current, 3);
  bool en = motor.enabled;
  if (!en) motor.enable();
  motor.updateVoltageLimit(foc_voltage_limit);
  float udt = motor.calibrateDeadtimeCompensation(max_current);
  updateVoltageLimit();
  if (!en) motor.disable();
  if (_isset(udt)) {
    bench_io.print(F("Measured compensation [V]: "));
    bench_io.println(udt, 4);
    bench_io.print(F("Ratio to Vbus*dead_zone: "));
    bench_io.println(udt / (bench_supply_v * DEAD_ZONE), 3);
  } else {
    bench_io.println(F("Calibration failed"));
  }
  return udt;
#endif
}

// ---------------------------------------------------------------------------
// Recorder
// ---------------------------------------------------------------------------
extern "C" {
Sample rec_buf[RECORD_SAMPLES];
volatile int32_t rec_n = 0;
volatile int32_t rec_running = 0;
}

#ifdef BENCH_CALIB_SAMPLES
extern "C" {
int16_t cal_buf[2 * CAL_SAMPLES];
volatile int32_t cal_n = 0;
volatile int32_t cal_seq = 0;
volatile uint32_t cal_t_us[2] = {0, 0};
float cal_info[4] = {0, 0, 0, 0};
}
static int cal_source = 0;  // 0: library start-up calibration, 1: XZ replay
#ifdef BENCH_HAS_CALIB_VREF
extern "C" {
int16_t cal_vref[CAL_SAMPLES];
uint16_t cal_vref_info[2] = {0, 0};
}
// one VREFINT conversion on ADC1 (channel 18), injected group, software start: the regular sequence of the current
// sense (TIM1 TRGO + DMA) is not touched; an injected conversion preempts a regular one, which then restarts
static int16_t readVrefint(bool first) {
  if (first) {
    ADC12_COMMON->CCR |= ADC_CCR_VREFEN;
    delayMicroseconds(20);  // VREFINT start-up
    ADC1->SMPR2 = (ADC1->SMPR2 & ~ADC_SMPR2_SMP18) | (4u << ADC_SMPR2_SMP18_Pos);  // 47.5 cycles (>= 4 us)
    cal_vref_info[0] = *VREFINT_CAL_ADDR;
    cal_vref_info[1] = VREFINT_CAL_VREF;
  }
  if (ADC1->CR & ADC_CR_JADSTART) return -1;
  ADC1->JSQR = (18u << ADC_JSQR_JSQ1_Pos);  // 1 conversion, channel 18, software trigger (JEXTEN 0)
  ADC1->ISR = ADC_ISR_JEOC | ADC_ISR_JEOS;
  ADC1->CR |= ADC_CR_JADSTART;
  const uint32_t t0 = micros();
  while (!(ADC1->ISR & ADC_ISR_JEOC)) if (micros() - t0 > 200) return -2;
  const int16_t v = (int16_t)ADC1->JDR1;
  ADC1->ISR = ADC_ISR_JEOC | ADC_ISR_JEOS;
  return v;
}
#endif
// called for every reading of LowsideCurrentSense::calibrateOffsets (library hook) and of XZ
void simplefoc_calibration_sample(int i, float va, float vb, float vc) {
  (void)vc;
  const float lsb = 3.3f / 4096.0f;  // 12 bit ADC on 3.3 V (STM32F1, G4, simulator): readings are counts x lsb
  if (i == 0) {
    cal_n = 0;
    cal_t_us[0] = _micros();
    cal_info[0] = lsb; cal_info[1] = currentSense.gain_a; cal_info[2] = currentSense.gain_b; cal_info[3] = cal_source;
  }
  if (i < CAL_SAMPLES) {
    cal_buf[2 * i] = (int16_t)lroundf(va / lsb);
    cal_buf[2 * i + 1] = (int16_t)lroundf(vb / lsb);
#ifdef BENCH_HAS_CALIB_VREF
    cal_vref[i] = readVrefint(i == 0);
#endif
    cal_n = i + 1;
    cal_t_us[1] = _micros();
    if (i == CAL_SAMPLES - 1) cal_seq = cal_seq + 1;
  }
}
#endif
static bool rec_auto_dump = false;
static uint32_t rec_period_us = 0, rec_t0 = 0, rec_last = 0;

void rec_start(uint32_t period_us, bool auto_dump) {
  rec_period_us = period_us;
  rec_auto_dump = auto_dump;
  rec_n = 0;
  rec_t0 = rec_last = _micros();
  rec_running = 1;
}
bool rec_done() { return !rec_running && rec_n > 0; }
int rec_count() { return rec_n; }
const Sample* rec_data() { return rec_buf; }

void rec_dump(Print& out) {
  out.println(F("REC_BEGIN"));
  out.println(F("t_us,ia,comp_a,angle_err"));
  for (int k = 0; k < rec_n; k++) {
    out.print(rec_buf[k].t_us);
    out.print(',');
    out.print(rec_buf[k].ia, 4);
    out.print(',');
    out.print(rec_buf[k].comp_a, 4);
    out.print(',');
    out.println(rec_buf[k].angle_err, 4);
  }
  out.println(F("REC_END"));
}

static void rec_update() {
  if (!rec_running) return;
  uint32_t now = _micros();
  if (rec_n > 0 && now - rec_last < rec_period_us) return;
  rec_last = now;
  rec_buf[rec_n].t_us = now - rec_t0;
  rec_buf[rec_n].ia = dbg.ia;
#if defined(BENCH_NO_DEADTIME) && defined(HALL_A_PIN)
  rec_buf[rec_n].comp_a = (float)hall.hall_state;   // no compensation in this build: the hall state instead (XG tests)
#else
  rec_buf[rec_n].comp_a = dbg.comp_a;
#endif
  rec_buf[rec_n].angle_err = observer_on ? dbg.angle_err : motor.current_sp;  // observer off: current setpoint
  rec_buf[rec_n].iq = motor.current.q;
  rec_buf[rec_n].en = motor.enabled ? 1.0f : 0.0f;
  if (++rec_n >= RECORD_SAMPLES) {
    rec_running = 0;
    if (rec_auto_dump) {
      // dumping blocks the loop: stop the motor first (open loop would stall)
      bench_disable(F("recording done"));
      rec_dump(bench_io);
    }
  }
}

float zero_crossing_flatness(const Sample* s, int n) {
  if (n < 10) return NAN;
  float mean = 0;
  for (int k = 0; k < n; k++) mean += s[k].ia;
  mean /= n;
  float sq = 0;
  for (int k = 0; k < n; k++) sq += (s[k].ia - mean) * (s[k].ia - mean);
  float peak = sqrtf(2.0f * sq / n);
  if (peak <= 0) return NAN;
  int small = 0;
  for (int k = 0; k < n; k++) if (fabsf(s[k].ia - mean) < 0.1f * peak) small++;
  return (float)small / n;
}

float angle_error_ripple(const Sample* s, int n) {
  if (n < 10) return NAN;
  float sc = 0, cc = 0;
  for (int k = 0; k < n; k++) { sc += sinf(s[k].angle_err); cc += cosf(s[k].angle_err); }
  float mean = atan2f(sc, cc);
  float sq = 0;
  for (int k = 0; k < n; k++) {
    float d = s[k].angle_err - mean;
    while (d > _PI) d -= _2PI;
    while (d < -_PI) d += _2PI;
    sq += d * d;
  }
  return sqrtf(sq / n);
}

// ---------------------------------------------------------------------------
// Safety and debug
// ---------------------------------------------------------------------------
bool cs_init_ok = true;  // false: currentSense.init() failed (bench_setup), motor commands not registered

void bench_disable(const __FlashStringHelper* reason) {
  motor.disable();
  was_enabled = 0;
  if (reason) {
    bench_io.print(F("MOTOR DISABLED: "));
    bench_io.println(reason);
  }
}

static void safety() {
  if (motor.enabled && !was_enabled) enable_ms = millis();
  was_enabled = motor.enabled;
  if (!motor.enabled) { overcurrent_cnt = 0; overspeed_ms = wrongdir_ms = 0; id_target_a = 0; return; }
  if (!bench_supply_ok) { bench_disable(F("supply not read at start-up (restart with the supply on)")); return; }

  if (run_timeout_s && millis() - enable_ms > run_timeout_s * 1000UL) {
    fault = 1;
    bench_disable(F("run timeout"));
    return;
  }
  float imax = max(fabsf(dbg.ia), max(fabsf(dbg.ib), fabsf(dbg.ic)));
#ifdef BENCH_SIMULATOR
  // virtual bench only: XI0 turns the cut off (on the board 0 A would cut at once)
  overcurrent_cnt = (overcurrent_a > 0 && imax > overcurrent_a) ? overcurrent_cnt + 1 : 0;
#else
  overcurrent_cnt = imax > overcurrent_a ? overcurrent_cnt + 1 : 0;
#endif
  if (overcurrent_cnt > OVERCURRENT_SAMPLES) {
    fault = 2;
    bench_disable(F("overcurrent"));
    return;
  }
  // Runaway: a sensor-to-rotor error beyond ~90 deg el. turns the feedback positive, the motor runs backwards at the
  // speed where back-EMF meets the current limit while the current stays below the overcurrent threshold.
  // Not in open loop (no feedback, shaft_velocity is the target there).
  if (!isOpenLoop() && overspeed_rad_s > 0) {
    float v = motor.shaft_velocity;
    uint32_t now = millis() | 1;  // 0 means "no episode"
    if (fabsf(v) > overspeed_rad_s || v != v) { if (!overspeed_ms) overspeed_ms = now; }
    else overspeed_ms = 0;
    // Wrong direction: moving against the velocity target or faster than it (velocity mode), or away from the angle
    // target (angle mode), by more than WRONGDIR_RAD_S, without slowing down over a WRONGDIR_MS window. A normal
    // reversal or overshoot decelerates, a runaway keeps its speed or accelerates.
    float t = motor.target;
    bool wrong = false;
    if (motor.controller == MotionControlType::velocity)
      wrong = (v * t < 0 && fabsf(v) > WRONGDIR_RAD_S) || fabsf(v) > fabsf(t) + WRONGDIR_RAD_S;
    else if (motor.controller == MotionControlType::angle && fabsf(t - motor.shaft_angle) > 1.0f)
      wrong = v * (t - motor.shaft_angle) < 0 && fabsf(v) > WRONGDIR_RAD_S;
    if (!wrong) wrongdir_ms = 0;
    else if (!wrongdir_ms) { wrongdir_ms = now; wrongdir_v = fabsf(v); }
    else if (now - wrongdir_ms > WRONGDIR_MS) {
      if (fabsf(v) > wrongdir_v - WRONGDIR_DECEL) {
        fault = 5;
        bench_disable(F("wrong direction"));
        return;
      }
      wrongdir_ms = now; wrongdir_v = fabsf(v);  // slowing down: new window
    }
    if (overspeed_ms && now - overspeed_ms > OVERSPEED_MS) {
      fault = 4;
      bench_disable(F("overspeed"));
      return;
    }
  } else overspeed_ms = wrongdir_ms = 0;
  if (heartbeat_on && millis() - last_rx_ms > HEARTBEAT_TIMEOUT_MS) {
    fault = 3;
    bench_disable(F("heartbeat lost"));
  }
}

static void updateDebug() {
  static uint32_t seq = 0;
  // seqlock in two words: seq_tail (last address, read last by the probe) when an update starts, seq_head (first
  // address, read first) when it ends. A probe read that overlaps any update sees seq_head != seq_tail.
  dbg.seq_tail = ++seq;
  PhaseCurrent_s i = currentSense.getPhaseCurrents();
  dbg.ia = i.a;
  dbg.ib = i.b;
  dbg.ic = i.c;
#ifdef BOARD_PHOQUE2
  dbg.ia = -i.b - i.c;  // 2 shunts (V, W): the library leaves the missing phase at 0; the overcurrent cut needs it
#endif
  float ca, cb, cc;
  computeCompensation(ca, cb, cc);
  dbg.comp_a = ca;
  dbg.comp_b = cb;
  dbg.comp_c = cc;
  dbg.iq = motor.current.q;
  dbg.id = motor.current.d;
  dbg.uq = motor.voltage.q;
  dbg.ud = motor.voltage.d;
  dbg.electrical_angle = motor.electrical_angle;
  dbg.velocity = motor.shaft_velocity;
  dbg.loop_us = (float)motor.loopfoc_time_us;
  float e = 0;
  dbg.obs_angle = observer_on ? observer.electrical_angle : 0;
  if (observer_on) e = observer.electrical_angle - _normalizeAngle(motor.electrical_angle);
  if (e > _PI) e -= _2PI;
  if (e < -_PI) e += _2PI;
  dbg.angle_err = e;
  dbg.fault = (uint32_t)fault;
  dbg.enabled = (uint32_t)motor.enabled;
#ifdef HALL_A_PIN
  dbg.hall = (uint32_t)hall.hall_state;
  // sensor electrical angle (with the alignment), also in open loop where motor.electrical_angle is the open loop angle
  dbg.sensor_angle = sensor_aligned ? motor.electricalAngle() : 0;
  dbg.hall_count = (int32_t)(hall.electric_rotations * 6 + hall.electric_sector);
#else
  dbg.hall = 0;
#if defined(ENCODER_A_PIN) || defined(OBSERVER_LINKED)
  dbg.sensor_angle = sensor_aligned ? motor.electricalAngle() : 0;
#else
  dbg.sensor_angle = 0;
#endif
  dbg.hall_count = 0;
#endif
  dbg.seq_head = seq;
  if (dbg_snap_req) {   // one consistent copy for the probe (bench.h)
    memcpy((void*)&dbg_snap, (const void*)&dbg, sizeof dbg);
    dbg_snap_req = 0;
  }
}

// ---------------------------------------------------------------------------
// Serial commands
// ---------------------------------------------------------------------------
static bool hasArg(const char* p) { return *p != '\0' && *p != '\n' && *p != '\r'; }

static void printDeadtime() {
#ifndef BENCH_NO_DEADTIME
  bench_io.print(F("comp [V]: "));       bench_io.println(motor.deadtime_compensation, 4);
  bench_io.print(F("threshold: "));      bench_io.println(motor.deadtime_comp_threshold, 4);
  bench_io.print(F("use measured: "));   bench_io.println(motor.deadtime_comp_use_measured);
#endif
  bench_io.print(F("equal ampl.: "));    bench_io.println(equal_amplitude);
  bench_io.print(F("observer: "));       bench_io.println(observer_on);
  bench_io.print(F("openloop U [V]: ")); bench_io.println(openloop_voltage, 4);
  bench_io.print(F("expected Vbus*dead_zone [V]: ")); bench_io.println(bench_supply_v * DEAD_ZONE, 4);
}

static void doDeadtime(char* cmd) {
  switch (cmd[0]) {
    case '\0': case '\n': case '\r':
      printDeadtime();
      break;
#ifndef BENCH_NO_DEADTIME
    case 'T':  // threshold
      command.scalar(&motor.deadtime_comp_threshold, cmd + 1);
      break;
    case 'M':  // use measured currents (foc_current)
      if (hasArg(cmd + 1)) motor.deadtime_comp_use_measured = atoi(cmd + 1) ? 1 : 0;
      bench_io.println(motor.deadtime_comp_use_measured);
      break;
#endif
    case 'E':  // equal amplitude in open loop
      if (hasArg(cmd + 1)) equal_amplitude = atoi(cmd + 1) ? 1 : 0;
      bench_io.println(equal_amplitude);
      break;
    case 'B':  // open loop voltage amplitude
      command.scalar(&openloop_voltage, cmd + 1);
      break;
    case 'O':  // MXLEMMING observer on/off (heavy on MCUs without FPU)
#ifndef OBSERVER_LINKED  // linked: it is the motor's sensor, always on
      if (hasArg(cmd + 1)) observer_on = atoi(cmd + 1) ? 1 : 0;
#ifdef BENCH_SIMULATOR
      if (atoi(cmd + 1) >= 2) {  // from a turning wheel: the observer takes over from the halls (back: reset)
        obs_drive = true;
        tracked_observer.restart();
        motor.linkSensor(atoi(cmd + 1) == 3 ? (Sensor*)&tracked_observer : (Sensor*)&observer);
        motor.zero_electric_angle = 0;
        motor.sensor_direction = Direction::CW;
      }
#endif
#endif
      bench_io.println(observer_on);
      break;
#ifdef BENCH_SIMULATOR
    case 'Q': {  // DQ<bw>,<zeta>,<k_w>: angle tracking filter of the observer (DO3)
      const char* c = strchr(cmd, ',');
      tracked_observer.trk.bw = (float)atof(cmd + 1);
      if (c) { tracked_observer.trk.zeta = (float)atof(c + 1); c = strchr(c + 1, ','); }
      if (c) tracked_observer.trk.k_w = (float)atof(c + 1);
      break;
    }
#endif
#ifdef BENCH_LEG_COMP  // library with patches/deadtime-per-leg.patch: DL / DS<a>,<b>,<c> [mV]
    case 'V':  // DV<V>: supply voltage that the firmware assumes (battery trials)
      if (hasArg(cmd + 1)) driver.voltage_power_supply = bench_supply_v = (float)atof(cmd + 1);
      bench_io.println(driver.voltage_power_supply, 2);
      break;
#ifdef BENCH_SIMULATOR
    case 'G': {  // DG<file>: loss with one shape per current sign: i+ i-, then U+ U- shift of each leg [A, V]
      cmd[1 + strcspn(cmd + 1, "\r\n")] = 0; float v[11]; int n = 0; FILE* f = fopen(cmd + 1, "r");
      if (f) { while (n < 11 && fscanf(f, "%f", v + n) == 1) n++; fclose(f); }
      motor.deadtime_sign_on = n == 11;
      if (n == 11) { motor.deadtime_sign_i[0] = v[0]; motor.deadtime_sign_i[1] = v[1];
        for (int x = 0; x < 3; x++) { motor.deadtime_sign_u[x][0] = v[2 + 3 * x]; motor.deadtime_sign_u[x][1] = v[3 + 3 * x]; motor.leg_offset[x] = v[4 + 3 * x]; } }
      bench_io.print(F("curve rows ")); bench_io.println(n);
      break;
    }
    case 'F': {  // DF<file>: loss curve of each leg, lines "I A B C" [A, V]; DF0 off
      static float curve[64][4];
      int n = 0;
      cmd[1 + strcspn(cmd + 1, "\r\n")] = 0;
      if (FILE* f = fopen(cmd + 1, "r")) {
        while (n < 64 && fscanf(f, "%f %f %f %f", &curve[n][0], &curve[n][1], &curve[n][2], &curve[n][3]) == 4) n++;
        fclose(f);
      }
      motor.deadtime_curve = curve; motor.deadtime_curve_n = n;
      bench_io.print(F("curve rows ")); bench_io.println(n);
      break;
    }
#endif
    case 'L': case 'S': {
      float* v = cmd[0] == 'L' ? motor.deadtime_comp_leg : motor.leg_offset;
      const char* c = cmd + 1;
      for (int k = 0; k < 3 && c; k++) { v[k] = (float)atof(c) * 1e-3f; c = strchr(c, ','); if (c) c++; }
      for (int k = 0; k < 3; k++) { bench_io.print(v[k], 4); bench_io.print(' '); }
      bench_io.println();
      break;
    }
#endif
    case 'C':  // calibration
      bench_calibrate((float)atof(cmd + 1));
      break;
    default:   // compensation value
#ifndef BENCH_NO_DEADTIME
      command.scalar(&motor.deadtime_compensation, cmd);
#else
      printDeadtime();
#endif
      break;
  }
}

static float startzero_s = 0;  // XZS: zero of the current sensors before each start, below
static void startZero();
static void doMotor(char* cmd) {
  if (startzero_s > 0 && cmd[0] == 'E' && hasArg(cmd + 1) && atoi(cmd + 1) == 1 && !motor.enabled) startZero();
  command.motor(&motor, cmd);
#ifdef BENCH_SIMULATOR
  if (cmd[0] == 'L' && cmd[1] == 'U' && hasArg(cmd + 2)) {  // MLU<V>: closed loop voltage limit (virtual bench only)
    float u = motor.voltage_limit;
    if (u < 0) u = 0;
    if (u > driver.voltage_limit) u = driver.voltage_limit;
    foc_voltage_limit = u;
    updateVoltageLimit();
  }
#endif
  if (!isOpenLoop()) {
    if (!sensor_aligned) {
      // no aligned position sensor: only the open loop motion controls are possible
      motor.controller = MotionControlType::velocity_openloop;
      bench_io.println(F("No aligned sensor: only open loop allowed (MC3 velocity, MC4 angle), back to velocity open loop"));
    }
#if defined(BENCH_SIMULATOR) && !defined(BENCH_SIM_AS_BOARD)  // AS_BOARD: the board's rule (Phoque2 PC build)
    // virtual bench: voltage and DC current torque control allowed in closed loop (normal SimpleFOC modes); the
    // limits follow the mode (velocity PI limit in volts in voltage mode: foc_voltage_limit, MLU)
    else if (motor.torque_controller != TorqueControlType::foc_current) {
      motor.updateTorqueControlType(motor.torque_controller);
      updateVoltageLimit();
    }
#else
    else if (!raw_simplefoc && motor.torque_controller != TorqueControlType::foc_current) {
      // closed loop with current control only: in voltage mode the torque target is in volts (1 V ~ 2 A).
      // updateTorqueControlType and not torque_controller = : the velocity PID limit must become the current limit
      // (after the voltage open loop start it kept the open loop voltage, 0.3, read as 0.3 A)
      motor.updateTorqueControlType(TorqueControlType::foc_current);
      bench_io.println(F("Closed loop: torque control forced to foc_current (MT2)"));
    }
#endif
  }
}

#ifdef BENCH_BOARD_SENSOR
// board sensor (Phoque2 encoder): linked and aligned only on request (EA), as SA (THE MOTOR MOVES, disabled after)
int bench_align_sensor(Sensor* s) {
  if (motor.enabled) { bench_io.println(F("Disable the motor first (ME0)")); return 0; }
  bench_io.println(F("Automatic sensor alignment, the motor moves..."));
  motor.linkSensor(s);
  motor.zero_electric_angle = NOT_SET;
  motor.sensor_direction = Direction::UNKNOWN;
  motor.enable();
  motor.updateVoltageLimit(foc_voltage_limit);
#ifdef BENCH_EA_CS_ALIGN
  currentSense.skip_align = false;  // library check of the current sense pins / signs (moves the motor too)
#endif
  int ok = motor.initFOC();
#ifdef BENCH_EA_CS_ALIGN
  currentSense.skip_align = true;
#endif
  motor.disable();
  sensor_aligned = ok ? 1 : 0;
  updateVoltageLimit();
  bench_io.println(ok ? F("Alignment done") : F("ALIGNMENT FAILED"));
  bench_io.print(F("zero el. angle: ")); bench_io.println(motor.zero_electric_angle, 4);
  bench_io.print(F("direction: "));      bench_io.println((int)motor.sensor_direction);
  return ok;
}
#endif

#ifdef HALL_A_PIN
static void printSensor() {
  bench_io.print(F("hall state: "));      bench_io.println(hall.hall_state);
  bench_io.print(F("hall sector: "));     bench_io.println(hall.electric_sector);
  bench_io.print(F("aligned: "));         bench_io.println(sensor_aligned);
  bench_io.print(F("zero el. angle: "));  bench_io.println(motor.zero_electric_angle, 4);
  bench_io.print(F("direction: "));       bench_io.println((int)motor.sensor_direction);
  bench_io.print(F("hall mode: "));       bench_io.println(hall_mode);
#ifdef BENCH_HALL_TABLE_LOWER
  bench_io.print(F("velocity mode: "));   bench_io.println(hall_table.vel_mode);
  bench_io.print(F("el. angle [deg]: ")); bench_io.println(motor.electricalAngle() * 180.0f / _PI, 1);
#endif
}

// S: sensor state, SA: link the hall sensors and run the alignment (THE MOTOR MOVES, motor disabled after)
static void doSensor(char* cmd) {
#ifdef HALL_A_PIN
  if (cmd[0] == 'P') {  // SP0 interrupts, SP1 polling (HallSensor; the SmoothingSensor wraps it)
    if (hasArg(cmd + 1)) { hall_poll = atoi(cmd + 1) != 0; hall.use_interrupt = hall_poll ? 0 : 1; }
    bench_io.print(F("hall polling: ")); bench_io.println(hall_poll);
    return;
  }
#endif
  if (cmd[0] == 'A') {
    if (motor.enabled) { bench_io.println(F("Disable the motor first (ME0)")); return; }
    bench_io.println(F("Automatic sensor alignment, the motor moves..."));
    motor.zero_electric_angle = NOT_SET;
    motor.sensor_direction = Direction::UNKNOWN;
    motor.enable();
    motor.updateVoltageLimit(foc_voltage_limit);
    int ok = motor.initFOC();
    motor.disable();
    sensor_aligned = ok ? 1 : 0;
    updateVoltageLimit();
    bench_io.println(ok ? F("Alignment done") : F("ALIGNMENT FAILED"));
  }
#ifdef BENCH_HALL_TABLE_LOWER
  // ST1 measured hall table, ST2 ideal 60 deg grid (rotor frame, CW, zero 0); ST0 / ST5 below
  if (cmd[0] == 'V' && hasArg(cmd + 1)) hall_table.vel_mode = (uint8_t)atoi(cmd + 1);  // SV0..6 velocity estimate
#ifdef BENCH_SIMULATOR
  // SE<a>,<b>,<c>: table = ideal grid + these placement errors [deg el.] (motor_id gives them), then ST1
  if (cmd[0] == 'E') {
    const char* c = cmd + 1;
    for (int k = 0; k < 3 && c; k++) { hall_err[k] = (float)atof(c); c = strchr(c, ','); if (c) c++; }
    hall_err_table = true;
    return;
  }
#endif
  // observer (SV5): SJ<J> inertia [kg m^2], SG<l1>,<l2>,<l3> edge gains, SU<s> longest border time scale;
  // SK<deg>,<sa>,<sd> Kalman filter (SV6); SJ / SG / SU / SK alone print the settings and the estimates (commands are limited to 20 characters)
  if (cmd[0] == 'J' || cmd[0] == 'G' || cmd[0] == 'U' || cmd[0] == 'K') {
    if (hasArg(cmd + 1)) {
      if (cmd[0] == 'K') {  // SK<edge error deg>,<accel noise>,<d walk>: Kalman filter (SV6)
        const char* c = cmd;
        hall_table.kf_sth = (float)atof(c + 1) * _PI / 180.0f; c = strchr(c + 1, ',');
        if (c) { hall_table.kf_sa = (float)atof(c + 1); c = strchr(c + 1, ','); }
        if (c) hall_table.kf_sd = (float)atof(c + 1);
      }
      if (cmd[0] == 'J') hall_table.obs_J = (float)atof(cmd + 1);
      if (cmd[0] == 'U') hall_table.obs_tmax = (float)atof(cmd + 1);
      if (cmd[0] == 'G') {
        const char* c = cmd;
        hall_table.obs_l1 = (float)atof(c + 1); c = strchr(c + 1, ',');
        if (c) { hall_table.obs_l2 = (float)atof(c + 1); c = strchr(c + 1, ','); }
        if (c) hall_table.obs_l3 = (float)atof(c + 1);
      }
    }
    bench_io.print(F("observer J ")); bench_io.print(hall_table.obs_J, 4);
    bench_io.print(F(" gains ")); bench_io.print(hall_table.obs_l1, 2); bench_io.print(' ');
    bench_io.print(hall_table.obs_l2, 2); bench_io.print(' '); bench_io.print(hall_table.obs_l3, 3);
    bench_io.print(F(" tmax ")); bench_io.print(hall_table.obs_tmax, 3);
    bench_io.print(F(", w_el ")); bench_io.print(hall_table.obs_w, 3);
    bench_io.print(F(" d [A] ")); bench_io.print(hall_table.obs_d, 4);
    bench_io.print(F(" edges ")); bench_io.print(hall_table.obs_edges);
    bench_io.print(F(" clamps ")); bench_io.println(hall_table.obs_clamps);
    bench_io.print(F("kalman edge err [deg] ")); bench_io.print(hall_table.kf_sth * 180.0f / _PI, 2);
    bench_io.print(F(" accel noise ")); bench_io.print(hall_table.kf_sa, 2);
    bench_io.print(F(" d walk ")); bench_io.print(hall_table.kf_sd, 3);
    bench_io.print(F(", last gains ")); bench_io.print(hall_table.kf_k1, 3); bench_io.print(' ');
    bench_io.println(hall_table.kf_k2, 5);
    return;
  }
#endif
#if defined(BENCH_SIMULATOR) && defined(BENCH_HALL_TABLE_LOWER)
  if (cmd[0] == 'M' && hasArg(cmd + 1)) {  // SM<index>,<value>: parameters of hall_angle.h (SV10..12)
    const char* c = strchr(cmd, ',');
    const int k = atoi(cmd + 1);
    if (c && k >= 0 && k < HallAngle::NP) hall_table.ang.p[k] = (float)atof(c + 1);
    return;
  }
  if (cmd[0] == 'Q' && hasArg(cmd + 1)) {  // SQ<bw>,<zeta>,<angle too 0/1>: angle tracking filter (SV7..9)
    const char* c = cmd;
    hall_table.trk.bw = (float)atof(c + 1); c = strchr(c + 1, ',');
    if (c) { hall_table.trk.zeta = (float)atof(c + 1); c = strchr(c + 1, ','); }
    if (c) hall_table.trk_angle = atoi(c + 1) != 0;
    return;
  }
#endif
#ifdef BENCH_HALL_FUSION
  if (cmd[0] == 'F' && hasArg(cmd + 1)) {  // SF<index>,<value>: HallFusionSensor, 0 inertia, 1 bandwidth, 2 dead-time loss, 3 its current
    const char* c = strchr(cmd, ',');
    float* const setting[] = {&fusion.inertia, &fusion.bandwidth, &fusion.deadtime_loss, &fusion.deadtime_loss_current};
    const int k = atoi(cmd + 1);
    if (c && k >= 0 && k < 4) *setting[k] = (float)atof(c + 1);
    return;
  }
#endif
  // ST0 SmoothingSensor, ST5 HallSensor alone (angle in 60 deg electrical steps, plain SimpleFOC): both with the known
  // alignment; ST1..ST4 hall table (boards with a measured table)
  if (cmd[0] == 'T' && hasArg(cmd + 1)) {
    if (motor.enabled) { bench_io.println(F("Disable the motor first (ME0)")); return; }
    int m = atoi(cmd + 1);
#ifdef BENCH_HALL_TABLE_LOWER
    if (m >= 1 && m <= 4) {
      // 1 measured table, 2 ideal grid; 3 / 4 kept as aliases of 2 / 1 (velocity estimate chosen with SV)
      bool table = (m == 1 || m == 4);
      hall_table.setTable(table ? hall_table_lower : hall_ideal_lower, table ? hall_table_width : hall_ideal_width);
#ifdef BENCH_SIMULATOR
      if (table && hall_err_table) {
        static const uint8_t seq[6] = {6, 4, 5, 1, 3, 2}, edge[6] = {0, 1, 2, 0, 1, 2};  // states in the order of the angle, hall of the lower edge of each
        float lo[8] = {0}, wi[8] = {0};
        for (int k = 0; k < 6; k++) {
          lo[seq[k]] = hall_ideal_lower[seq[k]] + hall_err[edge[k]];
          wi[seq[k]] = 60.0f + hall_err[edge[(k + 1) % 6]] - hall_err[edge[k]];
        }
        hall_table.setTable(lo, wi);
      }
#endif
      hall_table.update();
      motor.linkSensor(&hall_table);
      motor.zero_electric_angle = 0;
      motor.sensor_direction = Direction::CW;
      hall_mode = m;
    } else
#endif
#ifdef BENCH_HALL_FUSION
    if (m == 6) {
      fusion.update();
      motor.linkSensor(&fusion);
      motor.zero_electric_angle = SENSOR_ZERO_ANGLE;
      motor.sensor_direction = SENSOR_DIRECTION;
      hall_mode = 6;
    } else
#endif
    if (m == 5) {
      hall.update();
      motor.linkSensor(&hall);
      motor.zero_electric_angle = SENSOR_ZERO_ANGLE;
      motor.sensor_direction = SENSOR_DIRECTION;
      hall_mode = 5;
    } else {
      smooth.update();
      motor.linkSensor(&smooth);
      motor.zero_electric_angle = SENSOR_ZERO_ANGLE;
      motor.sensor_direction = SENSOR_DIRECTION;
      hall_mode = 0;
    }
  }
  printSensor();
}
#endif

#ifdef BENCH_VBUS_RUNTIME_PIN
static float vbus_rt = 0;  // run time bus voltage [V], see readVbusRuntime()
static uint32_t vbus_rt_reads = 0, vbus_rt_errors = 0, vbus_rt_last_ms = 0;
#ifndef BENCH_VBUS_RUNTIME_MS
#define BENCH_VBUS_RUNTIME_MS 20  // [ms] period of the run time reads, 0: every loop
#endif
#ifdef BENCH_VBUS_RUNTIME_ALT_PIN
// stale value check: reads alternate with another ADC pin at a different voltage, a Vbus read more than 10 % away
// from the start-up value is counted (a stale result would give the value of the other pin)
static float vbus_alt = 0;
static uint32_t vbus_alt_bad = 0;
#endif
#endif

float friction_ff_a = 0;  // [A] friction feed-forward in velocity mode (XF command)

#ifdef BENCH_SIMULATOR
// XD<wc>,<wo>,<b0>: linear ADRC velocity control (virtual bench only, board firmware unchanged). Plant seen as
// dw/dt = b0 iq + f, f the total disturbance (friction, load, model errors). Third order extended state observer
// on the shaft angle (angle, velocity, f), bandwidth wo [rad/s]; control iq = (wc (target - w_est) - f_est) / b0,
// within the current limit; b0 = Kt / J [rad/s^2/A]. Velocity mode with foc_current only: it replaces the velocity
// PI output (PI integrator held at 0). XD0: off, XD: print.
static float adrc_wc = 0, adrc_wo = 0, adrc_b0 = 0;
static float adrc_z1 = 0, adrc_z2 = 0, adrc_z3 = 0, adrc_u = 0;
static uint32_t adrc_us = 0;
static bool adrc_run = false;
static void adrcUpdate() {
  bool on = adrc_wc > 0 && adrc_wo > 0 && adrc_b0 > 0 && motor.enabled && motor.controller == MotionControlType::velocity
            && motor.torque_controller == TorqueControlType::foc_current;
  uint32_t now = micros();
  if (!on) { adrc_run = false; return; }
  if (!adrc_run) {  // (re)start: observer on the present state, no disturbance estimate yet
    adrc_z1 = motor.shaft_angle; adrc_z2 = motor.shaft_velocity; adrc_z3 = 0; adrc_u = 0;
    adrc_us = now; adrc_run = true;
  }
  float dt = (now - adrc_us) * 1e-6f;
  adrc_us = now;
  if (dt > 0 && dt < 0.01f) {
    float e = motor.shaft_angle - adrc_z1, wo = adrc_wo;
    adrc_z1 += dt * (adrc_z2 + 3 * wo * e);
    adrc_z2 += dt * (adrc_z3 + 3 * wo * wo * e + adrc_b0 * adrc_u);
    adrc_z3 += dt * (wo * wo * wo * e);
  }
  float u = (adrc_wc * (motor.target - adrc_z2) - adrc_z3) / adrc_b0;
  adrc_u = _constrain(u, -motor.current_limit, motor.current_limit);
  motor.current_sp = adrc_u;  // used by the next loopFOC
  motor.PID_velocity.reset();
}
static void adrcPrint() {
  bench_io.print(F("ADRC wc ")); bench_io.print(adrc_wc, 2); bench_io.print(F(" wo ")); bench_io.print(adrc_wo, 2);
  bench_io.print(F(" b0 ")); bench_io.print(adrc_b0, 2); bench_io.print(F(" | w_est ")); bench_io.print(adrc_z2, 3);
  bench_io.print(F(" f_est ")); bench_io.print(adrc_z3, 3); bench_io.print(F(" iq* ")); bench_io.println(adrc_u, 3);
}
#endif
// Velocity through a position ramp (V command): angle mode, target advanced by ramp_v * dt each loop, ramp_v also
// given as velocity feed-forward. The angle loop catches up what is lost while the wheel sticks.
static int8_t ramp_on = 0;
static float ramp_v = 0;
static uint32_t ramp_us = 0;
static void doRamp(char* cmd) {
  if (cmd[0] == 'O' || !hasArg(cmd)) {  // VO: stop, back to velocity mode at 0
    ramp_on = 0;
    motor.feed_forward_velocity = 0;
    motor.target = 0;
    motor.controller = MotionControlType::velocity;
  } else {
    ramp_v = (float)atof(cmd);
    if (!ramp_on) motor.target = motor.shaft_angle;
    motor.controller = MotionControlType::angle;
    ramp_on = 1;
    ramp_us = micros();
  }
  bench_io.print(F("ramp: ")); bench_io.print(ramp_on); bench_io.print(' '); bench_io.println(ramp_v, 3);
}

static void printSafety() {
  bench_io.print(F("timeout [s]: "));     bench_io.println(run_timeout_s);
  bench_io.print(F("overcurrent [A]: ")); bench_io.println(overcurrent_a, 2);
  bench_io.print(F("overspeed [rad/s]: ")); bench_io.println(overspeed_rad_s, 2);
  bench_io.print(F("heartbeat: "));       bench_io.println(heartbeat_on);
  bench_io.print(F("last fault: "));      bench_io.println(fault);
  bench_io.print(F("Vbus at start-up [V]: "));
  if (isnan(dbg.vbus)) bench_io.println(F("not read")); else bench_io.println(dbg.vbus, 2);
#ifdef BENCH_VBUS_RUNTIME_PIN
  bench_io.print(F("Vbus run time [V]: ")); bench_io.print(vbus_rt, 2);
  bench_io.print(F(" reads ")); bench_io.print(vbus_rt_reads);
  bench_io.print(F(" errors ")); bench_io.println(vbus_rt_errors);
#ifdef BENCH_VBUS_RUNTIME_ALT_PIN
  bench_io.print(F("alt pin [V]: ")); bench_io.print(vbus_alt, 3);
  bench_io.print(F(" stale reads (Vbus off by >10 % or alt pin = Vbus): ")); bench_io.println(vbus_alt_bad);
#endif
#endif
  bench_io.print(F("friction ff [A]: ")); bench_io.println(friction_ff_a, 3);
}

// bus voltage, measured once before the current sense takes the ADC
static void measureVbus() {
#if defined(VBUS_PIN) && !defined(BENCH_NO_VBUS_STARTUP)
  pinMode(VBUS_PIN, INPUT_ANALOG);
  float sum = 0;
  const int n = 16;
  for (int k = 0; k < n; k++) sum += analogRead(VBUS_PIN);
  // Arduino analogRead: 10 bit by default
  dbg.vbus = sum / n / 1023.0f * 3.3f * VBUS_GAIN;
  bench_io.print(F("Vbus measured [V]: "));
  bench_io.println(dbg.vbus, 2);
#ifdef BENCH_SUPPLY_FROM_VBUS
  // #124 (owner 23/12: one firmware for every supply voltage): the bus read is the supply value of the firmware (the
  // PWM duty of every voltage, the driver limit, the dead-time ratio); out of range (USB only, wrong supply) the motor
  // is refused until a restart with the supply on
  if (dbg.vbus >= BENCH_SUPPLY_MIN && dbg.vbus <= BENCH_SUPPLY_MAX) {
    bench_supply_v = dbg.vbus;
  } else {
    bench_supply_ok = 0;
    bench_io.println(F("WARNING: Vbus out of the supply range, the motor is refused until a restart with the supply on"));
  }
  bench_io.print(F("supply value [V]: ")); bench_io.println(bench_supply_v, 2);
  if (0) {
#else
  if (fabsf(dbg.vbus - SUPPLY_VOLTAGE) > VBUS_TOLERANCE * SUPPLY_VOLTAGE) {
#endif
    bench_io.print(F("WARNING: Vbus differs from SUPPLY_VOLTAGE = "));
    bench_io.println(SUPPLY_VOLTAGE, 1);
  }
#else
  dbg.vbus = NAN;
#endif
}

// XA<s>: running offset tracking (test). A current sense offset (da, db) is a vector fixed in the stator: the
// current loop puts it, opposite, into the real current, which makes a torque ripple at the electrical frequency
// (the real iq ripples by the offset projected on the q axis). The velocity PI fights that ripple, so its current
// setpoint correlates with sin / cos of the electrical angle. Hall angle errors only change the torque at second
// order. A slow integrator moves the offsets until the correlation is zero. Closed loop velocity / angle only,
// above 5 rad/s electrical (the filter spans several periods).
static float offtrack_tau = 0;            // integrator time constant [s], 0 = off
static int offtrack_src = 0;              // correlated signal: 0 velocity PI current setpoint, 1 SV5 observer disturbance
static uint32_t offtrack_nsec = 0;
static float offtrack_s = 0, offtrack_c = 0, offtrack_da = 0, offtrack_db = 0;  // correlations [A], total shift [A]
static float offtrack_pa = 0, offtrack_pb = 0, offtrack_ua = 0, offtrack_ub = 0;  // + mean phase voltages [V]
static uint32_t offtrack_us = 0;
static const float OFFTRACK_FILTER_S = 2.0f;
static const float OFFTRACK_MAX_A = 0.1f;  // [A] limit of the total shift
#ifndef OFFTRACK_SIGN
#define OFFTRACK_SIGN 1.0f
#endif
static void offsetTracking() {
  uint32_t now = micros();
  float dt = (now - offtrack_us) * 1e-6f;
  offtrack_us = now;
  if (!motor.enabled || isOpenLoop() || motor.controller == MotionControlType::torque || dt <= 0 || dt > 0.01f) return;
  if (fabsf(motor.shaft_velocity * motor.pole_pairs) < 5.0f) return;
  float sn, cs;
  _sincos(motor.electrical_angle, &sn, &cs);
  float k = dt / OFFTRACK_FILTER_S;
#ifdef BENCH_HALL_TABLE_LOWER
  if (offtrack_src == 1) {
    // source 1: per-sector disturbance of the SV5 observer at the middle of each sector (independent of the
    // velocity loop gains); needs the table sensor with SV5
    if (hall_mode == 0 || hall_mode == 5 || hall_table.vel_mode < 5) return;
    if (hall_table.obs_nsec != offtrack_nsec) {
      offtrack_nsec = hall_table.obs_nsec;
      float ss, cc, ks = _constrain(hall_table.obs_dsec_t / OFFTRACK_FILTER_S, 0.0f, 0.2f);
      _sincos(hall_table.obs_dsec_el, &ss, &cc);
      offtrack_s += (2.0f * hall_table.obs_dsec * ss - offtrack_s) * ks;
      offtrack_c += (2.0f * hall_table.obs_dsec * cc - offtrack_c) * ks;
    }
  } else
#endif
  {
    offtrack_s += (2.0f * motor.current_sp * sn - offtrack_s) * k;
    offtrack_c += (2.0f * motor.current_sp * cs - offtrack_c) * k;
  }
  float cm = (motor.Ua + motor.Ub + motor.Uc) / 3.0f;
  offtrack_ua += (motor.Ua - cm - offtrack_ua) * k;
  offtrack_ub += (motor.Ub - cm - offtrack_ub) * k;
  if (offtrack_tau <= 0) return;
  // setpoint ripple = projection on the q axis (-sin, cos) of the stator vector to remove: alpha s, beta c ... signs
  // checked on the virtual bench (test_native/benchfw), mapped to the measured phases a, b (c = -a - b)
  // source 1 (true disturbance: deficit d = -sin(th) da_alpha + cos(th) da_beta, so da_alpha = -2<d sin>,
  // da_beta = 2<d cos>) has the opposite sign of source 0: the soft velocity PI answers the ripple ~180 deg late
  float sg = (offtrack_src == 1) ? -OFFTRACK_SIGN : OFFTRACK_SIGN;
  float dal = sg * offtrack_s * dt / offtrack_tau, dbe = -sg * offtrack_c * dt / offtrack_tau;
  offtrack_pa += dal; offtrack_pb += -0.5f * dal + _SQRT3_2 * dbe;  // measured - real [A], not applied yet
  // the offsets are ADC volts (~1.65 V): per-loop steps are below the float resolution, apply them by 0.1 mA steps
  // never more than OFFTRACK_MAX_A in total (a wrong correlation phase, e.g. other velocity gains, would drift away)
  if (fabsf(offtrack_da - offtrack_pa) > OFFTRACK_MAX_A || fabsf(offtrack_db - offtrack_pb) > OFFTRACK_MAX_A) {
    offtrack_pa = offtrack_pb = 0;
    return;
  }
  if (fabsf(offtrack_pa) > 1e-4f || fabsf(offtrack_pb) > 1e-4f) {
    currentSense.offset_ia += offtrack_pa / currentSense.gain_a;
    currentSense.offset_ib += offtrack_pb / currentSense.gain_b;
    offtrack_da -= offtrack_pa; offtrack_db -= offtrack_pb;
    offtrack_pa = offtrack_pb = 0;
  }
}

// XO: re-centre the current sense offsets while the motor is enabled in open loop at 0 V (DB0, MC4, MT0, ME1):
// the real current is 0 there, so the mean measured current is the offset error (drift since start-up).
static void trimOffsets() {
  if (!(motor.enabled && isOpenLoop() && motor.voltage_limit <= 0.0f)) {
    bench_io.println(F("XO: enable the motor in open loop at 0 V first (DB0, MC4, MT0, ME1)"));
    return;
  }
  const int n = 2000;
  float sa = 0, sb = 0;
  for (int k = 0; k < n; k++) {
    PhaseCurrent_s c = currentSense.getPhaseCurrents();
    sa += c.a; sb += c.b;
    delayMicroseconds(100);
  }
  sa /= n; sb /= n;
  currentSense.offset_ia += sa / currentSense.gain_a;
  currentSense.offset_ib += sb / currentSense.gain_b;
  bench_io.print(F("offset error removed [A]: a ")); bench_io.print(sa, 4);
  bench_io.print(F(" b ")); bench_io.println(sb, 4);
}

// XZS<s>[,<max mA>[,<mode>]]: zero of the current sensors measured again just before each start (ME1 from a disabled
// motor), over <s> seconds (0: off, the default), Candas1/simplefoc-work#98. The new zero is refused, and the old one
// kept, if a hall edge came during the measurement (a turning wheel makes a real current: the three phases are tied
// together) or if it moved by more than <max mA> (default 50). Mode 0: the three phases at 50 % (as our start-up on R_ds_on boards), 1: low sides
// always on (no switching, so no dead time difference between the legs), 2: 50 % corrected by the leg offsets (DS).
static float startzero_max = 0.05f;
static uint8_t startzero_mode = 0;
#ifdef HALL_A_PIN
static long hallMoves() {  // changes when a hall edge comes
#ifdef HALL_EDGE_N
  return (long)hall_edge_n;
#else
  return hall.electric_rotations * 6L + hall.electric_sector;
#endif
}
#endif
static void startZero() {
  const float half = driver.voltage_limit / 2;
  float u[3] = {half, half, half};
  if (startzero_mode == 1) u[0] = u[1] = u[2] = 0;
#ifdef BENCH_LEG_COMP
  if (startzero_mode == 2) for (int k = 0; k < 3; k++) u[k] += motor.leg_offset[k];
#endif
#ifdef HALL_A_PIN
  const long edges = hallMoves();
#endif
  driver.enable();
  driver.setPwm(u[0], u[1], u[2]);
  _delay(10);  // first conversions with the driver on (#94), and the end of the current the driver found
  const int n = max(1, (int)(startzero_s * 1000.0f));
  float sa = 0, sb = 0, sc = 0;
  for (int k = 0; k < n; k++) {
    PhaseCurrent_s c = currentSense.getPhaseCurrents();
    sa += c.a; sb += c.b; sc += c.c;  // c 0 with two sensors
    _delay(1);
  }
  driver.setPwm(0, 0, 0);
  driver.disable();
  sa /= n; sb /= n; sc /= n;
  bench_io.print(F("start zero, error found [A]: a ")); bench_io.print(sa, 4);
  bench_io.print(F(" b ")); bench_io.print(sb, 4);
  if (_isset(currentSense.pinC)) { bench_io.print(F(" c ")); bench_io.print(sc, 4); }
#ifdef HALL_A_PIN
  if (hallMoves() != edges) { bench_io.println(F(" REFUSED, the wheel turns")); return; }
#endif
  if (!(fabsf(sa) <= startzero_max && fabsf(sb) <= startzero_max && fabsf(sc) <= startzero_max)) { bench_io.println(F(" REFUSED, too far")); return; }
  currentSense.offset_ia += sa / currentSense.gain_a;
  currentSense.offset_ib += sb / currentSense.gain_b;
  if (_isset(currentSense.pinC)) currentSense.offset_ic += sc / currentSense.gain_c;
  bench_io.println(F(" removed"));
}

// XZ: replay the library start-up calibration (LowsideCurrentSense::calibrateOffsets, private, copied here) with the
// motor disabled: driver enabled, all phases at 50 %, 2000 reads 1 ms apart, then driver disabled again (#84). Tells
// whether the offset error seen at 0 V just after start-up comes from the method or from the start-up moment.
// XZ1: the same, after the ADC self-calibration of the library start-up (HAL_ADCEx_Calibration_Start, timers paused,
// injected conversions restarted as _driverSyncLowSide does). XZR: MCU reset (motor disabled, all STM32), for recal_test.py.
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
static void bkpAccess();
#endif
static void replayCalibration(const char* arg) {
  if (motor.enabled) {
    bench_io.println(F("XZ: disable the motor first (ME0)"));
    return;
  }
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  if (arg[0] == 'P') {
    bkpAccess();
    BKP->DR1 = (uint16_t)atoi(arg + 1);
    bench_io.print(F("XZP: replay point after the next reset ")); bench_io.println((int)BKP->DR1);
    return;
  }
#endif
  if (arg[0] == 'R') {
#if defined(ARDUINO_ARCH_STM32) && !defined(BENCH_SIMULATOR)
    bench_io.println(F("XZR: reset"));
    _delay(50);
    NVIC_SystemReset();
#else
    bench_io.println(F("XZR: not in this build"));
    return;
#endif
  }
  if (arg[0] == '1') {
#if defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
    ADC_HandleTypeDef* h = ((Stm32CurrentSenseParams*)currentSense.params)->adc_handle;
    const bool it = h->Instance->CR1 & ADC_CR1_JEOCIE;
    stm32_pause((STM32DriverParams*)driver.params);
    const int st = HAL_ADCEx_Calibration_Start(h);
    const int st2 = it ? HAL_ADCEx_InjectedStart_IT(h) : HAL_ADCEx_InjectedStart(h);
    stm32_resume((STM32DriverParams*)driver.params);
    bench_io.print(F("XZ1: ADC self-calibration status ")); bench_io.print(st);
    bench_io.print(F(", injected restart ")); bench_io.println(st2);
#else
    bench_io.println(F("XZ1: no ADC self-calibration in this build, offsets only"));
#endif
  }
  const float oa = currentSense.offset_ia, ob = currentSense.offset_ib;
  driver.enable();
  driver.setPwm(driver.voltage_limit / 2, driver.voltage_limit / 2, driver.voltage_limit / 2);
  const int n = 2000;
  float sa = 0, sb = 0;
  // as the library since #94: wait for the first conversion with the driver enabled (before it, the first reading is
  // the last conversion with the MOSFETs off; seen on the virtual bench with BENCH_CALIB_SAMPLES: 1 reading at +7 A,
  // +3.7 mA on the mean)
  _delay(10);
#ifdef BENCH_CALIB_SAMPLES
  cal_source = 1;
#endif
  for (int k = 0; k < n; k++) {
    _startADC3PinConversionLowSide();
    const float va = _readADCVoltageLowSide(currentSense.pinA, currentSense.params);
    const float vb = _readADCVoltageLowSide(currentSense.pinB, currentSense.params);
    sa += va;
    sb += vb;
#ifdef BENCH_CALIB_SAMPLES
    simplefoc_calibration_sample(k, va, vb, 0);
#endif
    _delay(1);
  }
#ifdef BENCH_CALIB_SAMPLES
  cal_source = 0;
#endif
  driver.setPwm(0, 0, 0);
  driver.disable();
  currentSense.offset_ia = sa / n;
  currentSense.offset_ib = sb / n;
  // i = (v - offset) * gain: the measured currents move by -(new - old) * gain
  bench_io.print(F("XZ: offsets recalibrated, measured currents shifted [A]: a "));
  bench_io.print(-(currentSense.offset_ia - oa) * currentSense.gain_a, 4);
  bench_io.print(F(" b ")); bench_io.println(-(currentSense.offset_ib - ob) * currentSense.gain_b, 4);
}

#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
// #84 bisection: XZP<n> stores n in the backup register BKP DR1 (kept through an MCU reset); the setup then replays
// the offset calibration at point n (1 right after the library calibration, 5 after observer.init, 6 after hall.init,
// 7 after the hall interrupts, 2 before motor.init, 3 after motor.init, 4 end of setup, 0 none). One firmware for all points: XZP<n> then XZR.
static void bkpAccess() {
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_RCC_BKP_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
}
static int recalPoint() { bkpAccess(); return (int)(BKP->DR1 & 0xFF); }
static void recalAt(int point) {
  if (recalPoint() != point) return;
  const bool was = motor.enabled;
  if (was) motor.disable();
  replayCalibration("");
  if (was) motor.enable();
}
#endif

// Voltage given to the observer (XV<Ud>,<i0>, board and virtual bench): the commanded Ualpha/Ubeta plus the dead-time
// compensation the library added minus the commutation loss of the inverter (physical shape, as measured by
// tools/charac_run.py: Ud (1 - i0 / (2|i|)) above i0, Ud |i| / (2 i0) below), per phase from the current setpoint.
// The flux observer integrates u - R i: at low speed the back-EMF (0.324 V per rad/s) is smaller than the dead-time
// error, which sets its speed floor. foc_current only, observer in parallel (not linked).
static float obsv_ud = 0, obsv_i0 = 0.09f;
static void observerUpdate() {
  if (obsv_ud <= 0 || motor.torque_controller != TorqueControlType::foc_current) { observer.update(); return; }
  float s, c;
  _sincos(motor.electrical_angle, &s, &c);  // angle of the last setPhaseVoltage (loopFOC runs after)
  // current setpoint of the last loopFOC (the library's deadtime_comp_current is only updated with the compensation on)
  DQCurrent_s q; q.d = 0; q.q = motor.current_sp;
  float i[3];
  i[0] = c * q.d - s * q.q;
  const float ib = s * q.d + c * q.q;
  i[1] = -0.5f * i[0] + _SQRT3_2 * ib;
  i[2] = -i[0] - i[1];
  float dv[3];
  for (int x = 0; x < 3; x++) {
    const float a = fabsf(i[x]);
    const float loss = obsv_ud * (a > obsv_i0 ? 1.0f - obsv_i0 / (2.0f * a) : a / (2.0f * obsv_i0));
    dv[x] = i[x] >= 0 ? -loss : loss;
#ifndef BENCH_NO_DEADTIME
    if (motor.deadtime_compensation > 0 && motor.motor_status == FOCMotorStatus::motor_ready) {  // as setPhaseVoltage
      const float D = motor.deadtime_compensation;
      if (motor.deadtime_comp_threshold < 0) {  // physical shape (env dt_*_shape, patches/dt-physical-shape.patch)
        const float k = -motor.deadtime_comp_threshold;
        const float v = a > k ? D * (1.0f - k / (2.0f * a)) : D * a / (2.0f * k);
        dv[x] += i[x] >= 0 ? v : -v;
      } else {  // linear ramp of the library
        const float th = motor.deadtime_comp_threshold > 0 ? motor.deadtime_comp_threshold : 1e-3f;
        dv[x] += _constrain(i[x] * D / th, -D, D);
      }
    }
#endif
  }
  const float ua = motor.Ualpha, ub = motor.Ubeta;
  motor.Ualpha = ua + (2 * dv[0] - dv[1] - dv[2]) / 3.0f;
  motor.Ubeta = ub + (dv[1] - dv[2]) * _1_SQRT3;
  observer.update();
  motor.Ualpha = ua; motor.Ubeta = ub;
}

#if defined(STM32F1xx)
// XN<pre>,<smp>: ADC clock divider (2, 4, 6, 8 -> RCC ADCPRE) and sample time code (0..7: 1.5, 7.5, 13.5, 28.5, 41.5,
// 55.5, 71.5, 239.5 cycles) of the injected channels (current sense) of ADC1 and ADC2; XN: print. Motor disabled only
// (a change during a conversion may give one wrong sample). The offsets are not re-calibrated (XO). #67 step 4, #64.
static void adcSettings(char* arg) {
  static const char* const smp_txt[8] = {"1.5", "7.5", "13.5", "28.5", "41.5", "55.5", "71.5", "239.5"};
  ADC_TypeDef* const adcs[2] = {ADC1, ADC2};
  if (hasArg(arg)) {
    if (motor.enabled) { bench_io.println(F("Disable the motor first (ME0)")); return; }
    const int pre = atoi(arg);
    const char* c2 = strchr(arg, ',');
    const int smp = c2 ? atoi(c2 + 1) : -1;
    if (pre != 2 && pre != 4 && pre != 6 && pre != 8) { bench_io.println(F("divider: 2, 4, 6 or 8")); return; }
    if (c2 && (smp < 0 || smp > 7)) { bench_io.println(F("sample time code: 0..7")); return; }
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_ADCPRE) | ((uint32_t)(pre / 2 - 1) << RCC_CFGR_ADCPRE_Pos);
    if (smp >= 0) {
      for (ADC_TypeDef* adc : adcs) {
        const uint32_t jsqr = adc->JSQR;
        const int jl = (jsqr >> 20) & 3;  // JL + 1 conversions, in JSQ4-JL .. JSQ4
        for (int k = 3 - jl; k <= 3; k++) {
          const int ch = (jsqr >> (5 * k)) & 0x1F;
          if (ch >= 16) continue;  // internal channels (VREFINT, #106) keep their own sample time
          if (ch >= 10) adc->SMPR1 = (adc->SMPR1 & ~(7u << (3 * (ch - 10)))) | ((uint32_t)smp << (3 * (ch - 10)));
          else adc->SMPR2 = (adc->SMPR2 & ~(7u << (3 * ch))) | ((uint32_t)smp << (3 * ch));
        }
      }
    }
  }
  const uint32_t pre_now = 2 * (((RCC->CFGR & RCC_CFGR_ADCPRE) >> RCC_CFGR_ADCPRE_Pos) + 1);
  bench_io.print(F("ADC clock [MHz]: ")); bench_io.print(HAL_RCC_GetPCLK2Freq() / pre_now / 1e6f, 2);
  bench_io.print(F(" (/")); bench_io.print(pre_now); bench_io.println(F(")"));
  for (int a = 0; a < 2; a++) {
    ADC_TypeDef* adc = adcs[a];
    const uint32_t jsqr = adc->JSQR;
    const int jl = (jsqr >> 20) & 3;
    bench_io.print(F("ADC")); bench_io.print(a + 1); bench_io.print(F(" injected:"));
    if (!(adc->CR2 & ADC_CR2_ADON)) { bench_io.println(F(" off")); continue; }
    for (int k = 3 - jl; k <= 3; k++) {
      const int ch = (jsqr >> (5 * k)) & 0x1F;
      const uint32_t code = ch >= 10 ? (adc->SMPR1 >> (3 * (ch - 10))) & 7 : (adc->SMPR2 >> (3 * ch)) & 7;
      bench_io.print(F(" ch")); bench_io.print(ch); bench_io.print(F(" ")); bench_io.print(smp_txt[code]);
      bench_io.print(F(" cycles"));
    }
    bench_io.println();
  }
}
#endif

// pyOCD writes DEMCR = 0 when it disconnects (resume on disconnect, e.g. after a board_mem read): TRCENA off stops
// the DWT cycle counter, and the STM32 core's delayMicroseconds() (a CYCCNT loop) then never returns (#110: XM hung
// in the inductance step, XO the same). Restart the counter before the X commands that use it.
static void dwtOn() {
#if defined(ARDUINO_ARCH_STM32) && !defined(BENCH_SIMULATOR)
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
#endif
}

// #110: per-phase dead-time compensation during XM only (characteriseMotor does not run loopFOC, so the library
// compensation has no current direction). Each phase voltage gets sign(i_k) * P * tanh(|i_k| / Ic), with i_k estimated
// from the commanded phase voltage (phase-to-neutral = u_k - mean) divided by R. P, Ic per phase: ESC1 fit of the
// 20/12 sweep without the module (P 0.218 V, Ic 0.493 A, rms 4.6 mV); not the composite curve (0.287 / 0.69).
#ifndef BENCH_XM_DT_P
#define BENCH_XM_DT_P 0.0f    // 0 = off; XQ<P>,<Ic>[,<R>] sets it at run time
#endif
#ifndef BENCH_XM_DT_IC
#define BENCH_XM_DT_IC 0.493f
#endif
#ifndef BENCH_XM_DT_R
#define BENCH_XM_DT_R 0.16f
#endif
static float xm_dt_p = BENCH_XM_DT_P, xm_dt_ic = BENCH_XM_DT_IC, xm_dt_r = BENCH_XM_DT_R;
static int xm_dt_shape = 0;  // 0 tanh (physical shape), 1 linear ramp P * clamp(i / Ic) as the library compensation (#7)

class XmCompDriver : public BLDCDriver {
 public:
  BLDCDriver* d = nullptr;
  void wrap(BLDCDriver* real) {
    d = real;
    pwm_frequency = d->pwm_frequency;
    voltage_power_supply = d->voltage_power_supply;
    voltage_limit = d->voltage_limit;
    initialized = d->initialized;
    params = d->params;
    enable_active_high = d->enable_active_high;
  }
  int init() override { return d->init(); }
  void enable() override { d->enable(); }
  void disable() override { d->disable(); }
  void setPhaseState(PhaseState sa, PhaseState sb, PhaseState sc) override { d->setPhaseState(sa, sb, sc); }
  void setPwm(float Ua, float Ub, float Uc) override {
    float u[3] = {Ua, Ub, Uc};
    float m = (Ua + Ub + Uc) / 3.0f;
    for (int k = 0; k < 3; k++) {
      float i = (u[k] - m) / xm_dt_r;
      float g = xm_dt_shape ? fminf(fabsf(i) / xm_dt_ic, 1.0f) : tanhf(fabsf(i) / xm_dt_ic);
      u[k] += copysignf(xm_dt_p * g, i);
    }
    d->setPwm(u[0], u[1], u[2]);
    dc_a = d->dc_a; dc_b = d->dc_b; dc_c = d->dc_c;
  }
};
static XmCompDriver xm_comp_driver;
// #110 XU repetitions: max cycles per axis (0: 0.4 s worth) and auto-stop tolerance (0: off), set by XE<max>[,<tol>]
static int xu_maxcyc = 0;
static float xu_tol = 0.0f;
static float xu_sim_proc_us = 0.0f;
// #110 XX: read window of each relay half, as fractions of the previous half of the same sign (virtual bench: XXW)
static float xx_w0 = 0.25f, xx_w1 = 0.6f;
static long xx_ms = 100;  // XX run length [ms] (XXW 3rd argument)  // virtual bench: MCU time of the per-half step [us] (XE 3rd argument)

static void doSafety(char* cmd) {
  dwtOn();
  switch (cmd[0]) {
    case 'T': if (hasArg(cmd + 1)) run_timeout_s = (uint32_t)atol(cmd + 1); break;
    case 'I': if (hasArg(cmd + 1)) overcurrent_a = (float)atof(cmd + 1); break;
    case 'S': if (hasArg(cmd + 1)) overspeed_rad_s = (float)atof(cmd + 1); break;  // XS8: overspeed cut [rad/s], 0 = off
    case 'H': if (hasArg(cmd + 1)) heartbeat_on = atoi(cmd + 1) ? 1 : 0; break;
    case 'C': fault = 0; break;
    case 'F': if (hasArg(cmd + 1)) friction_ff_a = (float)atof(cmd + 1); break;  // XF0.3: friction feed-forward [A]
    case 'J':  // XJ0.5: d axis current target [A] in closed loop foc_current, within the current limit (0 when disabled)
      if (hasArg(cmd + 1)) id_target_a = _constrain((float)atof(cmd + 1), -motor.current_limit, motor.current_limit);
      bench_io.print(F("id target [A]: ")); bench_io.println(id_target_a, 3);
      return;
    case 'M': {  // XM<volt>[,<comp V>]: characteriseMotor(volt) as the SimpleFOC command MFP, optionally with the
                 // dead-time compensation forced along +d (the measurement only applies positive d voltages; loopFOC,
                 // which normally gives the current direction, does not run during the measurement).
                 // Run from ME0 only: XM switches the driver on at 0 V for the measurement and off again (enabled
                 // without an aligned sensor, the firmware is in open loop and holds a static vector before XM).
                 // The voltage must be given (no default: 0.8 V is ~5 A in 0.155 Ohm).
      if (!hasArg(cmd + 1)) { bench_io.println(F("XM: give the voltage, e.g. XM0.3")); return; }
      if (motor.enabled) { bench_io.println(F("XM: disable the motor first (ME0), XM switches the driver on itself")); return; }
      float v = (float)atof(cmd + 1);
      if (!(v > 0.0f && v <= FOC_VOLTAGE_LIMIT)) { bench_io.println(F("XM: voltage out of range")); return; }
      const char* c2 = strchr(cmd + 1, ',');
      float comp = c2 ? (float)atof(c2 + 1) : 0.0f;
#ifndef BENCH_NO_DEADTIME
      float comp_prev = motor.deadtime_compensation;
      motor.deadtime_compensation = comp;
      motor.deadtime_comp_current = {10.0f, 0.0f};
#else
      if (comp != 0.0f) bench_io.println(F("no dead-time compensation in this build: measured without"));
#endif
      // characteriseMotor() clips the voltage to motor.voltage_limit, which is the open loop voltage (0.3 V) in
      // open loop voltage mode: the asked voltage is used for the measurement only, then the limit is restored
      float vlim_prev = motor.voltage_limit;
      motor.voltage_limit = v;
      bench_io.print(F("characterise: Ud [V] ")); bench_io.println(v, 3);
      BLDCDriver* drv_prev = motor.driver;
      if (xm_dt_p > 0.0f) {                   // per-phase tanh compensation (XQ), forced comp above stays as given
        xm_comp_driver.wrap(drv_prev);
        motor.driver = &xm_comp_driver;
        bench_io.print(F("characterise: per-phase comp P [V] ")); bench_io.print(xm_dt_p, 3);
        bench_io.print(F(", Ic [A] ")); bench_io.print(xm_dt_ic, 3);
        bench_io.print(F(", R [Ohm] ")); bench_io.println(xm_dt_r, 3);
      }
      motor.enable();                         // driver on, 0 V
      bench_io.print(F("characterise: el. angle [rad] ")); bench_io.println(motor.electricalAngle(), 3);
      int res = motor.characteriseMotor(v);   // BLDCMotor: correction factor 1.5, as MFP (1.0 with the #110 fix)
      motor.disable();
      motor.driver = drv_prev;
      motor.voltage_limit = vlim_prev;
#ifndef BENCH_NO_DEADTIME
      motor.deadtime_compensation = comp_prev;
#endif
      bench_io.print(F("characterise: result ")); bench_io.print(res);
      bench_io.print(F(", R [Ohm] ")); bench_io.print(motor.phase_resistance, 4);
      bench_io.print(F(", Ld [mH] ")); bench_io.print(motor.axis_inductance.d * 1000.0f, 4);
      bench_io.print(F(", Lq [mH] ")); bench_io.println(motor.axis_inductance.q * 1000.0f, 4);
      return;
    }
    case 'Q':  // XQ<P>,<Ic>[,<R>[,<shape>]]: per-phase dead-time compensation used by XM (#110), shape 0 tanh, 1 ramp;
               // XQ0 off, XQ print (Commander line max 19 characters: XQ.221,.483,.16,1)
      if (hasArg(cmd + 1)) {
        float p = (float)atof(cmd + 1);
        const char* c2 = strchr(cmd + 1, ',');
        const char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
        float ic = c2 ? (float)atof(c2 + 1) : xm_dt_ic;
        float r = c3 ? (float)atof(c3 + 1) : xm_dt_r;
        const char* c4 = c3 ? strchr(c3 + 1, ',') : nullptr;
        if (c4) xm_dt_shape = atoi(c4 + 1) ? 1 : 0;
        if (p >= 0.0f && p <= 0.5f && ic > 0.0f && r > 0.0f) { xm_dt_p = p; xm_dt_ic = ic; xm_dt_r = r; }
        else bench_io.println(F("XQ: out of range (P 0..0.5 V, Ic > 0, R > 0)"));
      }
      bench_io.print(F("XM per-phase comp P [V] ")); bench_io.print(xm_dt_p, 3);
      bench_io.print(F(", Ic [A] ")); bench_io.print(xm_dt_ic, 3);
      bench_io.print(F(", R [Ohm] ")); bench_io.print(xm_dt_r, 3);
      bench_io.println(xm_dt_shape ? F(", ramp") : F(", tanh"));
      return;
#ifdef BENCH_CHARAC_3PT
    case 'W': {  // XW<volt>[,<tol>[,<from>[,<rel>]]]: resistance only with the 3-point ramp (library bench/characterise-3pt, #110), from ME0.
                 // Ramp to <volt> in 100 steps, stops at motor.current_limit; prints the 3 points, both slopes, the
                 // verdict, R, the intercept (dead-time drop) and the max current. tol: slope agreement (default 0.05).
      if (!hasArg(cmd + 1)) { bench_io.println(F("XW: give the voltage, e.g. XW0.6")); return; }
      if (motor.enabled) { bench_io.println(F("XW: disable the motor first (ME0)")); return; }
      float v = (float)atof(cmd + 1);
      if (!(v > 0.0f && v <= FOC_VOLTAGE_LIMIT)) { bench_io.println(F("XW: voltage out of range")); return; }
      // optional: ,<tol>,<measure from V>,<min intercept / V1> (measure from: points only above it, 0 = upper half) (each kept for the next XW; Commander line max 19 chars)
      const char* c2 = strchr(cmd + 1, ',');
      const char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
      const char* c4 = c3 ? strchr(c3 + 1, ',') : nullptr;
      if (c2) motor.characterise_slope_tolerance = (float)atof(c2 + 1);
      if (c3) motor.characterise_measure_from = (float)atof(c3 + 1);
      if (c4) motor.characterise_min_intercept_ratio = (float)atof(c4 + 1);
      float vlim_prev = motor.voltage_limit, r_prev = motor.phase_resistance;
      motor.voltage_limit = v;
      bench_io.print(F("characterise R: Ud [V] ")); bench_io.print(v, 3);
      bench_io.print(F(", current limit [A] ")); bench_io.print(motor.current_limit, 2);
      bench_io.print(F(", tolerance ")); bench_io.print(motor.characterise_slope_tolerance, 3);
      bench_io.print(F(", measure from [V] ")); bench_io.print(motor.characterise_measure_from, 3);
      bench_io.print(F(", min intercept/V1 ")); bench_io.println(motor.characterise_min_intercept_ratio, 2);
      motor.characterise_r_only = true;
      motor.enable();
      int res = motor.characteriseMotor(v);
      motor.disable();
      motor.characterise_r_only = false;
      motor.voltage_limit = vlim_prev;
      bench_io.print(F("characterise R: result ")); bench_io.print(res);
      bench_io.print(F(", R [Ohm] ")); bench_io.println(motor.phase_resistance, 4);
      motor.phase_resistance = r_prev;  // measurement only: the firmware keeps its R
      return;
    }
#endif
#ifdef BENCH_SIMULATOR
    case 'Y': {  // XY<Vsq>[,<Ibias>[,<periods>]]: MESC-style inductance (virtual bench study, #110), from ME0.
                 // d voltage raised until id >= Ibias (default 1.5 A, above the dead-time knee), then a +-Vsq square
                 // wave on top of it, <periods> PWM periods per half (default 1), first on d (Ld) then on q (Lq),
                 // 400 cycles each. L = 2 Vsq t_half / (mean rise - mean fall): R, back-EMF and the dead-time drop
                 // are the same in both halves (current never crosses zero) and cancel. Sim only: the delays are
                 // exact multiples of the PWM period here, not on an MCU.
      if (!hasArg(cmd + 1)) { bench_io.println(F("XY: give the square voltage, e.g. XY0.5")); return; }
      if (motor.enabled) { bench_io.println(F("XY: disable the motor first (ME0)")); return; }
      float vsq = (float)atof(cmd + 1);
      const char* c2 = strchr(cmd + 1, ',');
      const char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
      float ib = c2 ? (float)atof(c2 + 1) : 1.5f;
      int np = c3 ? atoi(c3 + 1) : 1;
      if (!(vsq > 0.0f && vsq <= 3.0f && ib > 0.0f && ib <= motor.current_limit && np >= 1 && np <= 20)) {
        bench_io.println(F("XY: out of range (Vsq 0..3 V, Ibias 0..current limit, periods 1..20)")); return;
      }
      float vlim_prev = motor.voltage_limit;
      motor.voltage_limit = FOC_VOLTAGE_LIMIT;
      motor.enable();
      float th = motor.electricalAngle();
      auto dq = [&]() { return motor.current_sense->getDQCurrents(
                          motor.current_sense->getABCurrents(motor.current_sense->getPhaseCurrents()), th); };
      float ub = 0.0f;
      DQCurrent_s c = {0, 0};
      while (ub < 3.0f) { motor.setPhaseVoltage(0, ub, th); _delay(1); c = dq(); if (c.d >= ib) break; ub += 0.002f; }
      _delay(20);
      bench_io.print(F("XY: bias Ud [V] ")); bench_io.print(ub, 3); bench_io.print(F(", id [A] ")); bench_io.println(dq().d, 3);
      unsigned int th_us = (unsigned int)(np * 1000000L / BENCH_PWM_FREQUENCY);
      float L[2] = {0, 0};
      for (int ax = 0; ax < 2 && ub < 3.0f; ax++) {
        const int N = 400;
        float up = 0, dn = 0;
        // the new duty applies from the next PWM period and the current is sampled once per period: each read is
        // taken one period after the switch, i.e. at the true start / end of each half of the applied square
        unsigned int t1 = 1000000L / BENCH_PWM_FREQUENCY, trest = th_us - t1;
        DQCurrent_s a0 = {0, 0};
        for (int k = 0; k <= N; k++) {
          motor.setPhaseVoltage(ax ? vsq : 0.0f, ub + (ax ? 0.0f : vsq), th); delayMicroseconds(t1);
          DQCurrent_s a = dq(); if (trest) delayMicroseconds(trest);
          if (k > 0) dn += ax ? (a.q - a0.q) : (a.d - a0.d);
          if (k == N) break;
          motor.setPhaseVoltage(ax ? -vsq : 0.0f, ub - (ax ? 0.0f : vsq), th); delayMicroseconds(t1);
          a0 = dq(); if (trest) delayMicroseconds(trest);
          up += ax ? (a0.q - a.q) : (a0.d - a.d);
        }
        float swing = (up - dn) / N;
        L[ax] = swing > 0.0f ? 2.0f * vsq * th_us * 1e-6f / swing : 0.0f;
        motor.setPhaseVoltage(0, ub, th); _delay(5);
      }
      motor.setPhaseVoltage(0, 0, th);
      motor.disable();
      motor.voltage_limit = vlim_prev;
      bench_io.print(F("XY: Vsq [V] ")); bench_io.print(vsq, 3); bench_io.print(F(", half [us] ")); bench_io.print(th_us);
      bench_io.print(F(", Ld [mH] ")); bench_io.print(L[0] * 1000.0f, 4); bench_io.print(F(", Lq [mH] ")); bench_io.println(L[1] * 1000.0f, 4);
      return;
    }
#endif
#if defined(BENCH_SIMULATOR) || defined(BENCH_ZIGZAG_L)
    case 'E':  // XE<max cycles>[,<tol>]: XU repetitions per axis (0 = 0.4 s worth) and auto stop (stop when two
               // successive 16-cycle checks of the estimate agree within tol, e.g. 0.005; 0 = off). XE prints.
      if (hasArg(cmd + 1)) {
        xu_maxcyc = atoi(cmd + 1);
        const char* c2 = strchr(cmd + 1, ',');
        if (c2) xu_tol = (float)atof(c2 + 1);
        const char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
        if (c3) xu_sim_proc_us = (float)atof(c3 + 1);
      }
      bench_io.print(F("XU max cycles ")); bench_io.print(xu_maxcyc); bench_io.print(F(", auto stop tol ")); bench_io.println(xu_tol, 4);
      return;
    case 'U': {  // XU<Ub>,<dV>,<half us>[,<read delay us>]: zigzag inductance with plain delays, no PWM sync (#110), from ME0.
                 // Plateau on d (voltage mode, as characteriseMotor): Ub > 0 voltage [V]; Ub < 0 voltage raised until
                 // id >= -Ub [A]; Ub = 0 the R ramp stop point (raised until id >= current_limit). The plateau voltage
                 // never exceeds 4 x V_dt (V_dt = DEAD_ZONE x bench_supply_v, 0.96 V on the ESC1).
                 // Then +-dV square on top (dV < 0: fraction of the plateau voltage), d first (Ld) then q (Lq), each
                 // half <half us> (>= 100) long; the current is read every 10 us from 80 us after the switch to the end
                 // of the half, slope by least squares against micros(); L = 2 dV / (slope up - slope down); ~0.4 s
                 // per axis. Blocking: the bench overcurrent cut does not run, so XU stops itself (driver off) when
                 // |i| > 1.3 x current_limit.
      if (!hasArg(cmd + 1)) { bench_io.println(F("XU: XU<Ub or -Ibias or 0>,<dV>,<half us>")); return; }
      if (motor.enabled) { bench_io.println(F("XU: disable the motor first (ME0)")); return; }
      float ub = (float)atof(cmd + 1);
      const char* c2 = strchr(cmd + 1, ',');
      const char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
      const char* c4 = c3 ? strchr(c3 + 1, ',') : nullptr;
      float dv = c2 ? (float)atof(c2 + 1) : -0.25f;
      long hu = c3 ? atol(c3 + 1) : 110;
      long step = c4 ? atol(c4 + 1) : 10;  // optional: delay between reads [us] (the read itself adds its own time)
      if (step < 0 || step > 1000) step = 10;
      const float ucap = 4.0f * DEAD_ZONE * bench_supply_v;
      const float itrip = 1.3f * motor.current_limit;
      if (!(ub <= ucap && ub >= -motor.current_limit && dv != 0.0f && dv <= 1.0f && dv >= -0.5f && hu >= 100 && hu <= 20000)) {
        bench_io.print(F("XU: out of range (Ub <= ")); bench_io.print(ucap, 2);
        bench_io.println(F(" V or -Ibias >= -current limit, dV -0.5..1, half 100..20000 us)")); return;
      }
      float vlim_prev = motor.voltage_limit;
      motor.voltage_limit = ucap + (dv > 0 ? dv : 0.5f * ucap);
      motor.enable();
      float th = motor.electricalAngle();
      auto dq = [&]() { return motor.current_sense->getDQCurrents(
                          motor.current_sense->getABCurrents(motor.current_sense->getPhaseCurrents()), th); };
      bool trip = false;
      if (ub <= 0.0f) {
        float it = ub < 0.0f ? -ub : motor.current_limit; ub = 0.0f;
        while (ub < ucap) { motor.setPhaseVoltage(0, ub, th); _delay(1); DQCurrent_s c = dq();
                            if (fabsf(c.d) > itrip) { trip = true; break; } if (c.d >= it) break; ub += 0.002f; }
      } else {
        for (float u = 0.0f; u < ub && !trip; u += 0.002f) { motor.setPhaseVoltage(0, u, th); _delay(1); trip = fabsf(dq().d) > itrip; }
      }
      if (!trip) { motor.setPhaseVoltage(0, ub, th); _delay(20); }
      if (dv < 0.0f) dv = -dv * ub;  // fraction of the plateau voltage
      float id0 = 0; for (int k = 0; k < 20 && !trip; k++) { id0 += dq().d; delayMicroseconds(97); } id0 /= 20;
      if (fabsf(id0) > itrip) trip = true;
      bench_io.print(F("XU: plateau Ud [V] ")); bench_io.print(ub, 3); bench_io.print(F(", id [A] ")); bench_io.print(id0, 3);
      bench_io.print(F(", dV [V] ")); bench_io.println(dv, 3);
      // per half: reads kept, then least squares on centred time u (ms): line i = a + b u, and parabola
      // i = a + b u + c u^2 (curvature). Correction of the long-half bias (the current bends towards its final
      // value, slope R/L): (1) R_inc (motor.phase_resistance, e.g. the 3-point ramp slope) x mean current of the
      // reads in each half: L = (2 dV - R (i_up - i_dn)) / (b_up - b_dn); (2) exponential from the curvature,
      // no R needed: tau = -(b_up - b_dn) / (2 (c_up - c_dn)), L = 2 dV / ((b_up - b_dn) + (i_up - i_dn) / tau).
      float L[2] = {0, 0}, LR[2] = {0, 0}, LE[2] = {0, 0}, TAU[2] = {0, 0}, imin = 1e9f, imax = -1e9f;
      const long skip = 80;
      const float rinc = _isset(motor.phase_resistance) ? motor.phase_resistance : 0.0f;
      int N = xu_maxcyc > 0 ? xu_maxcyc : (int)(400000L / (2 * hu)); if (N < 20) N = 20;
      long nreads = 0;
      float LB[2] = {0, 0}; int NC[2] = {0, 0}; unsigned long TU[2] = {0, 0}; bool EX[2] = {false, false};
      for (int ax = 0; ax < 2 && !trip; ax++) {
        double sb[2] = {0, 0}, sc[2] = {0, 0}, sm[2] = {0, 0}; int nh[2] = {0, 0}, nc[2] = {0, 0};
        // blocks of 16 cycles: slope gap bw_b and curvature gap cw_b per block -> standard errors.
        // best estimate: exponential when the curvature is significant (|mean cw| > 3 SE, at least 4 blocks) and
        // (H - 80 us) / tau >= 0.3, else the straight line. Auto stop (xu_tol > 0): SE(bw) / bw <= tol and, when the
        // exponential is used, SE(cw) / |cw| <= 5 tol.
        double bS = 0, bS2 = 0, cS = 0, cS2 = 0; int nb = 0;
        double bb[2] = {0, 0}, cb[2] = {0, 0}; int nbh[2] = {0, 0}, ncb[2] = {0, 0};
        bool use_exp = false;
        auto best = [&]() -> float {
          use_exp = false;
          if (!(nh[0] && nh[1])) return 0.0f;
          double bw = (sb[0] / nh[0] - sb[1] / nh[1]) * 1e3, dm = sm[0] / nh[0] - sm[1] / nh[1];
          if (bw <= 0) return 0.0f;
          if (nc[0] && nc[1] && nb >= 4) {
            double cw = (sc[0] / nc[0] - sc[1] / nc[1]) * 1e6;
            double cm = cS / nb, cse = sqrt(fmax(cS2 / nb - cm * cm, 0.0) / (nb - 1)) * 1e6;
            double tau = cw < 0 ? -bw / (2.0 * cw) : 0.0;
            if (tau > 0 && fabs(cw) > 3.0 * cse && (hu - skip) * 1e-6 / tau >= 0.3 && bw + dm / tau > 0) {
              use_exp = true;
              return 2.0f * dv / (bw + dm / tau);
            }
          }
          return 2.0f * dv / bw;
        };
        auto converged = [&]() -> bool {
          if (nb < 4) return false;
          double bm = bS / nb, bse = sqrt(fmax(bS2 / nb - bm * bm, 0.0) / (nb - 1));
          if (bm <= 0 || bse / bm > xu_tol) return false;
          best();
          if (!use_exp) return true;
          double cm = cS / nb, cse = sqrt(fmax(cS2 / nb - cm * cm, 0.0) / (nb - 1));
          return fabs(cm) > 0 && cse / fabs(cm) <= 5.0 * xu_tol;
        };
        unsigned long ta = micros();
        int k = 0;
        for (k = 0; k < N && !trip; k++) {
          if (k > 0 && k % 16 == 0) {  // close a block
            if (nbh[0] && nbh[1] && ncb[0] && ncb[1]) {
              double bwb = bb[0] / nbh[0] - bb[1] / nbh[1], cwb = cb[0] / ncb[0] - cb[1] / ncb[1];
              bS += bwb; bS2 += bwb * bwb; cS += cwb; cS2 += cwb * cwb; nb++;
            }
            bb[0] = bb[1] = cb[0] = cb[1] = 0; nbh[0] = nbh[1] = ncb[0] = ncb[1] = 0;
            if (xu_tol > 0.0f && converged()) break;
          }
          for (int h = 0; h < 2 && !trip; h++) {
            float sgn = h ? -dv : dv;
            motor.setPhaseVoltage(ax ? sgn : 0.0f, ub + (ax ? 0.0f : sgn), th);
            unsigned long t0 = micros();
            // running sums (O(1) per read, nothing heavy between halves: on a slow MCU the voltage stays applied
            // while the half is processed): u = time from the middle of the read window [ms], i relative to id0
            const long w0 = skip < hu / 2 ? skip : hu / 2;
            const float tmid = 0.5e-3f * (w0 + hu);
            int n = 0;
            float Su = 0, Su2 = 0, Su3 = 0, Su4 = 0, Si = 0, Siu = 0, Siu2 = 0;
            delayMicroseconds(w0);
            while ((long)(micros() - t0) < hu) {
              DQCurrent_s c = dq();
              float u = (micros() - t0) * 1e-3f - tmid, i = (ax ? c.q : c.d - id0);
              if (c.d < imin) imin = c.d;
              if (c.d > imax) imax = c.d;
              if (fabsf(c.d) > itrip || fabsf(c.q) > itrip) { trip = true; break; }
              float u2 = u * u;
              Su += u; Su2 += u2; Su3 += u2 * u; Su4 += u2 * u2; Si += i; Siu += i * u; Siu2 += i * u2; n++;
              delayMicroseconds(step);
            }
            nreads += n;
#ifdef BENCH_SIMULATOR
            if (xu_sim_proc_us > 0.0f) delayMicroseconds((unsigned int)xu_sim_proc_us);  // MCU time of the per-half step
#endif
            if (n < 3) continue;
            float dl = n * Su2 - Su * Su;
            if (dl <= 0.0f) continue;
            float bl = (n * Siu - Su * Si) / dl;                 // line slope [A/ms]
            sb[h] += bl; sm[h] += Si / n; nh[h]++; bb[h] += bl; nbh[h]++;
            if (n >= 4) {                                        // parabola i = a + b u + c u^2, c by Cramer
              float D = n * (Su2 * Su4 - Su3 * Su3) - Su * (Su * Su4 - Su3 * Su2) + Su2 * (Su * Su3 - Su2 * Su2);
              float Dc = n * (Su2 * Siu2 - Siu * Su3) - Su * (Su * Siu2 - Siu * Su2) + Si * (Su * Su3 - Su2 * Su2);
              if (fabsf(D) > 0.0f) { float cc = Dc / D; sc[h] += cc; nc[h]++; cb[h] += cc; ncb[h]++; }
            }
          }
        }
        TU[ax] = micros() - ta; NC[ax] = k; LB[ax] = best(); EX[ax] = use_exp;
        if (nh[0] && nh[1]) {
          double bw = (sb[0] / nh[0] - sb[1] / nh[1]) * 1e3;    // A/s
          double dm = sm[0] / nh[0] - sm[1] / nh[1];
          if (bw > 0) { L[ax] = 2.0f * dv / bw; LR[ax] = (2.0f * dv - rinc * dm) / bw; }
          if (nc[0] && nc[1]) {
            double cw = (sc[0] / nc[0] - sc[1] / nc[1]) * 1e6;  // A/s^2 (i = .. + c u^2)
            double tau = cw < 0 ? -bw / (2.0 * cw) : 0.0;
            TAU[ax] = tau;
            if (tau > 0 && bw + dm / tau > 0) LE[ax] = 2.0f * dv / (bw + dm / tau);
          }
        }
        if (!trip) { motor.setPhaseVoltage(0, ub, th); _delay(5); }
      }
      motor.setPhaseVoltage(0, 0, th);
      motor.disable();
      motor.voltage_limit = vlim_prev;
      if (trip) { bench_io.print(F("XU: STOPPED, current above ")); bench_io.print(itrip, 2); bench_io.println(F(" A")); }
      bench_io.print(F("XU: R-corrected (R ")); bench_io.print(rinc, 4); bench_io.print(F(") Ld [mH] ")); bench_io.print(LR[0] * 1000.0f, 5);
      bench_io.print(F(", Lq [mH] ")); bench_io.print(LR[1] * 1000.0f, 5);
      bench_io.print(F("; exp Ld [mH] ")); bench_io.print(LE[0] * 1000.0f, 5); bench_io.print(F(", Lq [mH] ")); bench_io.print(LE[1] * 1000.0f, 5);
      bench_io.print(F(", tau d/q [ms] ")); bench_io.print(TAU[0] * 1000.0f, 3); bench_io.print(F("/")); bench_io.println(TAU[1] * 1000.0f, 3);
      bench_io.print(F("XU: best Ld [mH] ")); bench_io.print(LB[0] * 1000.0f, 5); bench_io.print(F(", Lq [mH] ")); bench_io.print(LB[1] * 1000.0f, 5);
      bench_io.print(EX[0] ? F(" (exp") : F(" (line")); bench_io.print(EX[1] ? F("/exp)") : F("/line)"));
      bench_io.print(F(", cycles d/q ")); bench_io.print(NC[0]); bench_io.print(F("/")); bench_io.print(NC[1]);
      bench_io.print(F(", time d/q [ms] ")); bench_io.print(TU[0] / 1000.0f, 1); bench_io.print(F("/")); bench_io.println(TU[1] / 1000.0f, 1);
      bench_io.print(F("XU: half [us] ")); bench_io.print(hu); bench_io.print(F(", reads/half ")); bench_io.print(NC[0] + NC[1] ? (float)nreads / (2.0f * (NC[0] + NC[1])) : 0.0f, 1);
      bench_io.print(F(", id min/max [A] ")); bench_io.print(imin, 3); bench_io.print(F("/")); bench_io.print(imax, 3);
      bench_io.print(F(", Ld [mH] ")); bench_io.print(L[0] * 1000.0f, 5); bench_io.print(F(", Lq [mH] ")); bench_io.println(L[1] * 1000.0f, 5);
      return;
    }
    case 'X': {  // XX<Ic>,<dV>[,<h1 mA>[,<h2 mA>[,<ms>]]]: relay identification of the current loop (#110), from ME0.
                 // No R or L needed. d voltage raised until id >= Ic (as XU, cap 4 x V_dt): U1. Then a relay on d:
                 // U1 + dV until id >= Ic + h/2, then U1 - dV until id <= Ic - h/2 (dV < 0: fraction of U1). Runs of
                 // <ms> (default 100) after 20 ms settling: d at (Ic, h1), d at (Ic2, h2) with Ic2 = 1.5 Ic (0.6 Ic
                 // when 1.5 Ic > 0.8 current limit), then q relay around 0 A (d relay held at Ic, h1) with h1, h2.
                 // Each half (between two switches): line fit of the reads from 1/3 of the previous half of the same
                 // sign on (the current turns only after the loop delay): L = 2 dV / (slope up - slope down); loop
                 // delay = time from the switch to the crossing of the previous half's line with this one. R = slope
                 // of the mean d voltage (from the duty) over the mean d current between the two d runs (the
                 // dead-time plateau cancels if both set points are above the knee). PI proposal: crossover
                 // wc = (pi/6) / (delay + current LPF Tf) (60 deg margin), P = L wc, I = R wc.
                 // Blocking: stops itself (driver off) when |i| > 1.3 x current_limit.
      if (cmd[1] == 'W') {  // XXW<from>,<to>[,<ms>]: fit window of each half (fractions of the previous half of that sign),
                            // default run length [ms]
        if (hasArg(cmd + 2)) {
          xx_w0 = (float)atof(cmd + 2); const char* w = strchr(cmd + 2, ',');
          if (w) { xx_w1 = (float)atof(w + 1); const char* w2 = strchr(w + 1, ','); if (w2) xx_ms = _constrain(atol(w2 + 1), 10L, 2000L); }
        }
        bench_io.print(F("XX window ")); bench_io.print(xx_w0, 3); bench_io.print(F("..")); bench_io.print(xx_w1, 3);
        bench_io.print(F(", run [ms] ")); bench_io.println(xx_ms); return;
      }
      if (cmd[1] == 'C') {  // XXC<Imax>[,<Vmax>]: R and L, nothing else to give (#110 study). From ME0, blocking, trips at 1.3 Imax.
        // R: d voltage ramp, the voltages where id crosses 40/60/80/100 % of Imax are held and the current averaged;
        //    R = slope of the upper 3 points, intercept = dead-time drop; "knee" if the 2 upper slopes differ > 15 %.
        // L: zigzag +-dV around the 60 % point, d then q, line fit of each half after the loop delay with the R term;
        //    half = L/2R from a first short pass, then blocks of 16 cycles until the spread is < 2 % (max 1 s).
        if (motor.enabled) { bench_io.println(F("XXC: ME0 first")); return; }
        const char* q2 = strchr(cmd + 2, ',');
        const float imax = _constrain((float)atof(cmd + 2), 0.05f, motor.current_limit), itrip = 1.3f * imax;
        const float vmax = q2 ? (float)atof(q2 + 1) : motor.voltage_limit;
        const char* q3 = q2 ? strchr(q2 + 1, ',') : nullptr;  // optional 3rd argument: electrical angle offset [deg]
        float vlim_prev = motor.voltage_limit; motor.voltage_limit = vmax + 0.5f;
        motor.enable();
        // a multiple of 60 deg el. (one phase carries Imax, the two others -Imax/2: no phase current near zero,
        // also with the q zigzag on top); the rotor is first pulled onto it (the measure needs it aligned)
        const float th = roundf((motor.electricalAngle() + (q3 ? (float)atof(q3 + 1) * _PI / 180.0f : 0.0f)) / _PI_3) * _PI_3;
        bool trip = false;
        auto dq = [&]() { DQCurrent_s c = motor.current_sense->getDQCurrents(motor.current_sense->getABCurrents(
                            motor.current_sense->getPhaseCurrents()), th);
                          if (fabsf(c.d) > itrip || fabsf(c.q) > itrip) trip = true; return c; };
        // ramp 2 mV / 0.5 ms; the voltages where id crosses 30, 40 .. 100 % of Imax are then held and the current
        // averaged (the current is the noisy one: fit U against the averages). R from U = R I + a - b / I (dead-time
        // drop a - b / I: the switching transition shortens with the current) on the 8 points; line on the upper 5
        const int NPT = 8;
        float U[NPT], I[NPT], u = 0; int k = 0; unsigned long tr = micros(); long nr = 0;
        motor.setPhaseVoltage(0, 0, th); _delay(2); motor.current_sense->getPhaseCurrents();  // first conversion
        // align at 70 % (the rotor may swing: margin to the trip), then up to Imax
        while (!trip && u < vmax && dq().d < 0.7f * imax) { motor.setPhaseVoltage(0, u, th); _delay(1); u += 0.002f; }
        _delay(300);
        while (!trip && u < vmax && dq().d < imax) { motor.setPhaseVoltage(0, u, th); _delay(1); u += 0.002f; }
        _delay(50); tr = micros();
        while (k < NPT && !trip && u > 0) {             // ramp down, the rotor held by the current
          motor.setPhaseVoltage(0, u, th); delayMicroseconds(500); const float i = dq().d; nr++;
          while (k < NPT && i <= imax * (1.0f - 0.1f * k)) U[NPT - 1 - k++] = u;
          u -= 0.002f;
        }
        const float tread = (micros() - tr) / (float)nr - 500.0f;  // one dq read [us]
        if (k < NPT || trip) { motor.disable(); motor.voltage_limit = vlim_prev; bench_io.println(trip ? F("XXC: STOPPED") : F("XXC: Imax not reached at Vmax")); return; }
        float S[8] = {0, 0, 0, 0, 0, 0, 0, 0};  // n, I, 1/I, I2, 1/I2, U, UI, U/I
        for (int j = NPT - 1; j >= 0 && !trip; j--) {
          motor.setPhaseVoltage(0, U[j], th); _delay(20); float a = 0;
          for (int r = 0; r < 64 && !trip; r++) { a += dq().d; delayMicroseconds(100); }
          const float i = I[j] = a / 64, x = 1.0f / i;
          S[0]++; S[1] += i; S[2] += x; S[3] += i * i; S[4] += x * x; S[5] += U[j]; S[6] += U[j] * i; S[7] += U[j] * x;
        }
        const float n = S[0], Rl = (n * S[6] - S[1] * S[5]) / (n * S[3] - S[1] * S[1]), al = (S[5] - Rl * S[1]) / n;
        // U = R I + a - b/I: 3 x 3 normal equations [I, 1, -1/I], Cramer
        const float M[3][3] = {{S[3], S[1], -n}, {S[1], n, -S[2]}, {-n, -S[2], S[4]}}, y[3] = {S[6], S[5], -S[7]};
        auto det3 = [](const float m[3][3]) { return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
                                                - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]); };
        float x3[3];
        for (int c = 0; c < 3; c++) { float Mc[3][3]; for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) Mc[a][b] = b == c ? y[a] : M[a][b]; x3[c] = det3(Mc) / det3(M); }
        // the curved model only when needed and plausible; needed but implausible = knee deeper than Imax
        float e2 = 0, e3 = 0;
        for (int j = 0; j < NPT; j++) { const float r2 = U[j] - Rl * I[j] - al, r3 = U[j] - x3[0] * I[j] - x3[1] + x3[2] / I[j]; e2 += r2 * r2; e3 += r3 * r3; }
        // curved: the line misfits (rms ratio >= 1.9) or has a clear dead-time intercept (> 20 % of the top voltage)
        const bool curved = e2 > 4.3f * e3 || al > 0.2f * U[NPT - 1], ok3 = x3[0] > 0.4f * Rl && x3[0] < 1.05f * Rl;
        const bool use3 = curved && ok3, rbad = (curved && !ok3) || !(Rl > 0);
        const float R = use3 ? x3[0] : Rl, Rinc = use3 ? x3[0] + x3[2] / (I[3] * I[3]) : Rl;
        const float v0 = use3 ? x3[1] : al, ub = U[3];
        bench_io.print(F("XXC points I/U:")); for (int j = 0; j < NPT; j++) { bench_io.print(' '); bench_io.print(I[j], 4); bench_io.print('/'); bench_io.print(U[j], 4); } bench_io.println();
        // L: zigzag around the 60 % voltage
        float dv = 0.25f * U[NPT - 1];
        motor.setPhaseVoltage(0, ub, th); _delay(20);
        const long skip = (long)(2e6f / motor.driver->pwm_frequency + tread);
        bool lbad = false; float L[2] = {0, 0}; long H = skip + 16 * (long)tread; int ncy[2] = {0, 0};
        for (int ax = 0; ax < 2 && !trip; ax++) {
          for (int pass = 0; pass < 2 && !trip; pass++) {
            float Ls = 0, Ls2 = 0; int nb = 0; unsigned long t0 = micros();
            while (!trip) {                              // blocks of 16 cycles
              float sb[2] = {0, 0}, si[2] = {0, 0};
              for (int c = 0; c < 16 && !trip; c++) for (int h = 0; h < 2; h++) {
                const float sg = h ? -dv : dv;
                motor.setPhaseVoltage(ax ? sg : 0.0f, ub + (ax ? 0.0f : sg), th);
                const unsigned long ts = micros(); float n = 0, Su = 0, Su2 = 0, Si = 0, Siu = 0;
                delayMicroseconds(skip);
                while ((long)(micros() - ts) < H) { DQCurrent_s q = dq(); float x = (micros() - ts) * 1e-6f, i = ax ? q.q : q.d;
                                                    n++; Su += x; Su2 += x * x; Si += i; Siu += i * x; }
                if (n >= 3) { sb[h] += (n * Siu - Su * Si) / (n * Su2 - Su * Su); si[h] += Si / n; }
              }
              const float Lb = (2 * dv - Rinc * (si[0] - si[1]) / 16) / ((sb[0] - sb[1]) / 16);
              Ls += Lb; Ls2 += Lb * Lb; nb++; ncy[ax] += 16;
              const float m = Ls / nb, se = sqrtf(fmaxf(Ls2 / nb - m * m, 0) / fmaxf(nb - 1, 1));
              if (pass == 0 || (nb >= 4 && se < 0.02f * m) || micros() - t0 > 1000000UL) { L[ax] = m; break; }
            }
            if (pass == 0) {  // half = L / 2R (>= 10 reads), step for a ripple of 20 % of Imax
              if (0.5e6f * L[ax] / Rinc < 0.5f * (skip + 10 * tread)) lbad = true;  // too fast for the reads
              H = _constrain((long)(0.5e6f * L[ax] / Rinc), skip + 10 * (long)tread, 20000L);
              dv = _constrain(0.2f * imax * L[ax] / (H * 1e-6f), 0.02f, ub);
            }
          }
        }
        motor.setPhaseVoltage(0, 0, th); motor.disable(); motor.voltage_limit = vlim_prev;
        bench_io.print(trip ? F("XXC: STOPPED. ") : F("XXC: ")); bench_io.print(F("R [Ohm] ")); bench_io.print(R, 4);
        bench_io.print(F(" (line ")); bench_io.print(Rl, 4); bench_io.print(F(", curved ")); bench_io.print(x3[0], 4);
        bench_io.print(use3 ? F(", used curved)") : F(", used line)"));
        if (rbad) bench_io.print(F(" UNRELIABLE (raise Imax)"));
        if (lbad) bench_io.print(F(" L UNRELIABLE (motor too fast)"));
        else if (rbad || !(L[0] > 0 && L[1] > 0)) bench_io.print(F(" L UNRELIABLE"));
        bench_io.print(F(", drop [V] ")); bench_io.print(v0, 3); bench_io.print(F(", Ld [mH] ")); bench_io.print(L[0] * 1e3f, 4);
        bench_io.print(F(", Lq [mH] ")); bench_io.print(L[1] * 1e3f, 4); bench_io.print(F(", half [us] ")); bench_io.print(H); bench_io.print(F(", dV [V] ")); bench_io.print(dv, 3);
        bench_io.print(F(", read [us] ")); bench_io.print(tread, 1); bench_io.print(F(", cycles ")); bench_io.print(ncy[0]);
        bench_io.print(F("/")); bench_io.println(ncy[1]);
        return;
      }
      if (cmd[1] == 'F') {  // XXF<f Hz>,<A V>,<Ib A>: sine on top of a d bias Ib (< 0: see below), lock-in of the current at f, d then q
                            // (#110 study, from ME0, blocking, trips at 1.3 x current_limit). Z = V/I: R_inc = Re Z,
                            // L = Im Z / w; the voltage phase is taken at the time it is commanded (no delay model),
                            // and also printed with the delay of one PWM period + one read compensated.
        if (motor.enabled) { bench_io.println(F("XXF: ME0 first")); return; }
        const char* q2 = strchr(cmd + 2, ','); const char* q3 = q2 ? strchr(q2 + 1, ',') : nullptr;
        const char* q4 = q3 ? strchr(q3 + 1, ',') : nullptr;  // 4th arg: hold [s] at +|Ib| before going negative (clamp the wheel)
        const float hold = q4 ? _constrain((float)atof(q4 + 1), 0.0f, 15.0f) : 0.3f;
        const float f = (float)atof(cmd + 2), A = q2 ? (float)atof(q2 + 1) : 0.1f, ib = q3 ? (float)atof(q3 + 1) : 1.0f;
        const float itrip = 1.3f * motor.current_limit, w = _2PI * f;
        if (!(f >= 5 && f <= 5000 && A > 0 && A < 2 && fabsf(ib) >= 0.1f && fabsf(ib) <= motor.current_limit)) { bench_io.println(F("XXF: out of range")); return; }
        float vlim_prev = motor.voltage_limit; motor.voltage_limit = 4.0f * DEAD_ZONE * bench_supply_v + 2 * A + 1;
        motor.enable();
        const float th = roundf(motor.electricalAngle() / _PI_3) * _PI_3;
        bool trip = false;
        auto dq = [&]() { DQCurrent_s c = motor.current_sense->getDQCurrents(motor.current_sense->getABCurrents(
                            motor.current_sense->getPhaseCurrents()), th);
                          if (fabsf(c.d) > itrip || fabsf(c.q) > itrip) trip = true; return c; };
        motor.setPhaseVoltage(0, 0, th); _delay(2); motor.current_sense->getPhaseCurrents();
        float ub = 0;
        while (!trip && ub < motor.voltage_limit && dq().d < fabsf(ib)) { motor.setPhaseVoltage(0, ub, th); _delay(1); ub += 0.002f; }
        // Ib < 0 (current against the magnet, saturation check): align at +|Ib| first, then go down to Ib. The rotor sits
        // at an unstable equilibrium: hold it mechanically (clamp)
        if (ib < 0) { if (q4) bench_io.println(F("XXF: HOLD")); for (unsigned long t0 = millis(); !trip && millis() - t0 < (unsigned long)(1000 * hold); ) { dq(); _delay(1); } while (!trip && ub > -motor.voltage_limit && dq().d > ib) { motor.setPhaseVoltage(0, ub, th); _delay(1); ub -= 0.002f; } }
        _delay(300);
        float Zr[2] = {0, 0}, Zi[2] = {0, 0}; unsigned long tr = micros(); long nr = 0;
        for (int ax = 0; ax < 2 && !trip; ax++) {
          const unsigned long t0 = micros(), T = (unsigned long)(1e6f * fmaxf(20.0f / f, 0.3f));
          float si = 0, ci = 0, sv = 0, cv = 0; long n = 0;
          while (!trip && micros() - t0 < T) {
            const float tu = (micros() - t0) * 1e-6f, v = A * _sin(fmodf(w * tu, _2PI));
            motor.setPhaseVoltage(ax ? v : 0.0f, ub + (ax ? 0.0f : v), th);
            const DQCurrent_s c = dq(); const float ti = fmodf(w * (micros() - t0) * 1e-6f, _2PI), i = ax ? c.q : c.d;
            si += i * _sin(ti); ci += i * _cos(ti); sv += v * _sin(fmodf(w * tu, _2PI)); cv += v * _cos(fmodf(w * tu, _2PI)); n++; nr++;
          }
          // phasors (sin reference): V = sv + j cv, I = si + j ci (common factor 2/n dropped); Z = V / I
          const float d = si * si + ci * ci;
          Zr[ax] = (sv * si + cv * ci) / d; Zi[ax] = (cv * si - sv * ci) / d;
        }
        const float tread = (micros() - tr) / (float)nr;
        motor.setPhaseVoltage(0, 0, th); motor.disable(); motor.voltage_limit = vlim_prev;
        const float tau = 1e6f / motor.driver->pwm_frequency * 1e-6f + tread * 1e-6f, ct = _cos(w * tau), st = _sin(w * tau);
        bench_io.print(trip ? F("XXF: STOPPED. ") : F("XXF: ")); bench_io.print(F("f [Hz] ")); bench_io.print(f, 1);
        bench_io.print(F(", Ib [A] ")); bench_io.print(ib, 2); bench_io.print(F(", A [V] ")); bench_io.print(A, 3);
        for (int ax = 0; ax < 2; ax++) {
          bench_io.print(ax ? F(", q R ") : F(", d R ")); bench_io.print(Zr[ax], 4); bench_io.print(F(" L [mH] ")); bench_io.print(Zi[ax] / w * 1e3f, 4);
          // delay compensated: Z_true = Z_meas * e^{-j w tau}
          bench_io.print(F(" (comp R ")); bench_io.print(Zr[ax] * ct + Zi[ax] * st, 4); bench_io.print(F(" L ")); bench_io.print((Zi[ax] * ct - Zr[ax] * st) / w * 1e3f, 4); bench_io.print(F(")"));
        }
        bench_io.print(F(", read [us] ")); bench_io.println(tread, 1);
        return;
      }
      if (cmd[1] == 'S') {  // XXS<P>,<I>[,<i0>[,<i1>]]: d current step i0 -> i1 [A] (default 0.5, 1) at standstill with these
                            // current PI gains (d and q), the bench current LPF and a loopFOC-like loop (read, LPF,
                            // PI, setPhaseVoltage), from ME0: 50 ms at i0, 20 ms at i1. Prints the 10-90 % rise time
                            // and the overshoot of the LPF'd d current. Stops itself above 1.3 x current_limit.
        if (motor.enabled) { bench_io.println(F("XXS: disable the motor first (ME0)")); return; }
        const char* q2 = strchr(cmd + 2, ',');
        const char* q3 = q2 ? strchr(q2 + 1, ',') : nullptr;
        const char* q4 = q3 ? strchr(q3 + 1, ',') : nullptr;
        float P = (float)atof(cmd + 2), I = q2 ? (float)atof(q2 + 1) : 0.0f;
        float i0 = q3 ? (float)atof(q3 + 1) : 0.5f, i1 = q4 ? (float)atof(q4 + 1) : 1.0f;
        if (!(P > 0 && P < 100 && I >= 0 && I < 1e6f && fabsf(i0) <= 0.8f * motor.current_limit && fabsf(i1) <= 0.8f * motor.current_limit)) {
          bench_io.println(F("XXS: out of range (P 0..100, I >= 0, |i| <= 0.8 current limit)")); return;
        }
        const float ucap = 4.0f * DEAD_ZONE * bench_supply_v + 0.5f, itrip = 1.3f * motor.current_limit;
        PIDController pd(P, I, 0, NOT_SET, ucap), pq(P, I, 0, NOT_SET, ucap);
        LowPassFilter fd(motor.LPF_current_d.Tf), fq(motor.LPF_current_q.Tf);
        float vlim_prev = motor.voltage_limit; motor.voltage_limit = ucap;
        motor.enable();
        float th = motor.electricalAngle();
        motor.setPhaseVoltage(0, 0, th); _delay(2);  // first injected conversion after enable (F1/G4 read 0 V before it)
        motor.current_sense->getPhaseCurrents();
        bool trip = false; float t10 = -1, t90 = -1, pk = -1e9f, fin = 0; int nfin = 0;
        const float d = i1 - i0;
        unsigned long t0 = micros(), ts = 0;
        while (true) {
          unsigned long el = micros() - t0;
          if (el >= 70000UL) break;
          DQCurrent_s c = motor.current_sense->getDQCurrents(motor.current_sense->getABCurrents(motor.current_sense->getPhaseCurrents()), th);
          if (fabsf(c.d) > itrip || fabsf(c.q) > itrip) { trip = true; break; }
          float idf = fd(c.d), iqf = fq(c.q);
          float target = el < 50000UL ? i0 : i1;
          if (el >= 50000UL) {
            if (!ts) ts = el;
            float x = (idf - i0) / d, tt = (float)(el - ts);
            if (t10 < 0 && x >= 0.1f) t10 = tt;
            if (t90 < 0 && x >= 0.9f) t90 = tt;
            if (x > pk) pk = x;
            if (el >= 60000UL) { fin += x; nfin++; }
          }
          motor.setPhaseVoltage(pq(0.0f - iqf), pd(target - idf), th);
        }
        motor.setPhaseVoltage(0, 0, th); motor.disable(); motor.voltage_limit = vlim_prev;
        if (trip) { bench_io.print(F("XXS: STOPPED, current above ")); bench_io.print(itrip, 2); bench_io.println(F(" A")); return; }
        fin = nfin ? fin / nfin : 0;
        bench_io.print(F("XXS: P ")); bench_io.print(P, 4); bench_io.print(F(" I ")); bench_io.print(I, 2);
        bench_io.print(F(", rise 10-90 [us] ")); bench_io.print(t90 >= 0 && t10 >= 0 ? t90 - t10 : -1.0f, 0);
        bench_io.print(F(", overshoot [%] ")); bench_io.print(fin > 0 ? (pk / fin - 1.0f) * 100.0f : 0.0f, 1);
        bench_io.print(F(", final/step ")); bench_io.println(fin, 3);
        return;
      }
      if (!hasArg(cmd + 1)) { bench_io.println(F("XX: XX<Ic>,<dV>[,<h1 mA>[,<h2 mA>[,<ms>]]]")); return; }
      if (motor.enabled) { bench_io.println(F("XX: disable the motor first (ME0)")); return; }
      float ic = (float)atof(cmd + 1);
      const char* c2 = strchr(cmd + 1, ',');
      const char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
      const char* c4 = c3 ? strchr(c3 + 1, ',') : nullptr;
      const char* c5 = c4 ? strchr(c4 + 1, ',') : nullptr;
      float dv = c2 ? (float)atof(c2 + 1) : -0.5f;
      float hh[2] = {c3 ? (float)atof(c3 + 1) * 1e-3f : 0.15f, c4 ? (float)atof(c4 + 1) * 1e-3f : 0.3f};
      long ms = c5 ? atol(c5 + 1) : xx_ms;
      const float ucap = 4.0f * DEAD_ZONE * bench_supply_v;
      const float itrip = 1.3f * motor.current_limit;
      if (!(ic > 0.0f && ic <= 0.8f * motor.current_limit && dv != 0.0f && dv <= 2.0f && dv >= -1.0f &&
            hh[0] >= 0.0f && hh[1] >= hh[0] && hh[1] <= motor.current_limit && ms >= 10 && ms <= 2000)) {
        bench_io.println(F("XX: out of range (0 < Ic <= 0.8 current limit, dV -1..2, 0 <= h1 <= h2 [mA], 10..2000 ms)"));
        return;
      }
      float ic2 = 1.5f * ic; if (ic2 > 0.8f * motor.current_limit) ic2 = 0.6f * ic;
      float vlim_prev = motor.voltage_limit;
      motor.voltage_limit = ucap + (dv > 0 ? dv : -dv * ucap) + 0.1f;
      motor.enable();
      float th = motor.electricalAngle();
      auto dq = [&]() { return motor.current_sense->getDQCurrents(
                          motor.current_sense->getABCurrents(motor.current_sense->getPhaseCurrents()), th); };
      bool trip = false, low = false;
      auto plateau = [&](float u0, float it) -> float {  // d voltage raised from u0 until id >= it
        float u = u0;
        while (true) {
          motor.setPhaseVoltage(0, u, th); _delay(1); DQCurrent_s c = dq();
          if (fabsf(c.d) > itrip) { trip = true; break; }
          if (c.d >= it) break;
          if (u >= ucap) { low = true; break; }
          u += 0.002f;
        }
        return u;
      };
      float U[2] = {0, 0};
      U[0] = plateau(0.0f, ic);
      if (!trip && !low && ic2 > ic) U[1] = plateau(U[0], ic2);
      if (!trip && !low && ic2 < ic) { motor.setPhaseVoltage(0, 0, th); _delay(5); U[1] = plateau(0.0f, ic2); }
      const float dvs = dv > 0 ? dv : -dv * U[0];          // same relay step on every run
      // per run [0] d (Ic, h1), [1] d (Ic2, h2), [2] q h1, [3] q h2
      float TP[4] = {0, 0, 0, 0}, BW[4] = {0, 0, 0, 0}, DI[4] = {0, 0, 0, 0}, LS[4] = {0, 0, 0, 0}, TD[4] = {0, 0, 0, 0}, IM[4] = {0, 0, 0, 0}, UM[4] = {0, 0, 0, 0}, TH[4] = {0, 0, 0, 0};
      int NCY[4] = {0, 0, 0, 0};
      long nreads = 0; unsigned long tread = 0;
      for (int r = 0; r < 4 && !trip && !low; r++) {
        const int ax = r < 2 ? 0 : 1;
        const int sd = r == 1 ? 1 : 0;
        const float isd = sd ? ic2 : ic, hd = r == 1 ? hh[1] : hh[0], ud0 = U[sd];
        const float hq = r == 3 ? hh[1] : hh[0];
        float s[2] = {1.0f, 1.0f};                              // relay states d, q (+1: +dV)
        unsigned long tsw[2] = {0, 0}, t0 = micros(), tprev = t0;
        const unsigned long tset = 20000UL, tend = tset + 1000UL * ms;
        // current half of the measured axis: running sums of reads (u from the switch [ms], i)
        float n = 0, Su = 0, Su2 = 0, Si = 0, Siu = 0;
        float hlast[2] = {0, 0};                                // last half length per sign [us] (0 up, 1 down)
        float pa = 0, pb = 0, ph = 0; bool pok = false;         // previous half line (i = pa + pb u) and length [ms]
        double sbu = 0, sbd = 0, smu = 0, smd = 0, stau = 0, sh = 0, siw = 0, sw = 0, ston = 0, stall = 0;
        int nbu = 0, nbd = 0, ntau = 0, nh = 0;
        while (true) {
          unsigned long tr0 = micros();
          DQCurrent_s c = dq();
          unsigned long now = micros();
          tread += now - tr0; nreads++;
          if (fabsf(c.d) > itrip || fabsf(c.q) > itrip) { trip = true; break; }
          unsigned long el = now - t0;
          if (el >= tend) break;
          const bool meas = el >= tset;
          const float iv[2] = {c.d - isd, c.q}, hv[2] = {hd, hq};
          const float im = ax ? c.q : c.d;
          for (int a = 0; a <= ax; a++) {
            bool sw_ = false;
            if (s[a] > 0 && iv[a] >= 0.5f * hv[a]) { s[a] = -1.0f; sw_ = true; }
            else if (s[a] < 0 && iv[a] <= -0.5f * hv[a]) { s[a] = 1.0f; sw_ = true; }
            if (!sw_) continue;
            if (a == ax && tsw[a]) {                           // close the half that just ended
              const int sg = s[a] < 0 ? 0 : 1;                 // 0: it was an up half
              const float hl = (float)(now - tsw[a]);
              bool ok = false; float a_ = 0, b_ = 0;
              float dl = n * Su2 - Su * Su;
              if (n >= 3 && dl > 0) { b_ = (n * Siu - Su * Si) / dl; a_ = (Si - b_ * Su) / n; ok = true; }
              if (meas && ok) {
                if (sg == 0) { sbu += b_; smu += Si / n; nbu++; } else { sbd += b_; smd += Si / n; nbd++; }
                if (sg == 0) ston += hl; stall += hl;
                if (pok && (b_ - pb) != 0.0f) {                // crossing with the previous half's line
                  float tau = (pa + pb * ph - a_) / (b_ - pb);  // [ms] after this half's switch
                  if (tau > 0 && tau < 0.001f * hl) { stau += tau; ntau++; }
                }
                sh += hl; nh++;
              }
              hlast[sg] = hl; pa = a_; pb = b_; ph = hl * 1e-3f; pok = ok;
              n = Su = Su2 = Si = Siu = 0;
            }
            tsw[a] = now;
          }
          if (tsw[ax]) {                                       // read into the current half (after 1/3 of the last one)
            const int sg = s[ax] > 0 ? 0 : 1;
            float u = (now - tsw[ax]) * 1e-3f;
            if (u * 1e3f >= hlast[sg] * xx_w0 && u * 1e3f <= hlast[sg] * xx_w1) { n++; Su += u; Su2 += u * u; Si += im; Siu += im * u; }
          }
          if (meas) { float dt = (float)(now - tprev); siw += im * dt; sw += dt; }
          tprev = now;
          motor.setPhaseVoltage(ax ? s[1] * dvs : 0.0f, ud0 + s[0] * dvs, th);
        }
        if (nbu && nbd) {                                      // slope gap [A/s], mean current gap of the fitted reads
          BW[r] = (sbu / nbu - sbd / nbd) * 1e3f; DI[r] = smu / nbu - smd / nbd;
          if (BW[r] > 0) LS[r] = 2.0f * dvs / BW[r];
        }
        TD[r] = ntau ? stau / ntau * 1e-3f : 0.0f;
        if (nbu && nbd && BW[r] > 0) {                         // delay from the times: A = h + tau S = S P
          float tu = ston / nbu * 1e-6f, tdn = (stall - ston) / nbd * 1e-6f;
          TP[r] = tu * tdn / (tu + tdn) - (ax ? hq : hd) / BW[r];
        }
        IM[r] = sw > 0 ? siw / sw : 0;
        UM[r] = (ax ? 0.0f : ud0) + (stall > 0 ? dvs * (2.0f * ston / stall - 1.0f) : 0.0f);
        TH[r] = nh ? sh / nh : 0; NCY[r] = nh / 2;
        bench_io.print(F("XX: run ")); bench_io.print(r); bench_io.print(ax ? F(" q h [A] ") : F(" d h [A] "));
        bench_io.print(ax ? hq : hd, 3); bench_io.print(F(", cycles ")); bench_io.print(NCY[r]);
        bench_io.print(F(", half [us] ")); bench_io.print(TH[r], 1);
        bench_io.print(F(", i mean [A] ")); bench_io.print(IM[r], 4); bench_io.print(F(", u mean [V] ")); bench_io.print(UM[r], 4);
        bench_io.print(F(", L [mH] ")); bench_io.print(LS[r] * 1000.0f, 4); bench_io.print(F(", delay [us] ")); bench_io.print(TD[r] * 1e6f, 1);
        bench_io.print(F(", delay from times [us] ")); bench_io.println(TP[r] * 1e6f, 1);
      }
      motor.setPhaseVoltage(0, 0, th);
      motor.disable();
      motor.voltage_limit = vlim_prev;
      if (trip) { bench_io.print(F("XX: STOPPED, current above ")); bench_io.print(itrip, 2); bench_io.println(F(" A")); return; }
      if (low) { bench_io.print(F("XX: set point not reached at the voltage cap ")); bench_io.print(ucap, 2); bench_io.println(F(" V")); return; }
      bench_io.print(F("XX: Ic [A] ")); bench_io.print(ic, 3); bench_io.print(F("/")); bench_io.print(ic2, 3);
      bench_io.print(F(", U [V] ")); bench_io.print(U[0], 3); bench_io.print(F("/")); bench_io.print(U[1], 3);
      bench_io.print(F(", dV [V] ")); bench_io.print(dvs, 3);
      bench_io.print(F(", read [us] ")); bench_io.println(nreads ? (float)tread / nreads : 0.0f, 1);
      float R = (IM[1] != IM[0]) ? (UM[1] - UM[0]) / (IM[1] - IM[0]) : 0.0f;
      // the fit skips the start of each half, so its reads sit in the upper part of the up halves and the lower part
      // of the down halves: slope gap = (2 dV - R (i_up - i_dn)) / L
      float LC[4] = {0, 0, 0, 0};
      for (int r = 0; r < 4; r++) if (BW[r] > 0) LC[r] = (2.0f * dvs - R * DI[r]) / BW[r];
      float Ld = 0.5f * (LC[0] + LC[1]), Lq = 0.5f * (LC[2] + LC[3]);
      float tau = 0.25f * (TD[0] + TD[1] + TD[2] + TD[3]);
      float Rvi = IM[0] > 0 ? UM[0] / IM[0] : 0.0f;
      float tf = motor.LPF_current_d.Tf;
      float wc = (tau + tf) > 0 ? (float)M_PI / 6.0f / (tau + tf) : 0.0f;
      bench_io.print(F("XX: R [Ohm] ")); bench_io.print(R, 4); bench_io.print(F(" (V/I ")); bench_io.print(Rvi, 4);
      bench_io.print(F("), Ld [mH] ")); bench_io.print(Ld * 1000.0f, 4); bench_io.print(F(", Lq [mH] ")); bench_io.print(Lq * 1000.0f, 4);
      bench_io.print(F(", delay [us] ")); bench_io.print(tau * 1e6f, 1);
      bench_io.print(F(" (no R term ")); bench_io.print(0.5f * (LS[0] + LS[1]) * 1000.0f, 4); bench_io.print(F("/"));
      bench_io.print(0.5f * (LS[2] + LS[3]) * 1000.0f, 4); bench_io.println(F(")"));
      bench_io.print(F("XX: PI (LPF Tf [us] ")); bench_io.print(tf * 1e6f, 0); bench_io.print(F(", wc [rad/s] ")); bench_io.print(wc, 0);
      bench_io.print(F(") d P ")); bench_io.print(Ld * wc, 4); bench_io.print(F(" I ")); bench_io.print(R * wc, 2);
      bench_io.print(F(", q P ")); bench_io.print(Lq * wc, 4); bench_io.print(F(" I ")); bench_io.println(R * wc, 2);
      return;
    }
#endif
    case 'V':  // XV<Ud>,<i0>: observer voltage with the dead-time loss (virtual bench), XV0 off, XV print
      if (hasArg(cmd + 1)) {
        obsv_ud = (float)atof(cmd + 1);
        const char* c2 = strchr(cmd + 1, ',');
        if (c2) obsv_i0 = (float)atof(c2 + 1);
      }
      bench_io.print(F("observer dead-time loss Ud ")); bench_io.print(obsv_ud, 3);
      bench_io.print(F(" V, i0 ")); bench_io.print(obsv_i0, 3); bench_io.println(F(" A"));
      return;
#ifdef BENCH_SIMULATOR
    case 'D':  // XD<wc>,<wo>,<b0>: ADRC velocity control (virtual bench), XD0 off, XD print
      if (hasArg(cmd + 1)) {
        adrc_wc = (float)atof(cmd + 1);
        const char* c2 = strchr(cmd + 1, ',');
        if (c2) { adrc_wo = (float)atof(c2 + 1); const char* c3 = strchr(c2 + 1, ','); if (c3) adrc_b0 = (float)atof(c3 + 1); }
        adrc_run = false;
      }
      adrcPrint();
      return;
    case 'L':  // XL<Tf>: current low pass filter time constant [s] (virtual bench, default CURRENT_LPF_TF), XL print
      if (hasArg(cmd + 1)) motor.LPF_current_q.Tf = motor.LPF_current_d.Tf = (float)atof(cmd + 1);
      bench_io.print(F("current LPF Tf ")); bench_io.println(motor.LPF_current_q.Tf, 5);
      return;
#endif
    case 'K':  // XK0..XK3: voltage feed-forward mode (see ff_mode)
      if (hasArg(cmd + 1)) ff_mode = atoi(cmd + 1);
      if (ff_mode < 0 || ff_mode > 3) ff_mode = 0;
      if (ff_mode == 0) motor.feed_forward_voltage = {0.0f, 0.0f};
      bench_io.print(F("voltage feed-forward mode: ")); bench_io.println(ff_mode);
      return;
    case 'R':  // XR1 / XR0: plain SimpleFOC limits and torque modes (bug reproduction) / bench behaviour
      if (hasArg(cmd + 1)) raw_simplefoc = atoi(cmd + 1) ? 1 : 0;
      bench_io.print(F("plain SimpleFOC mode: ")); bench_io.println(raw_simplefoc);
      return;
#ifdef HALL_A_PIN
    case 'G': {  // XG0 / XG7[,loops]: invalid hall state 000 / 111 for 1 (or <loops>) control loops
      int st = hasArg(cmd + 1) ? atoi(cmd + 1) : 0;
      const char* c2 = strchr(cmd + 1, ',');
      int n = c2 ? atoi(c2 + 1) : 1;
      if (st != 0 && st != 7) st = 0;
      glitch_state = st; glitch_loops = n < 1 ? 1 : (n > 100 ? 100 : n); glitch_pending = 1;
      bench_io.print(F("hall glitch: state ")); bench_io.print(st); bench_io.print(F(", loops ")); bench_io.println(glitch_loops);
      return;
    }
#endif
    case 'A':  // XA<s>[,<src>]: running offset tracking time constant (0 = off), source (0 PI setpoint, 1 SV5 observer); XA: print
      if (hasArg(cmd + 1)) {
        offtrack_tau = (float)atof(cmd + 1);
        const char* c2 = strchr(cmd + 1, ',');
        if (c2) { offtrack_src = atoi(c2 + 1) ? 1 : 0; offtrack_s = offtrack_c = 0; }
      }
      bench_io.print(F("offset tracking tau [s]: ")); bench_io.print(offtrack_tau, 1);
      bench_io.print(F(", source ")); bench_io.print(offtrack_src);
      bench_io.print(F(", measured currents shifted so far [A]: a ")); bench_io.print(offtrack_da, 4);
      bench_io.print(F(" b ")); bench_io.print(offtrack_db, 4);
      bench_io.print(F(", correlation [A]: sin ")); bench_io.print(offtrack_s, 4);
      bench_io.print(F(" cos ")); bench_io.print(offtrack_c, 4);
      bench_io.print(F(", mean voltage [V]: a ")); bench_io.print(offtrack_ua, 4);
      bench_io.print(F(" b ")); bench_io.println(offtrack_ub, 4);
      return;
    case 'O':  // XO: re-centre the offsets (open loop, 0 V, enabled); XO<da>,<db>: shift the measured ia, ib by da, db [A]
      if (hasArg(cmd + 1)) {
        float da = (float)atof(cmd + 1);
        const char* c2 = strchr(cmd + 1, ',');
        float db = c2 ? (float)atof(c2 + 1) : 0.0f;
        currentSense.offset_ia -= da / currentSense.gain_a;  // i = (v - offset) * gain
        currentSense.offset_ib -= db / currentSense.gain_b;
        bench_io.print(F("measured currents shifted [A]: a ")); bench_io.print(da, 4);
        bench_io.print(F(" b ")); bench_io.println(db, 4);
      } else {
        trimOffsets();
      }
      return;
#if defined(STM32F1xx)
    case 'N': adcSettings(cmd + 1); return;  // XN<pre>,<smp>: ADC clock and injected sample time (F103), XN: print
#endif
    case 'Z':
      if (cmd[1] == 'S') {  // XZS<s>[,<max mA>[,<mode>]]: zero of the current sensors before each start
        if (hasArg(cmd + 2)) startzero_s = _constrain((float)atof(cmd + 2), 0.0f, 5.0f);
        const char* c2 = strchr(cmd + 2, ','); const char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
        if (c2) startzero_max = (float)atof(c2 + 1) * 1e-3f;
        if (c3) startzero_mode = (uint8_t)atoi(c3 + 1);
        bench_io.print(F("start zero [s]: ")); bench_io.print(startzero_s, 2);
        bench_io.print(F(", max [A] ")); bench_io.print(startzero_max, 3);
        bench_io.print(F(", mode ")); bench_io.println(startzero_mode);
        return;
      }
      replayCalibration(cmd + 1); return;  // XZ / XZ1 / XZR: replay the start-up offset calibration (motor disabled)
#ifdef BENCH_PROFILE
    case 'P': prof_print(bench_io); return;   // XP: loop profile
#ifdef BENCH_MICROBENCH
    case 'B': prof_bench(bench_io); return;   // XB: micro benchmarks (motor disabled)
#endif
#ifdef BENCH_ADC_DIAG
    case 'A': adc_diag(bench_io, cmd[1]); return;  // XA / XAS / XAT: _readRegularADCVoltage checks (motor disabled)
#endif
#endif
    default: break;
  }
  printSafety();
}

static void doPing(char*) {}  // heartbeat, silent

static void doRecord(char* cmd) {
  if (cmd[0] == 'D') { rec_dump(bench_io); return; }  // RD: dump the last recording
  bool dump = true;
  if (cmd[0] == 'N') { dump = false; cmd++; }       // RN: no serial dump (read with pyOCD)
  uint32_t period = hasArg(cmd) ? (uint32_t)atol(cmd) : 1000;
  bench_io.print(F("Recording, period [us]: "));
  bench_io.println(period);
  rec_start(period, dump);
}

// ---------------------------------------------------------------------------
#ifdef BENCH_CS_ZERO_TRACE
// #84: zero of the current sense right after the library calibration, driver at 50 % (0 V), motor disabled, in
// ZT_N chunks of 100 reads 1 ms apart (100 ms each). zt_a/zt_b: reading [A] each chunk would give with the library
// offsets ((v - offset) * gain), i.e. the start-up error if the zero stayed there. Read over SWD by tools/zero_trace.py.
#define ZT_N 120
float zt_a[ZT_N], zt_b[ZT_N];
volatile uint32_t zt_magic = 0;  // 0x2E7A0001 once the trace is complete
static void zeroTrace() {
  zt_magic = 0;
  driver.enable();
  driver.setPwm(driver.voltage_limit / 2, driver.voltage_limit / 2, driver.voltage_limit / 2);
  for (int k = 0; k < ZT_N; k++) {
    float sa = 0, sb = 0;
    for (int j = 0; j < 100; j++) {
      _startADC3PinConversionLowSide();
      sa += _readADCVoltageLowSide(currentSense.pinA, currentSense.params);
      sb += _readADCVoltageLowSide(currentSense.pinB, currentSense.params);
      _delay(1);
    }
    zt_a[k] = (sa / 100 - currentSense.offset_ia) * currentSense.gain_a;
    zt_b[k] = (sb / 100 - currentSense.offset_ib) * currentSense.gain_b;
  }
  driver.setPwm(0, 0, 0);
  driver.disable();
  zt_magic = 0x2E7A0001;
}
#endif

#if defined(BENCH_ADC_SYNC) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
// #64 / #90: PB11 pulse at each current reading, to line the board readings up with the AMC1301 module on the scope
// (CH4 = PB11, free in this firmware). tools/adc_sync.py writes sync_arm = number of control loops to record over SWD.
// Each of these loops waits for the next injected conversion (JEOC, at most one PWM period), raises PB11 (the first
// pulse ~20 us wide: scope trigger, the others ~2 us), reads the currents as loopFOC does and keeps them in sync_buf.
// sync_magic = SYNC_MAGIC once sync_count samples are stored. The conversions themselves are not changed.
#define SYNC_N 200
#define SYNC_MAGIC 0x5C0A0001
struct SyncSample {
  uint32_t cyc;              // DWT cycle counter at the rising edge of PB11
  uint16_t raw_a, raw_b;     // ADC injected data, ranks 1 and 2 (phases A and B)
  float ia, ib;              // currentSense.getPhaseCurrents() [A]
  uint16_t tim_cnt;          // TIM1 counter at the rising edge
  uint16_t tim_dir;          // TIM1 direction (1 = down counting)
};
extern "C" {
SyncSample sync_buf[SYNC_N];
volatile uint32_t sync_arm = 0, sync_count = 0, sync_magic = 0, sync_timeouts = 0;
}
#ifdef BENCH_ADC_VREF
// #106: VREFINT (ADC1 channel 17) added as rank 3 of the injected sequence, after the phase currents (ranks 1-2 and
// JDR1-2 unchanged; end of sequence ~24 us later at 10.7 MHz). sync_vref[k] = JDR3 of the same sequence as sync_buf[k],
// so the ADC floor (reference + converter) is seen at each current reading, with or without PWM.
// 239.5 cycles: the F103 datasheet asks for a long sample time on VREFINT (17.1 us max, not checked here).
extern "C" {
uint16_t sync_vref[SYNC_N];
#ifdef BENCH_ADC_EXTRA_CH1
uint16_t sync_x2[SYNC_N];  // JDR4 (extra channel 2); sync_vref then holds JDR3 = extra channel 1, not VREFINT
#endif
volatile uint32_t vref_jsqr = 0;  // JSQR after adcVrefSetup (0: not done, ADC not ADC1 or not 2 conversions)
}
static void adcVrefSetup() {
  ADC_TypeDef* adc = ((Stm32CurrentSenseParams*)currentSense.params)->adc_handle->Instance;
  const uint32_t jsqr = adc->JSQR;
  if (adc != ADC1 || ((jsqr >> 20) & 3) != 1) return;  // expects 2 conversions (A, B) in JSQ3, JSQ4 on ADC1
  const uint32_t ch_a = (jsqr >> 10) & 0x1F, ch_b = (jsqr >> 15) & 0x1F;
#ifdef BENCH_ADC_EXTRA_CH1
  // #106: instead of VREFINT, two extra channels (the other motor's current amps: same amp, no current, bridge never
  // switching) as ranks 3 and 4, same sample time as phase A: ADC + MCU noise on a healthy amp, with and without our
  // PWM. 4 conversions: JL = 3, JSQ1 (A), JSQ2 (B), JSQ3 (extra 1), JSQ4 (extra 2) -> JDR1..JDR4.
  pinMode(BENCH_ADC_EXTRA_PIN1, INPUT_ANALOG);
  pinMode(BENCH_ADC_EXTRA_PIN2, INPUT_ANALOG);
  const uint32_t x1 = BENCH_ADC_EXTRA_CH1, x2 = BENCH_ADC_EXTRA_CH2;
  const uint32_t smp = ch_a >= 10 ? (ADC1->SMPR1 >> (3 * (ch_a - 10))) & 7 : (ADC1->SMPR2 >> (3 * ch_a)) & 7;
  for (uint32_t ch : {x1, x2}) {
    if (ch >= 10) ADC1->SMPR1 = (ADC1->SMPR1 & ~(7u << (3 * (ch - 10)))) | (smp << (3 * (ch - 10)));
    else ADC1->SMPR2 = (ADC1->SMPR2 & ~(7u << (3 * ch))) | (smp << (3 * ch));
  }
  ADC1->JSQR = (3u << 20) | ch_a | (ch_b << 5) | (x1 << 10) | (x2 << 15);
#else
  ADC1->CR2 |= ADC_CR2_TSVREFE;
  delayMicroseconds(20);  // VREFINT start-up
  ADC1->SMPR1 = (ADC1->SMPR1 & ~(7u << 21)) | (7u << 21);  // channel 17: 239.5 cycles
  // 3 conversions: JL = 2, sequence JSQ2 (A), JSQ3 (B), JSQ4 (VREFINT) -> JDR1, JDR2, JDR3
  ADC1->JSQR = (2u << 20) | (ch_a << 5) | (ch_b << 10) | (17u << 15);
#endif
  vref_jsqr = ADC1->JSQR;
}
#endif
#ifdef BENCH_ADC_BURST
// #106: averaging test. With the motor DISABLED only, tools/adc_burst.py writes burst_arm = 1: the loop then blocks
// ~BURST_N PWM periods (~30 ms) and stores the injected data of EVERY conversion (one per PWM period, not one per
// control loop): ranks 1-4 (A, B, and with _xadc the other motor's amps). The tool compares single readings with
// means of 2..16 consecutive conversions (independent noise: sd / sqrt(N)).
#define BURST_N 600
extern "C" {
uint16_t burst_buf[BURST_N][4];
volatile uint32_t burst_arm = 0, burst_count = 0, burst_magic = 0, burst_timeouts = 0;
}
static void adcBurst() {
  if (!burst_arm) return;
  burst_arm = 0;
  if (motor.enabled) return;  // never block the loop with the motor running
  ADC_TypeDef* adc = ((Stm32CurrentSenseParams*)currentSense.params)->adc_handle->Instance;
  const uint32_t us = SystemCoreClock / 1000000u;
  burst_count = 0;
  burst_magic = 0;
  for (uint32_t k = 0; k < BURST_N; k++) {
    adc->SR = ~(uint32_t)ADC_SR_JEOC;
    const uint32_t t0 = prof_cycles();
    while (!(adc->SR & ADC_SR_JEOC)) {
      if (prof_cycles() - t0 > 150u * us) { burst_timeouts++; return; }
    }
    burst_buf[k][0] = (uint16_t)adc->JDR1;
    burst_buf[k][1] = (uint16_t)adc->JDR2;
    burst_buf[k][2] = (uint16_t)adc->JDR3;
    burst_buf[k][3] = (uint16_t)adc->JDR4;
    burst_count = k + 1;
  }
  burst_magic = SYNC_MAGIC;
}
#endif
static void adcSync() {
#ifdef BENCH_ADC_BURST
  adcBurst();
#endif
  if (!sync_arm) return;
  ADC_TypeDef* adc = ((Stm32CurrentSenseParams*)currentSense.params)->adc_handle->Instance;
  const uint32_t us = SystemCoreClock / 1000000u;
  if (sync_count >= SYNC_N) { sync_arm = 0; return; }  // the tool clears sync_count before arming again
  if (sync_count == 0) sync_magic = 0;
  adc->SR = ~(uint32_t)ADC_SR_JEOC;  // rc_w0: clear JEOC only, then wait for a fresh conversion
  const uint32_t t0 = prof_cycles();
  while (!(adc->SR & ADC_SR_JEOC)) {
    if (prof_cycles() - t0 > 150u * us) { sync_timeouts++; return; }
  }
  GPIOB->BSRR = 1u << 11;
  SyncSample& s = sync_buf[sync_count];
  s.cyc = prof_cycles();
  s.tim_cnt = (uint16_t)TIM1->CNT;
  s.tim_dir = (TIM1->CR1 & TIM_CR1_DIR) ? 1 : 0;
  s.raw_a = (uint16_t)adc->JDR1;
  s.raw_b = (uint16_t)adc->JDR2;
#ifdef BENCH_ADC_VREF
  sync_vref[sync_count] = (uint16_t)adc->JDR3;
#ifdef BENCH_ADC_EXTRA_CH1
  sync_x2[sync_count] = (uint16_t)adc->JDR4;
#endif
#endif
  PhaseCurrent_s c = currentSense.getPhaseCurrents();
  s.ia = c.a;
  s.ib = c.b;
  const uint32_t width = (sync_count == 0 ? 20u : 2u) * us;
  while (prof_cycles() - s.cyc < width) {}
  GPIOB->BRR = 1u << 11;
  if (++sync_count >= sync_arm || sync_count >= SYNC_N) {
    sync_arm = 0;
    sync_magic = SYNC_MAGIC;
  }
}
#endif

void bench_setup() {
#if defined(BENCH_ADC_SYNC) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  pinMode(PB11, OUTPUT);  // scope CH4 (adcSync)
  digitalWrite(PB11, LOW);
#endif
#if defined(BOARD_SIM) && defined(HALL_A_PIN)
  hall.cpr = POLE_PAIRS * 6;  // simulated board: pole pairs set by the simulation after the static construction
#endif
#ifdef SELF_HOLD_PIN
  // power latch first: the board switches itself off when the power button is released
  pinMode(SELF_HOLD_PIN, OUTPUT);
  digitalWrite(SELF_HOLD_PIN, HIGH);
#endif
#ifndef BENCH_USE_RTT
  Serial.begin(BENCH_SERIAL_BAUD);
#endif
  SimpleFOCDebug::enable(&bench_io);
  _delay(1000);
  bench_io.println(F("FOC test bench, board: " BENCH_BOARD_NAME));
  measureVbus();
#ifdef BENCH_BOARD_HOOKS
  board_preinit();  // board set-up before the driver init (Phoque2: brake gate low, DRV8323 over SPI, encoder)
#endif

  // no position sensor linked: open loop only

  driver.voltage_power_supply = bench_supply_v;
  driver.pwm_frequency = BENCH_PWM_FREQUENCY;
  driver.dead_zone = DEAD_ZONE;
#ifdef DRIVER_VOLTAGE_LIMIT_RATIO
  driver.voltage_limit = bench_supply_v * DRIVER_VOLTAGE_LIMIT_RATIO;
#endif
#ifdef BENCH_CS_PRE_DELAY_MS
  _delay(BENCH_CS_PRE_DELAY_MS);  // #84: MCU idle before the driver / ADC start (start-up offset error vs time since reset)
#endif
  driver.init();
  motor.linkDriver(&driver);
#ifdef BENCH_CS_SWITCH_DELAY_MS
  // #84: driver switching at 50 % (0 V) before the ADC init and the offset calibration (gate drivers, bootstrap, PWM)
  driver.enable();
  driver.setPwm(driver.voltage_limit / 2, driver.voltage_limit / 2, driver.voltage_limit / 2);
  _delay(BENCH_CS_SWITCH_DELAY_MS);
#endif

  // current sense: the phases are wired to known pins, no alignment needed
  currentSense.linkDriver(&driver);
#ifdef CS_CALIBRATE_DRIVER_ENABLED
#ifndef CS_CALIBRATE_DRIVER_ON
#define CS_CALIBRATE_DRIVER_ON true  // simulated board: a parameter (include/board_sim.h)
#endif
  // offsets measured with the low side MOSFETs switching (current sense init sets all phases to 50 %: 0 V)
  if (CS_CALIBRATE_DRIVER_ON) driver.enable();
#endif
  cs_init_ok = currentSense.init() == 1;
#ifdef CS_CALIBRATE_DRIVER_ENABLED
  if (CS_CALIBRATE_DRIVER_ON) driver.disable();
#endif
  if (!cs_init_ok) {
    // no current reading = no overcurrent cut: the loop and the motor commands stay off (only P and E answer)
    driver.disable();
    bench_io.println(F("ERROR: current sense init failed, motor commands disabled"));
  }
#if defined(BENCH_ADC_SYNC) && defined(BENCH_ADC_VREF) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  adcVrefSetup();
#endif
#ifdef BENCH_CS_ZERO_TRACE
  zeroTrace();
#endif
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  recalAt(1);
#endif
#ifdef BENCH_CS_SHUNT_B
  currentSense.gain_b *= CS_SHUNT / BENCH_CS_SHUNT_B;  // phase B sense resistance differs from phase A (board file)
#endif
  currentSense.skip_align = true;
  motor.linkCurrentSense(&currentSense);

  motor.voltage_sensor_align = ALIGN_VOLTAGE;  // used by the dead-time calibration to align the rotor
  motor.voltage_limit = FOC_VOLTAGE_LIMIT;     // used for the current PI limits in init()
  motor.current_limit = CURRENT_LIMIT;
  motor.velocity_limit = VELOCITY_LIMIT;

  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  motor.torque_controller = TorqueControlType::voltage;
  motor.controller = MotionControlType::velocity_openloop;
#ifdef MOTION_DOWNSAMPLE
  // move() (angle/velocity reading, outer loops) only every MOTION_DOWNSAMPLE+1 loopFOC
  motor.motion_downsample = MOTION_DOWNSAMPLE;
#endif
  motor.LPF_current_q.Tf = CURRENT_LPF_TF;
  motor.LPF_current_d.Tf = CURRENT_LPF_TF;

#ifndef BENCH_NO_DEADTIME
  motor.deadtime_compensation = DEADTIME_COMP;
  motor.deadtime_comp_threshold = DEADTIME_THRESHOLD;
  motor.deadtime_comp_use_measured = 0;
#endif

  dbg.magic = DBG_MAGIC;
#ifdef BENCH_PROFILE
  prof_init();
#endif
  // observer in parallel (not linked): no alignment needed, angle of the flux = rotor d axis
  observer.init();
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  recalAt(5);
#endif
#ifdef HALL_A_PIN
  // hall sensors linked at start-up with the known alignment: initFOC does not move the motor
#ifdef HALL_PULLUP_INTERNAL
  hall.pullup = Pullup::USE_INTERN;  // no pull-ups on the board (Phoque2 J5: unknown)
#endif
  hall.init();
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  recalAt(6);
#endif
#ifdef BENCH_HALL_FUSION
  fusion.init();
  fusion.use_interrupt = 1;  // called by the interrupts of hall
  fusion.cpr = 6 * motor.pole_pairs;  // simulated board: pole pairs set after the constructors
#endif
  hall.enableInterrupts(hallA, hallB, hallC);
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  recalAt(7);
#endif
#if defined(HALL_EDGE_N) && defined(BENCH_HALL_TABLE_LOWER)
  hall_table.onObsEdge = obsLog;
#endif
  motor.linkSensor(&smooth);
  motor.zero_electric_angle = SENSOR_ZERO_ANGLE;
  motor.sensor_direction = SENSOR_DIRECTION;
#endif
#ifdef OBSERVER_LINKED
  // sensorless (simulated board): the observer drives the FOC from the start, as in the MXLEMMING example
  motor.linkSensor(&observer);
  motor.sensor_direction = Direction::CW;
  motor.zero_electric_angle = 0;
#endif
#ifdef ENCODER_A_PIN
  // no index: initFOC aligns the encoder (THE MOTOR MOVES at ALIGN_VOLTAGE during the start-up)
  encoder.quadrature = Quadrature::ON;
  encoder.pullup = Pullup::USE_EXTERN;
  encoder.init();
  encoder.enableInterrupts(encA, encB);
  motor.linkSensor(&encoder);
#endif

  motor.useMonitoring(bench_io);
  motor.monitor_variables = 0;  // nothing streamed by default, read dbg with pyOCD

#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  recalAt(2);
#endif
  motor.init();
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  recalAt(3);
#endif
  motor.tuneCurrentController(CURRENT_BANDWIDTH);
  // current sense alignment skipped, sensor alignment known (hall board) or no sensor: the motor does not move here
  motor.initFOC();
#if defined(HALL_A_PIN) || defined(ENCODER_A_PIN) || defined(OBSERVER_LINKED)
  sensor_aligned = motor.motor_status == FOCMotorStatus::motor_ready ? 1 : 0;
#endif

  motor.target = 0;
  updateVoltageLimit();
  // start disabled: in open loop the voltage/current is applied even at target 0 (heating)
  motor.disable();
  was_enabled = 0;
#ifdef BENCH_CS_RECAL_END_OF_SETUP
  replayCalibration("");  // #84: offsets calibrated again at the end of the setup (start-up error test / fix)
#endif
#if defined(BENCH_CS_RECAL_POINTS) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  recalAt(4);
#endif

  command.add('P', doPing, "ping");
  if (cs_init_ok) {
  command.add('M', doMotor, "motor");
  command.add('D', doDeadtime, "deadtime comp");
  command.add('X', doSafety, "safety");
  command.add('R', doRecord, "record");
  }
#ifdef BENCH_BOARD_HOOKS
  command.add('E', board_command, "board");
#endif
#ifdef HALL_A_PIN
  if (cs_init_ok) {
  command.add('S', doSensor, "sensor");
  command.add('V', doRamp, "velocity by position ramp");
  }
#endif
  command.verbose = VerboseMode::user_friendly;
  last_rx_ms = millis();
}

// the profiled loop is bench_loop, bench_step alone (pio tests) is not profiled
static void bench_step_impl(bool profiled);
void bench_step() { bench_step_impl(false); }

static void bench_step_impl(bool profiled) {
#ifdef BENCH_PROFILE
  uint32_t _pt = prof_cycles();
#define LAP(part) do { if (profiled) { uint32_t _n = prof_cycles(); prof_add(part, _n - _pt); _pt = _n; } } while (0)
#else
#define LAP(part)
#endif
  updateVoltageLimit();
#ifdef BENCH_BOARD_HOOKS
  board_step();  // board extra per loop (Phoque2: reference encoder read)
#endif
  // observer before loopFOC: it integrates the voltage applied during the last period (motor.Ualpha/Ubeta)
#ifndef OBSERVER_LINKED  // linked: loopFOC updates it
#ifdef BENCH_SIMULATOR
  if (observer_on && !obs_drive) observerUpdate();  // DO2: loopFOC updates it
#else
  if (observer_on) observerUpdate();
#endif
#endif
  LAP(P_OBS);
#ifdef HALL_A_PIN
  if (!sensor_aligned) hall.update();  // not linked to the motor yet: update it here for the S command and dbg
#endif
#ifdef TORQUE_TARGET_MAX
  if (motor.controller == MotionControlType::torque) motor.target = _constrain(motor.target, -TORQUE_TARGET_MAX, TORQUE_TARGET_MAX);
#endif
  // friction feed-forward in velocity mode: friction_ff_a with the sign of the velocity target (linear below
  // 0.5 rad/s so that it goes smoothly to 0 at standstill); the velocity PI only handles what is left
  if (ramp_on) {
    uint32_t now = micros();
    if (motor.enabled) {
      motor.target += ramp_v * (now - ramp_us) * 1e-6f;
      motor.feed_forward_velocity = ramp_v;
    } else {
      motor.target = motor.shaft_angle;  // keep in step while disabled: no jump when enabled again
    }
    ramp_us = now;
  }
  motor.feed_forward_current.q = (motor.controller == MotionControlType::velocity)
      ? friction_ff_a * _constrain(motor.target / 0.5f, -1.0f, 1.0f) : 0.0f;
  motor.feed_forward_current.d = (motor.enabled && !isOpenLoop() && motor.torque_controller == TorqueControlType::foc_current)
      ? id_target_a : 0.0f;
  if (ff_mode && motor.torque_controller == TorqueControlType::foc_current && !isOpenLoop()) {
    float w = motor.shaft_velocity;
    float uq = motor.estimateBEMF(w);
    float ud = 0.0f;
    if (ff_mode >= 2) uq += motor.phase_resistance * motor.current_sp;
    if (ff_mode >= 3) {
      float we_l = w * motor.pole_pairs * PHASE_INDUCTANCE;
      ud = -we_l * motor.current.q;
      uq += we_l * motor.current.d;
    }
    motor.feed_forward_voltage.q = uq;
    motor.feed_forward_voltage.d = ud;
  }
#ifdef HALL_A_PIN
  if (glitch_pending) { hall_glitch_set(hall, glitch_state); glitch_left = glitch_loops; glitch_pending = 0; }
  else if (glitch_left && --glitch_left == 0) hall_glitch_restore(hall);
#endif
  motor.loopFOC();
#if defined(BENCH_ADC_SYNC) && defined(STM32F1xx) && !defined(BENCH_SIMULATOR)
  adcSync();
#endif
  offsetTracking();
  LAP(P_FOC);
  motor.move();
#ifdef BENCH_SIMULATOR
  adrcUpdate();
#endif
  LAP(P_MOVE);
  updateDebug();
  LAP(P_DBG);
  safety();
  LAP(P_SAFETY);
  rec_update();
  LAP(P_REC);
#undef LAP
}

#ifdef BENCH_VBUS_RUNTIME_PIN
#ifndef BENCH_VBUS_RUNTIME_OFFSET
#define BENCH_VBUS_RUNTIME_OFFSET 0.0f  // [V] board file: drop before the divider
#endif
// Run time bus voltage through the regular conversion on the current sense ADC (STM32: SimpleFOC dev;
// GD32F1x0: candas-agent feat/gd32-regular-adc)
float _readRegularADCVoltage(const int pin);
static void readVbusRuntime() {
#ifdef BENCH_VBUS_RUNTIME_WHEN_ENABLED
  // first read only once the motor runs (test of a first ADC read after the current sense init)
  if (!motor.enabled) return;
#endif
  if (millis() - vbus_rt_last_ms < BENCH_VBUS_RUNTIME_MS) return;
  vbus_rt_last_ms = millis();
#ifdef BENCH_VBUS_RUNTIME_ANALOGREAD
  // as GenericVoltageSense: Arduino analogRead (10 bit by default) at run time
  float v = analogRead(BENCH_VBUS_RUNTIME_PIN) / 1023.0f * 3.3f;
#else
  float v = _readRegularADCVoltage(BENCH_VBUS_RUNTIME_PIN);
#endif
  vbus_rt_reads++;
  if (v < 0) vbus_rt_errors++;
  else vbus_rt = v * BENCH_VBUS_RUNTIME_GAIN + BENCH_VBUS_RUNTIME_OFFSET;
#ifdef BENCH_VBUS_RUNTIME_ALT_PIN
  if (v >= 0 && fabsf(v * BENCH_VBUS_RUNTIME_GAIN + BENCH_VBUS_RUNTIME_OFFSET - dbg.vbus) > 0.1f * dbg.vbus) vbus_alt_bad++;
#if defined(BENCH_VBUS_RUNTIME_ANALOGREAD) || defined(BENCH_VBUS_RUNTIME_ALT_ANALOGREAD)
  vbus_alt = analogRead(BENCH_VBUS_RUNTIME_ALT_PIN) / 1023.0f * 3.3f;
#else
  vbus_alt = _readRegularADCVoltage(BENCH_VBUS_RUNTIME_ALT_PIN);
#endif
  if (vbus_alt < 0) vbus_rt_errors++;
  // the other pin read with the Vbus value (stale result) is counted too
  else if (fabsf(vbus_alt * BENCH_VBUS_RUNTIME_GAIN + BENCH_VBUS_RUNTIME_OFFSET - dbg.vbus) < 0.1f * dbg.vbus) vbus_alt_bad++;
#endif
}
#endif

void bench_loop() {
  if (!cs_init_ok) {  // current sense init failed: no control loop (it would read an unconfigured ADC), commands only
#ifdef BENCH_BOARD_HOOKS
    board_step();
#endif
    command.run();
    return;
  }
  PROF_T0();
  bench_step_impl(true);
#ifdef BENCH_VBUS_RUNTIME_PIN
  readVbusRuntime();
#endif
#ifdef BENCH_PROFILE
  _pt = prof_cycles();
#endif
  if (bench_io.available()) last_rx_ms = millis();
  command.run();
  PROF_LAP(P_CMD);
  PROF_TOTAL();
}
