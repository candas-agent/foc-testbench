// All the variants with a table of weights for one size: define GS_N, GS_NI, GS_NO before including.
#define GS_C3(a, b, c, d) a##b##_##c##_##d
#define GS_C2(a, b, c, d) GS_C3(a, b, c, d)
#define GS_FN(kind) GS_C2(step_, kind, GS_N, GS_NI)

#define GS_NAME GS_FN(c16)
#define GS_KIND 0
#define GS_CELL 0
#define GS_ATTR
#include "gru_step.inc"
#define GS_NAME GS_FN(c8)
#define GS_KIND 1
#define GS_CELL 0
#define GS_ATTR
#include "gru_step.inc"
#define GS_NAME GS_FN(c16o2)
#define GS_KIND 0
#define GS_CELL 0
#define GS_ATTR __attribute__((optimize("O2")))
#include "gru_step.inc"
#define GS_NAME GS_FN(c8o2)
#define GS_KIND 1
#define GS_CELL 0
#define GS_ATTR __attribute__((optimize("O2")))
#include "gru_step.inc"
#define GS_NAME GS_FN(a16)
#define GS_KIND 2
#define GS_CELL 0
#define GS_ATTR
#include "gru_step.inc"
#define GS_NAME GS_FN(a8)
#define GS_KIND 3
#define GS_CELL 0
#define GS_ATTR
#include "gru_step.inc"
#define GS_NAME GS_FN(a16p)
#define GS_KIND 5
#define GS_CELL 0
#define GS_ATTR
#include "gru_step.inc"
#define GS_NAME GS_FN(fgc16o2)
#define GS_KIND 0
#define GS_CELL 1
#define GS_ATTR __attribute__((optimize("O2")))
#include "gru_step.inc"
#define GS_NAME GS_FN(fga16)
#define GS_KIND 2
#define GS_CELL 1
#define GS_ATTR
#include "gru_step.inc"
#define GS_NAME GS_FN(fga8)
#define GS_KIND 3
#define GS_CELL 1
#define GS_ATTR
#include "gru_step.inc"
#if defined(__ARM_FP) && NT_FLOAT_OK
#define GS_NAME GS_FN(f32)
#define GS_KIND 6
#define GS_CELL 0
#define GS_ATTR __attribute__((optimize("O2")))
#include "gru_step.inc"
#endif
#undef NT_FLOAT_OK
#undef GS_N
#undef GS_NI
#undef GS_NO
