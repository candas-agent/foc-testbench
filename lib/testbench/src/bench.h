#pragma once
/**
 * Test bench core, shared by the interactive firmware (src/main.cpp) and the pio tests (test/).
 *
 * Hardware: hoverboard motor on a B-G431B-ESC1 or a GD32F130 split board (include/board_*.h),
 * no position sensor used (open loop only).
 * Safety: run timeout, overcurrent cut, optional heartbeat (see config.h).
 */
#include <Arduino.h>
#include <SimpleFOC.h>
#include "config.h"
#include "encoders/MXLEMMING_observer/MXLEMMINGObserverSensor.h"
#ifdef HALL_A_PIN
#include "encoders/smoothing/SmoothingSensor.h"
// hall edge log (bench.cpp hallLog): 8 bytes per edge, 1024 edges (8 KB) on the F103 (48 KB RAM). Off on the
// GD32F130 (8 KB RAM, ~97 % used with even 128 edges): define HALL_EDGE_N to enable it on another board.
// The PC must read faster than the buffer fills (1024 edges = 3.6 s at 20 rad/s).
#if !defined(HALL_EDGE_N) && defined(BOARD_STM32F103_SPLIT)
#define HALL_EDGE_N 1024
#endif
#ifdef HALL_EDGE_N
struct HallEdge {
  uint32_t t_us;                 // micros() in the hall interrupt
  int32_t count;                 // hall sectors since boot after the edge (electric_rotations*6 + sector)
};
extern "C" HallEdge hall_edges[HALL_EDGE_N];
extern "C" volatile uint32_t hall_edge_n;
#ifdef BENCH_HALL_TABLE_LOWER
// SV5 observer edge updates (ObsEdge, hall_table.h), same ring buffer scheme (tools/board_mem.py read_obs_edges)
#include "hall_table.h"
#define OBS_LOG_N 128
extern "C" ObsEdge obs_log[OBS_LOG_N];
extern "C" volatile uint32_t obs_log_n;
#endif
#endif
#endif

#ifdef BENCH_BOARD_HOOKS
// board specific code (lib/testbench/src/board_<board>.cpp), enabled by the board header
void board_preinit();            // bench_setup, after the bus voltage read, before the driver init
void board_step();               // every bench_step, before loopFOC
void board_hall_edge(uint32_t k);  // hall interrupt, after hall_edges[k] is written
void board_command(char* cmd);   // E command
// supply value the voltages are scaled by: SUPPLY_VOLTAGE, or (BENCH_SUPPLY_FROM_VBUS) the bus read at start-up;
// bench_supply_ok 0: that read was out of BENCH_SUPPLY_MIN..MAX (e.g. USB only): the motor is refused until a restart
extern float bench_supply_v;
extern int bench_supply_ok;
float bench_foc_voltage_limit();                          // closed-loop voltage limit now (FOC_VOLTAGE_LIMIT at boot)
void bench_set_session_voltage(float foc_v, float align_v);  // run-time limits (Phoque2 EM), caller checks the ceiling
#ifdef BENCH_BOARD_SENSOR
Sensor* board_sensor();          // motor sensor of the board, linked by EA (bench_align_sensor)
int bench_align_sensor(Sensor* s);  // SA for the board sensor: link, initFOC alignment (THE MOTOR MOVES), disable
#endif
#endif

extern BLDCMotor motor;
#ifdef BENCH_FAST_PWM  // lighter setPwm(), simplefoc-work #134
#include "fast_driver.h"
extern FastDriver6PWM driver;
#else
extern BLDCDriver6PWM driver;
#endif
#ifdef BENCH_FAST_CS  // lighter getPhaseCurrents(), simplefoc-work #134
#include "fast_current_sense.h"
extern FastLowsideCurrentSense currentSense;
#else
extern LowsideCurrentSense currentSense;
#endif
extern Commander command;
// commands and messages: Serial (ESC1 virtual COM port) or RTT (GD32 board, through the ST-Link)
extern Stream& bench_io;
extern bool cs_init_ok;  // false: current sense init failed, no motor command
// MXLEMMING sensorless observer, NOT linked to the motor: runs in parallel to the open loop
extern MXLEMMINGObserverSensor observer;

