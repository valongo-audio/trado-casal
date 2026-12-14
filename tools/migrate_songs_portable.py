#!/usr/bin/env python3
"""One-off migration of the factory songs to the portable format (E39, docs/PLAN-SONG-PORTABLE.md §5, D119). Not part of the plugin.

Step 1 (this script): every recipe whose style is not in the song's `styles` gets a copy of that style from styles/** (its current version, with
layers). A style the song already embeds is kept as it is (the copy that sounds today). An id that is nowhere is reported and the file is left alone.
Step 2 (this script): schema 7: a row and a lock name their instrument by role ("kick", "hat_open"...) instead of a row id (the id of a row of a new instance is
the General MIDI note of its role; 200-205 are the layers).
Step 3 (C++, trado_song_bake) rewrites each song with the steps of every part on an instance with a row per role.

Usage: tools/migrate_songs_portable.py [--check]     (--check only reports what would change)
"""
import glob
import json
import sys

check = '--check' in sys.argv
styles = {}
for path in glob.glob('styles/**/*.json', recursive=True):
    with open(path, encoding='utf-8') as f:
        d = json.load(f)
    styles[d['id']] = d

# The row id of each role in a new instance (Roles.h roleDefaults).
ROLE_OF_ID = {36: 'kick', 38: 'snare', 37: 'rim', 39: 'clap', 42: 'hat', 46: 'hat_open', 51: 'ride', 49: 'crash', 50: 'tom1', 48: 'tom2', 47: 'tom3', 45: 'tom4',
              43: 'tom5', 41: 'tom6', 200: 'kick_sub', 201: 'snare_alt', 202: 'clap_room', 203: 'clap_click', 204: 'shaker', 205: 'perc'}

changed = skipped = 0
for path in sorted(glob.glob('songs/factory/**/*.json', recursive=True)):
    with open(path, encoding='utf-8') as f:
        song = json.load(f)
    own = song.get('styles', [])
    have = {e['id'] for e in own}
    need = []
    for part in song['parts']:
        recipe = part.get('recipe')
        if recipe and recipe['style'] not in have and recipe['style'] not in need:
            need.append(recipe['style'])
    missing = [s for s in need if s not in styles]
    if missing:
        print(f'{path}: style(s) not found in styles/: {missing}: left alone')
        skipped += 1
        continue
    if need:
        song['styles'] = own + [styles[s] for s in need]
        print(f'{path}: copied {need}')
    if song.get('schema') != 7:
        bad = False
        for part in song['parts']:
            for row in part.get('rows', []):
                if 'id' in row:
                    if row['id'] not in ROLE_OF_ID:
                        print(f'{path}: row id {row["id"]} has no role: left alone')
                        bad = True
                        break
                    # the instrument goes first, as the writer writes it
                    row_items = [('instrument', ROLE_OF_ID[row.pop('id')])] + list(row.items())
                    row.clear()
                    row.update(row_items)
            if bad:
                break
            if 'locks' in part:
                part['locks'] = [ROLE_OF_ID[i] for i in part['locks']]
        if bad:
            skipped += 1
            continue
        song['schema'] = 7
    elif not need:
        continue
    changed += 1
    if not check:
        with open(path, 'w', encoding='utf-8') as f:
            json.dump(song, f, indent=2, ensure_ascii=False)
            f.write('\n')
print(f'{changed} song(s) {"would change" if check else "changed"}, {skipped} skipped')
sys.exit(1 if skipped else 0)
