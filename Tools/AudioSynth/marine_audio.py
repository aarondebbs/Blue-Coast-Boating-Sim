"""Marine engine audio, physically modelled (v2).

Signal chain per engine (all 64-bit float, 48 kHz, stereo output):
  combustion  : every cylinder's exhaust-valve blowdown is an asymmetric pressure pulse (fast rise, rpm/load
                dependent decay) with turbulent noise riding on it, cycle-to-cycle variation, misfires on carb 2-strokes
  exhaust     : pulses travel through header + midsection pipes (waveguide combs with lossy reflections), then
                either the underwater through-hub path (muffled, bubbling) or the open air path (idle relief /
                exhaust lifted out of the water: raw honk) - blended continuously by 'exhaust_exposure'
  intake      : throttle-body / carb roar modulated by intake events, rises with throttle
  mechanical  : valve train tick (4-stroke), piston/reed rattle (2-stroke), gearcase whine (pinion x crown mesh),
                water-pump impeller, alternator whine, supercharger whine
  boat/water  : hull slap, spray hiss, wind, prop ventilation fizz
  listener    : on-board (helm) mix, or external fly-by with distance, Doppler (variable delay), air absorption
                and the water-surface reflection (image source), panned in stereo
  starter     : solenoid click, Bendix pinion spin-up, ring-gear crank with compression rhythm, first fires, catch

This is synthesis from engine mechanics, not recordings. The game version uses the same parameters so it can also
crossfade recorded RPM/load samples if real recordings are added later (recommended for 1:1 realism).
"""
import math
import os
import struct
import sys

import numpy as np
from scipy.signal import butter, lfilter, sosfilt

SR = 48000
RNG = np.random.default_rng


# ------------------------------------------------------------------ dsp helpers
def bp(x, f, q):
    f = min(f, SR * 0.45)
    w0 = 2 * math.pi * f / SR
    al = math.sin(w0) / (2 * q)
    return lfilter([al, 0, -al], [1 + al, -2 * math.cos(w0), 1 - al], x)


def lp(x, f, order=2):
    return sosfilt(butter(order, min(f, SR * 0.45) / (SR / 2), output="sos"), x)


def hp(x, f, order=2):
    return sosfilt(butter(order, f / (SR / 2), btype="high", output="sos"), x)


def comb(x, delay_s, g):
    d = max(1, int(delay_s * SR))
    a = np.zeros(d + 1)
    a[0], a[d] = 1.0, -g
    return lfilter([1.0], a, x)


def modal(x, modes):
    return sum(g * bp(x, f, q) for f, q, g in modes)


def smooth(x, f=20):
    return lp(x, f, 1)


def write_wav(path, x):
    """32-bit float WAV, mono or stereo (x: (N,) or (N,2))."""
    x = np.asarray(x, dtype="<f4")
    ch = 1 if x.ndim == 1 else x.shape[1]
    data = x.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 4 + 26 + 12 + 8 + len(data)) + b"WAVE")
        f.write(b"fmt " + struct.pack("<IHHIIHHH", 18, 3, ch, SR, SR * 4 * ch, 4 * ch, 32, 0))
        f.write(b"fact" + struct.pack("<II", 4, x.shape[0]))
        f.write(b"data" + struct.pack("<I", len(data)) + data)


