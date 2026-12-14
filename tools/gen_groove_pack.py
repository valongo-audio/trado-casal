#!/usr/bin/env python3
"""The second pack: six styles (hardcore x2, techno, electro, Motown x2) and six songs (rock, punk, hardcore, techno, electro, funk with Motown parts).

Built on the helpers of gen_heavy_pack.py. Original material of each genre (rule 6 of docs/STYLE-AUTHORING.md): no groove of a recognisable song.
Usage: python3 tools/gen_groove_pack.py [styles|songs]   (no argument: both)
"""
import os, sys, glob, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_heavy_pack import *  # noqa: F401,F403  (the style and song helpers)
import gen_heavy_pack as H
import add_style_layers as L  # the layer roles of D111 (kick_sub, snare_alt, clap_room, clap_click, shaker, perc)

def mdyn(y_scale=(0.8, 1.0), kick=((108, 127), (92, 108), (78, 94)), snare=((110, 127), (92, 108), (24, 40)), hat=((84, 100), (66, 84), (30, 46)),
         clap=((104, 122), (88, 104), (40, 60)), ride=((90, 106), (74, 90), (30, 46)), crash=((104, 126), (92, 106), (60, 80)), tom=((100, 122), (84, 102), (40, 60))):
    roles = {"kick": kick, "snare": snare, "hat": hat, "hat_open": ((92, 108), (80, 96), (30, 46)), "clap": clap, "rim": ((90, 108), (74, 92), (30, 46)),
             "ride": ride, "crash": crash, "tom": tom}
    return dyn(y_scale, ((104, 124), (86, 104), (28, 44)), roles)

PCS = ["kick", "snare", "hihat", "ride", "crash", "toms"]

def hardcore_fast():
    anch = anchor([
        ("fast-two", 0.0, 0.3, {"kick": "|X-x- X-x- X-x- X-x-|", "snare": "|---- X--- ---- X---|"}),
        ("pushing", 0.3, 0.6, {"kick": "|X-x- X-xx X-x- X-xx|", "snare": "|---- X--- ---- X-gX|"}),
        ("flat-out", 0.6, 1.0, {"kick": "|Xxxx Xxxx Xxxx Xxxx|X-xx X-xx X-xx xxxx|", "snare": "|---- X--- ---- X-xX|---- X--- ---- XxXX|"}),
    ])
    roles = {"hat": [role_lv(0, 1, "|X-x- x-x- X-x- x-x-|", y=(0, 0.65))], "ride": [role_lv(0, 1, "|X-X- X-X- X-X- X-X-|", y=(0.65, 1))],
             "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.8, 1))]}
    fills = {"beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|XxXx|"})],
             "half": [fill("half-snare", 0, {"kick": "|---- X---|", "snare": "|XxXx X-XX|"}), fill("half-toms", 0.4, {"kick": "|X--- X---|", "tom3": "|Xx-- ----|", "tom5": "|---- XxX-|"}, weight=1.6)],
             "bar": [fill("bar-snare", 0, {"kick": "|X--- ---- ---- ----|", "snare": "|--XX XxXx XxXx XXXX|"}),
                     fill("bar-toms", 0.4, {"kick": "|X--- X--- X--- X---|", "tom2": "|X-X- ---- ---- ----|", "tom4": "|---- X-X- ---- ----|", "tom6": "|---- ---- XXXX XXXX|"}, weight=1.6)]}
    return build("punk-hardcore-fast-200", "Punk · Hardcore Fast (200)",
                 "Fast hardcore: backbeat on 2 and 4 over a driving kick that doubles up and then runs in sixteenths as X rises. Hat on eighths; harder Y moves to the ride and adds crashes. Loose, pushed and dry.",
                 ["punk", "fast"], {"x": 0.3, "y": 0.5, "pieces": PCS}, {"swing": 50, "humanize_velocity": 7, "humanize_timing_ms": 4}, heavy_dyn(y_scale=(0.8, 1.0)),
                 dict(kick=(-4, -3, -1), snare=(-3, -3, -2), hat=(-2, -2, 0), ride=(-2, -2, 0), crash=(-1, -1, -1), tom=(-2, -2, -1)), {}, {}, {"ghost": 86}, anch, roles, fills)

def hardcore_two_step():
    anch = anchor([
        ("two-step", 0.0, 0.35, {"kick": "|X--- ---- X--- ----|", "snare": "|--X- ---- --X- ----|"}),
        ("pit", 0.35, 0.7, {"kick": "|X--- --x- X--- --x-|X--- --x- X--- -xx-|", "snare": "|--X- ---- --X- ----|--X- ---- --X- --xX|"}),
        ("mosh", 0.7, 1.0, {"kick": "|X-x- --x- X-x- --xx|X--x --xg X-x- xxg-|", "snare": "|--X- --g- --X- --g-|--X- ---- --X- g-gX|"}),
    ])
    roles = {"hat": [role_lv(0, 1, "|X-x- X-x- X-x- X-x-|", y=(0, 0.6))], "ride": [role_lv(0, 1, "|X--- X--- X--- X---|", y=(0.6, 1))],
             "crash": [role_lv(0, 1, "|X--- ---- X--- ----|", y=(0.5, 1))]}
    fills = {"beat": [fill("snare-beat", 0, {"kick": "|X---|", "snare": "|X-xX|"}), fill("tom-beat", 0.3, {"kick": "|X---|", "tom4": "|--x-|", "tom6": "|---X|"}, weight=1.6)],
             "half": [fill("half-slam", 0, {"kick": "|X--- X---|", "snare": "|---- --XX|"}), fill("half-toms", 0.3, {"kick": "|X--- ----|", "tom3": "|--x- ----|", "tom5": "|---- X-X-|", "tom6": "|---- ---X|"}, weight=1.6)],
             "bar": [fill("bar-slam", 0, {"kick": "|X--- X--- X--- XxXx|", "snare": "|---- ---- X--- ----|"}),
                     fill("bar-tom-fall", 0.3, {"kick": "|X--- ---- ---- ---X|", "tom1": "|X--- ---- ---- ----|", "tom2": "|---- X--- ---- ----|", "tom4": "|---- ---- X--- ----|",
                                                "tom6": "|---- ---- ---- X-XX|"}, weight=2)]}
    return build("punk-hardcore-two-step-160", "Punk · Hardcore Two-Step (160)",
                 "The two-step of the hardcore pit: kick on 1 and 3, snare on the and of 1 and 3, then a kick that chugs between them and a snare that crowds in as X rises. Crashes land on the heavy hits. Heavy, a little late.",
                 ["punk", "fast", "half-time"], {"x": 0.3, "y": 0.55, "pieces": PCS}, {"swing": 50, "humanize_velocity": 6, "humanize_timing_ms": 3}, heavy_dyn(y_scale=(0.8, 1.0)),
                 dict(kick=(-2, -2, -1), snare=(2, 3, 4), hat=(0, 0, 1), ride=(1, 1, 2), crash=(1, 1, 1), tom=(1, 1, 2)), {"kick": {"ghost": 2}}, {"snare": {"accent": True}}, {"ghost": 86}, anch, roles, fills)

