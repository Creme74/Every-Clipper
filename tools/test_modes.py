#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Anotr Fuckn Plugn
# Checks every mode of the Every Clipper engine through the offline renderer (tests/ec_cli.cpp).
# usage: python3 tools/test_modes.py path/to/ec_cli
import subprocess, sys, os, tempfile
import numpy as np

CLI = sys.argv[1] if len(sys.argv) > 1 else "build/ec_cli"
FS = 44100
NAMES = ["Converter", "Hard", "Soft", "Low end", "Asymmetric", "Envelope", "Foldback", "Sine fold", "Morph"]
# (internal names: "Hard" is shown as "Hard K", "Asymmetric" as "Asymmetric 73", "Envelope" as "Full Massage")
M = {n: i for i, n in enumerate(NAMES)}
tmp = tempfile.mkdtemp()

def render(x, **kw):
    """x: (frames, 2) float32. Returns (y, latency)."""
    fi, fo = os.path.join(tmp, "in.f32"), os.path.join(tmp, "out.f32")
    x.astype(np.float32).tofile(fi)
    args = [CLI, fi, fo] + [f"{k}={v}" for k, v in kw.items()]
    out = subprocess.run(args, capture_output=True, text=True, check=True).stdout
    lat = int(out.split()[1])
    y = np.fromfile(fo, dtype=np.float32).reshape(-1, x.shape[1])
    return y, lat

def db(v): return 20 * np.log10(max(v, 1e-12))