# ------------------------------------------------------------------ engines
ENGINES = {
    "2s_I1_4_carb": dict(stroke=2, cyl=1, layout="I1", disp=0.10, idle=1100, rpm_max=5500, gear=2.15, gt=(10, 21),
                         pipes=(0.18, 0.3), carb=True, name="Riptide 4 single-cylinder two-stroke (pull-start class)"),
    "4s_I2_9.9": dict(stroke=4, cyl=2, layout="I2", disp=0.21, idle=1000, rpm_max=6000, gear=2.08, gt=(13, 27),
                      pipes=(0.25, 0.4), tick=1.3, name="Kaizen 9.9 four-stroke twin"),
    "2s_I2_15_carb": dict(stroke=2, cyl=2, layout="I2", disp=0.25, idle=950, rpm_max=5500, gear=2.08, gt=(13, 27),
                          pipes=(0.25, 0.42), carb=True, name="Riptide 15 two-stroke twin"),
    # stroke, cyl, layout, disp L, idle, max rpm, gear ratio, pinion/crown teeth, exhaust pipe lengths (m), character
    "4s_I4_115": dict(stroke=4, cyl=4, layout="I4", disp=2.1, idle=700, rpm_max=6000, gear=2.07, gt=(14, 29),
                      pipes=(0.55, 0.95), tick=1.0, name="Kaizen 115 four-stroke inline-4"),
    "4s_I3_25": dict(stroke=4, cyl=3, layout="I3", disp=0.5, idle=900, rpm_max=6000, gear=2.08, gt=(12, 25),
                     pipes=(0.35, 0.55), tick=1.2, name="Tidewell 25 four-stroke triple"),
    "4s_V6_225": dict(stroke=4, cyl=6, layout="V6", disp=4.2, idle=650, rpm_max=6000, gear=1.75, gt=(16, 28),
                      pipes=(0.5, 1.05), tick=0.6, name="Kaizen 225 four-stroke V6"),
    "4s_V8_350": dict(stroke=4, cyl=8, layout="V8", disp=5.6, idle=600, rpm_max=6000, gear=1.75, gt=(16, 28),
                      pipes=(0.6, 1.1), tick=0.4, name="Tidewell 350 four-stroke V8"),
    "4s_V8_450_sc": dict(stroke=4, cyl=8, layout="V8", disp=4.6, idle=700, rpm_max=6400, gear=1.75, gt=(16, 28),
                         pipes=(0.55, 1.1), tick=0.4, sc=True, name="Apex 450 supercharged V8"),
    "4s_V12_600": dict(stroke=4, cyl=12, layout="V12", disp=7.6, idle=600, rpm_max=6000, gear=1.75, gt=(16, 28),
                       pipes=(0.6, 1.2), tick=0.3, name="Tidewell 600 four-stroke V12"),
    # sterndrives / inboards (marinised automotive V6/V8s)
    "sd_V6_4.3": dict(stroke=4, cyl=6, layout="V6", disp=4.3, idle=650, rpm_max=4800, gear=1.81, gt=(18, 32),
                      pipes=(0.9, 1.7), tick=0.5, cam=0.1, exhaust="thru_prop", name="Tidewell 4.3 V6 sterndrive"),
    "sd_V8_350": dict(stroke=4, cyl=8, layout="V8", disp=5.7, idle=600, rpm_max=5000, gear=1.62, gt=(19, 31),
                      pipes=(0.9, 1.8), tick=0.4, cam=0.25, exhaust="open", name="Tidewell 350 V8 sterndrive (thru-transom)"),
    "sd_V8_502_racing": dict(stroke=4, cyl=8, layout="V8", disp=8.2, idle=850, rpm_max=5600, gear=1.5, gt=(20, 30),
                             pipes=(0.85, 1.6), tick=0.5, cam=1.0, exhaust="headers",
                             name="Apex 502 Racing big-block, big cam, open headers"),
    "ib_V8_vdrive_cam": dict(stroke=4, cyl=8, layout="V8", disp=6.2, idle=750, rpm_max=5800, gear=1.25, gt=(20, 25),
                             pipes=(0.8, 1.5), tick=0.4, cam=0.6, exhaust="open", name="Tidewell 6.2 V-drive inboard, cammed"),
    "sd_V8_1350_tt": dict(stroke=4, cyl=8, layout="V8", disp=9.0, idle=900, rpm_max=6500, gear=1.36, gt=(20, 27),
                          pipes=(0.7, 1.5), tick=0.4, cam=0.7, turbo=True, exhaust="open",
                          name="Apex 1350 twin-turbo racing V8 sterndrive"),
    "2s_V6_200_carb": dict(stroke=2, cyl=6, layout="V6", disp=3.0, idle=750, rpm_max=5800, gear=1.86, gt=(14, 26),
                           pipes=(0.42, 0.8), carb=True, name="Riptide 200 classic carbureted V6 two-stroke"),
    "2s_V4_140_carb": dict(stroke=2, cyl=4, layout="V4", disp=2.6, idle=750, rpm_max=5500, gear=2.0, gt=(13, 26),
                           pipes=(0.45, 0.8), carb=True, name="Riptide 140 classic carbureted V4 two-stroke"),
    "2s_I3_25_carb": dict(stroke=2, cyl=3, layout="I3", disp=0.5, idle=850, rpm_max=5800, gear=2.15, gt=(13, 28),
                          pipes=(0.3, 0.5), carb=True, name="Riptide 25 classic carbureted triple two-stroke"),
    "2s_V6_250_di": dict(stroke=2, cyl=6, layout="V6", disp=3.4, idle=650, rpm_max=5800, gear=1.86, gt=(14, 26),
                         pipes=(0.42, 0.85), name="Apex 250 direct-injection V6 two-stroke"),
}


def firing_angles(cfg):
    """(cycle fraction, bank) of every firing within one engine cycle."""
    n = cfg["cyl"]
    if cfg["layout"] == "V8":  # cross-plane: per-bank firing is uneven -> burble
        order = [1, 8, 4, 3, 6, 5, 7, 2]
        return [(i / n, 0 if c in (1, 3, 5, 7) else 1) for i, c in enumerate(order)]
    if cfg["layout"] == "V6" and cfg["stroke"] == 4:
        return [(i / n, i % 2) for i in range(n)]
    return [(i / n, i % 2 if cfg["layout"].startswith("V") else 0) for i in range(n)]


