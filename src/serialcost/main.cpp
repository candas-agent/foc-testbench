/**
 * What the serial port of the Arduino core (HardwareSerial, STM32 core 2.12) costs on the gen 1 board (STM32F103RC / GD32F103RC, 64 MHz).
 * Without power, without a motor and WITHOUT ANY WIRE: the received bytes are made by the chip itself. PB11 (RX of USART3) stays an input, its
 * internal pull resistor is switched up and down 115200 times per second by TIM6 + DMA2, so the processor does nothing for it. PB10 (TX) is
 * set back to an input: the bytes are sent inside the USART only, nothing is driven outside.
 *   SERIALCOST_PART 1  time of each interrupt, load, reading, printing, longest blocking; reception by DMA for comparison
 *   SERIALCOST_PART 2  loopFOC + move + Commander + monitor of SimpleFOC, same replaced functions as src/loopcost (no PWM, no ADC)
 *   SERIALCOST_PART 3  the all-integer firmware (src/intfoc_f103 of PR 71, scripts/fetch_intfoc.py), outputs off: start of its PWM interrupt
 * Times are in CPU cycles (DWT). Text in RAM, read by tools/fixcheck.py --elf.
 */
#include <Arduino.h>
#include <stdarg.h>
#include <math.h>

volatile uint32_t fixcheck_magic = 0, fixcheck_len = 0;
char fixcheck_log[8000];
static void say(const char* fmt, ...) {
  char b[200];
  va_list ap; va_start(ap, fmt);
  int n = vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  if (n > (int)sizeof b - 1) n = sizeof b - 1;
  if (fixcheck_len + n < sizeof fixcheck_log) { memcpy(fixcheck_log + fixcheck_len, b, n); fixcheck_len = fixcheck_len + n; }
}

static inline uint32_t cycles() { return *(volatile uint32_t*)0xE0001004; }
static void cycleCounterOn() {   // a debug probe that disconnects switches it off
  *(volatile uint32_t*)0xE000EDFC |= (1u << 24);
  *(volatile uint32_t*)0xE0001000 |= 1u;
}
static uint32_t ms(uint32_t n) { return SystemCoreClock / 1000 * n; }

struct Stat {
  uint32_t n = 0, lo = 0xFFFFFFFFu, hi = 0;
  uint64_t sum = 0;
  void add(uint32_t v) { n++; sum += v; if (v < lo) lo = v; if (v > hi) hi = v; }
  uint32_t mean() const { return n ? (uint32_t)(sum / n) : 0; }
};
static void line(const char* name, const Stat& s) {
  say("%-44s n %5lu  mean %6lu  min %6lu  max %6lu cycles\n", name, s.n, s.mean(), s.n ? s.lo : 0, s.hi);
}

// ---------------------------------------------------------------- the serial port and the bytes made on its RX pin
HardwareSerial S(PB11, PB10);
static uint32_t wave[1160];      // one word per bit for GPIOB->BSRR
static const char* wave_text; static int wave_text_len;

