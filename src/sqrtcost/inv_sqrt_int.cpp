// 1 / sqrt calculated with integers only, on the bits of the float: polynomial of degree 2 and one Newton step.
#include <stdint.h>
float inv_sqrt_int(float number) {
  union { float f; uint32_t i; } y = { .f = number };
  if (y.i - 0x00800000u >= 0x7F000000u) return number <= 0.0f ? 0.0f : 1.0f / number;
  uint32_t m = ((y.i & 0x7FFFFFu) | 0x800000u) >> 9;  // mantissa 1..2, 14 bits after the point
  if (!(y.i & 0x800000u)) m <<= 1;                    // odd exponent: 2..4
  uint32_t r = 87518 - (((26914 - ((3356 * m) >> 14)) * m) >> 14);  // 1 / sqrt(m), 16 bits after the point, 2.4 %
  if (r > 65535) r = 65535;
  uint32_t p = (((m * r) >> 16) * r) >> 14;           // m r^2, about 1, 16 bits after the point
  r = (r * ((196608 - p) >> 2)) >> 14;                // Newton step, 2 / sqrt(m)
  y.i = ((189 - (((y.i >> 23) + 1) >> 1)) << 23) + (r << 7);
  return y.f;
}
