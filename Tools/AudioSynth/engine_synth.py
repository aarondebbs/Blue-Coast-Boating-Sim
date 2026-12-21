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

SR = 44100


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


def starter_sound(cfg, start, dur, N, rng):
    """Electric starter: pinion whine + compression load cycles while cranking."""
    s = np.zeros(N)
    i0, i1 = int(start * SR), int((start + dur) * SR)
    t = np.arange(i1 - i0) / SR
    crank_rpm = 220 if cfg["starter"] == "big" else 300
    comp_hz = crank_rpm / 60.0 * cfg["cyl"] / (2 if cfg["stroke"] == 4 else 1)
    load = 0.5 + 0.5 * np.sin(2 * math.pi * comp_hz * t) ** 8  # compression strokes slow the starter
    whine_hz = (900 if cfg["starter"] == "big" else 1300) * (1 - 0.12 * load)
    whine = np.sin(2 * math.pi * np.cumsum(whine_hz) / SR) * 0.15 + np.sin(2 * math.pi * np.cumsum(whine_hz * 2.02) / SR) * 0.05
    grind = biquad_bandpass(rng.standard_normal(len(t)), 2500, 1.2) * 0.12
    env = np.minimum(t / 0.03, 1) * np.minimum((dur - t) / 0.05, 1)
    s[i0:i1] = (whine * (1.2 - 0.4 * load) + grind + 0.25 * np.sin(2 * math.pi * comp_hz * t) * load) * env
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
    x16 = (np.clip(x, -1, 1) * 32767).astype(np.int16)
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes(x16.tobytes())


if __name__ == "__main__":
    out_dir = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out_dir, exist_ok=True)
    for name in ENGINES:
        write_wav(os.path.join(out_dir, f"{name}_startup.wav"), startup_clip(name))
        print("wrote", name)
