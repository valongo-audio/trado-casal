#!/usr/bin/env python3
"""One-off migration of Casal's factory data to the portable form (E39, C87, docs/PLAN-SONG-PORTABLE.md §5). Not part of the plugin.

Pass 1 (styles): every style of casal/data/styles/** that names a voicing, a strum or a passing chord by id carries it written inside instead, as the object with its name
and content (the fields of casal/data/voicings|strums|passing without `id` and `rank`).
Pass 2 (songs): every song of casal/data/songs/** has the `voice` of each pattern with its blocks written inside, each track gets its `styles`, and the
`qualities` and `progressions` it uses move to the root.

Usage: casal/tools/migrate_songs_portable.py styles|songs [--check]
"""
import glob
import json
import os
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')


def load(table):
    out = {}
    for path in glob.glob(os.path.join(ROOT, 'data', table, '*', '*.json')):
        with open(path, encoding='utf-8') as f:
            d = json.load(f)
        out[d['id']] = d
    return out


def block(d):
    d = {k: v for k, v in d.items() if k not in ('id', 'rank')}
    return d


def write(path, data):
    with open(path, 'w', encoding='utf-8') as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
        f.write('\n')


def migrate_styles(check):
    voicings, strums, passing = load('voicings'), load('strums'), load('passing')
    tables = {'voicing': voicings, 'strum': strums, 'passing': passing}
    changed = 0
    for path in sorted(glob.glob(os.path.join(ROOT, 'data', 'styles', '*', '*.json'))):
        with open(path, encoding='utf-8') as f:
            style = json.load(f)
        touched = False
        for key, table in tables.items():
            value = style.get(key)
            if isinstance(value, str):
                if value == 'none':
                    del style[key]
                else:
                    style[key] = block(table[value])
                touched = True
        if touched:
            changed += 1
            if not check:
                write(path, style)
    print(f'{changed} style(s) {"would change" if check else "changed"}')


def migrate_songs(check):
    tables = {'voicing': load('voicings'), 'strum': load('strums'), 'passing': load('passing')}
    progressions = load('progressions')
    changed = 0
    for path in sorted(glob.glob(os.path.join(ROOT, 'data', 'songs', '*', '*.json'))):
        with open(path, encoding='utf-8') as f:
            song = json.load(f)
        custom = song.pop('data', {})
        lookup = {k: dict(v) for k, v in tables.items()}
        for key, table in (('voicing', 'voicings'), ('strum', 'strums'), ('passing', 'passing')):
            for entry in custom.get(table, []):
                lookup[key][entry['id']] = entry
        if any(k in custom for k in ('qualities', 'progressions', 'styles', 'strums', 'passing')):
            print(f'{path}: its data carries something else than voicings: left alone')
            continue
        for track in song['tracks']:
            for pattern in track['patterns']:
                voice = pattern.get('voice')
                if not voice:
                    continue
                for key in ('voicing', 'strum', 'passing'):
                    value = voice.get(key)
                    if isinstance(value, str):
                        if value == 'none':
                            continue
                        voice[key] = block(lookup[key][value])
        wanted = []
        for part in song.get('parts', []):
            for alt in part.get('alternatives', []):
                if alt not in wanted:
                    wanted.append(alt)
        if wanted:
            song['progressions'] = [{k: v for k, v in progressions[a].items() if k not in ('rank',)} for a in wanted]
        changed += 1
        if not check:
            write(path, song)
    print(f'{changed} song(s) {"would change" if check else "changed"}')


if __name__ == '__main__':
    what = sys.argv[1] if len(sys.argv) > 1 else ''
    check = '--check' in sys.argv
    if what == 'styles':
        migrate_styles(check)
    elif what == 'songs':
        migrate_songs(check)
    else:
        print(__doc__)
        sys.exit(2)
