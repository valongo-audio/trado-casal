#!/usr/bin/env python3
"""Writes the heavy pack: ten styles (metal, one punk, one rock) and, in a second step, four metal songs that use odd meters.

The styles are original material of their genres (rule 6 of docs/STYLE-AUTHORING.md): nothing here is the groove of a recognisable song.
Every style draws its behaviour in the patterns and in the X and Y ranges: X moves a level from simple to busy, Y moves the hands
(hat -> open hat -> ride -> crash). Deterministic: running it twice gives the same files.
Usage: python3 tools/gen_heavy_pack.py [styles|songs]   (no argument: both)
"""
import json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STYLES = os.path.join(ROOT, "styles")

# ---------------------------------------------------------------------------------------------------------------- helpers

def dump(path, d):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(d, f, indent=2, ensure_ascii=False)
        f.write("\n")

def lv(x0, x1, **roles):
    return {"x": [x0, x1], "pattern": roles}

def role_lv(x0, x1, pattern=None, y=None, weight=None, hit=None, **euclid):
    d = {"x": [x0, x1]}
    if y:
        d["y"] = list(y)
    if weight:
        d["weight"] = weight
    if pattern:
        d["pattern"] = pattern
    else:
        d["euclid"] = euclid
        d["hit"] = hit
    return d

def fill(fid, x0, pattern, y=None, weight=None):
    d = {"id": fid, "x": [x0, 1]}
    if y:
        d["y"] = list(y)
    if weight:
        d["weight"] = weight
    d["pattern"] = pattern
    return d

def anchor(entries):
    out = []
    for i, (aid, x0, x1, pat) in enumerate(entries):
        out.append({"id": aid, "x": [x0, x1], "pattern": pat})
    return out

def roles_block(spec, default):
    """spec: {role: (accent, normal, ghost)}; roles of a choke group get the same values by the caller."""
    return {r: dict(zip(("accent", "normal", "ghost"), v)) for r, v in spec.items()}

TOMS = ("tom1", "tom2", "tom3", "tom4", "tom5", "tom6")

def per_role(base, extra=None):
    """base: {role: (a, n, g)}; tom roles copy 'tom'; hat_open copies hat for the feel (choke group)."""
    out = {}
    for r, v in base.items():
        if r == "tom":
            for t in TOMS:
                out[t] = v
        else:
            out[r] = v
    if "hat" in base and "hat_open" not in base:
        out["hat_open"] = base["hat"]
    return {r: dict(zip(("accent", "normal", "ghost"), v)) for r, v in out.items()}

def dyn(y_scale, default, roles):
    d = {"y_scale": list(y_scale), "default": dict(zip(("accent", "normal", "ghost"), default)), "roles": {}}
    for r, v in roles.items():
        if r == "tom":
            for t in TOMS:
                d["roles"][t] = dict(zip(("accent", "normal", "ghost"), v))
        else:
            d["roles"][r] = dict(zip(("accent", "normal", "ghost"), v))
    return d

def build(sid, name, desc, tags, start, suggested, dynamics, feel, repeat, flam, chance, anch, roles, fills, choke=(("hat", "hat_open"),)):
    assert len(desc) <= 300, (sid, len(desc))
    d = {"schema": 1, "type": "style", "id": sid, "name": name, "description": desc, "tags": tags, "start": start, "suggested": suggested,
         "choke": [list(c) for c in choke], "dynamics": dynamics}
    d["feel"] = {"roles": per_role(feel)}
    d["repeat"] = {"roles": {r: dict(v) for r, v in repeat.items()}}
    d["flam"] = {"roles": {r: dict(v) for r, v in flam.items()}}
    d["chance"] = {"default": dict(chance)}
    d["anchor"] = anch
    d["roles"] = roles
    d["fills"] = fills
    return d

# the velocity lanes of heavy drumming: hard kick, a cracking snare, quieter hats, the ghost lane of the kick close to its normal lane
HEAVY = dict(kick=(114, 127, 0), snare=(117, 127, 0))

def heavy_dyn(y_scale=(0.8, 1.0), kick=((114, 127), (100, 113), (88, 100)), snare=((117, 127), (100, 114), (24, 40)), hat=((90, 104), (74, 89)),
              ride=((98, 114), (82, 97)), crash=((110, 127), (100, 112)), tom=((106, 125), (90, 108), (40, 60)), hat_open=((98, 112), (88, 100))):
    roles = {"kick": tuple(map(tuple, kick)), "snare": tuple(map(tuple, snare)), "hat": (hat[0], hat[1], (30, 46)), "hat_open": (hat_open[0], hat_open[1], (30, 46)),
             "ride": (ride[0], ride[1], (30, 46)), "crash": (crash[0], crash[1], (60, 80)), "tom": tuple(map(tuple, tom))}
    return dyn(y_scale, ((108, 126), (92, 108), (28, 44)), roles)

# ---------------------------------------------------------------------------------------------------------------- the styles

def thrash_gallop():
    kick_snare = anchor([
        ("backbeat-chug", 0.0, 0.2, {"kick": "|X--- --x- X--- --x-|X--- --x- X--- -xx-|", "snare": "|---- X--- ---- X---|---- X--- ---- X---|"}),
        ("gallop-halves", 0.2, 0.45, {"kick": "|X-xx --x- X-xx --x-|X-xx --x- X-xx -xxg|", "snare": "|---- X--- ---- X---|---- X--- ---- X---|"}),
        ("gallop", 0.45, 0.75, {"kick": "|X-xx X-xx X-xx X-xg|X-xx X-xx X-xx xxxg|", "snare": "|---- X--- ---- X---|---- X--- ---- X-gX|"}),
        ("thrash-sixteenths", 0.75, 1.0, {"kick": "|Xxgx Xxgx Xxgx Xxgx|Xxgx Xxgx Xxgx xxxx|", "snare": "|---- X--- ---- X---|---- X--- --g- X-gX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- x-x- X-x- x-x-|", y=(0, 0.5)), role_lv(0, 1, "|X-x- x-x- X-x- x---|", y=(0.5, 0.75))],
        "hat_open": [role_lv(0, 1, "|---- ---- ---- --x-|", y=(0.5, 0.75))],
        "ride": [role_lv(0, 0.5, "|X-x- x-x- X-x- x-x-|", y=(0.75, 1)), role_lv(0.5, 1, "|X--- X--- X--- X---|", y=(0.75, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.7, 1))],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|X-xX|"}), fill("snare-16-beat", 0.3, {"kick": "|X---|", "snare": "|XxxX|"}, weight=0.6),
                 fill("toms-beat", 0.3, {"kick": "|X---|", "snare": "|Xx--|", "tom3": "|--x-|", "tom5": "|---X|"}, weight=2),
                 fill("gallop-beat", 0.6, {"kick": "|Xxxx|", "snare": "|X---|", "tom2": "|--x-|"}, weight=0.7)],
        "half": [fill("half-roll", 0, {"kick": "|---- ---X|", "snare": "|XxxX xxXX|"}),
                 fill("half-toms", 0.25, {"kick": "|X--- ---X|", "snare": "|Xx-- ----|", "tom2": "|--xx ----|", "tom4": "|---- xx--|", "tom5": "|---- --XX|"}, weight=2),
                 fill("half-double-kick", 0.6, {"kick": "|XxXx XxXX|", "snare": "|X--- X---|", "ride": "|X--- X-X-|"}, y=(0.6, 1))],
        "bar": [fill("bar-snare-roll", 0, {"kick": "|---- ---- ---- --X-|", "snare": "|XxXx XxXx XXXX XXXX|"}),
                fill("bar-toms", 0.2, {"kick": "|X--- ---- ---- --X-|", "snare": "|X-x- ---- ---- ----|", "tom1": "|---- X-x- ---- ----|", "tom2": "|---- ---- Xx-- ----|",
                                       "tom4": "|---- ---- --Xx ----|", "tom5": "|---- ---- ---- XxX-|"}, weight=2),
                fill("bar-gallop", 0.4, {"kick": "|X-xx X-xx X-xx XXXX|", "snare": "|---- X--- ---- ----|", "ride": "|X--- X--- X--- X---|"}, y=(0.6, 1), weight=1.4)],
    }
    return build("metal-thrash-gallop-200", "Metal · Thrash Gallop (200)",
                 "Thrash drumming at speed: backbeat on 2 and 4 under a kick that goes from palm-muted chugs to the gallop and, at the top of X, to straight sixteenths. Harder Y swaps the hat for the ride and then for crashes. Pushed a hair ahead of the beat.",
                 ["metal", "fast", "double-kick"], {"x": 0.35, "y": 0.5, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 5, "humanize_timing_ms": 2}, heavy_dyn(),
                 dict(kick=(-3, -2, -1), snare=(-4, -3, -2), hat=(-3, -3, 0), ride=(-2, -2, 0), crash=(-1, -1, -1), tom=(-2, -2, -1)),
                 {"kick": {"ghost": 1}}, {"snare": {"accent": True}}, {"ghost": 90}, kick_snare, roles, fills)

