// The timer and the ADC of the chip measured by themselves, registers only, no SimpleFOC: reference for the simulated STM32 of
// Arduino-FOC-sim (sim/stm32/board/mcu.cpp), which runs this same file (simplefoc-work #102).
// Nothing can move: TIM1 counts inside the chip, its outputs are off (MOE 0) and connected to no pin. ESC1: the gate pins are plain
// outputs at 0. F103 board: no gate pin is touched. ESC1: text on the serial port, tools/dacloop.py. F103: text in RAM, read by
// tools/fixcheck.py --elf. Times in cycles of the timers (= of the processor): TIM2 is the clock.
#include <Arduino.h>
#include <stdarg.h>
#include "stm32yyxx_ll_tim.h"
#ifdef SIM_BOARD
#include "sim_truth.h"
#endif
#ifdef STM32F1xx
#define F1 1
static const int CH = 3, ADC_DIV = 6;  // PA3: free, moved by its own pull-up / pull-down
static const int SHORT = 0, MID = 3, LONG = 7;   // codes of the sampling times
static const int HALF_CYCLES[8] = {3, 15, 27, 57, 83, 111, 143, 479};
#else
#define F1 0
static const int CH = 3, ADC_DIV = 4;  // PA2, driven by DAC3 through OPAMP1
static const int SHORT = 0, MID = 4, LONG = 7;
static const int HALF_CYCLES[8] = {5, 13, 25, 49, 95, 185, 495, 1281};
#endif
extern "C" {  // read by tools/fixcheck.py
volatile uint32_t fixcheck_magic = 0, fixcheck_len = 0;
char fixcheck_log[10000];
}
static void say(const char* fmt, ...) {
  char b[200];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(b, sizeof b - 1, fmt, ap);
  va_end(ap);
  b[n++] = '\n'; b[n] = 0;
#if !F1 || defined(SIM_BOARD)
  Serial.print(b);
  Serial.flush();  // the interrupts of the serial port would disturb the next measurement
#endif
  if (fixcheck_len + n < sizeof fixcheck_log) { memcpy(fixcheck_log + fixcheck_len, b, n); fixcheck_len = fixcheck_len + n; }
}
static inline uint32_t now() { return TIM2->CNT; }
static inline uint32_t since(uint32_t t) { return (TIM2->CNT - t) & 0xffff; }
static uint32_t seed = 1;
static uint32_t rnd(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; }
static void jitter() { const uint32_t t = now(), d = 50 + rnd(97); while (since(t) < d) {} }

// ---------------------------------------------------------------- the voltage on the input of the ADC
#ifdef SIM_BOARD
static volatile double pinVolts = 0;
static double analogPin(int, int, double) { return pinVolts; }
static void level(bool high) { pinVolts = high ? 2.5 : 0; (void)now(); }
#elif F1
static void level(bool high) { GPIOA->BSRR = high ? 1u << 3 : 1u << 19; }  // pull-up or pull-down
#else
static void level(bool high) { DAC3->DHR12R1 = high ? 3103 : 0; }
#endif

// ---------------------------------------------------------------- ADC1: injected group and regular group on the same channel
#if F1
static bool jeoc() { return ADC1->SR & ADC_SR_JEOC; }
static bool jeos() { return ADC1->SR & ADC_SR_JEOC; }
static bool eoc() { return ADC1->SR & ADC_SR_EOC; }
static void clearAll() { ADC1->SR = 0; }
static void clearInjected() { ADC1->SR = ~(ADC_SR_JEOC | ADC_SR_JSTRT); }
static void sampling(int s) { ADC1->SMPR2 = s << 3 * CH; }
static void startInjected() { ADC1->CR2 |= ADC_CR2_JSWSTART; }
static void startRegular() { ADC1->CR2 |= ADC_CR2_SWSTART; }
static void ranks(int n) {
  ADC1->JSQR = (uint32_t)(n - 1) << 20 | CH << 15 | CH << 10 | CH << 5 | CH;
}
static void triggered(bool on) {  // started by TIM1 TRGO, or by the code
  ADC1->CR2 = on ? ADC_CR2_ADON | ADC_CR2_JEXTTRIG : ADC_CR2_ADON | ADC_CR2_JEXTTRIG | ADC_CR2_JEXTSEL | ADC_CR2_EXTTRIG | ADC_CR2_EXTSEL;
}
static void startAdc() {
  RCC->APB2ENR |= RCC_APB2ENR_ADC1EN | RCC_APB2ENR_IOPAEN;
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_ADCPRE) | RCC_CFGR_ADCPRE_DIV6;
#ifndef SIM_BOARD
  GPIOA->CRL = (GPIOA->CRL & ~(15u << 12)) | 8u << 12;  // PA3: input with pull
