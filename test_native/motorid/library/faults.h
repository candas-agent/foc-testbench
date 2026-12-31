// Faults of the board and of the wiring for one_object.ino (-DFAULTS), read in the environment. FROM: seconds after the start of the measurement; negative: from power up.
// DEAD, GAIN_A, GAIN_B, OFFSET_A: current sensors; OPEN: phase cut; CONTACT_B: ohms added to phase B; FREEZE: angle sensor that no longer changes; SKIP: no check of the current sensors by initFOC
#pragma once
static float fault_time = -.001f; static const float FROM = given("FROM", -1); static bool faulty() { return fault_time >= FROM; }
static const int DEAD = given("DEAD", 0), OPEN = given("OPEN", 0); static const float GAIN_A = given("GAIN_A", 1), GAIN_B = given("GAIN_B", 1), OFFSET_A = given("OFFSET_A", 0), CONTACT_B = given("CONTACT_B", 0);
static const bool FREEZE = given("FREEZE", 0) > 0; static float current_b = 0;
#define FROZEN (FREEZE && faulty())
#ifdef SIX
using Driver = BLDCDriver6PWM;
#elif MOTOR_KIND == 1
using Driver = StepperDriver4PWM;
#else
using Driver = BLDCDriver3PWM;
#endif
#if MOTOR_KIND == 1
using Sense = InlineCurrentSense;  // the shunt under an H-bridge does not give the sign
#else
using Sense = LowsideCurrentSense;
#endif
struct FaultySense : Sense {
  using Sense::Sense;
  PhaseCurrent_s getPhaseCurrents() override {
    PhaseCurrent_s i = Sense::getPhaseCurrents(); current_b = i.b; if (!faulty()) return i;
    i.a = i.a * GAIN_A + OFFSET_A; i.b *= GAIN_B; if (DEAD & 1) i.a = 0; if (DEAD & 2) i.b = 0; return i;
  }
};
struct FaultyDriver : Driver {
  using Driver::Driver;
  void open() { if (OPEN && faulty()) for (int p = 0; p < 3; p++) digitalWrite(20 + p, p != OPEN - 1); }      // pins 20 to 22: enable of each leg in the simulator
  void enable() override { Driver::enable(); open(); }
#if MOTOR_KIND == 1
  void setPwm(float a, float b) override { if (CONTACT_B > 0 && faulty()) b -= CONTACT_B * current_b; Driver::setPwm(a, b); }
#else
  void setPwm(float a, float b, float c) override { if (CONTACT_B > 0 && faulty()) b -= CONTACT_B * current_b; Driver::setPwm(a, b, c); }
#endif
};
#ifdef SIX
FaultyDriver driver = FaultyDriver(9, 5, 6, 7, 10, 11);
FaultySense current_sense = FaultySense(given("MVA", 100), A0, A1, A2);
#elif MOTOR_KIND == 1
FaultyDriver driver = FaultyDriver(9, 5, 10, 6, 20, 21);  // enable of each bridge: OPEN 1 or 2 opens a coil
FaultySense current_sense = FaultySense(given("MVA", 100), A0, A2);
#else
FaultyDriver driver = FaultyDriver(9, 5, 6, 8);
FaultySense current_sense = FaultySense(given("MVA", 100), A0, A2);
#endif
static void open_phase() { if (motor.enabled) driver.open(); }