def true_peak(y):
    from numpy.fft import rfft, irfft
    n = len(y); Y = rfft(y, axis=0)
    up = irfft(np.concatenate([Y, np.zeros((3 * n // 2, y.shape[1]))]), n=4 * n, axis=0) * 4
    return np.max(np.abs(up))

def nonharmonic_db(y, f0, lat):
    """Energy outside harmonics of f0 (aliasing + noise) relative to total, on a steady part."""
    seg = y[lat + FS // 4: lat + FS // 4 + 32768, 0].astype(np.float64)
    w = np.hanning(len(seg)); S = np.abs(np.fft.rfft(seg * w)) ** 2
    f = np.fft.rfftfreq(len(seg), 1 / FS)
    harm = np.zeros_like(S, bool)
    for k in range(0, int(FS / 2 / f0) + 1):
        harm |= np.abs(f - k * f0) < 12
    return 10 * np.log10(S[~harm].sum() / S.sum() + 1e-30)

t = np.arange(FS) / FS
rng = np.random.default_rng(1)
# programme-like test signal: pink-ish noise + kick-like bursts + bass sine, stereo with some width
noise = rng.standard_normal((FS, 2)); noise = np.cumsum(noise, axis=0) * 0.02; noise -= noise.mean(0)
noise = noise - np.convolve(noise[:, 0], np.ones(64) / 64, "same")[:, None] * 0
kick = np.zeros(FS)
for s in range(0, FS, FS // 4):
    n = np.arange(min(4000, FS - s)); kick[s:s + len(n)] += np.sin(2 * np.pi * 55 * n / FS * (1 + 2 * np.exp(-n / 300))) * np.exp(-n / 2500)
prog = np.stack([0.35 * kick + 0.15 * rng.standard_normal(FS) * np.exp(-((t * 4) % 1) * 8) + 0.1 * np.sin(2 * np.pi * 82 * t),
                 0.35 * kick + 0.15 * rng.standard_normal(FS) * np.exp(-((t * 4 + 0.3) % 1) * 8) + 0.1 * np.sin(2 * np.pi * 82 * t)], 1)
prog = 0.5 * prog / np.max(np.abs(prog))

sine5k = np.stack([0.5 * np.sin(2 * np.pi * 4999 * t)] * 2, 1)
bass = np.stack([0.5 * np.sin(2 * np.pi * 100 * t)] * 2, 1)
imp = np.zeros((FS // 2, 2)); imp[1000, :] = 0.01

ok = True
print(f"{'mode':15s} {'lat':>5s} {'peak':>7s} {'TP':>7s} {'DC':>8s} {'alias4x':>8s} {'alias1x':>8s} {'latOK':>5s}")
for m, name in enumerate(NAMES):
    y, lat = render(prog, mode=m, drive=12, ceiling=-1, autogain=0, os=4)
    bad = not np.all(np.isfinite(y))
    pk, tp = db(np.max(np.abs(y))), db(true_peak(y))
    yb, _ = render(bass, mode=m, drive=12, ceiling=-1, autogain=0, os=4)
    dc = np.mean(yb[lat + FS // 4:, 0])
    ya, _ = render(sine5k, mode=m, drive=12, ceiling=-1, autogain=0, os=4)
    yz, _ = render(sine5k, mode=m, drive=12, ceiling=-1, autogain=0, os=1)
    a4, a1 = nonharmonic_db(ya, 4999, lat), nonharmonic_db(yz, 4999, lat)
    # latency: a tiny impulse with no drive must come out at input position + latency
    yi, _ = render(imp, mode=m, drive=0, ceiling=0, autogain=0, os=4)
    pos = int(np.argmax(np.abs(yi[:, 0])))
    lat_ok = abs(pos - (1000 + lat)) <= 2
    flag = ""
    if bad: flag += " NaN"; ok = False
    if pk > -1 + 1.5 and name not in ("Foldback", "Sine fold"): flag += " over"
    if abs(dc) > 0.01: flag += f" dc"
    if not lat_ok: flag += f" latpos={pos}"; ok = False
    print(f"{name:15s} {lat:5d} {pk:7.2f} {tp:7.2f} {dc:8.4f} {a4:8.1f} {a1:8.1f} {str(lat_ok):>5s}{flag}")

# mode switch: no jump bigger than the signal's own sample-to-sample change
y, _ = render(bass, mode=M["Hard"], drive=12, ceiling=-1, autogain=0, os=4, switch=f"11025:{M['Soft']}", block=256)
d = np.max(np.abs(np.diff(y[:, 0])))
print(f"switch Hard->Soft: max step {d:.4f} (sine max step {np.max(np.abs(np.diff(bass[:, 0]))) * 4:.4f})")
from scipy.signal import resample_poly
def tp8(y):
    u = resample_poly(y, 8, 1, axis=0); return db(np.max(np.abs(u[8 * 2000:-8 * 2000])))
print("True peak switch on (drive 24 dB, ceiling -1 dB): true peak per mode")
worst = -99
for m, name in enumerate(NAMES):
    y, _ = render(prog, mode=m, drive=24, ceiling=-1, autogain=0, os=4, truepeak=1)
    t_ = tp8(y); worst = max(worst, t_)
    print(f"  {name:12s} {t_:6.2f} dBTP")
print(f"  worst {worst:.2f} dBTP", "OK" if worst <= -0.98 else "OVER")
if worst > -0.98: ok = False
# stereo link: a hard-panned loud left + quiet right; at 100 % the right channel must follow the left gain
st = np.stack([0.9 * np.sin(2 * np.pi * 100 * t), 0.1 * np.sin(2 * np.pi * 1000 * t)], 1)
for link in (0, 1):
    y, lat = render(st, mode=M["Hard"], drive=12, ceiling=-1, autogain=0, os=4, link=link)
    r = y[lat + 5000:, 1]
    print(f"stereo link {link}: right channel RMS {db(np.sqrt(np.mean(r ** 2))):.1f} dB (left clipping pulls it down when linked)")
y, lat = render(prog, mode=M["Soft"], drive=12, ceiling=-1, autogain=0, os=4, link=0.5)
print("link 50 % on Soft finite:", np.all(np.isfinite(y)))
# regression: a link that is (almost) off must not change anything, in every mode (Low end bug, v0.3)
for m, name in enumerate(NAMES):
    y0, _ = render(prog, mode=m, drive=12, ceiling=-1, autogain=0, link=0)
    y1, _ = render(prog, mode=m, drive=12, ceiling=-1, autogain=0, link=0.00005)
    if np.max(np.abs(y1 - y0)) > 1e-6:
        print(f"  link ~0 changes {name}"); ok = False
print("link ~0 = off in every mode:", ok)
for osf in (1, 2, 4, 8, 16):
    y, lat = render(imp, mode=M["Soft"], drive=0, ceiling=0, autogain=0, os=osf)
    print(f"os {osf:2d}: latency {lat}, impulse at {int(np.argmax(np.abs(y[:, 0])))} (expected {1000 + lat})")
# unity: Hard, no drive, small signal -> output = input delayed
y, lat = render(prog * 0.1, mode=M["Hard"], drive=0, ceiling=0, autogain=0, os=4)
err = np.max(np.abs(y[lat:, :] - prog[:-lat, :] * 0.1))
print(f"transparency below the ceiling (Hard, 4x): max error {db(err):.1f} dB")
# mix: dry at 0 % must equal the delayed input exactly
y, lat = render(prog, mode=M["Hard"], drive=12, ceiling=-1, mix=0, os=4)
print(f"mix 0 %: max error {db(np.max(np.abs(y[lat:] - prog[:-lat]))):.1f} dB")
# Delta: normal output - delta output = the dry signal through the drive as a plain gain (null test),
# and silence when nothing clips
for m, name in enumerate(NAMES):
    for ag in (0, 1):
        yn, lat = render(prog, mode=m, drive=12, ceiling=-1, autogain=ag, os=4)
        yd, _ = render(prog, mode=m, drive=12, ceiling=-1, autogain=ag, os=4, delta=1)
        ref = prog[:-lat] * (10 ** (12 / 20) if ag == 0 else 1.0)
        err = np.max(np.abs((yn - yd)[lat:] - ref))
        if err > 1e-4:
            print(f"  delta null test {name} autogain {ag}: error {db(err):.1f} dB"); ok = False
# nothing clipping: delta is silent, except content above ~19 kHz that the oversampling filters remove
from scipy.signal import butter, sosfiltfilt
bl = sosfiltfilt(butter(8, 19000, fs=FS, output="sos"), prog, axis=0) * 0.2
y, lat = render(bl, mode=M["Hard"], drive=0, ceiling=0, autogain=0, os=4, delta=1)
quiet = db(np.max(np.abs(y[lat:]))) - db(np.max(np.abs(bl)))
print(f"Delta: null test in every mode {ok}; nothing clipping -> delta {quiet:.1f} dB under the signal")
if quiet > -45: ok = False
print("ALL OK" if ok else "FAILURES")