#endif
  ADC1->CR2 = ADC_CR2_ADON;
  delay(1);
  ADC1->CR2 |= ADC_CR2_RSTCAL; while (ADC1->CR2 & ADC_CR2_RSTCAL) {}
  ADC1->CR2 |= ADC_CR2_CAL; while (ADC1->CR2 & ADC_CR2_CAL) {}
  ADC1->CR1 = ADC_CR1_SCAN;
  ADC1->SQR1 = 0; ADC1->SQR3 = CH;
}
static void interrupt(bool on) { if (on) ADC1->CR1 |= ADC_CR1_JEOCIE; else ADC1->CR1 &= ~ADC_CR1_JEOCIE; }
#else
static uint32_t extsel = 0;
static bool jeoc() { return ADC1->ISR & ADC_ISR_JEOC; }
static bool jeos() { return ADC1->ISR & ADC_ISR_JEOS; }
static bool eoc() { return ADC1->ISR & ADC_ISR_EOC; }
static void clearAll() { ADC1->ISR = ADC_ISR_JEOC | ADC_ISR_JEOS | ADC_ISR_EOC | ADC_ISR_EOS | ADC_ISR_EOSMP | ADC_ISR_OVR; }
static void clearInjected() { ADC1->ISR = ADC_ISR_JEOC | ADC_ISR_JEOS; }
static void sampling(int s) { ADC1->SMPR1 = s << 3 * CH; }
static void startInjected() { ADC1->CR |= ADC_CR_JADSTART; }
static void startRegular() { ADC1->CR |= ADC_CR_ADSTART; }
static int nranks = 1;
static void ranks(int n) {
  nranks = n;
  ADC1->JSQR = (uint32_t)(n - 1) | extsel | (uint32_t)CH << 9 | (uint32_t)CH << 15 | (uint32_t)CH << 21 | (uint32_t)CH << 27;
}
static void triggered(bool on) {
  if (ADC1->CR & ADC_CR_JADSTART) { ADC1->CR |= ADC_CR_JADSTP; while (ADC1->CR & ADC_CR_JADSTART) {} }
  extsel = on ? ADC_JSQR_JEXTEN_0 : 0;  // JEXTSEL 0: TIM1 TRGO, rising edge
  ranks(nranks);
  if (on) startInjected();
}
static void startAdc() {
  RCC->AHB2ENR |= RCC_AHB2ENR_ADC12EN;
  ADC12_COMMON->CCR = 3u << ADC_CCR_CKMODE_Pos;  // processor clock / 4, as the library
  ADC1->CR = 0;               // out of deep power down
  ADC1->CR = ADC_CR_ADVREGEN;
  delay(1);
  ADC1->CR |= ADC_CR_ADCAL; while (ADC1->CR & ADC_CR_ADCAL) {}
  delay(1);
  ADC1->ISR = ADC_ISR_ADRDY;
  ADC1->CR |= ADC_CR_ADEN; while (!(ADC1->ISR & ADC_ISR_ADRDY)) {}
  ADC1->CFGR = ADC_CFGR_JQDIS;
  ADC1->SQR1 = CH << 6;
#ifndef SIM_BOARD
  RCC->AHB2ENR |= RCC_AHB2ENR_DAC3EN;
  RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
  delay(1);
  DAC3->MCR = (3u << DAC_MCR_MODE1_Pos) | DAC_MCR_HFSEL_1;
  DAC3->CR = DAC_CR_EN1;
  OPAMP1->CSR = (3u << OPAMP_CSR_VPSEL_Pos) | (3u << OPAMP_CSR_VMSEL_Pos) | OPAMP_CSR_HIGHSPEEDEN;
  OPAMP1->CSR |= OPAMP_CSR_OPAMPxEN;
  delay(1);
#endif
}
static void interrupt(bool on) { if (on) ADC1->IER = ADC_IER_JEOCIE; else ADC1->IER = 0; }
#endif
static volatile uint32_t atIrq = 0, irqs = 0;
extern "C" void ADC1_2_IRQHandler(void) { atIrq = now(); irqs = irqs + 1; clearInjected(); (void)jeos(); }  // read again: without it the F103 enters twice

