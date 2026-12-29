// The little of Arduino that foc_utils.cpp and setPhaseVoltage() need. CBMC cannot read the C++ standard headers.
#pragma once
#include <stdint.h>
#include <stddef.h>
extern "C" { float fabsf(float); float fmodf(float, float); }
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
