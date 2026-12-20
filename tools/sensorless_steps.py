"""⚡ MOVES THE MOTOR (needs the owner's go). Sensorless low-speed floor on the ESC1 (simplefoc-work#110):
sends the setup + compensation commands, starts at --start rad/s (ME1), waits --startup s, then steps down through
--steps, --hold s each, then ME0. Each step is spoken by the computer (Windows speech) so the person at the wheel
knows which step is running. Logs t / target / dbg velocity / iq / enabled over SWD at ~20 Hz to --csv and prints
per-step stats (last 3 s). ME0 on any error, Ctrl+C, or if the firmware disables the motor itself.

  BENCH_PROBE=<serial> python tools/sensorless_steps.py --port COM8 --elf <elf> --comp "D0" --csv out.csv
"""
import argparse, csv, statistics, subprocess, sys, threading, time
import serial
from board_mem import BoardMemory

SETUP = ["ME0", "MR0.16", "MT2", "MC1", "MVP0.2", "MVI0.3"]


def say(text):
    """speak without blocking (Windows SAPI); fr-FR voice if installed"""
    ps = ("Add-Type -AssemblyName System.Speech; $s=New-Object System.Speech.Synthesis.SpeechSynthesizer; "
          "try{$s.SelectVoiceByHints('NotSet','NotSet',0,[Globalization.CultureInfo]'fr-FR')}catch{}; "
          f"$s.Rate=1; $s.Speak('{text}')")
    subprocess.Popen(["powershell", "-NoProfile", "-Command", ps], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", required=True)
    p.add_argument("--elf", required=True)
    p.add_argument("--comp", required=True, help='compensation commands, space separated, e.g. "D0.215 DT0.558"')
    p.add_argument("--start", type=float, default=5.0)
    p.add_argument("--startup", type=float, default=10.0, help="time at --start before the first step [s]")
    p.add_argument("--steps", type=float, nargs="+", default=[3, 2, 1.5, 1, 0.7, 0.5, 0.3, 0.2])
    p.add_argument("--hold", type=float, default=5.0)
    p.add_argument("--timeout", type=int, default=60, help="firmware run timeout for this run (XT), restored to 30")
    p.add_argument("--csv", required=True)
    p.add_argument("--no-voice", action="store_true")
    a = p.parse_args()
    speak = (lambda t: None) if a.no_voice else say

    ser = serial.Serial(a.port, 115200, timeout=0.1)
    out = []
    stop = threading.Event()

    def reader():
        while not stop.is_set():
            s = ser.read(4096).decode(errors="replace")
            if s: out.append(s)
    threading.Thread(target=reader, daemon=True).start()

    def send(c, wait=0.15):
        ser.write((c + "\n").encode()); time.sleep(wait)

    rows, phase = [], []
    try:
        with BoardMemory(a.elf) as mem:
            d = mem.read_dbg()
            if d["enabled"]: raise RuntimeError("motor already enabled")
            print(f"Vbus {d['vbus']:.2f} V")
            for c in SETUP + [f"XT{a.timeout}"] + a.comp.split():
                send(c)
            send("D", 0.5)
            print("".join(out)[-600:]); out.clear()
            t0 = time.time()

            def log_until(t_end, target):
                while time.time() < t_end:
                    d = mem.read_dbg()
                    rows.append((round(time.time() - t0, 3), target, d["velocity"], d["iq"], d["enabled"]))
                    if not d["enabled"]:
                        raise RuntimeError(f"motor disabled by the firmware at t={time.time()-t0:.1f} s: "
                                           + "".join(out)[-300:])
                    time.sleep(0.05)

            speak(f"démarrage à {a.start:g} radians par seconde")
            print(f"[{time.strftime('%H:%M:%S')}] start {a.start} rad/s")
            send(f"M{a.start:g}", 0.05); send("ME1", 0.05)
            log_until(time.time() + a.startup, a.start)
            for v in a.steps:
                speak(f"{v:g}".replace(".", " virgule "))
                print(f"[{time.strftime('%H:%M:%S')}] step {v} rad/s")
                send(f"M{v:g}", 0.0)
                phase.append((v, len(rows)))
                log_until(time.time() + a.hold, v)
            speak("arrêt")
    except KeyboardInterrupt:
        print("interrupted")
    except Exception as e:
        print("STOP:", e)
    finally:
        send("ME0", 0.3); send("ME0", 0.3); send(f"XT30", 0.2)
        stop.set()
        print(f"[{time.strftime('%H:%M:%S')}] ME0 sent, timeout back to 30 s")
        ser.close()

    with open(a.csv, "w", newline="") as f:
        w = csv.writer(f); w.writerow(["t", "target", "velocity", "iq", "enabled"]); w.writerows(rows)
    print(f"{len(rows)} rows -> {a.csv}")
    for v, _ in phase:
        r = [x for x in rows if x[1] == v]
        if not r: continue
        tl = r[-1][0]
        last = [x[2] for x in r if x[0] > tl - 3.0]
        print(f"{v:>4g} rad/s: mean {statistics.mean(last):6.3f}  sd {statistics.pstdev(last):5.3f}  "
              f"min {min(last):6.3f}  max {max(last):6.3f}  iq {statistics.mean(x[3] for x in r if x[0] > tl - 3):5.2f} A")


if __name__ == "__main__":
    sys.exit(main())
