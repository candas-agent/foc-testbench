/**
 * Time of one period of small networks with memory (GRU), next to the current loop of SimpleFOC and to the integer
 * current loop of src/fastmath, on the same board and in the same program. Generic measurement: the weights are random.
 * NO PERIPHERAL: no PWM, ADC or pin is configured (except the serial port when NT_SERIAL is set), the motor cannot move.
 *   sizes: 8, 12, 16, 24, 32 cells; 12 inputs and 3 outputs, or 7 inputs and 2 outputs
 *   variants: see enum Kind. The variants with weights written as shifts come from tools/nettime_gen.py (NT_SET).
 * Results in the global `nt`, read by tools/nettime.py (and printed on the serial port with NT_SERIAL).
 */
#include <Arduino.h>
#ifndef NT_SHIFT_ONLY
#include <SimpleFOC.h>
#include "../fastmath/fastfoc.h"
#endif
#include <string.h>
#include <unistd.h>
#include "netkernels.h"

#define NT_MAGIC 0x4E455431u
#define N_MAX 32
enum Kind {
  K_C16, K_C8, K_C16_O2, K_C8_O2,   // C loops, table of weights of 16 / 8 bits, -Os then -O2
  K_A16, K_A8,                      // assembler kernel (netkernels.h): M3 MLA, M4 SMLAD (8 bits: + SXTB16)
  K_SH1, K_SH2,                     // weights = one / two powers of 2, written as shifts and additions
  K_A16_PTR, K_A16_RAM, K_A16_CCM,  // the 16 bit kernel called through a pointer: in flash, copied to RAM, to the CCM RAM
  K_F32,                            // C loops with floats (FPU only)
  K_SHA1, K_SHA2,                   // the shifts and additions in assembler
  K_FG_C16_O2, K_FG_A16, K_FG_A8,   // FastGRNN cell (one set of sums, hard sigmoid and tanh): C -O2, assembler kernels
  K_FOC_DEV = 20, K_FOC_FIXED, K_FOC_FIXED_INT,  // loopFOC of SimpleFOC dev; integer loop; + hall position in integers
  K_EMPTY = 30                      // the call of an empty function, as a check of the method
};
struct Entry { uint8_t n, ni, no, kind; uint32_t mean, min, max; };   // no: outputs + 64 x pass (see flashPass)
struct Results {
  uint32_t magic, state, cpu_hz, count, ccm_ok, heap_end, flash_acr;
  char set[8];                      // set of shift networks in this firmware (tools/nettime_gen.py)
  Entry e[240];
} nt;

#ifdef __ARM_FEATURE_DSP
typedef int16_t NkIn;
#define POOL_BYTES 8800
#else
typedef int32_t NkIn;
#define POOL_BYTES 17600
#endif
alignas(4) static uint8_t pool[POOL_BYTES];        // weights of the variant being measured
static int32_t bias[3 * N_MAX + 4];
static float biasf[3 * N_MAX + 4];
struct Table {                                      // in flash, as a real firmware would keep them
  int16_t v[1024];
  constexpr Table(int mul, int off) : v() { for (int i = 0; i < 1024; i++) v[i] = (i - off) * mul; }
};
static constexpr Table sig_table(4, 0), tnh_table(8, 512);
static const int16_t* const sig = sig_table.v;
static const int16_t* const tnh = tnh_table.v;
static int32_t zeta = 3000, nu = 200;
static inline int32_t hardSig(int32_t a) { a = (a >> 14) + 2048; return a < 0 ? 0 : a > 4096 ? 4096 : a; }
static inline int32_t hardTanh(int32_t a) { a >>= 14; return a < -4096 ? -4096 : a > 4096 ? 4096 : a; }
static int32_t h[N_MAX], duty[3];
static float hf[N_MAX];
static volatile int32_t raw[8];
static volatile uint32_t out[4];
static K4 kptr;
static inline int32_t look(const int16_t* t, int32_t a) { a = (a >> 14) + 512; if (a < 0) a = 0; if (a > 1023) a = 1023; return t[a]; }

