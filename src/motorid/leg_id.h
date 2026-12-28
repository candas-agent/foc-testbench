// The board compares its own three legs: current sensor gains, resistance and switching loss of each phase, wheel still.
// Candas1/simplefoc-work#139. One phase is left open and a current goes through the two others, so both sensors see the
// same current. The three pairs, both directions: 3.6 s. Works with two or three current sensors.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Units as motor_id.h: current 1/512 A, voltage 1/32768 of the bus voltage, time in PWM periods.
typedef struct { int32_t kp, ki;        // current loop, as motor_id.h
                 int32_t level;         // current of the test (3 A = 1536)
                 int32_t trip;          // the test stops above this current
                 uint32_t sensed; } leg_config;   // current sensors present: bit 0 A, 1 B, 2 C (at least two)
typedef struct { float gain[3];         // reading of the sensor / mean of the sensors (0: no sensor). Only the ratios: the common scale cannot be seen
                 float r[3];            // resistance of the phase, transistors and wire included [ohm], for the mean scale of the sensors
                 float dead[3];         // switching loss of the leg that follows the current sign, as a time per period, at the full current [s]
                 float dead_low[3];     // same at half of the current
                 float shift[3];        // voltage offset of the leg that does not follow the sign, as a time per period, against the mean of the legs [s]
                 float scatter;         // largest change of the voltage between two repeats of a step [s]: above 0.2 us the wheel was still swinging
                 float closure[2]; } leg_result;  // checks, 0 if all is well: shifts of the three pairs [s], gains of the three pairs (three sensors only)
enum { LEG_BUSY, LEG_DONE, LEG_TRIP, LEG_FAILED };
void leg_start(const leg_config *c);
// In the PWM interrupt; duty 0..32768. open: phase that must have BOTH transistors off, from the same period as the duty cycles.
int leg_period(const int32_t i[3], int32_t duty[3], int *open);
int leg_finish(float vbus, float ts, leg_result *r);   // once, after LEG_DONE
#ifdef __cplusplus
}
#endif
