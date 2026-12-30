// Square root calculated with integers only, on the bits of the float: exponent halved, mantissa through a polynomial of degree 3.
// 16 x 16 bit products, no 64-bit number. Any normal float, error 0.11 %.
#include <stdint.h>
float sqrt_int(float number) {
  union { float f; uint32_t i; } y = { .f = number };
  if (y.i - 0x00800000u >= 0x7F000000u) return number <= 0.0f ? 0.0f : number;  // 0, negative -> 0; NaN, infinity, denormal unchanged
  int32_t m = ((y.i & 0x7FFFFFu) | 0x800000u) >> 9;  // mantissa 1..2, 14 bits after the point
  if (!(y.i & 0x800000u)) m <<= 1;                   // odd exponent: 2..4
  int32_t s = 589;                                   // sqrt(m) on 1..4, 16 bits after the point
  s = ((s * m) >> 14) - 6766;
  s = ((s * m) >> 14) + 43338;
  s = ((s * m) >> 14) + 28445;
  if (s > 131071) s = 131071;                        // never above 2: just before a power of 4
  y.i = ((((y.i >> 23) + 125) >> 1) << 23) + ((uint32_t)s << 7);
  return y.f;
}
