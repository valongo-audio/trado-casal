#!/usr/bin/env python3
"""Compare a target WAV with a render, one note per WAV (E75.1, C133).

Usage:
  sound_match.py TARGET.wav RENDER.wav [--off S] [--csv FRAMES.csv]
  sound_match.py TARGET_DIR RENDER_DIR [--off S] [--csv-dir DIR]

With two folders, WAVs are paired by their au_render prefix `n<note>_v<vel>` (the rest of the name is
ignored), and the total is the mean over the pairs. Prints one summary per note and the total distance.

Per 10 ms frame (onset-aligned): RMS level, f0 (folded into the note's octave) and its drift in cents, the first harmonics relative to
the fundamental, the 1/3-octave log spectrum (31.5 Hz..16 kHz, relative dB), the spectral centroid, stereo width (Mid/Side), and the noise ratio (power
outside the harmonics). Per note: f0, attack, decay, sustain and release from the RMS envelope.

Every term of the distance is first put on a common scale where 1 is a clearly audible difference
(see SCALE), then weighted (WEIGHTS). A WAV against itself gives exactly 0.
"""
import argparse
import csv
import math
import os
import re
import struct
import sys

import numpy as np

HOP_S = 0.010            # frame hop: 10 ms
WIN_S = 0.080            # analysis window: long enough for f0 down to ~30 Hz
F0_MIN, F0_MAX = 30.0, 2000.0
N_HARM = 8               # harmonics measured per frame
FLOOR_DB = -120.0        # level of digital silence
ONSET_DB = -60.0         # onset: first sample above peak + ONSET_DB
ACTIVE_DB = -50.0        # frames below the louder file's peak + ACTIVE_DB carry no timbre terms
YIN_THRESH = 0.15        # YIN: aperiodicity under which a frame is voiced
ANCHOR_S = 1.0           # the note's octave comes from one spectrum of up to this long from the onset
ANCHOR_DB = 20.0         # a lower octave is the note's when its partial is within this of the strongest
DEFAULT_OFF = 0.25       # au_render's default note off
# 28 third-octave bands covering 31.5 Hz .. 16 kHz (ISO standard spacing, 2^(1/3) per band).
BAND_CENTERS = 31.25 * (2.0 ** (np.arange(28) / 3.0))
BAND_FLOOR_DB = -65.0    # floor relative to frame total band power (keeps high-band presence audible without noise floor dominating)

# One unit of each term = a clearly audible difference.
SCALE = {
    "pitch": 10.0,       # cents, median f0
    "drift": 10.0,       # cents, mean |f0 curve| difference (pitch envelope, vibrato)
    "envelope": 3.0,     # dB, mean |RMS curve| difference after removing the gain offset
    "adsr": 1.0,         # log2 of the attack/decay/release time ratio (1 = twice as long), sustain /6 dB
    "harmonics": 3.0,    # dB, mean |harmonic k - harmonic 1| difference
    "bands": 3.0,        # dB, mean |1/3-octave band level| difference across 31 Hz..16 kHz
    "centroid": 1.0 / 3, # octaves, mean |log2 centroid| difference
    "stereo": 0.1,       # side / (mid + side) ratio (0 = mono, 0.5 = equal M/S, 1 = pure out-of-phase)
    "noise": 0.1,        # noise ratio (0..1)
    "gain": 6.0,         # dB, overall level offset
}

# Pitch guards the comparison. The full-spectrum 1/3-octave shape
# (31 Hz..16 kHz) and RMS envelope lead, followed by centroid and stereo width; ADSR and harmonics overlap
# envelope and bands, so they stay at 1.
WEIGHTS = {
    "pitch": 3.0,
    "drift": 1.0,
    "envelope": 2.0,
    "adsr": 1.0,
    "harmonics": 1.0,
    "bands": 3.0,
    "centroid": 1.5,
    "stereo": 1.5,
    "noise": 1.0,
    "gain": 0.25,
}


