// Upstream PR versions of the SimpleFOC math functions, in their own file so that the compiler cannot inline them
// into the benchmark (the library functions are also in their own file). Code copied from the PR diffs on dev ae7b3ad.
#include <math.h>
#include <SimpleFOC.h>

// simplefoc/Arduino-FOC#583 (head f43a780): comparison chain instead of min / max
float atan2_pr583(float y, float x) {
  float abs_y = fabsf(y);
  float abs_x = fabsf(x);
  float a;
  if (abs_x < abs_y)        a = abs_x / abs_y;
  else if (abs_x > abs_y)   a = abs_y / abs_x;
  else if (abs_x == 0.0f)   return 0.0f;
  else                      a = 1.0f;
  float s = a * a;
  float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  if (abs_y > abs_x) r = 1.57079637f - r;
  if (x < 0.0f) r = 3.14159274f - r;
  if (y < 0.0f) r = -r;
  return r;
}

// simplefoc-work #56 fix A (early return), for comparison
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

// simplefoc/Arduino-FOC#524: (int)(int32_t) instead of (unsigned int); _cos calls this _sin
float sin_pr524(float a) {
  static uint16_t sine_array[65] = {0,804,1608,2411,3212,4011,4808,5602,6393,7180,7962,8740,9512,10279,11039,11793,12540,13279,14010,14733,15447,16151,16846,17531,18205,18868,19520,20160,20788,21403,22006,22595,23170,23732,24279,24812,25330,25833,26320,26791,27246,27684,28106,28511,28899,29269,29622,29957,30274,30572,30853,31114,31357,31581,31786,31972,32138,32286,32413,32522,32610,32679,32729,32758,32768};
  int32_t t1, t2;
  int i = (int)(int32_t)(a * (64*4*256.0f/_2PI));
  int frac = i & 0xff;
  i = (i >> 8) & 0xff;
  if (i < 64) {
    t1 = (int32_t)sine_array[i]; t2 = (int32_t)sine_array[i+1];
  }
  else if(i < 128) {
    t1 = (int32_t)sine_array[128 - i]; t2 = (int32_t)sine_array[127 - i];
  }
  else if(i < 192) {
    t1 = -(int32_t)sine_array[-128 + i]; t2 = -(int32_t)sine_array[-127 + i];
  }
  else {
    t1 = -(int32_t)sine_array[256 - i]; t2 = -(int32_t)sine_array[255 - i];
  }
  return (1.0f/32768.0f) * (t1 + (((t2 - t1) * frac) >> 8));
}
float cos_pr524(float a) {
  float a_sin = a + _PI_2;
  a_sin = a_sin > _2PI ? a_sin - _2PI : a_sin;
  return sin_pr524(a_sin);
}
