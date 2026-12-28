"""
Downloads the generated motor controller of EFeru/hoverboard-firmware-hack-FOC (GPL-3.0, not part of this repository) at a
fixed commit into src/eferucost/eferu/ before the build of the eferucost_* environments.
"""
import os
import urllib.request

Import("env")  # noqa: F821

COMMIT = "4f141cbc97b297e194fd58e56444bd0322f902ac"
FILES = ("Inc/BLDC_controller.h", "Inc/rtwtypes.h", "Src/BLDC_controller.c", "Src/BLDC_controller_data.c")
dest = os.path.join(env.subst("$PROJECT_SRC_DIR"), "eferucost", "eferu")  # noqa: F821
os.makedirs(dest, exist_ok=True)
with open(os.path.join(dest, "COMMIT"), "a+") as f:
    f.seek(0)
    have = f.read().strip()
for path in FILES:
    out = os.path.join(dest, os.path.basename(path))
    if have == COMMIT and os.path.exists(out):
        continue
    url = f"https://raw.githubusercontent.com/EFeru/hoverboard-firmware-hack-FOC/{COMMIT}/{path}"
    print("fetch", url)
    urllib.request.urlretrieve(url, out)
with open(os.path.join(dest, "COMMIT"), "w") as f:
    f.write(COMMIT)
