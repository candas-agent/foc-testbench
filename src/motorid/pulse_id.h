// Two finer constants of the motor and of the board (Candas1/simplefoc-work#139): how much the inductance falls when the current grows (saturation),
// and the delay between a new duty cycle and the current that is read. Wheel held by a current along phase A, square voltage added to it: the
// current draws a triangle; its slope at each point is the inductance there, its shift is the delay. 1.1 s.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define PULSE_HALF 4                    // periods of each side of the square
// Units as motor_id.h: current 1/512 A, voltage 1/32768 of the bus voltage
typedef struct { int32_t kp, ki, level, trip, volt_max;   // as angle_id.h; volt_max without the square
                 int32_t dv_d, dv_q;    // height of the square, see pulse_volts
               } pulse_config;
typedef struct { float delay;           // from the call that gives a duty cycle to the current that it changes, as seen by the readings [periods]
                 float ld[PULSE_HALF - 1], id[PULSE_HALF - 1];   // inductance along the magnets [H] at these currents [A]
                 float lq0, lq1, iq;    // across: around 0 A, and around iq [A]
               } pulse_result;
enum { PULSE_BUSY, PULSE_DONE, PULSE_TRIP, PULSE_BLIND };
int32_t pulse_volts(float ts, float vbus, float l, float amps);   // square that makes the current swing by +-amps: dv_d with 0.4 x level, dv_q with 0.45 x level (no phase current changes sign)
void pulse_start(const pulse_config *c);
int pulse_period(const int32_t i[3], int32_t duty[3]);
int pulse_finish(float ts, float vbus, float r, pulse_result *res);   // r: resistance of a phase
#ifdef __cplusplus
}
#endif