def render(cfg, rpm, thr, exposure, speed=None, vent=None, trim_pump=None, seed=0):
    """Per-sample control arrays -> (exhaust_air, exhaust_water, mech, intake, boat) stems (mono).
    rpm: crank rpm; thr: throttle 0..1; exposure: 0 exhaust fully underwater .. 1 fully in air;
    speed m/s; vent: prop ventilation 0..1; trim_pump: 0/1 when trim motor runs."""
    rng = RNG(seed)
    N = len(rpm)
    speed = np.zeros(N) if speed is None else speed
    vent = np.zeros(N) if vent is None else vent
    two = cfg["stroke"] == 2
    revs_per_cycle = 1 if two else 2
    cyc = np.cumsum(rpm / 60.0 / SR / revs_per_cycle)
    fires = []
    for ci, (off, bank) in enumerate(firing_angles(cfg)):
        ph = (cyc - off) % 1.0
        idx = np.nonzero(ph[1:] < ph[:-1])[0] + 1
        fires += [(i, bank, ci) for i in idx if rpm[i] > 80]
    fires.sort()
    # --- combustion pulses
    pulse_bank = [np.zeros(N), np.zeros(N)]
    turb = np.zeros(N)
    per_cyl = cfg["disp"] / cfg["cyl"]
    gain = 0.5 + 0.6 * per_cyl ** 0.5
    L = int(0.03 * SR)
    t = np.arange(L) / SR
    cam = cfg.get("cam", 0.0)
    cyl_bias = rng.normal(0, 0.35, cfg["cyl"])          # big-overlap cams: some cylinders fire weaker at idle
    for i, bank, ci in fires:
        r, th = rpm[i], thr[i]
        load = min(1.0, 0.12 + th * (0.6 + 0.4 * min(r / cfg["rpm_max"], 1)))
        if two and cfg.get("carb") and r < 1500 and rng.random() < 0.3 * (1 - th):
            continue  # 'four-stroking': rich idle skips firings
        var = 1 + (0.12 if cfg.get("carb") else 0.05) * rng.standard_normal() * (1.5 if r < 1200 else 1)
        if cam:
            lope = cam * np.clip((2200 - r) / 1500, 0, 1)
            if rng.random() < 0.07 * lope:
                continue                                 # charge diluted by overlap: near-misfire
            var *= float(np.clip(1 + lope * (cyl_bias[ci] + 0.45 * rng.standard_normal()), 0.3, 1.6))
            var *= 1 + 0.35 * cam * np.clip((r - 2500) / 3000, 0, 1)   # cam comes 'on' up top: harder hits
        amp = gain * (0.25 + load) * var
        rise = 0.0004
        decay = (0.006 if not two else 0.0035) * (1200 / max(r, 600)) ** 0.5 * (0.7 + 0.5 * load)
        p = (1 - np.exp(-t / rise)) * np.exp(-t / decay) - 0.25 * np.exp(-t / (decay * 3)) * (t > decay)
        tb = rng.standard_normal(L) * np.exp(-t / (decay * 0.8))
        e = min(i + L, N)
        pulse_bank[bank][i:e] += amp * p[: e - i]
        turb[i:e] += amp * (0.35 + 0.5 * load) * tb[: e - i]
    if two:
        dthr = np.diff(thr, prepend=thr[0])
        closing = smooth((dthr < -1e-6).astype(float), 2) * 60
        pop_rate = np.clip(closing, 0, 1) * np.clip((rpm - 1500) / 3000, 0, 1) * 25 + (thr < 0.05) * np.clip((rpm - 1800) / 2500, 0, 1) * 12
        pops = np.nonzero(rng.random(N) < pop_rate / SR)[0]
        pl = np.arange(int(0.02 * SR)) / SR
        for i in pops:
            e = min(i + len(pl), N)
            pulse_bank[0][i:e] += rng.uniform(1.0, 2.5) * gain * (np.exp(-pl / 0.003) * rng.standard_normal(len(pl)))[: e - i]
    # --- exhaust waveguide: header (per bank) -> collector -> midsection
    c = 520.0  # m/s in hot exhaust gas
    h1, h2 = cfg["pipes"]
    banks = [comb(pb, 2 * h1 / c, 0.55) for pb in pulse_bank]   # no lowpass: keep the sharp pulse edges (rasp)
    if cfg["layout"] == "V8":
        banks[1] = banks[1] * 0.92
    coll = banks[0] + banks[1] + hp(turb, 300) * 0.45
    mid = comb(coll, 2 * h2 / c, 0.5) + 0.4 * comb(coll, 2 * (h1 + h2) / c, 0.35)
    if two:  # expansion-chamber / tuned pipe resonance + harsh blowdown
        mid = mid + 0.6 * bp(mid, 2 * 520 / (4 * h2) * 1.0, 2.0)
    # air path (raw): radiates straight out, slight saturation at high load
    if two:
        # asymmetric hard saturation (even + odd harmonics) = the raspy two-stroke 'brap'
        air = np.tanh(mid * 2.2 + 0.35) - math.tanh(0.35)
        air = air + 0.45 * hp(air, 1200) + 0.3 * bp(air, 2800, 1.5)
    else:
        air = np.tanh(mid * 1.5 + 0.15) - math.tanh(0.15)          # rasp: asymmetric saturation
        air = air + 0.35 * hp(air, 1500) + 0.2 * bp(air, 3200, 1.2)
    # water path (through-hub): cavity lowpass + bubbles whose rate follows exhaust flow
    flow = smooth(np.abs(mid), 30)
    water = lp(mid, 4000, 1) * 1.1 + 0.4 * bp(mid, 1200, 0.8)   # gentle: through-hub but not muffled
    bub = np.zeros(N)
    nb = int(N / SR * 400)
    pos = rng.integers(0, N - 2000, nb)
    bl = np.arange(1500) / SR
    for p0 in pos:
        if rng.random() < flow[p0] / (flow.max() + 1e-9) * 1.6:
            f0 = rng.uniform(90, 600)
            bub[p0:p0 + 1500] += np.sin(2 * math.pi * f0 * bl * (1 + 4 * bl)) * np.exp(-bl / 0.006) * rng.uniform(0.3, 1)
    water = water + bub * 0.12 * (0.3 + flow / (flow.max() + 1e-9))
    # --- intake roar
    intake_ev = sum(pulse_bank)
    intake = bp(rng.standard_normal(N), 700, 0.8) * smooth(np.abs(intake_ev), 60) * (0.2 + 1.2 * thr)
    intake = intake + 0.3 * bp(intake_ev, 180 + 0.03 * rpm.mean(), 1.5) * thr
    # --- mechanical
    mech = np.zeros(N)
    if not two:
        cam = (np.cumsum(rpm / 120.0 / SR) * cfg["cyl"] * 2) % 1.0
        ticks = np.nonzero(cam[1:] < cam[:-1])[0] + 1
        tl = np.arange(300)
        for i in ticks:
            e = min(i + 300, N)
            mech[i:e] += cfg["tick"] * 0.05 * rng.standard_normal(300)[: e - i] * np.exp(-tl[: e - i] / 25)
        mech = modal(mech, [(3200, 6, 1), (5200, 8, 0.7), (7800, 10, 0.4)])
    else:
        mech = modal(rng.standard_normal(N) * smooth(np.abs(sum(pulse_bank)), 100) * 0.4,
                     [(1900, 4, 1.0), (2900, 5, 0.7), (4300, 6, 0.4)])  # reed & piston rattle
    prop_rpm = rpm / cfg["gear"]
    gm = prop_rpm / 60.0 * cfg["gt"][1]  # gear mesh frequency
    gph = 2 * math.pi * np.cumsum(gm) / SR
    gear = (np.sin(gph) + 0.4 * np.sin(2 * gph + 0.7) + 0.2 * np.sin(3 * gph)) * (0.004 + 0.02 * thr) * (rpm > 100)
    pump = bp(rng.standard_normal(N), 1100, 3) * 0.015 * (rpm / 3000) * (rpm > 100)
    alt = np.sin(2 * math.pi * np.cumsum(rpm / 60 * 2.5 * 12) / SR) * 0.003 * (rpm > 100)
    mech = mech + gear + pump + alt
    if cfg.get("turbo"):
        spool = lp(np.clip(thr * np.clip((rpm - 1500) / (cfg["rpm_max"] - 1500), 0, 1), 0, 1), 0.7, 1)
        spool = np.clip(spool, 0, 1)
        wf = 2500 + 14000 * spool
        tph = 2 * math.pi * np.cumsum(wf) / SR
        mech += (np.sin(tph) + 0.3 * np.sin(2 * tph)) * 0.05 * spool ** 1.5 + bp(rng.standard_normal(N), 5000, 1.5) * 0.04 * spool
        dthr = np.diff(thr, prepend=thr[0])
        for i in np.nonzero((dthr < -0.002) & (spool > 0.4))[0][::4000]:
            n = int(0.6 * SR)
            e = min(i + n, N)
            tl = np.arange(e - i) / SR
            mech[i:e] += hp(rng.standard_normal(e - i), 1800)[: e - i] * np.exp(-tl / 0.18) * 0.35 * spool[i] * np.minimum(tl / 0.01, 1)
    if cfg.get("sc"):
        sc = rpm / 60 * 2.4 * 3 * 4
        ph = 2 * math.pi * np.cumsum(sc) / SR
        boost = (0.25 + thr) * np.clip(rpm / cfg['rpm_max'], 0.1, 1) ** 1.5
        mech += (np.sin(ph) + 0.35 * np.sin(2 * ph) + 0.15 * np.sin(3 * ph + 1)) * 0.12 * boost + bp(rng.standard_normal(N), 7000, 3) * 0.02 * boost
    # --- boat / water
    v = speed
    wind = bp(rng.standard_normal(N), 300, 0.5) * (v / 25) ** 2 * 0.035
    spray = hp(rng.standard_normal(N), 2500) * (v / 25) ** 1.5 * 0.004 * (0.6 + 0.4 * smooth(rng.random(N), 3))
    slap = np.zeros(N)
    for i in np.nonzero(rng.random(N) < (v / 20) * 2.5 / SR)[0]:
        e = min(i + 4000, N)
        slap[i:e] += rng.uniform(0.2, 0.7) * np.exp(-np.arange(e - i) / 600) * rng.standard_normal(e - i)
    slap = lp(slap, 350) * 0.9
    fizz = hp(rng.standard_normal(N), 3000) * vent * 0.03 + bp(rng.standard_normal(N), 250, 1) * vent * 0.1
    boat = wind + spray + slap + fizz
    if trim_pump is not None:
        mot = np.sin(2 * math.pi * 23 * 9 * np.arange(N) / SR) * 0.6 + bp(rng.standard_normal(N), 1800, 2) * 0.8
        hyd = bp(rng.standard_normal(N), 420, 5) * 1.5
        boat = boat + 0.05 * smooth(trim_pump, 15) * (mot + hyd)
    return air, water, mech, intake, boat, flow


