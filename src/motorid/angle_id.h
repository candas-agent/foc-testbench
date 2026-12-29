// The board measures its own angle sensor (magnetic sensor, encoder): direction, pole pairs, electrical zero, and the error that comes back
// at each turn (magnet off centre or tilted). Candas1/simplefoc-work#139. No reference sensor: a current vector turns slowly and drags the rotor.
// One turn forward at the full current, one turn back at half of it: 1.8 s. The rotor lags a little behind the vector, by friction and by
// torque bumps; the lag doubles when the current is halved, the error of the sensor does not change. So both are told apart.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#ifndef ANGLE_WAVES
#define ANGLE_WAVES 4                   // error described by the waves that come back 1, 2, 3 and 4 times per turn; 4 or 8, others with .order
#endif
// Units as motor_id.h: current 1/512 A, voltage 1/32768 of the bus voltage, time in PWM periods. Angle of the sensor: 65536 per turn of the rotor.
typedef struct { int32_t kp, ki;        // current loop, as motor_id.h
                 int32_t level;         // current of the test
                 int32_t trip;          // the test stops above this current
                 int32_t volt_max;      // voltage never exceeded (about twice what the test current needs at rest): protects from a dead current sensor
                 int32_t volt_speed;    // allowed on top of it at full speed: 1.5 x back-EMF (flux x pole pairs x speed), 0 if small
                 int32_t turn;          // periods per turn, 0: 8192 (0.5 s at 16 kHz), too fast for a rotor that is heavy for its torque: see angle_turn
                 int32_t pole_pairs;    // 0: to find (0.5 to 1.5 s more)
                 int32_t order[ANGLE_WAVES];   // waves looked for, times per turn; 0: 1, 2, 3... For the cogging torque: its own waves (12 slots and 14
                                               // poles: 14, 28, 84) and a turn slow enough: order x speed of the rotor well below its swing, see angle_turn
               } angle_config;
typedef struct { int32_t direction;     // +1 or -1: the sensor counts with or against the phases A, B, C
                 int32_t pole_pairs;
                 uint32_t zero;         // reading of the sensor, error removed, times the direction, where the rotor faces phase A
                 int32_t c[ANGLE_WAVES], s[ANGLE_WAVES], order[ANGLE_WAVES];   // error of the sensor, 1/65536 of a turn x16
                 float peak;            // largest error of the sensor [mechanical degrees]
                 float bump[ANGLE_WAVES], bump_at[ANGLE_WAVES];// torque of each wave (bumps, cogging), part of the torque of the test current, and its phase:
                                         // torque = bump x cos(order x angle of the rotor - bump_at) [rad]
                 float friction;        // dry friction, part of the torque of the test current. Above 0.35 the test is refused (half the current would lose the rotor)
               } angle_result;
enum { ANGLE_BUSY, ANGLE_DONE, ANGLE_TRIP, ANGLE_FAILED, ANGLE_BLIND };   // FAILED: the rotor does not follow, often cured by a slower turn, or the pole pairs given are wrong
void angle_start(const angle_config *c);
int angle_period(const int32_t i[3], uint32_t raw, int32_t duty[3]);      // in the PWM interrupt; duty 0..32768
int angle_finish(angle_result *r);                                       // once, after ANGLE_DONE
int32_t angle_turn(float ts, float amps, int pole_pairs, float flux, float inertia);   // periods per turn for a motor that is known (even roughly)
// afterwards, with the result:
uint32_t angle_true(const angle_result *r, uint32_t raw);                 // angle of the rotor from phase A, error removed, 65536 per turn
uint32_t angle_halls(const angle_result *r, uint32_t raw);                // the three Halls that the rotor would have: input of the free wheel test of motor_id.h
#ifdef __cplusplus
}
#endif
