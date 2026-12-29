// Gains of the SimpleFOC loops from the constants that the board measured (Candas1/simplefoc-work#139). Units of SimpleFOC, foc_current mode.
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { float r, l;            // ohm, henry (the smaller of ld and lq)
                 float flux, pole_pairs, inertia;   // V.s/rad (electrical), kg.m^2
                 float loop;            // time between two loopFOC [s]
                 float outer;           // time between two move() [s]
                 float steps;           // steps of the sensor per turn (Halls: 6 x pole pairs; magnetic sensor: 0)
                 float slowest;         // with Halls: lowest speed to hold well [rad/s]. Slower: softer loop
               } tune_config;
typedef struct { float p, i, tf; } tune_loop;      // proportional, integral, time constant of the low pass filter
typedef struct { tune_loop current, velocity; float current_bandwidth, velocity_bandwidth; } tune_result;   // [rad/s]
void tune(const tune_config *c, tune_result *r);
#ifdef __cplusplus
}
#endif