def drivetrain(cfg, ctrl, seed=0):
    """Gearcase events: dog-clutch clunk into gear, mistimed-shift grind (dogs ratcheting), reverse churn."""
    rng = RNG(seed + 77)
    N = len(ctrl["rpm"])
    out = np.zeros(N)
    big = cfg["disp"] > 1.0
    for t0, kind in ctrl.get("shifts", []):
        i = int(t0 * SR)
        if kind in ("fwd", "rev"):
            imp = np.zeros(int(0.35 * SR))
            imp[0], imp[60] = 1.0, 0.6
            modes = [(95 if big else 160, 4, 4.0), (240, 6, 3.0), (610, 10, 2.0), (1450, 18, 1.2), (3100, 25, 0.6)]
            k = modal(imp, modes) * (1.0 if big else 0.6)
            k = k + 0.2 * bp(rng.standard_normal(len(imp)), 900, 1) * np.exp(-np.arange(len(imp)) / (0.02 * SR))
            out[i:i + len(k)] += (k / np.abs(k).max())[: N - i] * 1.0
        elif kind == "neutral":
            imp = np.zeros(int(0.15 * SR))
            imp[0] = 0.5
            k = modal(imp, [(320, 8, 2), (1200, 15, 1), (2600, 25, 0.5)])
            out[i:i + len(k)] += (k / np.abs(k).max())[: N - i] * 0.35
        elif kind == "grind":
            n = int(0.45 * SR)
            tl = np.arange(n) / SR
            rate = 55 + 30 * tl / tl[-1]
            ph = np.cumsum(rate) / SR % 1.0
            hits = np.exp(-ph / 0.06) * (0.6 + 0.4 * rng.random(n))
            g = modal(hits * rng.standard_normal(n), [(1900, 8, 1.2), (3300, 10, 1.0), (5200, 12, 0.6), (650, 5, 0.8)])
            g = g + 0.4 * modal(hits, [(180, 4, 2.0), (420, 6, 1.0)])
            g = g * np.minimum(tl / 0.01, 1) * np.minimum((tl[-1] - tl) / 0.03, 1)
            out[i:i + n] += (g / np.abs(g).max())[: N - i] * 0.8
    return out


def reverse_churn(cfg, ctrl, seed=0):
    rng = RNG(seed + 78)
    N = len(ctrl["rpm"])
    out = np.zeros(N)
    rev = ctrl.get("reverse")
    if rev is not None:
        churn = bp(rng.standard_normal(N), 140, 0.8) * 1.0 + bp(rng.standard_normal(N), 420, 1.0) * 0.6
        bub = bp(rng.standard_normal(N), 900, 2) * smooth(np.abs(rng.standard_normal(N)), 30) * 1.5
        prop = ctrl["rpm"] / cfg["gear"] / 60.0
        gearw = np.sin(2 * math.pi * np.cumsum(prop * cfg["gt"][1] * 1.0) / SR) * 0.015
        out += rev * (churn + bub) * 0.06 * (0.25 + ctrl["thr"]) + rev * gearw * (0.3 + ctrl["thr"])
    return out


