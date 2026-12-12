#!/usr/bin/env python3
"""Generates reference WAV files with known, expected meter readings.

Import them into your DAW, put Visualhzr on the track and compare with the values
in test-signals/EXPECTED.md.  Standard library only (no numpy needed).

    python3 make_test_signals.py [output_folder]
"""
import math, os, random, struct, sys, wave

FS = 48000
out_dir = sys.argv[1] if len(sys.argv) > 1 else "test-signals"
os.makedirs(out_dir, exist_ok=True)


def db(x):
    return 10 ** (x / 20.0)


def write(name, frames):
    """frames: list of (l, r) floats in -1..1 -> 16-bit stereo WAV (TPDF dither)"""
    path = os.path.join(out_dir, name)
    with wave.open(path, "wb") as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(FS)
        buf = bytearray()
        rnd = random.Random(0)
        for l, r in frames:
            for v in (l, r):
                d = (rnd.random() - rnd.random()) / 32768.0 if v != 0.0 else 0.0
                i = int(round(max(-1.0, min(32767 / 32768, v + d)) * 32767))
                buf += struct.pack("<h", i)
        w.writeframes(bytes(buf))
    print("wrote", path)


def sine(freq, amp, seconds, phase=0.0):
    n = int(FS * seconds)
    return [amp * math.sin(2 * math.pi * freq * i / FS + phase) for i in range(n)]


def pink(seconds, amp, seed=1):
    rnd = random.Random(seed)
    b = [0.0] * 7
    out = []
    for _ in range(int(FS * seconds)):
        w = rnd.uniform(-1, 1)
        b[0] = 0.99886 * b[0] + w * 0.0555179
        b[1] = 0.99332 * b[1] + w * 0.0750759
        b[2] = 0.96900 * b[2] + w * 0.1538520
        b[3] = 0.86650 * b[3] + w * 0.3104856
        b[4] = 0.55000 * b[4] + w * 0.5329522
        b[5] = -0.7616 * b[5] - w * 0.0168980
        out.append((b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362) * 0.11 * amp)
        b[6] = w * 0.115926
    return out


# 1. EBU reference: stereo 1 kHz at -23 dBFS -> M = S = I = -23.0 LUFS
s = sine(1000, db(-23), 12)
write("01_sine-1k_-23dBFS__expect_-23LUFS.wav", [(v, v) for v in s])

# 2. inter-sample peak: fs/4 sine (12 kHz), 45 deg -> sample peak -3.5 dBFS, true peak -0.5 dBTP
#    (above the -1 dBTP ceiling: the true-peak alert must fire although no SAMPLE reaches -1)
#    Loud high tone: turn your monitors down.
s = [math.sin(2 * math.pi * 0.25 * i + math.pi / 4) * db(-0.5) for i in range(FS * 4)]
write("02_intersample-peak__expect_TP_-0.5dBTP_sample_-3.5dBFS.wav", [(v, v) for v in s])

# 3. anti-phase: correlation -1, phase alert, width 100 %
s = sine(440, db(-12), 6)
write("03_anti-phase__expect_correlation_-1.wav", [(v, -v) for v in s])

# 4. left only: balance alert, X-Y trace on the L diagonal
s = sine(220, db(-12), 6)
write("04_left-only__expect_balance_alert.wav", [(v, 0.0) for v in s])

# 5. silence / burst cycles: standby -> instant wake
frames = []
for k in range(4):
    frames += [(0.0, 0.0)] * (FS * 2)
    n = pink(1.0, db(-6), seed=k + 2)
    frames += [(v, v) for v in n]
write("05_silence-and-bursts__expect_standby_and_instant_wake.wav", frames)

# 6. loud, heavily limited pink noise (~ -7 LUFS, TP ~ -1.5): over-target + low PLR alerts
n = pink(25, db(-3), seed=9)
lim = [math.tanh(v * 3.0) * db(-1.6) for v in n]
write("06_loud-limited__expect_over_target_and_low_PLR.wav", [(v, v) for v in lim])

# 7. log sweep 20 Hz -> 20 kHz, -12 dBFS: spectrum / spectrogram tracking
T = 12.0
f1, f2 = 20.0, 20000.0
K = T / math.log(f2 / f1)
s = [db(-12) * math.sin(2 * math.pi * f1 * K * (math.exp((i / FS) / K) - 1)) for i in range(int(FS * T))]
write("07_log-sweep-20-20k__expect_moving_peak.wav", [(v, v) for v in s])

# 8. gating: 10 s at -36, 20 s at -23, 10 s at -36 -> integrated -23.0 (quiet parts gated out)
frames = []
for amp, secs in ((-36, 10), (-23, 20), (-36, 10)):
    s = sine(1000, db(amp), secs)
    frames += [(v, v) for v in s]
write("08_gating__expect_integrated_-23LUFS.wav", frames)
