"""Spoken announcements for the person at the bench: Windows speech (SAPI) by default; the Kokoro neural voice only
with BENCH_VOICE=kokoro (set aside 2026-12-22, kept installed).

The person at the bench watches the wheel or the meter, not the screen: each step of a run (speed step, meter
point, ...) and each instruction is announced through the speaker. Non blocking by default; on a computer other than
Windows the text is only printed.

    from speech import Speaker
    speak = Speaker(enabled=not args.no_voice)
    speak.prepare(["démarrage à 5 radians par seconde", ...])   # all the sentences of the run, before it starts
    speak("démarrage à 5 radians par seconde")
    speak(number(1.5) + " radians par seconde")   # "1 virgule 5 radians par seconde"

Kokoro runs on this computer, without network, in its own virtual environment (~/.bench-voice, about 500 MB), so the
bench .venv is not touched. It is too slow to speak live (bench laptop: 4 to 17 s per sentence), so prepare()
synthesizes the sentences once and keeps them in ~/.bench-voice/cache. A sentence that was not prepared:
- without any call to prepare() (no run going on): synthesized first, so spoken late but by the same voice;
- after prepare() (in a run): spoken at once by the Windows voice, never late. Prepare every sentence to avoid it.
The Windows voice also speaks when Kokoro is not installed or fails. The voice used is printed each time.

    python tools/speech.py --install              # once (again after an update of this file), Python 3.10 to 3.13
    python tools/speech.py "séquence terminée"    # synthesize if needed, then say it
    python tools/speech.py --wav out.wav "..."    # write a file instead (any system)
"""
import argparse, ctypes, glob, hashlib, json, os, shutil, subprocess, sys, threading, wave

HOME = os.path.join(os.path.expanduser("~"), ".bench-voice")
VENV_PYTHON = os.path.join(HOME, "venv", *(("Scripts", "python.exe") if sys.platform == "win32" else ("bin", "python")))
CACHE = os.path.join(HOME, "cache")
PACKAGES = ["kokoro-onnx==0.6.1"]
if sys.platform == "win32":             # C++ runtime for onnxruntime, which crashes with an old one in System32
    PACKAGES.append("msvc-runtime")
VOICE, LANG = "ff_siwis", "fr-fr"       # the only French voice of Kokoro v1.0
_URL = "https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0/"
MODEL, VOICES = "kokoro-v1.0.onnx", "voices-v1.0.bin"
_SHA256 = {MODEL: "7d5df8ecf7d4b1878015a32686053fd0eebe2bc377234608764cc0ef3636a6c5",
           VOICES: "bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d"}

_PS = ("Add-Type -AssemblyName System.Speech; $s=New-Object System.Speech.Synthesis.SpeechSynthesizer; "
       "try{{$s.SelectVoiceByHints('NotSet','NotSet',0,[Globalization.CultureInfo]'{culture}')}}catch{{}}; "
       "$s.Rate={rate}; $s.Speak('{text}')")


def number(x):
    """a number as a French speaker would say it (decimal comma)"""
    return f"{x:g}".replace(".", " virgule ").replace("-", "moins ")


def windows_only():
    """Windows voice by default since 2026-12-22 (owner: Kokoro set aside, nothing deleted, its use to be decided later):
    nothing synthesized nor played from the Kokoro cache. BENCH_VOICE=kokoro (e.g. session.py --kokoro) brings Kokoro
    back; inherited by the tools a tool starts."""
    return os.environ.get("BENCH_VOICE", "").lower() != "kokoro"


def kokoro_installed():
    if windows_only():
        return False
    return all(os.path.exists(f) for f in (VENV_PYTHON, os.path.join(HOME, MODEL), os.path.join(HOME, VOICES)))


