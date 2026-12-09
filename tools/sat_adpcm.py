#!/usr/bin/env python3
# Shanghai: Triple Threat for the Casio Loopy
# Copyright (C) 2026 Derek Quenneville
# SPDX-License-Identifier: GPL-2.0-or-later
"""Decode SE.SND's 84 ADPCM effects the way the SH-2 does, and measure them.

The decoder is sub_060214E6 of A00.BIN: a
15-byte frame is one header byte followed by 14 bytes = 28 nibbles, high
nibble first.  Header bits 3-0 are the shift (the nibble, sign-extended
from bit 3 and placed at bits 15-12, is shifted right by that amount);
bits 5-4 pick one of four prediction filters `s += (c1 * prev1 + c2 *
prev2) >> 8` with c1 = {0, 240, 460, 392}, c2 = {0, 0, -208, -220} (the
tables at 0x06021618 / 0x06021620; `--verify` re-reads them from the
disc).  The sum is clamped to 16 bits.  This is the CD-XA / PlayStation
ADPCM filter set with 28-sample frames.

Sample rate: the record's field is 192,000 for 83 effects and 352,800 for
SE 83.  The stream pump (sub_060212FE) decodes `field / 26880` frames of
28 samples per 60 Hz tick = field / 16 samples per second, and SeStart
programs the SCSP at `field / 16` Hz (base 0xAC440 = 44,100 x 16, OCT -2,
FNS 90 for 192,000); the ring only ever holds two ticks of audio, so the
SCSP must consume at the pump's rate.  The game therefore plays the
effects at **12,000 Hz** (SE 83 at 22,050 Hz); the "rate x 8"
reading (24 kHz) is not what the code does.  `--field-rate` uses the
other reading for comparison.

    python3 tools/sat_adpcm.py --wav            # build/se/seNN.wav, 16-bit mono (gitignored)
    python3 tools/sat_adpcm.py --features       # duration, envelope, pitch per effect
    python3 tools/sat_adpcm.py --features --json build/se/features.json
    python3 tools/sat_adpcm.py --verify         # coefficient tables against A00.BIN
    python3 tools/sat_adpcm.py --dump N         # one effect's numbers in full

Only numbers leave this tool; the samples stay under build/.
"""
import argparse
import json
import math
import os
import struct
import sys
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

try:
    import numpy as np
except ImportError:  # the analysis has a pure-Python path; numpy only makes it fast
    np = None

FRAME_BYTES = 15
FRAME_SAMPLES = 28

# 0x06021618: c1[4]; 0x06021620: c2[4] (s16 each, indexed by header bits 5-4).
C1 = (0, 240, 460, 392)
C2 = (0, 0, -208, -220)
COEF_ADDR = 0x06021618

# The pump's constant: frames per tick = field / 26880 = field / (28 * 16 * 60).
PUMP_DIV = 26880
RATE_SHIFT = 4          # field >> 4 = samples per second, as the SCSP is programmed
FEATURE_STEP_MS = 8     # the effect engine's tick (LPS_SFX_TICK_MS)


def rate_hz(rec, field_rate=False):
    """The playback rate of a record: what the code does (field / 16) unless
    `field_rate` asks for the field / 8 reading."""
    field = rec['rate'] * 8
    return field // 8 if field_rate else field >> RATE_SHIFT


def decode(data, nframes, prev1=0, prev2=0):
    """Decode `nframes` 15-byte frames -> list of int16 samples."""
    out = []
    p = 0
    for _ in range(nframes):
        h = data[p]
        shift = h & 0xF
        f = (h >> 4) & 3
        c1, c2 = C1[f], C2[f]
        p += 1
        for i in range(FRAME_SAMPLES):
            b = data[p + (i >> 1)]
            nib = (b >> 4) if (i & 1) == 0 else (b & 0xF)
            s = (nib << 12) - (0x10000 if nib & 8 else 0)     # sign-extended at bits 15-12
            s >>= shift                                        # arithmetic, as the SH-2's shar
            s += (c1 * prev1 >> 8) + (c2 * prev2 >> 8)
            if s > 0x7FFF:
                s = 0x7FFF
            elif s < -0x8000:
                s = -0x8000
            out.append(s)
            prev2, prev1 = prev1, s
        p += FRAME_BYTES - 1
    return out