// ---------------------------------------------------------------- TIM1: counts up and down, its update starts the ADC
static uint32_t arr = 0;
static bool down() { return TIM1->CR1 & TIM_CR1_DIR; }
static void setTimer(uint32_t a, int rcr) {  // stopped, at 0
  arr = a;
  TIM1->CR1 = 0;
  TIM1->CR1 = TIM_CR1_CMS_1 | TIM_CR1_ARPE;
  TIM1->CR2 = TIM_CR2_MMS_1;
  TIM1->PSC = 0; TIM1->ARR = a; TIM1->RCR = rcr;
  TIM1->EGR = TIM_EGR_UG;
  TIM1->SR = 0;
}
static void run(bool on) { if (on) TIM1->CR1 |= TIM_CR1_CEN; else TIM1->CR1 &= ~TIM_CR1_CEN; }

static void conversions() {
  triggered(false);
  static const int S[3] = {SHORT, MID, LONG};
  for (int s : S) {
    sampling(s);
    uint32_t mean[5], first = 0;
    for (int n = 1; n <= 4; n++) {
      ranks(n);
      uint32_t sum = 0, f = 0;
      for (int k = 0; k < 200; k++) {
        clearAll(); jitter();
        const uint32_t t = now();
        startInjected();
        while (!jeoc()) {}
        f += since(t);
        while (!jeos()) {}
        sum += since(t);
      }
      mean[n] = sum; if (n == 3) first = f;
    }
    say("CONV sampling %d half cycles: each more conversion %lu.%02lu, expected %d.00 | one %lu | flag JEOC of three at %lu, the end at %lu",
        HALF_CYCLES[s], (unsigned long)((mean[4] - mean[1]) / 600), (unsigned long)((mean[4] - mean[1]) % 600 / 6),
        (HALF_CYCLES[s] + 25) * ADC_DIV / 2, (unsigned long)(mean[1] / 200), (unsigned long)(first / 200), (unsigned long)(mean[3] / 200));
  }
}
static void samplingEnd() {
  ranks(1); sampling(LONG);
  int seen[2];
  for (int b = 0; b < 2; b++) {
    level(b); delay(2); clearAll(); startInjected(); while (!jeos()) {}
    seen[b] = (int)ADC1->JDR1;
  }
  say("LEVEL low %d, high %d", seen[0], seen[1]);
  const uint32_t whole = HALF_CYCLES[LONG] * ADC_DIV / 2;
  uint32_t last = 0, never = 0xffff;
  for (uint32_t d = whole / 2; d < whole + whole / 8; d += 7) {
    level(false); delayMicroseconds(200); clearAll();
    const uint32_t t = now();
    startInjected();
    while (since(t) < d) {}
    level(true);
    const uint32_t at = since(t);
    while (!jeos()) {}
    if ((int)ADC1->JDR1 > (seen[0] + seen[1]) / 2) last = max(last, at); else never = min(never, at);
  }
  say("SAMPLE a step of the input is seen until %lu after the start, not seen from %lu; sampling lasts %lu", (unsigned long)last,
      (unsigned long)never, (unsigned long)whole);
  level(false);
}
static void regularInterrupted() {
  triggered(false); ranks(1);
#if F1
  const int s = 7;
#else
  const int s = 6;
#endif
  sampling(s);
  uint32_t alone = 0, injected = 0, broken = 0, regularAfter = 0; int early = 0;
  for (int k = 0; k < 100; k++) {
    clearAll(); jitter();
    uint32_t t = now(); startRegular(); while (!eoc()) {} alone += since(t); (void)ADC1->DR;
    clearAll(); jitter();
    t = now(); startInjected(); while (!jeos()) {} injected += since(t);
    clearAll(); jitter();
    noInterrupts();  // later than the end of the regular conversion, this would wait for ever
    t = now(); startRegular();
    while (since(t) < 500) {}
    startInjected();
    interrupts();
    while (!jeos()) {}
    const uint32_t j = since(t);
    broken += j;
    early += eoc();
    clearAll();
    while (!eoc()) {}
    regularAfter += since(t) - j; (void)ADC1->DR;
  }
  say("INJECT regular alone %lu, injected alone %lu | injected asked 500 after the regular: ends at %lu, flag EOC set then %d of 100, the regular ends %lu later",
      (unsigned long)(alone / 100), (unsigned long)(injected / 100), (unsigned long)(broken / 100), early, (unsigned long)(regularAfter / 100));
}
static void interruptDelay() {
  triggered(false); ranks(1); sampling(MID); clearAll();
  HAL_NVIC_SetPriority(ADC1_2_IRQn, 0, 0);
  interrupt(true); HAL_NVIC_EnableIRQ(ADC1_2_IRQn);
  uint32_t sum = 0; irqs = 0;
  for (int k = 0; k < 200; k++) {
    jitter();
    const uint32_t n = irqs, t = now();
    startInjected();
    while (irqs == n) (void)now();
    sum += (atIrq - t) & 0xffff;
  }
  HAL_NVIC_DisableIRQ(ADC1_2_IRQn); interrupt(false);
  say("IRQ first instruction %lu after the start, %lu interrupts for 200 conversions", (unsigned long)(sum / 200), (unsigned long)irqs);
}
static const uint32_t A = 3000;
static void ends() {  // which ends of the count start the ADC
  ranks(1); sampling(SHORT);
  for (int rcr = 0; rcr <= 3; rcr++) {
    triggered(false); setTimer(A, rcr); clearAll(); triggered(true); run(true);
    int top = 0;
    uint32_t late = 0, sum = 0, t = 0;
    for (int k = 0; k <= 400; k++) {
      while (!jeos()) {}
      const uint32_t n = now(), c = TIM1->CNT; const bool d = down();
      clearAll();
      top += d; late += d ? A - c : c;
      if (k) sum += (n - t) & 0xffff;
      t = n;
    }
    say("ENDS RCR %d: %d of 401 at the top, one every %lu.%02lu half periods, result %lu after the end of the count", rcr, top,
        (unsigned long)(sum / 400 / A), (unsigned long)(sum / 4 / A % 100), (unsigned long)(late / 401));
  }
}
// number of ends of the count until the next result; it comes after the end that made it
static int endsUntilResult() {
  int n = 0;
  bool d = down();
  for (;;) {
    const bool e = down();
    if (e != d) { d = e; n++; }
    if (jeos()) return n + (down() != d);  // an interrupt may have come between the two reads
    if (n > 20) return 99;
  }
}
static void waitEnds(int n) { bool d = down(); while (n) { const bool e = down(); if (e != d) { d = e; n--; } } }
static void udis() {  // what the repetition counter does while UDIS holds the updates back
  ranks(1); sampling(SHORT);
  for (int rcr = 0; rcr <= 2; rcr++)
    for (int hold = 0; hold <= 5; hold++) {
      triggered(false); setTimer(A, rcr); clearAll(); triggered(true); run(true);
      int lo = 99, hi = 0, uif = 0, during = 0;
      for (int k = 0; k < 50; k++) {
        for (uint32_t i = rnd(3) + 2; i; i--) { while (!jeos()) {} clearAll(); }
        TIM1->SR = 0;
        TIM1->CR1 |= TIM_CR1_UDIS;
        waitEnds(hold);
        const uint32_t t = now(); while (since(t) < A / 3) {}
        during += jeos(); uif += (TIM1->SR & TIM_SR_UIF) != 0;
        TIM1->CR1 &= ~TIM_CR1_UDIS;
        const int n = hold + endsUntilResult();
        lo = min(lo, n); hi = max(hi, n);
      }
      say("UDIS RCR %d, held during %d ends: the next result comes at end %d to %d after the last one | during the hold: results %d, UIF %d of 50",
          rcr, hold, lo, hi, during, uif);
    }
}
static void starts() {  // stopped timer: what can be written, and which end comes first
  ranks(1); sampling(SHORT);
  setTimer(A, 0); run(true);
  while (!down() || TIM1->CNT > A / 2) {}
  run(false);
  const int d0 = down(), c0 = TIM1->CNT;
  TIM1->EGR = TIM_EGR_UG;
  say("STOP counting down at %d (DIR %d); after UG: CNT %lu, DIR %d", c0 / 1000 * 1000, d0, (unsigned long)TIM1->CNT, (int)down());
  for (int dir = 0; dir < 2; dir++) {
    setTimer(A, 0);
    if (dir) TIM1->CR1 |= TIM_CR1_DIR;
    TIM1->CNT = 1500;
    const int r = down(), c = TIM1->CNT;
    run(true);
    const uint32_t t = now(); while (since(t) < 300) {}
    const int c1 = TIM1->CNT, r1 = down();
    run(false);
    say("DIR written %d, CNT 1500: read %d, %d; running: DIR %d, counts %s", dir, r, c, r1, c1 > 1500 ? "up" : "down");
  }
  for (int dir = 0; dir < 2; dir++) {
    setTimer(A, 0);
    TIM1->CNT = 1500;
    if (dir) TIM1->CR1 |= TIM_CR1_DIR;
    const int r = down(), c = TIM1->CNT;
    run(true);
    const uint32_t t = now(); while (since(t) < 300) {}
    const int c1 = TIM1->CNT, r1 = down();
    run(false);
    say("CNT 1500, then DIR written %d: read %d, %d; running: DIR %d, counts %s", dir, r, c, r1, c1 > 1500 ? "up" : "down");
  }
  setTimer(A, 1); clearAll(); triggered(true);
  TIM1->EGR = TIM_EGR_UG;
  delayMicroseconds(100);
  say("UG makes a result: %d", (int)jeos());
  for (int rcr = 0; rcr <= 1; rcr++)
    for (int way = 0; way < 4; way++) {  // as the end of the current sense init of the library, and the two others
      triggered(false); setTimer(A, rcr); clearAll(); triggered(true);
      if (way & 1) TIM1->CR1 |= TIM_CR1_DIR;
      TIM1->CNT = way == 0 ? 0 : way == 1 ? A : way == 2 ? A / 2 : A / 2;
      const int before = jeos();
      const uint32_t t = now();
      run(true);
      while (!jeos()) {}
      const uint32_t e = since(t); const bool d = down();
      say("FIRST RCR %d, DIR %d, CNT %d: result before the start %d, first result %lu.%lu half periods after, at the %s", rcr, way & 1,
          way == 0 ? 0 : way == 1 ? (int)A : (int)A / 2, before, (unsigned long)(e / A), (unsigned long)(e % A * 10 / A), d ? "top" : "bottom");
    }
  // RCR written while running: used at once, or from the next update?
  for (int to = 0; to <= 3; to += 3) {
    triggered(false); setTimer(A, to ? 0 : 3); clearAll(); triggered(true); run(true);
    while (!jeos()) {}
    clearAll();
    TIM1->RCR = to;
    const int n1 = endsUntilResult(); clearAll();
    const int n2 = endsUntilResult();
    say("RCR written %d to %d just after a result: next ones %d, then %d ends later", to ? 0 : 3, to, n1, n2);
  }
}
static void overlap() {  // a trigger that comes while the injected group is converting
  triggered(false); ranks(4); sampling(MID);
  setTimer(680, 0); clearAll(); triggered(true); run(true);
  uint32_t t = 0, sum = 0;
  for (int k = 0; k <= 400; k++) {
    while (!jeos()) {}
    const uint32_t n = now();
    clearAll();
    if (k) sum += (n - t) & 0xffff;
    t = n;
  }
  run(false);
  say("OVERLAP group of %d cycles, a trigger every 680: one result every %lu.%02lu triggers", 4 * (HALF_CYCLES[MID] + 25) * ADC_DIV / 2,
      (unsigned long)(sum / 400 / 680), (unsigned long)(sum / 4 / 680 % 100));
}
static TIM_HandleTypeDef handle;
static void __attribute__((noinline)) setPwm(TIM_HandleTypeDef* timer, uint32_t channel, uint32_t value) {  // as stm32_setPwm() of the library
  switch (channel) {
    case 1: timer->Instance->CCR1 = value; break;
    case 2: timer->Instance->CCR2 = value; break;
    case 3: timer->Instance->CCR3 = value; break;
    case 4: timer->Instance->CCR4 = value; break;
    default: break;
  }
}
static void window() {  // how long the library holds the updates back
  handle.Instance = TIM1;
  static TIM_HandleTypeDef* volatile h[3] = {&handle, &handle, &handle};
  static volatile uint32_t ch[3] = {1, 2, 3}, v[3] = {10, 20, 30};
  for (int cold = 0; cold < 2; cold++) {
  uint32_t with = 0, empty = 0;
  for (int k = 0; k < 100; k++) {
#if !F1 && !defined(SIM_BOARD)
    if (cold) { const uint32_t r = FLASH->ACR, c = FLASH_ACR_ICEN | FLASH_ACR_DCEN;  // empties the two caches of the flash
      FLASH->ACR = r & ~c; FLASH->ACR = (r & ~c) | FLASH_ACR_ICRST | FLASH_ACR_DCRST; FLASH->ACR = r & ~c; FLASH->ACR = r; __DSB(); __ISB(); }
#endif
    uint32_t t = now(); empty += since(t);
    t = now();
    LL_TIM_DisableUpdateEvent(h[0]->Instance);
    setPwm(h[0], ch[0], v[0]); setPwm(h[1], ch[1], v[1]); setPwm(h[2], ch[2], v[2]);
    LL_TIM_EnableUpdateEvent(h[0]->Instance);
    with += since(t);
  }
  say("WINDOW three duty cycles written between UDIS on and off, caches %s: %lu", cold ? "empty (STM32G4)" : "full", (unsigned long)((with - empty) / 100));
  }
}