def _sapi(text, culture="fr-FR", rate=1):
    """start the Windows voice, return its process"""
    ps = _PS.format(culture=culture, rate=int(rate), text=text.replace("'", "''"))
    return subprocess.Popen(["powershell", "-NoProfile", "-Command", ps],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def cached(text):
    """path of the audio file of this sentence (which may not exist yet)"""
    return os.path.join(CACHE, hashlib.sha1(f"{VOICE}|{LANG}|{text}".encode()).hexdigest() + ".wav")


class Speaker:
    """culture and rate only apply to the Windows voice"""

    def __init__(self, enabled=True, culture="fr-FR", rate=1, echo=True):
        self.enabled = enabled and sys.platform == "win32" and shutil.which("powershell") is not None
        self.culture, self.rate, self.echo = culture, rate, echo
        self._last, self._in_run = None, False

    def prepare(self, texts):
        """synthesize the sentences not in the cache yet; blocking and slow: call it before the motor is started"""
        self._in_run = True
        if self.enabled and kokoro_installed():
            prepare(texts)

    def __call__(self, text, wait=False):
        """announce text; wait=True blocks until it has been spoken (before a step that must not start earlier)"""
        text = str(text)
        if not self.enabled:
            if self.echo:
                print(f"[voice] {text}", flush=True)
            return
        # not a daemon: the last announcement is finished when the tool ends
        self._last = threading.Thread(target=self._say, args=(text, self._last))
        self._last.start()
        if wait:
            self._last.join()

    def _print(self, voice, text):
        if self.echo:
            print(f"[voice {voice}] {text}", flush=True)

    def _say(self, text, previous):
        if previous:
            previous.join()             # one at a time, in order
        if not self._in_run and kokoro_installed():
            prepare([text])
        if not windows_only() and os.path.exists(cached(text)):
            try:
                import winsound
                self._print("Kokoro", text)
                winsound.PlaySound(cached(text), winsound.SND_FILENAME | winsound.SND_NODEFAULT)
                return
            except RuntimeError as e:
                print(f"[voice] {e}: Windows voice used", flush=True)
        self._print("Windows", text)
        _sapi(text, self.culture, self.rate).wait()


def prepare(texts):
    """synthesize the missing sentences in the Kokoro environment; a failure is only printed"""
    missing = [t for t in dict.fromkeys(map(str, texts)) if not os.path.exists(cached(t))]
    if not missing:
        return
    print(f"[voice] preparing {len(missing)} sentence(s)...", flush=True)
    try:
        r = subprocess.run([VENV_PYTHON, os.path.abspath(__file__), "--synthesize"], input=json.dumps(missing),
                           text=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, encoding="utf-8",
                           errors="replace", timeout=60 + 30 * len(missing))
        error = r.returncode and f"code {r.returncode:#x} " + "".join(r.stderr.strip().splitlines()[-1:])
    except (OSError, subprocess.TimeoutExpired) as e:
        error = e
    if error:
        print(f"[voice] Kokoro failed, Windows voice used for what is missing: {error}", flush=True)


def _synthesize(texts):
    """in the Kokoro environment: write the audio files (16 bit mono WAV) of the sentences"""
    if sys.platform == "win32":         # before onnxruntime, otherwise it takes the one of System32
        for name in ("msvcp140.dll", "msvcp140_1.dll"):
            for dll in glob.glob(os.path.join(os.path.dirname(VENV_PYTHON), name)):
                ctypes.WinDLL(dll)
    import numpy as np
    from kokoro_onnx import Kokoro
    kokoro = Kokoro(os.path.join(HOME, MODEL), os.path.join(HOME, VOICES))
    os.makedirs(CACHE, exist_ok=True)
    for text in texts:
        samples, rate = kokoro.create(text, voice=VOICE, lang=LANG)
        part = f"{cached(text)}.{os.getpid()}.part"
        with wave.open(part, "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
            w.writeframes((np.clip(samples, -1, 1) * 32767).astype("<i2").tobytes())
        os.replace(part, cached(text))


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
    subprocess.run([VENV_PYTHON, "-m", "pip", "install", "-q", *PACKAGES], check=True)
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
    p.add_argument("--synthesize", action="store_true", help=argparse.SUPPRESS)
    a = p.parse_args()
    if a.synthesize:
        return _synthesize(json.loads(sys.stdin.read()))
    if a.install:
        install()
    if a.text:
        if kokoro_installed():
            prepare([a.text])
        kokoro = not windows_only() and os.path.exists(cached(a.text))
        if a.wav:
            if not kokoro:
                sys.exit("no Kokoro voice (not installed: --install)")
            shutil.copyfile(cached(a.text), a.wav)
        else:
            speak = Speaker()
            speak.prepare([a.text])     # already tried above
            speak(a.text, wait=True)
    elif not a.install:
        p.print_help()


if __name__ == "__main__":
    sys.exit(main())
