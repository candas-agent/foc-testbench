"""⚡ DRIVES CURRENT IN THE MOTOR (DC plateau + square, needs the owner's go). Zigzag inductance sequence on the ESC1
(simplefoc-work#110, env esc1_zigzag): for each step, ME0 then XU<Ub|-Ibias|0>,<dV>,<half us> (d plateau, +-dV square
with plain delays, Ld / Lq from the current slopes), prints the firmware reply and saves it to --log. Each step is
announced aloud (plateau, half-period, simulator prediction). ME0 after each step, on error and Ctrl+C.
XU stops itself (driver off) above 1.3 x current limit; the plateau voltage never exceeds 4 x V_dt (0.96 V, ESC1).

  python tools/xu_steps.py --port COM8 --steps I1:.25:110 S:.25:110 --pred 1:0.351:0.416 2:0.364:0.416 --log xu.txt
"""
import argparse, sys, time
import serial
from speech import Speaker, number

FAILED, DONE = "arrêt de sécurité ou pas de résultat, séquence arrêtée", "séquence terminée"


def send(ser, line):
    ser.write((line + "\n").encode())


def read_until(ser, pattern, timeout):
    buf, t0 = "", time.time()
    while time.time() - t0 < timeout:
        buf += ser.read(4096).decode(errors="replace")
        if pattern in buf and "\n" in buf.split(pattern)[-1]:  # the result line is complete
            return buf, True
    return buf, False


def parse(step):
    """S:<frac>:<half> (R ramp stop point = current limit), I<amps>:<frac>:<half>, V<volts>:<frac>:<half>;
    frac = dV as a fraction of the plateau voltage. Returns (XU command, spoken text)."""
    pl, frac, half = step.split(":")
    if pl == "S":
        ub, said = "0", "palier au courant limite"
    elif pl[0] == "I":
        ub, said = f"-{float(pl[1:]):g}", f"palier {number(float(pl[1:]))} ampère"
    elif pl[0] == "V":
        ub, said = f"{float(pl[1:]):g}", f"palier {number(float(pl[1:]))} volt"
    else:
        raise ValueError(step)
    return f"XU{ub},-{float(frac):g},{int(half)}".replace("-0.", "-."), f"{said}, créneau {int(half)} microsecondes"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", required=True)
    p.add_argument("--steps", nargs="+", required=True, help="S:<frac>:<half us> (stop point = current limit), I<A>:<frac>:<half>, V<V>:<frac>:<half>")
    p.add_argument("--pred", nargs="*", default=[], help="step:Ld:Lq simulator predictions [mH], spoken with each step")
    p.add_argument("--r", type=float, default=None, help="phase resistance sent first (MR<R>) for the R-corrected L")
    p.add_argument("--pause", type=float, default=3.0, help="pause between steps [s]")
    p.add_argument("--log", required=True)
    p.add_argument("--no-voice", action="store_true")
    a = p.parse_args()
    speak = Speaker(enabled=not a.no_voice)
    pred = {int(x.split(":")[0]): x.split(":")[1:] for x in a.pred}
    steps = [parse(s) for s in a.steps]
    for cmd, _ in steps:
        if len(cmd) > 19:
            print(f"{cmd}: command longer than 19 characters (Commander limit)", file=sys.stderr)
            return 2

    texts = []
    for i, (_, said) in enumerate(steps, 1):
        texts.append(f"étape {i}, {said}")
        if i in pred:
            ld, lq = pred[i]
            texts[-1] += f", prévision L d {number(float(ld))}, L q {number(float(lq))} millihenry"
    speak.prepare(texts + [FAILED, DONE])

    ser = serial.Serial(a.port, 115200, timeout=0.1)
    log = open(a.log, "a", encoding="utf-8")
    try:
        if a.r is not None:
            send(ser, "ME0"); time.sleep(0.3); send(ser, f"MR{a.r:g}"); time.sleep(0.3); print(ser.read(4096).decode(errors="replace"))
        for (cmd, _), text in zip(steps, texts):
            speak(text, wait=True)
            send(ser, "ME0"); time.sleep(0.3); ser.read(4096)
            send(ser, cmd)
            out, ok = read_until(ser, "XU: half", 20)
            time.sleep(0.3); out += ser.read(4096).decode(errors="replace")
            send(ser, "ME0")
            block = f"--- {time.strftime('%H:%M:%S')} {cmd}\n{out.strip()}\n"
            print(block, flush=True); log.write(block); log.flush()
            if not ok or "STOPPED" in out:
                speak(FAILED, wait=True)
                print("no result or current trip: stopping", file=sys.stderr)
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