static void stop(bool up) {  // running, then stopped near the middle of a slope
  setTimer(A, 0); TIM1->CNT = 0; run(true);
  if (up) { while (down() || TIM1->CNT < A / 2) {} } else { while (!down() || TIM1->CNT > A / 2) {} }
}
static void more() {
  for (int up = 0; up < 2; up++) {  // what UG does to the counter
    stop(up); run(false);
    const int c0 = TIM1->CNT; TIM1->EGR = TIM_EGR_UG;
    const int c1 = TIM1->CNT, d1 = down(); delayMicroseconds(10);
    const int c2 = TIM1->CNT, d2 = down();
    const uint32_t t = now(); run(true); while (since(t) < 200) {}
    const int c3 = TIM1->CNT, d3 = down();
    say("UG stopped, counting %s at %d: CNT %d DIR %d, 10 us later %d DIR %d, 200 cycles after the restart %d DIR %d", up ? "up" : "down", c0, c1, d1, c2, d2, c3, d3);
    stop(up);
    const int e0 = TIM1->CNT; const uint32_t u = now(); TIM1->EGR = TIM_EGR_UG; while (since(u) < 200) {}
    const int e1 = TIM1->CNT, e2 = down();
    say("UG running, counting %s at %d: 200 cycles later CNT %d DIR %d", up ? "up" : "down", e0, e1, e2);
  }
  for (int c = (int)A - 1; c <= (int)A + 1; c++) {  // the count written at its top, timer stopped
    setTimer(A, 0); TIM1->CNT = c;
    const int c0 = TIM1->CNT, d0 = down();
    const uint32_t t = now(); run(true); while (since(t) < 200) {}
    const int c1 = TIM1->CNT, d1 = down(); while (since(t) < 1200) {}
    const int c2 = TIM1->CNT, d2 = down();
    say("CNT written %d: read %d DIR %d, 200 cycles after the start %d DIR %d, 1000 later %d DIR %d", c, c0, d0, c1, d1, c2, d2);
  }
  run(false);
  ranks(1); sampling(SHORT);
  static const uint32_t C[6] = {0, 1, A / 2, A - 1, A, A};
  for (int up = 0; up < 2; up++)
    for (int i = 0; i < 6; i++) {  // stopped on a slope, then the count is written (last one: DIR first, as the library)
      triggered(false); stop(up); run(false);
      if (i == 5) TIM1->CR1 |= TIM_CR1_DIR;
      if (i == 0 && !up) TIM1->CR1 &= ~TIM_CR1_DIR;
      TIM1->CNT = C[i];
      const int d0 = down();
      clearAll(); triggered(true);
      const uint32_t t = now(); run(true);
      while (!jeos()) {}
      const uint32_t e = since(t); const int d1 = down();
      clearAll(); while (!jeos()) {}
      const uint32_t f = since(t); const int d2 = down();
      say("RESTART stopped counting %s, CNT written %lu%s: DIR %d, first ends of the count %lu after (%s) and %lu after (%s)", up ? "up" : "down", (unsigned long)C[i],
          i == 5 ? " after DIR 1" : i == 0 && !up ? " after DIR 0" : "", d0, (unsigned long)e, d1 ? "top" : "bottom", (unsigned long)f, d2 ? "top" : "bottom");
    }
  run(false);
}

