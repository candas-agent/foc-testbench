#include "hall_table.h"

#define OBS_T_FULL 0.07f  // [s] sector time (~1 rad/s) above which the full disturbance gain is used

HallTableSensor::HallTableSensor(HallSensorTs& hall, const FOCMotor& motor, int8_t hall_dir)
    : _hall(hall), _motor(motor), _hall_dir(hall_dir) {}

void HallTableSensor::setTable(const float lower_edge_deg[8], const float width_deg[8]) {
  for (int s = 0; s < 8; s++) {
    _lower[s] = lower_edge_deg[s] * _PI / 180.0f;
    _width[s] = width_deg[s] * _PI / 180.0f;
  }
  _last_state = -1;
  _prev_edge_us = 0;
  _ring_n = 0;
  _v1 = _v6 = _vh_edge = 0;
  obs_w = obs_d = obs_vb = _obs_out = 0; _obs_us = 0;
}

void HallTableSensor::update() {
  _hall.update();
  int8_t s = _hall.hall_state;
  if (s < 1 || s > 6) return;  // invalid state: keep the last angle
  bool edge = false;
  float th_edge = 0, t_prev = 0;
  if (s != _last_state) {
    if (_last_state < 0) {
      _lower_cont = _lower[s];
      obs_th = _lower_cont + 0.5f * _width[s];
    } else {
      // follow continuously: shortest step between the two lower edges
      float step = _normalizeAngle(_lower[s] - _lower[_last_state] + _PI) - _PI;
      _lower_cont += step;
      long now_edge = _hall.lastTransitionUs();
      long dt_us = now_edge - _prev_edge_us;
      if (_prev_edge_us != 0 && dt_us > 0) {
        float w = (step > 0 ? 1.0f : -1.0f) * _width[_last_state], dt = dt_us * 1e-6f;
        _v1 = w / dt;                                  // V2: last sector, measured width / time spent in it
        _ring_w[_ring_i] = w; _ring_t[_ring_i] = dt;
        _ring_i = (_ring_i + 1) % 6;
        if (_ring_n < 6) _ring_n++;
        float sw = 0, stt = 0;
        for (int k = 0; k < _ring_n; k++) { sw += _ring_w[k]; stt += _ring_t[k]; }
        _v6 = (stt > 0) ? sw / stt : _v1;              // V3: last 6 sectors (one electrical turn)
      }
      t_prev = (_prev_edge_us != 0 && dt_us > 0) ? dt_us * 1e-6f : 0.0f;
      _prev_edge_us = now_edge;
      edge = true;
      th_edge = (step > 0) ? _lower_cont : _lower_cont + _width[s];  // entry edge of the new state
      _vh_edge = _hall_dir * _hall.getVelocity() * _motor.pole_pairs;  // V1: HallSensor value at the edge
    }
    _prev_state = _last_state;
    _last_state = s;
  }
  if (vel_mode == 5) observe(edge, th_edge, (_micros() - _hall.lastTransitionUs()) * 1e-6f, t_prev);
  float w = _width[s];
  float vel_el = _motor.shaft_velocity * _motor.pole_pairs;  // rotor frame (sensor_direction CW)
  float el = _lower_cont + 0.5f * w;                          // standstill: middle of the sector
  if (vel_el > 0.05f || vel_el < -0.05f) {
    float dt = (_micros() - _hall.lastTransitionUs()) * 1e-6f;  // time since the last transition
    float adv = _constrain(vel_el * dt, -w, w);
    el = (vel_el > 0) ? _lower_cont + adv : _lower_cont + w + adv;  // entry edge + advance
  }
  last_el = el;
  float mech = el / _motor.pole_pairs;
  full_rotations = (int32_t)floorf(mech / _2PI);
  angle_prev = mech - full_rotations * _2PI;
  angle_prev_ts = _micros();
}

// between edges the rotor cannot be faster than the current sector width / time since the last edge
float HallTableSensor::decay(float v_el) {
  float t = (_micros() - _prev_edge_us) * 1e-6f;
  if (_prev_edge_us == 0 || t <= 0) return v_el;
  float bound = _width[_last_state] / t;
  return _constrain(v_el, -bound, bound);
}

