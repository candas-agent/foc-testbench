// HallSensor of SimpleFOC that also gives its electrical position as an integer (fast_units.h), for FastBLDCMotor.
// smooth: between two hall edges the angle goes on at the speed of the last sectors, in integers, as SmoothingSensor of the
// drivers library does in float. electricalPosition() must be called regularly, every setPeriod() seconds (interrupt): the clock
// is read only after an edge. The time stamps are those that HallSensor takes at each edge (protected in our library branch).
// The angle in radians (getMechanicalAngle...) is the library's, never smoothed: with BLDCMotor use SmoothingSensor.
#pragma once
#include "fast_units.h"

class FastHallSensor : public HallSensor, public fastfoc::IntegerAngle {
 public:
  using HallSensor::HallSensor;

  bool smooth = false;
  int32_t stopped_after = 2000;  // [calls] without an edge: stopped, the angle is the middle of the sector

  void setPeriod(float seconds) override { period16 = (uint32_t)(seconds * 16e6f + 0.5f); }

  uint16_t electricalPosition() override {
    if (!smooth) return (uint16_t)(electric_sector * SECTOR);  // changed by the hall interrupts
    if (total_interrupts != edges) newSector();
    else if (step) {
      if (count++ >= stopped_after) step = 0;
      else if ((crossed += step) > SECTOR << 12) crossed = SECTOR << 12;
    }
    if (!step) return middle;
    const int32_t from_middle = (crossed >> 12) - SECTOR / 2;
    return (uint16_t)(middle + (way > 0 ? from_middle : -from_middle));
  }

 private:
  static const int32_t SECTOR = 10923;                    // 60 degrees
  static const int32_t AVERAGED_US = 20000;               // as the speed filter of the bench
  void newSector() {
    noInterrupts();
    edges = total_interrupts;
    const uint32_t since = _micros() - pulse_timestamp;   // [us]
    const int32_t sector = electric_sector, duration = pulse_diff;
    way = direction;
    interrupts();
    middle = (uint16_t)(sector * SECTOR);
    count = 0; step = 0; crossed = 0;
    if (duration < 100) { known = 0; return; }            // after a change of direction: speed not known
    if (since > (uint32_t)duration) return;               // not called for a while
    // mean of the last sectors, up to a whole electrical turn: the errors of position of the sensors cancel out
    for (int i = 5; i > 0; i--) durations[i] = durations[i - 1];
    durations[0] = duration;
    if (known < 6) known++;
    int32_t sum = duration, n = 1;
    while (n < known && sum < AVERAGED_US) sum += durations[n++];
    const int32_t per_us = (SECTOR << 12) / sum * n;      // [angle x 4096]
    step = (int32_t)((per_us * period16) >> 4);
    crossed = per_us * (int32_t)since;
    if (crossed > SECTOR << 12) crossed = SECTOR << 12;
  }
  uint32_t period16 = 1000;                               // time between two calls [us / 16]
  long edges = -1;
  int32_t durations[6] = {}, known = 0;                   // of the last sectors [us], newest first
  uint16_t middle = 0;                                    // of the sector [angle]
  int32_t way = 1, count = 0;
  int32_t step = 0, crossed = 0;                          // of the sector, per call and since the edge [angle x 4096]
};