def mix_onboard(cfg, ctrl, seed=0):
    rpm, thr, exp_ = ctrl["rpm"], ctrl["thr"], ctrl["exposure"]
    air, water, mech, intake, boat, _ = render(cfg, rpm, thr, exp_, ctrl.get("speed"), ctrl.get("vent"), ctrl.get("pump"), seed)
    mode = cfg.get("exhaust", "thru_hub")
    if mode == "open":           # thru-transom with marine mufflers / captain's choice open
        exp_ = np.maximum(exp_, 0.8)
        air = air * 1.15
    elif mode == "headers":      # racing headers, no silencing
        exp_ = np.ones_like(exp_)
        air = air * 1.25
    relief = 0.25 * air   # idle-relief ports always vent some raw exhaust above water
    exp_ = np.maximum(exp_, 0.85)   # at the helm you mostly hear cowl, idle relief and exhaust above the waterline
    ex = exp_ * air + (1 - exp_) * (water + relief * (1 - np.clip((rpm - 1500) / 2000, 0, 1) * 0.6))
    # cowl/intake roar: the engine itself radiates through the cowling regardless of exhaust depth
    two = cfg["stroke"] == 2
    roar = air * ((0.6 + 0.7 * thr) if two else (0.5 + 0.6 * thr)) + bp(air, 2 * rpm.mean() / 60 * (cfg['cyl'] / (1 if cfg['stroke'] == 2 else 2)), 1.2) * 0.25 * thr
    mono = ex * 0.8 + roar + mech * 0.9 + intake * 0.7 + boat * 0.6
    # presence: real recordings close to an outboard are bright; lift 1.5-8 kHz (~+7 dB)
    mono = mono + 1.4 * bp(mono, 2500, 0.6) + 1.0 * bp(mono, 5000, 0.8) + 0.5 * hp(mono, 7000)
    mono = hp(mono, 35)
    # soft limiter (like a real recording chain): tames needle-sharp pulse peaks, makes the note denser/rawer
    env_m = np.sqrt(smooth(mono ** 2, 2)) + 1e-6
    knee = 3.5 * env_m
    mono = knee * np.tanh(mono / knee)
    mono = mono * (0.6 + 2.4 * smooth(thr, 4) * np.clip(rpm / cfg['rpm_max'], 0, 1) ** 0.7)   # WOT ~ +14 dB over idle, like real
    dt = drivetrain(cfg, ctrl, seed)
    if np.abs(dt).max() > 0:
        # gear clunks are loud and close: peaks ~1.5x the engine's peak level
        env = np.sqrt(smooth(mono ** 2, 3)) + 1e-6
        dt = dt * 14.0 * env      # each clunk ~ +10 dB over the engine at that moment
    rc = reverse_churn(cfg, ctrl, seed)
    if np.abs(rc).max() > 0:
        rc = rc / np.abs(rc).max() * 0.5 * np.percentile(np.abs(mono), 99.5)
    mono = mono + dt + rc
    # helm position: engine is 5-6 m behind; cowl + hull transmission
    l = mono + 0.08 * comb(mono, 0.011, 0.2)
    r = mono + 0.08 * comb(mono, 0.013, 0.2)
    st = np.stack([l, r], 1)
    # normalise on the 99.97th percentile, then a soft clip so rare pops/backfires don't squash everything else
    st = st / (np.percentile(np.abs(st), 99.97) * 1.15)
    return 0.98 * np.tanh(st / 0.98)


def flyby(cfg, ctrl, speed_ms, closest_m=20.0, height_ear=1.6, seed=0):
    """External listener on the shore/another boat; boat passes along x at constant speed."""
    rpm, thr, exp_ = ctrl["rpm"], ctrl["thr"], ctrl["exposure"]
    air, water, mech, intake, boat, _ = render(cfg, rpm, thr, exp_, np.full(len(rpm), speed_ms), ctrl.get("vent"), None, seed)
    if cfg.get("exhaust") == "open":
        exp_ = np.maximum(exp_, 0.85)
    elif cfg.get("exhaust") == "headers":
        exp_ = np.ones_like(exp_)
    src = exp_ * air * 1.3 + (1 - exp_) * (water * 0.7 + 0.6 * lp(air, 6000)) + mech * 0.6 + intake * 0.4
    hull_noise = boat * 0.3
    N = len(rpm)
    tt = np.arange(N) / SR
    x = (tt - tt[-1] / 2) * speed_ms
    out = np.zeros((N, 2))
    c = 343.0
    for img, src_h, refl in ((0, 0.6, 1.0), (1, -0.6, 0.55)):  # direct + water reflection
        d = np.sqrt(x ** 2 + closest_m ** 2 + (height_ear - src_h) ** 2)
        delay = d / c
        # variable fractional delay (Doppler): read source at t - delay
        rt = tt - delay
        sig = np.interp(rt, tt, src + hull_noise, left=0, right=0)
        # air absorption: blend toward lowpassed copy with distance
        far = np.clip((d - 30) / 250, 0, 1)
        sig = sig * (1 - far) + lp(sig, 2500) * far
        g = refl * 12.0 / d
        pan = np.clip(x / np.sqrt(x ** 2 + closest_m ** 2), -1, 1)
        out[:, 0] += sig * g * np.sqrt((1 - pan) / 2)
        out[:, 1] += sig * g * np.sqrt((1 + pan) / 2)
    amb = lp(RNG(seed + 9).standard_normal(N), 500) * 0.01  # shoreline wash
    out += amb[:, None]
    out = out / (np.percentile(np.abs(out), 99.97) * 1.15)
    return 0.98 * np.tanh(out / 0.98)


