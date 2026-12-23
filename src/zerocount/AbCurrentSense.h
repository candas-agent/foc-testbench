#pragma once
#include <SimpleFOC.h>
// Current sense without hardware: getPhaseCurrents() returns the given currents. The two versions of getABCurrents()
// are members, as in the library, in their own file so that they are not inlined into the benchmark.
enum class Phases : uint8_t { Unknown = 0, PhasesABC, PhasesAB, PhasesAC, PhasesBC };
class ProbeSense : public CurrentSense {
 public:
  Phases phases = Phases::Unknown;
  PhaseCurrent_s in = {0, 0, 0};
  int init() override { return 1; }
  PhaseCurrent_s getPhaseCurrents() override { return in; }
  ABCurrent_s abBefore(PhaseCurrent_s current);  // dev ae7b3ad: tests the currents against 0
  ABCurrent_s abAfter(PhaseCurrent_s current);   // candas-agent/Arduino-FOC 6acc76b: CurrentPhases
};
