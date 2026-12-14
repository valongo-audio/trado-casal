#!/usr/bin/env python3
"""E76.3: Velocity range of the factory styles per role (kind), at active steps.
Usage: audit_velocity.py [--check]   (--check exits 1 if a role leaves the VITAL-CONTRACT.md §3 envelope)"""
import json, glob, sys, os, statistics as st
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "styles")
by = {}; nstyles = {}; nvar = 0; nact = 0; fallback = 0
for f in sorted(glob.glob(root + "/*/*.json")):
    s = json.load(open(f)); k = s["kind"]; nstyles[k] = nstyles.get(k, 0) + 1
    for v in s.get("variants", [s]):
        nvar += 1; L = v["lanes"]
        g = L.get("gate", {}); vel = L.get("velocity")
        gs = g.get("steps", []); gl = g.get("length", len(gs))
        vs = vel["steps"] if vel else None
        vl = vel.get("length", len(vs)) if vel else 0
        for i in range(max(gl, 1)):
            if not gs[i % len(gs)]: continue
            nact += 1
            if vs: by.setdefault(k, []).append(vs[i % len(vs)])
            else: fallback += 1
def pct(a, p):
    a = sorted(a); return a[min(len(a) - 1, int(round(p / 100 * (len(a) - 1))))]
# Envelope: what the contract's curves assume (all values are valid MIDI velocities 1..127)
env = {"bass": (60, 110), "arpeggio": (50, 100), "melody": (55, 110), "chords": (50, 110), "pad": (30, 90)}
bad = 0
print("styles", sum(nstyles.values()), "variants", nvar, "active steps", nact, "without velocity lane", fallback)
for k in sorted(by):
    a = by[k]
    p = [pct(a, x) for x in (10, 50, 90)]
    lo, hi = min(a), max(a)
    ok = k not in env or (env[k][0] <= p[1] <= env[k][1] and lo >= 1 and hi <= 127)
    bad += not ok
    print(f"{k:9} styles {nstyles[k]:3} n {len(a):5} min {lo:3} p10/p50/p90 {p[0]}/{p[1]}/{p[2]} max {hi:3} {'ok' if ok else 'OUT'}")
sys.exit(1 if bad and "--check" in sys.argv else 0)