# ------------------------------------------------------------------ starter
def starter(cfg, N, t0, crank_s, seed=1):
    rng = RNG(seed)
    out = np.zeros(N)
    big = cfg["disp"] > 1.0
    # solenoid click
    i = int(t0 * SR)
    imp = np.zeros(4000)
    imp[0] = 1
    out[i:i + 4000] += modal(imp, [(2100, 40, 1.5), (3700, 50, 1.0), (5900, 60, 0.6)]) * 0.6
    # pinion spin-up before mesh (short rising whine) then engage clunk
    i1 = i + int(0.04 * SR)
    sp = int(0.07 * SR)
    ts = np.arange(sp) / SR
    f = 300 + 2500 * ts / ts[-1]
    out[i1:i1 + sp] += np.sin(2 * math.pi * np.cumsum(f) / SR) * 0.15 * (ts / ts[-1]) + bp(rng.standard_normal(sp), 4000, 1) * 0.05
    i2 = i1 + sp
    imp = np.zeros(6000)
    imp[0], imp[150] = 1, 0.6
    out[i2:i2 + 6000] += modal(imp, [(380, 10, 2.5), (1150, 20, 2.0), (2600, 30, 1.4), (4400, 40, 1.0)]) * 0.5
    # cranking: a real starter is a dirty, uneven DC motor through a pinion. Each compression stroke loads it,
    # battery voltage sags, speed drops, the motor note dips and the gear mesh grinds harder.
    n = int(crank_s * SR)
    teeth, pin = (141, 11) if big else (104, 9)
    comp = cfg["cyl"] / (2 if cfg["stroke"] == 4 else 1)
    sag = 1 - 0.08 * np.minimum(np.arange(n) / SR / 2.0, 1)                   # battery runs down
    cr = (190 if big else 280) * (1 + 0.15 * np.minimum(np.arange(n) / SR / 0.35, 1)) * sag
    jit = 1 + 0.06 * lp(rng.standard_normal(n), 8) / 0.05                     # uneven compression per cylinder
    a, ang, rr = 0.0, np.zeros(n), np.zeros(n)
    depth = 0.62 if cfg["disp"] / cfg["cyl"] > 0.4 else 0.48
    cylw = rng.uniform(0.8, 1.15, max(1, int(comp)))
    for k in range(n):
        ph = (a * comp) % 1
        w = cylw[int(a * comp) % len(cylw)]
        r = cr[k] * (1 - depth * w * math.exp(-((ph - 0.88) / 0.09) ** 2) + 0.25 * math.exp(-((ph - 0.08) / 0.08) ** 2))
        rr[k] = r * jit[k]
        a += rr[k] / 60 / SR
        ang[k] = a
    load = np.clip(1 - rr / (cr * jit), 0, 1)
    load_s = smooth(load, 60)
    arm_f = ang * teeth / pin                                                  # armature revolutions
    arm_rate = np.gradient(arm_f) * SR                                         # Hz
    # motor whine: brush/commutator noise modulated at the commutator rate (not a pure tone)
    seg = 2 * math.pi * np.cumsum(arm_rate * 24) / SR
    whine = (np.sin(seg) + 0.5 * np.sin(2 * seg + 1.1)) * (1 + 0.5 * rng.standard_normal(n))
    whine = bp(whine, 2400, 0.7) * (0.35 + 0.5 * load_s)
    brush = hp(rng.standard_normal(n), 2500) * (0.25 + 0.3 * load_s) * (1 + 0.4 * np.sin(seg / 24))
    # pinion/ring gear: broadband grind whose intensity follows load, shaped by gear resonances
    tooth = 2 * math.pi * np.cumsum(np.gradient(ang) * SR * teeth) / SR
    grind = rng.standard_normal(n) * (0.4 + 0.6 * (0.5 + 0.5 * np.sin(tooth)) ** 3) * (0.4 + 1.0 * load_s)
    grind = modal(grind, [(900, 3, 0.5), (1700, 4, 0.8), (2900, 5, 0.7), (4600, 6, 0.4)]) + 0.3 * hp(grind, 3000)
    # compression 'chuff' through intake/exhaust and the engine block thump on each stroke
    chuff = bp(rng.standard_normal(n), 600, 0.6) * load_s ** 2 * 0.8 + lp(load_s - load_s.mean(), 120) * 1.6
    crank = 0.45 * whine + 0.25 * brush + 0.5 * grind + chuff
    # radiate through the engine block / cowl (low body resonances) plus the dry sound
    crank = 0.7 * crank + 0.3 * modal(crank, [(180, 3, 1), (470, 4, 0.8), (1150, 5, 0.5)])
    env = np.minimum(np.arange(n) / 300, 1) * np.minimum((n - np.arange(n)) / 600, 1)
    out[i2:i2 + n] += crank * env * 0.9
    end = i2 + n
    imp = np.zeros(5000)
    imp[0] = 0.8
    out[end:end + 5000] += modal(imp, [(1700, 30, 1.6), (3500, 40, 1.0), (6000, 50, 0.6)]) * 0.4  # pinion throws out
    return out, (i2 + n) / SR, ang, i2


