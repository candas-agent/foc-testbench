# Predictive (deadbeat) current control, trial in simulation

Is it worth replacing the current PI of SimpleFOC by a predictive control? From the measured current, the motor model (R, Ld, Lq, flux) gives the
voltage that brings the current to its setpoint one period later; an estimator learns the voltage the model misses (dead time, wrong values).
Two motors: hoverboard wheel 6427 (F103, or a faster processor) and 5065 outrunner (Phoque 2). Trial only, nothing for the library.

    ./build.sh <Arduino-FOC dev> <Arduino-FOC-drivers> [Arduino-FOC-sim]   # default model: the submodule
    python3 steps.py     # current step: best setting of each control (writes chosen.json), about 20 s
    python3 wrong.py     # the same with wrong R, L, flux, a loop not locked to the PWM, more noise
    python3 speed.py     # speed during a load step, velocity PI chosen for each control, about 25 s a motor
    python3 chart.py out.png

Controls of `predictive.cpp` (`control=`): 0 PI of the library (`tuneCurrentController()`, its filters), 1 the same with `feed_forward_voltage`
(back-EMF, d/q coupling), 2 PI without filter, feed forward, voltage turned to where the rotor will be, 3 predictive without the estimator,
4 predictive. The classes of the library are the real ones, `loopFOC()` is replaced for 2 to 4.

Assumed: F103 loop 500 us with the voltage written 200 us after the current sample; Phoque 2 loop 80 us (35 us). No magnetic saturation.
Results: docs/test-log.md, 2027-01-02.
