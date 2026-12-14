#!/usr/bin/env python3
"""
Forge Craft procedural sound effect synthesizer.
Produces 24 original PCM16 mono 22050 Hz WAV files in assets/sounds/<name>.wav.
"""
import array
import math
import os
import random
import wave

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SR = 22050


def save_wav(name, samples):
    path = os.path.join(ROOT, "assets", "sounds", f"{name}.wav")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    peak = max((abs(s) for s in samples), default=1e-6)
    target = 0.72  # ~ -2.8 dBFS
    scale = (target / peak) if peak > 1e-6 else 1.0
    n = len(samples)
    fade = min(96, n // 6)
    pcm = array.array("h")
    for i, s in enumerate(samples):
        env = 1.0
        if i < fade:
            env = i / max(1, fade)
        elif i > n - fade:
            env = (n - i) / max(1, fade)
        v = int(max(-32767, min(32767, s * scale * env * 32767.0)))
        pcm.append(v)
    with wave.open(path, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(pcm.tobytes())
    return os.path.getsize(path)


def lowpass(samples, alpha):
    out = []
    y = 0.0
    for x in samples:
        y = y + alpha * (x - y)
        out.append(y)
    return out


def highpass(samples, alpha):
    lp = lowpass(samples, alpha)
    return [x - l for x, l in zip(samples, lp)]


def noise_burst(seed, dur, decay=10.0, lp_alpha=0.35, hp_alpha=0.0, pulses=1):
    rng = random.Random(seed)
    n = int(SR * dur)
    raw = []
    for i in range(n):
        t = i / SR
        pt = (t * pulses) % 1.0 if pulses > 1 else t / max(dur, 1e-4)
        env = math.exp(-decay * (pt if pulses > 1 else t))
        raw.append((rng.uniform(-1.0, 1.0)) * env)
    if lp_alpha < 1.0:
        raw = lowpass(raw, lp_alpha)
    if hp_alpha > 0.0:
        raw = highpass(raw, hp_alpha)
    return raw


def tone_sweep(dur, f0, f1, decay=4.0, wave_kind="sine", vib_hz=0.0, vib_depth=0.0, noise_mix=0.0, seed=1):
    rng = random.Random(seed)
    n = int(SR * dur)
    out = []
    phase = 0.0
    for i in range(n):
        t = i / SR
        u = i / max(1, n - 1)
        f = f0 + (f1 - f0) * u
        if vib_hz > 0:
            f *= 1.0 + vib_depth * math.sin(2 * math.pi * vib_hz * t)
        phase += 2 * math.pi * f / SR
        if wave_kind == "saw":
            w = 2.0 * ((phase / (2 * math.pi)) % 1.0) - 1.0
        elif wave_kind == "square":
            w = 0.7 if math.sin(phase) >= 0 else -0.7
        else:
            w = math.sin(phase) + 0.3 * math.sin(2 * phase)
        if noise_mix > 0:
            w = w * (1.0 - noise_mix) + rng.uniform(-1, 1) * noise_mix
        out.append(w * math.exp(-decay * t))
    return out


def mix_bufs(a, b, wb=0.5):
    n = max(len(a), len(b))
    out = [0.0] * n
    for i in range(len(a)):
        out[i] += a[i]
    for i in range(len(b)):
        out[i] += b[i] * wb
    return out


def build_all():
    total = 0
    total += save_wav("dig_grass", noise_burst(1, 0.17, decay=16.0, lp_alpha=0.28, pulses=2))
    total += save_wav("dig_stone", mix_bufs(noise_burst(2, 0.14, decay=24.0, lp_alpha=0.65, hp_alpha=0.12),
                                            tone_sweep(0.06, 540, 210, decay=36.0), 0.7))
    total += save_wav("dig_wood", mix_bufs(tone_sweep(0.15, 310, 185, decay=18.0),
                                           noise_burst(3, 0.12, decay=26.0, lp_alpha=0.32), 0.6))
    total += save_wav("dig_sand", noise_burst(4, 0.18, decay=14.0, lp_alpha=0.48, hp_alpha=0.08))
    glass = mix_bufs(tone_sweep(0.22, 2400, 1750, decay=14.0), tone_sweep(0.22, 3300, 2100, decay=16.0), 0.8)
    total += save_wav("dig_glass", mix_bufs(glass, noise_burst(5, 0.15, decay=22.0, lp_alpha=0.9, hp_alpha=0.35), 0.6))
    total += save_wav("place", mix_bufs(tone_sweep(0.11, 210, 110, decay=24.0),
                                        noise_burst(6, 0.09, decay=28.0, lp_alpha=0.3), 0.5))

    total += save_wav("step_grass", noise_burst(7, 0.09, decay=28.0, lp_alpha=0.22))
    total += save_wav("step_stone", noise_burst(8, 0.08, decay=34.0, lp_alpha=0.55, hp_alpha=0.1))
    total += save_wav("step_wood", mix_bufs(tone_sweep(0.08, 250, 165, decay=30.0),
                                            noise_burst(9, 0.07, decay=34.0, lp_alpha=0.3), 0.4))
    total += save_wav("step_sand", noise_burst(10, 0.10, decay=25.0, lp_alpha=0.40, hp_alpha=0.08))

    total += save_wav("hurt", tone_sweep(0.22, 320, 135, decay=8.0, wave_kind="saw", noise_mix=0.22, seed=11))
    total += save_wav("mob_hurt", tone_sweep(0.20, 420, 180, decay=9.0, wave_kind="saw", noise_mix=0.2, seed=12))
    total += save_wav("pop", tone_sweep(0.08, 420, 880, decay=22.0))
    total += save_wav("eat", noise_burst(14, 0.30, decay=6.0, lp_alpha=0.35, pulses=3))
    total += save_wav("click", tone_sweep(0.032, 950, 520, decay=60.0))
    total += save_wav("explode", mix_bufs(noise_burst(16, 1.05, decay=3.2, lp_alpha=0.16),
                                          tone_sweep(0.7, 95, 32, decay=3.5, wave_kind="saw"), 0.8))
    total += save_wav("splash", noise_burst(17, 0.45, decay=5.5, lp_alpha=0.45, hp_alpha=0.05))
    total += save_wav("ghoul_groan", lowpass(tone_sweep(0.80, 135, 92, decay=2.0, wave_kind="saw",
                                                        vib_hz=6.5, vib_depth=0.06, noise_mix=0.15, seed=18), 0.25))
    total += save_wav("oink", lowpass(tone_sweep(0.24, 210, 155, decay=6.0, wave_kind="saw",
                                                 vib_hz=22.0, vib_depth=0.12, seed=19), 0.35))
    total += save_wav("moo", lowpass(tone_sweep(0.72, 148, 118, decay=1.8, wave_kind="saw",
                                                vib_hz=4.5, vib_depth=0.03, seed=20), 0.22))
    cluck = tone_sweep(0.07, 680, 920, decay=26.0) + [0.0] * int(SR * 0.04) + tone_sweep(0.08, 760, 560, decay=24.0)
    total += save_wav("cluck", cluck)
    total += save_wav("death", tone_sweep(0.55, 290, 82, decay=3.2, wave_kind="saw", noise_mix=0.18, seed=22))
    total += save_wav("fuse", noise_burst(23, 0.85, decay=1.4, lp_alpha=0.75, hp_alpha=0.35))
    arp = (tone_sweep(0.11, 523.25, 523.25, decay=8.0) +
           tone_sweep(0.11, 659.25, 659.25, decay=8.0) +
           tone_sweep(0.20, 783.99, 783.99, decay=5.0))
    total += save_wav("levelup", arp)
    print(f"Wrote 24 WAV sound effects ({total} bytes total)")


if __name__ == "__main__":
    build_all()