def key_on(cfg, N, seed=5):
    """Key to ON: key click, piezo warning-horn self-test beep(s) (~3 kHz), EFI fuel-pump prime buzz.
    Returns (signal, time the key reaches START)."""
    rng = RNG(seed)
    out = np.zeros(N)
    imp = np.zeros(3000)
    imp[0], imp[90] = 1, 0.5
    out[int(0.15 * SR):int(0.15 * SR) + 3000] += modal(imp, [(3300, 30, 0.8), (5600, 40, 0.5), (8200, 50, 0.3)]) * 0.35
    # piezo horn: square-ish ~3.0 kHz tone with buzzer housing resonance, slight warble, hard on/off
    def beep(t0, dur, f=3050):
        n = int(dur * SR)
        t = np.arange(n) / SR
        ph = 2 * math.pi * f * t + 0.6 * np.sin(2 * math.pi * 45 * t)
        tone = np.tanh(3 * np.sin(ph)) + 0.15 * np.sin(2 * ph)
        tone = 0.6 * tone + 0.4 * bp(tone, 3150, 8)
        env = np.minimum(t / 0.004, 1) * np.minimum((dur - t) / 0.006, 1)
        i = int(t0 * SR)
        out[i:i + n] += tone * env * 0.22
    beep(0.45, 0.5)                       # self-test beep
    t_start = 1.3
    if not cfg.get("carb"):               # EFI / DI: fuel pump primes the rail
        i, n = int(0.4 * SR), int(1.9 * SR)
        t = np.arange(n) / SR
        buzz = np.sin(2 * math.pi * 180 * t) * 0.4 + bp(rng.standard_normal(n), 1400, 3) * 0.6
        buzz *= np.minimum(t / 0.05, 1) * np.minimum((n / SR - t) / 0.08, 1) * (1 + 0.2 * np.sin(2 * math.pi * 6 * t))
        out[i:i + n] += lp(buzz, 4000) * 0.05
        t_start = 2.5
    return out, t_start


def _starter_gain(eng, st, t_catch, crank_s):
    """Cranking about 2 dB above the settled idle, like a recording next to the boat."""
    a, b = int((t_catch + 2.0) * SR), int((t_catch + 3.5) * SR)
    idle_rms = np.sqrt(np.mean(eng[a:b] ** 2)) + 1e-9
    c0, c1 = int((t_catch - crank_s * 0.8) * SR), int((t_catch - 0.05) * SR)
    crank_rms = np.sqrt(np.mean(st[c0:c1] ** 2)) + 1e-9
    return idle_rms / crank_rms * 1.25


def startup_and_idle(cfg, seconds=12.0, seed=2):
    N = int(seconds * SR)
    tt = np.arange(N) / SR
    crank_s = 1.4 if cfg["stroke"] == 4 else 1.8 if cfg.get("carb") else 1.2
    chime, t_start = key_on(cfg, N)
    st, t_catch, _, _ = starter(cfg, N, t_start, crank_s, seed)
    st = st + chime * (np.abs(st).max() / 0.55 * 0.5)
    idle = cfg["idle"]
    flare = idle * (2.2 if cfg["stroke"] == 4 else 3.0)
    u = tt - t_catch
    rpm = np.where(u < 0, 0, idle + (flare - idle) * np.exp(-((u - 0.35) / 0.3) ** 2) * (u < 0.35)
                   + (flare - idle) * np.exp(-np.maximum(u - 0.35, 0) / (0.5 if cfg["stroke"] == 4 else 0.9)) * (u >= 0.35))
    # first fires: a few weak hits during the last part of cranking
    rpm = np.where((u > -0.25) & (u < 0), 260 + 300 * (u + 0.25), rpm)
    if cfg.get("carb"):
        rpm = rpm + (u > 1) * (70 * np.sin(2 * math.pi * 0.7 * u) + 50 * np.sin(2 * math.pi * 1.9 * u + 1))
        rpm = rpm + (u > 0) * 150 * np.exp(-np.maximum(u, 0) / 3)  # choke fast-idle
    thr = np.clip((rpm - idle) / (flare - idle), 0, 1) * 0.35 + 0.02
    ctrl = dict(rpm=rpm, thr=thr, exposure=np.full(N, 0.0))
    eng = mix_onboard(cfg, ctrl, seed)
    st2 = np.stack([st, st], 1)
    eng = eng * np.clip((u > -0.25), 0, 1)[:, None]
    out = eng + st2 * _starter_gain(eng, st, t_catch, crank_s)
    out = out / (np.percentile(np.abs(out), 99.97) * 1.15)
    return 0.98 * np.tanh(out / 0.98)


def run_scenario(cfg, seed=3):
    """Idle -> hole shot -> planing -> WOT -> trim up (pump) -> exhaust lifts out / ventilation -> back off."""
    T = 26.0
    N = int(T * SR)
    tt = np.arange(N) / SR
    k = lambda pts: np.interp(tt, [p[0] for p in pts], [p[1] for p in pts])
    R = cfg["rpm_max"]
    rpm = k([(0, cfg["idle"]), (3, cfg["idle"]), (3.4, R * 0.62), (5.2, R * 0.6), (7.5, R * 0.83), (10, R * 0.9),
             (13, R * 0.91), (16, R * 0.97), (18, R * 1.0), (18.3, R * 1.08), (19.2, R * 1.02), (20.5, R * 0.99),
             (22, R * 0.45), (24, cfg["idle"] * 1.5), (26, cfg["idle"])])
    thr = k([(0, 0), (3, 0), (3.3, 1), (21.5, 1), (22, 0.15), (24, 0), (26, 0)])
    speed = k([(0, 0), (3, 0), (5.5, 9), (8, 18), (11, 22), (16, 24), (19, 25), (21.5, 24.5), (24, 6), (26, 2)])
    exposure = k([(0, 0), (3, 0), (5, 0), (7.5, 0.1), (13, 0.15), (16, 0.45), (18, 0.7), (18.3, 0.95), (20.5, 0.9), (21.5, 0.3), (23, 0), (26, 0)])
    vent = k([(0, 0), (3.2, 0), (3.5, 0.5), (4, 0), (18, 0), (18.2, 0.9), (19.5, 0.3), (20.5, 0), (26, 0)])
    pump = ((tt > 13) & (tt < 17.5)).astype(float)
    ctrl = dict(rpm=rpm, thr=thr, exposure=exposure, speed=speed, vent=vent, pump=pump)
    return mix_onboard(cfg, ctrl, seed), ctrl


def flyby_clip(cfg, kn=45, seed=4):
    T = 12.0
    N = int(T * SR)
    R = cfg["rpm_max"]
    rng = RNG(seed)
    rpm = R * 0.97 + 40 * lp(rng.standard_normal(N), 3) * 20
    ctrl = dict(rpm=rpm, thr=np.ones(N), exposure=np.full(N, 0.55), vent=np.zeros(N))
    return flyby(cfg, ctrl, kn * 0.5144, 18.0, seed=seed)


