#!/usr/bin/env python3
"""Validate Casal Vital (.vital) presets against VITAL-CONTRACT.md (E75.3c, C133).

Usage:
  build/sound-env/bin/python casal/tools/vital_check.py <preset_or_dir>... \\
      [--role bass|chords|arpeggio|arp|melody|lead|pad] [--render] [--seq-render PATH] [--json]

Checks:
  1. JSON contract (VITAL-CONTRACT.md §2-§6): schema, brand-clean metadata, MPE off,
     pitch_bend_range == 2.0, role polyphony/legato/portamento, native MIDI modulations
     (mod_wheel, slide, velocity + power curve + velocity_track), 4 fixed Macros
     (Brightness, Movement, Space, Grit), active filter & oscillator routing antitraps,
     nominal pitch guard, bass stereo hygiene, and CPU unison/oversampling budget.
  2. Real audio validation (--render via seq_render + Vital AU): base RMS/peak/silence,
     bass <120 Hz mono ratio, velocity spectral response (v60 vs v115), CC 1 response
     (0 vs 127), CC 74 response (0 vs 127), and 4-note chord headroom for chords/pad.

Exit codes:
  0  all presets passed
  1  one or more presets failed validation
  2  CLI or runtime configuration error
"""
import argparse
import concurrent.futures
import json
import math
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

_TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if _TOOLS_DIR not in sys.path:
    sys.path.insert(0, _TOOLS_DIR)

import sound_match  # noqa: E402

TOL = 1e-4
MOD_EPS = 1e-4
LEAD_IN_S = 0.050
ACTIVE_RMS_DROP_DB = 20.0
SILENCE_DB = -40.0
PEAK_LIMIT = 0.98
RMS_MIN_DB = -16.0
RMS_MAX_DB = -10.0
BASS_LOW_STEREO_MAX = 0.20

ROLE_ALIASES = {
    "bass": "bass",
    "chords": "chords",
    "chord": "chords",
    "arpeggio": "arpeggio",
    "arp": "arpeggio",
    "melody": "melody",
    "lead": "melody",
    "pad": "pad",
    "pads": "pad",
}

STYLE_ALIASES = {
    **ROLE_ALIASES,
    "keys": "chords",
    "key": "chords",
    "sequence": "arpeggio",
    "seq": "arpeggio",
}

CLI_ROLE_CHOICES = ("bass", "chords", "arpeggio", "arp", "melody", "lead", "pad")

FIXED_MACROS = (
    ("macro1", "Brightness", "macro_control_1"),
    ("macro2", "Movement", "macro_control_2"),
    ("macro3", "Space", "macro_control_3"),
    ("macro4", "Grit", "macro_control_4"),
)

# Third-party synthesizer/brand names prohibited in preset metadata (AGPL/originality policy).
BRAND_RE = re.compile(
    r"\b(?:moog|legend|diva|prophet|juno|oberheim|roland|serum|massive|sylenth|u-he|arturia|synapse)\b",
    re.IGNORECASE,
)

# Destinations that only change VCA level or pan, not timbre.
NON_TIMBRAL_DESTS = frozenset({"volume", "voice_amplitude"})

# Authoritative per-role contract parameters from casal/docs/VITAL-CONTRACT.md §3-§5.
ROLE_SPEC = {
    "bass": {
        "polyphony": 1.0,
        "legato": 1.0,
        "portamento_force": (0.0, 1.0),
        "portamento_time_range": (-4.5, -2.0),
        "portamento_off_max": None,
        "vel_power": (-1.2, -0.8),
        "vel_track": (0.15, 0.35),
        "unison_per_osc": 4,
        "unison_sum": 8,
        "ref_note": 36,
        "dur_s": 0.60,
        "total_s": 1.10,
        "chord": None,
    },
    "melody": {
        "polyphony": 1.0,
        "legato": 1.0,
        "portamento_force": (0.0,),
        "portamento_time_range": (-4.5, -2.5),
        "portamento_off_max": None,
        "vel_power": (-1.0, -0.5),
        "vel_track": (0.20, 0.40),
        "unison_per_osc": 4,
        "unison_sum": 8,
        "ref_note": 60,
        "dur_s": 0.60,
        "total_s": 1.10,
        "chord": None,
    },
    "arpeggio": {
        "polyphony": 8.0,
        "legato": 0.0,
        "portamento_force": None,
        "portamento_time_range": None,
        "portamento_off_max": -9.9,
        "vel_power": (-1.0, -0.5),
        "vel_track": (0.20, 0.40),
        "unison_per_osc": 4,
        "unison_sum": 6,
        "ref_note": 60,
        "dur_s": 0.25,
        "total_s": 0.85,
        "chord": None,
    },
    "chords": {
        "polyphony": 16.0,
        "legato": 0.0,
        "portamento_force": None,
        "portamento_time_range": None,
        "portamento_off_max": -9.9,
        "vel_power": (-0.5, 0.2),
        "vel_track": (0.25, 0.45),
        "unison_per_osc": 3,
        "unison_sum": 6,
        "ref_note": 48,
        "dur_s": 0.80,
        "total_s": 1.60,
        "chord": {"notes": (48, 55, 59, 64), "vel": 120, "dur_s": 0.90, "total_s": 1.80},
    },
    "pad": {
        "polyphony": 16.0,
        "legato": 0.0,
        "portamento_force": None,
        "portamento_time_range": None,
        "portamento_off_max": -9.9,
        "vel_power": (-0.3, 0.4),
        "vel_track": (0.15, 0.35),
        "unison_per_osc": 4,
        "unison_sum": 8,
        "ref_note": 48,
        "dur_s": 1.80,
        "total_s": 2.80,
        "chord": {"notes": (48, 55, 59, 64), "vel": 120, "dur_s": 2.00, "total_s": 3.00},
    },
}


# ------------------------------------------------------------------------------------------- helpers
def _is_num(v):
    return isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(float(v))


def _get_num(settings, key, default=None):
    v = settings.get(key, default)
    return float(v) if _is_num(v) else None


def _approx_eq(val, target, tol=TOL):
    return val is not None and abs(val - target) <= tol


def _in_range(val, lo, hi, tol=TOL):
    return val is not None and (lo - tol) <= val <= (hi + tol)


def _is_timbral_dest(dest):
    return bool(dest) and dest not in NON_TIMBRAL_DESTS and not dest.endswith("_pan")


