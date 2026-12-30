#include <math.h>
#include <stdint.h>
float sqrt_dev(float number){union{float f;uint32_t i;}y={.f=number};y.i=0x5f375a86-(y.i>>1);return number*y.f;}
float sqrt_libm(float x){return sqrtf(x);}
float inv_libm(float x){return 1.0f/sqrtf(x);}
