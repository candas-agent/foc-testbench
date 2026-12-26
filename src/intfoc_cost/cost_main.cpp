/**
 * Time of the integer FOC firmware (src/intfoc) on a board without FPU, calculation only.
 * NO PERIPHERAL: no PWM, ADC or pin is configured, the motor cannot move. The ADC codes and hall levels come from
 * variables in RAM (a rotor turning at a steady speed, a hall edge every 16 periods, 2 A, a little noise), the compare
 * values go to variables in RAM. Counted: everything from the ADC codes to the compare values. Not counted: register
 * accesses and the interrupt entry.
 * Interrupts are off while a run is timed. Results in the global `ifoc_cost`, read by tools/intfoc_cost_read.py.
 * The same file built on a PC (IFOC_COST_HOST, test_native/intfoc/build.sh) prints the check sums of the compare
 * values, to verify that the board computes the same thing.
 */
#include "../intfoc/intfoc.h"
using namespace ifoc;

#ifdef IFOC_COST_HOST
#include <cstdio>
static inline uint32_t cycles() { return 0; }
static inline void irqOff() {}
static inline void irqOn() {}
static const uint32_t SystemCoreClock = 0;
#else
#include <Arduino.h>
static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }  // DWT_CYCCNT
static inline void irqOff() { noInterrupts(); }
static inline void irqOn() { interrupts(); }
#endif

#define COST_MAGIC 0x1F0CC057u
enum Run { R_FAST, R_FAST_SLOW16, R_FAST_SLOW1, R_FAST_FILTER, R_VOLTAGE, R_SPEED_SLOW16, R_SLOW_ALONE, N_RUNS };
struct Results {
  uint32_t magic, state, cpu_hz, n_runs;
  uint32_t mean[N_RUNS], max[N_RUNS];   // [cycles]
  uint32_t sum[N_RUNS];                 // check sum of the compare values
  uint32_t fault[N_RUNS];
} ifoc_cost;

#define N_IN 256
#define N_STEPS 4096
static uint16_t in_a[N_IN], in_b[N_IN];
static uint8_t in_hall[N_IN];
static volatile int32_t adc_a, adc_b, hall_pins;   // what the ADC and the input registers would hold
static volatile int32_t ccr[3];                    // what the timer compare registers would hold
static uint32_t empty_cost;

static void hallTable(int32_t lower[8]) {  // codes 4 6 2 3 1 5 forward, sectors of 60 degrees from 30 degrees
  static const uint8_t order[6] = {4, 6, 2, 3, 1, 5};
  for (int c = 0; c < 8; c++) lower[c] = HALL_UNUSED;
  for (int k = 0; k < 6; k++) lower[order[k]] = (30 + 60 * k) * 65536 / 360;
}

// rotor at a steady speed: 256 periods = 16 sectors (683 angle units per period, about 95 Hz electrical at 16 kHz)
static void makeInputs() {
  static const uint8_t order[6] = {4, 6, 2, 3, 1, 5};
  uint32_t seed = 12345;
  for (int k = 0; k < N_IN; k++) {
    const uint32_t angle = (uint32_t)(k * 65536 / 96) & 0xFFFF;                  // 96 periods per turn
    const uint32_t sector = (((angle - 5461) & 0xFFFF) * 6) >> 16;               // from 30 degrees
    in_hall[k] = order[sector];
    seed = seed * 1664525u + 1013904223u;
    const int32_t noise_a = (int32_t)((seed >> 24) & 7) - 3, noise_b = (int32_t)((seed >> 16) & 7) - 3;
    // 2 A of q current: 67 codes on this board (inverting amplifiers), phase B 120 degrees later
    in_a[k] = (uint16_t)(2048 + ((67 * sineOf((angle_t)angle)) >> 15) + noise_a);
    in_b[k] = (uint16_t)(2048 + ((71 * sineOf((angle_t)(angle - 21845))) >> 15) + noise_b);
  }
}

static void run(Run which) {
  Settings s;
  hallTable(s.hall_lower);
  s.cur_ki_V_per_As = 120;
  s.speed_kp_mA_per_rad_s = 200;
  s.speed_ki_mA_per_rad = 300;
  s.offset_periods_log2 = 8;
  s.slow_every = which == R_FAST_SLOW1 ? 1 : 16;
  s.slow_in_fast_step = which == R_FAST_SLOW16 || which == R_FAST_SLOW1 || which == R_SPEED_SLOW16;
  if (which == R_FAST_FILTER) s.cur_filter_us = 300;
  static Controller c;
  c = Controller();
  c.configure(s);
  c.setMode(which == R_VOLTAGE ? MODE_VOLTAGE : which == R_SPEED_SLOW16 || which == R_SLOW_ALONE ? MODE_SPEED : MODE_CURRENT);
  c.setCurrent_mA(2000);
  c.setVoltage_mV(6000);
  c.setSpeed_mrad_s(40000);
  c.enable(in_hall[0]);
  int32_t cmp[3];
  for (int k = 0; k < (1 << s.offset_periods_log2); k++) c.fastStep(2048, 2048, in_hall[0], cmp);  // zero of the currents
  uint32_t total = 0, worst = 0, sum = 0;
  irqOff();
  for (int k = 0; k < N_STEPS; k++) {
    adc_a = in_a[k & (N_IN - 1)];
    adc_b = in_b[k & (N_IN - 1)];
    hall_pins = in_hall[k & (N_IN - 1)];
    uint32_t t;
    if (which == R_SLOW_ALONE) {
      c.fastStep(adc_a, adc_b, hall_pins, cmp);
      const uint32_t t0 = cycles();
      c.slowStep();
      t = cycles() - t0;
    } else {
      const uint32_t t0 = cycles();
      c.fastStep(adc_a, adc_b, hall_pins, cmp);
      ccr[0] = cmp[0]; ccr[1] = cmp[1]; ccr[2] = cmp[2];
      t = cycles() - t0;
    }
    t -= empty_cost;
    total += t;
    if (t > worst) worst = t;
    sum = sum * 31 + (uint32_t)(cmp[0] + 3 * cmp[1] + 7 * cmp[2]) + (uint32_t)c.iq_target_;
  }
  irqOn();
  ifoc_cost.mean[which] = total / N_STEPS;
  ifoc_cost.max[which] = worst;
  ifoc_cost.sum[which] = sum;
  ifoc_cost.fault[which] = c.fault;
}

void setup() {
#ifndef IFOC_COST_HOST
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
#endif
  ifoc_cost.magic = COST_MAGIC;
  ifoc_cost.state = 1;
  ifoc_cost.cpu_hz = SystemCoreClock;
  ifoc_cost.n_runs = N_RUNS;
  empty_cost = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty_cost) empty_cost = t; }
  makeInputs();
  for (int r = 0; r < N_RUNS; r++) run((Run)r);
  ifoc_cost.state = 5;  // done
}

void loop() {}

#ifdef IFOC_COST_HOST
int main() {
  setup();
  for (int r = 0; r < N_RUNS; r++) std::printf("%s0x%08x", r ? " " : "", (unsigned)ifoc_cost.sum[r]);
  std::printf("\n");
  for (int r = 0; r < N_RUNS; r++) if (ifoc_cost.fault[r]) { std::printf("fault %u in run %d\n", (unsigned)ifoc_cost.fault[r], r); return 1; }
  return 0;
}
#endif