static void streamStop() {
  TIM6->CR1 = 0; TIM6->DIER = 0;
  DMA2_Channel3->CCR = 0;
  GPIOB->BSRR = 1u << 11;        // idle level
}
// repeats `text` for ever; idle_bits of silence after each text
static void streamStart(const char* text, int idle_bits) {
  streamStop();
  int k = 0;
  wave_text = text; wave_text_len = strlen(text);
  const uint32_t one = 1u << 11, zero = 1u << 27;
  for (const char* c = text; *c; c++) {
    wave[k++] = zero;
    for (int b = 0; b < 8; b++) wave[k++] = (*c >> b) & 1 ? one : zero;
    wave[k++] = one;
  }
  while (idle_bits-- > 0 && k < 1160) wave[k++] = one;
  delay(2);
  RCC->AHBENR |= RCC_AHBENR_DMA2EN;
  RCC->APB1ENR |= RCC_APB1ENR_TIM6EN;
  DMA2_Channel3->CPAR = (uint32_t)&GPIOB->BSRR;
  DMA2_Channel3->CMAR = (uint32_t)wave;
  DMA2_Channel3->CNDTR = k;
  DMA2_Channel3->CCR = DMA_CCR_MINC | DMA_CCR_CIRC | DMA_CCR_DIR | DMA_CCR_PSIZE_1 | DMA_CCR_MSIZE_1 | DMA_CCR_EN;
  TIM6->PSC = 0; TIM6->ARR = (SystemCoreClock + 57600) / 115200 - 1; TIM6->CNT = 0;
  TIM6->DIER = TIM_DIER_UDE;
  TIM6->CR1 = TIM_CR1_CEN;
}
static void serialStart() {
  S.begin(115200);
  GPIOB->BSRR = 1u << 11;
  GPIOB->CRH = (GPIOB->CRH & ~0xFF00u) | 0x8400u;   // PB11 input with pull, PB10 input: nothing drives the connector
}
static void emptyInput() { while (S.available()) S.read(); }
static bool streamWorks(const char* text) {         // the bytes that come in are the bytes of the text
  streamStart(text, 0); delay(5); emptyInput();
  int same = 0, bytes = 0, at = -1;
  const uint32_t t0 = millis();
  while (bytes < 400 && millis() - t0 < 200) {
    if (!S.available()) continue;
    const char c = S.read();
    bytes++;
    if (at < 0) { if (c == '\n') at = 0; continue; }
    if (c == wave_text[at]) same++;
    at = (at + 1) % wave_text_len;
  }
  streamStop();
  say("reception check: %d bytes in, %d as expected\n", bytes, same);
  return same > 380;
}
static const char CMDS[] = "T0.800\r\nT0.750\r\n";
static const char FILL[] = "abcdefghijklmnopqrstuvwxyz0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-abcdefghijklmnopqrstuvwxyz0123456789"
                           "ABCDEFGHIJKLMNOPQRSTUVWXYZ+-abcdefghijklmnopqrstuvwxyz0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ+-";

#if SERIALCOST_PART == 1
// ---------------------------------------------------------------- 1. interrupts seen as holes in a loop that only reads the clock
static struct { uint32_t n, sum, lo, hi, hist[16], loops, loop_cycles, in, out; } g;
static uint8_t dma_buf[64];
static DMA_HandleTypeDef hdma;
static volatile uint32_t dma_calls;
static void dmaDone(DMA_HandleTypeDef*) { dma_calls++; }
extern "C" void DMA1_Channel3_IRQHandler(void) { HAL_DMA_IRQHandler(&hdma); }

static void holes(const char* name, bool read, bool send, uint32_t slices = 150) {
  memset(&g, 0, sizeof g); g.lo = 0xFFFFFFFFu;
  cycleCounterOn();
  emptyInput();
  SysTick->CTRL &= ~SysTick_CTRL_TICKINT_Msk;       // the 1 ms interrupt of the core is not what is measured
  uint32_t base = 1000;
  for (int i = 0; i < 100; i++) { const uint32_t t = cycles(), d = cycles() - t; if (d < base) base = d; }
  for (uint32_t k = 0; k < slices; k++) {
    if (read) while (S.available()) { S.read(); g.in++; }
    if (send) { const int room = S.availableForWrite(); if (room) g.out += S.write((const uint8_t*)FILL, room); }
    const uint32_t start = cycles(), len = ms(2);
    uint32_t last = start, now, loops = 0;
    while ((now = cycles()) - start < len) {
      const uint32_t d = now - last;
      last = now;
      loops++;
      if (d < 60) continue;
      g.n++; g.sum += d; if (d < g.lo) g.lo = d; if (d > g.hi) g.hi = d;
      g.hist[d / 64 < 16 ? d / 64 : 15]++;
    }
    g.loops += loops; g.loop_cycles += now - start;
  }
  SysTick->CTRL |= SysTick_CTRL_TICKINT_Msk;
  const uint32_t permille = (uint32_t)((uint64_t)g.sum * 1000 / g.loop_cycles);
  say("%-36s interrupts %5lu  mean %4lu  min %4lu  max %4lu cycles  busy %lu.%lu %%  in %lu out %lu  loops %lu\n", name, g.n,
      g.n ? g.sum / g.n : 0, g.n ? g.lo : 0, g.hi, permille / 10, permille % 10, g.in, g.out, g.loops);
  if (g.n) {
    say("    per 64 cycles:");
    for (int i = 0; i < 16; i++) say(" %lu", g.hist[i]);
    say("\n");
  }
}
static void sent() { S.flush(); delay(2); }

