# Authoring Casal style data: tags and the Character vocabulary

This page is for anyone who writes Casal styles by hand or with Pazo. A style file does not name its *Character*: the browser works it out from the style's own `tags`, so the tags you choose decide where the style is found.

## What the browser shows

- **Type** (`Chords`, `Strum`, `Arpeggio`, `Bass`, `Melody`, `Pad`) comes from the style's `kind`. *Strum* is added when the style sets a strum.
- **Genre** is the folder the style sits in.
- **Character** is a closed list of 24 labels. Two of them can also come from the pattern itself, whatever the tags say: *Sustained* (few long notes per bar) and *Triplets* (a triplet `rate`). Every other label comes from the tags.
- Your own tags stay searchable by text. They are not shown as labels.

## The rule

A style needs **at least one tag that is a word of the table below**, or a pattern that is sustained or in triplets. Without it the style has no Character label and cannot be found under Character. Prefer the words of the table over new ones, and keep to the usual limits: up to 8 lowercase `[a-z0-9-]` tags of 1..24 characters.

The test `casal_explore_character_vocabulary_is_closed_and_covers_the_factory_styles` checks this for every factory style and fails if one has no label. User styles are not checked: a style without a matching tag simply does not appear under Character.

## The vocabulary

| Character | Tags that give it |
|---|---|
| Sustained | sustain, sustained, pad, long, drone, swell, legato, pedal, texture, ring, floating, halves |
| Stabs | stabs, chops, hits, block, muted, stutter, gated, accent, m1 |
| Offbeat | offbeat, skank, bubble, one-drop, dub-chord, upstroke |
| Syncopated | syncopated, anticipation, ghost-notes, tresillo, 3-3-2, slap, tumbao, kick-gap, funky |
| Driving | driving, pulse, pump, pumping, chug, gallop, train, action, punk, acid, 303, squelch |
| Sparse | sparse, space, minimal, half-time, lazy |
| Busy | sixteenths, fast, run, shred, sweep, tremolo, rolls, rasgueado |
| Rolling | rolling, roll, ostinato, sequence, alberti, broken-chord, ascending |
| Swing | swing, shuffle, shuffle-feel, laid-back, boogie, jazzy |
| Triplets | triplets, triplet, 12-8 |
| Polyrhythm | polyrhythm, three-over-four |
| Picked | pick, picked, picking, fingerpicking, fingerstyle, finger, travis, pluck, thumb, banjo |
| Walking | walking, root-fifth, two-step, two-beat, oom-pah-pah |
| Riff | riff, hook, motif, lick, catchy, call-response |
| Repeated | repeated, hypnotic, loop, pedal |
| Octaves | octave, octaves |
| Waltz | waltz, three-four, waltz-feel |
| Soft | soft, gentle, sweet, smooth, dreamy, whistle, celtic, ballad, clean |
| Warm | warm, round, soul, neo-soul, rhodes, vinyl, dusty, campfire, acoustic |
| Bright | bright, shimmer, bells, bell, chime, high, uplifting |
| Dark | dark, minor, tension, phrygian, doom |
| Heavy | heavy, power, thrash, black-metal, palm-mute, sub, 808 |
| Epic | epic, anthem, trailer, score, emotional |
| Evolving | evolving, delay, echo, wide |

## Changing the vocabulary

The table is the single source: `characterAliases()` in `casal/src/CasalExplore.h`. To add a word to a label, add it there, run `casal_tests` and update this table. To add a label, also update the count in the test and the user guide (the *Style* browser section of `USER-GUIDE-CASAL.md`).
