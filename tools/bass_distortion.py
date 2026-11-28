#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Anotr Fuckn Plugn
# Distortion added to a bass two-tone (41 Hz + 63 Hz, with a slow level swell) by one mode:
# energy outside the two input tones, relative to the output. Lower = cleaner low end.
# usage: python3 tools/bass_distortion.py path/to/ec_cli [mode] [key=value ...]
import subprocess, sys, os, tempfile
import numpy as np

cli = sys.argv[1]
mode = sys.argv[2] if len(sys.argv) > 2 else "5"   # 5 = Envelope
extra = sys.argv[3:]
FS = 44100
t = np.arange(4 * FS) / FS
swell = 0.6 + 0.4 * np.sin(2 * np.pi * 0.5 * t)
x = swell * (0.45 * np.sin(2 * np.pi * 41 * t) + 0.35 * np.sin(2 * np.pi * 63 * t))
x = np.stack([x, x], 1).astype(np.float32)
d = tempfile.mkdtemp()
fi, fo = os.path.join(d, "i.f32"), os.path.join(d, "o.f32")
x.tofile(fi)
for drive in (6, 12, 18):
    for ch in (0.0, 0.5, 1.0):
        out = subprocess.run([cli, fi, fo, f"mode={mode}", f"drive={drive}", "ceiling=-1", "autogain=0",
                              f"char={ch}"] + extra, capture_output=True, text=True, check=True).stdout
        lat = int(out.split()[1])
        y = np.fromfile(fo, dtype=np.float32).reshape(-1, 2)[lat + FS:, 0].astype(np.float64)
        w = np.hanning(len(y)); S = np.abs(np.fft.rfft(y * w)) ** 2
        f = np.fft.rfftfreq(len(y), 1 / FS)
        tones = (np.abs(f - 41) < 2.5) | (np.abs(f - 63) < 2.5)
        print(f"drive {drive:2d} dB, char {ch:.1f}: added distortion {10 * np.log10(S[~tones].sum() / S.sum()):6.1f} dB,"
              f" output peak {20 * np.log10(np.max(np.abs(y))):5.1f} dBFS, latency {lat}")
