// Trial of the CORDIC of the STM32G4 for _sin, _cos, _sincos and _atan2 (env dacloop_esc1_times_cordic2, simplefoc-work #54).
// They replace the library's weak functions. Each one selects its function and runs with the interrupts masked: loop() and
// an interrupt can both use the unit.
#if DACLOOP_CORDIC == 2
#include <Arduino.h>
#include "common/foc_utils.h"

// 6 x 4 iterations, 32 bits, two arguments always: the second one is kept from one function to the next otherwise
static const uint32_t COMMON = (6u << CORDIC_CSR_PRECISION_Pos) | CORDIC_CSR_NARGS;
static const uint32_t COSINE = COMMON | CORDIC_CSR_NRES;            // results: cosine, sine
static const uint32_t PHASE = COMMON | (2u << CORDIC_CSR_FUNC_Pos);  // result: angle / pi

void cordicInit() {
  RCC->AHB1ENR |= RCC_AHB1ENR_CORDICEN;
  (void)RCC->AHB1ENR;
}

void _sincos(float a, float* s, float* c) {
  float turns = a * (1 / _2PI);
  turns -= (float)(int32_t)turns;                                   // -1..1, any number of turns, both signs
  uint32_t q = (uint32_t)(int32_t)(turns * 2147483648.0f) << 1;     // the overflow is the modulo: -pi..pi in q1.31
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  CORDIC->CSR = COSINE;
  CORDIC->WDATA = q;
  CORDIC->WDATA = 0x7FFFFFFF;
  int32_t co = (int32_t)CORDIC->RDATA, si = (int32_t)CORDIC->RDATA;  // waits for the result
  __set_PRIMASK(primask);
  *c = co * (1 / 2147483648.0f);
  *s = si * (1 / 2147483648.0f);
}
float _sin(float a) { float s, c; _sincos(a, &s, &c); return s; }
float _cos(float a) { float s, c; _sincos(a, &s, &c); return c; }

float _atan2(float y, float x) {
  float m = fmaxf(fabsf(x), fabsf(y));
  if (!(m > 0)) return 0;
  float k = 0.7f * 2147483648.0f / m;  // modulus under 1, with all the bits whatever the size of the arguments
  int32_t xi = (int32_t)(x * k), yi = (int32_t)(y * k);
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  CORDIC->CSR = PHASE;
  CORDIC->WDATA = xi;
  CORDIC->WDATA = yi;
  int32_t r = (int32_t)CORDIC->RDATA;
  __set_PRIMASK(primask);
  return r * (_PI / 2147483648.0f);
}
#endif
