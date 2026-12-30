# Casal User Guide

Casal is a polyrhythmic chord, arpeggio and bass sequencer for macOS, Windows and Linux. It sends MIDI notes and CC to the instrument plug-in you load after it (a synth, sampler, piano or pad: any VST3 instrument, or any Audio Unit on macOS), which provides the sound. The VST3 passes incoming audio through unchanged. On macOS Casal also comes as an Audio Unit that runs as a MIDI FX plug-in in Logic Pro and UA LUNA.

## First sound

You need a DAW on macOS, Windows or Linux, Casal (VST3, or AU MIDI FX on macOS) and a MIDI instrument such as a piano or synth.

1. Route Casal to the instrument using [DAW setup](#macos-and-daw-setup), turn **Sync** on and start the DAW transport.
2. Choose a key and a progression in **Chords**. In **Voice**, try **Chords**, then **Arpeggio**; edit **Gate** and **Pitch A** to shape the phrase.
3. Try a style and the XY pad to vary the part. Save a `.casalsong` or export MIDI to your DAW.

For chords and bass together, use a separate Casal instance and instrument for each line. If you hear nothing, check routing, instrument and transport. See [Getting started](#getting-started) for a guided example.

- [How Casal works](#how-casal-works)
- [Set up Casal in your DAW](#macos-and-daw-setup)
- [Getting started (first part & 10-minute tour)](#getting-started)
- [Interface tour](#interface)
- [Key and scale](#key-and-scale)
- [Chords](#chords)
- [Voice: chords, arpeggio or notes](#voice)
- [Lanes: melody, rhythm and expression](#lanes)
- [Generate, styles and Reroll](#generate)
- [Parts, songs and tracks](#songs-and-parts)
- [Files, MIDI export and your own data](#files-and-midi)
- [MIDI input, sync and automation](#sync-midi-input-and-automation)
- [Settings and instrument profiles](#settings-and-instrument-profiles)
- [Recipes](#recipes)
- [Create with Pazo: songs and presets](#pazo)
- [Troubleshooting](#troubleshooting) and [Keyboard shortcuts](#keyboard-shortcuts)

## How Casal works

**One sentence:** a Casal instance holds up to 32 **parts**; each part is a stack of **lanes** (rows of steps) plus a **chord row**, and every sounding step fires **MIDI notes** to the instrument after it.

Casal makes no sound of its own — it is the hands, and your instrument plug-in is the voice. It plays **one line at a time**: a single note, or a whole chord per step. For chords, bass and melody together, load one Casal per line; a song file keeps them on the same chords (see [Parts, songs and tracks](#songs-and-parts)).

### Core terms

| Term | What it means in Casal |
| --- | --- |
| **Lane** | One row of steps (Gate, Pitch A, Chance…). Every lane has **its own length** (1–32 steps), so lanes drift against each other and a short loop can take many bars to repeat: that is the polyrhythm. |
| **Step** | One cell in a lane. At the default `1/16` Rate a step is a sixteenth note. |
| **Gate** | The lane that decides whether a step sounds or rests. |
| **Pitch A / Pitch B** | Two melodies. Each sounding step plays one of them; **Prob A/B** sets how often B is picked. |
| **Degree** | Casal stores **scale degrees**, not fixed notes: `0` is the tonic, `1` the next note of the scale, and so on. Change the scale and the line follows. |
| **Key** | The tonic and scale of a part (for example C natural minor). |
| **Chord row** | The harmony: a row of chord blocks, each with its own length. Up to 64 chords per part. |
| **Voice (Play as)** | How a part plays: **Chords** (the whole chord), **Arpeggio** (one note per step, taken from the chord that is sounding) or **Notes** (one note per step from the scale, ignoring the chords). |
| **Voicing / Strum** | How a chord is spread across octaves, and how its notes are staggered in milliseconds (a guitar strum, a harp, a piano roll). |
| **Style & Recipe** | A **style** is a ready-made pattern (an arpeggio, a bass line, offbeat stabs). A **recipe** stores the style, seed and XY-pad position that wrote a part. |
| **Song (`.casalsong`)** | Casal's portable file: up to 32 parts, each with chords and key, plus up to 16 **tracks** (what each instance plays: Chords, Bass, Lead…). |
| **Instance** | One Casal loaded on one DAW track. One instance plays one track of the song. |

<span id="macos-and-daw-setup"></span>

## Installation and DAW setup

Casal comes in the same installer as Trado, one per system, from the [releases page](https://github.com/valongo-audio/trado-casal/releases). Install it, then restart your DAW and rescan plug-ins. The [README](https://github.com/valongo-audio/trado-casal#how-to-get-started) has the steps, the checksum check, the warning Windows shows for the unsigned setup and how to uninstall.

| System | Installer | Formats | Plug-in folder |
| --- | --- | --- | --- |
| macOS 10.15+ (Universal `arm64` + `x86_64`) | `.pkg`, signed and notarized | VST3 and AU MIDI FX | `/Library/Audio/Plug-Ins/VST3` and `/Library/Audio/Plug-Ins/Components` |
| Windows, 64-bit | `.exe`, unsigned | VST3 | `C:\Program Files\Common Files\VST3` |
| Linux x86_64 (glibc 2.35+) | `.tar.gz` with `install-linux.sh`, unsigned | VST3 | `~/.vst3` |

For a manual build from source, copy the bundles into your user plug-in folders.

> **Windows and Linux:** press `Ctrl` wherever this guide and the plug-in's tooltips say `Cmd`.

Casal routes exactly like Trado: it must sit **before** your instrument so its MIDI reaches it. Where Trado drives a drum instrument, Casal drives any melodic instrument plug-in: a synth, sampler, piano or pad, yours to choose.

The AU MIDI FX route of Logic Pro and UA LUNA is macOS only. The VST3 steps of the other DAWs are the same on every system where the DAW runs.

### Logic Pro

1. Load an instrument plug-in on a **Software Instrument** track.
2. On the same channel strip, open the **MIDI FX** slot above the instrument and choose **Audio Units → Valongo Audio → Casal MIDI**.
3. If Logic misses the AU, open **Plug-in Manager → Reset & Rescan Selection** for **Casal MIDI**.

### UA LUNA

1. Create an **Instrument** track and load your instrument.
2. Open the **MIDI FX** slot above the instrument and choose **Casal MIDI**.

### Bitwig Studio

1. Add **Casal** (VST3) as the first device on an instrument track.
2. Load your instrument (Bitwig's own instruments, Vital, Surge XT, Kontakt, Omnisphere… whatever you play) immediately after Casal on the same track.

### REAPER

1. Create a track and open its **FX** chain.
2. Add **Casal** (VST3) first, then load your instrument right below it in the same FX chain.

### MorningDAW

1. Create an instrument track and load your instrument.
2. Add **Casal** (VST3) right before the instrument on the same track.

### Cubase

1. Create an **Instrument** track and load your instrument.
2. Add **Casal** (VST3) to the track's **Inserts**.
3. In the Inspector's **Input Routing**, select **Casal** and enable **Monitor**.

### Fender Studio Pro 8

1. Add **Casal** (VST3) to the **Inserts** of an audio track.
2. On a separate instrument track, load your instrument, set its MIDI input to **Casal / MIDI out 1**, and enable input monitoring.
3. Start the transport when checking MIDI routing — Studio Pro only processes FX inserts while the transport runs.

### Ableton Live 12

1. Add **Casal** (VST3) to one MIDI track and load your instrument on a second MIDI track.
2. On the instrument track, choose the Casal track in the upper **MIDI From** chooser and **Casal** in the lower chooser.
3. Set **Monitor** to **In** on the instrument track.

Once routed, turn **Sync** on in Casal, start your DAW transport and you should hear the demo part. If the notes sound wrong or the glide is off, open the gear icon: if you use Vital, Surge XT or an Arturia instrument, pick it under **Settings → Synth profile**; with any other instrument, leave *Generic* and set **Slide mode** and **Pitch bend range** to what your instrument expects.

> **Tip:** Want Casal to come in only for the chorus? Automate **Sync** in your DAW: off in the verse, on in the chorus. With Sync off, Casal stays silent and only lets the MIDI already on the track through.

## Getting started

### Your first part in five minutes

![Casal Compose view with a chord progression, style, XY pad and Voice controls](img/casal-compose.png)

1. **Route Casal** in front of your instrument (see above) and press play.
2. In the **Key** bar, pick a key, for example **C · Natural minor**.
3. In the **Chords** bar, click the progression button and pick one with **Apply** (try *i–bVI–bIII–bVII*). The chord row fills with blocks: a Roman numeral on top, the real chord underneath.
4. In **Voice**, choose **Play as → Chords**, **Spread → Open** and switch **Smooth** on. Each chord now plays whole and glides to the next.
5. Switch to **Arpeggio** instead: the same chords are now broken into one note per step.
6. Click steps in the **Gate** lane to make a rhythm, and drag **Pitch A** bars to change which chord note each step plays.
7. No sound? Check [Troubleshooting](#troubleshooting).

### Guided tour: ten minutes with a factory song

This walkthrough loads a factory song so you hear parts, chords and tracks working together. You need two instrument tracks: a piano or pad, and a bass.

1. **Load a song.** On the first track, with Casal in front of the piano, click **Presets** (title bar). Search for **Sunny verse**, select it and press **Use**. It is in G Major, has five parts (*Intro, Verse, Chorus, Bridge, Last chorus*) and three tracks (*Chords*, *Bass* and *Guitar*). Press play: the *Chords* track sounds.
2. **Read the chords.** The *Intro* row shows `I V vi IV` with `G D Em C` underneath. The numeral is the chord's **degree** in the scale; the letters are what actually sounds. Writing progressions in numerals is why they follow your key (see [Music theory](#music-theory-in-two-minutes)).
3. **Change part.** Click **Chorus** in the song bar. Chords become `IV I V vi` and the figure changes: every part keeps its own chords and its own way of playing.
4. **Add the bass.** On the bass track, load a second Casal. With **Link** lit (the default) it joins the song that is playing and takes the first free track, **Bass**. Both instances now play together on the same chords. (With Link off: save the song from the first instance with **File → Save as…**, import it in the second with **File → Open…** and choose **Bass** in the track selector.)
5. **Hear what Play as does.** On the piano track, try the three options over the `Em` chord with Pitch A = 0, 1, 2, 3:

   | Play as | What you hear |
   | --- | --- |
   | **Chords** | The whole chord every step. The Pitch A number picks the **inversion**: 0 = E-G-B, 1 = G-B-E, 2 = B-E-G. |
   | **Arpeggio** | One chord note per step: E, G, B, then E an octave up. When the chord changes to C, the same cells play C, E, G, C. |
   | **Notes** | One note per step from the G major scale: G, A, B, C. They **don't change with the chord**. |

6. **Make it yours.** In the *Chorus*, click the `vi` block and choose `ii`: the chorus becomes C G D Am. Or drag the XY pad in **Generate**: right adds more notes, up adds intensity. **Undo** reverts anything.
7. **Save.** **File → Save** writes your changes. Songs saved in your songs folder (**File → Open folder → Songs**) show up under **Yours** in Presets.

## Interface

From top to bottom:

| Area | What it is |
| --- | --- |
| **≡ and CASAL** | The **File** menu and the name. |
| **Presets ◀ ▶** | The loaded song (or *Presets*), with arrows to step through songs; a click opens the song browser. |
| **Compose \| Lanes** | **Compose** is a two-column workspace with Voice, Clock, a big XY pad and a preview. **Lanes** shows the full stack of polyrhythmic lanes. A new instance opens in **Compose**, then in whichever view you chose last. |
| **↶ ↷** | Undo and redo for the part you are viewing. |
| **.mid** | The handle that brings the part into your DAW as a MIDI clip: click to export, drag to drop it on a track. |
| **Link · N** | When lit, instances share the song, part and chords (see [Link](#link-keep-several-instances-together)). |
| **Host \| Free** | Follow the DAW loop (*Host*) or run on Casal's own counter (*Free*). |
| **Sync** | Casal plays when the host plays. Next to it you see the host tempo. |
| **Gear** | Opens **Settings**. |
| **Song bar** | One block per part, in order, with bars and chords; **+ Part** adds one, **⤢** opens the expanded song view. |
| **Key** | Tonic and scale in one selector, a clickable mini keyboard, the chord **Palette**, **MIDI Bind** and **cycle N bars**. |
| **Chords** | The progression browser, *In key \| Same shape*, *Default length*, **Rotate** and **Save prog…**. |
| **Chord row** | Your harmony, with **Capture**. |
| **Voice** | *Play as*, *Spread*, *Strum*, *Passing chord*, *Range*, *Octave* and *Smooth*. |
| **Lanes** | Gate, Pitch A, Prob A/B, Pitch B, plus the optional lanes you switch on. |
| **Clock & Generate** | Rate, swing, velocity, humanize, the XY pad, the style button and Reroll. |

You can resize the window by dragging its bottom-right corner. Casal remembers the size.

### Selectors and their browser

Any control with a list of five or more choices is a **selector**: the current name between **◀ ▶**, plus a magnifier.

- **◀ ▶** step through options without opening anything. Each press is one undoable edit.
- **Click the name** to open the browser: type to filter (in *Key*, "c dor" finds C Dorian), use the groups on the left, and star your favourites.
- **Apply**, double-click or `Enter` writes the choice. `Esc` or **Cancel** changes nothing.
- On the right you see **the part now** and **the part with this one**: a silent preview of what the part would look like with the highlighted option, before you commit.

> **Tip:** Press play and use ◀ ▶ on *Style*, *Progression* or *Strum* to audition options one after another. Undo takes you back.

## Key and scale

The **Key** selector holds tonic and scale in one place (`C · Natural minor`). ◀ ▶ walk through all 408 combinations. The 34 scales are major, natural minor, harmonic minor, melodic minor, Dorian, Phrygian, Lydian, Mixolydian, Locrian, major pentatonic, minor pentatonic, blues, whole tone, chromatic, harmonic major, double harmonic major, Hungarian minor, Neapolitan minor, Neapolitan major, Phrygian dominant, Dorian ♭2, Dorian ♯4, Lydian augmented, Lydian dominant, Mixolydian ♭6, Locrian ♯2, altered, whole-half diminished, half-whole diminished, augmented, major blues, Hirajoshi, In-sen and Iwato. The mini keyboard lights up the notes of the scale.

Because Casal stores degrees, **changing the key moves your melody and chords with it**. A line written as `0-2-4-7` plays C-E-G-C in C major, C-E♭-G-C in C minor and D-F♯-A-D in D major.

- **Key belongs to the song.** A part can have its own key: that is a **modulation**, for example the last chorus a whole step up, and it applies to every track.
- **File → Transpose song…** moves the key of all 32 parts at once (a singer asks for it a tone lower).
- Generate and Randomize never touch your key or your chords. You decide those.

> **Tip:** For a lead that can't go wrong, choose **Minor pentatonic**, set Pitch A to **Scale** and draw whatever you like.

## Chords

![Six chords with Play as Chords, Drop 2 voicing, a slow strum and a secondary-dominant passing chord](img/casal-chords.png)

The **Chord** row sits above Gate. Each block is one chord: its Roman numeral on top (lower-case when the third is minor) and the chord as it sounds underneath. Blocks are as wide as they last, and the playing chord has a white outline.

**Click a block** for its menu: pick another **degree**, a **Quality** (maj7, m7, sus2, power, add9…), **Borrowed / Secondary** chords (`bVII`, `iv`, `V7/x`, tritone substitutions), **Length**, **Suggest** (substitutions) and **Block** actions (insert, duplicate, move, delete). **Drag the right edge** of a block to change how long it lasts (hold `Shift` to snap to multiples of four steps); double-click the edge to go back to the default.

### Progression browser

![The progression browser with a progression selected and its chords shown in the part's key](img/casal-progressions.png)

Click the progression button in the **Chords** bar. There are 105 factory progressions, with the well-known songs that use them. Filter by category and tags, tick **Fits the key** to hide anything that doesn't fit your scale, and `Apply` to write it. Choosing a progression rewrites the chord row but never your key. Chords marked with an asterisk are deliberately borrowed from another key: that's colour, not a mistake.

### In key vs Same shape

- **In key** gives a *song* sound: each chord is the natural one for its degree (some major, some minor).
- **Same shape** gives a *texture*: every chord has the same type and only the root moves. Pick the shape beside it (*Minor seventh*, *Power*, *Suspended 2nd*…).

| In C minor with i, iv, VI, v | Result |
| --- | --- |
| **In key** | Cm, Fm, A♭, Gm |
| **Same shape → Minor seventh** | Cm7, Fm7, A♭m7, Gm7 — dub techno and deep house |
| **Same shape → Major seventh** | Cmaj7, Fmaj7, A♭maj7, Gmaj7 — soft lo-fi |
| **Same shape → Power** | C5, F5, A♭5, G5 — rock and metal riffs |

> **Tip:** Load a progression in *In key*, press play, then switch to *Same shape → Minor seventh* without stopping. Same progression, new genre. If you don't like it, Undo.

Blocks keep their own quality if you gave them one. To make a block follow the mode again, set **Quality → Follow the mode**.

### Default length

**Default length** (1–64 steps; at 1/16 a bar is 16 steps) is the length for blocks left on *Default*. A block with its own **Length** ignores the selector, so judge by the block's width, or open the **Cycle** window.

### Capture: write chords by playing them

Press **Capture** (left of the chord row), play a chord on your MIDI keyboard and release it completely: it becomes the next block. Play the next one, and press Capture again to finish (it stops at 64).

- Set the **key** and **Default length** first: Capture writes scale degrees.
- It recognises any quality in the chord table, in any inversion.
- It skips single notes, unnamed note clusters and chords whose root isn't in the scale. Switch the scale to **Chromatic** to capture anything.
- While Capture is on, set the MIDI input to *Input off* in Settings so the notes aren't also used to transpose.

While you hold two or more notes, the chord row header **names what you play** (`♪ Dm7/F`): a handy chord detector.

### Palette and MIDI Bind

**Palette ▾** in the Key bar opens touch pads of chords: *In key*, *Color*, *Borrowed* and *Next*. **MIDI Bind** lets the white keys from C2 up trigger those pads with one finger. In stop they audition the chord; while playing they steer the harmony live; with Capture on they record the chords.

### Passing chords

**Passing chord** (Voice strip) plays, in the last steps of each chord, a chord built from the next one to push toward it. From C to F:

| Option | Plays before F |
| --- | --- |
| Diatonic from above / below | G / Em |
| Chromatic from above / below | F♯ / E |
| Secondary dominant | C7 |
| Tritone substitution | G♭7 |
| Dominant pickup (sometimes) | C7 in the last two steps, half of the time |

> **Tip:** *Secondary dominant* gives the strongest "resolving" feel; *Chromatic from below* adds a jazz slide; *Dominant pickup* keeps it from sounding the same every bar.

## Voice

The **Voice** strip sits between the chord row and Gate.

| Control | What it does |
| --- | --- |
| **Play as** | **Chords** plays the whole chord (up to 8 notes). **Arpeggio** plays one note per step and **follows the chords**. **Notes** plays one note per step from the scale and **ignores the chords**. |
| **Spread** | How the chord is spread: Closed, Triad, Drop 2, Drop 2 and 4, Drop 3, Open, Spread, Bass and triad, Root and fifth, Shell, Guitar barre. |
| **Range** | The band of keys where the part plays (default C2–C4). Drag an end or the middle. Narrow ranges give compact chords. |
| **Octave** | Shift this instance up or down by octaves after Range, from −2 to +2 octaves. |
| **Smooth** | Each chord takes the inversion closest to the previous one, like a pianist would. |
| **Strum** | Staggers the notes: guitar down/up/alternate, piano roll, harp, human, lo-fi lazy, crescendo, pad bloom… 34 options. |
| **Passing chord** | See above. |

Casal greys out controls that don't apply in the current mode: *Spread*, *Smooth* and *Strum* are for whole chords; *Range* and *Octave* work in all three modes.

| Spread | Over C (C E G) | When to use it |
| --- | --- | --- |
| **Triad** | C E G | Plain pop and folk |
| **Drop 2** | E C E C | Jazz piano and guitar, open without losing body |
| **Open** | C G E C | Pads and strings |
| **Root and fifth** | C G | Hollow power chords, ambiguous pads |
| **Shell** | C B (over Cmaj7) | Leave room for the soloist |

> **Tips**
> - Use **Smooth** for pop, ballads and pads. Turn it off for dance stabs and guitar riffs that should always have the same shape.
> - For a guitar, use *Guitar down-stroke* or *Alternate*; for a piano, *Piano roll* or *Human, tight*; for a pad, *Harp slow*, *Pad bloom* or *Crescendo*.
> - Short strums (*Rake*, *Fast*) suit fast rhythms; *Slow* and *Ballad* suit one chord per bar. A strum never outlasts its note.
> - Casal doesn't hear the chord row unless something reads it: with **Notes** and both pitch lanes on **Scale**, changing chords changes nothing. Casal tells you ("not heard") and one click on the warning makes Pitch A follow the chords.

**Octave** adjusts the host’s *Transpose* parameter for this instance, independent of the Octave lane and Voice lock. It stays when you load another song and is saved with the DAW project; exported MIDI includes it. If host automation sets an intermediate semitone value, the display shows the octave and remaining semitones (for example, `+1 oct +3 st`); each button changes the value by 12 without losing those semitones. A button is unavailable when its next step would exceed −24 or +24 semitones.

### Lock the voice across the song

Each part has its own Voice settings. The **lock** beside *Voice* has three states: **open** (voice changes per part), **locked in the song** (all 32 parts use the voice you were viewing) and **pinned** (also survives loading another song). Use it when a track should sound the same in every part.

## Lanes

![The Lanes view with the chord row, the Voice strip and every optional lane switched on](img/casal-lanes.png)

Each lane has its **length** on the right (with − and +), a **dice** that randomises only that lane, a **⋯ menu** and a **reset**. **Click or drag** on steps to edit. **Right-click** or `Alt`-click a cell to **lock** it (an amber dot): locked cells survive dice, reset and Generate.

### The four fixed lanes

| Lane | What it does |
| --- | --- |
| **Gate** | Each step sounds (filled) or rests (empty). |
| **Pitch A** | Melody A, in degrees. |
| **Prob A/B** | The chance that a step plays B instead of A. |
| **Pitch B** | Melody B, with its own length. |

Pitch A and B each have a **Scale \| Chord** switch. The numbers you drew don't change: their meaning does. In **Scale**, a number is a scale degree and ignores the chords. In **Chord**, a number is a note of whichever chord is sounding (0 = root, 1 = next chord note…), so the line **never clashes with the harmony**. A small line under the lane name says "ignores chords" or "follows chords", and letters above the bars show the notes.

Pitch A = 0, 1, 2, 3, 4 in C major:

| Chord | Scale | Chord |
| --- | --- | --- |
| **C** | C D E F G | C E G C E |
| **Am** | C D E F G | A C E A C |
| **G7** | C D E F G | G B D F G |

> **Tips**
> - A bass or arpeggio that follows the chords: use **Chord**. An independent lead over a scale: use **Scale**.
> - **Chord on A, Scale on B** makes Prob A/B a tension knob: at 0 % only chord notes sound, at 40 % you get the occasional passing note.
> - **Lock the notes you like, hit the dice**: only the rest changes.
> - A Pitch B of 12 steps against a Pitch A of 16 takes 48 steps to repeat.

### The ⋯ menu: direction, rotation and speed

Each lane can play **Forward**, **Reverse**, **Ping-pong** or **Random** (repeatable: the same bar always sounds the same) and can be **rotated** by up to ±24 steps. Lanes that modulate (Pitch A and B, Prob A/B, Octave, Transpose, Velocity, Offset and CC) also have **Speed**, from *Divided by 4* to *Times 4*. An amber dot warns that a lane isn't running normally; **Back to normal** resets it.

> **Tip:** Set Pitch A to **Reverse** against a normal Gate for a retrograde melody you never had to write.

### Optional lanes (LANES row)

Switch on the lanes you need. A lane that is off plays its neutral value and keeps what you wrote.

| Lane | Per step | Neutral |
| --- | --- | --- |
| **Hold** | Tie the note into the next step | off |
| **Slide** | Tie and glide to the next pitch (a 303-style slide) | off |
| **Length** | 5–100 % of the step | 80 % |
| **Ratchet** | 1–8 repeats inside the step | 1 |
| **Chance** | 0–100 % probability the step plays | 100 % |
| **Octave** | −2 to +2 octaves | 0 |
| **Transpose** | −24 to +24 semitones | 0 |
| **Velocity** | 1–127 | the Clock velocity |
| **Offset** | −63 to +63 ms | 0 |
| **Pitch bend** | A free bend per step | centre |
| **CC 1–3** | A controller value 0–127 | Off |

- **Slide** glides with a pitch-bend sweep over the second half of the step (mono voice, one note per step). Set your instrument's bend range in **Settings → Pitch bend range** (`±12` for an octave), or switch **Slide mode** to **Portamento** so Casal turns on the instrument's own portamento.
- **CC lanes** start at **Off** and send nothing until you choose a controller number, so switching one on never silences your instrument by accident. Draw the values first, pick the number after.
- **Offset** nudges whole steps, including ratchets and strummed notes, and never lets two hits cross.

### Clock

| Control | What it does |
| --- | --- |
| **Step length** | 1/4, 1/8, 1/16 (default), 1/32, 1/8T and 1/16T. |
| **Swing** | 50 % (straight) to 75 %. |
| **Velocity** | Note strength while the Velocity lane is off. |
| **Humanize · Time** | Late-only random timing, 0–20 ms, identical on every pass. |
| **Humanize · Velocity** | ±0 to ±30, also repeatable. |

> **Tips**
> - Swing of 56–62 % is a soft hip-hop or funk sway; 66 % approaches a shuffle.
> - 3–6 ms of time and ±5 of velocity humanize remove the stiffness of exact steps.
> - Move a bass from 1/16 to 1/8 for a heavy half-time feel, or an arpeggio to 1/16T for triplets.

### Cycle: when everything lines up again

Because every lane has its own length, **cycle N bars** (Key bar) tells you when all visible lanes and the chord row start together again. Click it to open the **Cycle** window with each lane's length. If the DAW loop is not a multiple of the chord cycle, a warning appears; click it to switch to **Free** mode, where Casal keeps its own counter and the progression plays in full.

> **Tip:** Want a pattern that takes seven bars to repeat? A 16-step Gate against a 7-step Pitch A repeats after 112 steps.

## Generate

The **Generate** panel writes a part's pattern and voice from a **style**.

- **XY pad.** **X** runs Simple → Complex (more notes sound to the right). **Y** runs Soft → Hard (notes get stronger and more neighbour notes, B melody and passing chords appear toward the top). Releasing the pad writes the part.
- **Style** button and **◀ ▶** (or `Cmd+←` / `Cmd+→`): the browser holds **142 factory styles in 17 genres**, including *Acid bassline*, *Walking bass*, *House offbeat chords* and *Travis picking*. Filter with the quick **Type** and **Character** chips, or open **Explore filters** to search their full lists and **Genre** while the results remain visible. The button counts active Explore filters. **+N more** opens the same panel. Choices in one group are alternatives; choices in different groups combine. The original tags and additional filters remain in the left sidebar, and the main search also finds type and character. Click a row to hear it instantly; **Done** keeps it and the whole visit is one undo, **Cancel** puts everything back.
- **Reroll** writes another variation of the same style with a new seed.
- **The recipe of this part** (beside the pad) tells you which pattern, intensity and passing chord the recipe wrote.
- **File → Randomize all lanes** fills every visible lane with musical rules (strong beats on chord notes, accents on strong steps, ties stay a single note). It never touches key, chords or locked cells.

Everything is deterministic: the same seed and pad position always give the same part.

> **Tips**
> - A new part in one minute: choose *Pop arpeggios*, push the pad right and up, **Reroll** until you like a variant. All of it is one undo.
> - Hand-edit after Generate: the recipe stays, and moving the pad again rewrites everything except your locks.
> - Save a part you love with **Save as style…**, and a chord row with **Save prog…**, to find them again in the browsers under **Yours**.

### Arpeggio styles

An arpeggio style plays one chord note per step (**Voice → Play as → Arpeggio**), so the same figure follows every chord of the row. In the style browser, filter **Type → Arpeggio** to hear them back to back. Casal ships 36, among them: piano (*Alberti piano*), hip-hop and R&B (*Hip-hop piano loop*, *Trap triplet bells*, *R&B triplet keys*), guitar picking (*Travis picking*, *Banjo roll*, *Fingerstyle arpeggio*, *Folk waltz picking*, *Latin pop guitar*), rock and metal (*Dotted-eighth arpeggio*, *Clean sixteenths*, *Metal sweep arpeggio*), electronic (*Trance pluck arpeggio*, *Rolling trance arpeggio*, *Octave arpeggio*, *Techno pulse arpeggio*), cinematic (*Cinematic ostinato*, *Cinematic tremolo*) and polyrhythmic ones, whose figure slides against the bar (*Three over four arpeggio*, *Berlin school sequence*, *Minimal phase arpeggio*).

## Songs and parts

### Parts

The **song bar** shows one block per part. **Click** to choose a part, **double-click** to rename it, **drag** to reorder, and **right-click** for *Duplicate*, *Repeat ▸*, *Move*, *Clear* and *Delete*. `Cmd+↑` / `Cmd+↓` step through parts. **+ Part** adds *Empty part*, *Variation of…* (same chords, new rhythm), *Breakdown of…* (fewer notes, lower), *Bridge* (rotated chords) or *Copy of…*.

Every part keeps its own lanes, key, rate, swing, chords, voice, seed and recipe.

By default (**Loop**) the chosen part repeats. Set **Settings → SONG → Song** and Casal moves to the next part at the end of each one, using the bar count of its chord row (*Repeat ▸* sets how many times a part's cycle plays).

When you switch part during playback, the new part enters on the next bar line: the block shows a dashed border and `next` until then.

**Switching parts by notes:** 32 consecutive MIDI notes, by default C-2 to G0, choose parts 1–32 (see [Settings](#settings-and-instrument-profiles)).

> **Tip:** Build a song by parts: *Intro* (chords only), *Verse* (add the melody), *Chorus* (a higher-energy style). Switch with `Cmd+↑ ↓` or from a keyboard and Casal follows the structure.

### Songs and tracks

A **song** (`.casalsong`) has up to 32 parts shared by all tracks and up to 16 **tracks**. A track is what one instance plays (*Chords*, *Bass*, *Lead*…), with one pattern per part. **Chords belong to the part, not to the track**: every track plays the same chords, so changing a chord in one instance changes it for all (with Link right away; without it, after saving and reloading). A track with **Own harmony** (File menu) keeps its own chords instead, useful for a bridge.

**Presets** opens the song browser with **43 factory songs** in 17 genres (*Sunny verse*, *Back porch blues*, *Rainy window*, *Calle de noche*, *Chug machine*…). They are structures, not finished melodies: named parts, chords from a factory progression, alternative progressions that fit the key and a track per role.

![The Presets window with factory songs and details of one song](img/casal-presets.png)

Search by name, genre, use or style, tick **Favorites** to see only the songs you starred, and filter by **Use** (live, dance, background…) and **Tempo**. **Explore filters** adds **Genre** and **Energy**, and **Clear all** empties the search and every filter. Choices in one group are alternatives; different groups combine. **Use** gives this instance one track of the song (the one named like the track it already played), and the other tracks wait in the track menu for other instances. The BPM is information only: Casal follows your host tempo.

### New song

**File → New song** creates a complete song in one sheet: **key and style** (tonic, scale, genre and energy), **structure** (*Verse / Chorus*, *Loop A / B*, *Build and drop*, *One part*, or *Start from a factory song…*) and **band** (a track per player). Tick **Also make the drum song in Trado (same parts)** to write a matching `.tradosong` with the same parts, order and bar counts.

### Sharing a song between instances

1. Load one Casal per line (chords, bass, lead) on different DAW tracks.
2. In the first, choose a song and **File → Save as…**.
3. In the others, **File → Open…** (or drop the file onto the window) and choose another **track** in the selector.

Each instance plays its track and all of them share parts and chords. When another instance saves the song, a **Reload** button appears beside the track label.

| File | What it does |
| --- | --- |
| **Save** | Writes to the song's file: it re-reads it, rewrites **only this instance's track** plus the chords, names and keys you changed, and saves. The last one to save wins. Without a file (a new, factory or Pazo song) it is **Save as…**. |
| **Save as…** | Writes the song to another file, which becomes the current one. If that file is a song with other tracks, it asks whether to replace it or add this track to it. |
| **Own harmony** | This track uses its own chords. |
| **Transpose song…** | Moves the key of all parts. |
| **Song info…** | Name, description, genre, use, energy, tempo and tags, so you can find the song later in Presets. |
| **Import song from clipboard** | Imports a song written as JSON in your clipboard. |

An asterisk `*` next to the song name means unsaved changes. Before replacing edited work, choose **Save, then load**, **Discard changes**, or **Cancel**. A song without a file (new, factory or from Pazo) is saved through **Save as…**; cancelling or failing to save keeps the current work. Switching track keeps your edits in a working copy until you save.

### Link: keep several instances together

With **Link** lit (the default) the Casal instances in your session follow each other:

- Loading a song in one loads it in the others, each picking its own track.
- Changing part in one changes it in all, on the next bar line while playing.
- Part names, keys, chord rows (progression, each chord and its length, *In key* / *Same shape*, *Default length*) travel live. Lanes, styles, voice and clock stay per track.
- A new Casal dropped on a track joins the song played by the most live Casal instances, taking the first track nobody plays and the part selected by most of those instances.

Turn Link off on an instance to let it go its own way. With Trado, **Link** also keeps parts in step: selecting a part in Casal moves Trado and the other linked Casal instances to that part, even when their songs differ. Select part 1 to return to the first section without opening Trado. While playing, the change takes effect at the shared bar line; stopped, it is immediate. An instance without that part stays where it is. Trado can also lead Casal (switch off **Follow Trado** in Settings to opt out of Trado’s changes).

## Files and MIDI

### The ≡ File menu

**New song**, **Open…**, **Save**, **Save as…**, **Song info…**, **Import .mid…**, **Detect chords from .mid…**, **Save chord lane as progression…**, **Save part as style…**, **Randomize all lanes**, **Open folder** shortcuts (songs and user data), **Settings…**.

### Export and drag as MIDI

The **.mid** handle exports the current part. Click for the export dialog or **drag it onto a DAW track** to drop the clip. Exports play the real engine from bar one, with transpose (including the one you set from the keyboard), offsets and pitch bends. Songs export as a multi-track MIDI file.

### Import a MIDI file

**File → Import .mid…** turns a MIDI clip into Gate, Pitch A, Length and Velocity in the scale of the part, with a report of anything that didn't fit. **Detect chords from .mid…** reads the key and chords of a file and writes the chord row.

> **Tip:** Drag a chord clip from your DAW, detect the chords, then press the dice on Pitch A and play with arpeggio styles over it.

### Your own data

Progressions, styles, voicings, strums, passing chords and instrument profiles are plain JSON files. **File → Open folder → User data** opens `Valongo Audio/Casal/` in your user data folder (macOS `~/Library/Application Support`, Windows `%APPDATA%`, Linux `~/.local/share`); drop yours into `Styles/`, `Progressions/`, `Voicings/`, `Strums/`, `Passing/`, `Qualities/` or `Synths/`. Sub-folders become categories (`Styles/techno/`), except in `Synths/`. New styles and progressions appear the next time you open their browser, also in instances already open; the other files are read by new instances. A style or progression the instance already has keeps its version, so your project does not change. The factory styles are built into Casal; the installer also leaves a read-only copy in `/Library/Application Support/Valongo Audio/Casal/Styles/` to look at or copy from. If a file is rejected, **File → User data: N file(s) discarded…** tells you which one and why.

## Sync, MIDI input and automation

### Sync and Host | Free

With **Sync** lit, Casal plays when the host plays. **Host** (default) follows the DAW position and loop. **Free** uses Casal's own counter, which starts at chord 1 on Play and keeps going when the loop wraps. Use Free when a progression is longer than your DAW loop (five bars inside a four-bar loop, or Logic Live Loops).

### Host automation

Casal exposes **24 automatable parameters**: *Sync*, *Active Part* (1–32), *Mute*, *Transpose* (±24 semitones), *Swing*, *Humanize Velocity*, *Humanize Timing*, *Rate*, *Strum*, *Generate Complexity* and *Generate Intensity* (which rewrite the active part from its recipe at `≤ 30 Hz`, even with the editor closed, while preserving cell locks, leaving manual parts untouched, and keeping Undo history clean), plus thirteen on/off switches for the optional lanes. Moving a control records automation, and the automation lane moves the control.

#### Use cases

- **Staggered build-ups across instruments:** Pazo Link keeps songs, chords, and active parts aligned across Casal and Trado, while **Generate Complexity** and **Generate Intensity** stay independent per track. Automating them from your DAW lets you sweep *Generate Intensity* from 30% to 90% on a bass or arp two bars before the drums lift, or keep chords simple while a lead grows denser.
- **Protect key notes while automating:** Lock specific cells (`Right-click` or `Alt`-click) and automate **Generate Complexity** / **Generate Intensity**; Casal regenerates unlocked steps around your locked anchor notes.
- **Instant fills and ear candy:** Automate the optional lane switches — for example, turning *Lane: Ratchet* or *Lane: Octave* on for the final bar of a section, or sweeping **Strum** wider on a chorus.
- **Bring Casal in only where needed:** Automate **Sync** off in the verse (letting existing MIDI on the track pass through) and on for the chorus.
- **Drive multiple instances from one control:** When you want Trado and several Casal instances to move together, link their `Complexity` and `Intensity` parameters using your DAW's macro or parameter-linking tools (such as **Macro Controls** in Fender Studio Pro 8 or **Parameter Modulation / Link** in REAPER).

#### Reference example: Fender Studio Pro 8

1. **Touch-record live:** Open Casal, switch the device automation mode to **Touch** (or **Latch**), press Play, and drag the XY pad. Studio Pro creates **Generate Complexity** and **Generate Intensity** lanes automatically. (Studio Pro only processes FX inserts while the transport is running.)
2. **Draw lanes manually:** Press `A` on the track (or click **Show Automation**), open the parameter menu (`Display: Off`), choose **Add/Remove…**, and add **Generate Complexity**, **Generate Intensity**, or any lane switch to draw curves directly on the timeline.
3. **Link multiple instances with Macro Controls:** Open the **Macro Controls** panel on your track or Multi Instrument / FX Chain, map `Complexity` from each Casal/Trado instance to Macro X and `Intensity` to Macro Y, and automate the shared Macro XY pad.

#### How to automate plug-in parameters in each DAW

| DAW | Quick way to expose parameters | Official documentation |
| --- | --- | --- |
| **Fender Studio Pro 8** | Set device mode to **Touch** and move the XY pad, or press `A` → **Add/Remove…**; use **Macro Controls** to gang instances. | [Studio One / Studio Pro Reference Manual](https://s1manual.presonus.com/) *(also built in via **Help → Studio Pro Reference Manual**)* |
| **Logic Pro** | Press `A` to show automation and pick the plug-in parameter from the track header menu, or record in **Touch** / **Latch**. | [Overview of automation in Logic Pro — Apple Support](https://support.apple.com/guide/logicpro/overview-of-automation-lpma327774dc/mac) |
| **Ableton Live 12** | Click **Configure** on the plug-in device header, move the XY pad to expose the axes, then press `U` (or `A`) in Arrangement View. | [Automation — Ableton Live 12 Manual](https://www.ableton.com/en/live-manual/12/automation/) |
| **Bitwig Studio** | Click the **Plug-in Parameters** icon on the device header or choose the parameter from the Arranger lane chooser and click **Add Lane**. | [Automation — Bitwig Studio User Guide](https://www.bitwig.com/userguide/latest/automation/) |
| **Cubase** | Enable **Read (R)** and **Write (W)** and move the pad during playback, or open **Show Automation → More…** to add the lane. | [Steinberg Help — Cubase Documentation](https://steinberg.help/) |
| **REAPER** | Move the pad, then click **Param → Show track envelope** in the FX header (or use *Parameter Modulation / Link* to gang instances). | [REAPER User Guide](https://www.reaper.fm/userguide.php) |
| **UA LUNA** | Select the plug-in parameter from the track's automation view selector, or record live in **Touch** / **Latch**. | [Automation — Universal Audio LUNA Support](https://help.uaudio.com/hc/en-us/articles/360041530913-Automation) |
| **MorningDAW** | Expose **Generate Complexity** / **Generate Intensity** on the track's automation lane. | — |

### MIDI input

In **Settings → MIDI IN** choose what incoming notes do (range C1–C3 by default):

| Option | What it does |
| --- | --- |
| **Input off** | Incoming notes don't transpose or change chords (default). Choosing it also removes a transposition left over from the keyboard. |
| **Transpose** | The last note transposes the sequence live; C2 is zero. It stays after stopping, and `.mid` exports include it. |
| **Chord follow** | One held note transposes; two or more notes **are** the current chord while you hold them, replacing the chord row. |
| **MIDI Bind** | White keys from C2 trigger the chord palette (see above). |

Notes that Casal uses (part recall, transpose range) are consumed and don't reach the instrument. Controllers and pitch bend pass through. `CC 123` and `CC 120` release all notes.

**Advance** changes what moves the steps: *Clock* (normal), *MIDI notes* (each note you play triggers the next step: you play the rhythm, the lanes provide everything else) or *Reset notes* (a note jumps the sequence back to step 0).

## Settings and instrument profiles

![The Settings window: channel, instrument profile, advance, recall and MIDI input](img/casal-settings.png)

Open **Settings** with the gear. Settings belong to the instance (saved with your DAW project), not to the song.

| Setting | What it does |
| --- | --- |
| **Channel** | MIDI output channel 1–16 (a multitimbral instrument can receive one Casal per channel). |
| **Synth profile** | *Generic* (the default, right for any instrument) or a ready-made profile for a specific instrument; **Vital**, **Surge XT** and **Arturia** come included, and you can add profiles for others as JSON files. Choosing one sets *Slide mode* and *Pitch bend range* to what that instrument expects and names the CC lanes after its controllers. It never sends or assigns anything by itself. The last profile you pick is also the one new instances start with; a saved project keeps its own. |
| **Slide mode** | *Pitch bend* (any instrument) or *Portamento (CC 65 and CC 5)*. |
| **Portamento time** | Value sent with CC 5 in portamento mode. |
| **Pitch bend range** | ±1 to ±24 semitones; must match your instrument for Slide to reach the next note. |
| **Track offset** | Shifts everything this instance plays, −63 to +63 ms, to line a bass up with the drums. |
| **Recall** | When part changes by note take effect: off, now, next step or next bar (default). |
| **Loop \| Song**, **Follow Trado** | See [Parts](#songs-and-parts). |

> **Tips**
> - With Vital, Surge XT or an Arturia instrument, choose its profile once and the glide and the CC names are ready. With any other instrument, stay on *Generic* and set the pitch bend range by hand.
> - Track offset of +10 ms gives a relaxed bass behind the kick.
> - Zoom the interface in Settings → DISPLAY on large or high-resolution screens.

## Recipes

### 1. A dub-techno chord stab in two minutes

Load a progression, choose **Same shape → Minor seventh**, **Play as → Chords**, **Spread → Open**, **Smooth** on and **Strum → Rake up**. Set the **Gate** to a short offbeat pattern, put **Length** at 30 % and add a touch of **Swing**. Send your instrument through a delay.

### 2. A bass line that follows any progression

Play as **Arpeggio**, Pitch A on **Chord**, **Octave** −1, a short Gate rhythm, and **Range** C1–C3. Pick any progression and the bass follows it. Use **Hold** on a few steps for tied notes.

### 3. A 303-style glide

Switch on **Hold** and **Slide**, set the **Pitch bend range** of your instrument in Settings, and put slides on the steps that should glide into the next. For an instrument with portamento, choose **Slide mode → Portamento** instead.

### 4. Acoustic-guitar strum

**Chords**, **Spread → Guitar barre**, **Strum → Guitar down-stroke, natural**, **Humanize Time** 4 ms, **Velocity** accents on beats 1 and 3.

### 5. A melody that never repeats

Give **Gate** 16 steps, **Pitch A** 7, **Pitch B** 11 with Prob A/B at 30 %. Open the **Cycle** window to see how long it takes to repeat. Lock the notes you love and press the dice for the rest.

### 6. Chords with a spice of tension

Pitch A on **Chord**, Pitch B on **Scale**, Prob A/B at 25–40 %. Mostly chord notes, with the occasional passing note that resolves on the next step.

### 7. Control an instrument's filter from the sequence

Switch on **CC 1**, draw a slow rising line over 32 steps and choose the controller your instrument listens to for its filter (with the Vital, Surge XT or Arturia profile the menu names it for you; elsewhere, **CC 74** is the usual brightness). Give it a length different from the Gate for a filter movement that drifts against the rhythm.

### 8. One song, three instruments

Create a song with **File → New song** (chords, bass and lead), save it, and load it in three Casal instances: one per track. Edit the chords in one and Link updates the others.

<span id="daw-integrations-optional-experimental"></span>
<span id="daw-integrations-optional-alpha"></span>

## Working with a DAW MCP server

If your DAW has an MCP server connected to your AI app, Pazo can use it to add the Casal tracks, insert your synth after each one and route it, then write into Casal over Link as usual. Pazo neither bundles nor depends on any DAW MCP server. See [how Pazo works with a DAW MCP server](https://valongoaudio.com/docs/pazo/#working-with-a-daw-mcp-server) and the [list of DAW MCP servers](https://valongoaudio.com/docs/daw-mcp-servers/).

## Pazo

Connect your AI app (Claude, Codex, LM Studio…) to **Pazo**, our free local MCP server, and develop harmony, bass and melody in conversation. Pazo writes editable songs and styles that Casal plays through your chosen instrument.

- **A whole track.** *"A 3-minute melodic techno track at 124 BPM: drums, rolling bass, stab chords, an arp and a wide pad."* Pazo plans the sections, writes the drums for Trado and every Casal track, and designs a preset for each Vital or Surge XT track. Add the tracks you want in your DAW, and Pazo fills the open instances live.

- **A Casal song from a brief.** *"A 4-part neo-soul song in D♭ major: open voicings, slow rake strums, passing chords into each turnaround, a counter-melody only in the last part."* Pazo writes the `.casalsong` with its progression, voicings, strums and styles, ready to open from **Presets**.
- **A bass line for your drums.** With a Trado song in the same session, Pazo writes Casal parts with the same sections and bar counts, so the bass locks to the kick in the verse and walks in the chorus.
- **Your own styles.** *"A 1990s trance arp style: 16th-note gates that get busier towards the top of the XY pad, octave jumps."* It appears in the style browser with its XY behaviour, and **Reroll** gives you new takes.
- **Presets for Vital and Surge XT.** Casal plays any instrument you own; Pazo's preset design covers these two free synths. It designs original presets from scratch: from a description (*"a round, rubbery deep-house bass, short decay"*), from a reference WAV (it measures how close it gets without copying), or one per track of your Casal song. Every preset is built for Casal: **CC 1** adds intensity and **CC 74** opens the character or the space, so Casal's CC lanes move the sound with no MIDI Learn, and velocity does what the part needs. On macOS Pazo renders each preset offline and checks its level before handing it to you.
- **Changes while you listen.** With **Link** lit in Casal (the default), ask for *"push the bass up an octave in the drop"* or *"make the chorus arp busier"*. Pazo edits the open instance at the next part boundary, never overwrites your manual tweaks, and you undo with **Cmd-Z**.

Start with the [Pazo installation guide](https://valongoaudio.com/docs/pazo/#requirements-and-install) (`pazo setup`), try the [example prompts](https://valongoaudio.com/docs/pazo/#example-prompts), then see [Harmony and lines with Casal](https://valongoaudio.com/docs/pazo/#harmony-and-lines-with-casal) and [Vital and Surge XT presets](https://valongoaudio.com/docs/pazo/#vital-and-surge-xt-presets).

## Troubleshooting

### No sound

1. Your instrument is **after** Casal in the chain, or its MIDI input is set to Casal's output (see [setup](#macos-and-daw-setup)).
2. **Sync** is lit and the host transport is playing (some hosts only process inserts while the transport runs).
3. **Channel** in Settings is the one your instrument listens to.
4. The **Gate** has active steps and **Chance** isn't at 0 %.
5. The lane's chip in the **LANES** row is on: an off lane plays its neutral value.

### Other symptoms

| Symptom | What to check |
| --- | --- |
| I change the chords and the melody is identical | With **Play as → Notes** and both pitch lanes on **Scale**, the chord row has no effect. Set Pitch A to **Chord** or use **Arpeggio**. |
| Default length does nothing | Blocks with their own **Length** ignore it. Judge by block width or the Cycle window. |
| The scale changed but nothing sounds different | With Pitch A on **Chord**, the line reads the chord's notes, not the scale. |
| A CC lane silences or darkens the sound | The controller receives its value as soon as a step plays; 0 on CC 7, 11 or 74 closes the sound. CC lanes start **Off**: draw values first, then pick the number, or start from mid values. |
| Generate doesn't change a cell | It is locked (amber dot). Right-click or `Alt`-click to unlock. |
| The XY pad is greyed out | The part has no recipe. Move the pad, pick a style or press Reroll to give it one. |
| Chords differ between instances | Check Link is lit on both, both have the same song, and no track uses **Own harmony**. Otherwise save in one and press **Reload** in the other. |
| My file doesn't appear | **File → User data: N file(s) discarded…** says which one and why. |
| A part-recall note makes no sound | Expected: notes Casal uses are consumed. |
| Slide doesn't reach the next note | Match **Pitch bend range** to your instrument, or use portamento mode. |
| Hanging notes | Casal closes notes on stop, jumps and part changes. If you see one, report it with your host and track setup. |

### What gets saved

Everything a part contains is saved in your DAW project (lanes, chords, voice, key, recipes, up to 32 parts), plus the settings of the instance. Songs are saved in `.casalsong` files. Projects saved with an earlier version of Casal open in later ones. A project saved with a newer version than yours is refused rather than half-loaded, and the plug-in stays as it was: update Casal to open it.

### Limits

Casal plays one voice per instance (a note, or one chord per step). It doesn't create audio, doesn't listen to audio, and has no internet access, accounts or telemetry. Bug reports are best-effort on [GitHub Issues](https://github.com/valongo-audio/trado-casal/issues).

## Keyboard shortcuts

| Shortcut | Action |
| --- | --- |
| `Cmd+Z` / `Shift+Cmd+Z` | Undo / redo (per part, up to 100 edits). On Windows and Linux, `Ctrl` in place of `Cmd` |
| `Cmd+↑` / `Cmd+↓` | Previous / next part |
| `Cmd+←` / `Cmd+→` | Previous / next style |
| Right-click or `Alt`-click a cell | Lock or unlock the cell |
| Double-click a part | Rename it |
| `Enter` / `Esc` in a browser | Apply / cancel |

## Music theory in two minutes

- **Degrees.** In C major (C D E F G A B) degree 0 is C, 1 is D, 2 is E, and 7 is C an octave up. Pentatonic scales reach the octave sooner; chromatic makes every degree a semitone.
- **Chords from degrees.** *In key* stacks thirds inside the scale: I C, ii Dm, iii Em, IV F, V G, vi Am, vii° B°. Upper-case numerals are major, lower-case minor, `°` diminished.
- **Why numerals.** I–V–vi–IV is C G Am F in C major and G D Em C in G major. Change the key and the progression moves with it.
- **Inversions.** C-E-G, E-G-C and G-C-E are the same chord with a different note on the bottom. In **Chords** mode, Pitch A picks the inversion.
- **Borrowed chords** come from a neighbouring key on purpose (for example `bVII` in a major key). They add colour.
- **Triplets and swing.** `1/8T` and `1/16T` divide the beat in three; swing delays every second step.
