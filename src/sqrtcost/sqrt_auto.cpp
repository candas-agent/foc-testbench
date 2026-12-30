// Chosen by the compiler: square root instruction of the FPU when the chip has one (bit 2 of __ARM_FP: single precision), integers
// otherwise (same code as sqrt_int.cpp and inv_sqrt_int.cpp). sqrtf() itself is slower: it goes through the C library to set errno.
#include <stdint.h>
#if defined(__ARM_FP) && (__ARM_FP & 4)
float sqrt_auto(float number) {
  if (number <= 0.0f) return 0.0f;
  float s;
  __asm__("vsqrt.f32 %0, %1" : "=t"(s) : "t"(number));
  return s;
}
float inv_sqrt_auto(float number) {
  if (number <= 0.0f) return 0.0f;
  float s;
  __asm__("vsqrt.f32 %0, %1" : "=t"(s) : "t"(number));
  return 1.0f / s;
}
#else
float sqrt_auto(float number) {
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
float inv_sqrt_auto(float number) {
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
#endif