def techno_poly():
    anch = anchor([
        ("four", 0.0, 0.35, {"kick": "|X--- X--- X--- X---|", "clap": "|---- X--- ---- X---|"}),
        ("four-plus", 0.35, 0.7, {"kick": "|X--- X--- X--- X--g|", "clap": "|---- X--- ---- X---|"}),
        ("four-rolling", 0.7, 1.0, {"kick": "|X--- X--g X--- X-gg|", "clap": "|---- X--- ---g X---|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, y=(0, 0.5), hits=11, steps=16, rotation=2, hit="normal")],
        "hat_open": [role_lv(0, 1, "|---- --x- ---- --x-|", y=(0.5, 1))],
        "ride": [role_lv(0.35, 1, y=(0.5, 1), hits=7, steps=16, rotation=1, hit="normal")],
        "rim": [role_lv(0.35, 1, y=(0, 1), hits=3, steps=16, rotation=5, hit="ghost")],
        "tom4": [role_lv(0.6, 1, y=(0.5, 1), hits=5, steps=16, rotation=3, hit="normal")],
        "tom2": [role_lv(0.8, 1, y=(0.6, 1), hits=7, steps=16, rotation=6, hit="ghost")],
    }
    fills = {"beat": [fill("clap-beat", 0, {"clap": "|XxXx|", "kick": "|X---|"}), fill("tom-beat", 0.4, {"kick": "|X---|", "tom4": "|-x-x|"}, weight=1.6)],
             "half": [fill("half-roll", 0, {"clap": "|---- XxXX|", "kick": "|X--- X---|"}), fill("half-toms", 0.4, {"kick": "|X--- X---|", "tom2": "|--x- ----|", "tom4": "|---- x-xX|"}, weight=1.6)],
             "bar": [fill("bar-roll", 0, {"kick": "|X--- X--- X--- X---|", "clap": "|---- ---- XxXx XXXX|"}),
                     fill("bar-toms", 0.4, {"kick": "|X--- X--- X--- X---|", "tom2": "|---- --Xx ---- ----|", "tom4": "|---- ---- --Xx ----|", "tom6": "|---- ---- ---- XXXX|"}, weight=1.6)]}
    return build("techno-poly-euclid-132", "Techno · Poly Euclid (132)",
                 "Four on the floor with the top layers in uneven cycles: a hat in elevens, a ride in sevens, a rim ghost in threes and, as X rises, toms in fives and sevens that drift against the bar. Harder Y brings the open hat. Machine tight.",
                 ["techno", "fast", "four-on-the-floor"], {"x": 0.35, "y": 0.45, "pieces": ["kick", "clap", "hihat", "ride", "toms"]},
                 {"swing": 50, "humanize_velocity": 3, "humanize_timing_ms": 1}, mdyn(y_scale=(0.82, 1.0), kick=((112, 127), (100, 116), (86, 102))),
                 dict(kick=(0, 0, 0), clap=(0, 0, 0), hat=(0, 0, 0), ride=(0, 0, 0), rim=(0, 0, 0), tom=(0, 0, 0)), {}, {}, {"ghost": 92}, anch, roles, fills)

def electro_broken():
    anch = anchor([
        ("broken", 0.0, 0.3, {"kick": "|X--- --x- X--- ----|", "clap": "|---- X--- ---- X---|"}),
        ("skewed", 0.3, 0.65, {"kick": "|X--- --x- -x-- x-x-|X--x --x- X--- -x--|", "clap": "|---- X--- ---- X---|---- X--- ---g X---|"}),
        ("glitch", 0.65, 1.0, {"kick": "|X-x- --xg -x-x x-g-|X--x g-x- X-g- -xg-|", "clap": "|---- X--- --g- X---|---g X--- ---g X-g-|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|X-xg X-xg X-xg X-xg|", y=(0, 0.5))],
        "hat_open": [role_lv(0, 1, y=(0.5, 0.8), hits=3, steps=16, rotation=2, hit="normal")],
        "ride": [role_lv(0, 1, y=(0.8, 1), hits=7, steps=16, rotation=1, hit="accent")],
        "rim": [role_lv(0.5, 1, y=(0, 1), hits=5, steps=16, rotation=4, hit="ghost")],
        "tom3": [role_lv(0.6, 1, y=(0.5, 1), hits=3, steps=16, rotation=5, hit="normal")],
    }
    fills = {"beat": [fill("clap-beat", 0, {"clap": "|X-xX|", "kick": "|X---|"})],
             "half": [fill("half-glitch", 0, {"kick": "|X-x- --X-|", "clap": "|---- X-xX|"}), fill("half-toms", 0.4, {"kick": "|X--- --X-|", "tom1": "|--x- ----|", "tom3": "|---- X-x-|"}, weight=1.6)],
             "bar": [fill("bar-stutter", 0, {"kick": "|X--x --x- --x- x-X-|", "clap": "|---- X--- ---- XxXX|"}),
                     fill("bar-toms", 0.4, {"kick": "|X--- ---- ---- --X-|", "tom1": "|---- ---- X--x ----|", "tom3": "|---- ---- ---- x--X|"}, weight=1.6)]}
    return build("electro-broken-poly-120", "Electro · Broken Poly (120)",
                 "Broken-beat electro: a kick that skips around the clap on 2 and 4, then stutters into glitch fragments as X rises, over a ghosted hat, an open hat in threes and a rim in fives. Harder Y brings a ride in sevens. Tight and a touch pushed.",
                 ["electro", "fast"], {"x": 0.35, "y": 0.45, "pieces": ["kick", "clap", "hihat", "ride", "toms"]},
                 {"swing": 50, "humanize_velocity": 3, "humanize_timing_ms": 1}, mdyn(y_scale=(0.8, 1.0)),
                 dict(kick=(-1, -1, 0), clap=(0, 0, 1), hat=(0, 0, 1), ride=(0, 0, 1), rim=(0, 0, 1), tom=(0, 0, 0)), {}, {}, {"ghost": 88}, anch, roles, fills)

def motown_snares():
    anch = anchor([
        ("backbeat", 0.0, 0.3, {"kick": "|X--- ---- X--- --x-|", "snare": "|---- X--- ---- X---|"}),
        ("driving", 0.3, 0.6, {"kick": "|X--- --x- X-x- ---x|", "snare": "|---- X--- ---- X---|"}),
        ("four-on-the-snare", 0.6, 1.0, {"kick": "|X--- --xg X-x- --xg|", "snare": "|x--- X--- x--- X---|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|x-x- X-x- x-x- X-x-|", y=(0, 0.6)), role_lv(0, 1, "|x-xx X-xx x-xx X-xx|", y=(0.6, 1))],
        "clap": [role_lv(0, 1, "|---- X--- ---- X---|", y=(0.5, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.85, 1))],
    }
    fills = {"beat": [fill("snare-beat", 0, {"snare": "|X-xX|", "kick": "|X---|"}), fill("tumble-beat", 0.3, {"kick": "|X---|", "tom2": "|X-x-|", "tom4": "|--xX|"}, weight=1.6)],
             "half": [fill("half-roll", 0, {"snare": "|XxXx XXXX|", "kick": "|---- X---|"}), fill("half-tumble", 0.3, {"kick": "|X--- ----|", "tom2": "|--xx ----|", "tom4": "|---- xxXX|"}, weight=1.6)],
             "bar": [fill("bar-snare-run", 0, {"snare": "|---- X-X- XXXX XXXX|", "kick": "|X--- ---- ---- ----|"}),
                     fill("bar-tumble", 0.3, {"kick": "|X--- ---- ---- ----|", "snare": "|---- X-xx ---- ----|", "tom2": "|---- ---- X-xx ----|", "tom4": "|---- ---- ---- Xxxx|"}, weight=1.6)]}
    return build("soul-motown-four-snare-112", "Soul · Motown Four Snare (112)",
                 "Motown backbeat: snare on 2 and 4 with a handclap on top, a tambourine-like hat on eighths and a bouncing kick. As X rises the snare takes all four beats and the hat shakes sixteenths. Harder Y adds the clap and a crash. Tight, snare a hair late.",
                 ["soul", "mid", "swing"], {"x": 0.3, "y": 0.5, "pieces": ["kick", "snare", "clap", "hihat", "crash", "toms"]},
                 {"swing": 54, "humanize_velocity": 5, "humanize_timing_ms": 2}, mdyn(y_scale=(0.78, 1.0), kick=((106, 124), (90, 106), (76, 92)), snare=((110, 127), (96, 112), (26, 42))),
                 dict(kick=(-1, -1, 0), snare=(2, 3, 4), hat=(0, 1, 2), clap=(2, 3, 4), crash=(1, 1, 1), tom=(1, 1, 2)), {}, {}, {"ghost": 88}, anch, roles, fills)

def motown_jamerson():
    anch = anchor([
        ("walking-kick", 0.0, 0.3, {"kick": "|X--- --x- X--x ----|", "snare": "|---- X--- ---- X---|"}),
        ("pushing-bass", 0.3, 0.65, {"kick": "|X--x --x- X-x- -x--|X--- --xx X--x -x-g|", "snare": "|---- X--g ---g X---|---- X--- --g- X--g|"}),
        ("running-bass", 0.65, 1.0, {"kick": "|X-xx --x- X-xg -xg-|X--x -xx- X--x xxg-|", "snare": "|--g- X--g -g-g X--g|g--- X--- g-g- X-gX|"}),
    ])
    roles = {
        "hat": [role_lv(0, 1, "|x-x- X-x- x-x- X-x-|", y=(0, 0.6)), role_lv(0, 1, "|x-xx X-xx x-xx X-xx|", y=(0.6, 1))],
        "clap": [role_lv(0, 1, "|---- X--- ---- X---|", y=(0.6, 1))],
        "crash": [role_lv(0, 1, "|X--- ---- ---- ----|", y=(0.85, 1))],
    }
    fills = {"beat": [fill("snare-beat", 0, {"snare": "|X-xX|", "kick": "|X---|"}), fill("tumble-beat", 0.3, {"kick": "|X---|", "tom2": "|X-x-|", "tom4": "|--xX|"}, weight=1.6)],
             "half": [fill("half-roll", 0, {"snare": "|XxXx XXXX|", "kick": "|---- X---|"})],
             "bar": [fill("bar-roll", 0, {"snare": "|---- X-X- XXXX XXXX|", "kick": "|X--- ---- ---- ----|"}),
                     fill("bar-tumble", 0.3, {"kick": "|X--- ---- ---- ----|", "tom2": "|---- X-xx ----  ----|".replace("  ", " "), "tom4": "|---- ---- X-xx ----|", "tom6": "|---- ---- ---- Xxxx|"}, weight=1.6)]}
    return build("soul-motown-bass-drive-104", "Soul · Motown Bass Drive (104)",
                 "Motown with the kick playing the bass line: a walking pattern that pushes and runs as X rises, snare ghosts crowding in, a tambourine-like hat on eighths then sixteenths. Harder Y adds the handclap and a crash. Warm and slightly behind.",
                 ["soul", "mid", "swing"], {"x": 0.35, "y": 0.5, "pieces": ["kick", "snare", "clap", "hihat", "crash", "toms"]},
                 {"swing": 54, "humanize_velocity": 5, "humanize_timing_ms": 2}, mdyn(y_scale=(0.78, 1.0), kick=((106, 124), (90, 106), (76, 92)), snare=((108, 126), (94, 110), (26, 42))),
                 dict(kick=(-2, -1, 0), snare=(2, 3, 5), hat=(0, 1, 2), clap=(2, 3, 4), crash=(1, 1, 1), tom=(1, 1, 2)), {"kick": {"ghost": 1}}, {}, {"ghost": 86}, anch, roles, fills)

STYLE_LIST = [("punk", hardcore_fast), ("punk", hardcore_two_step), ("techno", techno_poly), ("electro", electro_broken), ("soul", motown_snares), ("soul", motown_jamerson)]

def write_styles2():
    out = {}
    for genre, fn in STYLE_LIST:
        s = fn()
        L.add_layers(s, L.LAYERS[s["id"]])
        dump(os.path.join(STYLES, genre, s["id"] + ".json"), s)
        out[s["id"]] = s
        print("style", genre, s["id"])
    return out

# ---------------------------------------------------------------------------------------------------------------- the songs

def style_has(sid, piece, own):
    """Whether the style draws something for the piece (songcheck warns about the pieces that would not sound)."""
    st = own.get(sid)
    if st is None:
        hits = glob.glob(os.path.join(STYLES, "*", sid + ".json"))
        st = json.load(open(hits[0], encoding="utf-8"))
    text = json.dumps({k: v for k, v in st.items() if k != "dynamics"})
    keys = {"hihat": ['"hat"', '"hat_open"'], "toms": ['"tom']}.get(piece, ['"%s"' % piece])
    return any(k in text for k in keys)

def song2(name, desc, bpm, energy, use, tag, styles_, parts, kits):
    d = H.song(name, desc, bpm, energy, use, styles_, parts)
    d["tags"] = [tag] + kits
    own = {x["id"]: x for x in styles_}
    for p in d["parts"]:
        r = p.get("recipe")
        if r and "pieces" in r:
            r["pieces"] = [pc for pc in r["pieces"] if style_has(r["style"], pc, own)]
            if style_has(r["style"], "perc", own) and "perc" not in r["pieces"]:  # the percussion layer is a piece of its own (D111)
                r["pieces"].append("perc")
    for p in d["parts"]:
        for r in p.get("rows", []):
            n = p["length"]
            assert len(r["steps"]) == n, (name, p["name"], r["id"], len(r["steps"]), n)
            assert r["id"] in VOICES8, (name, p["name"], r["id"])
    return d

# The sixteen independent roles of the synthetic routing fixture (tests/data/kits/layer-routing.xml): kick, snare, clap, closed and open hat, three toms, crash and ride, and six
# layer rows with a role of the Drummer (D111; ids 200-205 on a new instance that applies the kit): a sub kick, an alternative snare, a room clap, a click clap,
# a shaker and a percussion. The Drummer parts of the songs are only a recipe: the styles draw the layers. A song that names them still loads on any other instance: the rows it does not have are left out. The fixture has no rim row.
SUB, SNARE_ALT, CLAP_ROOM, CLAP_CLICK, SHAKER, PERC = 200, 201, 202, 203, 204, 205
VOICES8 = {KICK, SNARE, CLAP, CH, OH, T_H, T_LM, T_HF, CRASH, RIDE, SUB, SNARE_ALT, CLAP_ROOM, CLAP_CLICK, SHAKER, PERC}
KITS_ALL = ["layers"]
KITS_CLAP = ["layers"]
P_ROCK = ["kick", "snare", "hihat", "ride", "crash", "toms"]
P_CLAP = ["kick", "snare", "clap", "hihat", "ride", "crash", "toms"]

def pat(rid, s, g=42, x=84, X=106, H=122, **kw):
    """A row from a drawn pattern: . off, g ghost, x normal, X strong, # accent, F strong with flam. Spaces and bars are ignored."""
    s = s.replace(" ", "").replace("|", "")
    hits = [i for i, c in enumerate(s) if c != "."]
    vmap = {"g": g, "x": x, "X": X, "#": H, "F": X}
    return row(rid, len(s), hits, vel={i: vmap[s[i]] for i in hits}, acc=[i for i, c in enumerate(s) if c == "#"], flam=[i for i, c in enumerate(s) if c == "F"], **kw)

def rock_song(st):
    count = [pat(CH, "X...X...X.x.x.x."), pat(KICK, "X.......X.x.X.X.")]
    five4 = [  # two bars of 20 sixteenths: backbeat on 2 and 4, a stomp on the fifth beat, offbeat toms
        pat(KICK, "X... .... X.x. .... X.x." "X... ..x. X.x. .... X...", ofs={0: 0}, clk=[0, 20]),
        pat(SNARE, ".... X... .... X... ...." ".... X... .... X... ....", ofs={4: 3, 12: 3, 24: 3, 32: 3}),
        pat(CH, "X.x. x.x. x.x. x.x. x.x." "X.x. x.x. x.x. x.x. x.x."),
        pat(T_LM, ".... ..x. .... ..x. ...." ".... ..x. .... ..x. xXxF", chance={6: 85, 14: 85, 26: 85, 34: 85}),
        pat(CRASH, "#... .... .... .... ...." "#... .... .... .... ...."),
    ]
    seven8 = [  # 2+2+3 eighths
        pat(KICK, "X...X...X.x..." "X...X.x.X.x.x."),
        pat(SNARE, "....X......X.." "....X.....gX.."),
        pat(CH, "x.x.x.x.x.x..." "x.x.x.x.x.x..."),
        pat(OH, "............x." "............X."),
        pat(CRASH, "#............." "#............."),
    ]
    solo = [pat(SNARE, "X..X..X.X.x....."), pat(T_H, "..X.............") , pat(T_LM, ".....X..X.X....."), pat(T_HF, "............xxXF"), pat(SNARE_ALT, "..........g.g.g.", g=50), pat(KICK, "X...............")]
    six8 = [  # a lazy 6/8: snare late, hat on eighths, an open hat at the end of each bar
        pat(KICK, "X...X......." "X...X..x...."),
        pat(SNARE, "......X....." "......X.....", ofs={6: 6, 18: 6}),
        pat(CH, "X.x.x.x.x.x." "X.x.x.x.x.x."),
        pat(OH, "..........x." "..........x."),
        pat(CRASH, "#..........." "............"),
        pat(PERC, "..x...x...x." "..x...x...x.", x=70),
    ]
    tag = [pat(KICK, "X...X...X.X.#..."), pat(SNARE, "X...X...X.X.#..."), pat(CRASH, "#.......#...#..."), pat(SUB, "X.......X...#...")]
    g = G(humanize_velocity=5, humanize_timing_ms=3)
    return song2("Rock · Odd Time Stomp (124)",
                 "Around 124 bpm: count-in, a bare verse, a syncopated pre-chorus, a wide-open chorus, a 5/4 stomp, a heavy half-time bridge, a 7/8 riff, a snare-and-tom solo, a lazy 6/8, the last chorus and a tag. "
                 "Five different rock grooves, from almost nothing to everything, with meters that keep changing.",
                 124, 4, "live", "rock", [st["rock-math-shift-126"]],
                 [rows_part("Count-in", 16, count, merge(g, G(note_length=30))),
                  rec_part("Bare Verse", 64, "rock-light-snare-crash-121", 0.1, 0.15, "beat", merge(g, G(note_length=35)), pieces=P_ROCK, seed=8101, locks=[CRASH]),
                  rec_part("Pre-chorus", 32, "rock-syncopated-snare-push-123", 0.65, 0.55, "half", merge(g, G(beat_emphasis=5, note_length=45)), pieces=P_ROCK, seed=8102, ways={"kick": 0.25}),
                  rec_part("Wide-Open Chorus", 64, "rock-open-hat-build-130", 0.95, 1.0, "bar", merge(g, G(accent_velocity=124, beat_emphasis=8, note_length=45)), pieces=P_ROCK, seed=8103, wheel=0.9, ways={"crash": 0.3}),
                  rows_part("5/4 Stomp", 40, five4, merge(g, G(note_length=50, flam_ms=16, accent_velocity=122))),
                  rec_part("Half-Time Bridge", 32, "rock-half-time-open-hat-100", 0.7, 0.3, "none", G(humanize_velocity=4, humanize_timing_ms=5, note_length=80), pieces=P_ROCK, seed=8104),
                  rows_part("7/8 Riff", 28, seven8, merge(g, G(note_length=45, flam_ms=14))),
                  rows_part("Tom Solo", 16, solo, G(humanize_velocity=6, humanize_timing_ms=3, note_length=60, flam_ms=18, accent_velocity=124)),
                  rows_part("6/8 Drag", 24, six8, G(humanize_velocity=4, humanize_timing_ms=4, note_length=75, swing=56)),
                  rec_part("Last Chorus", 64, "rock-open-hat-push-145", 1.0, 1.0, "bar", merge(g, G(accent_velocity=127, beat_emphasis=12, note_length=40)), pieces=P_ROCK, seed="8200000000000000001", wheel=1.0,
                           ways={"kick": 0.3, "crash": 0.4}),
                  rows_part("Tag", 16, tag, G(humanize_velocity=3, note_length=90))], KITS_ALL)

def punk_song(st):
    count = [pat(SNARE, "X...X...X.x.xxXX", H=124), pat(KICK, "............X.X."), pat(CRASH, "#...............")]
    seven8 = [
        pat(KICK, "X.X.X...X.X..x" "X.X.X.x.X.X.xx"),
        pat(SNARE, "....X...X....." "....X...X..x.X"),
        pat(CH, "X.x.x.x.x.x.x." "X.x.x.x.x.x.x."),
        pat(CRASH, "#............." "#............."),
    ]
    brk = [pat(KICK, "X..X..X.X..X..X."), pat(SNARE, "....X.......X..F"), pat(SNARE_ALT, "....X.......X..."), pat(CRASH, "#.......#......."), pat(SUB, "X..X..X.X..X..X.")]
    outro = [pat(KICK, "X...X...x...g..."), pat(CRASH, "#...x..........."), pat(SNARE, "............x..."), pat(SUB, "X...............")]
    g = G(humanize_velocity=7, humanize_timing_ms=4, note_length=35)
    return song2("Punk · Skate Bridge 7/8 (190)",
                 "Around 190 bpm: count-in, a late-entry verse, a pushed chorus, a d-beat verse, a bridge in 7/8, a stop-and-go break, a slow stomp, a d-beat chorus, the last chorus and a crash outro. "
                 "From a half-empty verse to a wall of kick and snare, with a drop to half speed in the middle.",
                 190, 5, "video", "punk", [],
                 [rows_part("Count-in", 16, count, merge(g, G(accent_velocity=124))),
                  rec_part("Late Verse", 32, "punk-late-entry-190", 0.15, 0.25, "half", g, pieces=["kick", "snare", "hihat", "crash"], seed=8201),
                  rec_part("Pushed Chorus", 32, "punk-pushed-kick-backbeat-190", 0.85, 0.85, "half", merge(g, G(beat_emphasis=6)), pieces=P_ROCK, seed=8202, ways={"crash": 0.3}),
                  rec_part("D-Beat Verse", 64, "punk-d-beat-run-184", 0.45, 0.4, "beat", g, pieces=P_ROCK, seed=8203),
                  rows_part("7/8 Bridge", 28, seven8, merge(g, G(flam_ms=12, accent_velocity=124))),
                  rows_part("Stop-and-Go", 16, brk, merge(g, G(flam_ms=14))),
                  rec_part("Slow Stomp", 32, "punk-hardcore-two-step-160", 0.35, 0.2, "none", G(humanize_velocity=5, humanize_timing_ms=5, note_length=70), pieces=P_ROCK, seed=8205),
                  rec_part("D-Beat Chorus", 64, "punk-d-beat-run-184", 1.0, 0.95, "bar", merge(g, G(beat_emphasis=8)), pieces=P_ROCK, seed=8204, wheel=0.9),
                  rec_part("Last Chorus", 32, "punk-pushed-kick-backbeat-190", 1.0, 1.0, "half", merge(g, G(accent_velocity=127, beat_emphasis=10)), pieces=P_ROCK, seed="7000000000000000007", ways={"kick": 0.3, "crash": 0.4}),
                  rows_part("Crash Out", 16, outro, G(humanize_velocity=6, humanize_timing_ms=4, note_length=80, rate="1/8"))], KITS_ALL)

def hardcore_song(st):
    feedback = [pat(CRASH, "#.......x......."), pat(SNARE, "............gxXX"), pat(KICK, "X.......x...x.X.")]
    six8 = [  # a crushing 6/8: two bars of 12 sixteenths
        pat(KICK, "X..X..X....." "X..X..X..xx.", clk=[0, 12]),
        pat(SNARE, "......F....." "......F..g..", chance={21: 80}),
        pat(CRASH, "#..........." "#..........."),
        pat(T_LM, ".........x.." "..........xX", cond={22: 2, 23: 2}),
        pat(SUB, "X..X..X....." "X..X..X..xx."),
    ]
    call = [pat(SNARE, "X...X..........."), pat(SNARE_ALT, "X...X..........."), pat(T_H, "........x.......") , pat(T_LM, "..........x.x..."), pat(T_HF, "..............xF"), pat(KICK, "X.......X...X..."), pat(CRASH, "#..............."), pat(SUB, "X.......X...X...")]
    outro = [pat(CRASH, "#..............."), pat(KICK, "X.......x......."), pat(SNARE, "........g.......")]
    g = G(humanize_velocity=7, humanize_timing_ms=4, note_length=40)
    return song2("Hardcore · Two-Step Pit (180)",
                 "Around 180 bpm: feedback intro, the fast part, a two-step, a blast burst, the mosh part, a slow breakdown, a crushing 6/8, a drum call, the fast part again and a crash outro. "
                 "Loose, heavy and made for the pit: blasts, two-step and breakdown are three different drummers.",
                 180, 5, "live", "punk", [st["punk-hardcore-fast-200"], st["punk-hardcore-two-step-160"]],
                 [rows_part("Feedback", 16, feedback, merge(g, G(accent_velocity=126))),
                  rec_part("Fast Part", 64, "punk-hardcore-fast-200", 0.35, 0.4, "beat", g, pieces=P_ROCK, seed=8301),
                  rec_part("Two-Step", 64, "punk-hardcore-two-step-160", 0.4, 0.6, "half", merge(g, G(note_length=55)), pieces=P_ROCK, seed=8302),
                  rec_part("Blast Burst", 32, "metal-blast-beat-220", 0.9, 0.5, "beat", merge(g, G(note_length=25, humanize_timing_ms=2)), pieces=P_ROCK, seed=8306),
                  rec_part("Mosh", 32, "punk-hardcore-two-step-160", 1.0, 1.0, "half", merge(g, G(accent_velocity=126, beat_emphasis=8)), pieces=P_ROCK, seed=8303, ways={"crash": 0.3, "kick": 0.2}),
                  rec_part("Breakdown", 32, "metal-breakdown-chug-72", 0.5, 0.9, "none", G(humanize_velocity=5, humanize_timing_ms=3, note_length=70, flam_ms=22), pieces=P_ROCK, seed=8304, locks=[CH]),
                  rows_part("6/8 Crush", 24, six8, G(humanize_velocity=5, humanize_timing_ms=3, note_length=60, flam_ms=18)),
                  rows_part("Drum Call", 16, call, G(humanize_velocity=5, flam_ms=16, note_length=50)),
                  rec_part("Fast Part Again", 64, "punk-hardcore-fast-200", 1.0, 0.9, "bar", merge(g, G(accent_velocity=127, beat_emphasis=8)), pieces=P_ROCK, seed="8300000000000000009", wheel=0.9),
                  rows_part("Crash Out", 16, outro, G(humanize_velocity=5, humanize_timing_ms=4, note_length=90, rate="1/8"))], KITS_ALL)

def techno_song(st):
    four = list(range(0, 32, 4))
    hats = euclid(32, 13, 0)
    ghost = euclid(32, 5, 3)
    intro = [row(KICK, 32, four, vel=vel_at(four, 96, 118), acc=[0, 16], clk=four), row(CH, 32, hats, vel=vel_at(hats, 50, 84), chance={s: 90 for s in hats}),
             row(OH, 32, ghost, vel=vel_at(ghost, 60, 90), cond={s: 1 for s in ghost}), row(SHAKER, 32, euclid(32, 19, 0), vel=vel_at(euclid(32, 19, 0), 36, 66)), row(PERC, 32, euclid(32, 7, 1), vel=vel_at(euclid(32, 7, 1), 40, 70)), pat(CLAP, "................................".replace(".", ".")[:30] + "xX")]
    seven = [  # seven against four: 28 steps
        row(KICK, 28, every(4, 0, 28), vel={s: 112 for s in every(4, 0, 28)}, acc=[0], clk=every(4, 0, 28)),
        row(CLAP, 28, [4, 12, 20], vel={4: 108, 12: 108, 20: 112}, acc=[20]),
        row(CLAP_ROOM, 28, [20], vel={20: 100}),
        row(CLAP_CLICK, 28, [4, 12], vel={4: 80, 12: 80}),
        row(OH, 28, every(7, 3, 28), vel={3: 100, 10: 96, 17: 100, 24: 96}, acc=[3, 17]),
        row(CH, 28, euclid(28, 11, 2), vel=vel_at(euclid(28, 11, 2), 56, 86)),
        row(T_LM, 28, euclid(28, 3, 5), vel=vel_at(euclid(28, 3, 5), 90, 104)),
    ]
    five = [  # five against four: 20 steps, twice
        row(KICK, 40, every(4, 0, 40), vel={s: 112 for s in every(4, 0, 40)}, acc=[0, 20], clk=every(4, 0, 40)),
        row(CLAP, 40, [4, 12, 24, 32], vel={4: 106, 12: 106, 24: 106, 32: 114}, acc=[32]),
        row(CLAP_ROOM, 40, [32], vel={32: 104}),
        row(CH, 40, euclid(40, 17, 1), vel=vel_at(euclid(40, 17, 1), 52, 88)),
        row(OH, 40, every(10, 2, 40), vel={2: 98, 12: 98, 22: 98, 32: 104}),
        row(T_LM, 40, euclid(40, 7, 1), vel=vel_at(euclid(40, 7, 1), 84, 100), chance={s: 85 for s in euclid(40, 7, 1)}),
    ]
    t5, t11 = set(euclid(48, 5, 2)), set(euclid(48, 11, 7))
    toms = sorted(t5 | t11)
    ohs = euclid(48, 7, 4)
    rain = [  # three bars, three cycles that meet every bar: 48 steps; the kick waits a whole bar and then comes in with a crash
        row(KICK, 48, every(4, 16, 48), vel={s: 110 for s in every(4, 16, 48)}, acc=[16, 32], clk=every(4, 16, 48)),
        row(CH, 48, euclid(48, 17, 0), vel=vel_at(euclid(48, 17, 0), 52, 88)),
        row(OH, 48, ohs, vel=vel_at(ohs, 70, 96)),
        row(T_LM, 48, toms, vel={s: (106 if s in t5 else 84) for s in toms}, chance={s: 80 for s in t11 - t5}, ofs={s: 2 for s in t5}),
        row(CRASH, 48, [16], vel={16: 112}, acc=[16]),
        row(SUB, 48, [16, 32], vel={16: 118, 32: 112}, acc=[16]),
        row(PERC, 48, euclid(48, 9, 3), vel=vel_at(euclid(48, 9, 3), 50, 84)),
        row(SHAKER, 48, euclid(48, 23, 1), vel=vel_at(euclid(48, 23, 1), 36, 70)),
    ]
    outro = [row(KICK, 32, four, vel=vel_at(four, 118, 70), clk=four), row(CH, 32, euclid(32, 9, 2), vel=vel_at(euclid(32, 9, 2), 70, 40))]
    g = G(humanize_velocity=3, humanize_timing_ms=1, note_length=45)
    return song2("Techno · Polymeter Warehouse (132)",
                 "Around 132 bpm: intro, a rolling-clap groove, a build, seven against four, a full peak, a kickless break, five against four, a second peak, a three-bar euclid rain that waits a bar for the kick, and an outro. "
                 "Different techno grooves from bare to wall-to-wall, with the top layers drifting in uneven cycles.",
                 132, 4, "dance", "techno", [st["techno-poly-euclid-132"]],
                 [rows_part("Intro", 32, intro, g),
                  rec_part("Rolling Groove", 64, "techno-rolling-clap-130", 0.25, 0.3, "beat", merge(g, G(accent_velocity=110)), pieces=["kick", "clap", "hihat", "toms"], seed=8401),
                  rec_part("Build", 32, "techno-poly-euclid-132", 0.7, 0.65, "half", merge(g, G(beat_emphasis=4)), pieces=["kick", "clap", "hihat", "toms"], seed=8402),
                  rows_part("Seven Over Four", 28, seven, g),
                  rec_part("Peak", 64, "techno-warehouse-peak-hour", 1.0, 0.95, "bar", merge(g, G(beat_emphasis=6, accent_velocity=124)), pieces=P_CLAP, seed=8403, wheel=0.9),
                  rec_part("Kickless Break", 32, "techno-after-hours-sync", 0.15, 0.15, "none", merge(g, G(swing=54, note_length=60)), pieces=["clap", "hihat"], seed=8404, locks=[KICK]),
                  rows_part("Five Over Four", 40, five, g),
                  rec_part("Second Peak", 64, "techno-four-kick-syncopation-130", 1.0, 1.0, "bar", merge(g, G(beat_emphasis=10, accent_velocity=127, swing=52)), pieces=P_CLAP, seed=8405, wheel=1.0, ways={"kick": 0.3}),
                  rows_part("Euclid Rain", 48, rain, g),
                  rows_part("Outro", 32, outro, G(humanize_velocity=2, humanize_timing_ms=1, note_length=45, rate="1/8"))], KITS_CLAP)

def electro_song(st):
    ghost = euclid(16, 3, 2)
    boot = [row(KICK, 16, [0, 6, 10], vel={0: 116, 6: 100, 10: 104}, clk=[0]), row(CH, 16, every(2, 0, 16), vel=vel_at(every(2, 0, 16), 50, 90)), row(OH, 16, ghost, vel=vel_at(ghost, 70, 100))]
    t7 = euclid(28, 5, 3)
    seven8 = [
        row(KICK, 28, bars(14, [0, 3, 6, 10], [0, 3, 6, 8, 10, 12]), vel={0: 118, 3: 100, 6: 106, 10: 104, 14: 118, 17: 100, 20: 106, 22: 98, 24: 104, 26: 100}, acc=[0, 14]),
        row(CLAP, 28, [4, 8, 18, 22], vel={4: 108, 8: 112, 18: 108, 22: 114}, acc=[8, 22]),
        row(CH, 28, euclid(28, 13, 1), vel=vel_at(euclid(28, 13, 1), 54, 88)),
        row(OH, 28, [12, 26], vel={12: 96, 26: 100}),
        row(T_LM, 28, t7, vel=vel_at(t7, 80, 100), chance={s: 80 for s in t7}),
    ]
    nine8 = [
        row(KICK, 36, bars(18, [0, 6, 8, 12, 15], [0, 4, 8, 12, 14, 16]), vel={0: 118, 6: 100, 8: 104, 12: 108, 15: 98, 18: 118, 22: 100, 26: 104, 30: 108, 32: 98, 34: 104}, acc=[0, 18]),
        row(CLAP, 36, [4, 12, 22, 30], vel={4: 108, 12: 114, 22: 108, 30: 116}, acc=[12, 30]),
        row(CH, 36, euclid(36, 17, 0), vel=vel_at(euclid(36, 17, 0), 54, 90), ofs={s: -2 for s in euclid(36, 17, 0)}),
        row(T_LM, 36, euclid(36, 5, 2), vel=vel_at(euclid(36, 5, 2), 88, 104)),
        row(PERC, 36, euclid(36, 7, 3), vel=vel_at(euclid(36, 7, 3), 56, 90)),
        row(SHAKER, 36, euclid(36, 15, 1), vel=vel_at(euclid(36, 15, 1), 40, 70)),
    ]
    toms = [pat(KICK, "X.......X......."), pat(T_H, "x..X..........x."), pat(T_LM, "...x..X.x.X.xx.."), pat(T_HF, "X.............XF"), pat(CLAP, "....X.......X..."), pat(CRASH, "#..............."), pat(SUB, "X.......X......."), pat(SNARE_ALT, "............xxXX")]
    six8 = [row(KICK, 24, bars(12, [0, 4, 8], [0, 4, 7, 10]), vel={0: 114, 4: 96, 8: 100, 12: 114, 16: 96, 19: 90, 22: 100}, acc=[0, 12]), row(CLAP, 24, [6, 18], vel={6: 106, 18: 112}),
            row(CH, 24, every(2, 0, 24), vel=vel_at(every(2, 0, 24), 60, 88))]
    shutdown = [row(KICK, 16, [0, 8], vel={0: 100, 8: 60}), row(CH, 16, [4, 12], vel={4: 50, 12: 40}), row(SUB, 16, [0], vel={0: 90})]
    g = G(humanize_velocity=3, humanize_timing_ms=1, note_length=40)
    return song2("Electro · Broken Meters (120)",
                 "Around 120 bpm: boot, broken groove, an arcade build, a 7/8 arp groove, a 9/8 glitch, a tom-and-kick peak, a 808 break with no kick, a tom breakdown, a 6/8 cool-down and a shutdown. "
                 "Broken beats that keep losing and finding the bar, each section from a different electro style.",
                 120, 3, "game", "electro", [st["electro-broken-poly-120"]],
                 [rows_part("Boot", 16, boot, g),
                  rec_part("Broken Groove", 64, "electro-broken-poly-120", 0.3, 0.35, "beat", g, pieces=["kick", "clap", "hihat", "toms"], seed=8501),
                  rec_part("Arcade Build", 32, "electro-arcade-rise", 0.8, 0.6, "half", merge(g, G(beat_emphasis=4)), pieces=["kick", "snare", "hihat", "crash", "toms"], seed=8502),
                  rows_part("7/8 Arp Groove", 28, seven8, g),
                  rows_part("9/8 Glitch", 36, nine8, g),
                  rec_part("Tom Pulse Peak", 64, "electro-kick-tom-pulse-120", 1.0, 0.95, "bar", merge(g, G(accent_velocity=126, beat_emphasis=8)), pieces=P_CLAP, seed=8503, wheel=0.9),
                  rec_part("808 Break", 32, "electro-808", 0.15, 0.15, "none", merge(g, G(note_length=70)), pieces=["clap", "hihat"], seed=8504, locks=[KICK]),
                  rows_part("Tom Breakdown", 16, toms, merge(g, G(flam_ms=16))),
                  rows_part("6/8 Cool-down", 24, six8, G(humanize_velocity=3, humanize_timing_ms=2, note_length=60, swing=55)),
                  rows_part("Shutdown", 16, shutdown, G(humanize_velocity=2, note_length=90, rate="1/8"))], KITS_CLAP)

def funk_song(st):
    count = [row(CH, 16, [0, 4, 8, 12], vel={0: 100, 4: 84, 8: 90, 12: 84}), row(KICK, 16, [0, 10], vel={0: 112, 10: 100}), pat(CLAP, "....X.......X...")]
    tamb = [  # a tambourine-like hat in sixteenths, claps on 2 and 4, the snare on every beat, no bass drum on the first bar
        row(CH, 16, list(range(16)), vel=merge({s: 60 for s in range(16)}, {s: 96 for s in (0, 4, 8, 12)}, {s: 108 for s in (4, 12)}), ofs={s: 2 for s in range(1, 16, 2)}, chance={s: 90 for s in range(1, 16, 2)}),
        row(SNARE, 16, [0, 4, 8, 12], vel={0: 80, 4: 112, 8: 84, 12: 116}, acc=[4, 12]),
        row(CLAP, 16, [4, 12], vel={4: 100, 12: 108}, acc=[12]),
        row(KICK, 16, [0, 6, 8, 11], vel={0: 116, 6: 100, 8: 108, 11: 98}, acc=[0], clk=[0]),
        pat(PERC, "..x...x...x...x.", x=72),
        pat(SHAKER, "xxxxxxxxxxxxxxxx", x=60, X=80),
        pat(CLAP_CLICK, "....x.......x..."),
    ]
    twelve8 = [  # 12/8 at triplet eighths: 12 steps are one bar; two bars
        row(KICK, 24, bars(12, [0, 6], [0, 6, 9]), vel={0: 114, 6: 100, 12: 114, 18: 100, 21: 92}, acc=[0, 12], ofs={0: -2, 12: -2}),
        row(SNARE, 24, bars(12, [3, 9], [3, 9]), vel={3: 108, 9: 114, 15: 108, 21: 118}, acc=[9, 21], ofs={3: 4, 9: 4, 15: 4, 21: 4}),
        row(CH, 24, list(range(0, 24, 1)), vel=merge({s: 54 for s in range(24)}, {s: 86 for s in range(0, 24, 3)}), chance={s: 85 for s in range(24) if s % 3}),
        row(CLAP, 24, [3, 9, 15, 21], vel={3: 90, 9: 96, 15: 90, 21: 98}),
        row(CLAP_ROOM, 24, [9, 21], vel={9: 100, 21: 104}),
    ]
    seven = [
        row(KICK, 28, bars(14, [0, 3, 6, 10], [0, 3, 6, 8, 10, 12]), vel={0: 118, 3: 98, 6: 106, 10: 100, 14: 118, 17: 98, 20: 104, 22: 96, 24: 100, 26: 98}, acc=[0, 14]),
        row(SNARE, 28, [4, 11, 18, 25, 13, 27], vel={4: 112, 11: 116, 18: 112, 25: 118, 13: 40, 27: 44}, acc=[11, 25], chance={13: 75, 27: 70}),
        row(CH, 28, every(2, 0, 28), vel=vel_at(every(2, 0, 28), 76, 94)),
        row(CLAP, 28, [4, 18], vel={4: 100, 18: 104}),
        row(PERC, 28, euclid(28, 5, 2), vel=vel_at(euclid(28, 5, 2), 60, 86)),
    ]
    vamp = [row(KICK, 32, [0, 6, 10, 16, 22, 26], vel=vel_at([0, 6, 10, 16, 22, 26], 108, 70)), row(SNARE, 32, [8, 24], vel={8: 100, 24: 76}, ofs={8: 5, 24: 7}),
            row(CH, 32, every(4, 0, 32), vel=vel_at(every(4, 0, 32), 80, 40))]
    g = G(humanize_velocity=5, humanize_timing_ms=3)
    return song2("Funk · Motown Stomp (108)",
                 "Around 108 bpm: count-in, a swung ghost-note funk verse, a Motown verse with the kick playing the bass, a sixteenth-hat pre-chorus, a Motown chorus with the snare on every beat, a tambourine break, "
                 "a slow 12/8 dance, a 7/8 break, a full last chorus and a vamp. Funk pockets against loud Motown parts.",
                 108, 3, "party", "funk", [st["soul-motown-four-snare-112"], st["soul-motown-bass-drive-104"]],
                 [rows_part("Count-in", 16, count, merge(g, G(note_length=40))),
                  rec_part("Ghost Funk Verse", 64, "funk-swung-ghost-backbeat-103", 0.25, 0.3, "beat", merge(g, G(swing=56, note_length=45)), pieces=["kick", "snare", "hihat", "crash"], seed=8601),
                  rec_part("Motown Verse", 64, "soul-motown-bass-drive-104", 0.5, 0.5, "beat", merge(g, G(swing=54, note_length=55)), pieces=P_CLAP, seed=8602),
                  rec_part("Pre-chorus", 32, "funk-driving-sixteenth-hats-120", 0.85, 0.6, "half", merge(g, G(swing=52, beat_emphasis=5)), pieces=["kick", "snare", "hihat", "crash", "toms"], seed=8603),
                  rec_part("Motown Chorus", 64, "soul-motown-four-snare-112", 0.95, 0.95, "bar", merge(g, G(swing=54, accent_velocity=122, beat_emphasis=7, note_length=55)), pieces=P_CLAP, seed=8604, wheel=0.9, ways={"crash": 0.3}),
                  rows_part("Tambourine Break", 16, tamb, merge(g, G(swing=55, note_length=50, accent_velocity=118))),
                  rows_part("12/8 Slow Dance", 24, twelve8, G(humanize_velocity=4, humanize_timing_ms=4, note_length=70, rate="1/8T")),
                  rows_part("7/8 Break", 28, seven, merge(g, G(note_length=45))),
                  rec_part("Last Chorus", 64, "soul-motown-four-snare-112", 1.0, 1.0, "bar", merge(g, G(swing=54, accent_velocity=127, beat_emphasis=10, note_length=50)), pieces=P_CLAP, seed="8600000000000000001", wheel=1.0,
                           ways={"kick": 0.3, "crash": 0.4}),
                  rows_part("Vamp", 32, vamp, G(humanize_velocity=5, humanize_timing_ms=4, note_length=90, rate="1/8"))], KITS_CLAP)

SONG_LIST = [("rock", "odd-time-stomp", rock_song), ("punk", "skate-bridge-7-8", punk_song), ("punk", "hardcore-two-step-pit", hardcore_song), ("techno", "polymeter-warehouse", techno_song),
             ("electro", "broken-meters", electro_song), ("funk", "motown-stomp", funk_song)]

def write_songs2(styles):
    for genre, fname, fn in SONG_LIST:
        d = fn(styles)
        dump(os.path.join(SONGS, genre, fname + ".json"), d)
        print("song", genre, fname, len(d["parts"]), "parts")

if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "all"
    built = {s["id"]: s for s in (fn() for _, fn in H.STYLE_BUILDERS)}
    built.update({s["id"]: s for s in (fn() for _, fn in STYLE_LIST)})
    for s in built.values():  # the styles the songs embed carry the layers too (the same ones that are in styles/)
        if s["id"] in L.LAYERS:
            L.add_layers(s, L.LAYERS[s["id"]])
    if what in ("styles", "all"):
        write_styles2()
    if what in ("songs", "all"):
        write_songs2(built)
