// The board measures its own motor: resistance, inductance, flux, dead time. Three phase currents, three Halls, no SimpleFOC.
// Candas1/simplefoc-work#139. Two tests, about 3.4 s in all: the wheel held still (resistance, dead time, both inductances), then free (flux, Halls, inertia, friction).
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Units: current 1/512 A, voltage 1/32768 of the bus voltage, angle 65536 per electrical turn, time in PWM periods.
typedef struct { int32_t kp, ki;        // current loop, voltage unit per current unit, x4096
                 int32_t level;         // current of the test (3 A = 1536)
                 int32_t trip;          // the test stops above this current
                 int32_t late;          // part of a period still under the previous duty cycles, x32768 (32768: compare values used one period later)
                 int32_t hall_lower[8];  // per Hall code (A = 1, B = 2, C = 4): angle where its sector starts, -1: not a sector
                 int32_t noise;         // variance of a current reading, measured at rest
                 int32_t pole_pairs; } mid_config;   // only for the mechanical values below, 0: not given, they stay 0
typedef struct { float amps, loss; } mid_still;           // current in phase A (half of it comes back in B and C), voltage lost by the switching [V]
typedef struct { float r, lq, flux, dead;                // ohm, henry (across the magnets), V.s/rad (electrical), second
                 float ld, q;                            // henry (along the magnets); loss of the dead time that is missing at low current: q / current [V.A]
                 float r_margin;                         // r is right within this, 95 % of the times, for the noise only [ohm]
                 float phase[3];                         // dead time of each phase [s]
                 float hall[3];                          // placement error of each Hall, against their mean [electrical degrees]
                 mid_still still[5];                     // measured loss at five currents, for a dead time compensation
                 float left;                             // free wheel test: rms voltage that the effects do not explain [V]
                 float inertia, dry, viscous;            // free wheel test: kg.m^2, N.m, N.m.s/rad (mechanical)
                 float bump;                             // torque that comes back once per turn of the wheel (amplitude) [N.m]
                 float inertia_margin, dry_margin, viscous_margin; } mid_result;   // right within this about 95 % of the times on the simulator; without the gain error of the current sensors
enum { MID_BUSY, MID_DONE, MID_TRIP, MID_FAILED };
void mid_start(const mid_config *c);
int mid_period(const int32_t i[3], uint32_t halls, int32_t duty[3]);   // in the PWM interrupt; duty 0..32768
void mid_poll(void);                                                   // in the main loop, at least every few ms
int mid_finish(float vbus, float ts, mid_result *r);                   // once, after MID_DONE
#ifdef __cplusplus
}
#endif
