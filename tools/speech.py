"""Spoken step announcements for multi-step bench runs: Kokoro neural voice, or Windows speech (SAPI) as fallback.

The person at the bench watches the wheel or the meter, not the screen: each step of a run (speed step, meter
point, ...) is announced through the speaker. Non blocking by default; on a computer other than Windows the text is
only printed.

    from speech import Speaker
    speak = Speaker(enabled=not args.no_voice)
    speak("démarrage à 5 radians par seconde")
    speak(number(1.5) + " radians par seconde")   # "1 virgule 5 radians par seconde"

Kokoro runs on this computer, without network, in its own virtual environment (~/.bench-voice, about 500 MB), so the
bench .venv is not touched. Not installed or failing: the Windows voice speaks instead.

    python tools/speech.py --install              # once, Python 3.10 to 3.13
    python tools/speech.py "séquence terminée"    # say it, and print which voice is used
    python tools/speech.py --wav out.wav "..."    # write a file instead (any system)
"""
import argparse, hashlib, io, json, os, queue, shutil, subprocess, sys, threading, wave

HOME = os.path.join(os.path.expanduser("~"), ".bench-voice")
VENV_PYTHON = os.path.join(HOME, "venv", *(("Scripts", "python.exe") if sys.platform == "win32" else ("bin", "python")))
PACKAGE = "kokoro-onnx==0.6.1"
VOICE, LANG = "ff_siwis", "fr-fr"       # the only French voice of Kokoro v1.0
_URL = "https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0/"
MODEL, VOICES = "kokoro-v1.0.onnx", "voices-v1.0.bin"
_SHA256 = {MODEL: "7d5df8ecf7d4b1878015a32686053fd0eebe2bc377234608764cc0ef3636a6c5",
           VOICES: "bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d"}
WAIT_TIMEOUT = 20       # s, then the Windows voice takes over (first announcement: includes the model loading)

_PS = ("Add-Type -AssemblyName System.Speech; $s=New-Object System.Speech.Synthesis.SpeechSynthesizer; "
       "try{{$s.SelectVoiceByHints('NotSet','NotSet',0,[Globalization.CultureInfo]'{culture}')}}catch{{}}; "
       "$s.Rate={rate}; $s.Speak('{text}')")


def number(x):
    """a number as a French speaker would say it (decimal comma)"""
    return f"{x:g}".replace(".", " virgule ").replace("-", "moins ")


def kokoro_installed():
    return all(os.path.exists(f) for f in (VENV_PYTHON, os.path.join(HOME, MODEL), os.path.join(HOME, VOICES)))


