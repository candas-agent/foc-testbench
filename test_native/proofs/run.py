"""Prove properties of small calculation functions for every possible input, with CBMC (apt-get install cbmc).

    python3 run.py --lib <Arduino-FOC folder>        the SimpleFOC functions (library.cpp)
    python3 run.py --intfoc <foc-testbench/src/intfoc>   the all-integer firmware (integer.cpp)
    --known sin_any,trap120_any     proofs that are expected to fail; exit code 1 if any other one fails
"""
import argparse, concurrent.futures as cf, os, pathlib, re, subprocess, sys, tempfile, time

HERE = pathlib.Path(__file__).resolve().parent
CHECKS = "--bounds-check --pointer-check --signed-overflow-check --div-by-zero-check --undefined-shift-check".split()
FLOAT_CHECKS = ["--conversion-check", "--nan-check"]
# negative constant converted to unsigned: defined by the language (wraps), reported by --conversion-check all the same
HARMLESS = "signed to unsigned type conversion in (unsigned int)-"


def build(source, out, includes, reach):
    cmd = ["goto-cc", "-c", str(HERE / source), "-o", str(out)] + [x for i in includes for x in ("-I", str(i))]
    done = subprocess.run(cmd + (["-DREACH"] if reach else []), capture_output=True, text=True)
    if done.returncode:
        sys.exit("CBMC cannot read the code:\n" + done.stdout + done.stderr)


def cbmc(binary, name, checks, limit):
    start = time.time()
    try:
        done = subprocess.run(["cbmc", str(binary), "--function", name + "()", "--unwind", "40", "--unwinding-assertions", "--trace"] + checks,
                              capture_output=True, text=True, timeout=limit)
    except subprocess.TimeoutExpired:
        return None, "", time.time() - start
    if done.returncode not in (0, 10):
        sys.exit(f"{name}: CBMC error\n{done.stdout[-2000:]}{done.stderr[-2000:]}")
    return [l for l in done.stdout.splitlines() if l.endswith(": FAILURE") and HARMLESS not in l], done.stdout, time.time() - start


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lib"); ap.add_argument("--intfoc"); ap.add_argument("--known", default="")
    ap.add_argument("--only", default=""); ap.add_argument("--timeout", type=int, default=600)
    a = ap.parse_args()
    known, only = set(filter(None, a.known.split(","))), set(filter(None, a.only.split(",")))
    tmp, jobs = pathlib.Path(tempfile.mkdtemp()), []
    for source, folder, checks in (("library.cpp", a.lib, CHECKS + FLOAT_CHECKS), ("integer.cpp", a.intfoc, CHECKS)):
        if not folder:
            continue
        includes = [folder]
        if source == "library.cpp":
            subprocess.run([sys.executable, HERE / "extract.py", folder, tmp], check=True)
            includes = [HERE / "shim", tmp, pathlib.Path(folder) / "src/common"]
        for reach in (False, True):
            build(source, tmp / f"{source}{int(reach)}.gb", includes, reach)
        names = re.findall(r"^void (\w+)\(\)\s*\{", (HERE / source).read_text(), re.M)
        jobs += [(source, n, checks) for n in names if not only or n in only]
    bad, start = 0, time.time()
    with cf.ThreadPoolExecutor(os.cpu_count()) as pool:
        proofs = [pool.submit(cbmc, tmp / f"{s}0.gb", n, c, a.timeout) for s, n, c in jobs]
        reached = [pool.submit(cbmc, tmp / f"{s}1.gb", n, [], a.timeout) for s, n, c in jobs]
        for (source, name, _), proof, reach in zip(jobs, proofs, reached):
            fails, text, seconds = proof.result()
            ends = reach.result()[0]
            if ends is not None and not any("end reached" in l for l in ends):
                verdict = "EMPTY PROOF (the end is never reached)"
            else:
                verdict = "no answer in time" if fails is None else "FAILS" if fails else "proved"
            ok = (verdict == "FAILS") if name in known else verdict == "proved"
            bad += not ok
            print(f"{name:18} {verdict:8} {seconds:6.1f} s{'' if ok else '   <-- unexpected'}", flush=True)
            for l in (fails or [])[:4]:
                print("      " + re.sub(r"^\[\S+\] ", "", l)[:150])
            if fails:
                inputs = re.findall(r"^  (?:angle|a|x|y)=(\S+)", text, re.M)
                print("      input: " + ", ".join(dict.fromkeys(inputs[:2])))
    print(f"total {time.time() - start:.0f} s, {bad} unexpected")
    return bad > 0


sys.exit(main())