void measure() {
  if (!streamWorks(CMDS)) { say("BAD the bytes made on PB11 are not received\n"); return; }
  holes("nothing on the port", false, false);
  streamStart(CMDS, 0); delay(3);
  holes("receiving, 115200 without pause", true, false);
  streamStop(); delay(3);
  holes("sending without pause", false, true); sent();
  streamStart(CMDS, 0); delay(3);
  holes("both", true, true); sent();

  // the same stream received by the DMA, as EFeru does (circular buffer of 64 bytes; half and full interrupts of the HAL)
  USART3->CR1 &= ~USART_CR1_RXNEIE; USART3->CR3 &= ~USART_CR3_EIE;
  __HAL_RCC_DMA1_CLK_ENABLE();
  hdma.Instance = DMA1_Channel3;
  hdma.Init.Direction = DMA_PERIPH_TO_MEMORY; hdma.Init.PeriphInc = DMA_PINC_DISABLE; hdma.Init.MemInc = DMA_MINC_ENABLE;
  hdma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE; hdma.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
  hdma.Init.Mode = DMA_CIRCULAR; hdma.Init.Priority = DMA_PRIORITY_LOW;
  HAL_DMA_Init(&hdma);
  hdma.XferCpltCallback = dmaDone; hdma.XferHalfCpltCallback = dmaDone;
  HAL_NVIC_SetPriority(DMA1_Channel3_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel3_IRQn);
  (void)USART3->DR;
  HAL_DMA_Start_IT(&hdma, (uint32_t)&USART3->DR, (uint32_t)dma_buf, sizeof dma_buf);
  USART3->CR3 |= USART_CR3_DMAR;
  const uint32_t calls0 = dma_calls;
  holes("receiving by DMA, two interrupts per 64 B", false, false);
  say("    DMA: %lu interrupts of 32 bytes, buffer: %.16s\n", dma_calls - calls0, (char*)dma_buf);
  USART3->CR3 &= ~USART_CR3_DMAR;
  HAL_DMA_Abort(&hdma);
  HAL_NVIC_DisableIRQ(DMA1_Channel3_IRQn);
  streamStop(); delay(2);
  (void)USART3->SR; (void)USART3->DR;
  USART3->CR3 |= USART_CR3_EIE; USART3->CR1 |= USART_CR1_RXNEIE;

  // what the sketch pays itself
  streamStart(CMDS, 0); delay(4); streamStop(); delay(1);
  Stat rd;
  while (S.available()) { const uint32_t t0 = cycles(); S.available(); S.read(); rd.add(cycles() - t0); }
  line("available() + read(), one byte", rd);
  Stat pf, pi;
  for (int i = 0; i < 100; i++) {
    sent();
    uint32_t t0 = cycles(); S.print(12.3456f + i, 4); pf.add(cycles() - t0);
    sent();
    t0 = cycles(); S.print(123456 + i); pi.add(cycles() - t0);
  }
  line("print(float, 4), empty buffer", pf);
  line("print(int), empty buffer", pi);

  // length of a line against the 64 byte buffer
  const int lens[] = {1, 20, 40, 60, 63, 64, 65, 80, 100, 128, 190};
  for (int len : lens) {
    Stat w;
    for (int i = 0; i < 20; i++) { sent(); const uint32_t t0 = cycles(); S.write((const uint8_t*)FILL, len); w.add(cycles() - t0); }
    char n[48]; snprintf(n, sizeof n, "write of %d bytes, empty buffer", len);
    line(n, w);
  }
  Stat w1;
  for (int i = 0; i < 64; i++) {      // one byte when the buffer has just been filled
    sent();
    S.write((const uint8_t*)FILL, 63);
    const uint32_t t0 = cycles(); S.write('x'); w1.add(cycles() - t0);
  }
  line("write of 1 byte, buffer just filled", w1);
  sent();
}
#endif