def _safe_float(v):
    if v is None:
        return None
    f = float(v)
    return None if (math.isnan(f) or math.isinf(f)) else f


def normalize_role(raw):
    if raw is None:
        return None
    return ROLE_ALIASES.get(raw.strip().lower())


def infer_role(preset_path, data):
    """Infer role from parent directory name(s) or Vital's preset_style metadata."""
    p = Path(preset_path).resolve()
    # Check immediate parent first, then grandparent (supports nested role folders).
    for ancestor in (p.parent, p.parent.parent):
        name = ancestor.name.strip().lower()
        if name in ROLE_ALIASES:
            return ROLE_ALIASES[name]
    if isinstance(data, dict):
        style = data.get("preset_style")
        if isinstance(style, str):
            mapped = STYLE_ALIASES.get(style.strip().lower())
            if mapped:
                return mapped
    return None


def resolve_seq_render(cli_path):
    """Locate the seq_render binary from CLI arg, SEQ_RENDER env, or standard paths."""
    if cli_path:
        p = Path(cli_path).expanduser()
        if p.is_file() and os.access(p, os.X_OK):
            return str(p)
        return None
    candidates = []
    env_path = os.environ.get("SEQ_RENDER")
    if env_path:
        candidates.append(Path(env_path).expanduser())
    repo_root = Path(__file__).resolve().parents[2]
    candidates.append(repo_root.parent / "drum-synth" / "build" / "tools" / "seq_render")
    for cand in candidates:
        if cand.is_file() and os.access(cand, os.X_OK):
            return str(cand)
    return None


def discover_presets(inputs):
    """Expand files and directories into an ordered list of preset paths."""
    found = []
    seen = set()
    for raw in inputs:
        p = Path(raw).expanduser()
        if not p.exists():
            raise FileNotFoundError(f"path does not exist: {raw}")
        if p.is_dir():
            files = sorted(
                (f for f in p.rglob("*") if f.is_file() and f.suffix.lower() == ".vital"),
                key=lambda x: str(x),
            )
            for f in files:
                rp = str(f.resolve())
                if rp not in seen:
                    seen.add(rp)
                    found.append(str(f))
        elif p.is_file():
            rp = str(p.resolve())
            if rp not in seen:
                seen.add(rp)
                found.append(str(p))
        else:
            raise ValueError(f"unsupported path type: {raw}")
    return found


# -------------------------------------------------------------------------------------- JSON checks
def extract_active_modulations(settings):
    """Return list of active (non-bypassed, non-zero amount) modulation dicts."""
    mods = settings.get("modulations")
    if not isinstance(mods, list):
        return []
    active = []
    for idx, entry in enumerate(mods):
        if not isinstance(entry, dict):
            continue
        src = entry.get("source")
        dst = entry.get("destination")
        if not (isinstance(src, str) and src and isinstance(dst, str) and dst):
            continue
        slot = idx + 1
        amt = _get_num(settings, f"modulation_{slot}_amount", 0.0)
        bypass = _get_num(settings, f"modulation_{slot}_bypass", 0.0)
        power = _get_num(settings, f"modulation_{slot}_power", 0.0)
        if amt is None:
            amt = 0.0
        if bypass is None:
            bypass = 0.0
        if power is None:
            power = 0.0
        if abs(amt) > MOD_EPS and bypass < 0.5:
            active.append({
                "slot": slot,
                "source": src,
                "destination": dst,
                "amount": amt,
                "power": power,
            })
    return active