static void all() {
  say("BEGIN fixcheck, library: none, ADC and timer of the chip, core %lu MHz", (unsigned long)(SystemCoreClock / 1000000));
  conversions(); samplingEnd(); regularInterrupted(); interruptDelay(); ends(); udis(); starts(); overlap(); window(); more();
  triggered(false);
  say("DACLOOP END");
  fixcheck_magic = 0xF1C5C4ECu;
}

void setup() {
#ifdef SIM_BOARD
  sim_analog = analogPin;
#elif !F1
  Serial.setRx(PB4); Serial.setTx(PB3);  // ST-Link of the ESC1
#endif
#if !F1
  static const int GATES[6] = {PA8, PA9, PA10, PC13, PA12, PB15};
  for (int g : GATES) { digitalWrite(g, LOW); pinMode(g, OUTPUT); digitalWrite(g, LOW); }
#endif
  Serial.begin(115200);
#if !F1 && !defined(SIM_BOARD)
  delay(100);
  const float bus = analogRead(PA0) * 3.3f / 1024 * (169 + 18) / 18;  // resistors of the ESC1
  if (bus > 6) { say("DACLOOP STOP: %d mV on the bus, this test is for USB alone", (int)(bus * 1000)); while (1) {} }
#endif
  RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
#if F1
  RCC->APB1ENR |= RCC_APB1ENR_TIM2EN;
#else
  RCC->APB1ENR1 |= RCC_APB1ENR1_TIM2EN;
#endif
  delay(1);
  TIM2->CR1 = 0; TIM2->PSC = 0; TIM2->ARR = 0xffff; TIM2->EGR = TIM_EGR_UG; TIM2->CR1 = TIM_CR1_CEN;
  startAdc();
#if F1 || defined(SIM_BOARD)
  all();
#ifdef SIM_BOARD
  sim_end();
#endif
#else
  say("DACLOOP ready");
#endif
}
void loop() {
#if !F1
  static uint32_t last = 0;
  if (Serial.read() == 'R') { all(); last = millis() + 5000; }
  if ((int32_t)(millis() - last) > 1000) { last = millis(); say("DACLOOP ready"); }
#endif
}
