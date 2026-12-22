"""Phoque2 (#124): wait for the USB DFU device, flash the .bin, capture the start-up text, send P and E.

    python dfu_cycle.py <firmware.bin> <log> buttons   # the person presses BOOT + RESET
    python dfu_cycle.py <firmware.bin> <log> eb        # EB command on the COM port, no buttons
    python dfu_cycle.py <firmware.bin> <log> eb quiet  # same, speaks only the failures (inside tools/phoque/session.py)
Sends only P, E and (eb mode) EB: never a motor command.
"""
import subprocess, sys, time
import os
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import serial
from serial.tools import list_ports
from speech import Speaker

DFU = os.path.expanduser("~/.platformio/packages/tool-dfuutil/bin/dfu-util.exe")
SERIAL_NR = "207732684845"
binfile, logfile, mode = sys.argv[1:4]
assert mode in ("buttons", "eb")
quiet = sys.argv[4:5] == ["quiet"]
speak = Speaker()
speak.prepare(["Test de la commande E B, redémarrage en mode flash sans bouton",
               "Phoque 2. Garde le bouton BOOT enfoncé, appuie brièvement sur RESET, puis relâche BOOT.",
               "Mode flash non détecté",
               "Mode flash détecté, je flashe.",
               "Échec du flash",
               "Flash terminé, mais le port série n'est pas revenu",
               "Flash terminé, je lis le démarrage. Le moteur reste désactivé.",
               "La carte ne répond plus",
               "Terminé."])  # all in the Kokoro voice
if quiet:
    _speak = speak
    FAILS = ("Mode flash non détecté", "Échec du flash", "Flash terminé, mais le port série n'est pas revenu",
             "La carte ne répond plus")
    speak = lambda text, **k: _speak(text, **k) if text in FAILS else None
log = open(logfile, "a", encoding="utf-8")


def out(s):
    line = time.strftime("%H:%M:%S ") + s
    print(line, flush=True)
    log.write(line + "\n")
    log.flush()


def dfu_present():
    r = subprocess.run([DFU, "-l", "-d", "0483:df11"], capture_output=True, text=True, errors="replace")
    return [l for l in r.stdout.splitlines() if "Found DFU" in l]


def com_port():
    for p in list_ports.comports():
        if p.vid == 0x0483 and p.pid == 0x5740 and p.serial_number == SERIAL_NR:
            return p.device
    return None


def wait(fn, seconds):
    end = time.time() + seconds
    while time.time() < end:
        v = fn()
        if v:
            return v
        time.sleep(0.3)
    return None


def open_port(seconds):
    end = time.time() + seconds
    while time.time() < end:
        dev = com_port()
        if dev:
            try:
                return serial.Serial(dev, 115200, timeout=0.2, write_timeout=2)
            except serial.SerialException:
                pass
        time.sleep(0.1)
    return None


def read_for(s, seconds):
    end = time.time() + seconds
    buf = b""
    while time.time() < end:
        buf += s.read(4096)
    for l in buf.decode("utf-8", "replace").splitlines():
        if l.strip() and "score:" not in l:
            out("  " + l.rstrip())
    return buf


def send(s, cmd):
    assert cmd in ("P", "E", "EB")
    out("> " + cmd)
    s.write((cmd + "\n").encode())


out(f"=== {mode}: {binfile}")
if mode == "eb":
    s = open_port(5)
    if not s:
        out("FAIL: no COM port")
        sys.exit(2)
    out("port open " + s.port)
    speak("Test de la commande E B, redémarrage en mode flash sans bouton")
    try:
        send(s, "EB")
        read_for(s, 1.0)
    except (serial.SerialException, OSError) as e:
        out(f"port closed: {e}")
    try:
        s.close()
    except Exception:
        pass
    found = wait(dfu_present, 20)
else:
    speak("Phoque 2. Garde le bouton BOOT enfoncé, appuie brièvement sur RESET, puis relâche BOOT.")
    found = wait(dfu_present, 480)
if not found:
    out("FAIL: DFU device not seen")
    speak("Mode flash non détecté")
    sys.exit(3)
for l in found:
    out(l)
if not all(SERIAL_NR in l for l in found):
    out("FAIL: DFU serial number is not the Phoque2, not flashed")
    sys.exit(4)

speak("Mode flash détecté, je flashe.")
r = subprocess.run([DFU, "-a", "0", "-d", "0483:df11", "-s", "0x08000000:leave", "-D", binfile],
                   capture_output=True, text=True, errors="replace")
tail = [l for l in (r.stdout + "\n" + r.stderr).replace("\r", "\n").splitlines() if l.strip()][-6:]
for l in tail:
    out("  dfu: " + l)
out(f"dfu-util exit {r.returncode}")
if "File downloaded successfully" not in r.stdout:
    speak("Échec du flash")
    sys.exit(5)
s = open_port(20)
if not s:
    out("FAIL: COM port not back after the flash")
    speak("Flash terminé, mais le port série n'est pas revenu")
    sys.exit(6)
out("port open " + s.port)
speak("Flash terminé, je lis le démarrage. Le moteur reste désactivé.")
try:
    read_for(s, 8)
    send(s, "P")
    read_for(s, 1.5)
    for _ in range(2):
        send(s, "E")
        read_for(s, 1.5)
except (serial.SerialException, OSError) as e:
    out(f"FAIL: serial lost: {e}")
    speak("La carte ne répond plus")
    sys.exit(7)
s.close()
out("DONE")
speak("Terminé.", wait=True)