#if SERIALCOST_PART == 2
// ---------------------------------------------------------------- 2. the loop of SimpleFOC (set-up of src/loopcost)
#include <SimpleFOC.h>
#define N_IN 256
static volatile int32_t adc[4];
static volatile uint32_t ccr[3], arr = 1999;
static const float ADC_CONV = 3.3f / 4096.0f;
extern "C" {
__attribute__((noinline)) void __wrap__Z19_writeDutyCycle6PWMfffP10PhaseStatePv(float a, float b, float c, PhaseState* s, void*) {
  uint32_t d1 = a * (arr + 1), d2 = b * (arr + 1), d3 = c * (arr + 1);
  if (s[0] == PhaseState::PHASE_OFF) d1 = 0;
  if (s[1] == PhaseState::PHASE_OFF) d2 = 0;
  if (s[2] == PhaseState::PHASE_OFF) d3 = 0;
  ccr[0] = d1; ccr[1] = d2; ccr[2] = d3;
}
__attribute__((noinline)) float __wrap__Z22_readADCVoltageLowSideiPKv(int pin, const void*) { return adc[pin] * ADC_CONV; }
__attribute__((noinline)) void __wrap__Z30_startADC3PinConversionLowSidev() {}
}
BLDCDriver6PWM driver(1, 2, 3, 4, 5, 6);
LowsideCurrentSense cs2(0.0108f, -2.5f, 1, 2);
struct RamHall : HallSensor {
  RamHall() : HallSensor(1, 2, 3, 15) {}
  long edge_ts = 0, edge_diff = 35000;
  float getVelocity() override {
    if ((long)(_micros() - edge_ts) > edge_diff * 2) return 0;
    return direction * (_2PI / (float)cpr) / (edge_diff / 1000000.0f);
  }
} hall;
BLDCMotor motor(15);
Commander command(S);
static uint32_t commands_done;
static uint32_t limit_ms = 0;             // the bytes stop at this time: without it run() may never return
static void onTarget(char* cmd) {
  commands_done++;
  command.scalar(&motor.target, cmd);
  if (limit_ms && (int32_t)(millis() - limit_ms) > 0) { limit_ms = 0; streamStop(); }
}
static int32_t in_adc[N_IN][3];
struct Counter : Print {
  uint32_t n = 0;
  size_t write(uint8_t) override { n++; return 1; }
} counter;

