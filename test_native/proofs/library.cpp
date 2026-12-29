// What is proved on the SimpleFOC functions. One entry per claim; "any" = every value a 32 bit float can take.
#include "utils.cpp"

float any_float();
#ifdef REACH   // second build: this must FAIL, or the proof above it covers nothing
#define END __CPROVER_assert(false, "end reached")
#else
#define END ((void)0)
#endif
bool finite(float x) { return __CPROVER_isfinitef(x); }

// fmodf is replaced by what the C standard promises (exact result, sign of x, smaller than y): any result that respects
// it is tried. Wider than the real function, so a proof stays valid; a counterexample may use a remainder
// the real function never gives (all_floats.cpp gives the real ones).
extern "C" float fmodf(float x, float y) {
  float r = any_float();
  if (!finite(x)) { __CPROVER_assume(__CPROVER_isnanf(r)); return r; }
  __CPROVER_assume(finite(r) && fabsf(r) < fabsf(y) && fabsf(r) <= fabsf(x));
  __CPROVER_assume(x >= 0 ? r >= 0 : r <= 0);
  __CPROVER_assume(fabsf(x) < fabsf(y) ? r == x : true);
  return r;
}

void check_unit(float r) { __CPROVER_assert(r >= -1.0f && r <= 1.0f, "result between -1 and 1"); }

void sin_one_turn() { float a = any_float(); __CPROVER_assume(a >= 0 && a <= _2PI); check_unit(_sin(a)); END; }
void sin_signed()   { float a = any_float(); __CPROVER_assume(a >= -200000.0f && a <= 200000.0f); check_unit(_sin(a)); END; }
void sin_any()      { float a = any_float(); __CPROVER_assume(finite(a)); check_unit(_sin(a)); END; }
void cos_one_turn() { float a = any_float(); __CPROVER_assume(a >= 0 && a <= _2PI); check_unit(_cos(a)); END; }
void cos_signed()   { float a = any_float(); __CPROVER_assume(a >= -200000.0f && a <= 200000.0f); check_unit(_cos(a)); END; }

void atan2_finite() {
  float y = any_float(), x = any_float();
  __CPROVER_assume(finite(x) && finite(y));
  float r = _atan2(y, x);
  __CPROVER_assert(r >= -3.1415928f && r <= 3.1415928f, "result between -pi and pi");
  END;
}

// setPhaseVoltage(), in a motor reduced to what it uses
enum PhaseState { PHASE_OFF, PHASE_ON, PHASE_HI, PHASE_LO };
enum FOCModulationType { SinePWM, SpaceVectorPWM, Trapezoid_120, Trapezoid_150 };
struct Driver {
  float voltage_limit;
  void setPhaseState(PhaseState, PhaseState, PhaseState) {}
  void setPwm(float, float, float) {}
};
struct BLDCMotor {
  FOCModulationType foc_modulation;
  int modulation_centered, enabled;
  float Ua, Ub, Uc, Ualpha, Ubeta;
  Driver* driver;
  void setPhaseVoltage(float Uq, float Ud, float angle_el);
};
#include "motor.inc"

void trapezoid(FOCModulationType type, float angle) {
  Driver driver;
  driver.voltage_limit = 12.0f;
  BLDCMotor motor;
  motor.driver = &driver;
  motor.foc_modulation = type;
  motor.modulation_centered = 1;
  motor.enabled = 1;
  motor.setPhaseVoltage(6.0f, 0.0f, angle);
  __CPROVER_assert(motor.Ua >= 0 && motor.Ua <= 12.0f && motor.Ub >= 0 && motor.Ub <= 12.0f && motor.Uc >= 0 && motor.Uc <= 12.0f,
                   "phase voltages between 0 and the limit");
  END;
}
float finite_float() { float x = any_float(); __CPROVER_assume(finite(x)); return x; }
// within one turn fmodf is exact here, so the angle of a counterexample is a real one
float small_float() { float x = any_float(); __CPROVER_assume(x >= -5.0f && x <= 5.0f); return x; }
void trap120_turn()   { trapezoid(Trapezoid_120, small_float()); }
void trap150_turn()   { trapezoid(Trapezoid_150, small_float()); }
void trap120_finite() { trapezoid(Trapezoid_120, finite_float()); }
void trap150_finite() { trapezoid(Trapezoid_150, finite_float()); }
void trap120_any()    { trapezoid(Trapezoid_120, any_float()); }
void trap150_any()    { trapezoid(Trapezoid_150, any_float()); }
