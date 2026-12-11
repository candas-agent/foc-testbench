# Final MP4: video + page sound (lowered) + one voice line at the start of each narration step.
#   python mux.py out/final.mp4     (reads out/video.webm, out/audio.webm, out/sync.json, out/starts.json, out/l<i>.wav)
import json, subprocess, sys
sy = json.load(open('out/sync.json')); st = json.load(open('out/starts.json'))
ts = sy['trimStart']; inp = ['-i', 'out/video.webm', '-i', 'out/audio.webm']; f = []
f.append(f"[1:a]adelay={int(sy['audioDelay'] * 1000)}:all=1,volume=0.35[pa]")
for i, s in enumerate(st):
    inp += ['-i', f'out/l{i}.wav']
    f.append(f"[{i + 2}:a]aresample=48000,aformat=channel_layouts=stereo,adelay={int((ts + s) * 1000)}:all=1,volume=1.6[v{i}]")
f.append(''.join(['[pa]'] + [f'[v{i}]' for i in range(len(st))]) + f"amix=inputs={len(st) + 1}:normalize=0[a]")
subprocess.run(['ffmpeg', '-v', 'error', '-y', *inp, '-filter_complex', ';'.join(f), '-map', '0:v', '-map', '[a]',
                '-ss', str(ts - 0.3), '-t', str(sy['dur'] + 0.6), '-c:v', 'libx264', '-crf', '23', '-preset', 'veryfast',
                '-pix_fmt', 'yuv420p', '-c:a', 'aac', '-b:a', '160k', '-movflags', '+faststart', sys.argv[1]], check=True)
