"""Physically-inspired marine engine sound synthesiser.

Builds sound from the engine's mechanics instead of recordings:
  * every cylinder firing is an exhaust pressure pulse; pulses arrive at the real firing times
    (firing order, V-angle, cross-plane V8 bank pairing -> uneven 'burble')
  * two-strokes fire every revolution; carbureted two-strokes 'four-stroke' at idle (random misfires),
    with reed-valve rattle and expansion-chamber resonance -> the classic aggressive 'ring-ding'
  * four-strokes add valve-train tick at camshaft rate and smoother combustion
  * exhaust routing: through-hub (underwater, muffled + bubbling) vs. idle relief / exposed exhaust (raw, loud)
  * starter motor (pinion whine + compression load cycles), catch, rev flare and settle to idle

This is a synthesis approximation of real engine behaviour, not a recording. The same model runs in the
game (procedural audio) so RPM, load, trim and exhaust depth change the sound continuously.
Usage: python engine_synth.py OUT_DIR
"""
import math
import os
import sys
import wave

import numpy as np

SR = 48000


def biquad_lowpass(x, fc, q=0.707):
    w0 = 2 * math.pi * fc / SR
    alpha = math.sin(w0) / (2 * q)
    b0, b1, b2 = (1 - math.cos(w0)) / 2, 1 - math.cos(w0), (1 - math.cos(w0)) / 2
    a0, a1, a2 = 1 + alpha, -2 * math.cos(w0), 1 - alpha
    return _biquad(x, b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0)


def biquad_bandpass(x, fc, q):
    w0 = 2 * math.pi * fc / SR
    alpha = math.sin(w0) / (2 * q)
    b0, b1, b2 = alpha, 0.0, -alpha
    a0, a1, a2 = 1 + alpha, -2 * math.cos(w0), 1 - alpha
    return _biquad(x, b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0)


def _biquad(x, b0, b1, b2, a1, a2):
    try:
        from scipy.signal import lfilter
        return lfilter([b0, b1, b2], [1, a1, a2], x)
    except ImportError:
        y = np.zeros_like(x)
        x1 = x2 = y1 = y2 = 0.0
        for i, v in enumerate(x):
            o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
            x2, x1, y2, y1 = x1, v, y1, o
            y[i] = o
        return y


ENGINES = {
    # name: cylinders, stroke, layout, displacement L, idle rpm, carb two-stroke?, exhaust resonance Hz, description
    "classic_2s_I3_25hp":   dict(cyl=3, stroke=2, layout="I3", disp=0.5, idle=850, carb=True, res=420, flare=3200, starter="small",
                                 desc="Classic carbureted 25 hp two-stroke triple: buzzy, smoky, rattly idle."),
    "classic_2s_V4_140hp":  dict(cyl=4, stroke=2, layout="V4", disp=2.6, idle=750, carb=True, res=260, flare=2600, starter="big",
                                 desc="Classic carbureted V4 two-stroke: lumpy, loud, 'ring-ding' idle."),
    "classic_2s_V6_200hp":  dict(cyl=6, stroke=2, layout="V6", disp=3.4, idle=700, carb=True, res=210, flare=2400, starter="big",
                                 desc="Classic carbureted V6 'looper' two-stroke: aggressive, raspy, very loud."),
    "di_2s_V6_250hp":       dict(cyl=6, stroke=2, layout="V6", disp=3.4, idle=650, carb=False, res=230, flare=1800, starter="big",
                                 desc="Direct-injection V6 two-stroke: crisp, cleaner idle, raspy on throttle."),
    "4s_I3_25hp":           dict(cyl=3, stroke=4, layout="I3", disp=0.5, idle=900, carb=False, res=520, flare=1600, starter="small",
                                 desc="Modern 25 hp four-stroke triple: quiet, sewing-machine idle."),
    "4s_I4_115hp":          dict(cyl=4, stroke=4, layout="I4", disp=2.1, idle=650, carb=False, res=330, flare=1300, starter="big",
                                 desc="Four-stroke inline-four 115 hp: smooth, quiet, slight valve tick."),
    "4s_V6_225hp":          dict(cyl=6, stroke=4, layout="V6", disp=4.2, idle=600, carb=False, res=230, flare=1200, starter="big",
                                 desc="Four-stroke V6 225 hp: smooth, low hum."),
    "4s_V8_350hp":          dict(cyl=8, stroke=4, layout="V8", disp=5.6, idle=600, carb=False, res=180, flare=1300, starter="big",
                                 desc="Four-stroke V8 350 hp: deep cross-plane burble."),
    "4s_V8_450hp_sc":       dict(cyl=8, stroke=4, layout="V8", disp=4.6, idle=700, carb=False, res=200, flare=1500, starter="big", supercharged=True,
                                 desc="Supercharged four-stroke V8 450 hp: burble plus supercharger whine."),
    "4s_V12_600hp":         dict(cyl=12, stroke=4, layout="V12", disp=7.6, idle=600, carb=False, res=170, flare=1100, starter="big",
                                 desc="Four-stroke V12 600 hp: dense, smooth, deep."),
}


