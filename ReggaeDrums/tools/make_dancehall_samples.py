#!/usr/bin/env python3
"""Gera os timbres do DANCEHALL 2K (2.1): SYN-PALMA.wav e SYN-CONGA.wav, a mesma síntese da preview aprovada pelo Mastor.
Uso: python3 tools/make_dancehall_samples.py  (rodar na pasta ReggaeDrums); depois tools/make_samples_header.py"""
import os
import numpy as np
from scipy.io import wavfile
from scipy.signal import butter, lfilter

SR = 44100
rng = np.random.default_rng(2002)


def save(name, x):
    x = x / (np.max(np.abs(x)) + 1e-9) * 0.89
    fade = min(len(x), 256)
    x[-fade:] *= np.linspace(1, 0, fade)
    wavfile.write(os.path.join("Samples", name), SR, (x * 32767).astype(np.int16))


# PALMA: várias mãos — três estalos de ruído com 9 ms entre eles e uma cauda, em passa-faixa de 800 Hz a 3 kHz
n = int(0.18 * SR)
clap = np.zeros(n)
for k, off in enumerate([0, 0.009, 0.018, 0.027]):
    i = int(off * SR)
    m = n - i
    env = np.exp(-np.arange(m) / SR / (0.006 if k < 3 else 0.06))
    clap[i:] += rng.standard_normal(m) * env * (0.8 if k < 3 else 1.0)
b, a = butter(2, [800 / (SR / 2), 3000 / (SR / 2)], "band")
save("SYN-PALMA.wav", lfilter(b, a, clap))

# CONGA: seno de 330 Hz com o "tapa" subindo a afinação no começo (a conga do Diwali, Lenky 2002)
t = np.arange(int(0.25 * SR)) / SR
f = 330 * (1 + 0.15 * np.exp(-t * 40))
save("SYN-CONGA.wav", np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-t * 14))
print("SYN-PALMA.wav e SYN-CONGA.wav")
