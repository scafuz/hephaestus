#!/usr/bin/env python3
"""Synthetic guitar DI riff (Karplus-Strong plucked strings), mono 48 kHz 24-bit.

A stand-in for a real DI recording so the effect chain can be heard without an
instrument:  python3 tools/make_di_riff.py demo/di-riff.wav
"""
import random
import struct
import sys
import wave

RATE = 48000
E2 = 82.41
BEAT = 60 / 100  # 100 bpm


def pluck(freq, seconds, amp, rng):
    n = int(RATE * seconds)
    period = max(2, int(round(RATE / freq)))
    buf = [rng.uniform(-1.0, 1.0) for _ in range(period)]
    out = []
    for i in range(n):
        j = i % period
        nxt = buf[(j + 1) % period]
        out.append(amp * buf[j])
        buf[j] = 0.996 * 0.5 * (buf[j] + nxt)
    return out


def chord(root, intervals, seconds, amp, rng, strum=0.012):
    n = int(RATE * seconds)
    mix = [0.0] * n
    for k, semis in enumerate(intervals):
        start = int(k * strum * RATE)
        for i, s in enumerate(pluck(root * 2 ** (semis / 12), seconds, amp, rng)):
            if start + i < n:
                mix[start + i] += s
    return mix


def write_wav(path, samples):
    frames = bytearray()
    for s in samples:
        frames += struct.pack("<i", int(max(-1.0, min(1.0, s)) * 8388607))[:3]
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(3)
        w.setframerate(RATE)
        w.writeframes(bytes(frames))


def main(path):
    rng = random.Random(7)
    power = [0, 7, 12]
    riff = [(0, 1), (0, 0.5), (3, 0.5), (5, 1), (0, 0.5), (7, 0.5), (5, 1), (3, 1), (0, 2)]
    samples = []
    for _ in range(2):
        for semis, beats in riff:
            samples += chord(E2 * 2 ** (semis / 12), power, beats * BEAT, 0.18, rng)
    for semis in (12, 15, 17, 19, 22, 24):  # single notes to hear delay and reverb
        samples += pluck(E2 * 2 ** (semis / 12), BEAT, 0.3, rng)
    samples += [0.0] * int(RATE * 3)  # room for the tails
    write_wav(path, samples)
    print(f"{path}: {len(samples) / RATE:.1f} s")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "di-riff.wav")