float HallTableSensor::getVelocity() {
  float vh = _hall_dir * _hall.getVelocity();               // HallSensor velocity, mechanical, rotor frame
  if (vel_mode == 0 || _last_state < 1) return vh;          // V0: HallSensor as is
  float pp = _motor.pole_pairs;
  switch (vel_mode) {
    case 1: return decay(_vh_edge) / pp;                    // V1: HallSensor value at the edge + decay
    case 2: return decay(_v1) / pp;                         // V2: last sector, measured width + decay
    case 3: return decay(_v6) / pp;                         // V3: 6 sector average + decay
    case 5: return _obs_out / pp;                           // V5: observer
    case 4: {                                               // V4: V3 below 2.5 rad/s, HallSensor above 4
      float v = decay(_v6) / pp;
      float a = _constrain((fabsf(v) - 2.5f) / 1.5f, 0.0f, 1.0f);
      return (1.0f - a) * v + a * vh;
    }
    default: return vh;
  }
}

// Observer (SV5): between edges the velocity follows the model, J dw/dt = kt (i - d), per electrical rad
// b = pp kt / J, i = current setpoint, d = everything else (friction, load, torque ripple of the current errors)
// in amperes, and it is bounded as V2 (never above the sector width / time since the last edge: a stopped rotor
// is seen). At each edge the mean of the prediction over the sector just left is compared with the measured mean
// (width / time): the prediction is shifted by the error (obs_l2) and d corrected so that the slope fits (obs_l3,
// reduced in proportion below a sector time of OBS_T_FULL);
// output = prediction - obs_vb; the angle integrated from the output is compared with the edge angle and obs_vb
// integrates the difference (obs_l1 [1/s^2]): the mean output is the true mean velocity. Without it the output is
// biased high by the speed ripple (slow sectors last longer and keep the higher value of the previous sector).
void HallTableSensor::observe(bool edge, float th_edge, float t_since_edge, float t_prev_sector) {
  long now = _micros();
  float dt = (_obs_us == 0) ? 0.0f : (now - _obs_us) * 1e-6f;
  _obs_us = now;
  if (dt < 0 || dt > 0.05f) dt = 0;
  float b = _motor.pole_pairs * obs_kt / obs_J;
  float u = _motor.current_sp;
  if (edge) {
    obs_edges++;
    if (t_prev_sector > 0 && _obs_int_t > 0) {
      float T = t_prev_sector;
      float e = _v1 - _obs_int / _obs_int_t;           // measured - predicted mean velocity over the sector
      // slope error over half a sector; weaker on short sectors (edge errors make e noisy at speed)
      if (_prev_state >= 1) {  // disturbance that fits this sector alone (for the offset tracking, XA source 1)
        obs_dsec = obs_d - 2.0f * e / (b * T);
        obs_dsec_el = _lower[_prev_state] + 0.5f * _width[_prev_state];
        obs_dsec_t = T;
        obs_nsec++;
      }
      float l3 = obs_l3 * fminf(1.0f, T / OBS_T_FULL);
      float dd = -l3 * 2.0f * e / (b * T);
      obs_d = _constrain(obs_d + dd, -5.0f, 5.0f);
      obs_w += obs_l2 * e - b * dd * 0.5f * T;          // shift, then the new slope from the middle of the sector
      // angle integrated from the output vs the edge angle: slow integral correction of the output bias (obs_l1)
      float ep = _constrain(obs_th - (th_edge + _obs_out * t_since_edge), -_2PI, _2PI);
      obs_vb = _constrain(obs_vb + obs_l1 * ep * T, -20.0f, 20.0f);
    } else {
      obs_w = 0;
      obs_th = th_edge;
    }
    _obs_int = 0; _obs_int_t = 0;
  }
  obs_w += b * (u - obs_d) * dt;
  if (_obs_start_us == 0 || (!_motor.enabled)) _obs_start_us = now;  // no edge yet: bound from the enable time
  if (_last_state >= 1) {
    float t = (now - (_prev_edge_us != 0 ? _prev_edge_us : _obs_start_us)) * 1e-6f;
    if (t > 0) { float bound = _width[_last_state] / t; obs_w = _constrain(obs_w, -bound, bound); }
  }
  _obs_int += obs_w * dt; _obs_int_t += dt;
  _obs_out = obs_w - obs_vb;
  obs_th += _obs_out * dt;
}