def skank_run():
    anch = anchor([
        ("tupa", 0.0, 0.25, {"kick": "|X--- X--- X--- X---|", "snare": "|--X- --X- --X- --X-|"}),
        ("tupa-double", 0.25, 0.55, {"kick": "|X-x- X-x- X-x- X-xg|", "snare": "|--X- --X- --X- --X-|"}),
        ("run", 0.55, 0.8, {"kick": "|X-xg X-xg X-xg X-xg|X-xg X-xg X-xg xxxg|", "snare": "|--X- --X- --X- --X-|--X- --X- --X- -XX-|"}),
        ("wall", 0.8, 1.0, {"kick": "|XxXx XxXx XxXx XxXx|XxXx XxXx XxXx xxxx|", "snare": "|--X- --X- --X- --X-|--X- --X- --XX --XX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- x-x- X-x- x-x-|", y=(0, 0.4)), role_lv(0, 1, "|X-x- x-x- X-x- x---|", y=(0.4, 0.6))],
        "hat_open": [role_lv(0, 1, "|---- ---- ---- --x-|", y=(0.4, 0.6))],
        "ride": [role_lv(0, 1, "|X-X- X-X- X-X- X-X-|", y=(0.6, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.6, 0.8)), role_lv(0, 1, "|X--- ---- X--- ----|", y=(0.8, 1))],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|XxXx|"}), fill("tom-beat", 0.3, {"kick": "|X---|", "tom2": "|X-x-|", "tom4": "|--xX|"}, weight=1.6)],
        "half": [fill("half-snare", 0, {"kick": "|---- X---|", "snare": "|XxXx XxXX|"}), fill("half-kicks", 0.5, {"kick": "|XxXx XxXx|", "snare": "|X--- X---|", "crash": "|X--- ----|"}, y=(0.5, 1))],
        "bar": [fill("bar-roll", 0, {"kick": "|X--- ---- ---- ----|", "snare": "|--XX XxXx XxXx XXXX|"}),
                fill("bar-toms-down", 0.3, {"kick": "|X--- X--- X--- X---|", "tom1": "|X-X- ---- ---- ----|", "tom2": "|---- X-X- ---- ----|", "tom4": "|---- ---- X-X- ----|",
                                            "tom6": "|---- ---- ---- XXXX|"}, weight=2)],
    }
    return build("metal-skank-run-188", "Metal · Skank Run (188)",
                 "The kick-on-the-beat, snare-on-the-off-beat run of hardcore and thrash. X thickens the kick from quarters to eighths, then gallops, then a wall of sixteenths; Y swaps hat for ride and adds crashes. Straight and a touch pushed.",
                 ["metal", "fast"], {"x": 0.3, "y": 0.45, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 4, "humanize_timing_ms": 2}, heavy_dyn(y_scale=(0.82, 1.0)),
                 dict(kick=(-2, -2, -1), snare=(-3, -3, -2), hat=(-2, -2, 0), ride=(-2, -2, 0), crash=(-1, -1, -1), tom=(-2, -2, -1)),
                 {"kick": {"ghost": 1}}, {}, {"ghost": 88}, anch, roles, fills)

def groove_half_time():
    anch = anchor([
        ("weight", 0.0, 0.25, {"kick": "|X--- ---- ---- ----|X--- ---- --x- ----|", "snare": "|---- ---- X--- ----|---- ---- X--- ----|"}),
        ("swagger", 0.25, 0.5, {"kick": "|X--x --x- ---x ----|X--- --x- -x-- x-g-|", "snare": "|---- ---- X--- ----|---- ---- X--- --g-|"}),
        ("pocket", 0.5, 0.78, {"kick": "|X-gx --x- g--x X-g-|X--x --xg -x-x ----|", "snare": "|---- g--- X--- g---|---- ---- X--- g--X|"}),
        ("stomp", 0.78, 1.0, {"kick": "|X-xx -xx- xx-x X-xg|Xxgx --xx -x-x xxg-|", "snare": "|---- g--g X--- g-g-|---- g--g X--- gXgX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- x-x- X-x- x-x-|", y=(0, 0.55)), role_lv(0, 1, "|X-x- x-x- X-x- x---|", y=(0.55, 0.8))],
        "hat_open": [role_lv(0, 1, "|---- ---- ---- --x-|", y=(0.55, 0.8))],
        "ride": [role_lv(0, 1, "|X--- X--- X--- X---|", y=(0.8, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|X--- ---- X--- ----|", y=(0.65, 1))],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|X-xX|"}), fill("tom-beat", 0.3, {"snare": "|X---|", "tom3": "|--x-|", "tom5": "|---X|"}, weight=2)],
        "half": [fill("half-toms", 0, {"snare": "|X--- ----|", "tom2": "|--x- X---|", "tom4": "|---- --Xx|", "kick": "|---- ---X|"}, weight=2),
                 fill("half-snare", 0.3, {"kick": "|X--- ---X|", "snare": "|Xxxx XxXX|"})],
        "bar": [fill("bar-heavy-toms", 0, {"kick": "|X--- ---- X--- ---X|", "snare": "|---- X--- ---- ----|", "tom2": "|---- ---- Xx-- ----|", "tom4": "|---- ---- ---- Xx--|",
                                           "tom5": "|---- ---- ---- --XX|"}, weight=2),
                fill("bar-snare-build", 0.3, {"kick": "|X--- ---- ---- ---X|", "snare": "|---- X--- X-X- XXXX|"})],
    }
    return build("metal-groove-half-time-92", "Metal · Groove Half-time (92)",
                 "Heavy groove metal at a walking pace: the snare on 3, a kick that syncopates around the guitar riff and ghost snares that crowd in as X rises. Harder Y brings the open hat, then the ride and crashes. Late, weighty snare.",
                 ["metal", "slow", "half-time", "laid-back"], {"x": 0.3, "y": 0.5, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 5, "humanize_timing_ms": 3}, heavy_dyn(y_scale=(0.78, 1.0), kick=((114, 127), (98, 112), (84, 100))),
                 dict(kick=(-2, -2, -1), snare=(4, 5, 7), hat=(0, 0, 1), ride=(1, 1, 2), crash=(2, 2, 2), tom=(2, 2, 3)),
                 {"kick": {"ghost": 2}}, {"snare": {"accent": True}}, {"ghost": 88}, anch, roles, fills)

def nu_bounce():
    anch = anchor([
        ("bounce", 0.0, 0.25, {"kick": "|X--- --x- X--- ----|X--- --x- ---x X---|", "snare": "|---- X--g ---g X---|---- X--g ---g X---|"}),
        ("syncopate", 0.25, 0.5, {"kick": "|X--x --x- X--- -x--|X-x- --x- ---x X-x-|", "snare": "|---- X--g ---g X---|---- X-g- ---g X--g|"}),
        ("ghost-sixteenths", 0.5, 0.78, {"kick": "|X--x -xx- X--x --xx|X-x- -x-x X--x x-x-|", "snare": "|g--g X--g -g-g X--g|g--g X-g- -g-g X-gX|"}),
        ("cascade", 0.78, 1.0, {"kick": "|Xx-x -xx- Xx-x -xxx|Xx-x x-xg Xxgx xxx-|", "snare": "|g-gg X-gg g-gg X-gX|g-gg X-gg g-gg XgXX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- X-x- X-x- X-x-|", y=(0, 0.5)), role_lv(0, 1, "|X-x- X-x- X-x- X---|", y=(0.5, 0.75))],
        "hat_open": [role_lv(0, 1, "|---- ---- ---- --x-|", y=(0.5, 0.75))],
        "ride": [role_lv(0, 1, "|X--- X--- X--- X---|", y=(0.75, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.7, 1))],
        "tom5": [role_lv(0.5, 1, "|---- ---- ---- X-g-|", y=(0.55, 1))],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|X-gX|"}), fill("floor-beat", 0.3, {"kick": "|X---|", "tom4": "|--x-|", "tom5": "|---X|"}, weight=2)],
        "half": [fill("half-floor", 0, {"kick": "|X--- ---X|", "snare": "|X--- ----|", "tom4": "|--x- X---|", "tom5": "|---- --XX|"}, weight=2),
                 fill("half-ghost-roll", 0.4, {"kick": "|X--- ---X|", "snare": "|XgxX gxXX|"})],
        "bar": [fill("bar-drum-line", 0, {"kick": "|X--- --X- ---- --X-|", "snare": "|---- X-xX ---- X-xX|", "tom4": "|---- ---- Xx-- ----|", "tom5": "|---- ---- --Xx XXX-|"}, weight=2),
                fill("bar-roll", 0.3, {"kick": "|X--- ---- ---- ---X|", "snare": "|gxgx XxXx XxXx XXXX|"})],
    }
    return build("metal-nu-bounce-104", "Metal · Nu Bounce (104)",
                 "Bouncy nu-metal groove: a syncopated kick under snare ghost notes that fill in as X rises, an open hat on the off-beat and floor-tom accents at the end of the bar. Harder Y moves to the ride and crashes. The snare lags a little.",
                 ["metal", "mid", "laid-back"], {"x": 0.35, "y": 0.5, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 6, "humanize_timing_ms": 3}, heavy_dyn(y_scale=(0.78, 1.0), snare=((116, 127), (100, 114), (22, 38))),
                 dict(kick=(-3, -2, -1), snare=(3, 4, 6), hat=(0, 0, 2), ride=(1, 1, 2), crash=(1, 1, 1), tom=(0, 0, 1)),
                 {}, {"snare": {"accent": True}}, {"ghost": 82}, anch, roles, fills)

def blast():
    anch = anchor([
        ("skank", 0.0, 0.2, {"kick": "|X-x- X-x- X-x- X-x-|", "snare": "|--X- --X- --X- --X-|"}),
        ("blast-sixteenths", 0.2, 0.5, {"kick": "|X-X- X-X- X-X- X-X-|", "snare": "|-x-x -x-x -x-x -x-x|"}),
        ("hammer", 0.5, 0.8, {"kick": "|X-X- X-X- X-X- X-X-|X-Xx X-Xx X-X- XxXx|", "snare": "|X-X- X-X- X-X- X-X-|X-X- X-X- X-X- X-X-|"}),
        ("gravity", 0.8, 1.0, {"kick": "|XxXx XxXx XxXx XxXx|", "snare": "|-X-- -X-- -X-- -X--|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- x-x- X-x- x-x-|", y=(0, 0.45))],
        "ride": [role_lv(0, 1, "|X-X- X-X- X-X- X-X-|", y=(0.45, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.55, 0.8)), role_lv(0, 1, "|X--- ---- X--- ----|X--- ---- X--- X---|", y=(0.8, 1))],
    }
    fills = {
        "beat": [fill("snare-run", 0, {"kick": "|X---|", "snare": "|XxXx|"}), fill("tom-run", 0.3, {"kick": "|Xxxx|", "tom2": "|X-x-|", "tom4": "|--xX|"}, weight=1.6)],
        "half": [fill("half-run", 0, {"kick": "|XxXx XxXx|", "snare": "|X-X- XxXX|"}), fill("half-toms", 0.3, {"kick": "|XxXx X---|", "tom1": "|---- Xx--|", "tom3": "|---- --Xx|"}, weight=1.6)],
        "bar": [fill("bar-tom-cascade", 0, {"kick": "|XxXx XxXx XxXx XxXx|", "tom1": "|XxXx ---- ---- ----|", "tom2": "|---- XxXx ---- ----|", "tom4": "|---- ---- XxXx ----|", "tom6": "|---- ---- ---- XxXX|"}, weight=2),
                fill("bar-snare-wall", 0.4, {"kick": "|XxXx XxXx XxXx XxXx|", "snare": "|XXXX XXXX XXXX XXXX|"})],
    }
    return build("metal-blast-beat-220", "Metal · Blast Beat (220)",
                 "Extreme-metal speed: from a skank beat through the traditional blast (kick and snare trading sixteenths) and the hammer blast (both together) to a gravity blast with a kick wall. Cymbals ride every eighth; crashes mark the top. Pushed.",
                 ["metal", "fast", "double-kick"], {"x": 0.3, "y": 0.5, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 4, "humanize_timing_ms": 1}, heavy_dyn(y_scale=(0.85, 1.0), kick=((116, 127), (104, 118), (92, 106))),
                 dict(kick=(-2, -2, -1), snare=(-2, -2, -1), hat=(-2, -2, 0), ride=(-2, -2, 0), crash=(-1, -1, -1), tom=(-1, -1, 0)),
                 {}, {}, {"ghost": 92}, anch, roles, fills)

def djent():
    anch = anchor([
        ("open", 0.0, 0.25, {"kick": "|X--- --x- ---- x---|X--- --x- --x- ----|", "snare": "|---- ---- X--- ----|---- ---- X--- ----|"}),
        ("shift", 0.25, 0.55, {"kick": "|X-x- --x- --x- x---|X--x --x- -x-- x-x-|", "snare": "|---- ---- X--- ----|---- ---- X--- --g-|"}),
        ("stutter", 0.55, 0.8, {"kick": "|X-xx --xg -x-x x-xg|X-x- xx-x --xx -xg-|", "snare": "|---- ---g X--- ----|---- ---- X--g ----|"}),
        ("avalanche", 0.8, 1.0, {"kick": "|Xxxg xxgx xxg- xxxx|X-xx -xxg xxx- xgxx|", "snare": "|---- ---g X--- --g-|g--- ---g X--- g-gX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- X-x- X-x- X-x-|", y=(0, 0.5))],
        "hat_open": [role_lv(0, 0.6, y=(0.5, 0.75), hits=7, steps=16, rotation=3, hit="normal"), role_lv(0.6, 1, y=(0.5, 0.75), hits=9, steps=16, rotation=1, hit="normal")],
        "ride": [role_lv(0, 1, "|X--- X--- X--- X---|", y=(0.75, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|X--- ---- X--- ----|", y=(0.6, 1))],
    }
    fills = {
        "beat": [fill("tight-beat", 0, {"kick": "|X---|", "snare": "|X-xX|"}), fill("stack-beat", 0.4, {"kick": "|Xxx-|", "tom3": "|--xX|"}, weight=1.6)],
        "half": [fill("half-offset", 0, {"kick": "|X-x- --X-|", "snare": "|---- X-xX|"}), fill("half-toms", 0.4, {"kick": "|X--- --X-|", "tom2": "|--x- X---|", "tom4": "|---- --Xx|"}, weight=1.6)],
        "bar": [fill("bar-tight", 0, {"kick": "|X--x --x- --x- x-X-|", "snare": "|---- X--- ---- X-xX|"}),
                fill("bar-toms", 0.4, {"kick": "|X--x --x- ---- ----|", "snare": "|---- X--- ---- ----|", "tom2": "|---- ---- X-xx ----|", "tom4": "|---- ---- ---- Xx--|", "tom6": "|---- ---- ---- --XX|"}, weight=2)],
    }
    return build("metal-djent-sync-118", "Metal · Djent Sync (118)",
                 "Syncopated, palm-muted, machine-tight metal: the snare nailed to 3 while the kick chases the riff in uneven groups that crowd in as X rises. Harder Y trades hat for an offbeat open-hat pattern, then the ride and crashes. Dead on the grid.",
                 ["metal", "fast", "double-kick"], {"x": 0.35, "y": 0.5, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 3, "humanize_timing_ms": 1}, heavy_dyn(y_scale=(0.82, 1.0), kick=((116, 127), (104, 116), (94, 108))),
                 dict(kick=(0, 0, 0), snare=(1, 1, 2), hat=(0, 0, 1), ride=(0, 0, 1), crash=(0, 0, 0), tom=(0, 0, 0)),
                 {}, {}, {"ghost": 90}, anch, roles, fills)

def prog_shift():
    anch = anchor([
        ("displaced", 0.0, 0.3, {"kick": "|X--- --x- X--- ----|X--- --x- -x-- ----|", "snare": "|---- X--- ---- X---|---- ---- X--- ----|"}),
        ("turned", 0.3, 0.6, {"kick": "|X--x --x- -x-- x---|X--- x--x --x- -x--|", "snare": "|---- X--- ---- X---|---- --X- ---- X--X|"}),
        ("fractured", 0.6, 1.0, {"kick": "|X-xg -xg- x--x g-x-|X--x -x-x g-x- xg--|", "snare": "|---g X--- --g- X---|g--- --X- ---g X-g-|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- X-x- X-x- X-x-|", y=(0, 0.5))],
        "hat_open": [role_lv(0, 1, y=(0.5, 0.75), hits=7, steps=16, rotation=3, hit="normal")],
        "ride": [role_lv(0, 0.5, "|X-x- x-x- X-x- x-x-|", y=(0.5, 1)), role_lv(0.5, 1, y=(0.75, 1), hits=5, steps=16, rotation=1, hit="accent")],
        "crash": [role_lv(0, 1, y=(0.7, 1), hits=3, steps=16, rotation=0, hit="accent")],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|X-xX|"}), fill("tom-beat", 0.3, {"kick": "|X---|", "tom2": "|-x-x|", "tom4": "|X---|"}, weight=1.6)],
        "half": [fill("half-odd", 0, {"kick": "|X--x --X-|", "snare": "|---- X-xX|"}), fill("half-toms", 0.3, {"kick": "|X--- --X-|", "tom1": "|--x- ----|", "tom3": "|---- X-x-|", "tom5": "|---- ---X|"}, weight=1.6)],
        "bar": [fill("bar-fivefold", 0, {"kick": "|X-- X-- X-- X-- X|", "snare": "|--- ---- ---- ---X|"}) if False else fill("bar-fivefold", 0, {"kick": "|X--X --X- -X-- X---|", "snare": "|---- ---- ---- --XX|"}),
                fill("bar-toms", 0.3, {"kick": "|X--- ---- ---- --X-|", "snare": "|---- X--- ---- ----|", "tom1": "|---- ---- X--x ----|", "tom3": "|---- ---- ---- x--X|", "tom5": "|---- ---- ---- ---X|"}, weight=2)],
    }
    return build("metal-prog-shift-132", "Metal · Prog Shift (132)",
                 "Progressive metal that will not sit still: displaced snare in the second bar, a kick that leans on odd groups and, at the top of X, a ride that plays five against four and an open hat in sevens. Y brings the cymbals.",
                 ["metal", "fast"], {"x": 0.35, "y": 0.5, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 4, "humanize_timing_ms": 2}, heavy_dyn(y_scale=(0.8, 1.0)),
                 dict(kick=(-1, -1, 0), snare=(1, 2, 3), hat=(0, 0, 1), ride=(0, 0, 1), crash=(0, 0, 0), tom=(0, 0, 1)),
                 {}, {"snare": {"accent": True}}, {"ghost": 88}, anch, roles, fills)

def breakdown():
    anch = anchor([
        ("hit", 0.0, 0.25, {"kick": "|X--- ---x X--- --x-|X--- ---x X--- ----|", "snare": "|---- ---- X--- ----|---- ---- X--- ----|"}),
        ("chug", 0.25, 0.55, {"kick": "|X--x ---x X--- -x--|X--x ---x -x-x X---|", "snare": "|---- ---- X--- ----|---- ---- X--- ---X|"}),
        ("stutter", 0.55, 0.8, {"kick": "|X-xx ---x X-xx -x--|X-xx -xxx X--x xx-x|", "snare": "|---- ---- X--- ----|---- ---- X--- ----|"}),
        ("avalanche", 0.8, 1.0, {"kick": "|X-xx xxxx X-xx xxxx|Xxxx -xxx X-xx xxxx|", "snare": "|---- ---- X--- ----|---- ---- X--- --gX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X--- X--- X--- X---|", y=(0, 0.6))],
        "ride": [role_lv(0, 1, "|X--- ---- X--- ----|", y=(0.6, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|X--- ---- X--- ----|", y=(0.5, 1))],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|X--X|"}), fill("tom-drop", 0.3, {"kick": "|X---|", "tom4": "|--X-|", "tom6": "|---X|"}, weight=1.6)],
        "half": [fill("half-slam", 0, {"kick": "|X--- X---|", "snare": "|---- --XX|"}), fill("half-toms", 0.3, {"kick": "|X--- ----|", "tom3": "|--x- ----|", "tom5": "|---- X-X-|", "tom6": "|---- ---X|"}, weight=1.6)],
        "bar": [fill("bar-slam", 0, {"kick": "|X--- X--- X--- XxXx|", "snare": "|---- ---- X--- ----|"}),
                fill("bar-tom-fall", 0.3, {"kick": "|X--- ---- ---- ---X|", "tom1": "|X--- ---- ---- ----|", "tom2": "|---- X--- ---- ----|", "tom4": "|---- ---- X--- ----|", "tom6": "|---- ---- ---- X-XX|"}, weight=2)],
    }
    return build("metal-breakdown-chug-72", "Metal · Breakdown Chug (72)",
                 "A metalcore breakdown: huge space between the hits, the snare only on 3 and a kick that stutters in guitar-like chugs as X rises. Crashes land on the heavy hits; at the top the kick runs in sixteenths. Slow, heavy and a little late.",
                 ["metal", "slow", "half-time"], {"x": 0.3, "y": 0.6, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 4, "humanize_timing_ms": 2}, heavy_dyn(y_scale=(0.82, 1.0), snare=((118, 127), (104, 116), (24, 40))),
                 dict(kick=(-2, -2, -1), snare=(3, 4, 5), hat=(0, 0, 1), ride=(1, 1, 2), crash=(2, 2, 2), tom=(1, 1, 2)),
                 {"kick": {"ghost": 2}}, {"snare": {"accent": True}}, {"ghost": 90}, anch, roles, fills)

def d_beat():
    anch = anchor([
        ("d-beat", 0.0, 0.3, {"kick": "|X-x- --x- X-x- --x-|", "snare": "|---- X--- ---- X---|"}),
        ("d-beat-push", 0.3, 0.65, {"kick": "|X-x- X-x- X-x- X-xx|X-x- --xx X-x- X-xx|", "snare": "|---- X--- ---- X---|---- X--- ---- X-xX|"}),
        ("crust-run", 0.65, 1.0, {"kick": "|Xxxx --xx Xxxx --xx|Xxxx X-xx Xxxx xxxx|", "snare": "|---- X--- ---- X---|---- X--- --g- X-XX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- x-x- X-x- x-x-|", y=(0, 0.7))],
        "ride": [role_lv(0, 1, "|X-X- X-X- X-X- X-X-|", y=(0.7, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.75, 1))],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|XxXx|"})],
        "half": [fill("half-snare", 0, {"kick": "|---- X---|", "snare": "|XxXx X-XX|"}), fill("half-toms", 0.4, {"kick": "|X--- X---|", "tom3": "|Xx-- ----|", "tom5": "|---- XxX-|"}, weight=1.6)],
        "bar": [fill("bar-snare", 0, {"kick": "|X--- ---- ---- ----|", "snare": "|--XX XxXx XxXx XXXX|"}),
                fill("bar-toms", 0.4, {"kick": "|X--- X--- X--- X---|", "tom2": "|X-X- ---- ---- ----|", "tom4": "|---- X-X- ---- ----|", "tom6": "|---- ---- XXXX XXXX|"}, weight=1.6)],
    }
    return build("punk-d-beat-run-184", "Punk · D-Beat Run (184)",
                 "Raw hardcore d-beat: a doubled kick under the backbeat and eighth hats, pushing into a busier kick and then a crust-style run of sixteenths as X rises. Harder Y moves the hands to the ride and adds crashes. Pushed and tight.",
                 ["punk", "fast"], {"x": 0.3, "y": 0.5, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 6, "humanize_timing_ms": 3}, heavy_dyn(y_scale=(0.8, 1.0), kick=((112, 127), (98, 112), (86, 100))),
                 dict(kick=(-3, -3, -1), snare=(-3, -3, -2), hat=(-2, -2, 0), ride=(-2, -2, 0), crash=(-1, -1, -1), tom=(-2, -2, -1)),
                 {}, {}, {"ghost": 88}, anch, roles, fills)

def math_shift():
    anch = anchor([
        ("threes", 0.0, 0.35, {"kick": "|X--x --x- -x-- x---|X--x --x- -x-- ----|", "snare": "|---- X--- ---- X---|---- X--- ---- ---X|"}),
        ("fours-and-threes", 0.35, 0.7, {"kick": "|X--x --x- -x-- x--x|X--x --x- -x-x ----|", "snare": "|---- X--- ---g X---|---- X--- --g- --gX|"}),
        ("bending", 0.7, 1.0, {"kick": "|X-gx --x- gx-g x--x|X--x g-x- -xgx g-g-|", "snare": "|---g X--- --g- X-g-|g--- X--- g-g- --gX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-x- X-x- X-x- X-x-|", y=(0, 0.55))],
        "hat_open": [role_lv(0, 1, y=(0.55, 0.8), hits=5, steps=16, rotation=2, hit="normal")],
        "ride": [role_lv(0, 1, y=(0.8, 1), hits=7, steps=16, rotation=1, hit="accent")],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.8, 1))],
    }
    fills = {
        "beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|X-xX|"}), fill("tom-beat", 0.3, {"kick": "|X---|", "tom2": "|-x-x|", "tom4": "|X---|"}, weight=1.6)],
        "half": [fill("half-shift", 0, {"kick": "|X--x --X-|", "snare": "|---- X-xX|"})],
        "bar": [fill("bar-shift", 0, {"kick": "|X--x --x- -x-- x-X-|", "snare": "|---- X--- ---- --XX|"}),
                fill("bar-toms", 0.4, {"kick": "|X--- ---- ---- --X-|", "snare": "|---- X--- ---- ----|", "tom1": "|---- ---- X--x ----|", "tom3": "|---- ---- ---- x--X|"}, weight=1.6)],
    }
    return build("rock-math-shift-126", "Rock · Math Shift (126)",
                 "Math-rock drumming: the kick lays groups of three over the bar so the pulse leans without leaving 4/4, ghost snares crowd in as X rises, and Y turns the hat into an open hat in fives, then a ride in sevens. Crisp, close to the grid.",
                 ["rock", "fast"], {"x": 0.35, "y": 0.45, "pieces": ["kick", "snare", "hihat", "ride", "crash", "toms"]},
                 {"swing": 50, "humanize_velocity": 4, "humanize_timing_ms": 2}, dyn((0.75, 1.0), ((104, 122), (86, 104), (26, 42)), {
                     "kick": ((106, 122), (90, 106), (74, 90)), "snare": ((108, 124), (92, 108), (24, 40)), "hat": ((84, 98), (68, 84), (30, 46)), "hat_open": ((92, 106), (80, 96), (30, 46)),
                     "ride": ((92, 108), (76, 92), (30, 46)), "crash": ((104, 122), (94, 108), (60, 80)), "tom": ((100, 118), (84, 102), (40, 60))}),
                 dict(kick=(-1, -1, 0), snare=(1, 2, 3), hat=(0, 0, 1), ride=(0, 0, 1), crash=(0, 0, 0), tom=(0, 0, 1)),
                 {}, {}, {"ghost": 86}, anch, roles, fills)

STYLE_BUILDERS = [("metal", thrash_gallop), ("metal", skank_run), ("metal", groove_half_time), ("metal", nu_bounce), ("metal", blast), ("metal", djent),
                  ("metal", prog_shift), ("metal", breakdown), ("punk", d_beat), ("rock", math_shift)]

def write_styles():
    out = {}
    for genre, fn in STYLE_BUILDERS:
        s = fn()
        dump(os.path.join(STYLES, genre, s["id"] + ".json"), s)
        out[s["id"]] = s
        print("style", genre, s["id"])
    return out

# ---------------------------------------------------------------------------------------------------------------- the songs

sys.path.insert(0, os.path.join(ROOT, "tools"))
from gen_factory_songs import row, euclid, ramp, bits  # the same cell helpers as the other factory songs

SONGS = os.path.join(ROOT, "songs", "factory")
KICK, SNARE, RIM, CLAP, CH, OH, CRASH, RIDE = 36, 38, 37, 39, 42, 46, 49, 51
T_LF, T_HF, T_L, T_LM, T_HM, T_H = 41, 43, 45, 47, 48, 50

def G(**kw):
    return kw

def bars(length, *per_bar):
    """Absolute steps of a part made of bars of `length` steps; each argument lists the steps of one bar."""
    out = []
    for b, steps in enumerate(per_bar):
        out += [b * length + s for s in steps]
    return out

def every(n, start, stop, offset=0):
    return list(range(start + offset, stop, n))

def rows_part(name, length, rows, groove, locks=None):
    p = {"name": name, "length": length, "rows": rows, "groove": groove}
    if locks:
        p["locks"] = locks
    return p

def rec_part(name, length, style, x, y, fill, groove, pieces=None, ways=None, seed=1, wheel=None, locks=None):
    r = {"style": style, "x": x, "y": y, "seed": seed, "fill": fill}
    if pieces is not None:
        r["pieces"] = pieces
    if ways:
        r["ways"] = ways
    p = {"name": name, "length": length, "recipe": r, "groove": groove}
    if locks:
        p["locks"] = locks
    if wheel is not None:
        p["fillsWheel"] = wheel
    return p

def song(name, desc, bpm, energy, use, styles_, parts):
    return {"schema": 1, "type": "song", "name": name, "description": desc, "use": use, "energy": energy, "bpm": bpm, "tags": ["metal"],
            "styles": styles_, "parts": parts}

def vel_at(steps, lo, hi):
    return ramp(sorted(steps), lo, hi)

def merge(*dicts):
    out = {}
    for d in dicts:
        out.update(d)
    return out

# ---- 1. thrash with an odd bridge ------------------------------------------------------------------------------------

def thrash_song(st):
    gallop = [4 * b + o for b in range(8) for o in (0, 2, 3)]
    intro = [
        row(KICK, 32, gallop, vel=vel_at(gallop, 94, 124), acc=every(4, 0, 32), ofs={0: -3, 16: -3}, clk=every(4, 0, 32), rep=None),
        row(CRASH, 32, [0, 16], vel={0: 124, 16: 118}, acc=[0, 16], clk=[0, 16]),
        row(SNARE, 32, [24, 26, 28, 29, 30, 31], vel=vel_at([24, 26, 28, 29, 30, 31], 84, 126), flam=[24], acc=[31], cond={28: 1, 29: 1}),
        row(T_L, 32, [15, 23], vel={15: 108, 23: 112}, chance={15: 80}),
    ]
    # 7/8: two bars of 14 sixteenths, grouped 2+2+3 eighths (the groups start on steps 0, 4 and 8)
    b1_k, b2_k = [0, 2, 3, 8, 10, 11], [0, 2, 3, 4, 8, 10, 12, 13]
    kick78 = bars(14, b1_k, b2_k)
    snare78 = bars(14, [4, 8, 13], [4, 8, 12, 13])
    hat78 = bars(14, [0, 2, 4, 6, 8, 10], [0, 2, 4, 6, 8, 10])
    oh78 = bars(14, [12], [])
    seven8 = [
        row(KICK, 28, kick78, vel=merge({s: 118 for s in (0, 14)}, {s: 104 for s in kick78 if s not in (0, 14)}), acc=[0, 4, 8, 14, 18, 22], clk=[0, 14], ofs={0: -3, 14: -3}),
        row(SNARE, 28, snare78, vel={4: 112, 8: 124, 13: 44, 18: 112, 22: 124, 26: 70, 27: 78}, acc=[8, 22], flam=[8, 22], chance={13: 70, 26: 80}, ofs={4: 4, 8: 4, 18: 4, 22: 4}),
        row(CH, 28, hat78, vel=vel_at(hat78, 80, 96), acc=[0, 4, 8, 14, 18, 22]),
        row(OH, 28, oh78, vel={12: 100}),
        row(CRASH, 28, [0, 14], vel={0: 124, 14: 120}, acc=[0, 14]),
        row(T_HM, 28, [24, 26], vel={24: 104, 26: 110}, cond={24: 2, 26: 2}),
        row(T_L, 28, [27], vel={27: 116}, cond={27: 2}),
    ]
    # 6/8: two bars of 12 sixteenths, two dotted quarters each
    six8 = [
        row(KICK, 24, bars(12, [0, 4], [0, 4, 8, 10]), vel={0: 118, 4: 100, 12: 118, 16: 100, 20: 96, 22: 104}, acc=[0, 12], ofs={0: -2, 12: -2}),
        row(SNARE, 24, bars(12, [6], [6, 9]), vel={6: 116, 18: 118, 21: 56}, acc=[6, 18], ofs={6: 6, 18: 6, 21: 4}, chance={21: 75}),
        row(CH, 24, bars(12, [0, 2, 4, 6, 8, 10], [0, 2, 4, 6, 8, 10]), vel=vel_at(range(0, 24, 2), 78, 92)),
        row(CRASH, 24, [0], vel={0: 120}, acc=[0]),
    ]
    tom_run = [T_H, T_HM, T_LM, T_L, T_HF, T_LF]
    tombreak = [row(tom_run[i % 6], 16, [s for s in range(16) if s % 6 == i and s >= 2 or (i == 0 and s == 0)], vel=None) for i in range(6)]
    tombreak = [
        row(KICK, 16, [0, 8, 12, 13, 14, 15], vel=vel_at([0, 8, 12, 13, 14, 15], 108, 127), acc=[0, 8]),
        row(SNARE, 16, [0, 2, 4, 6], vel=vel_at([0, 2, 4, 6], 100, 118), flam=[0]),
        row(T_H, 16, [8, 9], vel={8: 104, 9: 110}),
        row(T_HM, 16, [10, 11], vel={10: 108, 11: 114}),
        row(T_L, 16, [12, 13], vel={12: 112, 13: 118}, acc=[13]),
        row(T_LF, 16, [14, 15], vel={14: 118, 15: 126}, acc=[15], flam=[15]),
        row(CRASH, 16, [0], vel={0: 120}, acc=[0]),
    ]
    outro_k = [0, 3, 8, 11, 16, 24]
    outro = [
        row(KICK, 32, outro_k, vel=vel_at(outro_k, 112, 60), ofs={s: 4 for s in outro_k}),
        row(SNARE, 32, [8, 24], vel={8: 96, 24: 70}, ofs={8: 7, 24: 9}),
        row(CRASH, 32, [0, 16], vel={0: 118, 16: 90}, acc=[0]),
        row(RIDE, 32, every(4, 0, 32), vel=vel_at(every(4, 0, 32), 80, 40)),
    ]
    heavy = G(humanize_velocity=5, humanize_timing_ms=2, note_length=40, accent_velocity=122)
    return song(
        "Metal · Thrash Odd Bridge (196)",
        "Around 196 bpm: gallop intro, verse, skank run, pre-chorus, chorus, a bridge in 7/8, a 6/8 interlude, solo, tom break, last chorus and a half-speed outro. Pushed thrash with two odd-meter parts.",
        196, 5, "live", [st["metal-thrash-gallop-200"], st["metal-skank-run-188"]],
        [rows_part("Gallop Intro", 32, intro, heavy),
         rec_part("Verse", 64, "metal-thrash-gallop-200", 0.3, 0.45, "beat", G(humanize_velocity=5, humanize_timing_ms=2, note_length=40), seed=7101),
         rec_part("Skank Run", 32, "metal-skank-run-188", 0.5, 0.55, "half", G(humanize_velocity=4, humanize_timing_ms=2, note_length=35), seed=7102, ways={"kick": 0.2}),
         rec_part("Pre-chorus", 32, "metal-thrash-gallop-200", 0.65, 0.72, "half", G(humanize_velocity=5, humanize_timing_ms=2, beat_emphasis=6, note_length=40),
                  pieces=["kick", "snare", "hihat", "ride", "crash"], ways={"hihat": -0.2}, seed=7103),
         rec_part("Chorus", 64, "metal-thrash-gallop-200", 0.9, 0.95, "bar", G(humanize_velocity=5, humanize_timing_ms=2, accent_velocity=126, beat_emphasis=8, note_length=40),
                  ways={"toms": 0.2, "kick": 0.2}, seed=7104, wheel=0.9),
         rows_part("7/8 Bridge", 28, seven8, G(humanize_velocity=4, humanize_timing_ms=2, note_length=40, flam_ms=14, accent_velocity=124)),
         rows_part("6/8 Interlude", 24, six8, G(humanize_velocity=4, humanize_timing_ms=3, note_length=75, swing=54)),
         rec_part("Solo", 64, "metal-thrash-gallop-200", 0.8, 0.9, "bar", G(humanize_velocity=5, humanize_timing_ms=2, beat_emphasis=8, note_length=40),
                  ways={"hihat": -0.3, "crash": 0.2}, seed=7105, locks=[RIDE]),
         rows_part("Tom Break", 16, tombreak, G(humanize_velocity=4, flam_ms=16, note_length=45)),
         rec_part("Last Chorus", 64, "metal-thrash-gallop-200", 1.0, 1.0, "bar", G(humanize_velocity=4, humanize_timing_ms=2, accent_velocity=127, beat_emphasis=12, note_length=35),
                  ways={"kick": 0.35, "hihat": -0.25, "crash": 0.4}, seed="9876543210987654321", wheel=1.0),
         rows_part("Outro", 32, outro, G(humanize_velocity=5, humanize_timing_ms=4, note_length=90, rate="1/8"))])

# ---- 2. nu metal with a 5/4 bridge ------------------------------------------------------------------------------------

def nu_song(st):
    intro = [
        row(CH, 16, every(2, 0, 16), vel=vel_at(every(2, 0, 16), 70, 96), acc=[0, 8]),
        row(SNARE, 16, [3, 7, 10, 13], vel={3: 40, 7: 46, 10: 42, 13: 52}, chance={3: 80, 7: 85, 10: 75, 13: 70}, cond={13: 2}),
        row(RIM, 16, [4, 12], vel={4: 108, 12: 114}, acc=[12], flam=[12]),
        row(KICK, 16, [0, 10], vel={0: 118, 10: 104}, acc=[0], clk=[0]),
    ]
    # 5/4: two bars of 20 sixteenths (five quarters, backbeat on 2 and 4, the fifth beat pushes into the next bar)
    k54 = bars(20, [0, 3, 6, 12, 16, 18], [0, 3, 6, 10, 12, 16, 17, 18])
    s54 = bars(20, [4, 12, 7, 11], [4, 12, 19])
    five4 = [
        row(KICK, 40, k54, vel=merge({s: 104 for s in k54}, {0: 120, 20: 120}), acc=[0, 20], clk=[0, 20], ofs={0: -3, 20: -3}),
        row(SNARE, 40, [4, 7, 11, 12, 24, 32, 39], vel={4: 114, 7: 40, 11: 46, 12: 120, 24: 116, 32: 122, 39: 60}, acc=[12, 32], flam=[12, 32], chance={7: 75, 11: 70, 39: 80},
            ofs={4: 4, 12: 4, 24: 4, 32: 4}),
        row(CH, 40, [s for s in every(2, 0, 40) if s not in (14, 34)], vel=vel_at(every(2, 0, 40), 76, 94), acc=[0, 20]),
        row(OH, 40, [14, 34], vel={14: 100, 34: 104}),
        row(CRASH, 40, [0, 20], vel={0: 124, 20: 118}, acc=[0, 20]),
        row(T_LF, 40, [37, 38, 39], vel={37: 108, 38: 114, 39: 122}, flam=[37], cond={37: 2, 38: 2, 39: 2}),
    ]
    floor = [
        row(KICK, 16, [0, 3, 8, 11], vel={0: 118, 3: 100, 8: 116, 11: 100}, rep={3: 2, 11: 2}, acc=[0, 8]),
        row(T_LF, 16, [0, 4, 8, 12, 14, 15], vel={0: 116, 4: 112, 8: 118, 12: 114, 14: 118, 15: 126}, flam=[0, 8, 15], acc=[0, 8, 15]),
        row(T_L, 16, [2, 6, 10], vel={2: 98, 6: 100, 10: 102}, chance={2: 85, 6: 85, 10: 85}),
        row(SNARE, 16, [4, 12], vel={4: 108, 12: 112}, acc=[12]),
        row(CRASH, 16, [0, 8], vel={0: 122, 8: 118}, acc=[0]),
    ]
    outro = [
        row(KICK, 32, [0, 6, 12, 22], vel={0: 110, 6: 96, 12: 84, 22: 70}, ofs={0: 3, 6: 3, 12: 4, 22: 5}),
        row(SNARE, 32, [8, 24], vel={8: 90, 24: 66}, ofs={8: 8, 24: 10}),
        row(T_LF, 32, [30, 31], vel={30: 60, 31: 70}),
        row(CRASH, 32, [0], vel={0: 110}, acc=[0]),
    ]
    g = G(humanize_velocity=6, humanize_timing_ms=3)
    return song(
        "Metal · Nu Groove 5/4 Bridge (104)",
        "Around 104 bpm: scratchy intro, bouncy verse, pre-chorus, chorus, a bridge in 5/4, a slow breakdown, floor-tom break, last chorus and a half-speed outro. Ghost snares and a lagging backbeat.",
        104, 4, "live", [st["metal-nu-bounce-104"], st["metal-breakdown-chug-72"]],
        [rows_part("Scratch Intro", 16, intro, merge(g, G(note_length=40, flam_ms=18))),
         rec_part("Verse", 64, "metal-nu-bounce-104", 0.3, 0.4, "beat", merge(g, G(note_length=45)), seed=7201),
         rec_part("Pre", 32, "metal-nu-bounce-104", 0.55, 0.6, "half", merge(g, G(beat_emphasis=5, note_length=45)), ways={"snare": 0.2, "hihat": -0.2}, seed=7202),
         rec_part("Chorus", 64, "metal-nu-bounce-104", 0.85, 0.95, "bar", merge(g, G(accent_velocity=124, beat_emphasis=8, note_length=40)), ways={"toms": 0.25}, seed=7203, wheel=0.9),
         rows_part("5/4 Bridge", 40, five4, merge(g, G(note_length=45, flam_ms=16, accent_velocity=122))),
         rec_part("Breakdown", 32, "metal-breakdown-chug-72", 0.5, 0.9, "none", G(humanize_velocity=4, humanize_timing_ms=2, note_length=70, flam_ms=22), locks=[RIDE], seed=7204),
         rows_part("Floor Tom Break", 16, floor, G(humanize_velocity=4, flam_ms=20, note_length=55)),
         rec_part("Last Chorus", 64, "metal-nu-bounce-104", 1.0, 1.0, "bar", merge(g, G(accent_velocity=127, beat_emphasis=12, note_length=35)),
                  ways={"kick": 0.3, "crash": 0.4}, seed="1234567890123456789", wheel=1.0),
         rows_part("Outro", 32, outro, G(humanize_velocity=5, humanize_timing_ms=4, note_length=90, rate="1/8"))])

# ---- 3. progressive: shifting meters ---------------------------------------------------------------------------------

def prog_song(st):
    count = [
        row(CH, 16, [0, 4, 8, 12], vel={0: 100, 4: 84, 8: 90, 12: 84}, acc=[0]),
        row(RIM, 16, [8, 12], vel={8: 100, 12: 104}),
        row(KICK, 16, [0], vel={0: 112}, acc=[0]),
    ]
    # 7/8 as 3+2+2 eighths: groups start on steps 0, 6 and 10
    k78 = bars(14, [0, 3, 6, 10, 12], [0, 2, 6, 10])
    seven8 = [
        row(KICK, 28, k78, vel=merge({s: 102 for s in k78}, {0: 118, 14: 118, 6: 114, 20: 114, 10: 112, 24: 112}), acc=[0, 6, 10, 14, 20, 24], clk=[0, 14]),
        row(SNARE, 28, bars(14, [6, 10], [6, 10, 13]), vel={6: 116, 10: 118, 20: 118, 24: 122, 27: 50}, acc=[10, 24], chance={27: 70}, ofs={6: 2, 10: 2, 20: 2, 24: 2}),
        row(CH, 28, [s for s in every(2, 0, 28) if s not in (6, 10, 20, 24)], vel=vel_at(every(2, 0, 28), 74, 92)),
        row(RIDE, 28, [6, 10, 20, 24], vel={6: 100, 10: 104, 20: 100, 24: 108}, acc=[6, 10, 20, 24]),
        row(CRASH, 28, [0, 14], vel={0: 124, 14: 118}, acc=[0, 14]),
    ]
    five4 = [
        row(KICK, 40, bars(20, [0, 6, 10, 16], [0, 3, 6, 10, 16, 18]), vel={0: 118, 6: 104, 10: 104, 16: 110, 20: 118, 23: 100, 26: 104, 30: 104, 36: 110, 38: 112}, acc=[0, 20]),
        row(SNARE, 40, bars(20, [4, 12, 18], [4, 12, 17, 19]), vel={4: 114, 12: 120, 18: 56, 24: 114, 32: 122, 37: 50, 39: 100}, acc=[12, 32], chance={18: 75, 37: 70}),
        row(RIDE, 40, every(2, 0, 40), vel=vel_at(every(2, 0, 40), 76, 96), acc=[0, 20, 12, 32]),
        row(CRASH, 40, [0, 20], vel={0: 122, 20: 116}, acc=[0, 20]),
        row(T_HM, 40, [38, 39], vel={38: 106, 39: 114}, cond={38: 2, 39: 2}),
    ]
    # seven against four: the ride keeps the quarter (7 hits over 28 steps), the kick plays every seventh step (4 hits), a tom every seventh from step 3
    poly = [
        row(RIDE, 28, every(4, 0, 28), vel=merge({s: 92 for s in every(4, 0, 28)}, {0: 108}), acc=[0]),
        row(KICK, 28, every(7, 0, 28), vel={0: 122, 7: 110, 14: 112, 21: 110}, acc=[0, 14], clk=every(7, 0, 28)),
        row(SNARE, 28, [8, 20], vel={8: 114, 20: 120}, acc=[20]),
        row(T_H, 28, every(7, 3, 28), vel={3: 100, 10: 104, 17: 108, 24: 114}, acc=[24]),
        row(CRASH, 28, [0], vel={0: 120}, acc=[0]),
    ]
    # 9/8 as 2+2+2+3 eighths: groups start on steps 0, 4, 8 and 12 (the last lasts six sixteenths)
    nine8 = [
        row(KICK, 36, bars(18, [0, 8, 12, 15], [0, 4, 8, 12, 14, 16]), vel={0: 118, 8: 108, 12: 112, 15: 100, 18: 118, 22: 104, 26: 108, 30: 112, 32: 102, 34: 108}, acc=[0, 18]),
        row(SNARE, 36, [4, 12, 22, 30], vel={4: 112, 12: 118, 22: 112, 30: 122}, acc=[12, 30], flam=[30]),
        row(CH, 36, [s for s in every(2, 0, 36) if s not in (16, 34)], vel=vel_at(every(2, 0, 36), 74, 94)),
        row(OH, 36, [16, 34], vel={16: 98, 34: 104}),
        row(CRASH, 36, [0, 18], vel={0: 122, 18: 116}, acc=[0, 18]),
    ]
    six8 = [
        row(KICK, 24, bars(12, [0, 4, 9], [0, 4, 6, 10]), vel={0: 116, 4: 100, 9: 96, 12: 116, 16: 100, 18: 104, 22: 108}, acc=[0, 12], ofs={0: -1, 12: -1}),
        row(SNARE, 24, [6, 18, 21], vel={6: 112, 18: 116, 21: 52}, acc=[18], chance={21: 70}),
        row(RIDE, 24, every(2, 0, 24), vel=vel_at(every(2, 0, 24), 72, 90)),
        row(CRASH, 24, [0], vel={0: 118}, acc=[0]),
    ]
    g = G(humanize_velocity=4, humanize_timing_ms=2)
    return song(
        "Metal · Shifting Meters (132)",
        "Around 132 bpm: count-in, verse, 7/8 riff, chorus, a 5/4 turn, seven against four, a 9/8 dance, the chorus returning, a 6/8 coda and a djent outro. Odd meters between 4/4 sections.",
        132, 4, "rehearsal", [st["metal-prog-shift-132"], st["metal-djent-sync-118"]],
        [rows_part("Count-in", 16, count, merge(g, G(note_length=30))),
         rec_part("Verse", 64, "metal-prog-shift-132", 0.35, 0.45, "beat", merge(g, G(note_length=45)), seed=7301),
         rows_part("7/8 Riff", 28, seven8, merge(g, G(note_length=40, accent_velocity=122))),
         rec_part("Chorus", 64, "metal-djent-sync-118", 0.7, 0.8, "half", merge(g, G(accent_velocity=124, beat_emphasis=6, note_length=35)), ways={"crash": 0.3}, seed=7302),
         rows_part("5/4 Turn", 40, five4, merge(g, G(note_length=45))),
         rows_part("Seven Over Four", 28, poly, G(humanize_velocity=3, humanize_timing_ms=1, note_length=50, accent_velocity=124)),
         rows_part("9/8 Dance", 36, nine8, merge(g, G(note_length=40, flam_ms=15))),
         rec_part("Chorus Return", 64, "metal-prog-shift-132", 0.85, 0.9, "bar", merge(g, G(accent_velocity=126, beat_emphasis=8, note_length=40)), ways={"kick": 0.25, "hihat": -0.2},
                  seed=7303, wheel=0.9),
         rows_part("6/8 Coda", 24, six8, G(humanize_velocity=4, humanize_timing_ms=3, note_length=70, swing=56)),
         rec_part("Djent Outro", 32, "metal-djent-sync-118", 0.5, 0.6, "half", G(humanize_velocity=3, humanize_timing_ms=1, note_length=35), seed="5551212555121255512", locks=[RIDE])])

# ---- 4. extreme: blasts and a waltz crush ----------------------------------------------------------------------------

def blast_song(st):
    k16 = list(range(0, 32))
    roll = [
        row(KICK, 32, k16, vel=vel_at(k16, 86, 127), acc=every(8, 0, 32), clk=every(8, 0, 32), rep={s: 1 for s in ()}),
        row(CRASH, 32, [0, 16], vel={0: 124, 16: 118}, acc=[0, 16]),
        row(SNARE, 32, [24, 26, 28, 29, 30, 31], vel=vel_at([24, 26, 28, 29, 30, 31], 90, 127), acc=[31]),
    ]
    # 3/4: four bars of 12 sixteenths; the kick follows an Euclidean E(5,12), the snare answers on the second and third quarters
    kick34 = []
    for b in range(4):
        kick34 += [b * 12 + s for s in euclid(12, 5, 0)]
    snare34 = bars(12, [4, 8], [4, 8], [4, 8], [4, 6, 8, 10])
    waltz = [
        row(KICK, 48, kick34, vel=merge({s: 108 for s in kick34}, {0: 122, 12: 118, 24: 118, 36: 118}), acc=[0, 12, 24, 36], clk=[0, 12, 24, 36]),
        row(SNARE, 48, snare34, vel=merge({s: 112 for s in snare34}, {8: 122, 20: 122, 32: 122, 46: 126, 40: 100, 42: 106}), acc=[8, 20, 32, 46], flam=[8, 20, 32]),
        row(CRASH, 48, [0, 12, 24, 36], vel={0: 124, 12: 108, 24: 108, 36: 112}, acc=[0, 36]),
        row(RIDE, 48, every(4, 0, 48), vel=vel_at(every(4, 0, 48), 78, 100), cond={s: 1 for s in every(4, 0, 48)}),
        row(T_LM, 48, [43, 44, 45], vel={43: 100, 44: 106, 45: 112}, cond={43: 2, 44: 2, 45: 2}),
        row(T_L, 48, [47], vel={47: 124}, acc=[47], cond={47: 2}),
    ]
    outro = [
        row(KICK, 32, [0, 4, 8, 12, 16, 24], vel=vel_at([0, 4, 8, 12, 16, 24], 112, 64), ofs={s: 3 for s in [0, 4, 8, 12, 16, 24]}),
        row(SNARE, 32, [8, 24], vel={8: 96, 24: 68}, ofs={8: 6, 24: 8}),
        row(CRASH, 32, [0, 16], vel={0: 116, 16: 92}, acc=[0]),
    ]
    g = G(humanize_velocity=4, humanize_timing_ms=1, note_length=30)
    return song(
        "Metal · Blast Fury Waltz (210)",
        "Around 210 bpm: kick roll, blast verse, skank verse, hammer blast, slow breakdown, a crushing 3/4 waltz, gravity blast, double-time skank and a half-speed outro. The fastest and heaviest of the pack.",
        210, 5, "workout", [st["metal-blast-beat-220"], st["metal-skank-run-188"], st["metal-breakdown-chug-72"]],
        [rows_part("Kick Roll", 32, roll, merge(g, G(accent_velocity=124))),
         rec_part("Blast Verse", 64, "metal-blast-beat-220", 0.4, 0.6, "beat", g, seed=7401),
         rec_part("Skank Verse", 32, "metal-skank-run-188", 0.4, 0.5, "half", g, seed=7402, ways={"hihat": -0.2}),
         rec_part("Hammer", 64, "metal-blast-beat-220", 0.7, 0.95, "half", merge(g, G(beat_emphasis=6, accent_velocity=126)), ways={"crash": 0.3, "kick": 0.2}, seed=7403, wheel=0.5),
         rec_part("Slow Breakdown", 32, "metal-breakdown-chug-72", 0.4, 0.9, "none", G(humanize_velocity=4, humanize_timing_ms=2, note_length=70, flam_ms=22), seed=7404, locks=[RIDE]),
         rows_part("3/4 Waltz Crush", 48, waltz, G(humanize_velocity=4, humanize_timing_ms=2, note_length=45, flam_ms=18, accent_velocity=126)),
         rec_part("Gravity Blast", 64, "metal-blast-beat-220", 1.0, 1.0, "bar", merge(g, G(accent_velocity=127, beat_emphasis=10)), ways={"kick": 0.3, "hihat": -0.25, "crash": 0.4},
                  seed="2718281828459045235", wheel=1.0),
         rec_part("Double-time Skank", 32, "metal-skank-run-188", 0.9, 0.8, "half", merge(g, G(beat_emphasis=8)), seed=7405),
         rows_part("Outro", 32, outro, G(humanize_velocity=5, humanize_timing_ms=4, note_length=90, rate="1/8"))])

SONG_BUILDERS = [("metal", "thrash-odd-bridge", thrash_song), ("metal", "nu-groove-5-4-bridge", nu_song), ("metal", "shifting-meters", prog_song), ("metal", "blast-fury-waltz", blast_song)]

def write_songs(styles):
    for genre, fname, fn in SONG_BUILDERS:
        d = fn(styles)
        dump(os.path.join(SONGS, genre, fname + ".json"), d)
        print("song", genre, fname, len(d["parts"]), "parts")

if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "all"
    built = write_styles() if what in ("styles", "all") else {s["id"]: s for s in (fn() for _, fn in STYLE_BUILDERS)}
    if what in ("songs", "all"):
        write_songs(built)
