"""⚡ TURNS THE MOTOR, needs the owner's go typed after the question this tool prints. The motor measured by MotorCharacteriser
(Candas1/simplefoc-work#139): the ESC1 and the wheel 6427 (env esc1_motorsession), or the Phoque2 and the 5065 (env phoque2_motorsession), the board
says which one it is. One go for the whole sequence, done by the firmware (src/motorsession/session.h), each step only if the one before succeeded.
Without --go: only looks at the board and prints the question.

  python tools/motor_session.py --port COM8                 # no motor: firmware, supply, position sensor, then the go question
  python tools/motor_session.py --port COM8 --go --log data/<day>/motor_session.log

Ctrl+C, a closed tool or an unplugged USB stops the motor within half a second (on the ESC1, except in the two blocking steps, limited by their voltage).
  python tools/motor_session.py --port COM8 --boot           # Phoque2: to its USB loader, to flash it (motor off)
"""
import argparse
import json
import sys
import time

import serial

from speech import Speaker, number

VERSION = "SESSION 2 "
STEPS = {"check": "contrôle de l'alimentation, moteur arrêté", "zero": "zéro des courants, le moteur ne bouge pas", "measure1": "première mesure, le moteur va tourner",
         "measure2": "deuxième mesure", "measure_low": "troisième mesure, avec moins de courant", "old_measure": "ancienne mesure de la librairie, la roue bouge à peine",
         "align_halls": "recherche des capteurs de position", "measure_halls": "quatrième mesure, avec les capteurs de position",
         "slow_plain": "rotation lente, sans correction", "slow_compensated": "rotation lente, avec correction", "speed": "départ à trois radians par seconde",
         "link_encoder": "branchement de l'encodeur, le moteur ne bouge pas", "measure_encoder1": "quatrième mesure, avec l'encodeur", "measure_encoder2": "cinquième mesure, avec l'encodeur"}
CAUSES = {"asked": "arrêt demandé", "no_heartbeat": "le PC ne répond plus à la carte", "current": "courant trop fort", "bus_too_high": "tension d'alimentation trop haute",
          "bus_too_low": "tension d'alimentation trop basse", "speed": "moteur trop rapide", "driver_fault": "défaut de la puce qui pilote les transistors", "too_long": "étape trop longue", "refused": "mesure refusée",
          "supply_not_12V": "l'alimentation n'est pas à douze volts", "current_at_0V": "courant sans tension", "values_far_from_this_motor": "valeurs loin de celles du moteur",
          "alignment": "capteurs de position non reconnus", "speed_not_held": "vitesse non tenue"}
# name: (reference on this motor, where from, value given by the simulated session)
ESC1_REFERENCES = {"R": (.166, "ohm, LCR meter 0.155 + 0.011 for the board", .164), "Ld": (.357, "mH, LCR meter 100 Hz, wheel locked", .360),
                   "Lq": (.515, "mH, LCR meter 100 Hz (0.423 at 1 kHz)", .484), "KV": (17.17, "rpm/V, back-EMF on the scope", 17.16),
                   "J": (.0055, "kg.m2, 0.0053 to 0.0058 on the F103 board", .00573), "friction": (.186, "N.m in all at 3 rad/s, F103 board", .182)}
PHOQUE2_REFERENCES = {"R": (.033, "ohm, LCR meter 0.031 + 0.002 estimated for the board", .0330), "Ld": (.011, "mH, LCR meter 1 kHz", .0111),
                      "Lq": (.0165, "mH, LCR meter 1 kHz", .0168), "KV": (294, "rpm/V, back-EMF on the scope", 291),
                      "J": (8.2e-5, "kg.m2, coasting on the Phoque2", 8.3e-5), "friction": (.0162, "N.m in all at 3 rad/s, Phoque2", .017)}
