"""Seamless engine loop for the in-game audio component (pitch follows rpm). Usage: python make_loop.py engine_name out.wav"""
import sys, os, numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import marine_audio as m
name, out = sys.argv[1], sys.argv[2]
cfg = m.ENGINES[name]
T, X = 6.0, 1.0                                   # 6 s rendered, last 1 s crossfaded into the start
N = int((T + X) * m.SR)
rpm = np.full(N, cfg["rpm_max"] * 0.42)
ctrl = dict(rpm=rpm, thr=np.full(N, 0.45), exposure=np.full(N, 0.3), speed=np.full(N, 12.0))
s = m.mix_onboard(cfg, ctrl, 11)
n, x = int(T * m.SR), int(X * m.SR)
loop = s[:n].copy()
fade = np.linspace(0, 1, x)[:, None]
loop[:x] = loop[:x] * fade + s[n:n + x] * (1 - fade)
loop = loop / np.abs(loop).max() * 0.9
import scipy.io.wavfile as w
w.write(out, m.SR, (loop * 32767).astype(np.int16))
print("ok", out, loop.shape)