def firing_offsets(cfg):
    """Crank-angle (0..1 of a cycle) at which each cylinder fires."""
    n = cfg["cyl"]
    if cfg["layout"] == "V8" and cfg["stroke"] == 4:
        # cross-plane V8: even overall, but each bank fires unevenly -> pulses from one bank bunch up (burble)
        order = [1, 8, 4, 3, 6, 5, 7, 2]
        bank = {1: 0, 3: 0, 5: 0, 7: 0, 2: 1, 4: 1, 6: 1, 8: 1}
        return [(i / n, bank[c]) for i, c in enumerate(order)]
    if cfg["layout"] == "V4" and cfg["stroke"] == 2:
        return [(0.0, 0), (0.25, 1), (0.5, 0), (0.75, 1)]
    return [(i / n, i % 2) for i in range(n)]


def render_engine(cfg, rpm_curve, load_curve, exhaust_wet_curve, seed=1):
    """rpm_curve/load_curve/exhaust_wet_curve: arrays per sample. Returns mono float array."""
    rng = np.random.default_rng(seed)
    N = len(rpm_curve)
    out = np.zeros(N)
    cycle_revs = 2 if cfg["stroke"] == 4 else 1
    offs = firing_offsets(cfg)
    # integrate crank angle (in cycles)
    cyc = np.cumsum(rpm_curve / 60.0 / SR / cycle_revs)
    pulse_len = int(0.012 * SR)
    t = np.arange(pulse_len) / SR
    res = cfg["res"]
    disp_gain = 0.6 + 0.25 * math.log1p(cfg["disp"])
    for (off, bank) in offs:
        phase = (cyc - off) % 1.0
        fires = np.nonzero((phase[1:] < phase[:-1]) & (rpm_curve[1:] > 60))[0] + 1
        for idx in fires:
            rpm = rpm_curve[idx]
            load = load_curve[idx]
            amp = (0.35 + 0.65 * load) * disp_gain * (0.9 + 0.2 * rng.random())
            if cfg["stroke"] == 2 and cfg.get("carb"):
                # carbureted two-stroke at idle: misfires, uneven charge ('four-stroking')
                if rpm < 1400 and rng.random() < 0.28 * (1 - load):
                    continue
                amp *= 0.7 + 0.6 * rng.random()
            if cfg["layout"] == "V8" and cfg["stroke"] == 4:
                amp *= 1.15 if bank == 0 else 0.9
            decay = 0.0025 + 0.004 * (1.0 if cfg["stroke"] == 4 else 0.6)
            f_res = res * (1 + 0.3 * load) * (0.95 + 0.1 * rng.random())
            pulse = np.exp(-t / decay) * (np.sin(2 * math.pi * f_res * t) + 0.5 * np.sin(2 * math.pi * f_res * 2.7 * t + 1.3))
            pulse += 0.6 * rng.standard_normal(pulse_len) * np.exp(-t / (decay * 0.6))  # combustion noise
            end = min(idx + pulse_len, N)
            out[idx:end] += amp * pulse[: end - idx]
    # low body: firing-frequency fundamental for weight
    fire_hz = rpm_curve / 60.0 * len(offs) / cycle_revs
    body = np.sin(2 * math.pi * np.cumsum(fire_hz) / SR) * 0.25 * disp_gain * (rpm_curve > 60)
    out += body * (0.4 + 0.6 * load_curve)
    # mechanical layer
    mech = rng.standard_normal(N) * 0.02
    if cfg["stroke"] == 4:
        # valve-train tick at camshaft rate x cylinders
        cam = (np.cumsum(rpm_curve / 120.0 / SR) * cfg["cyl"]) % 1.0
        ticks = np.nonzero(cam[1:] < cam[:-1])[0] + 1
        tick = np.exp(-np.arange(200) / 20.0) * rng.standard_normal(200)
        for i in ticks:
            e = min(i + 200, N)
            mech[i:e] += 0.05 * tick[: e - i]
        mech = biquad_bandpass(mech, 3500, 1.5)
    else:
        # reed valves and piston slap: brighter rattle
        mech = biquad_bandpass(rng.standard_normal(N) * (0.05 + 0.08 * (rpm_curve < 1500)) * (rpm_curve > 60), 2200, 0.9)
    out += mech
    if cfg.get("supercharged"):
        sc_hz = rpm_curve / 60.0 * 2.4 * 12
        out += 0.04 * np.sin(2 * math.pi * np.cumsum(sc_hz) / SR) * (0.2 + load_curve)
    # exhaust path: underwater through-hub = muffled + bubbles; exposed/relief = raw
    wet = exhaust_wet_curve
    muffled = biquad_lowpass(out, 380, 0.9)
    bubbles = biquad_bandpass(rng.standard_normal(N), 160, 2.0) * 0.18 * (rpm_curve > 60)
    raw = out
    if cfg["stroke"] == 2:
        raw = np.tanh(raw * 1.6)  # harsh expansion-chamber bark
        raw += 0.3 * biquad_bandpass(raw, res * 1.5, 3.0)
    mixed = wet * (muffled * 1.6 + bubbles) + (1 - wet) * raw
    # idle relief (above water exhaust at idle) keeps some rawness
    relief = 0.35 * biquad_lowpass(raw, 1800) * (rpm_curve < 1800) * wet
    return mixed + relief


