// Trial (Candas1/simplefoc-work#139): the motor measured with only what a SimpleFOC program already has: the BLDCMotor with its driver, its current
// sense and its sensor, through the base classes BLDCDriver, CurrentSense and Sensor. Any sensor: Halls, encoder, magnetic. In the program:
//   SensorMotorCharacteriser meter(motor);        // after linkDriver, linkCurrentSense, linkSensor and the init() of each
//   meter.start(3, step, R, L);                   // [A], time between two steps [s], rough R and L for the current loop; the wheel turns
//   while (meter.step()) wait for the next step    // locked to the PWM; no loopFOC() nor move() meanwhile
// The sensor only gives an angle: angle_id finds its direction, its zero and its error, then makes the three Halls that motor_id needs.
#pragma once
#include <SimpleFOC.h>
#include "../../../src/motorid/angle_id.h"
#include "../../../src/motorid/motor_id.h"
extern "C" {
namespace motor_part {
#include "../../../src/motorid/motor_id.c"
#undef BLOCK
#undef HALF
}
namespace angle_part {
#include "../../../src/motorid/angle_id.c"
}
}

class SensorMotorCharacteriser {
 public:
  explicit SensorMotorCharacteriser(BLDCMotor& m) : motor(m) {}
  enum Step : uint8_t { REST, HELD, TURN, FREE, DONE, REFUSED } at = REST;
  int code = 0;                       // of the step that refused
  mid_result held = {}, free = {}; angle_result angle = {};
  float seconds[3] = {0, 0, 0};       // held, sensor, free
  // l_guess: rough inductance, for the gains of the current loop (HallMotorCharacteriser finds them alone)
  void start(float current, float step_s, float r_guess, float l_guess) {
    amps = current; ts = step_s; vbus = motor.driver->voltage_power_supply; at = REST; n = 0; turn = 0;
    for (int p = 0; p < 2; p++) sum[p] = square[p] = 0;
    const float unit = 262144.0f / vbus; const int periods = (int)(ts * motor.driver->pwm_frequency + .5f);
    c = mid_config{}; c.kp = .25f * l_guess / ts * unit; c.ki = .25f * r_guess * unit; if (c.kp < 1) c.kp = 1; if (c.ki < 1) c.ki = 1;
    c.level = amps * 512; c.trip = amps * 512 * 2.7f; c.pole_pairs = motor.pole_pairs; c.vbus = vbus;
    c.late = periods <= 1 ? 32768 : 32768 * 1.25f / periods;          // one PWM period, and the middle of the pulse
    c.volt_held = 2 * (r_guess * amps + .05f * vbus) / vbus * 32768;
    static const int32_t lower[8] = {-1, 10923, 32768, 21845, 54613, 0, 43691, -1}; for (int k = 0; k < 8; k++) c.hall_lower[k] = lower[k];
    motor.driver->setPhaseState(PhaseState::PHASE_ON, PhaseState::PHASE_ON, PhaseState::PHASE_ON); motor.driver->enable(); write(16384, 16384, 16384);
  }
  // once per step, at a fixed rate locked to the PWM
  bool step() {
    if (at >= DONE) return false;
    PhaseCurrent_s x = motor.current_sense->getPhaseCurrents();
    motor.sensor->update();
    const uint32_t raw = (uint32_t)(int32_t)(motor.sensor->getMechanicalAngle() * (65536 / _2PI)) & 0xffff;
    if (at == TURN && n) { int32_t jump = (int16_t)(raw - last); if (jump < 0) jump = -jump; if (jump > widest) widest = jump; }
    last = raw;
    float a = x.a, b = _isset(motor.current_sense->pinB) ? x.b : -x.a - x.c;
    if (at == REST) {
      sum[0] += a; sum[1] += b; square[0] += a * a; square[1] += b * b;
      if (++n >= 2000) { for (int p = 0; p < 2; p++) sum[p] /= n; c.noise = ((square[0] + square[1]) / n - sum[0] * sum[0] - sum[1] * sum[1]) * 262144; mid_config h = c; h.absent = MID_HALLS; mid_start(&h); at = HELD; n = 0; }
      return true;
    }
    int32_t i[3] = {(int32_t)((a - sum[0]) * 512), (int32_t)((b - sum[1]) * 512), 0}, d[3] = {0, 0, 0}; i[2] = -i[0] - i[1]; n++;
    if (at == HELD) {
      int st = mid_period(i, 0, d); mid_poll();
      if (st != MID_BUSY) { seconds[0] = n * ts; if (st == MID_DONE) st = mid_finish(ts, &held); if (st != MID_DONE) return refuse(st); sensorStart(); return true; }
    } else if (at == TURN) {
      int st = angle_period(i, raw, d);
      if (st != ANGLE_BUSY) {
        seconds[1] += n * ts; if (st == ANGLE_DONE) st = angle_finish(&angle);
        if (st == ANGLE_FAILED && ++turn < 3) { sensorStart(); return true; }          // slower
        if (st != ANGLE_DONE) return refuse(st);
        mid_config f = c; f.known.r = held.r; f.known.lq = held.lq; f.known.ld = held.ld; f.known.dead = held.dead;
        // Halls, or any sensor with a few steps per electrical turn: its steps must fall in the middle of the sectors, and its error curve means nothing
        shift = 0; coarse = widest * motor.pole_pairs > 4000;
        if (coarse) { for (int w = 0; w < ANGLE_WAVES; w++) angle.c[w] = angle.s[w] = 0; shift = (int32_t)(electrical(raw) % 10923) - 5461; for (int w = 1; w < 7; w++) f.hall_lower[w] = (f.hall_lower[w] + shift) & 0xffff; }
        mid_start(&f); at = FREE; n = 0; return true;
      }
    } else {
      int st = mid_period(i, halls(raw), d); mid_poll();
      if (st != MID_BUSY) { seconds[2] = n * ts; if (st == MID_DONE) st = mid_finish(ts, &free); motor.driver->disable(); if (st != MID_DONE) return refuse(st); at = DONE; return false; }
    }
    write(d[0], d[1], d[2]);
    return true;
  }
  bool coarse = false;
  float KV() const { return 60 / (_2PI * _SQRT3 * free.flux * motor.pole_pairs); }

 private:
  BLDCMotor& motor; mid_config c; float amps, ts, vbus, sum[2], square[2]; long n; int turn; uint32_t last = 0; int32_t widest = 0, shift = 0;
  uint32_t electrical(uint32_t raw) const { return angle_true(&angle, raw) * motor.pole_pairs & 0xffff; }
  uint32_t halls(uint32_t raw) const { const uint32_t e = electrical(raw) - shift; return (~e >> 15 & 1) | (~(e - 21845) >> 15 & 1) << 1 | (~(e - 43691) >> 15 & 1) << 2; }
  bool refuse(int st) { motor.driver->disable(); code = st; if (at == TURN) code += 10; if (at == FREE) code += 20; at = REFUSED; return false; }
  void write(int32_t a, int32_t b, int32_t d) { const float v = vbus / 32768; motor.driver->setPwm(a * v, b * v, d * v); }
  void sensorStart() {
    angle_config g = {}; g.kp = c.kp; g.ki = c.ki; g.level = c.level; g.trip = c.trip; g.volt_max = c.volt_held; g.volt_speed = 6554; g.turn = (int32_t)(.5f / ts) << turn; g.pole_pairs = motor.pole_pairs;
    angle_start(&g); at = TURN; widest = 0; n = 0;
  }
};