def validate_json_contract(data, role):
    """Validate Vital preset JSON dict against VITAL-CONTRACT.md §2-§6. Returns list of violations."""
    violations = []
    spec = ROLE_SPEC[role]

    if not isinstance(data, dict):
        return ["root JSON must be an object"]

    # 1. Schema and metadata
    preset_name = data.get("preset_name")
    if not isinstance(preset_name, str) or not preset_name.strip():
        violations.append("metadata: preset_name must be a non-empty string")

    for field in ("preset_name", "author", "comments"):
        val = data.get(field)
        if isinstance(val, str) and val:
            m = BRAND_RE.search(val)
            if m:
                violations.append(
                    f"metadata: prohibited third-party brand '{m.group(0)}' found in {field}"
                )

    settings = data.get("settings")
    if not isinstance(settings, dict):
        violations.append("schema: missing or non-object 'settings'")
        return violations

    modulations = settings.get("modulations")
    if not isinstance(modulations, list):
        violations.append("schema: missing or non-list 'settings.modulations'")
        return violations

    # 2. Base MIDI settings
    if "mpe_enabled" in settings:
        mpe = _get_num(settings, "mpe_enabled")
        if not _approx_eq(mpe, 0.0):
            violations.append(f"midi: mpe_enabled must be 0.0 (got {settings.get('mpe_enabled')!r})")

    pb = _get_num(settings, "pitch_bend_range")
    if not _approx_eq(pb, 2.0):
        violations.append(f"midi: pitch_bend_range must be 2.0 (got {settings.get('pitch_bend_range')!r})")

    # 3. Role polyphony & glide rules (§4)
    poly = _get_num(settings, "polyphony")
    if not _approx_eq(poly, spec["polyphony"]):
        violations.append(
            f"role({role}): polyphony must be {int(spec['polyphony'])} (got {settings.get('polyphony')!r})"
        )

    legato = _get_num(settings, "legato")
    if not _approx_eq(legato, spec["legato"]):
        violations.append(
            f"role({role}): legato must be {int(spec['legato'])} (got {settings.get('legato')!r})"
        )

    if spec["portamento_force"] is not None:
        pf = _get_num(settings, "portamento_force")
        allowed = spec["portamento_force"]
        if not any(_approx_eq(pf, a) for a in allowed):
            allowed_str = " or ".join(str(int(a)) for a in allowed)
            violations.append(
                f"role({role}): portamento_force must be {allowed_str} (got {settings.get('portamento_force')!r})"
            )

    pt = _get_num(settings, "portamento_time")
    if spec["portamento_time_range"] is not None:
        lo, hi = spec["portamento_time_range"]
        if not _in_range(pt, lo, hi):
            violations.append(
                f"role({role}): portamento_time must be in [{lo}, {hi}] (got {settings.get('portamento_time')!r})"
            )
    elif spec["portamento_off_max"] is not None:
        pmax = spec["portamento_off_max"]
        if pt is None or pt > pmax + TOL:
            violations.append(
                f"role({role}): portamento_time must be <= {pmax} (off) (got {settings.get('portamento_time')!r})"
            )

    # 4. Native MIDI sources & velocity calibration (§2, §3)
    active_mods = extract_active_modulations(settings)
    by_source = {}
    for m in active_mods:
        by_source.setdefault(m["source"], []).append(m)

    if not by_source.get("mod_wheel"):
        violations.append("midi: missing active modulation from 'mod_wheel' (CC 1)")

    if not by_source.get("slide"):
        violations.append("midi: missing active modulation from 'slide' (CC 74)")

    vel_mods = by_source.get("velocity", [])
    vel_timbral = [m for m in vel_mods if _is_timbral_dest(m["destination"])]
    if not vel_timbral:
        violations.append(
            "velocity: missing active timbral modulation from 'velocity' (e.g. filter cutoff/env/drive)"
        )
    else:
        p_lo, p_hi = spec["vel_power"]
        if not any(_in_range(m["power"], p_lo, p_hi) for m in vel_timbral):
            got = ", ".join(
                f"slot {m['slot']}->{m['destination']}: power={m['power']:.3f}" for m in vel_timbral
            )
            violations.append(
                f"velocity: modulation_N_power for role '{role}' must be in [{p_lo}, {p_hi}] (got {got})"
            )

    vt = _get_num(settings, "velocity_track")
    vt_lo, vt_hi = spec["vel_track"]
    if not _in_range(vt, vt_lo, vt_hi):
        violations.append(
            f"velocity: velocity_track for role '{role}' must be in [{vt_lo}, {vt_hi}] "
            f"(got {settings.get('velocity_track')!r})"
        )

    # 5. All 4 fixed Macros (§2)
    for top_key, expected_name, mod_src in FIXED_MACROS:
        actual_name = data.get(top_key)
        if actual_name != expected_name:
            violations.append(
                f"macros: {top_key} must be '{expected_name}' (got {actual_name!r})"
            )
        if not by_source.get(mod_src):
            violations.append(
                f"macros: missing active modulation from '{mod_src}' ({expected_name})"
            )

    # 6. Active filter & oscillator routing antitraps (§5)
    f1_on = (_get_num(settings, "filter_1_on", 0.0) or 0.0) >= 0.5
    f2_on = (_get_num(settings, "filter_2_on", 0.0) or 0.0) >= 0.5
    if not (f1_on or f2_on):
        violations.append("routing: at least one of filter_1_on or filter_2_on must be 1")

    enabled_oscs = [
        n for n in (1, 2, 3) if (_get_num(settings, f"osc_{n}_on", 0.0) or 0.0) >= 0.5
    ]
    if not enabled_oscs:
        violations.append("routing: at least one of osc_1_on..osc_3_on must be 1")

    for n in enabled_oscs:
        dest_num = _get_num(settings, f"osc_{n}_destination", 0.0)
        dest = int(round(dest_num)) if dest_num is not None else -1
        if dest == 3:
            violations.append(
                f"routing: osc_{n}_destination is 3 (Direct Out); enabled oscillator must route to a filter"
            )
        elif dest == 0:
            if not f1_on:
                violations.append(
                    f"routing: osc_{n}_destination is 0 (Filter 1), but filter_1_on is 0"
                )
        elif dest == 1:
            if not f2_on:
                violations.append(
                    f"routing: osc_{n}_destination is 1 (Filter 2), but filter_2_on is 0"
                )
        elif dest == 2:
            if not (f1_on or f2_on):
                violations.append(
                    f"routing: osc_{n}_destination is 2 (Filter 1+2), but both filters are off"
                )
        else:
            violations.append(
                f"routing: osc_{n}_destination is {dest_num!r}; must route to an enabled filter (0, 1, or 2)"
            )

    # 7. Nominal pitch guard, bass stereo hygiene & CPU budget (§5)
    unison_sum = 0.0
    for n in enabled_oscs:
        tr = _get_num(settings, f"osc_{n}_transpose", 0.0)
        if tr is None or tr < -12.0 - TOL:
            violations.append(
                f"pitch: osc_{n}_transpose is {settings.get(f'osc_{n}_transpose')!r} "
                f"(must be >= -12.0; avoid accidental -24)"
            )
        uni = _get_num(settings, f"osc_{n}_unison_voices", 1.0)
        if uni is None:
            uni = 1.0
        unison_sum += uni
        if uni > spec["unison_per_osc"] + TOL:
            violations.append(
                f"cpu({role}): osc_{n}_unison_voices is {uni:g} (max {spec['unison_per_osc']} per osc)"
            )
        if role == "bass" and uni > 1.0 + TOL and (tr is not None and tr <= 0.0 + TOL):
            spread = _get_num(settings, f"osc_{n}_stereo_spread", 0.0)
            if spread is None or spread > 0.35 + TOL:
                violations.append(
                    f"bass-stereo: osc_{n}_stereo_spread is {settings.get(f'osc_{n}_stereo_spread')!r} "
                    f"(must be <= 0.35 when unison > 1 and transpose <= 0)"
                )

    if unison_sum > spec["unison_sum"] + TOL:
        violations.append(
            f"cpu({role}): total enabled unison voices is {unison_sum:g} (max {spec['unison_sum']})"
        )

    oversampling = _get_num(settings, "oversampling", 0.0)
    if oversampling is None or oversampling > 1.0 + TOL:
        violations.append(
            f"cpu: oversampling is {settings.get('oversampling')!r} (must be <= 1.0)"
        )

    if role == "bass":
        if (_get_num(settings, "reverb_on", 0.0) or 0.0) >= 0.5:
            pre_low = _get_num(settings, "reverb_pre_low_cutoff", 0.0)
            if pre_low is None or pre_low < 45.0 - TOL:
                violations.append(
                    f"bass-stereo: reverb_on is 1 with reverb_pre_low_cutoff={settings.get('reverb_pre_low_cutoff')!r} "
                    f"(must be >= 45.0)"
                )
        if (_get_num(settings, "delay_on", 0.0) or 0.0) >= 0.5:
            d_cut = _get_num(settings, "delay_filter_cutoff", 0.0)
            if d_cut is None or d_cut < 55.0 - TOL:
                violations.append(
                    f"bass-stereo: delay_on is 1 with delay_filter_cutoff={settings.get('delay_filter_cutoff')!r} "
                    f"(must be >= 55.0)"
                )

    return violations