def _modal(x, modes):
    """Excite a bank of resonant modes (freq Hz, Q, gain) - metal parts ringing."""
    y = np.zeros_like(x)
    for f, q, g in modes:
        if f < SR / 2 * 0.95:
            y += g * biquad_bandpass(x, f, q)
    return y


def starter_sound(cfg, start, dur, N, rng):
    """Electric starter cranking, modelled mechanically:
    * crank speed is not constant: each compression stroke brakes the crank, it then accelerates again
      -> the characteristic 'rr-rr-rr' rhythm (faster and lighter on small engines)
    * pinion -> flywheel ring gear mesh: tooth frequency = crank rev/s x ring teeth, rich harmonics + jitter
    * DC motor: armature spins ring/pinion ratio faster; commutator buzz and brush noise, current-modulated
    * Bendix engagement clunk at start, disengage clank at catch, everything rings through block/cowl modes
    """
    s = np.zeros(N)
    i0, i1 = int(start * SR), min(int((start + dur) * SR), N)
    n = i1 - i0
    t = np.arange(n) / SR
    big = cfg["starter"] == "big"
    teeth, pinion = (141, 11) if big else (104, 9)
    comp_per_rev = cfg["cyl"] / (2 if cfg["stroke"] == 4 else 1)
    base_rpm = (230 if big else 320) * (1 + 0.1 * np.minimum(t / 0.6, 1))      # spins up a little as oil films form
    # integrate crank angle with compression braking (speed dips sharply near each TDC)
    ang = np.zeros(n)
    rpm = np.zeros(n)
    a = 0.0
    depth = 0.55 if cfg["disp"] / cfg["cyl"] > 0.4 else 0.4
    jit = 1 + 0.03 * biquad_lowpass(rng.standard_normal(n), 8)
    for k in range(n):
        ph = (a * comp_per_rev) % 1.0
        dip = depth * math.exp(-((ph - 0.92) / 0.07) ** 2) - 0.18 * math.exp(-((ph - 0.12) / 0.1) ** 2)
        r = base_rpm[k] * (1 - dip) * jit[k]
        rpm[k] = r
        a += r / 60.0 / SR
        ang[k] = a
    load = np.clip(1 - rpm / base_rpm, 0, 1)            # high when braking on compression
    # ring-gear mesh: tooth-pass phase, shaped pulse train (not a sine) with harmonics
    tooth_phase = (ang * teeth) % 1.0
    mesh = (np.exp(-tooth_phase / 0.08) - 0.25) * (0.6 + 0.8 * load)
    mesh += 0.3 * rng.standard_normal(n) * np.exp(-tooth_phase / 0.04)   # tooth impact noise
    mesh = _modal(mesh, [(1150, 6, 0.6), (2350, 8, 0.5), (3900, 10, 0.35), (5600, 12, 0.25), (780, 4, 0.4)]) + 0.25 * mesh
    # armature: ratio faster; commutator segments buzz; brush noise follows current
    arm_rev = ang * teeth / pinion
    comm = (arm_rev * 24) % 1.0
    commutator = (np.abs(comm - 0.5) * 2 - 0.5) * 0.25 * (0.5 + load)
    brush = biquad_bandpass(rng.standard_normal(n), 5200, 0.8) * (0.12 + 0.2 * load)
    hum = 0.08 * ((arm_rev % 1.0) - 0.5) * (1 + load)
    motor = commutator + brush + biquad_lowpass(hum, 1200)
    # compression chuff (air through the carb/intake) and crank 'thump'
    chuff = biquad_bandpass(rng.standard_normal(n), 900, 0.7) * load ** 2 * 0.35
    thump = biquad_lowpass(load - load.mean(), 120) * 0.8
    sig = mesh * 0.55 + motor * 0.6 + chuff + thump
    # Bendix engage clunk
    clunk_n = int(0.12 * SR)
    imp = np.zeros(n)
    imp[0] = 1.0
    imp[int(0.004 * SR)] = 0.5
    clunk = _modal(imp, [(420, 12, 5.0), (1250, 25, 4.0), (2780, 35, 3.0), (4400, 40, 2.0), (7300, 50, 1.2)])
    sig[:clunk_n] += clunk[:clunk_n] * 1.0
    env = np.minimum(t / 0.015, 1) * np.minimum((n - 1 - np.arange(n)) / (0.02 * SR), 1)
    s[i0:i1] = sig * env
    # disengage clank as the engine catches
    if i1 + int(0.15 * SR) < N:
        imp2 = np.zeros(int(0.15 * SR))
        imp2[0] = 0.7
        s[i1:i1 + len(imp2)] += _modal(imp2, [(1600, 30, 3.0), (3400, 40, 2.0), (6100, 50, 1.0)])
    # body: cowling/block resonances colour everything
    s = 0.7 * s + 0.3 * _modal(s, [(240, 3, 1.0), (610, 4, 0.8), (1450, 5, 0.6)])
    return s


