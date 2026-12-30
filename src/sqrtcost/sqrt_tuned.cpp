// Fast inverse square root + Newton step on sqrt itself, constants chosen for the smallest error: 0.09 %, two products less.
#include <stdint.h>
float sqrt_tuned(float number) {
  if (number <= 0.0f) return 0.0f;
  union { float f; uint32_t i; } y = { .f = number };
  y.i = 0x5F0B4000u - (y.i >> 1);
  float s = number * y.f;
  return s * (1.89100087f - s * y.f);
}
