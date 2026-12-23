// Ways to write _sign() for a float, in their own file so that they are not inlined into the benchmark.
#include <Arduino.h>
#include <string.h>
#include "sign_variants.h"

int signLibrary(float x) { return (int)_sign(x); }                       // the library version of this build
int signTwoTests(float x) { return (x > 0) - (x < 0); }
int signZeroSignbit(float x) { return x == 0 ? 0 : (__builtin_signbit(x) ? -1 : 1); }
int signBits(float x) {                                                  // integer tests on the bits of the float
  uint32_t u;
  memcpy(&u, &x, sizeof(u));
  return (u << 1) == 0 ? 0 : (((int32_t)u >> 31) | 1);
}
float constrainLibrary(float x, float low, float high) { return _constrain(x, low, high); }
long roundLibrary(float x) { return _round(x); }