def load():
    """-> (records, SE.SND bytes)."""
    import saturn_disc
    import sat_snd
    disc = saturn_disc.Disc.open()
    se = disc.file('SE.SND')
    return sat_snd.se_records(se), se


def decode_record(se, rec):
    return decode(se[rec['offset']:rec['offset'] + rec['bytes']], rec['frames'])


def verify_tables():
    """Compare C1/C2 with the s16 tables at 0x06021618 in A00.BIN."""
    import saturn_disc
    a00 = saturn_disc.Disc.open().program()
    raw = a00.read(COEF_ADDR, 16)
    got = struct.unpack('>8h', raw)
    want = C1 + C2
    ok = tuple(got) == want
    print(f'0x{COEF_ADDR:08X}: c1 {got[:4]} c2 {got[4:]} -> {"match" if ok else "MISMATCH, expected " + str(want)}')
    return ok


# --- analysis ---------------------------------------------------------------

def rms_envelope(samples, hz, step_ms=FEATURE_STEP_MS):
    n = max(1, hz * step_ms // 1000)
    env = []
    for i in range(0, len(samples), n):
        w = samples[i:i + n]
        if np is not None:
            r = float(np.sqrt(np.mean(np.asarray(w, dtype=np.float64) ** 2)))
        else:
            r = math.sqrt(sum(x * x for x in w) / len(w))
        env.append(r / 32768.0)
    return env


def db(x):
    return -99.0 if x <= 0 else 20 * math.log10(x)


def pitch_at(samples, hz, centre, win_ms=32, lo_hz=50, hi_hz=2500):
    """Autocorrelation pitch of a window around `centre` (sample index).
    -> (hz or None, confidence 0..1)."""
    n = hz * win_ms // 1000
    a = max(0, centre - n // 2)
    w = samples[a:a + n]
    if len(w) < n // 2:
        return None, 0.0
    mean = sum(w) / len(w)
    w = [x - mean for x in w]
    e = sum(x * x for x in w)
    if e < 1e-3 * len(w):
        return None, 0.0
    min_lag = max(2, hz // hi_hz)
    max_lag = min(len(w) - 2, hz // lo_hz)
    if max_lag <= min_lag:
        return None, 0.0
    if np is not None:
        v = np.asarray(w, dtype=np.float64)
        ac = np.correlate(v, v, mode='full')[len(v) - 1:]
        ac = ac / ac[0]
        seg = ac[min_lag:max_lag + 1]
        # first lag past the initial decline, then the best peak after it
        k = 0
        while k + 1 < len(seg) and seg[k + 1] < seg[k]:
            k += 1
        if k + 1 >= len(seg):
            return None, 0.0
        best = k + int(np.argmax(seg[k:]))
        conf = float(seg[best])
        lag = best + min_lag
    else:
        ac = []
        for lag in range(min_lag, max_lag + 1):
            s = 0.0
            for i in range(len(w) - lag):
                s += w[i] * w[i + lag]
            ac.append(s / e)
        k = 0
        while k + 1 < len(ac) and ac[k + 1] < ac[k]:
            k += 1
        if k + 1 >= len(ac):
            return None, 0.0
        best = max(range(k, len(ac)), key=lambda i: ac[i])
        conf = ac[best]
        lag = best + min_lag
    if conf < 0.3:
        return None, max(0.0, conf)
    return hz / lag, conf


def midi_of(hz):
    return 69 + 12 * math.log2(hz / 440.0)


def note_name(m):
    names = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B']
    r = int(round(m))
    return f'{names[r % 12]}{r // 12 - 1}'


def features(samples, hz):
    """The numbers a gesture is designed from."""
    n = len(samples)
    secs = n / hz
    peak = max(abs(x) for x in samples) / 32768.0 if n else 0.0
    env = rms_envelope(samples, hz)
    if env:
        pk_i = max(range(len(env)), key=lambda i: env[i])
        pk = env[pk_i]
        # last step still within 20 dB of the peak: the audible length
        thr = pk * 0.1
        last = max(i for i, e in enumerate(env) if e >= thr) if pk > 0 else 0
        attack_ms = pk_i * FEATURE_STEP_MS
        audible_ms = (last + 1) * FEATURE_STEP_MS
    else:
        pk_i = pk = last = attack_ms = audible_ms = 0
    # pitch at 10 %, 50 %, 90 % of the audible span
    span = max(1, (last + 1) * hz * FEATURE_STEP_MS // 1000)
    pts = {}
    for name, frac in (('start', 0.1), ('mid', 0.5), ('end', 0.9)):
        f, c = pitch_at(samples, hz, int(span * frac))
        pts[name] = {'hz': None if f is None else round(f, 1),
                     'midi': None if f is None else round(midi_of(f), 1),
                     'note': None if f is None else note_name(midi_of(f)),
                     'conf': round(c, 2)}
    # zero-crossing rate as a brightness / noisiness hint (crossings per second)
    zc = 0
    for i in range(1, n):
        if (samples[i] >= 0) != (samples[i - 1] >= 0):
            zc += 1
    return {
        'samples': n, 'hz': hz, 'seconds': round(secs, 3), 'peak': round(peak, 3),
        'peak_rms_db': round(db(pk), 1), 'attack_ms': attack_ms, 'audible_ms': audible_ms,
        'zcr_hz': round(zc / secs / 2, 0) if secs else 0,
        'pitch': pts,
        'env_db': [round(db(e), 0) for e in env],
    }


def fmt_pitch(p):
    if p['hz'] is None:
        return f'   --      (c{p["conf"]:.2f})'
    return f'{p["hz"]:6.0f}Hz {p["note"]:>3} (c{p["conf"]:.2f})'


def print_features(idx, f):
    p = f['pitch']
    print(f'se {idx:2d} {f["seconds"]:5.2f}s aud {f["audible_ms"]:4d}ms atk {f["attack_ms"]:3d}ms '
          f'pk {f["peak_rms_db"]:5.1f}dB zcr {f["zcr_hz"]:5.0f}  '
          f'{fmt_pitch(p["start"])} | {fmt_pitch(p["mid"])} | {fmt_pitch(p["end"])}')


def env_line(f, cols=40):
    e = f['env_db']
    if len(e) > cols:
        step = len(e) / cols
        e = [max(e[int(i * step):max(int(i * step) + 1, int((i + 1) * step))]) for i in range(cols)]
    bars = ' .:-=+*#%@'
    return ''.join(bars[min(9, max(0, int((v + 60) / 6)))] for v in e)


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--wav', action='store_true', help='write build/se/seNN.wav')
    ap.add_argument('--out', default=os.path.join(REPO, 'build', 'se'))
    ap.add_argument('--features', action='store_true')
    ap.add_argument('--json', metavar='FILE', help='write the features as JSON')
    ap.add_argument('--dump', type=lambda x: int(x, 0), metavar='N', help='one effect (decimal or 0x..)')
    ap.add_argument('--verify', action='store_true')
    ap.add_argument('--field-rate', action='store_true',
                    help='use the record field / 8 (24 kHz) instead of the code\'s / 16')
    a = ap.parse_args(argv)
    if not (a.wav or a.features or a.json or a.dump is not None or a.verify):
        ap.print_help()
        return 0
    try:
        if a.verify and not verify_tables():
            return 1
        recs, se = load()
    except Exception as e:  # saturn_disc.DiscError etc.
        print(f'sat_adpcm: {e}', file=sys.stderr)
        return 2
    want = [a.dump] if a.dump is not None else range(len(recs))
    if a.wav:
        os.makedirs(a.out, exist_ok=True)
    allf = {}
    for i in want:
        rec = recs[i]
        hz = rate_hz(rec, a.field_rate)
        pcm = decode_record(se, rec)
        if a.wav:
            path = os.path.join(a.out, f'se{i:02d}.wav')
            with wave.open(path, 'wb') as w:
                w.setnchannels(1)
                w.setsampwidth(2)
                w.setframerate(hz)
                w.writeframes(struct.pack(f'<{len(pcm)}h', *pcm))
        if a.features or a.json or a.dump is not None:
            f = features(pcm, hz)
            allf[i] = f
            if a.features or a.dump is not None:
                print_features(i, f)
            if a.dump is not None:
                print(f'  envelope (8 ms steps, dB): {" ".join(str(int(v)) for v in f["env_db"])}')
                print(f'  {env_line(f)}')
    if a.wav:
        print(f'wrote {len(list(want))} wav files under {a.out}')
    if a.json:
        os.makedirs(os.path.dirname(os.path.abspath(a.json)), exist_ok=True)
        with open(a.json, 'w') as fh:
            json.dump({str(k): v for k, v in allf.items()}, fh, indent=1)
        print(f'wrote {a.json}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