#define NT_FLOAT_OK 1
#define GS_N 8
#define GS_NI 12
#define GS_NO 3
#include "gru_all.inc"
#define NT_FLOAT_OK 1
#define GS_N 12
#define GS_NI 12
#define GS_NO 3
#include "gru_all.inc"
#define NT_FLOAT_OK 1
#define GS_N 16
#define GS_NI 12
#define GS_NO 3
#include "gru_all.inc"
#define NT_FLOAT_OK 0
#define GS_N 24
#define GS_NI 12
#define GS_NO 3
#include "gru_all.inc"
#define NT_FLOAT_OK 0
#define GS_N 32
#define GS_NI 12
#define GS_NO 3
#include "gru_all.inc"
#define NT_FLOAT_OK 1
#define GS_N 8
#define GS_NI 7
#define GS_NO 2
#include "gru_all.inc"
#define NT_FLOAT_OK 1
#define GS_N 12
#define GS_NI 7
#define GS_NO 2
#include "gru_all.inc"
#define NT_FLOAT_OK 1
#define GS_N 16
#define GS_NI 7
#define GS_NO 2
#include "gru_all.inc"
#define NT_FLOAT_OK 0
#define GS_N 24
#define GS_NI 7
#define GS_NO 2
#include "gru_all.inc"
#define NT_FLOAT_OK 0
#define GS_N 32
#define GS_NI 7
#define GS_NO 2
#include "gru_all.inc"
#include "shift_gen.inc"