# ------------------------------------------------------------------------------------ audio helpers
def write_events_csv(path, notes, dur_s, vel, cc1=0, cc74=0, lead_in_s=LEAD_IN_S):
    lines = [
        f"cc,0.000,1,{int(cc1)}",
        f"cc,0.000,74,{int(cc74)}",
    ]
    for midi_note in notes:
        lines.append(f"note,{lead_in_s:.3f},{dur_s:.3f},{int(midi_note)},{int(vel)}")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")


def run_seq_render(seq_render_bin, preset_path, csv_path, wav_path, total_s):
    cmd = [
        seq_render_bin,
        "Tyte",
        "Vita",
        csv_path,
        wav_path,
        f"{total_s:.3f}",
        f"vitalpreset={preset_path}",
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or "").strip()
        raise RuntimeError(f"seq_render failed (exit {proc.returncode}): {detail}")


def run_seq_render_batch(seq_render_bin, batch_entries, tsv_path):
    """Render multiple (preset_path, csv_path, wav_path, total_s) jobs in one AU instance."""
    lines = [
        f"{csv_path}\t{wav_path}\t{total_s:.3f}\t{preset_path}"
        for preset_path, csv_path, wav_path, total_s in batch_entries
    ]
    with open(tsv_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    cmd = [seq_render_bin, "Tyte", "Vita", f"batch={tsv_path}"]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or "").strip()
        raise RuntimeError(f"seq_render batch failed (exit {proc.returncode}): {detail}")


def _stereo_rms_db(mono, side):
    if len(mono) == 0:
        return sound_match.FLOOR_DB
    # Average stereo power: 0.5 * (L^2 + R^2) = mono^2 + side^2.
    rms = math.sqrt(float(np.mean(mono * mono + side * side)))
    return float(sound_match.db(rms))


