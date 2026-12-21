"""⚡ MOVES THE MOTOR (DC current, needs the owner's go). 3-point resistance measurement sequence on the ESC1
(simplefoc-work#110, env esc1_r3): for each voltage, ME0 then XW<V>[,<tol>] (R only, ramp stops at the current
limit), prints the firmware reply (3 points, 2 slopes, verdict, R, intercept, max current) and saves it to --log.
Each step is announced aloud with the simulator prediction (--pred). ME0 after each step, on error and Ctrl+C.

  python tools/r3_steps.py --port COM8 --volts 0.2 0.3 0.4 --pred 0.2:0.66:0.34 0.3:0.56:0.55 --log r3.txt
"""
import argparse, sys, time
import serial
from speech import Speaker, number

FAILED, DONE = "pas de résultat, arrêt", "séquence terminée"


def send(ser, line):
    ser.write((line + "\n").encode())


def read_until(ser, pattern, timeout):
    buf, t0 = "", time.time()
    while time.time() - t0 < timeout:
        buf += ser.read(4096).decode(errors="replace")
        if pattern in buf and "\n" in buf.split(pattern)[-1]:  # the result line is complete
            return buf, True
    return buf, False


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", required=True)
    p.add_argument("--volts", type=float, nargs="+", required=True)
    p.add_argument("--tol", type=float, default=None, help="slope tolerance (XW<V>,<tol>); firmware default if absent")
    p.add_argument("--pred", nargs="*", default=[], help="V:R:Imax simulator predictions, spoken with each step")
    p.add_argument("--pause", type=float, default=3.0, help="pause between steps [s]")
    p.add_argument("--log", required=True)
    p.add_argument("--no-voice", action="store_true")
    a = p.parse_args()
    speak = Speaker(enabled=not a.no_voice)
    pred = {float(x.split(":")[0]): x.split(":")[1:] for x in a.pred}

    texts = []
    for i, v in enumerate(a.volts, 1):
        texts.append(f"étape {i}, {number(v)} volt")
        if v in pred:
            r, imax = pred[v]
            texts[-1] += f", prévision {number(float(r))} ohm, {number(float(imax))} ampère"
    speak.prepare(texts + [FAILED, DONE])

    ser = serial.Serial(a.port, 115200, timeout=0.1)
    log = open(a.log, "a", encoding="utf-8")
    try:
        for v, text in zip(a.volts, texts):
            speak(text, wait=True)
            send(ser, "ME0"); time.sleep(0.3); ser.read(4096)
            cmd = f"XW{v:g}" + (f",{a.tol:g}" if a.tol is not None else "")
            send(ser, cmd)
            out, ok = read_until(ser, "characterise R: result", 30)
            time.sleep(0.3); out += ser.read(4096).decode(errors="replace")
            send(ser, "ME0")
            block = f"--- {time.strftime('%H:%M:%S')} {cmd}\n{out.strip()}\n"
            print(block, flush=True); log.write(block); log.flush()
            if not ok:
                speak(FAILED, wait=True)
                print("no result: stopping", file=sys.stderr)
                return 1
            time.sleep(a.pause)
        speak(DONE)
    except KeyboardInterrupt:
        print("interrupted", file=sys.stderr)
        return 1
    finally:
        send(ser, "ME0"); time.sleep(0.3)
        ser.close(); log.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
