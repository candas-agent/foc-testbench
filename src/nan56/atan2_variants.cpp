// Candas1/simplefoc-work#56: the two proposed fixes of _atan2(0, 0) (NaN in dev), in their own file so that the
// compiler cannot inline them into the benchmark (the library _atan2 is also in its own file).
#include <math.h>
#include <float.h>
#include <SimpleFOC.h>

// fix A: early return, (0, 0) -> 0 like atan2f
float atan2_fixA(float y, float x) {
  float abs_y = fabsf(y);
  float abs_x = fabsf(x);
  if (abs_x == 0.0f && abs_y == 0.0f) return 0.0f;
  float a = min(abs_x, abs_y) / (max(abs_x, abs_y));
  float s = a * a;
  float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  if (abs_y > abs_x) r = 1.57079637f - r;
  if (x < 0.0f) r = 3.14159274f - r;
  if (y < 0.0f) r = -r;
  return r;
}

// fix B: "inject FLT_MIN in denominator" as the library comment says (no branch)
float atan2_fixB(float y, float x) {
  float abs_y = fabsf(y);
  float abs_x = fabsf(x);
  float a = min(abs_x, abs_y) / (max(abs_x, abs_y) + FLT_MIN);
  float s = a * a;
  float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  if (abs_y > abs_x) r = 1.57079637f - r;
  if (x < 0.0f) r = 3.14159274f - r;
  if (y < 0.0f) r = -r;
  return r;
}