static void set(unsigned downsample, VerboseMode verbose) {
  motor.monitor_downsample = downsample;   // 0: no monitoring
  command.verbose = verbose;
}
static void loops(const char* name, uint32_t time_ms = 1000) {
  Stat all, mon;
  uint32_t over = 0;
  S.flush(); delay(2); emptyInput();
  cycleCounterOn();
  motor.target = 0.8f;
  commands_done = 0;
  double m = 0, s2 = 0;
  const uint32_t t_start = millis();
  for (int i = -32; millis() - t_start < time_ms; i++) {
    const int k = (i + 32) % N_IN;
    const uint32_t t0 = cycles();
    hall.electric_sector = k % 6;
    hall.electric_rotations = 40 + k / 6;
    for (int p = 0; p < 3; p++) adc[p + 1] = in_adc[k][p];
    hall.edge_ts = _micros();
    motor.loopFOC();
    motor.move();
    const uint32_t t1 = cycles();
    motor.monitor();
    const bool prints = motor.monitor_downsample && cycles() - t1 > 5000;   // formatting 7 numbers takes far more
    command.run();
    const uint32_t t = cycles() - t0;
    if (i < 0) continue;
    all.add(t);
    const double d = t - m; m += d / all.n; s2 += d * (t - m);
    if (prints) mon.add(t);
    if (t > 32000) over++;                 // longer than 500 us
  }
  line(name, all);
  say("    sd %lu cycles, loops over 500 us: %lu, commands %lu\n", (uint32_t)sqrt(s2 / (all.n ? all.n : 1)), over, commands_done);
  if (mon.n) line("    loops that print", mon);
}
void measure() {
  uint32_t r = 1;
  for (int i = 0; i < N_IN; i++) {
    const float el = -(float)(i % 6) * _PI_3 - 2.09f;
    for (int k = 0; k < 3; k++) {
      r ^= r << 13; r ^= r >> 17; r ^= r << 5;
      in_adc[i][k] = 2048 + (int32_t)(0.8f * sinf(el - k * _120_D2R) * 0.0108f * 2.5f / ADC_CONV) + (int32_t)(r >> 8) % 5 - 2;
    }
  }
  driver.voltage_power_supply = driver.voltage_limit = 26;   // init() is not called: it would configure the timer
  driver.initialized = true;
  driver.setPhaseState(PhaseState::PHASE_ON, PhaseState::PHASE_ON, PhaseState::PHASE_ON);
  cs2.offset_ia = cs2.offset_ib = cs2.offset_ic = 2048 * ADC_CONV;
  cs2.linkDriver(&driver);
  cs2.initialized = true;
  hall.direction = Direction::CW;
  hall.use_interrupt = true;               // update() copies the state, reads no pin
  motor.linkDriver(&driver); motor.linkSensor(&hall); motor.linkCurrentSense(&cs2);
  motor.foc_modulation = FOCModulationType::SpaceVectorPWM;
  motor.sensor_direction = Direction::CCW;
  motor.zero_electric_angle = 2.09f;
  motor.voltage_limit = 26 / _SQRT3;
  motor.current_limit = 2;
  motor.phase_resistance = 0.155f; motor.KV_rating = 17; motor.axis_inductance = {0.36e-3f, 0.43e-3f};
  motor.PID_current_q = PIDController(0.25f, 107, 0, NOT_SET, motor.voltage_limit);
  motor.PID_current_d = motor.PID_current_q;
  motor.controller = MotionControlType::torque;
  motor.torque_controller = TorqueControlType::foc_current;
  motor.motor_status = FOCMotorStatus::motor_ready;
  motor.enabled = 1;                       // a variable: enable() is not called
  if (!streamWorks(CMDS)) { say("BAD the bytes made on PB11 are not received\n"); return; }
  command.add('T', onTarget, "target");

  motor.useMonitoring(counter);
  motor.monitor_variables = _MON_TARGET | _MON_VOLT_Q | _MON_VOLT_D | _MON_CURR_Q | _MON_CURR_D | _MON_VEL | _MON_ANGLE;
  set(1, VerboseMode::nothing);
  motor.loopFOC(); motor.move();
  uint32_t t0 = cycles(); motor.monitor(); t0 = cycles() - t0;
  say("monitor(), 7 values: %lu characters, %lu cycles to write the text without any port\n", counter.n, t0);
  motor.useMonitoring(S);

  set(0, VerboseMode::nothing); loops("loop, nothing on the port");
  streamStart("T0.800\r\n", 1070);         // 8 bytes every 1150 bits: 100 commands per second
  loops("100 commands per second, no answer");
  set(0, VerboseMode::user_friendly); loops("100 commands per second, with the answer");
  streamStart(CMDS, 0);
  set(0, VerboseMode::nothing); loops("commands without pause, no answer");
  streamStop();
  set(100, VerboseMode::nothing); loops("monitor() every 100 loops");
  set(10, VerboseMode::nothing); loops("monitor() every 10 loops");
  set(1, VerboseMode::nothing); loops("monitor() at each loop");
  streamStart("T0.800\r\n", 1070);
  set(100, VerboseMode::nothing); loops("100 commands/s + monitor() every 100");
  streamStop();
  // answers as long as the commands: run() reads as long as bytes come in, the bytes are stopped after 500 ms and 1500 ms
  for (const char* text : {"T0.800\r\nT0.750\r\n", "T0.800\nT0.750\n"})
    for (uint32_t stop : {500u, 1500u}) {
      set(0, VerboseMode::user_friendly);
      streamStart(text, 0);
      limit_ms = millis() + stop;
      say("%s, bytes stopped after %lu ms: ", strchr(text, '\r') ? "end of line CR LF" : "end of line LF", stop);
      loops("commands without pause, with the answer", stop + 500);
      limit_ms = 0;
      streamStop();
    }
}
#endif

