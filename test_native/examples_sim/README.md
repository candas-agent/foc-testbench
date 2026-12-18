# Library examples on the virtual bench (prototype)

Feasibility trial: an **unmodified** SimpleFOC example sketch compiled for the PC and run against the board and motor
model of `../benchsim` (plant.cpp). The sketch is taken as it is from the library checkout; what is specific to the
test (which pin is which signal, the simulated motor, the serial commands sent over time, the pass / fail limits)
lives in a `.test` file beside it.

    ./build.sh <Arduino-FOC checkout> examples/motion_control/velocity_motion_control/hall_sensor/velocity_control/velocity_control.ino velocity_hall
    ./velocity_hall tests/velocity_hall.test        # exit 1 if an expectation fails

- `stub/`: Arduino API (Serial fed by the test, pins, time from the model), SPI / Wire (not modelled yet), PciManager.
- `hal.cpp`: pins, interrupts, 3PWM, time bound to the model; the test file reader and the checks. Every generic
  library source is compiled (not the MCU-specific ones); the library's weak generic hardware_api fills the rest.
- Test file: `key=value` (wiring `pin_en`, `pin_hall_a/b/c`, `pin_enc_a/b`; model `pp R L kv J tc B vbus`; `loop_us`,
  `tsim`), `@<s> <line>` (serial input, seconds after `setup()`), `expect <t0> <t1> speed|speed_sd <lo> <hi>`
  (true mechanical speed, rad/s).

Not modelled yet: current sense for 3PWM drivers (inline ADC), magnetic sensors, stepper drivers, the driver chip's dead time.
Plan: Candas1/simplefoc-work (public repo candas-agent/Arduino-FOC-sim).