struct Row { uint8_t n, ni, no, kind; void (*step)(); };
#define ROWS_INT(n, ni, no) {n, ni, no, K_C16, step_c16_##n##_##ni}, {n, ni, no, K_C8, step_c8_##n##_##ni}, \
  {n, ni, no, K_C16_O2, step_c16o2_##n##_##ni}, {n, ni, no, K_C8_O2, step_c8o2_##n##_##ni}, \
  {n, ni, no, K_A16, step_a16_##n##_##ni}, {n, ni, no, K_A8, step_a8_##n##_##ni}, {n, ni, no, K_A16_PTR, step_a16p_##n##_##ni}, \
  {n, ni, no, K_FG_C16_O2, step_fgc16o2_##n##_##ni}, {n, ni, no, K_FG_A16, step_fga16_##n##_##ni}, {n, ni, no, K_FG_A8, step_fga8_##n##_##ni},
#ifdef __ARM_FP
#define ROWS_F(n, ni, no) {n, ni, no, K_F32, step_f32_##n##_##ni},
#else
#define ROWS_F(n, ni, no)
#endif
static const Row rows[] = {
#ifndef NT_SHIFT_ONLY
  ROWS_INT(8, 12, 3) ROWS_F(8, 12, 3) ROWS_INT(12, 12, 3) ROWS_F(12, 12, 3) ROWS_INT(16, 12, 3) ROWS_F(16, 12, 3)
  ROWS_INT(24, 12, 3) ROWS_INT(32, 12, 3)
  ROWS_INT(8, 7, 2) ROWS_F(8, 7, 2) ROWS_INT(12, 7, 2) ROWS_F(12, 7, 2) ROWS_INT(16, 7, 2) ROWS_F(16, 7, 2)
  ROWS_INT(24, 7, 2) ROWS_INT(32, 7, 2)
#endif
  NT_SHIFT_ROWS
  {0, 0, 0, K_EMPTY, nullptr}
};

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
static uint32_t empty_cost, rnd = 7, pass = 0;
static inline uint32_t next() { rnd = rnd * 1664525u + 1013904223u; return rnd; }
__attribute__((noinline)) static void emptyStep() { asm volatile("nop"); }

struct Stat {
  uint32_t sum = 0, lo = 0xFFFFFFFFu, hi = 0, n = 0;
  void add(uint32_t t) { sum += t; if (t < lo) lo = t; if (t > hi) hi = t; n++; }
};
static void store(int n, int ni, int no, int kind, const Stat& s) {
  if (nt.count >= sizeof(nt.e) / sizeof(nt.e[0])) return;
  nt.e[nt.count++] = {(uint8_t)n, (uint8_t)ni, (uint8_t)(no | pass << 6), (uint8_t)kind, s.sum / s.n, s.lo, s.hi};
}
static void newInputs() {
  raw[0] = next() >> 29; raw[1] = next() >> 17; raw[2] = 1900 + (next() >> 24); raw[3] = 1900 + (next() >> 24);
  raw[4] = (int32_t)(next() >> 20) - 2048; raw[5] = (int32_t)(next() >> 20) - 2048;
}
// one network: random weights, a few periods not counted, then 64 periods with the interrupts off
static void measure(const Row& r, int kind) {
  for (unsigned i = 0; i < sizeof(pool); i++) pool[i] = next() >> 24;
  if (r.kind == K_F32) { float* f = (float*)pool; for (unsigned i = 0; i < sizeof(pool) / 4; i++) f[i] = (int32_t)(next() >> 16) - 32768; }
  for (int k = 0; k < N_MAX; k++) { h[k] = (int32_t)(next() >> 20) - 2048; hf[k] = h[k]; }
  for (int k = 0; k < 3 * N_MAX + 4; k++) biasf[k] = bias[k] = (int32_t)next() >> 8;
  Stat st;
  for (int i = -8; i < 64; i++) {
    newInputs();
    noInterrupts();
    const uint32_t t0 = cycles();
    r.step();
    const uint32_t t = cycles() - t0 - empty_cost;
    interrupts();
    if (i >= 0) st.add(t);
  }
  store(r.n, r.ni, r.no, kind, st);
}

#ifndef NT_SHIFT_ONLY
// ---------- the two current loops, as in src/loopcost (library) and src/fastmath (integers): registers replaced by RAM
#define ARR 2000
#define VBUS 26.0f
#define N_IN 96
static volatile int32_t adc[4];
static volatile uint32_t ccr[3];
static const float ADC_CONV = 3.3f / 4096.0f;
extern "C" {
__attribute__((noinline)) void __wrap__Z19_writeDutyCycle6PWMfffP10PhaseStatePv(float a, float b, float c, PhaseState* s, void*) {
  uint32_t d1 = a * ARR, d2 = b * ARR, d3 = c * ARR;
  if (s[0] == PhaseState::PHASE_OFF) d1 = 0;
  if (s[1] == PhaseState::PHASE_OFF) d2 = 0;
  if (s[2] == PhaseState::PHASE_OFF) d3 = 0;
  ccr[0] = d1; ccr[1] = d2; ccr[2] = d3;
}
__attribute__((noinline)) float __wrap__Z22_readADCVoltageLowSideiPKv(int pin, const void*) { return adc[pin & 3] * ADC_CONV; }
__attribute__((noinline)) void __wrap__Z30_startADC3PinConversionLowSidev() {}
}
BLDCDriver6PWM driver(1, 2, 3, 4, 5, 6);
LowsideCurrentSense cs(0.0108f, -2.5f, 1, 2);
struct RamHall : HallSensor {               // the edges that the pins would have given
  RamHall() : HallSensor(1, 2, 3, 15) {}
  long edge_ts = 0, edge_diff = 35000;
  float getVelocity() override {
    if ((long)(_micros() - edge_ts) > edge_diff * 2) return 0;
    return direction * (_2PI / (float)cpr) / (edge_diff / 1000000.0f);
  }
} hall;
struct RamHw : fast::Hw {
  void raw(int32_t* a, int32_t* b) override { *a = adc[1]; *b = adc[2]; }
  void ticks(int32_t a, int32_t b, int32_t c) override { ccr[0] = a; ccr[1] = b; ccr[2] = c; }
  bool phase(uint32_t* p) override { *p = hall.electric_sector * 10923u; return true; }
} hw;
BLDCMotor dev(15);
fast::FastFixed fixed(15), fixed_int(15);
static int32_t in_adc[N_IN][2];

static void setupMotor(BLDCMotor& m) {
  m.linkDriver(&driver); m.linkSensor(&hall); m.linkCurrentSense(&cs);
  m.torque_controller = TorqueControlType::foc_current;
  m.controller = MotionControlType::torque;
  m.foc_modulation = FOCModulationType::SpaceVectorPWM;
  m.sensor_direction = Direction::CCW;
  m.zero_electric_angle = 2.09f;
  m.voltage_limit = VBUS / _SQRT3;
  m.current_limit = 2;
  m.current_sp = 0.8f;
  const float bw = 100;  // [Hz], as on the bench
  m.PID_current_q.P = m.PID_current_d.P = 0.4e-3f * _2PI * bw;
  m.PID_current_q.I = m.PID_current_d.I = 0.17f * _2PI * bw;
  m.PID_current_q.limit = m.PID_current_d.limit = m.voltage_limit;
  m.LPF_current_q.Tf = m.LPF_current_d.Tf = 1 / (_2PI * bw * 5);
  m.PID_velocity.limit = m.current_limit;
  m.enabled = 1;                           // a variable: enable() is not called
  m.motor_status = FOCMotorStatus::motor_ready;
}
static void measureLoop(BLDCMotor& m, int kind) {
  Stat st;
  for (int i = -32; i < 4 * N_IN; i++) {
    const int k = (i + 32) % N_IN;
    hall.electric_sector = k % 6; hall.electric_rotations = 40 + k / 6; hall.edge_ts = _micros();
    adc[1] = in_adc[k][0]; adc[2] = in_adc[k][1];
    const uint32_t t0 = cycles();
    m.loopFOC();
    const uint32_t t = cycles() - t0 - empty_cost;
    if (i >= 0) st.add(t);
  }
  store(0, 0, 0, kind, st);
}

#endif

// ---------- the 16 bit kernel copied to RAM
alignas(4) static uint8_t ram_code[NK_PAIR ? 640 : 1152];
static void measureRam() {
  nt.heap_end = (uint32_t)sbrk(0);
#ifdef __ARM_FEATURE_DSP
  // STM32G431: the CCM RAM (10 KB) is at 0x10000000 on the code bus, and also at 0x20005800 at the end of the normal RAM,
  // where the linker only puts the stack (top of the RAM). Used only when the data and the heap end below it.
  nt.ccm_ok = nt.heap_end < 0x20005800u && (uint32_t)&nt > 0x20000000u;
#endif
  for (const Row& r : rows) {
    if (r.kind != K_A16_PTR) continue;
    const int nb = r.ni + r.n, turns = NK_PAIR ? (nb + 1) / 2 : nb;
    const K4 flash = k16For(turns);
    const char* from = (const char*)((uint32_t)flash & ~1u);
    const uint32_t size = k16End(turns) - from;
    kptr = flash; measure(r, K_A16_PTR);
    if (size > sizeof(ram_code)) continue;
    memcpy(ram_code, from, size);
    kptr = (K4)((uint32_t)ram_code | 1u); measure(r, K_A16_RAM);
    if (nt.ccm_ok) {
      memcpy((void*)0x10000000u, from, size);
      kptr = (K4)(0x10000000u | 1u); measure(r, K_A16_CCM);
    }
  }
}

// everything once. Passes 1 and 2 (other settings of the flash, see setup): a few kinds only
static bool inLaterPasses(int kind) {
  return kind == K_C16_O2 || kind == K_A16 || kind == K_A8 || kind == K_FG_A16 || kind == K_SH1 || kind == K_SHA1 || kind == K_SHA2;
}
static void runAll() {
  { Stat st; for (int i = 0; i < 64; i++) { const uint32_t t0 = cycles(); emptyStep(); st.add(cycles() - t0 - empty_cost); } store(0, 0, 0, K_EMPTY, st); }
  for (const Row& r : rows) if (r.step && r.kind != K_A16_PTR && (pass == 0 || inLaterPasses(r.kind))) measure(r, r.kind);
  if (pass == 0) measureRam();

#ifndef NT_SHIFT_ONLY
  measureLoop(dev, K_FOC_DEV);
  measureLoop(fixed, K_FOC_FIXED);
  measureLoop(fixed_int, K_FOC_FIXED_INT);
#endif
}

static void report() {
#ifdef NT_SERIAL
  Serial.print("BEGIN nettime "); Serial.print(nt.set); Serial.print(' '); Serial.print(nt.cpu_hz); Serial.print(' '); Serial.print(nt.ccm_ok); Serial.print(' '); Serial.print(nt.heap_end, HEX); Serial.print(' '); Serial.println(nt.flash_acr, HEX);
  for (uint32_t i = 0; i < nt.count; i++) {
    const Entry& e = nt.e[i];
    Serial.print("NT "); Serial.print(e.n); Serial.print(' '); Serial.print(e.ni); Serial.print(' '); Serial.print(e.no); Serial.print(' ');
    Serial.print(e.kind); Serial.print(' '); Serial.print(e.mean); Serial.print(' '); Serial.print(e.min); Serial.print(' '); Serial.println(e.max);
  }
  Serial.println("END");
#endif
}

void setup() {
#ifdef NT_SERIAL
  Serial.begin(115200);
#endif
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);  // DEMCR.TRCENA
  *(volatile uint32_t*)0xE0001004 = 0;
  *(volatile uint32_t*)0xE0001000 |= 1u;          // DWT_CYCCNT on
  nt.magic = NT_MAGIC; nt.cpu_hz = SystemCoreClock; nt.flash_acr = *(volatile uint32_t*)0x40022000;
  strncpy(nt.set, NT_SET_NAME, sizeof(nt.set) - 1);
  empty_cost = 0xFFFFFFFFu;
  for (int i = 0; i < 32; i++) { const uint32_t t0 = cycles(), t = cycles() - t0; if (t < empty_cost) empty_cost = t; }

#ifndef NT_SHIFT_ONLY
  uint32_t g = 1;
  for (int i = 0; i < N_IN; i++) {          // 0.8 A on q at the angle of the input, with a few codes of noise
    const float el = -(float)(i % 6) * _PI_3 - 2.09f;
    for (int k = 0; k < 2; k++) {
      g ^= g << 13; g ^= g >> 17; g ^= g << 5;
      in_adc[i][k] = 2048 + (int32_t)(0.8f * sinf(el - k * _120_D2R) * 0.0108f * 2.5f / ADC_CONV) + (int32_t)(g >> 8) % 5 - 2;
    }
  }
  driver.voltage_power_supply = driver.voltage_limit = VBUS;   // init() is not called: it would configure the timer
  driver.initialized = true;
  driver.setPhaseState(PhaseState::PHASE_ON, PhaseState::PHASE_ON, PhaseState::PHASE_ON);
  cs.offset_ia = cs.offset_ib = cs.offset_ic = 2048 * ADC_CONV;
  cs.linkDriver(&driver);
  cs.initialized = true;
  hall.direction = Direction::CW;
  hall.use_interrupt = true;                // update() copies the state, reads no pin
  hw.offset_a = hw.offset_b = 2048;
  hw.amps_a = ADC_CONV * cs.gain_a; hw.amps_b = ADC_CONV * cs.gain_b;
  hw.arr = ARR;
  setupMotor(dev); setupMotor(fixed); setupMotor(fixed_int);
  fixed.hw = fixed_int.hw = &hw;
  fixed_int.int_angle = true;
  fixed.config(); fixed_int.config();
  fixed.restart(); fixed_int.restart();
#endif
  nt.state = 1;
  runAll();
#ifdef STM32G4xx
  // The Arduino core runs the flash of the G431 with 8 wait states, caches on, prefetch off (FLASH_ACR 0x40608 read on the
  // board). Pass 1: + prefetch. Pass 2: + 4 wait states, the value of ST's LL template for 170 MHz in boost mode
  // (STM32CubeG4 Projects/NUCLEO-G431KB/Templates_LL; the table of RM0440 was not read: not verified).
  const uint32_t acr = FLASH->ACR;
  nt.state = 2; pass = 1;
  FLASH->ACR = acr | FLASH_ACR_PRFTEN;
  runAll();
  nt.state = 3; pass = 2;
  FLASH->ACR = (acr & ~FLASH_ACR_LATENCY) | FLASH_ACR_PRFTEN | FLASH_ACR_LATENCY_4WS;
  runAll();
  FLASH->ACR = acr;
  pass = 0;
#endif
  nt.state = 5;
  report();
}

void loop() {
#ifdef NT_SERIAL
  delay(3000);
  report();
#endif
}