#if SERIALCOST_PART == 3
// ---------------------------------------------------------------- 3. the all-integer firmware: does its PWM interrupt move?
#define setup ifoc_setup
#define loop ifoc_loop
#define ADC1_2_IRQHandler ifoc_adc_irq
#define cycles ifoc_cycles
#define cycleCounterOn ifoc_cycleCounterOn
#include "pinned/intfoc_f103/main.cpp"
#undef setup
#undef loop
#undef ADC1_2_IRQHandler
#undef cycles
#undef cycleCounterOn
static volatile bool isr_on;
static Stat isr_start, isr_len;
extern "C" void ADC1_2_IRQHandler(void) {
  const uint32_t c = TIM1->CNT, down = TIM1->CR1 & TIM_CR1_DIR;
  const uint32_t t0 = cycles();
  ifoc_adc_irq();
  const uint32_t t = cycles() - t0;
  if (!isr_on) return;
  isr_start.add(down ? PWM_PERIOD - c + ADC_LEAD_TICKS : c - (PWM_PERIOD - ADC_LEAD_TICKS));   // ticks (= cycles) since the ADCs were started
  isr_len.add(t);
}
static void watch(const char* name, bool read, bool send, int line_len = 0) {
  Stat slow;
  uint32_t in = 0, out = 0;
  S.flush(); delay(2); emptyInput();
  cycleCounterOn();
  noInterrupts(); isr_start = Stat(); isr_len = Stat(); isr_on = true; interrupts();
  const uint32_t t_start = millis();
  while (millis() - t_start < 1000) {
    const uint32_t t0 = cycles();
    ifoc_loop();
    if (read) while (S.available()) { S.read(); in++; }
    if (send) { const int room = S.availableForWrite(); if (room > 16) out += S.write((const uint8_t*)FILL, room); }
    if (line_len) out += S.write((const uint8_t*)FILL, line_len);
    slow.add(cycles() - t0);
  }
  noInterrupts(); isr_on = false; interrupts();
  say("%s: in %lu out %lu\n", name, in, out);
  line("    start of the PWM interrupt after the ADC", isr_start);
  line("    length of the PWM interrupt", isr_len);
  line("    main loop", slow);
}
void measure() {
  if (!streamWorks(CMDS)) { say("BAD the bytes made on PB11 are not received\n"); return; }
  ifoc_setup();
  delay(20);
  say("outputs %s, periods %lu\n", (TIM1->CCER & 0x555u) ? "ON" : "off", ifoc_state.periods);
  watch("nothing on the port", false, false);
  streamStart(CMDS, 0);
  watch("receiving, 115200 without pause", true, false);
  streamStop();
  watch("sending without pause", false, true);
  streamStart(CMDS, 0);
  watch("both", true, true);
  streamStop();
  watch("lines of 100 bytes without pause (blocking)", false, false, 100);
}
#endif

void setup() {
  fixcheck_magic = 0;
  delay(3000);                   // the probe that flashed the board disconnects and stops the cycle counter
  cycleCounterOn();
  say("serialcost part %d, clock %lu Hz, buffers %d / %d bytes\n", SERIALCOST_PART, SystemCoreClock, SERIAL_RX_BUFFER_SIZE, SERIAL_TX_BUFFER_SIZE);
  serialStart();
  measure();
  const uint32_t c0 = cycles(); delay(10);
  say("clock check: %lu cycles in 10 ms\nTOTAL done\n", cycles() - c0);
  fixcheck_magic = 0xF1C5C4ECu;
}
void loop() {}