def showcase(cfg, seed=7):
    """Key-on chime, start, idle, shift fwd/neutral/rev with churn, a mistimed grind, throttle blips, WOT run, lift."""
    T = 34.0
    N = int(T * SR)
    tt = np.arange(N) / SR
    crank_s = 1.3 if cfg["stroke"] == 4 else 1.6
    chime, t_start = key_on(cfg, N)
    st, t_c, _, _ = starter(cfg, N, t_start, crank_s, seed)
    k = lambda pts: np.interp(tt, [p[0] for p in pts], [p[1] for p in pts])
    I, R = cfg["idle"], cfg["rpm_max"]
    c = t_c
    rpm = k([(0, 0), (c - 0.01, 0), (c, I * 0.5), (c + 0.4, I * 2.2), (c + 1.5, I * 1.15), (c + 3, I), (6.9, I), (7.0, I * 0.9),
             (7.4, I), (10.9, I), (11.0, I * 0.88), (11.3, I), (12.4, I * 1.15), (13.0, I * 1.1), (13.6, I * 1.05),
             (15.5, I), (15.9, I * 0.92), (16.3, I), (17.5, I), (17.9, R * 0.55), (18.5, I * 1.2), (19.3, I),
             (19.6, R * 0.6), (20.3, I * 1.2), (21.0, I), (21.5, I), (22.0, R * 0.6), (24.5, R * 0.8), (27.5, R * 0.97),
             (30.0, R), (30.3, R * 0.6), (31.5, R * 0.3), (33, I), (34, I)])
    thr = k([(0, 0), (12.4, 0), (12.5, 0.3), (14.8, 0.3), (14.9, 0), (17.5, 0), (17.6, 0.8), (18.0, 0), (19.3, 0), (19.4, 0.85),
             (19.9, 0), (21.4, 0), (21.6, 1), (30.0, 1), (30.1, 0), (34, 0)])
    if cfg.get("cam"):
        lope = cfg["cam"] * 45 * (np.sin(2 * math.pi * 1.3 * tt) + 0.6 * np.sin(2 * math.pi * 0.47 * tt + 1)) * (rpm < 1500) * (rpm > 0)
        rpm = rpm + lope
    rev = ((tt > 11.0) & (tt < 15.5)).astype(float)
    speed = k([(0, 0), (21.5, 0), (24, 10), (27, 20), (30, 25), (32, 12), (34, 5)])
    exposure = k([(0, 0), (26, 0.1), (29, 0.4), (30.5, 0.2), (32, 0)])
    shifts = [(7.0, "fwd"), (9.6, "neutral"), (11.0, "rev"), (15.5, "neutral"), (15.9, "grind"), (16.3, "fwd"), (17.0, "neutral"),
              (21.4, "fwd")]
    ctrl = dict(rpm=rpm, thr=thr, exposure=exposure, speed=speed, vent=np.zeros(N), reverse=rev, shifts=shifts)
    eng = mix_onboard(cfg, ctrl, seed) * (tt >= c - 0.05)[:, None]
    s2 = st + chime * (np.abs(st).max() / 0.55 * 0.5)
    out = eng + np.stack([s2, s2], 1) * _starter_gain(eng, st, c, crank_s)
    out = out / (np.percentile(np.abs(out), 99.97) * 1.15)
    return 0.98 * np.tanh(out / 0.98)


SHOWCASE_TIMELINE = [(0, "key on: chime (+ fuel pump on EFI)"), (2.5, "starter cranks, engine catches, idle"),
                     (7.0, "CLUNK into forward"), (9.6, "neutral"), (11.0, "CLUNK into reverse, throttle up: reverse churn"),
                     (15.5, "neutral"), (15.9, "mistimed shift: gear GRIND"), (16.3, "forward, then neutral"),
                     (17.5, "two throttle blips in neutral"), (21.4, "into gear, wide-open throttle run to top speed"),
                     (30.0, "throttle chopped: decel (pops / turbo blow-off where fitted)")]

SCENARIO_TIMELINE = [
    (0, "idle in gear, exhaust underwater + idle relief"), (3, "throttle pinned: hole shot, bow up"),
    (5.5, "climbing onto plane"), (8, "on plane, accelerating"), (13, "power trim up (hydraulic pump)"),
    (16, "trimmed out, exhaust breaking the surface"), (18, "exhaust out of the water, prop ventilates briefly"),
    (20.5, "settled at wide-open throttle, trimmed"), (21.5, "throttle back, boat comes off plane"), (24, "idle"),
]

def lineup(names, kind="startup", gap=0.8):
    """Concatenate clips (ascending HP) into one stereo file; returns (audio, [(start_s, name)])."""
    parts, marks, t = [], [], 0.0
    for n in names:
        cfg = ENGINES[n]
        if kind == "startup":
            x = startup_and_idle(cfg, seconds=9.0)
        else:
            x, _ = run_scenario(cfg)
            x = x[: int(12 * SR)]
        fade = np.minimum(1, (len(x) - np.arange(len(x))) / (0.3 * SR))[:, None]
        parts += [x * fade, np.zeros((int(gap * SR), 2))]
        marks.append((round(t, 1), cfg["name"]))
        t += len(x) / SR + gap
    return np.concatenate(parts), marks


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    which = sys.argv[2:] or list(ENGINES)
    for name in which:
        cfg = ENGINES[name]
        write_wav(os.path.join(out, f"{name}_startup.wav"), startup_and_idle(cfg))
        print("startup", name, flush=True)
    for name in which:
        cfg = ENGINES[name]
        sc, _ = run_scenario(cfg)
        write_wav(os.path.join(out, f"{name}_run_wot_trim.wav"), sc)
        write_wav(os.path.join(out, f"{name}_flyby.wav"), flyby_clip(cfg))
        print("run+flyby", name, flush=True)