def _sapi(text, culture="fr-FR", rate=1):
    """start the Windows voice, return its process"""
    ps = _PS.format(culture=culture, rate=int(rate), text=text.replace("'", "''"))
    return subprocess.Popen(["powershell", "-NoProfile", "-Command", ps],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


class Speaker:
    """culture and rate only apply to the Windows voice"""

    def __init__(self, enabled=True, culture="fr-FR", rate=1, echo=True):
        self.enabled = enabled and sys.platform == "win32" and shutil.which("powershell") is not None
        self.culture, self.rate, self.echo = culture, rate, echo
        self._worker = None
        if self.enabled and kokoro_installed():
            self._start_worker()        # now, so that the model is loaded before the first announcement

    def __call__(self, text, wait=False):
        """announce text; wait=True blocks until it has been spoken (before a step that must not start earlier)"""
        text = str(text)
        if self.echo:
            print(f"[voice] {text}", flush=True)
        if not self.enabled or (self._worker and self._kokoro(text, wait)):
            return
        p = _sapi(text, self.culture, self.rate)
        if wait:
            p.wait()

    # Kokoro speaks in a separate process: the synthesis cannot slow the measurement loop of the tool, and the
    # last announcement is finished after the tool has ended (end of its stdin).
    def _start_worker(self):
        flags = 0
        if sys.platform == "win32":     # no window, no Ctrl+C of the tool, measurements first
            flags = subprocess.CREATE_NO_WINDOW | subprocess.BELOW_NORMAL_PRIORITY_CLASS
        try:
            self._worker = subprocess.Popen([VENV_PYTHON, os.path.abspath(__file__), "--worker"], text=True,
                                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                            creationflags=flags)
        except OSError as e:
            print(f"[voice] Kokoro not started ({e}), Windows voice used", flush=True)
            return
        self._sent, self._done = 0, queue.Queue()
        threading.Thread(target=self._read_worker, args=(self._worker, self._done), daemon=True).start()

    @staticmethod
    def _read_worker(worker, done):
        for line in worker.stdout:
            if line.startswith("done "):
                done.put(int(line.split()[1]))
            elif line.startswith("error "):
                print(f"[voice] Kokoro failed, Windows voice used: {line[6:].strip()}", flush=True)
        done.put(None)                  # worker gone

    def _kokoro(self, text, wait):
        """True if the worker took the text (and spoke it, with wait)"""
        try:
            self._worker.stdin.write(json.dumps(text) + "\n")
            self._worker.stdin.flush()
            self._sent += 1
            while wait:
                n = self._done.get(timeout=WAIT_TIMEOUT)
                if n is None:
                    raise OSError("stopped")
                if n == self._sent:
                    break
            return True
        except (OSError, queue.Empty) as e:
            print(f"[voice] Kokoro: {str(e) or 'no answer'}, Windows voice used from now on", flush=True)
            self._worker.kill()
            try:
                self._worker.stdin.close()
            except OSError:
                pass
            self._worker = None
            return False


# --- in the Kokoro environment ---

def _load():
    import onnxruntime
    from kokoro_onnx import Kokoro
    opts = onnxruntime.SessionOptions()
    opts.intra_op_num_threads = 2       # leave processor time to the measurement
    session = onnxruntime.InferenceSession(os.path.join(HOME, MODEL), opts, providers=["CPUExecutionProvider"])
    return Kokoro.from_session(session, os.path.join(HOME, VOICES))


def _synthesize(kokoro, text):
    """text -> content of a 16 bit mono WAV file"""
    import numpy as np
    samples, rate = kokoro.create(text, voice=VOICE, lang=LANG)
    out = io.BytesIO()
    with wave.open(out, "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes((np.clip(samples, -1, 1) * 32767).astype("<i2").tobytes())
    return out.getvalue()


def _play(wav):
    import winsound
    winsound.PlaySound(wav, winsound.SND_MEMORY)


def _worker():
    """one JSON string per line on stdin, "done <n>" on stdout when the n-th has been spoken"""
    def tell(*words):
        try:
            print(*words, flush=True)
        except OSError:                 # the tool has ended: still speak what it queued
            pass

    kokoro = error = None
    try:
        kokoro = _load()
    except Exception as e:
        error = e
    for n, line in enumerate(sys.stdin, 1):
        text = json.loads(line)
        try:
            if kokoro is None:
                raise error
            _play(_synthesize(kokoro, text))
        except Exception as e:
            tell("error", repr(e).replace("\n", " "))
            _sapi(text).wait()
        tell("done", n)


# --- command line ---

def _sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(1 << 20):
            h.update(block)
    return h.hexdigest()


def _download(url, path, tries=5):
    """download, continuing where it stopped when the connection is cut"""
    import http.client, urllib.request
    for attempt in range(1, tries + 1):
        have = os.path.getsize(path) if os.path.exists(path) else 0
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"Range": f"bytes={have}-"}), timeout=30) as r:
                with open(path, "ab" if r.status == 206 else "wb") as f:
                    shutil.copyfileobj(r, f)
                    size = r.headers.get("Content-Length")
                    if size is None or f.tell() == int(size) + (have if r.status == 206 else 0):
                        return
            error = "incomplete"
        except (OSError, http.client.HTTPException) as e:
            if getattr(e, "code", None) == 416:     # already complete
                return
            error = e
        print(f"  connection cut ({error}), try {attempt}/{tries}", flush=True)
    sys.exit("download failed, run --install again (it continues)")


def install():
    import venv
    if not (3, 10) <= sys.version_info[:2] <= (3, 13):
        sys.exit(f"kokoro-onnx needs Python 3.10 to 3.13, this is {sys.version.split()[0]}: run --install with another one")
    print(f"environment: {os.path.dirname(os.path.dirname(VENV_PYTHON))}", flush=True)
    venv.create(os.path.join(HOME, "venv"), with_pip=True)
    subprocess.run([VENV_PYTHON, "-m", "pip", "install", "-q", PACKAGE], check=True)
    for name, sha in _SHA256.items():
        path = os.path.join(HOME, name)
        if os.path.exists(path) and _sha256(path) == sha:
            continue
        print(f"download: {name}", flush=True)
        _download(_URL + name, path + ".part")
        if _sha256(path + ".part") != sha:
            os.remove(path + ".part")
            sys.exit(f"{name}: wrong checksum, run --install again")
        os.replace(path + ".part", path)
    print("Kokoro voice installed")


def main():
    p = argparse.ArgumentParser(description="Spoken announcements (Kokoro, or the Windows voice)")
    p.add_argument("text", nargs="?")
    p.add_argument("--install", action="store_true", help="install Kokoro in ~/.bench-voice")
    p.add_argument("--wav", metavar="FILE", help="write the Kokoro voice to a file instead of speaking")
    p.add_argument("--worker", action="store_true", help=argparse.SUPPRESS)
    a = p.parse_args()
    if a.worker:
        return _worker()
    if a.install:
        install()
    if a.wav and a.text:
        if not kokoro_installed():
            sys.exit("Kokoro is not installed: --install first")
        if os.path.abspath(sys.prefix) != os.path.dirname(os.path.dirname(VENV_PYTHON)):
            return subprocess.run([VENV_PYTHON, os.path.abspath(__file__), "--wav", a.wav, a.text]).returncode
        with open(a.wav, "wb") as f:
            f.write(_synthesize(_load(), a.text))
    elif a.text:
        print("voice:", "Kokoro" if kokoro_installed() else "Windows (Kokoro not installed)")
        Speaker()(a.text, wait=True)
    elif not a.install:
        p.print_help()


if __name__ == "__main__":
    sys.exit(main())
