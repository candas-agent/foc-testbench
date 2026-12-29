"""
Takes the all-integer FOC firmware (PR 71, a trial that is not on main) at a fixed commit of this repository into src/serialcost/pinned/
before the build of serialcost_int_f103.
"""
import os
import subprocess

Import("env")  # noqa: F821

COMMIT = "61da1a709a64ce8df14e2775f998b9a624e38856"
FILES = ("intfoc/fixed.h", "intfoc/hall.h", "intfoc/intfoc.h", "intfoc/intfoc.cpp", "intfoc/sine_table.inc", "intfoc_f103/main.cpp")
root = env.subst("$PROJECT_DIR")  # noqa: F821
dest = os.path.join(env.subst("$PROJECT_SRC_DIR"), "serialcost", "pinned")  # noqa: F821
if subprocess.run(["git", "cat-file", "-e", COMMIT + "^{commit}"], cwd=root, capture_output=True).returncode:
    subprocess.run(["git", "fetch", "--depth", "1", "origin", COMMIT], cwd=root, check=True)
for path in FILES:
    out = os.path.join(dest, *path.split("/"))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "wb") as f:
        f.write(subprocess.run(["git", "show", f"{COMMIT}:src/{path}"], cwd=root, check=True, capture_output=True).stdout)
