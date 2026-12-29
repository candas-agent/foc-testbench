# Proofs of small calculation functions

[CBMC](https://www.cprover.org/cbmc/) (free, `apt-get install cbmc`) turns a function into equations and looks for an
input that breaks a claim: a read outside a table, an overflow, a division by zero, a NaN, a result out of its range.
Either it gives such an input, or there is none among all the possible ones. No board, no simulated motor.

    python3 run.py --lib <Arduino-FOC folder>             # SimpleFOC: _sin, _cos, _atan2, trapezoidal modulation (3 s)
    python3 run.py --intfoc <folder of src/intfoc>        # the all-integer firmware of PR 71 (about 1 min 40)

- `library.cpp`, `integer.cpp`: the claims. `extract.py` copies the library code without rewriting it.
- Each proof is also run with a claim that must fail at its end, so that a proof that covers nothing is seen.
- `all_floats.cpp`: a function of one float can simply be tried on the 4 billion values.

Limits: `fmodf` is replaced by what the C standard promises, so the angle of a counterexample above one turn may not be
a real one. Floats are computed as on a chip that rounds each operation to 32 bits. CBMC 5.95 reads simple C++ only:
no standard library, not the whole `BLDCMotor` class. Nothing is said about time, interrupts, registers or the motor.