ESC1_QUESTION = """Question for the owner, to be typed back as one line:
  « Je suis au banc, ESC1 avec la roue 6427, 12 V limités à 3 A, roue libre, go séance mesure du moteur »
Covers this sequence only, 1 min 30 at most, stopped with the motor off at the first problem:
  {steps}
Limits: 5 A set, 3 A used by the measurement (peak about 3.2 A), cut at 5 A during a measurement and 6.5 A elsewhere, 18 V on the bus, 15 rad/s with the
Halls (5 rad/s expected at most). Two steps cannot be stopped, their voltage limits them to 0.8 V, about 3.1 A: the old measurement of the library (2 s){halls}."""
PHOQUE2_QUESTION = """Question for the owner, to be typed back as one line:
  « Je suis au banc, Phoque 2 avec le moteur 5065, 12 V limités à 3 A, cloche libre, go séance mesure du moteur à 10 A, 1700 tours par minute »
Covers this sequence only, 1 min at most, stopped with the motor off at the first problem:
  {steps}
Limits: 10 A set, 6 A used by the measurement (peak about 6.7 A), cut at 10 A during a measurement and 11 A elsewhere, 18 V on the bus. SPEED: the bell goes up to
about 175 rad/s (1700 rpm), forward and back, for one or two seconds per measurement; cut at 250 rad/s once the encoder is used, not before.
No temperature of the motor or of the board is measured. No step held by a voltage alone. First rise of the voltage: 0.57 V at most, about 8 A."""
# questions, references, steps left out when the position sensor is not seen, what turns
BOARDS = {"esc1": (ESC1_QUESTION, ESC1_REFERENCES, ("align_halls", "measure_halls", "slow_plain", "slow_compensated", "speed"), "de la roue"),
          "phoque2": (PHOQUE2_QUESTION, PHOQUE2_REFERENCES, ("link_encoder", "measure_encoder1", "measure_encoder2"), "du moteur")}
ONLY_ESC1, ONLY_PHOQUE2 = ("old_measure",) + BOARDS["esc1"][2], BOARDS["phoque2"][2]


def values(line):
    out = {}
    for word in line.split()[2:]:
        key, _, x = word.partition("=")
        try:
            out[key] = float(x)
        except ValueError:
            out[key] = x
    return out


def table(done, references):
    names = [n for n in ("measure1", "measure2", "measure_low", "measure_halls", "measure_encoder1", "measure_encoder2") if n in done]
    if not names:
        return "no measurement"
    rows = ["%-10s" % "" + "".join("%17s" % n for n in names + ["reference", "simulator"])]
    for key, (true, where, sim) in references.items():
        row = "%-10s" % key
        for n in names:
            d = done[n]
            x = d["dry"] + 3 * d["viscous"] if key == "friction" else d.get(key, float("nan"))
            row += "%17s" % ("%.4g (%+.1f%%)" % (x, 100 * (x / true - 1)))
        rows.append(row + "%17.4g%17.4g  %s" % (true, sim, where))
    if "measure_encoder1" in done:
        e = done["measure_encoder1"]
        rows.append("zero of the encoder: %.1f electrical degrees away from the stored one (18 to 20 suspected), its delay %.0f us" % (e.get("zero_deg", float("nan")), e.get("sensor_us", float("nan"))))
    if "old_measure" in done:
        o = done["old_measure"]
        rows.append("characteriseMotor() of the library: R %.4f ohm, Ld %.3f, Lq %.3f mH (simulator 0.35, 0.36, 0.53)" % (o["R"], o["Ld"], o["Lq"]))
    if "slow_compensated" in done:
        rows.append("2 rad/s, without / with compensation of the dead time: id sd %.3f / %.3f A, speed sd %.3f / %.3f rad/s (simulator 0.164 / 0.164, 0.060 / 0.057)"
                    % tuple(done[n][k] for k in ("id_sd", "speed_sd") for n in ("slow_plain", "slow_compensated")))
    if "speed" in done:
        s = done["speed"]
        rows.append("0 to 3 rad/s, calculated gains: %.0f ms, overshoot %.0f %% (simulator 710 to 750 ms, 8 to 9 %%)" % (s["settled_ms"], s["overshoot"]))
    rows.append("time of one step: %.1f us mean, %.0f us at most, of 120; highest bus voltage %.1f V, highest current %.1f A"
                % (done[names[0]]["us"], max(done[n]["us_max"] for n in names), max(d.get("bus_high", 0) for d in done.values()), max(d.get("peak", 0) for d in done.values())))
    return "\n".join(rows)


