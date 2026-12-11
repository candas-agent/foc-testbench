# Voice-over with Kokoro (kokoro-onnx, voice am_michael): one wav per line of the JSON list, sentence by sentence.
#   python tts.py lines.json  ->  out/l<i>.wav, out/dur.json
import json, re, sys, os, numpy as np, soundfile as sf
from kokoro_onnx import Kokoro
os.makedirs('out', exist_ok=True)
k = Kokoro(os.environ.get('KOKORO_DIR', '.') + '/kokoro-v1.0.onnx', os.environ.get('KOKORO_DIR', '.') + '/voices-v1.0.bin'); d = []
for i, t in enumerate(json.load(open(sys.argv[1]))):
    parts = []
    for sen in re.split(r'(?<=[.:])\s+', t):
        s, sr = k.create(sen, voice='am_michael', speed=1.0, lang='en-us'); parts += [s, np.zeros(int(0.2 * sr), s.dtype)]
    a = np.concatenate(parts[:-1]); sf.write(f'out/l{i}.wav', a, sr); d.append(len(a) / sr)
json.dump(d, open('out/dur.json', 'w')); print(d)
