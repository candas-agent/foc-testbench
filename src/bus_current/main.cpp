/**
 * What the bus current inputs of the F103 mainboard read at rest (Candas1/simplefoc-work#139): zero, noise, drift.
 * USB only, no motor. READS ONLY: the PWM timers and the gate pins are never configured, nothing can be driven.
 * PC1 = right motor (the bench one), PC0 = left motor (EFeru defines.h: RIGHT_DC_CUR, LEFT_DC_CUR); PC4 / PC5 = right
 * phase currents and VREFINT, to compare. Results in the global `bus_cur`, read by tools/bus_current_read.py.
 */
#include <Arduino.h>

#define BUS_CUR_MAGIC 0x31DC0B05u
#define N_BURST 4096
#define N_DRIFT 1200
static const uint8_t channels[5] = {11, 10, 14, 15, 17};  // PC1, PC0, PC4, PC5, VREFINT
struct Stats { float mean, sd, sd16; uint16_t lo, hi; };   // [ADC steps]; sd16: sd of the means of 16 conversions
struct Results {
  uint32_t magic, state, cpu_hz, drift_n;       // state 1: running, 5: done
  Stats rest[5][8];                             // per channel, per sampling time code (1.5 ... 239.5 ADC cycles)
  float pull[4][2];                             // mean with the internal pull-up, pull-down (about 40 kOhm)
  uint16_t drift[3][N_DRIFT];                   // PC1, PC0, PC4 every 50 ms: mean of 64 conversions, in 1/16 step
} bus_cur;
static uint16_t raw[N_BURST];

// n conversions in a row of one channel, written by the DMA
static void convert(uint32_t ch, uint32_t smp, uint32_t n) {
  if (ch >= 10) ADC1->SMPR1 = smp << (3 * (ch - 10)); else ADC1->SMPR2 = smp << (3 * ch);
  ADC1->SQR1 = 0; ADC1->SQR3 = ch;
  DMA1_Channel1->CCR = 0; DMA1->IFCR = 0xF;
  DMA1_Channel1->CPAR = (uint32_t)&ADC1->DR; DMA1_Channel1->CMAR = (uint32_t)raw; DMA1_Channel1->CNDTR = n;
  DMA1_Channel1->CCR = DMA_CCR_MINC | DMA_CCR_PSIZE_0 | DMA_CCR_MSIZE_0 | DMA_CCR_PL | DMA_CCR_EN;
  ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_TSVREFE | ADC_CR2_CONT | ADC_CR2_DMA | ADC_CR2_EXTTRIG | ADC_CR2_EXTSEL;
  ADC1->CR2 |= ADC_CR2_SWSTART;
  while (!(DMA1->ISR & DMA_ISR_TCIF1)) {}
  ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_TSVREFE;   // end of the continuous mode
  delayMicroseconds(30);                        // the conversion in progress ends
  (void)ADC1->DR;
}

static float mean(uint32_t from, uint32_t n) {
  uint32_t s = 0;
  for (uint32_t k = from; k < from + n; k++) s += raw[k];
  return (float)s / n;
}

static Stats stats() {
  Stats r = {mean(0, N_BURST), 0, 0, 4095, 0};
  for (uint32_t k = 0; k < N_BURST; k++) {
    const float d = raw[k] - r.mean; r.sd += d * d;
    if (raw[k] < r.lo) r.lo = raw[k];
    if (raw[k] > r.hi) r.hi = raw[k];
  }
  for (uint32_t k = 0; k < N_BURST; k += 16) { const float d = mean(k, 16) - r.mean; r.sd16 += d * d; }
  r.sd = sqrtf(r.sd / N_BURST); r.sd16 = sqrtf(r.sd16 / (N_BURST / 16));
  return r;
}

// PC0..PC5 of the bus and phase currents: 0 analog input, 8 digital input with pull (level in ODR)
static void pinMode4(uint32_t pin, uint32_t mode) { GPIOC->CRL = (GPIOC->CRL & ~(0xFu << (4 * pin))) | (mode << (4 * pin)); }

void setup() {
  Results& r = bus_cur;
  r.magic = BUS_CUR_MAGIC; r.state = 1; r.cpu_hz = SystemCoreClock;
  RCC->APB2ENR |= RCC_APB2ENR_IOPCEN | RCC_APB2ENR_ADC1EN; RCC->AHBENR |= RCC_AHBENR_DMA1EN;
  RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_ADCPRE) | RCC_CFGR_ADCPRE_DIV6;  // 64 / 6 = 10.7 MHz (14 max)
  static const uint8_t pins[4] = {1, 0, 4, 5};
  for (uint8_t p : pins) pinMode4(p, 0);
  ADC1->CR1 = 0; ADC1->CR2 = ADC_CR2_ADON | ADC_CR2_TSVREFE; delay(10);
  ADC1->CR2 |= ADC_CR2_RSTCAL; while (ADC1->CR2 & ADC_CR2_RSTCAL) {}
  ADC1->CR2 |= ADC_CR2_CAL; while (ADC1->CR2 & ADC_CR2_CAL) {}
  delay(500);
  for (int c = 0; c < 5; c++) for (int s = 0; s < 8; s++) { convert(channels[c], s, N_BURST); r.rest[c][s] = stats(); }
  // a pin held by an amplifier hardly moves with a pull; an unconnected one goes to an end of the range
  for (int c = 0; c < 4; c++) {
    for (int down = 0; down < 2; down++) {
      GPIOC->BSRR = 1u << (pins[c] + (down ? 16 : 0)); pinMode4(pins[c], 8); delay(20);
      convert(channels[c], 7, 256); r.pull[c][down] = mean(0, 256);
    }
    pinMode4(pins[c], 0);
  }
  delay(100);
  for (uint32_t t = millis(); r.drift_n < N_DRIFT; r.drift_n++) {
    while (millis() - t < 50) {}
    t += 50;
    for (int c = 0; c < 3; c++) { convert(channels[c], 1, 64); r.drift[c][r.drift_n] = (uint16_t)(mean(0, 64) * 16.f + .5f); }
  }
  r.state = 5;
}
void loop() {}