class Board:
    def __init__(self, port, log):
        self.port = serial.Serial(port, 115200, timeout=.02)
        self.log, self.text, self.beat = log, "", 0

    def lines(self, seconds):
        """the lines of the board for so long, and a sign of life to it five times per second at least"""
        end = time.perf_counter() + seconds
        while time.perf_counter() < end:
            if time.perf_counter() - self.beat > .1:
                self.port.write(b".")
                self.beat = time.perf_counter()
            self.text += self.port.read(self.port.in_waiting or 1).decode(errors="replace")
            while "\n" in self.text:
                line, self.text = self.text.split("\n", 1)
                if line.strip():
                    self.log.write("%.3f %s\n" % (time.time(), line.strip()))
                    self.log.flush()
                    yield line.strip()

    def stop(self):
        self.port.write(b"X")
        self.port.flush()

    def state(self):
        self.port.write(b"\n?\n")
        return next((ln for ln in self.lines(1.5) if ln.startswith("SESSION")), None)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--port", required=True)
    p.add_argument("--go", action="store_true", help="the owner typed the go line, after the question, in this session")
    p.add_argument("--boot", action="store_true", help="Phoque2: restart in the USB loader of the chip, motor off, then flash")
    p.add_argument("--log", default="motor_session.log")
    p.add_argument("--no-voice", action="store_true")
    a = p.parse_args()
    speak = Speaker(enabled=not a.no_voice)
    with open(a.log, "a", encoding="utf-8") as log:
        board = Board(a.port, log)
        state = board.state()
        if a.boot and state and "enabled=0" in state:
            board.port.write(b"BOOT\n")
            print("\n".join(board.lines(.5)))
            return 0
        if not state or not state.startswith(VERSION):
            print("no answer, or not the firmware of this tool (esc1_motorsession, phoque2_motorsession): %s" % state)
            return 2
        now = values(state)
        question, references, with_sensor, moving = BOARDS[now["board"]]
        sensor = now["sensor"] == 1
        print(state)
        print("Position sensor: %s" % ("seen" if sensor else "not seen, its steps are left out"))
        if not a.go:
            other_board = ONLY_PHOQUE2 if now["board"] == "esc1" else ONLY_ESC1
            names = [n for n in STEPS if n not in other_board and (sensor or n not in with_sensor)]
            print(question.format(steps=", ".join(names), halls=", the search of the Halls (15 s)" if sensor else ""))
            if not 11 <= now["bus"] <= 13:
                print("The supply reads %.1f V: 12 V needed before the go." % now["bus"])
            return 0
        speak("La séance commence. Éloignez-vous %s." % moving, wait=True)
        done, end = {}, None
        try:
            board.port.write(b"GO\n")
            for line in board.lines(400):
                kind, _, rest = line.partition(" ")
                if kind == "BEGIN":
                    print("- " + STEPS.get(rest, rest), flush=True)
                    speak(STEPS.get(rest, rest))
                elif kind == "DONE":
                    done[rest.split()[0]] = values(line)
                    print("  " + rest, flush=True)
                elif kind in ("REASON", "FAILED"):
                    print("  " + line, flush=True)
                elif kind in ("STOP", "FINISHED", "READY"):  # READY: the board started again
                    end = line
                    break
        except KeyboardInterrupt:
            end = "STOP keyboard cause=asked"
        finally:
            board.stop()
        state = board.state()
        off = bool(state) and "enabled=0" in state
    print(table(done, references))
    with open(a.log + ".json", "w") as f:
        json.dump(dict(steps=done, end=end), f, indent=1)
    if not off:
        print("THE BOARD DOES NOT SAY THAT THE MOTOR IS OFF: cut the 12 V supply.")
        speak("Attention, coupez l'alimentation. La carte ne répond pas.", wait=True)
        return 3
    if end != "FINISHED":
        cause = values(end or "").get("cause", "")
        text = CAUSES.get(cause, "la carte s'est arrêtée")
        print("Stopped: %s. Motor off." % (end or "no end within 400 s"))
        speak("Séance arrêtée, %s. Le moteur est coupé." % text, wait=True)
        return 1
    m = done["measure1"]
    ohms = "%s ohm" % number(round(m["R"], 3)) if m["R"] > .1 else "%s milliohms" % number(round(m["R"] * 1000, 1))
    speak("Séance terminée, le moteur est coupé. Résistance %s, K V %s." % (ohms, number(round(m["KV"], 1))), wait=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
