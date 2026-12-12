// Proposed fix for #56 (strong definition replacing the weak _atan2 of foc_utils.cpp): (0, 0) -> 0 like atan2f.
// Same code as the library otherwise.
#include <math.h>
float _atan2(float y, float x) {
  float abs_y = fabsf(y);
  float abs_x = fabsf(x);
  if (abs_x == 0.0f && abs_y == 0.0f) return 0.0f;  // fix: 0/0 below gave NaN
  float a = fminf(abs_x, abs_y) / fmaxf(abs_x, abs_y);
  float s = a * a;
  float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  if (abs_y > abs_x) r = 1.57079637f - r;
  if (x < 0.0f) r = 3.14159274f - r;
  if (y < 0.0f) r = -r;
  return r;
}