def _hi1k_relative_db_frames(mono, side, sr, fr):
    """Amplitude-weighted mean of per-frame relative power >= 1 kHz (dB, floored at BAND_FLOOR_DB)."""
    # Re-align to onset identically to sound_match.analyse so frame indices match fr.
    env = np.sqrt(mono * mono + side * side)
    peak = float(np.max(env)) if len(env) else 0.0
    if peak <= 0.0:
        return sound_match.BAND_FLOOR_DB
    start = int(np.argmax(env >= peak * 10.0 ** (sound_match.ONSET_DB / 20.0)))
    x = mono[start:]
    s = side[start:]
    hop = int(round(sound_match.HOP_S * sr))
    win = int(round(sound_match.WIN_S * sr))
    nfr = len(fr["rms_db"])
    xp = np.concatenate((np.zeros(win // 2), x, np.zeros(win)))
    sp = np.concatenate((np.zeros(win // 2), s, np.zeros(win)))
    window = np.hanning(win)
    nfft = 1 << int(math.ceil(math.log2(win * 4)))
    freqs = np.fft.rfftfreq(nfft, 1.0 / sr)
    hi_mask = freqs >= 1000.0

    rms_db = fr["rms_db"]
    peak_db = float(np.max(rms_db))
    if peak_db <= sound_match.FLOOR_DB + 1.0:
        return sound_match.BAND_FLOOR_DB
    act = rms_db >= peak_db - ACTIVE_RMS_DROP_DB
    weights = np.where(act, 10.0 ** ((rms_db - peak_db) / 20.0), 0.0)

    vals = np.full(nfr, math.nan)
    for i in np.nonzero(act)[0]:
        seg = xp[i * hop: i * hop + win]
        sseg = sp[i * hop: i * hop + win]
        spec_m = np.abs(np.fft.rfft(seg * window, nfft))
        spec_s = np.abs(np.fft.rfft(sseg * window, nfft))
        power = spec_m * spec_m + spec_s * spec_s
        total = float(power.sum())
        if total > 0.0:
            hi_ratio = float(power[hi_mask].sum()) / total
            vals[i] = max(10.0 * math.log10(max(hi_ratio, 1e-30)), sound_match.BAND_FLOOR_DB)
    return sound_match.wmean(vals, weights)


def _low_band_stereo_ratio(mono, side, sr, cutoff_hz=120.0):
    """Compute side_rms / (mid_rms + side_rms) strictly below cutoff_hz via windowed FFT."""
    n = len(mono)
    if n < 16:
        return 0.0
    win = np.hanning(n)
    m_spec = np.fft.rfft(mono * win)
    s_spec = np.fft.rfft(side * win)
    freqs = np.fft.rfftfreq(n, 1.0 / sr)
    mask = (freqs > 0.0) & (freqs < cutoff_hz)
    if not mask.any():
        return 0.0
    m_rms = math.sqrt(float(np.sum(np.abs(m_spec[mask]) ** 2)))
    s_rms = math.sqrt(float(np.sum(np.abs(s_spec[mask]) ** 2)))
    denom = m_rms + s_rms
    return (s_rms / denom) if denom > 1e-12 else 0.0


def analyse_render(wav_path, dur_s, lead_in_s=LEAD_IN_S, compute_low_stereo=False, spectral=True):
    """Vectorized measurement of peak, active/note/tail RMS, centroid, >1 kHz energy, and stereo."""
    mono, side, sr = sound_match.read_wav(wav_path)
    left = mono + side
    right = mono - side
    peak = float(max(np.max(np.abs(left)), np.max(np.abs(right)))) if len(mono) else 0.0

    env = np.sqrt(mono * mono + side * side)
    env_peak = float(np.max(env)) if len(env) else 0.0
    if env_peak <= 0.0:
        x = np.zeros(int(sr * sound_match.WIN_S), dtype=np.float64)
        s = np.zeros(int(sr * sound_match.WIN_S), dtype=np.float64)
    else:
        start = int(np.argmax(env >= env_peak * 10.0 ** (sound_match.ONSET_DB / 20.0)))
        x = mono[start:]
        s = side[start:]

    hop = int(round(sound_match.HOP_S * sr))
    win = int(round(sound_match.WIN_S * sr))
    nfr = max(1, int(math.ceil(len(x) / hop)))
    xp = np.concatenate((np.zeros(win // 2), x, np.zeros(win)))
    sp = np.concatenate((np.zeros(win // 2), s, np.zeros(win)))

    # Vectorized 10 ms center-window RMS & stereo ratio (identical to sound_match.analyse).
    c0 = win // 2 - hop // 2
    c_end = c0 + nfr * hop
    cx = xp[c0:c_end].reshape(nfr, hop)
    cs = sp[c0:c_end].reshape(nfr, hop)
    m_rms = np.sqrt(np.mean(cx * cx, axis=1))
    s_rms = np.sqrt(np.mean(cs * cs, axis=1))
    tot_rms = np.sqrt(m_rms * m_rms + s_rms * s_rms)
    rms_db = sound_match.db(tot_rms)
    denom = m_rms + s_rms
    stereo_frames = np.where(denom > 1e-12, s_rms / np.where(denom > 1e-12, denom, 1.0), math.nan)

    peak_frame_db = float(np.max(rms_db)) if len(rms_db) else sound_match.FLOOR_DB
    if peak_frame_db <= sound_match.FLOOR_DB + 1.0:
        active_rms_db = sound_match.FLOOR_DB
        centroid_hz = math.nan
        stereo_mean = 0.0
        hi1k_db = sound_match.BAND_FLOOR_DB
    else:
        act = rms_db >= peak_frame_db - ACTIVE_RMS_DROP_DB
        active_rms_db = float(10.0 * math.log10(float(np.mean(10.0 ** (rms_db[act] / 10.0)))))
        weights = np.where(act, 10.0 ** ((rms_db - peak_frame_db) / 20.0), 0.0)
        stereo_mean = sound_match.wmean(stereo_frames, weights)

        if spectral:
            act_idx = np.nonzero(act)[0]
            window = np.hanning(win)
            nfft = 1 << int(math.ceil(math.log2(win * 4)))
            freqs = np.fft.rfftfreq(nfft, 1.0 / sr)
            hi_mask = freqs >= 1000.0
            # Batch-gather active 80 ms windows and run one vectorized RFFT pair.
            offsets = act_idx[:, None] * hop + np.arange(win)[None, :]
            segs_m = xp[offsets] * window
            segs_s = sp[offsets] * window
            spec_m = np.abs(np.fft.rfft(segs_m, nfft, axis=1))
            spec_s = np.abs(np.fft.rfft(segs_s, nfft, axis=1))
            power = spec_m * spec_m + spec_s * spec_s
            total = power.sum(axis=1)
            safe_tot = np.where(total > 0.0, total, 1.0)
            c_act = np.where(total > 0.0, (power @ freqs) / safe_tot, math.nan)
            hi_ratio = np.where(total > 0.0, power[:, hi_mask].sum(axis=1) / safe_tot, 0.0)
            hi_act = np.where(
                total > 0.0,
                np.maximum(10.0 * np.log10(np.maximum(hi_ratio, 1e-30)), sound_match.BAND_FLOOR_DB),
                math.nan,
            )
            w_act = weights[act_idx]
            centroid_hz = sound_match.wmean(c_act, w_act)
            hi1k_db = sound_match.wmean(hi_act, w_act)
        else:
            centroid_hz = math.nan
            hi1k_db = sound_match.BAND_FLOOR_DB

    i_on = min(int(round(lead_in_s * sr)), len(mono))
    i_off = min(int(round((lead_in_s + dur_s) * sr)), len(mono))
    note_rms_db = _stereo_rms_db(mono[i_on:i_off], side[i_on:i_off])

    i_tail = min(int(round((lead_in_s + dur_s + 0.050) * sr)), len(mono))
    tail_rms_db = _stereo_rms_db(mono[i_tail:], side[i_tail:])

    low_stereo = _low_band_stereo_ratio(mono[i_on:], side[i_on:], sr, 120.0) if compute_low_stereo else None

    return {
        "wav_path": wav_path,
        "mono": mono,
        "side": side,
        "sr": sr,
        "rms_db_frames": rms_db,
        "stereo_frames": stereo_frames,
        "peak_frame_db": peak_frame_db,
        "peak": peak,
        "active_rms_db": active_rms_db,
        "note_rms_db": note_rms_db,
        "centroid_hz": centroid_hz,
        "hi1k_db": hi1k_db,
        "stereo_mean": stereo_mean,
        "tail_rms_db": tail_rms_db,
        "low_stereo_120hz": low_stereo,
    }


def _stereo_frame_delta(res_a, res_b):
    """Weighted frame-by-frame |stereo_a - stereo_b| matching sound_match.compare_features['stereo']."""
    ra, rb = res_a["rms_db_frames"], res_b["rms_db_frames"]
    sa, sb = res_a["stereo_frames"], res_b["stereo_frames"]
    n = max(len(ra), len(rb))
    if len(ra) < n:
        ra = np.concatenate((ra, np.full(n - len(ra), sound_match.FLOOR_DB)))
        sa = np.concatenate((sa, np.full(n - len(sa), math.nan)))
    if len(rb) < n:
        rb = np.concatenate((rb, np.full(n - len(rb), sound_match.FLOOR_DB)))
        sb = np.concatenate((sb, np.full(n - len(sb), math.nan)))
    top = max(res_a["peak_frame_db"], res_b["peak_frame_db"])
    lvl = np.maximum(ra, rb)
    act = lvl > top + sound_match.ACTIVE_DB
    w = np.where(act, 10.0 ** ((lvl - top) / 20.0), 0.0)
    return sound_match.wmean(np.abs(sa - sb), w)


def _compute_pitch_drift_cents(res_a, res_b, dur_s):
    """Run YIN pitch tracking on two renders to measure pitch vibrato/drift delta in cents."""
    fa = sound_match.analyse(res_a["mono"], res_a["side"], res_a["sr"])
    fb = sound_match.analyse(res_b["mono"], res_b["side"], res_b["sr"])
    _, _, terms, _, _ = sound_match.compare_features(fa, fb, dur_s)
    return float(terms["drift"])


def _build_role_render_jobs(role):
    spec = ROLE_SPEC[role]
    note = spec["ref_note"]
    dur_s = spec["dur_s"]
    total_s = spec["total_s"] + LEAD_IN_S
    jobs = [
        ("base", (note,), dur_s, total_s, 100, 0, 0),
        ("vel_low", (note,), dur_s, total_s, 60, 0, 0),
        ("vel_high", (note,), dur_s, total_s, 115, 0, 0),
        ("cc1_high", (note,), dur_s, total_s, 100, 127, 0),
        ("cc74_high", (note,), dur_s, total_s, 100, 0, 127),
    ]
    if spec["chord"] is not None:
        ch = spec["chord"]
        jobs.append(
            ("chord", ch["notes"], ch["dur_s"], ch["total_s"] + LEAD_IN_S, ch["vel"], 0, 0)
        )
    return jobs, dur_s


def _evaluate_rendered_jobs(role, jobs, dur_s, wav_paths):
    """Analyse rendered WAVs for a single preset and evaluate audio contract checks."""
    violations = []
    metrics = {}

    def _analyse_one(job):
        name, _, d_s, _, _, _, _ = job
        return name, analyse_render(
            wav_paths[name],
            d_s,
            compute_low_stereo=(name == "base" and role == "bass"),
            spectral=(name != "chord"),
        )

    res = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=min(4, len(jobs))) as ex:
        for name, analysed in ex.map(_analyse_one, jobs):
            res[name] = analysed

    base = res["base"]
    vlo = res["vel_low"]
    vhi = res["vel_high"]
    cc1 = res["cc1_high"]
    cc74 = res["cc74_high"]

    # 1. Base health (v=100, CC1=0, CC74=0)
    metrics["rms_db"] = round(base["active_rms_db"], 2)
    metrics["note_rms_db"] = round(base["note_rms_db"], 2)
    metrics["peak"] = round(base["peak"], 4)
    metrics["centroid_hz"] = round(base["centroid_hz"], 1) if not math.isnan(base["centroid_hz"]) else None

    if base["active_rms_db"] <= SILENCE_DB:
        violations.append(
            f"audio(base): silent output (active RMS {base['active_rms_db']:.1f} dBFS <= {SILENCE_DB:.0f} dBFS)"
        )
    else:
        if not (RMS_MIN_DB <= base["active_rms_db"] <= RMS_MAX_DB):
            violations.append(
                f"audio(base): active RMS {base['active_rms_db']:.2f} dBFS out of range "
                f"[{RMS_MIN_DB:.1f}, {RMS_MAX_DB:.1f}] dBFS (note RMS {base['note_rms_db']:.2f} dBFS)"
            )
    if base["peak"] >= PEAK_LIMIT:
        violations.append(f"audio(base): clipping peak {base['peak']:.4f} >= {PEAK_LIMIT:.2f}")

    if role == "bass":
        low_st = base["low_stereo_120hz"]
        metrics["bass_low_stereo"] = round(low_st, 4)
        if low_st >= BASS_LOW_STEREO_MAX:
            violations.append(
                f"audio(bass-mono): <120 Hz stereo ratio S/(M+S)={low_st:.3f} >= {BASS_LOW_STEREO_MAX:.2f}"
            )

    # 2. Velocity response (v=60 vs v=115)
    vel_c_ratio = (
        vhi["centroid_hz"] / vlo["centroid_hz"]
        if (vlo["centroid_hz"] > 0 and vhi["centroid_hz"] > 0)
        else 1.0
    )
    vel_hi1k_delta = vhi["hi1k_db"] - vlo["hi1k_db"]
    metrics["vel_low_rms_db"] = round(vlo["active_rms_db"], 2)
    metrics["vel_high_peak"] = round(vhi["peak"], 4)
    metrics["vel_centroid_pct"] = round((vel_c_ratio - 1.0) * 100.0, 1)
    metrics["vel_hi1k_db"] = round(vel_hi1k_delta, 2)

    if vlo["active_rms_db"] <= SILENCE_DB:
        violations.append(
            f"audio(velocity): v=60 is silent (active RMS {vlo['active_rms_db']:.1f} dBFS <= {SILENCE_DB:.0f} dBFS)"
        )
    if vhi["peak"] >= PEAK_LIMIT:
        violations.append(f"audio(velocity): v=115 clipping peak {vhi['peak']:.4f} >= {PEAK_LIMIT:.2f}")
    if not (vel_c_ratio >= 1.10 or vel_hi1k_delta >= 2.0):
        violations.append(
            f"audio(velocity): insufficient timbral response v60->v115 "
            f"(centroid {metrics['vel_centroid_pct']:+.1f}% < +10% and >1kHz {vel_hi1k_delta:+.2f} dB < +2.0 dB)"
        )

    # 3. CC 1 response (0 vs 127)
    if base["centroid_hz"] > 0 and cc1["centroid_hz"] > 0:
        cc1_c_chg = max(cc1["centroid_hz"] / base["centroid_hz"], base["centroid_hz"] / cc1["centroid_hz"]) - 1.0
    else:
        cc1_c_chg = 0.0
    cc1_hi1k_delta = abs(cc1["hi1k_db"] - base["hi1k_db"])
    # Only run YIN pitch tracking when spectral deltas don't already pass CC 1 (e.g. vibrato-only leads).
    if cc1_c_chg >= 0.12 or cc1_hi1k_delta >= 2.5:
        cc1_drift = 0.0
    else:
        cc1_drift = _compute_pitch_drift_cents(base, cc1, dur_s)

    metrics["cc1_peak"] = round(cc1["peak"], 4)
    metrics["cc1_centroid_pct"] = round(cc1_c_chg * 100.0, 1)
    metrics["cc1_hi1k_db"] = round(cc1["hi1k_db"] - base["hi1k_db"], 2)
    metrics["cc1_drift_cents"] = round(cc1_drift, 1)

    if cc1["peak"] >= PEAK_LIMIT:
        violations.append(f"audio(cc1): CC 1=127 clipping peak {cc1['peak']:.4f} >= {PEAK_LIMIT:.2f}")
    if not (cc1_c_chg >= 0.12 or cc1_hi1k_delta >= 2.5 or cc1_drift >= 8.0):
        violations.append(
            f"audio(cc1): insufficient CC 1 response 0->127 "
            f"(centroid {cc1_c_chg * 100.0:.1f}% < 12%, |Δ>1kHz| {cc1_hi1k_delta:.2f} dB < 2.5 dB, "
            f"drift {cc1_drift:.1f} cents < 8.0)"
        )

    # 4. CC 74 response (0 vs 127)
    if base["centroid_hz"] > 0 and cc74["centroid_hz"] > 0:
        cc74_c_chg = max(cc74["centroid_hz"] / base["centroid_hz"], base["centroid_hz"] / cc74["centroid_hz"]) - 1.0
    else:
        cc74_c_chg = 0.0
    cc74_hi1k_delta = abs(cc74["hi1k_db"] - base["hi1k_db"])
    cc74_stereo_delta = max(abs(cc74["stereo_mean"] - base["stereo_mean"]), _stereo_frame_delta(base, cc74))
    if max(cc74["tail_rms_db"], base["tail_rms_db"]) > -65.0:
        cc74_tail_delta = abs(cc74["tail_rms_db"] - base["tail_rms_db"])
    else:
        cc74_tail_delta = 0.0

    metrics["cc74_peak"] = round(cc74["peak"], 4)
    metrics["cc74_centroid_pct"] = round(cc74_c_chg * 100.0, 1)
    metrics["cc74_hi1k_db"] = round(cc74["hi1k_db"] - base["hi1k_db"], 2)
    metrics["cc74_stereo_delta"] = round(cc74_stereo_delta, 4)
    metrics["cc74_tail_db"] = round(cc74_tail_delta, 2)

    if cc74["peak"] >= PEAK_LIMIT:
        violations.append(f"audio(cc74): CC 74=127 clipping peak {cc74['peak']:.4f} >= {PEAK_LIMIT:.2f}")
    if not (
        cc74_c_chg >= 0.05
        or cc74_hi1k_delta >= 1.0
        or cc74_stereo_delta >= 0.03
        or cc74_tail_delta >= 1.5
    ):
        violations.append(
            f"audio(cc74): insufficient CC 74 response 0->127 "
            f"(centroid {cc74_c_chg * 100.0:.1f}% < 5%, |Δ>1kHz| {cc74_hi1k_delta:.2f} dB < 1.0 dB, "
            f"Δstereo {cc74_stereo_delta:.3f} < 0.03, Δtail {cc74_tail_delta:.2f} dB < 1.5 dB)"
        )

    # 5. 4-note chord headroom (chords & pad)
    if "chord" in res:
        ch_res = res["chord"]
        metrics["chord_rms_db"] = round(ch_res["active_rms_db"], 2)
        metrics["chord_peak"] = round(ch_res["peak"], 4)
        if ch_res["active_rms_db"] <= SILENCE_DB:
            violations.append(
                f"audio(chord): 4-note chord is silent (active RMS {ch_res['active_rms_db']:.1f} dBFS)"
            )
        if ch_res["peak"] >= PEAK_LIMIT:
            violations.append(
                f"audio(chord): 4-note chord at v=120 clips (peak {ch_res['peak']:.4f} >= {PEAK_LIMIT:.2f})"
            )

    return violations, metrics


def validate_audio_render(preset_path, role, seq_render_bin):
    """Render reference MIDI sequences for a single preset through Vital AU (batch mode)."""
    batch_out = validate_audio_render_batch([(0, preset_path, role)], seq_render_bin)
    return batch_out[0]


def validate_audio_render_batch(items, seq_render_bin):
    """Render reference MIDI sequences for multiple (idx, preset_path, role) items reusing AU instances."""
    out = {}
    if not items:
        return out

    with tempfile.TemporaryDirectory(prefix="vital_check_") as tmpdir:
        item_meta = []
        for idx, preset_path, role in items:
            jobs, dur_s = _build_role_render_jobs(role)
            wav_paths = {}
            entries = []
            for name, notes, d_s, t_s, vel, cc1, cc74 in jobs:
                cpath = os.path.join(tmpdir, f"p{idx}_{name}.csv")
                wpath = os.path.join(tmpdir, f"p{idx}_{name}.wav")
                write_events_csv(cpath, notes, d_s, vel, cc1=cc1, cc74=cc74)
                wav_paths[name] = wpath
                entries.append((preset_path, cpath, wpath, t_s))
            item_meta.append((idx, preset_path, role, jobs, dur_s, wav_paths, entries))

        # Split presets across up to 4 parallel seq_render batch processes so multi-preset
        # runs reuse AU instances while still utilizing multiple cores safely.
        n_workers = min(4, len(item_meta))
        buckets = [[] for _ in range(n_workers)]
        for i, meta in enumerate(item_meta):
            buckets[i % n_workers].append(meta)

        def _run_bucket(b_idx, bucket):
            flat_entries = []
            for meta in bucket:
                flat_entries.extend(meta[6])
            tsv_path = os.path.join(tmpdir, f"batch_{b_idx}.tsv")
            try:
                run_seq_render_batch(seq_render_bin, flat_entries, tsv_path)
                return {meta[0]: None for meta in bucket}
            except RuntimeError as exc:
                # Isolate failures per preset if a multi-preset batch hits one bad preset.
                if len(bucket) == 1:
                    return {bucket[0][0]: str(exc)}
                per_err = {}
                for meta in bucket:
                    p_tsv = os.path.join(tmpdir, f"batch_p{meta[0]}.tsv")
                    try:
                        run_seq_render_batch(seq_render_bin, meta[6], p_tsv)
                        per_err[meta[0]] = None
                    except RuntimeError as pexc:
                        per_err[meta[0]] = str(pexc)
                return per_err

        render_errors = {}
        with concurrent.futures.ThreadPoolExecutor(max_workers=n_workers) as ex:
            futs = [ex.submit(_run_bucket, b_idx, b) for b_idx, b in enumerate(buckets)]
            for fut in concurrent.futures.as_completed(futs):
                render_errors.update(fut.result())

        for idx, _preset_path, role, jobs, dur_s, wav_paths, _entries in item_meta:
            err = render_errors.get(idx)
            if err:
                out[idx] = ([f"render: {err}"], {})
            else:
                out[idx] = _evaluate_rendered_jobs(role, jobs, dur_s, wav_paths)

    return out


# ---------------------------------------------------------------------------------------- reporting
def format_text_report(result):
    status = "PASS" if result["passed"] else "FAIL"
    name = result["preset_name"] or os.path.basename(result["path"])
    role = result["role"] or "?"
    lines = [f"[{status}] {result['path']}  (name={name!r}, role={role})"]
    m = result.get("metrics") or {}
    if m:
        parts = [
            f"RMS {m.get('rms_db', float('nan')):.2f} dBFS (note {m.get('note_rms_db', float('nan')):.2f})",
            f"peak {m.get('peak', float('nan')):.3f}",
        ]
        if "bass_low_stereo" in m:
            parts.append(f"<120Hz S/(M+S) {m['bass_low_stereo']:.3f}")
        lines.append("  base    : " + " | ".join(parts))
        lines.append(
            f"  v60->115: centroid {m.get('vel_centroid_pct', 0.0):+.1f}% | "
            f">1kHz {m.get('vel_hi1k_db', 0.0):+.2f} dB | "
            f"v60 RMS {m.get('vel_low_rms_db', float('nan')):.1f} dBFS | "
            f"v115 peak {m.get('vel_high_peak', float('nan')):.3f}"
        )
        lines.append(
            f"  CC1 127 : centroid {m.get('cc1_centroid_pct', 0.0):.1f}% | "
            f">1kHz {m.get('cc1_hi1k_db', 0.0):+.2f} dB | "
            f"drift {m.get('cc1_drift_cents', 0.0):.1f} cents | "
            f"peak {m.get('cc1_peak', float('nan')):.3f}"
        )
        lines.append(
            f"  CC74 127: centroid {m.get('cc74_centroid_pct', 0.0):.1f}% | "
            f">1kHz {m.get('cc74_hi1k_db', 0.0):+.2f} dB | "
            f"stereo d={m.get('cc74_stereo_delta', 0.0):.3f} | "
            f"tail d={m.get('cc74_tail_db', 0.0):.2f} dB | "
            f"peak {m.get('cc74_peak', float('nan')):.3f}"
        )
        if "chord_peak" in m:
            lines.append(
                f"  chord120: RMS {m.get('chord_rms_db', float('nan')):.2f} dBFS | "
                f"peak {m['chord_peak']:.3f}"
            )
    for v in result["violations"]:
        lines.append(f"  - {v}")
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(
        description="Validate Casal Vital (.vital) presets against VITAL-CONTRACT.md.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument("targets", nargs="+", help="One or more .vital files or directories to scan")
    ap.add_argument(
        "--role",
        type=str.lower,
        choices=CLI_ROLE_CHOICES,
        help="Override role (bass, chords, arpeggio/arp, melody/lead, pad); inferred from parent dir or preset_style if omitted",
    )
    ap.add_argument(
        "--roles",
        type=str,
        help="Comma-separated per-target roles matching targets 1-to-1 (empty slot infers role)",
    )
    ap.add_argument("--render", action="store_true", help="Run real audio validation via seq_render + Vital AU")
    ap.add_argument(
        "--force-render",
        action="store_true",
        help="Run audio render even when JSON contract validation already failed",
    )
    ap.add_argument("--seq-render", dest="seq_render", help="Path to seq_render binary")
    ap.add_argument("--json", action="store_true", help="Emit structured JSON report to stdout")
    args = ap.parse_args()

    try:
        preset_paths = discover_presets(args.targets)
    except (FileNotFoundError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    if not preset_paths:
        print("error: no .vital preset files found in the given paths", file=sys.stderr)
        return 2

    per_target_roles = None
    if args.roles is not None:
        raw_roles = [r.strip().lower() for r in args.roles.split(",")]
        if len(raw_roles) != len(preset_paths):
            print(
                f"error: --roles count ({len(raw_roles)}) must match target count ({len(preset_paths)})",
                file=sys.stderr,
            )
            return 2
        per_target_roles = []
        for r in raw_roles:
            if not r:
                per_target_roles.append(None)
            else:
                norm = normalize_role(r)
                if norm is None:
                    print(
                        f"error: invalid role {r!r} in --roles; expected one of {CLI_ROLE_CHOICES}",
                        file=sys.stderr,
                    )
                    return 2
                per_target_roles.append(norm)

    seq_render_bin = None
    if args.render:
        seq_render_bin = resolve_seq_render(args.seq_render)
        if not seq_render_bin:
            print(
                "error: seq_render binary not found; pass --seq-render PATH or set SEQ_RENDER",
                file=sys.stderr,
            )
            return 2

    explicit_role = normalize_role(args.role)
    results = []
    render_queue = []

    for idx, path in enumerate(preset_paths):
        target_role = per_target_roles[idx] if per_target_roles is not None else explicit_role
        try:
            with open(path, "r", encoding="utf-8") as f:
                data = json.load(f)
        except Exception as exc:
            results.append({
                "path": path,
                "preset_name": "",
                "role": target_role,
                "passed": False,
                "violations": [f"json: failed to parse file ({exc})"],
                "metrics": {},
            })
            continue

        role = target_role or infer_role(path, data)
        if role is None:
            style = data.get("preset_style", "") if isinstance(data, dict) else ""
            parent = Path(path).resolve().parent.name
            print(
                f"error: cannot infer role for '{path}' (parent dir='{parent}', preset_style='{style}'); "
                f"pass --role bass|chords|arpeggio|melody|pad",
                file=sys.stderr,
            )
            return 2

        violations = validate_json_contract(data, role)
        preset_name = data.get("preset_name", "") if isinstance(data, dict) else ""
        if not isinstance(preset_name, str):
            preset_name = ""

        res_idx = len(results)
        results.append({
            "path": path,
            "preset_name": preset_name,
            "role": role,
            "passed": len(violations) == 0,
            "violations": violations,
            "metrics": {},
        })

        if args.render and (not violations or args.force_render):
            render_queue.append((res_idx, path, role))

    if render_queue:
        batch_audio = validate_audio_render_batch(render_queue, seq_render_bin)
        for res_idx, _path, _role in render_queue:
            audio_violations, metrics = batch_audio[res_idx]
            results[res_idx]["violations"].extend(audio_violations)
            results[res_idx]["metrics"] = metrics
            results[res_idx]["passed"] = len(results[res_idx]["violations"]) == 0

    n_total = len(results)
    n_failed = sum(1 for r in results if not r["passed"])
    all_passed = n_failed == 0

    if args.json:
        payload = {
            "passed": all_passed,
            "total": n_total,
            "failed": n_failed,
            "results": results,
        }
        print(json.dumps(payload, indent=2))
    else:
        for res in results:
            print(format_text_report(res))
        print(f"\nSummary: {n_total - n_failed}/{n_total} passed ({n_failed} failed)")

    return 0 if all_passed else 1


if __name__ == "__main__":
    sys.exit(main())