// Variables read with pyOCD (global, volatile so they are never optimised away)
// The layout is mirrored in tools/board_mem.py: update both together (DBG_MAGIC checks the version).
#define DBG_MAGIC 0xF0CDB007u
struct DebugVars {
  uint32_t magic;                // DBG_MAGIC
  uint32_t seq_head;             // update counter, written when the update ends (seq_tail when it starts): a probe
                                 // read (low address first) with seq_head != seq_tail overlapped an update (torn)
  float ia, ib, ic;              // measured phase currents [A]
  float comp_a, comp_b, comp_c;  // dead-time compensation added on each phase [V]
  float iq, id;                  // filtered dq currents [A] (foc_current mode)
  float uq, ud;                  // dq voltages [V]
  float electrical_angle;        // [rad]
  float velocity;                // [rad/s]
  float loop_us;                 // loopFOC period [us]
  float obs_angle;               // observer electrical angle [rad]
  float angle_err;               // observer angle - open loop angle, wrapped to [-pi, pi] [rad]
  uint32_t fault;                // last safety fault (0 none, 1 timeout, 2 overcurrent, 3 heartbeat)
  uint32_t enabled;              // motor enabled
  float vbus;                    // bus voltage measured at start-up [V], NAN if the board has no measurement
  uint32_t hall;                 // hall sensor state (0..7), 0 if the board has no hall sensors
  float sensor_angle;            // electrical angle from the sensor (0 if none) [rad]
  int32_t hall_count;            // hall sectors counted since boot (electric_rotations*6 + sector): position mod 6*pp
  uint32_t seq_tail;             // update counter, written when the update starts
};
extern volatile DebugVars dbg;
// snapshot on request (probe reads are slower than a loop and overlap updates): the probe writes dbg_snap_req = 1,
// the next updateDebug copies dbg into dbg_snap at once and clears dbg_snap_req; dbg_snap then stays still
extern volatile DebugVars dbg_snap;
extern volatile uint32_t dbg_snap_req;

// test bench state
extern float openloop_voltage;   // open loop voltage amplitude [V]
extern int equal_amplitude;      // 1: open loop voltage lowered by 4/pi*compensation
extern int observer_on;          // MXLEMMING observer updated every loop (DO0/DO1)
extern int sensor_aligned;       // 1 once the hall sensors are linked and aligned (SA): closed loop allowed

// --- main functions ---
void bench_setup();              // hardware init, motor DISABLED at the end
void bench_step();               // loopFOC + move + safety + debug + recorder (no serial commands)
void bench_loop();               // bench_step + serial commands
void bench_disable(const __FlashStringHelper* reason = nullptr);

// --- dead-time compensation ---
// compensation actually applied on each phase, same formula as BLDCMotor::setPhaseVoltage
void computeCompensation(float& ca, float& cb, float& cc);
// runs motor.calibrateDeadtimeCompensation, returns NOT_SET on failure
float bench_calibrate(float max_current);

// --- safety ---
extern uint32_t run_timeout_s;   // 0 = no timeout
extern float overcurrent_a;
extern int heartbeat_on;
extern volatile int fault;       // last fault: 0 none, 1 timeout, 2 overcurrent, 3 heartbeat

// --- recorder ---
// The layout is mirrored in tools/board_mem.py: update both together.
struct Sample {
  uint32_t t_us;     // time since the start of the recording
  float ia;          // measured phase A current [A]
  float comp_a;      // compensation added on phase A [V]
  float angle_err;   // observer angle error [rad]
  float iq;          // filtered q current motor.current.q [A]
  float en;          // motor enabled (1) or not (0)
};
// recorder state, C linkage so tools/board_mem.py finds the symbols in the ELF
#ifdef BENCH_CALIB_SAMPLES
// raw readings of the last current sense offset calibration (start-up: library hook SIMPLEFOC_CALIBRATION_HOOK, or XZ),
// read by tools/board_mem.py (#84): cal_buf = ADC counts of A, B interleaved; cal_seq + 1 per complete calibration;
// cal_info = {LSB [V], gain_a, gain_b, source (0 start-up, 1 XZ)}; cal_t_us = micros() at the first / last reading
#define CAL_SAMPLES 2000
extern "C" {
extern int16_t cal_buf[2 * CAL_SAMPLES];
extern volatile int32_t cal_n;
extern volatile int32_t cal_seq;
extern volatile uint32_t cal_t_us[2];
extern float cal_info[4];
}
void simplefoc_calibration_sample(int i, float va, float vb, float vc);
#if defined(BENCH_CALIB_VREF) && defined(STM32G4xx) && !defined(BENCH_SIMULATOR)
// ESC1 (#84): the internal reference VREFINT read with each calibration reading (ADC1 injected group, software start;
// the library uses the regular group + DMA on this board): cal_vref = ADC counts, cal_vref_info = {VREFINT_CAL
// factory counts, its VDDA [mV]}; VDDA = cal_vref_info[1] * cal_vref_info[0] / cal_vref
#define BENCH_HAS_CALIB_VREF
extern "C" {
extern int16_t cal_vref[CAL_SAMPLES];
extern uint16_t cal_vref_info[2];
}
#endif
#endif
extern "C" {
extern Sample rec_buf[RECORD_SAMPLES];
extern volatile int32_t rec_n;
extern volatile int32_t rec_running;
}
void rec_start(uint32_t period_us, bool auto_dump);
bool rec_done();
int rec_count();
const Sample* rec_data();
void rec_dump(Print& out);

// share of the samples where |ia| < 10% of the peak (peak estimated as sqrt(2)*rms, robust to noise)
// a pure sine gives ~0.064, the dead-time plateau around zero makes it larger
float zero_crossing_flatness(const Sample* s, int n);

// ripple (standard deviation) of the observer angle error [rad], around its circular mean
float angle_error_ripple(const Sample* s, int n);
