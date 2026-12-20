"""Spoken step announcements for multi-step bench runs (Windows speech, SAPI through PowerShell).

The person at the bench watches the wheel or the meter, not the screen: each step of a run (speed step, meter
point, ...) is announced through the speaker. French voice if installed, otherwise the default voice. Non blocking
by default; on a computer without Windows speech the text is only printed.

    from speech import Speaker
    speak = Speaker(enabled=not args.no_voice)
    speak("démarrage à 5 radians par seconde")
    speak(number(1.5) + " radians par seconde")   # "1 virgule 5 radians par seconde"
"""
import shutil, subprocess, sys

_PS = ("Add-Type -AssemblyName System.Speech; $s=New-Object System.Speech.Synthesis.SpeechSynthesizer; "
       "try{{$s.SelectVoiceByHints('NotSet','NotSet',0,[Globalization.CultureInfo]'{culture}')}}catch{{}}; "
       "$s.Rate={rate}; $s.Speak('{text}')")


def number(x):
    """a number as a French speaker would say it (decimal comma)"""
    return f"{x:g}".replace(".", " virgule ").replace("-", "moins ")


class Speaker:
    def __init__(self, enabled=True, culture="fr-FR", rate=1, echo=True):
        self.enabled = enabled and sys.platform == "win32" and shutil.which("powershell") is not None
        self.culture, self.rate, self.echo = culture, rate, echo

    def __call__(self, text, wait=False):
        """announce text; wait=True blocks until it has been spoken (before a step that must not start earlier)"""
        if self.echo:
            print(f"[voice] {text}", flush=True)
        if not self.enabled:
            return
        ps = _PS.format(culture=self.culture, rate=int(self.rate), text=str(text).replace("'", "''"))
        p = subprocess.Popen(["powershell", "-NoProfile", "-Command", ps],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if wait:
            p.wait()
