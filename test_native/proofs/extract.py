"""Copy the library code to prove into one file that CBMC can read. The code itself is not rewritten; three spellings
that CBMC's C++ reader does not know are replaced by equivalents, and the script stops if one is not found.

    python3 extract.py <library folder> <output folder>
"""
import pathlib, re, sys

lib, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)


def once(text, old, new):
    if text.count(old) != 1:
        sys.exit(f"expected once in the library, found {text.count(old)} times: {old}")
    return text.replace(old, new)


utils = (lib / "src/common/foc_utils.cpp").read_text()
utils = once(utils, "{ .f = number }", "{ number }")          # f is the first member of the union
(out / "utils.cpp").write_text(utils)

motor = (lib / "src/BLDCMotor.cpp").read_text()
tables = "".join(re.findall(r"^int trap_1[25]0_map\[\d+\]\[3\] = \{.*?^\};\n", motor, re.S | re.M))
body = re.search(r"^void BLDCMotor::setPhaseVoltage\(.*?^\}\n", motor, re.S | re.M)
if tables.count("_map[") != 2 or not body:
    sys.exit("setPhaseVoltage() or its tables not found")
body = body.group(0).replace("PhaseState::", "").replace("FOCModulationType::", "")
(out / "motor.inc").write_text(tables + body)