# ---------------------------------------------------------------------------------------------- WAV I/O
def read_wav(path):
    """PCM 16/24/32 or float 32/64 (also WAVE_FORMAT_EXTENSIBLE). Returns (mono, side, sample rate)."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a RIFF/WAVE file")
    pos, fmt, raw = 12, None, None
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            tag, ch, sr, _, _, bits = struct.unpack("<HHIIHH", body[:16])
            if tag == 0xFFFE and len(body) >= 26:
                tag = struct.unpack("<H", body[24:26])[0]
            fmt = (tag, ch, sr, bits)
        elif cid == b"data":
            raw = body
        pos += 8 + size + (size & 1)
    if fmt is None or raw is None:
        raise ValueError(f"{path}: missing fmt or data chunk")
    tag, ch, sr, bits = fmt
    if tag == 3 and bits in (32, 64):
        x = np.frombuffer(raw[: len(raw) // (bits // 8) * (bits // 8)], dtype="<f4" if bits == 32 else "<f8")
    elif tag == 1 and bits == 16:
        x = np.frombuffer(raw[: len(raw) // 2 * 2], dtype="<i2") / 32768.0
    elif tag == 1 and bits == 32:
        x = np.frombuffer(raw[: len(raw) // 4 * 4], dtype="<i4") / 2147483648.0
    elif tag == 1 and bits == 24:
        b = np.frombuffer(raw[: len(raw) // 3 * 3], dtype=np.uint8).reshape(-1, 3).astype(np.int32)
        v = b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16)
        x = np.where(v >= 1 << 23, v - (1 << 24), v) / 8388608.0
    else:
        raise ValueError(f"{path}: unsupported WAV format (tag {tag}, {bits} bits)")
    x = np.nan_to_num(np.asarray(x, dtype=np.float64))
    frames = x[: len(x) // ch * ch].reshape(-1, ch)
    mono = frames.mean(axis=1)
    side = 0.5 * (frames[:, 0] - frames[:, 1]) if ch >= 2 else np.zeros_like(mono)
    return mono, side, sr


# ------------------------------------------------------------------------------------------- analysis
def db(x):
    return np.maximum(20.0 * np.log10(np.maximum(x, 1e-30)), FLOOR_DB)


def yin(frame, sr):
    """f0 in Hz (nan if unvoiced) and the aperiodicity of one frame (YIN, de Cheveigné & Kawahara 2002)."""
    n = len(frame)
    tmax = min(int(sr / F0_MIN), n // 2)
    tmin = max(2, int(sr / F0_MAX))
    w = n - tmax
    if w <= tmin:
        return math.nan, 1.0
    # Difference function d(tau) = sum (x[j] - x[j+tau])^2, j < w, via FFT cross-correlation.
    size = 1 << int(math.ceil(math.log2(n + w)))
    fx = np.fft.rfft(frame, size)
    fw = np.fft.rfft(frame[:w], size)
    corr = np.fft.irfft(fx * np.conj(fw), size)[: tmax + 1]
    cs = np.concatenate(([0.0], np.cumsum(frame * frame)))
    taus = np.arange(tmax + 1)
    energy_lag = cs[taus + w] - cs[taus]
    d = cs[w] + energy_lag - 2.0 * corr
    d[0] = 0.0
    cum = np.cumsum(d[1:])
    cmnd = np.ones(tmax + 1)
    cmnd[1:] = d[1:] * taus[1:] / np.maximum(cum, 1e-30)
    seg = cmnd[tmin:]
    below = np.nonzero(seg < YIN_THRESH)[0]
    if len(below):
        i = below[0]
        while i + 1 < len(seg) and seg[i + 1] < seg[i]:
            i += 1
    else:
        i = int(np.argmin(seg))
    aper = float(seg[i])
    if aper >= YIN_THRESH:
        return math.nan, min(aper, 1.0)
    t = i + tmin
    # Octave errors: a rising onset can push the dip at the true period just over the threshold, so
    # the first dip found sits at 2 or 3 periods. Prefer t/k when its dip is nearly as deep.
    for k in (3, 2):
        c = int(round(t / k))
        if c - 2 < tmin:
            continue
        j = c - 2 + int(np.argmin(cmnd[c - 2: c + 3]))
        if cmnd[j] < 2 * YIN_THRESH:
            t = j
            break
    if 1 <= t < tmax:  # parabolic interpolation of the dip
        a, b, c = cmnd[t - 1], cmnd[t], cmnd[t + 1]
        den = a - 2 * b + c
        t = t + (0.5 * (a - c) / den if den != 0 else 0.0)
    return sr / t, aper


def octave_anchor(x, sr, f0):
    """The note's fundamental, to fix the octave of every frame's f0.

    With a fundamental and its octave nearly as strong (stacked oscillators an octave apart, often
    detuned so they beat), YIN flips between them from frame to frame, and an 80 ms frame cannot tell
    a 33 Hz fundamental from its octave. One spectrum of up to ANCHOR_S from the onset resolves it:
    starting from the frames' median f0, go down an octave while that octave holds a partial within
    ANCHOR_DB of the strongest one, and up while the current one holds none. A render that really sits
    an octave away has no partial there, so its octave error still counts."""
    voiced = (~np.isnan(f0)) & (f0 > 0)
    seg = x[: int(sr * ANCHOR_S)]
    if not voiced.any() or len(seg) < 16:
        return math.nan
    spec = np.abs(np.fft.rfft(seg * np.hanning(len(seg))))
    freqs = np.fft.rfftfreq(len(seg), 1.0 / sr)
    top = spec.max()
    def strong(f):
        band = (freqs >= f * 0.94) & (freqs <= f * 1.06)
        return f >= 20.0 and band.any() and top > 0 and db(spec[band].max() / top) >= -ANCHOR_DB
    f = 2.0 ** float(np.median(np.log2(f0[voiced])))
    for _ in range(3):
        if not strong(f) and strong(2 * f):
            f *= 2
    for _ in range(3):
        if strong(f / 2):
            f /= 2
        else:
            break
    return f


def fold_octaves(f0, anchor):
    """Move every frame's f0 by whole octaves to within half an octave of the note's fundamental.
    Pitch moves wider than half an octave (a long glide) wrap around: a known limit."""
    voiced = (~np.isnan(f0)) & (f0 > 0)
    if not voiced.any() or math.isnan(anchor) or anchor <= 0:
        return f0
    lg = np.log2(f0[voiced])
    out = f0.copy()
    out[voiced] = 2.0 ** (lg - np.round(lg - math.log2(anchor)))
    return out


def analyse(x, side, sr):
    """Frame features of one note, starting at its onset."""
    # Onset uses combined L/R envelope (mid^2 + side^2) so wide stereo onsets align accurately.
    env = np.sqrt(x * x + side * side)
    peak = np.max(env) if len(env) else 0.0
    if peak <= 0:
        x = np.zeros(int(sr * WIN_S))
        side = np.zeros(int(sr * WIN_S))
        start = 0
    else:
        start = int(np.argmax(env >= peak * 10 ** (ONSET_DB / 20)))
    x = x[start:]
    side = side[start:]
    hop, win = int(round(HOP_S * sr)), int(round(WIN_S * sr))
    nfr = max(1, int(math.ceil(len(x) / hop)))
    xp = np.concatenate((np.zeros(win // 2), x, np.zeros(win)))       # frame i is centred on i * hop
    sp = np.concatenate((np.zeros(win // 2), side, np.zeros(win)))
    window = np.hanning(win)
    nfft = 1 << int(math.ceil(math.log2(win * 4)))
    freqs = np.fft.rfftfreq(nfft, 1.0 / sr)
    wsum = window.sum()
    band_factor = 2.0 ** (1.0 / 6.0)
    band_mat = np.array([((freqs >= fc / band_factor) & (freqs < fc * band_factor)).astype(np.float64)
                         for fc in BAND_CENTERS])
    out = {k: np.full(nfr, math.nan) for k in ("rms_db", "f0_hz", "aper", "centroid_hz", "noise", "stereo")}
    out["harm_db"] = np.full((nfr, N_HARM), FLOOR_DB)
    out["bands_db"] = np.full((nfr, len(BAND_CENTERS)), BAND_FLOOR_DB)
    frame = lambda buf, i: buf[i * hop: i * hop + win]
    for i in range(nfr):
        seg = frame(xp, i)
        sseg = frame(sp, i)
        c0, c1 = win // 2 - hop // 2, win // 2 + hop - hop // 2
        centre = seg[c0:c1]
        scentre = sseg[c0:c1]
        m_rms = float(np.sqrt(np.mean(centre * centre))) if len(centre) else 0.0
        s_rms = float(np.sqrt(np.mean(scentre * scentre))) if len(scentre) else 0.0
        # Total L+R stereo energy for RMS envelope (prevents phase-cancelled stereo from looking silent).
        tot_rms = math.sqrt(m_rms * m_rms + s_rms * s_rms)
        out["rms_db"][i] = db(tot_rms)
        out["stereo"][i] = s_rms / (m_rms + s_rms) if (m_rms + s_rms) > 1e-12 else math.nan
        out["f0_hz"][i], out["aper"][i] = yin(seg, sr)
    out["f0_hz"] = fold_octaves(out["f0_hz"], octave_anchor(x, sr, out["f0_hz"]))
    for i in range(nfr):
        seg = frame(xp, i)
        sseg = frame(sp, i)
        f0 = out["f0_hz"][i]
        spec_m = np.abs(np.fft.rfft(seg * window, nfft)) * 2.0 / wsum
        spec_s = np.abs(np.fft.rfft(sseg * window, nfft)) * 2.0 / wsum
        power = spec_m * spec_m + spec_s * spec_s  # L+R combined power (average of L and R power spectra)
        total = power.sum()
        out["centroid_hz"][i] = (freqs * power).sum() / total if total > 0 else math.nan
        if total > 0:
            bp = band_mat @ power
            out["bands_db"][i] = np.maximum(10.0 * np.log10(np.maximum(bp / total, 1e-30)), BAND_FLOOR_DB)
        if math.isnan(f0) or total <= 0:
            out["noise"][i] = 1.0 if total > 0 else math.nan
            continue
        harm_power = 0.0
        half = max(f0 * 0.25, 2.0 * sr / win)  # half-band around each harmonic: main lobe or f0/4
        df = sr / nfft
        n_bins = len(freqs)
        max_k = int(min(freqs[-1], 20000.0) / f0)
        for k in range(1, max_k + 1):
            center = k * f0
            lo = max(0, int(math.ceil((center - half) / df)))
            hi = min(n_bins, int(math.floor((center + half) / df)) + 1)
            if lo >= hi:
                continue
            harm_power += float(power[lo:hi].sum())
            if k <= N_HARM:
                out["harm_db"][i, k - 1] = db(math.sqrt(float(power[lo:hi].max())))
        out["noise"][i] = float(np.clip(1.0 - harm_power / total, 0.0, 1.0))
    return out


def summary(fr, off_s):
    """Note-level values from the frame features."""
    rms = fr["rms_db"]
    n = len(rms)
    ipk = int(np.argmax(rms))
    pk = rms[ipk]
    t = lambda i: i * HOP_S
    # Attack: from 40 dB under the peak to 1 dB under it.
    a0 = int(np.argmax(rms >= pk - 40.0))
    a1 = int(np.argmax(rms >= pk - 1.0))
    attack = max(t(a1 - a0), HOP_S)
    ioff = min(int(round(off_s / HOP_S)), n - 1)
    # Sustain: median level over the 50 ms before the note off (or the peak if the off comes first).
    sus = float(np.median(rms[max(ipk, ioff - 5): ioff + 1])) if ioff > ipk else pk
    # Decay: from the peak until 90 % of the way (in dB) down to the sustain.
    target = pk - 0.9 * (pk - sus)
    after = np.nonzero(rms[ipk: ioff + 1] <= target)[0] if ioff > ipk else []
    decay = max(t(after[0]) if len(after) else t(max(ioff - ipk, 0)), HOP_S)
    # Release: from the note off until 40 dB under the level at the off.
    lvl = rms[ioff]
    rel = np.nonzero(rms[ioff:] <= lvl - 40.0)[0]
    release = max(t(rel[0]) if len(rel) else t(n - ioff), HOP_S)
    voiced = (~np.isnan(fr["f0_hz"])) & (fr["f0_hz"] > 0)
    f0 = float(np.median(fr["f0_hz"][voiced])) if voiced.any() else math.nan
    return {"peak_db": pk, "attack_s": attack, "decay_s": decay, "sustain_db": sus - pk,
            "release_s": release, "f0_hz": f0, "voiced": float(voiced.mean())}


def cents(f, ref):
    return 1200.0 * np.log2(f / ref)


def pad(fr, n):
    m = len(fr["rms_db"])
    if m >= n:
        return fr
    fill = {"rms_db": FLOOR_DB, "f0_hz": math.nan, "aper": 1.0, "centroid_hz": math.nan, "noise": math.nan, "stereo": math.nan}
    out = {k: np.concatenate((v, np.full(n - m, fill[k]))) for k, v in fr.items() if k not in ("harm_db", "bands_db")}
    out["harm_db"] = np.vstack((fr["harm_db"], np.full((n - m, N_HARM), FLOOR_DB)))
    out["bands_db"] = np.vstack((fr["bands_db"], np.full((n - m, len(BAND_CENTERS)), BAND_FLOOR_DB)))
    return out


def wmean(values, weights):
    ok = ~np.isnan(values) & (weights > 0)
    return float(np.sum(values[ok] * weights[ok]) / np.sum(weights[ok])) if ok.any() else 0.0


def compare_features(fa_in, fb_in, off_s, csv_path=None):
    n = max(len(fa_in["rms_db"]), len(fb_in["rms_db"]))
    fa, fb = pad(fa_in, n), pad(fb_in, n)
    sa, sb = summary(fa, off_s), summary(fb, off_s)

    # Frames that carry timbre terms: either file above the louder peak + ACTIVE_DB, weighted by level.
    top = max(sa["peak_db"], sb["peak_db"])
    lvl = np.maximum(fa["rms_db"], fb["rms_db"])
    act = lvl > top + ACTIVE_DB
    w = np.where(act, 10 ** ((lvl - top) / 20), 0.0)  # linear amplitude weight

    terms = {}
    # Pitch: median f0, then the f0 curve (each relative to its own median).
    if np.isnan(sa["f0_hz"]) or np.isnan(sb["f0_hz"]):
        terms["pitch"] = 0.0 if np.isnan(sa["f0_hz"]) and np.isnan(sb["f0_hz"]) else 1200.0
        da_c = db_c = np.full(n, math.nan)
    else:
        terms["pitch"] = abs(float(cents(sa["f0_hz"], sb["f0_hz"])))
        da_c, db_c = cents(fa["f0_hz"], sa["f0_hz"]), cents(fb["f0_hz"], sb["f0_hz"])
    terms["drift"] = wmean(np.abs(da_c - db_c), w)
    # Envelope: RMS curves with each peak at 0 dB, clamped at the active floor.
    ea = np.maximum(fa["rms_db"] - sa["peak_db"], ACTIVE_DB)
    eb = np.maximum(fb["rms_db"] - sb["peak_db"], ACTIVE_DB)
    terms["envelope"] = float(np.mean(np.abs(ea - eb)[act])) if act.any() else 0.0
    terms["gain"] = abs(sa["peak_db"] - sb["peak_db"])
    terms["adsr"] = float(np.mean([abs(math.log2(sa[k] / sb[k])) for k in ("attack_s", "decay_s", "release_s")]
                                  + [abs(sa["sustain_db"] - sb["sustain_db"]) / 6.0]))
    # Harmonics 2..N relative to the first, on frames voiced in both.
    both = ~np.isnan(fa["f0_hz"]) & ~np.isnan(fb["f0_hz"])
    ha = fa["harm_db"][:, 1:] - fa["harm_db"][:, :1]
    hb = fb["harm_db"][:, 1:] - fb["harm_db"][:, :1]
    hd = np.mean(np.abs(np.clip(ha, -60, 60) - np.clip(hb, -60, 60)), axis=1)
    terms["harmonics"] = wmean(np.where(both, hd, math.nan), w)
    # 1/3-octave spectrum (31 Hz..16 kHz) in dB relative to frame total power.
    bd = np.mean(np.abs(fa["bands_db"] - fb["bands_db"]), axis=1)
    terms["bands"] = wmean(bd, w)
    ca = np.log2(np.maximum(fa["centroid_hz"], 1.0))
    cb = np.log2(np.maximum(fb["centroid_hz"], 1.0))
    terms["centroid"] = wmean(np.abs(ca - cb), w)
    terms["stereo"] = wmean(np.abs(fa["stereo"] - fb["stereo"]), w)
    terms["noise"] = wmean(np.abs(fa["noise"] - fb["noise"]), w)

    parts = {k: WEIGHTS[k] * terms[k] / SCALE[k] for k in terms}
    total = float(sum(parts.values()))

    if csv_path:
        os.makedirs(os.path.dirname(os.path.abspath(csv_path)), exist_ok=True)
        with open(csv_path, "w", newline="") as f:
            cw = csv.writer(f)
            cols = ["rms_db", "f0_hz", "f0_cents", "centroid_hz", "stereo", "noise"] + [f"h{k}_db" for k in range(1, N_HARM + 1)]
            cw.writerow(["frame", "time_s", "active"] + [f"{s}_{c}" for s in ("a", "b") for c in cols])
            for i in range(n):
                row = [i, f"{i * HOP_S:.3f}", int(act[i])]
                for fr, dc in ((fa, da_c), (fb, db_c)):
                    row += [fmt(fr["rms_db"][i]), fmt(fr["f0_hz"][i]), fmt(dc[i]), fmt(fr["centroid_hz"][i]),
                            fmt(fr["stereo"][i], 4), fmt(fr["noise"][i], 4)] + [fmt(v) for v in fr["harm_db"][i]]
                cw.writerow(row)
    return total, parts, terms, sa, sb


def compare(path_a, path_b, off_s, csv_path=None):
    xa, sa_side, sra = read_wav(path_a)
    xb, sb_side, srb = read_wav(path_b)
    return compare_features(analyse(xa, sa_side, sra), analyse(xb, sb_side, srb), off_s, csv_path)


def fmt(v, nd=2):
    return "" if v is None or (isinstance(v, float) and math.isnan(v)) or (isinstance(v, np.floating) and np.isnan(v)) else f"{float(v):.{nd}f}"


def note_key(name):
    m = re.match(r"(n\d+_v\d+)", name)
    return m.group(1) if m else os.path.splitext(name)[0]


def report(label, total, parts, terms, sa, sb):
    print(f"== {label}")
    print("   note      f0 Hz   attack s  decay s  sustain dB  release s  peak dB")
    for tag, s in (("target", sa), ("render", sb)):
        print(f"   {tag:7s} {fmt(s['f0_hz'], 1):>8s} {s['attack_s']:9.3f} {s['decay_s']:8.3f} {s['sustain_db']:11.1f}"
              f" {s['release_s']:10.3f} {s['peak_db']:8.1f}")
    print("   term        raw        scaled")
    for k in SCALE:
        print(f"   {k:10s} {terms[k]:9.3f} {parts[k]:9.3f}")
    print(f"   distance {total:.3f}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("target")
    ap.add_argument("render")
    ap.add_argument("--off", type=float, default=DEFAULT_OFF, help="note off in seconds from the onset (default 0.25, au_render's)")
    ap.add_argument("--csv", help="frame CSV (two files)")
    ap.add_argument("--csv-dir", help="folder for one frame CSV per note (two folders)")
    args = ap.parse_args()

    if os.path.isdir(args.target) != os.path.isdir(args.render):
        sys.exit("give two WAV files or two folders")
    if not os.path.isdir(args.target):
        total, parts, terms, sa, sb = compare(args.target, args.render, args.off, args.csv)
        report(os.path.basename(args.target) + " vs " + os.path.basename(args.render), total, parts, terms, sa, sb)
        print(f"total {total:.3f}")
        return
    wavs = lambda d: {note_key(f): os.path.join(d, f) for f in sorted(os.listdir(d)) if f.lower().endswith(".wav")}
    ta, rb = wavs(args.target), wavs(args.render)
    keys = sorted(set(ta) & set(rb))
    if not keys:
        sys.exit("no WAVs paired by n<note>_v<vel> between the two folders")
    for k in sorted(set(ta) ^ set(rb)):
        print(f"unpaired: {k}", file=sys.stderr)
    totals = []
    for k in keys:
        csv_path = os.path.join(args.csv_dir, k + ".csv") if args.csv_dir else None
        total, parts, terms, sa, sb = compare(ta[k], rb[k], args.off, csv_path)
        report(k, total, parts, terms, sa, sb)
        totals.append(total)
    print(f"total {float(np.mean(totals)):.3f} (mean of {len(totals)} notes)")


if __name__ == "__main__":
    main()
