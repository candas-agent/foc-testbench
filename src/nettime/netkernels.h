// Sums of products of a small network in assembler, four neurons (rows) at a time: each input is read once and used by
// four weights. One function per number of turns, unrolled. r0: 4 sums (bias in, result out), r1: weights, r2: inputs.
//   Cortex-M4 (DSP instructions): one turn = two inputs (a pair of 16 bits in one register).
//     T16: weights of 16 bits in pairs, SMLAD = two multiplications and two additions in one instruction.
//     T8 : weights of 8 bits, four per register, SXTB16 spreads two of them into a pair of 16 bits for SMLAD
//          (the layout CMSIS-NN uses for its 8 bit kernels).
//   Cortex-M3: one turn = one input of 32 bits.
//     T16: weights stored on 32 bits, MLA = multiply and add.
//     T8 : weights of 8 bits, four per register, sign extension then MLA.
// Each function is followed by the label <name>_end, so that its code can be copied to RAM (position independent).
#pragma once
#include <stdint.h>

#ifdef __ARM_FEATURE_DSP
#define NK_PAIR 1
#define NK_TURNS(X) X(8) X(10) X(12) X(14) X(16) X(18) X(20) X(22)
#else
#define NK_PAIR 0
#define NK_TURNS(X) X(15) X(19) X(20) X(23) X(24) X(28) X(31) X(36) X(39) X(44)
#endif
#define NK_INST(T) "  NET4 k16_" #T ", " #T ", T16\n  NET4 k8_" #T ", " #T ", T8\n"
asm(R"(
  .syntax unified
  .thumb
  .macro NET4 name, turns, turn
  .text
  .align 2
  .global \name
  .global \name\()_end
  .thumb_func
  .type \name, %function
\name:
  push {r0, r4-r10, lr}
  ldmia r0, {r3-r6}
  .rept \turns
  \turn
  .endr
  pop {r0}
  stmia r0, {r3-r6}
  pop {r4-r10, pc}
\name\()_end:
  .endm
)"
#ifdef __ARM_FEATURE_DSP
R"(
  .macro T16
  ldr r0, [r2], #4
  ldmia r1!, {r7-r10}
  smlad r3, r7, r0, r3
  smlad r4, r8, r0, r4
  smlad r5, r9, r0, r5
  smlad r6, r10, r0, r6
  .endm
  .macro T8
  ldr r0, [r2], #4
  ldmia r1!, {r7, r8}
  sxtb16 r9, r7
  smlad r3, r9, r0, r3
  sxtb16 r9, r7, ror #8
  smlad r4, r9, r0, r4
  sxtb16 r9, r8
  smlad r5, r9, r0, r5
  sxtb16 r9, r8, ror #8
  smlad r6, r9, r0, r6
  .endm
)"
#else
R"(
  .macro T16
  ldr r0, [r2], #4
  ldmia r1!, {r7-r10}
  mla r3, r7, r0, r3
  mla r4, r8, r0, r4
  mla r5, r9, r0, r5
  mla r6, r10, r0, r6
  .endm
  .macro T8
  ldr r0, [r2], #4
  ldr r12, [r1], #4
  sxtb r7, r12
  mla r3, r7, r0, r3
  sbfx r7, r12, #8, #8
  mla r4, r7, r0, r4
  sbfx r7, r12, #16, #8
  mla r5, r7, r0, r5
  asr r7, r12, #24
  mla r6, r7, r0, r6
  .endm
)"
#endif
NK_TURNS(NK_INST));

typedef void (*K4)(int32_t*, const void*, const void*);
extern "C" {
#define NK_DECL(T) void k16_##T(int32_t*, const void*, const void*); void k8_##T(int32_t*, const void*, const void*); \
                   extern const char k16_##T##_end[];
NK_TURNS(NK_DECL)
}
#define NK_CASE16(T) case T: return k16_##T;
#define NK_CASE8(T) case T: return k8_##T;
#define NK_CASEEND(T) case T: return k16_##T##_end;
static inline __attribute__((always_inline)) K4 k16For(int turns) { switch (turns) { NK_TURNS(NK_CASE16) } return 0; }
static inline __attribute__((always_inline)) K4 k8For(int turns) { switch (turns) { NK_TURNS(NK_CASE8) } return 0; }
static inline const char* k16End(int turns) { switch (turns) { NK_TURNS(NK_CASEEND) } return 0; }
