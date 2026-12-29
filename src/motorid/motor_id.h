// The board measures its own motor: resistance, inductance, flux, dead time. Three phase currents, three Halls, no SimpleFOC.
// Candas1/simplefoc-work#139. Two tests, about 3.4 s in all: the wheel held still (resistance, dead time, both inductances), then free (flux, Halls, inertia, friction).
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Every input can be missing, and every constant already known can be given (all fields at 0: everything measured, nothing known):
//   phase currents   absent = MID_CURRENTS: the wheel is driven by voltage (volt_rest), NO OVERCURRENT PROTECTION; only the flux is found (with bus current: resistance and dead time too)
//   Halls            absent = MID_HALLS: only the still test
//   bus voltage      vbus = value by hand, or nominal value with mid_bus() at each period, or 0: unknown
//   bus current      with mid_bus(), bus_current = 1: used only without phase currents
// mid_result.how says for each constant if it was found, given, found up to a scale, or not found.
// Units: current 1/512 A, voltage 1/32768 of the bus voltage, angle 65536 per electrical turn, time in PWM periods.
enum { MID_CURRENTS = 1, MID_HALLS = 2 };                  // absent
enum { MID_R, MID_LQ, MID_LD, MID_FLUX, MID_DEAD, MID_INERTIA, MID_DRY, MID_VISCOUS, MID_VALUES };   // how[]
// NO: cannot be found with these inputs. PER_VOLT: value for a bus of 1 V, to multiply by the bus voltage.
enum { MID_NO, MID_FOUND, MID_GIVEN, MID_PER_VOLT };
typedef struct { int32_t kp, ki;        // current loop, voltage unit per current unit, x4096
                 int32_t level;         // current of the test (3 A = 1536)
                 int32_t trip;          // the test stops above this current
                 int32_t late;          // part of a period still under the previous duty cycles, x32768 (32768: compare values used one period later)
                 int32_t hall_lower[8];  // per Hall code (A = 1, B = 2, C = 4): angle where its sector starts, -1: not a sector
                 int32_t noise;         // variance of a current reading, measured at rest
                 int32_t pole_pairs;    // only for the mechanical values below, 0: not given, they stay 0
                 float vbus;            // [V], 0: not known
                 int32_t volt_held;     // wheel held: stops above this voltage (about twice what the test current needs), 0: no such check
                 uint8_t absent, bus_current;
                 int32_t volt_rest;     // only without phase currents: voltage that gives the test current at rest, dead time loss included
                 struct { float r, lq, ld, flux, dead; } known;     // 0: to find
               } mid_config;
typedef struct { float amps, loss; } mid_still;           // current in phase A (half of it comes back in B and C), voltage lost by the switching [V]
typedef struct { float r, lq, flux, dead;                // ohm, henry (across the magnets), V.s/rad (electrical), second
                 float ld, q;                            // henry (along the magnets); loss of the dead time that is missing at low current: q / current [V.A]
                 float r_margin;                         // r is right within this, 95 % of the times, for the noise only [ohm]
                 float phase[3];                         // dead time of each phase [s]
                 float hall[3];                          // placement error of each Hall, against their mean [electrical degrees]
                 mid_still still[5];                     // measured loss at five currents, for a dead time compensation
                 float left;                             // free wheel test: rms voltage that the effects do not explain [V]
                 float r_turning;                        // checks, not constants: resistance found by the free wheel test alone (rough)...
                 float uneven;                           // ...and gap between the angle of the Halls and the one calculated, rms [electrical degrees]
                 float used;                             // part of the free wheel test with current in the three phases
                 float inertia, dry, viscous;            // free wheel test: kg.m^2, N.m, N.m.s/rad (mechanical)
                 float bump;                             // torque that comes back once per turn of the wheel (amplitude) [N.m]
                 float inertia_margin, dry_margin, viscous_margin; // right within this about 95 % of the times on the simulator; without the gain error of the current sensors
                 uint8_t how[MID_VALUES];                // see MID_NO...
                 float vbus;                             // the one given, or found from a constant already known [V], 0: not known
               } mid_result;
// TRIP: too much current. FAILED: impossible Hall code, or no usable result. BLIND: the voltage rises without its current (dead sensor, open phase).
enum { MID_BUSY, MID_DONE, MID_TRIP, MID_FAILED, MID_BLIND };
void mid_limit(mid_config *c, float amps);                             // current limit of the motor: jumps of 60 % of it, so that the peaks stay below; stops above it
void mid_start(const mid_config *c);
int mid_period(const int32_t i[3], uint32_t halls, int32_t duty[3]);   // in the PWM interrupt; duty 0..32768
void mid_bus(int32_t vbus, int32_t ibus);                              // before mid_period, if measured: 32768 = cfg.vbus, 1/4096 A (else 32768, 0)
void mid_poll(void);                                                   // in the main loop, at least every few ms
int32_t mid_sine(uint32_t a);                                          // 65536 per turn -> +-32767, shared with angle_id.c
int mid_finish(float ts, mid_result *r);                               // once, after MID_DONE
#ifdef __cplusplus
}
#endif
