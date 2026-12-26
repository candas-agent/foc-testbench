// One period of a network with memory (GRU): GS_N cells, GS_NI inputs, GS_NO outputs. Included once per size and variant.
//   3 N + NO sums of NI + N products each; the gates and the new state go through two tables (sigmoid, tanh).
// GS_KIND: 0 C, weights of 16 bits   1 C, 8 bits   2 assembler kernel, 16 bits   3 assembler kernel, 8 bits
//          4 weights written in the code as shifts and additions (GS_SHP: prefix of the generated functions)
//          5 assembler kernel, 16 bits, called through the pointer `kptr` (code in flash or copied to RAM)
//          6 C, floats (FPU)
// GS_CELL: 0 GRU, 1 FastGRNN (kinds 0 to 3 only): N + NO sums instead of 3 N + NO.
// Weights: `pool`, filled with random values (the time does not depend on them, except for the clamps of the tables).
GS_ATTR __attribute__((noinline)) static void GS_NAME() {
  enum { N = GS_N, NI = GS_NI, NO = GS_NO, NB = NI + N, R = 3 * N + NO };
#if GS_KIND == 2 || GS_KIND == 3 || GS_KIND == 5
  enum { NBP = NK_PAIR ? (NB + 1) & ~1 : NB, TURNS = NK_PAIR ? NBP / 2 : NB };
  typedef NkIn XT;
#elif GS_KIND == 6
  enum { NBP = NB };
  typedef float XT;
#else
  enum { NBP = NB };
  typedef int16_t XT;
#endif
#if GS_KIND == 6
  typedef float AT;
  float* const hs = hf;
  #define GS_Q12(a, b) ((a) * (b) * (1.0f / 4096.0f))
  #define GS_INT(a) ((int32_t)(a))
#else
  typedef int32_t AT;
  int32_t* const hs = h;
  #define GS_Q12(a, b) (((a) * (b)) >> 12)
  #define GS_INT(a) (a)
#endif
  alignas(4) XT x[NBP];
  // inputs. 12: halls, time since the last hall edge (linear and log), 2 currents, bus, target, 3 previous outputs
  //          7: halls, 2 currents, bus, target
  const int32_t hl = raw[0];
  x[0] = hl & 1 ? 4096 : -4096; x[1] = hl & 2 ? 4096 : -4096; x[2] = hl & 4 ? 4096 : -4096;
  int i = 3;
  if (NI >= 12) {
    const uint32_t t = raw[1], q = t + 40;
    const int z = __builtin_clz(q);
    x[i++] = t < 20000 ? (int32_t)((t * 13422) >> 16) : 4096;
    x[i++] = (int32_t)(((31 - z) << 8) + ((q << z << 1) >> 24)) - 3000;
  }
  x[i++] = (raw[2] - 2048) * 20; x[i++] = (raw[3] - 2048) * 20; x[i++] = raw[4]; x[i++] = raw[5];
  if (NI >= 12) for (int k = 0; k < 3; k++) x[i++] = duty[k] * 4 - 4096;
  XT* const hh = x + NI;
  for (int k = 0; k < N; k++) hh[k] = hs[k];
  for (int k = NB; k < NBP; k++) x[k] = 0;

  AT a[3 * N + 4];
#if GS_KIND == 6
  for (int k = 0; k < 3 * N + 4; k++) a[k] = biasf[k];
#else
  for (int k = 0; k < 3 * N + 4; k++) a[k] = bias[k];
#endif

  // the sums of the rows r0 .. r1 - 1
#if GS_KIND == 0 || GS_KIND == 1 || GS_KIND == 6
  #if GS_KIND == 0
  const int16_t* w = (const int16_t*)pool;
  #elif GS_KIND == 1
  const int8_t* w = (const int8_t*)pool;
  #else
  const float* w = (const float*)pool;
  #endif
  #define GS_DOT(r0, r1) for (int r = r0; r < r1; r++, w += NB) { AT s = a[r]; for (int j = 0; j < NB; j++) s += w[j] * x[j]; a[r] = s; }
#elif GS_KIND == 4
  #define GS_SH3(p, part, n, ni) p##part##_##n##_##ni
  #define GS_SH2(p, part, n, ni) GS_SH3(p, part, n, ni)
  #define GS_DOT(r0, r1) (r0 == 0 ? GS_SH2(GS_SHP, g, GS_N, GS_NI)(a, x) : r0 == 2 * N ? GS_SH2(GS_SHP, c, GS_N, GS_NI)(a + 2 * N, x) : GS_SH2(GS_SHP, o, GS_N, GS_NI)(a + 3 * N, x))
#else
  const char* w = (const char*)pool;
  #if GS_KIND == 2
  const K4 kf = k16For(TURNS); enum { STEP = 4 * NBP * (NK_PAIR ? 2 : 4) };
  #elif GS_KIND == 3
  const K4 kf = k8For(TURNS); enum { STEP = 4 * NBP };
  #else
  const K4 kf = kptr; enum { STEP = 4 * NBP * (NK_PAIR ? 2 : 4) };
  #endif
  #define GS_DOT(r0, r1) for (int g = r0; g < r1; g += 4, w += STEP) kf(a + g, w, x)
#endif

#if !GS_CELL
  enum { OUT0 = 3 * N };
  GS_DOT(0, 2 * N);                                    // update gate, reset gate
  AT zz[N];
  for (int k = 0; k < N; k++) { zz[k] = look(sig, GS_INT(a[k])); hh[k] = GS_Q12(hs[k], look(sig, GS_INT(a[N + k]))); }
  GS_DOT(2 * N, 3 * N);                                // candidate, from the state through the reset gate
  for (int k = 0; k < N; k++) { const AT c = look(tnh, GS_INT(a[2 * N + k])); hs[k] = hh[k] = c + GS_Q12(zz[k], hs[k] - c); }
  GS_DOT(3 * N, 3 * N + NO);                           // outputs, from the new state
#else
  // FastGRNN: one set of sums for the gate and the candidate (two biases), hard sigmoid and tanh (clamps, no table)
  enum { OUT0 = N };
  GS_DOT(0, N);
  for (int k = 0; k < N; k++) {
    const int32_t p = a[k];
    const int32_t z = hardSig(p + bias[N + k]), c = hardTanh(p + bias[2 * N + k]);
    hs[k] = hh[k] = (((((zeta * (4096 - z)) >> 12) + nu) * c) >> 12) + ((z * hs[k]) >> 12);
  }
  GS_DOT(N, N + NO);
#endif
  for (int k = 0; k < NO; k++) {
    int32_t d = duty[k] + (GS_INT(a[OUT0 + k]) >> 16);
    d = d < 0 ? 0 : d > 2048 ? 2048 : d;
    duty[k] = d; out[k] = d;
  }
  #undef GS_DOT
  #undef GS_Q12
  #undef GS_INT
  #undef GS_SH2
  #undef GS_SH3
}
#undef GS_NAME
#undef GS_KIND
#undef GS_ATTR
#undef GS_CELL
