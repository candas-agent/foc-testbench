# Videos of the virtual bench

Scripted takes of the page (../web/index.html) with captions and a voice-over. Drafts so far (2026-12-11): hall
smoothing, and dead-time compensation in voltage mode (simplefoc-work issue on the videos). Principle: one topic per
video, the board as it is (GD32 preset), the numbers said in the video measured in that take.

Steps (from this folder):
1. Voice: `python tts.py lines_hall_dt.json` (kokoro-onnx in a venv; model files kokoro-v1.0.onnx and voices-v1.0.bin
   from the GitHub release model-files-v1.0 of thewh1teagle/kokoro-onnx, folder in KOKORO_DIR) -> out/l<i>.wav,
   out/dur.json.
2. Script: `python make_script.py` -> out/script.json (captions, commands, layout changes, timed on the voice).
3. Take: `node rec.js out/script.json` -> out/video.webm, out/audio.webm, out/sync.json, screenshots. Check the
   LOGTAIL lines (measured values) against what the voice says.
4. `python mux.py out/final.mp4`.

Notes:
- The page's firmware is plain SimpleFOC dev. "fw" in the script serves a local build in place of the hall build,
  e.g. the dead-time compensation (`../build_web.sh <foc-dt> <drivers> sim-hall` -> ../web/simfw_sim-hall.js, copy it
  to out/simfw_sim-hall-dt.js). Say in the video that such a change is proposed, not in SimpleFOC.
- ST (sensor switch) is refused with the motor enabled: send ME0, ST0, ME1.
- Layouts (class on #rec): default (vector + cross-section + graph), b (half-bridge view alone), c (cross-section +
  graph). The half-bridge view keeps reading the model in every layout (else Freeze shows an old period).
- Graph autoscale: use View all or 30 s windows for speeds (a 1 s window magnifies a small ripple).
