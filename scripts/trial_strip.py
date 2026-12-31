# TEMPORARY trial (Candas1/simplefoc-work#139): removes parts of SimpleFOC that a program does not use, to measure their size
Import("env")
import os, re
what = env.GetProjectOption("custom_strip").split()
src = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"), "Arduino-FOC", "src")
def patch(name, old, new):
    p = os.path.join(src, name); s = open(p).read()
    if new in s and old not in s: return
    assert old in s, (name, old); open(p, "w").write(s.replace(old, new)); print("STRIP", name, old[:50])
if "i2c" in what: env.AddBuildMiddleware(lambda node: None, "*MagneticSensorI2C.cpp")
if "spi" in what: env.AddBuildMiddleware(lambda node: None, "*MagneticSensorSPI.cpp")
if "align" in what:
    c = "common/base_classes/CurrentSense.cpp"
    patch(c, "return alignStepperDriver(voltage, (StepperDriver*)driver, modulation_centered);", "return 0;")
    patch(c, "return alignHybridDriver(voltage, (BLDCDriver*)driver, modulation_centered);", "return -0;")
if "double" in what: patch("common/base_classes/Sensor.h", "virtual double getPreciseAngle", "double getPreciseAngle")
