// In their own file so that the compiler cannot inline them into the benchmark (the library functions are not inlined either).
#include <math.h>
#include <stdint.h>

// _sqrtApprox of SimpleFOC dev ae7b3ad
float sqrt_dev(float number) {
  union { float f; uint32_t i; } y = { .f = number };
  y.i = 0x5f375a86 - ( y.i >> 1 );
  return number * y.f;
}
float sqrt_libm(float x) { return sqrtf(x); }
float inv_sqrt_libm(float x) { return 1.0f / sqrtf(x); }