def startup_clip(name, seconds=9.0, seed=3):
    cfg = ENGINES[name]
    rng = np.random.default_rng(seed)
    N = int(seconds * SR)
    tt = np.arange(N) / SR
    crank = 1.1 if cfg["stroke"] == 4 else 1.4
    catch = crank + 0.15
    idle, flare = cfg["idle"], cfg["flare"]
    rpm = np.zeros(N)
    # catch -> flare -> settle; carbureted two-strokes hunt around idle
    m = tt >= crank
    u = tt[m] - crank
    rpm[m] = idle + (flare - idle) * np.exp(-((u - 0.45) / 0.35) ** 2) + (flare - idle) * 0.5 * np.exp(-u / 1.2) * (u > 0.45)
    if cfg.get("carb"):
        rpm[m] += 90 * np.sin(2 * math.pi * 0.9 * u) + 60 * np.sin(2 * math.pi * 2.3 * u + 1)
    rpm[(tt >= crank) & (tt < catch)] = 300
    load = np.clip((rpm - idle) / max(flare - idle, 1), 0, 1) * 0.6 + 0.08
    wet = np.full(N, 0.85)  # hub exhaust underwater, idle relief above
    eng = render_engine(cfg, rpm, load, wet, seed)
    eng *= np.clip((tt - crank) / 0.05, 0, 1)
    st = starter_sound(cfg, 0.15, crank - 0.1, N, rng)
    # water lapping + cooling 'tell-tale' pee stream
    water = biquad_lowpass(rng.standard_normal(N), 600) * 0.03
    telltale = biquad_bandpass(rng.standard_normal(N), 1800, 1.0) * 0.02 * (tt > catch + 0.8)
    mix = eng + st + water + telltale
    mix /= max(np.max(np.abs(mix)), 1e-6) * 1.12
    return mix


def write_wav(path, x):
    """32-bit IEEE float WAV (all synthesis runs in 64-bit float)."""
    import struct
    data = np.asarray(x, dtype="<f4").tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + 14 + 12 + len(data)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHHH", 18, 3, 1, SR, SR * 4, 4, 32, 0))
        f.write(b"fact" + struct.pack("<II", 4, len(x)))
        f.write(b"data" + struct.pack("<I", len(data)) + data)


if __name__ == "__main__":
    out_dir = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out_dir, exist_ok=True)
    for name in ENGINES:
        write_wav(os.path.join(out_dir, f"{name}_startup.wav"), startup_clip(name))
        print("wrote", name)
