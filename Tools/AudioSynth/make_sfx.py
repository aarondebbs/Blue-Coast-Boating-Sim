"""One-shot and loop sound effects for the in-game helm (key, starter, trim/tilt pump, gears).
Usage: python make_sfx.py [out_dir]   (default: Content/Audio/Source)
Each file is peak-normalised to -1 dBFS; the game sets the relative levels."""
import math
import os
import sys

import numpy as np
import scipy.io.wavfile as wavfile

sys.path.insert(0, os.path.dirname(__file__))
import marine_audio as m  # noqa: E402

SR = m.SR
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "Content", "Audio", "Source")
CFG = m.ENGINES["4s_V8_350"]
RNG = np.random.default_rng(42)


def save(name, x, loop_xfade_s=0.0):
    x = np.asarray(x, dtype=np.float64)
    if x.ndim == 2:
        x = x.mean(axis=1)
    if loop_xfade_s > 0:
        # seamless loop: crossfade the tail into the head
        n = int(loop_xfade_s * SR)
        body, tail = x[:-n].copy(), x[-n:]
        f = np.linspace(0.0, 1.0, n)
        body[:n] = body[:n] * f + tail * (1.0 - f)
        x = body
    else:
        fade = min(int(0.01 * SR), len(x) // 4)
        x[-fade:] *= np.linspace(1.0, 0.0, fade)
    x = x - np.mean(x)
    x = x / (np.abs(x).max() + 1e-9) * 0.89
    path = os.path.join(OUT, name + ".wav")
    wavfile.write(path, SR, (x * 32767).astype(np.int16))
    print("wrote", path, f"{len(x) / SR:.2f}s")


def key_on(CFG=CFG):
    N = int(3.0 * SR)
    x, _ = m.key_on(CFG, N)
    return x


def starter_loop(CFG=CFG):
    # long crank, keep the steady middle part as a loop
    N = int(5.0 * SR)
    x, _, _, i2 = m.starter(CFG, N, 0.0, 4.0, seed=1)
    a, b = i2 + int(0.8 * SR), i2 + int(3.3 * SR)
    return x[a:b]


def starter_engage(CFG=CFG):
    # solenoid click + pinion engage, the first moments of cranking
    N = int(1.0 * SR)
    x, _, _, i2 = m.starter(CFG, N, 0.0, 0.6, seed=1)
    return x[: i2 + int(0.3 * SR)]


def engine_catch(CFG=CFG):
    # last weak fires, catch and rpm flare settling to idle (the idle loop takes over under it)
    full = m.startup_and_idle(CFG, seconds=8.0, seed=2)
    crank_s = 1.4
    _, t_start = m.key_on(CFG, int(8.0 * SR))
    t_catch = t_start + 0.04 + 0.07 + crank_s
    a, b = int((t_catch - 0.3) * SR), int((t_catch + 2.2) * SR)
    seg = full[a:b].mean(axis=1)
    fade = int(0.6 * SR)
    seg[-fade:] *= np.linspace(1.0, 0.0, fade)
    return seg


def engine_stop(CFG=CFG):
    # key off: idle dies away over ~0.7 s, last compression thumps
    N = int(1.6 * SR)
    t = np.arange(N) / SR
    rpm = np.where(t < 0.25, CFG["idle"], CFG["idle"] * np.exp(-(t - 0.25) / 0.22))
    rpm = np.maximum(rpm, 1.0)
    ctrl = dict(rpm=rpm, thr=np.full(N, 0.01), exposure=np.full(N, 0.0))
    x = m.mix_onboard(CFG, ctrl, 9).mean(axis=1)
    env = np.clip(rpm / CFG["idle"], 0, 1) ** 0.6
    return x * env


def _pump(N, strain):
    """Electro-hydraulic trim/tilt pump: DC motor whine + gear-pump ripple + oil flow.
    strain 0 = moving the motor, 1 = at the end stop (relief valve open, motor bogged)."""
    t = np.arange(N) / SR
    # owner recording of a hydraulic trim unit: ~116 Hz free running, ~94 Hz lifting under load (-19 %); strongest
    # partials at 2-6x, with commutator lines at 16x and 20x
    f_motor = 116.0 * (1.0 - 0.19 * strain) * (1.0 + 0.01 * np.sin(2 * math.pi * 1.3 * t))
    ph = 2 * math.pi * np.cumsum(f_motor) / SR
    motor = (0.15 * np.sin(ph) + 0.6 * np.sin(2 * ph) + 0.35 * np.sin(3 * ph) + 0.5 * np.sin(4 * ph) + 0.55 * np.sin(5 * ph)
             + 0.45 * np.sin(6 * ph) + 0.2 * np.sin(16 * ph) + 0.25 * np.sin(20 * ph))
    brush = m.hp(RNG.standard_normal(N), 1200) * (0.9 + 0.6 * np.sin(ph) ** 2)   # brushes and gearbox: broad hiss above 1 kHz
    ripple = np.sin(7 * ph) * (0.4 + 0.6 * strain)                                           # 7-tooth gear pump
    oil = m.bp(RNG.standard_normal(N), 420, 5) * (1.2 + 1.2 * strain)
    relief = m.bp(RNG.standard_normal(N), 2600, 4) * 1.4 * strain                            # relief valve hiss
    hum = m.bp(motor, 900, 1.0) * 0.7
    x = 0.6 * motor + 0.3 * brush + 0.35 * ripple + 0.6 * oil + relief + hum
    # through the transom/bracket: body resonances
    return 0.7 * x + 0.3 * m.modal(x, [(140, 3, 1.0), (380, 4, 0.8), (1100, 6, 0.5)])


def trim_pump_loop():
    return _pump(int(3.4 * SR), 0.0)


def trim_relief_loop():
    return _pump(int(3.4 * SR), 1.0)


def trim_start():
    # relay click + motor spin-up
    N = int(0.35 * SR)
    x = _pump(N, 0.0) * np.minimum(np.arange(N) / (0.12 * SR), 1.0)
    imp = np.zeros(2400)
    imp[0] = 1.0
    x[:2400] += m.modal(imp, [(2300, 35, 1.4), (4100, 45, 0.9)]) * 2.0
    return x


def gear(kind, seconds):
    N = int(seconds * SR)
    return m.drivetrain(CFG, dict(rpm=np.full(N, 700.0), shifts=[(0.01, kind)]), seed=3)


def lanyard():
    # kill-switch clip pulled: plastic click + spring
    N = int(0.25 * SR)
    imp = np.zeros(N)
    imp[0], imp[200] = 1.0, 0.5
    return m.modal(imp, [(2900, 60, 1.0), (5200, 80, 0.7), (850, 30, 0.6)])


# Starting sounds per engine family (the game picks the set by the engine's sound family, else the plain set):
# a big direct-injected two-stroke spins fast and catches clean, carb two-strokes chug and stumble before they
# catch, four-strokes crank evenly and settle smoothly.
FAMILIES = {
    "_DI": "2s_V6_250_di",
    "_V6Carb": "2s_V6_200_carb",
    "_V4": "2s_V4_140_carb",
    "_I3": "2s_I3_25_carb",
    "_4S": "4s_V6_225",
    "_4SV8": "4s_V8_350",
    "_4SSmall": "4s_I4_115",
}

if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    save("SFX_KeyOn", key_on())
    save("SFX_StarterEngage", starter_engage())
    save("SFX_StarterLoop", starter_loop(), loop_xfade_s=0.4)
    save("SFX_EngineCatch", engine_catch())
    save("SFX_EngineStop", engine_stop())
    for suf, key in FAMILIES.items():
        c = m.ENGINES[key]
        save("SFX_KeyOn" + suf, key_on(c))
        save("SFX_StarterEngage" + suf, starter_engage(c))
        save("SFX_StarterLoop" + suf, starter_loop(c), loop_xfade_s=0.4)
        save("SFX_EngineCatch" + suf, engine_catch(c))
        save("SFX_EngineStop" + suf, engine_stop(c))

    save("SFX_TrimStart", trim_start())
    save("SFX_TrimPumpLoop", trim_pump_loop(), loop_xfade_s=0.4)
    save("SFX_TrimReliefLoop", trim_relief_loop(), loop_xfade_s=0.4)
    save("SFX_GearClunk", gear("fwd", 0.45))
    save("SFX_GearNeutral", gear("neutral", 0.25))
    save("SFX_GearGrind", gear("grind", 0.6))
    save("SFX_Lanyard", lanyard())
