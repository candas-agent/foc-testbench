// The board measures the switching loss of each leg against its current, wheel still, and sums it up in a few values.
// Candas1/simplefoc-work#7 #139. After leg_id, with its gains and resistances. The loss is not the same for the two current signs:
//   loss(i) = height[leg] * i / (i + half[0]) + shift[leg]     current out of the leg (i > 0)
//           = ratio * height[leg] * i / (|i| + half[1]) + shift[leg]   current into the leg
// 7 currents from 1.06 A down to 0.06 A, most of them under 0.2 A where the loss turns over; 12 directions; 17 s.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Units as motor_id.h: current 1/512 A, voltage 1/32768 of the bus voltage, time in PWM periods.
typedef struct { int32_t kp, ki;        // current loop, as motor_id.h
                 int32_t level;         // current that turns the wheel to each direction before the measurement (3 A = 1536)
                 int32_t trip;          // the test stops above this current
                 uint32_t sensed;       // current sensors present: bit 0 A, 1 B, 2 C (at least two)
                 float r[3]; } loss_config;       // resistance of each phase, from leg_id [ohm]
typedef struct { float half[2];         // current at half height, i > 0 and i < 0 [A]
                 float ratio;           // height for i < 0 / height for i > 0
                 float height[3];       // [V] at the bus voltage of the test: in proportion to it
                 float shift[3];        // [V], against the mean of the legs
                 float rms; } loss_result;        // what the formula leaves of the measured voltages [V]
enum { LOSS_BUSY, LOSS_DONE, LOSS_TRIP, LOSS_FAILED };
void loss_start(const loss_config *c);
// In the PWM interrupt. i: currents without the zero errors and divided by the gains of leg_id; duty 0..32768.
// open: phase that must have BOTH transistors off, from the same period as the duty cycles, -1 if none.
int loss_period(const int32_t i[3], int32_t duty[3], int *open);
int loss_finish(float vbus, loss_result *r);      // once, after LOSS_DONE, not in the interrupt: a few tenths of a second on an F103
#ifdef __cplusplus
}
#endif
