# Trado User Guide

Trado is a drum step sequencer for macOS, Windows and Linux, with a built-in Drummer and multi-part Song Mode. It sends MIDI notes and CC to your drum instrument, which provides the sound. The VST3 passes incoming audio through unchanged. On macOS Trado also comes as an Audio Unit that runs as a MIDI FX plug-in in Logic Pro and UA LUNA.

## First sound

You need a DAW on macOS, Windows or Linux, Trado (VST3, or AU MIDI FX on macOS) and a drum instrument such as Reza.

1. Route Trado to your drum instrument as described in [DAW setup](#macos-and-daw-setup).
2. Turn **Sync** on and start the DAW transport. Choose a Drummer style and move the XY pad: horizontal changes complexity, vertical changes intensity.
3. Edit a kick or snare step in **Sequencer**; its cell lock protects the edit when you generate again. Add parts for a verse and chorus, then export a part or song as MIDI.

If you hear the wrong drum, choose a matching note map. If you hear nothing, check the instrument, MIDI routing and transport. See [Getting started](#getting-started) for a guided example.

- [How Trado works](#how-trado-works)
- [Set up Trado in your DAW](#macos-and-daw-setup)
- [Getting started (first pattern & 10-minute tour)](#getting-started)
- [Interface tour & cell marks](#interface)
- [Edit steps, sub-rows and draw lanes](#edit-steps)
- [Feel, dynamics and classic drum patterns](#feel-dynamics-and-classic-drum-patterns)
- [Tracks and CC lanes](#tracks-and-cc)
- [Per-part Rate and Groove](#per-part-rate-and-groove)
- [Generate patterns with Drummer](#drummer) and [Generate](#generate)
- [Build and author `.tradosong` arrangements](#songs-and-parts)
- [Note maps](#note-maps) and [Import / export MIDI](#import-and-export-midi)
- [Sync, MIDI input and automation](#sync-midi-input-and-automation)
- [Create with Pazo](#pazo)
- [Recipes](#recipes), [Troubleshooting](#troubleshooting), and [Keyboard shortcuts](#keyboard-shortcuts)

## How Trado works

**One sentence:** a Trado instance holds up to 32 **parts**; each part is a grid of **tracks** (rows) by **steps** (columns); every active step fires a **MIDI note** to your drum instrument.

![Trado MIDI signal flow: Trado sends MIDI notes and CC to your drum instrument, which produces audio](img/trado-midi-routing.svg)

*Trado sends MIDI notes and CC; your drum instrument produces the sound.*

Trado makes no sound of its own — it is the hands, and your drum instrument is the kit.

### Core terms

| Term | What it means in Trado |
| --- | --- |
| **Track (row)** | One horizontal lane on the grid (`BD`, `SD`, `CH`…), with its MIDI note, icon, name, and optional **Piece** role. Default layout has 14 rows; note maps and **Add row** support 1–32 rows. |
| **Step** | One grid cell. At the default `1/16` Rate, each step is a sixteenth note: 4 steps = 1 quarter-note beat, 16 steps = one 4/4 bar. |
| **Part** | One section of your arrangement (Intro, Verse, Chorus, Fill, Outro…), up to 32 parts. Only one part plays at a time. Each part stores its own steps, length, Rate, Groove, bar count, and optional Drummer recipe. |
| **Piece (role)** | The drum role assigned to a row (`kick`, `snare`, `hat`, `hat_open`, `tom1`–`tom6`, `ride`, `crash`…). Drummer writes to rows with matching roles, and `.tradosong` files remap cleanly across kits using roles. |
| **Style & Recipe** | A **style** is a drummer vocabulary (81 built in, plus your own). A **recipe** saves a part's chosen style, XY pad position, take, enabled pieces, Ways, and Fills. |
| **Song (`.tradosong`)** | Trado's portable preset format: 1 to 32 parts plus their steps, Groove, Rate, recipes, embedded styles, and musical track settings. |
| **Offset** | Micro-timing shift in milliseconds (`−63` to `+63 ms`). Negative pushes a hit earlier; positive lays it back behind the beat. |

<span id="macos-and-daw-setup"></span>

## Installation and DAW setup

Trado, [Casal](https://valongoaudio.com/docs/casal/) and the local Pazo helpers come in one installer per system, from the [releases page](https://github.com/valongo-audio/trado-casal/releases). Install it, then restart your DAW and rescan plug-ins. The [README](https://github.com/valongo-audio/trado-casal#how-to-get-started) has the steps, the checksum check, the warning Windows shows for the unsigned setup and how to uninstall.

| System | Installer | Formats | Plug-in folder | `pazo-link`, `pazo-midi` |
| --- | --- | --- | --- | --- |
| macOS 10.15+ (Universal `arm64` + `x86_64`) | `.pkg`, signed and notarized | VST3 and AU MIDI FX | `/Library/Audio/Plug-Ins/VST3` and `/Library/Audio/Plug-Ins/Components` | `/Library/Application Support/Valongo Audio/bin` |
| Windows, 64-bit | `.exe`, unsigned | VST3 | `C:\Program Files\Common Files\VST3` | `C:\ProgramData\Valongo Audio\bin` |
| Linux x86_64 (glibc 2.35+) | `.tar.gz` with `install-linux.sh`, unsigned | VST3 | `~/.vst3` | `~/.local/share/Valongo Audio/bin` |

For a manual build from source, copy the bundles into your user plug-in folders; on macOS the helpers go in `~/Library/Application Support/Valongo Audio/bin`.

> **Windows and Linux:** press `Ctrl` wherever this guide and the plug-in's tooltips say `Cmd`.

The AU MIDI FX route of Logic Pro and UA LUNA is macOS only. The VST3 steps of the other DAWs are the same on every system where the DAW runs.

### Logic Pro

1. Load a drum instrument on a **Software Instrument** track.
2. On the same channel strip, open the **MIDI FX** slot above the instrument and choose **Audio Units → Valongo Audio → Trado MIDI**.
3. If Logic misses the AU, open **Plug-in Manager → Reset & Rescan Selection** for **Trado MIDI**.

### UA LUNA

1. Create an **Instrument** track and load your drum instrument.
2. Open the **MIDI FX** slot above the instrument and choose **Trado MIDI**.

### Bitwig Studio

1. Add **Trado** (VST3) as the first device on an instrument track.
2. Load **Drum Machine** or another drum instrument immediately after Trado on the same track.

### REAPER

1. Create a track and open its **FX** chain.
2. Add **Trado** (VST3) first, then load your drum instrument right below it in the same FX chain.

### MorningDAW

1. Create an instrument track and load your drum instrument.
2. Add **Trado** (VST3) right before the drum instrument on the same track.

### Cubase

1. Create an **Instrument** track and load your drum instrument.
2. Add **Trado** (VST3) to the track's **Inserts**.
3. In the Inspector's **Input Routing**, select **Trado** and enable **Monitor**.

### Fender Studio Pro 8

1. Add **Trado** (VST3) to the **Inserts** of an audio track.
2. On a separate instrument track, load your kit, set its MIDI input to **Trado / MIDI out 1**, and enable input monitoring.
3. Start the transport when checking MIDI routing or auditioning rows — Studio Pro only processes FX inserts while the transport runs.

### Ableton Live 12

1. Add **Trado** (VST3) to one MIDI track and load your drum instrument on a second MIDI track.
2. On the drum track, choose the Trado track in the upper **MIDI From** chooser and **Trado** in the lower chooser.
3. Set **Monitor** to **In** on the drum track.

Once routed, turn **Sync** on in Trado, start your DAW transport, and click a cell on the `BD` row. If the wrong drum fires, open the gear icon and match **MIDI OUT → Note map** to your kit.

## Getting started

### Your first pattern in five minutes

If you have never used Trado before, build one bar by hand first so every control makes immediate sense:

1. **Press play in your DAW** with **Sync** lit in Trado's top bar and **Sequencer** selected.
2. **Make sure `Step` mode is active** (top-left of the grid bar).
   - Click steps **1, 5, 9, and 13** on **BD** (kick).
   - Click steps **5 and 13** on **SD** (snare backbeat).
   - Click and drag horizontally across all 16 steps of **CH** (closed hi-hat) to paint a steady sixteenth groove.
   - Click step **15** on **OH** (open hat) — because `CH` and `OH` share choke group 1 by default, step 16's closed hat cuts the open hat automatically.
3. **Shape the dynamics.** Switch to **Velocity** mode, then drag down on the even-numbered **CH** steps (2, 4, 6, 8…) to make the offbeats softer than the pulses. Hold **Shift** while dragging for fine control.
4. **Add an accent and a ghost note.** Return to **Step** mode. `Cmd`-click step **1** on **BD** to mark it as an accent (amber corner wedge — fires at Groove's *Accent velocity*). Turn on step **8** on **SD**, switch to **Velocity**, and drag it down to around **35** for a quiet ghost snare.
5. **Give it pocket.** Click **Groove** on the right side of the grid bar. Raise **Swing** to **56%**, **Humanize velocity** to **6**, and **Humanize timing** to **3 ms**.
6. **No sound?** In **Sequencer** view, check the two small lights on the right of the grid bar (**blocks** and **MIDI**) and jump to [Troubleshooting — No sound](#no-sound).

### Guided tour: ten minutes with a factory song

This walkthrough loads one of the 34 factory songs so you can hear Song Mode, Drummer, locks, feel, and MIDI export working together.

1. **Load a factory song.** Click **Presets** in the top bar. Type `rock` in the search box, or open **Explore filters** and pick it under **Genre**, and select **Rock · Live Band (120)**. A single click previews its description and nine parts (*Count-In, Verse, Pre-Chorus, Stop Pickup, Chorus, Tom Break, Solo, Final Chorus, Half-Time Outro*) without replacing your session. Double-click or click **Apply**, then set your DAW tempo to **120 BPM** (songs do not override host tempo).
2. **Step through the arrangement.** Press Play in your DAW. In the **Song bar**, click **Verse**, then **Chorus**, then **Final Chorus** (or use `Cmd+Up` / `Cmd+Down`). The white outline and `▶` show the playing part; a dashed `next` badge shows the queued part waiting for the next bar line. Notice the subtitle inside each block: **Sequencer** parts are hand-programmed steps (*Count-In, Stop Pickup, Tom Break, Half-Time Outro*), while **Drummer** parts show their style name (*Verse, Pre-Chorus, Chorus, Solo, Final Chorus*).
3. **Sculpt a part with Drummer.** Select **Chorus**, switch the top bar from **Sequencer** to **Drummer**, and drag the **XY pad** while playback runs. Left-to-right moves from *Simple* to *Complex*; bottom-to-top moves from *Soft* to *Hard* (shifting the pulse from hi-hat to ride and bringing in crash hits). Every gesture writes directly to the grid and undoes in one `Cmd+Z`.
4. **Inspect the generated steps.** Switch back to **Sequencer** and click the small triangle on the **CH** track strip to open its **Velocity** sub-row. Drummer does not write flat velocities — every hit is an ordinary editable cell with musical dynamics.
5. **Edit by hand and lock a guide.** Toggle an extra **BD** step on the grid. A small black dot appears in the bottom-right corner (**cell lock**), protecting that hit from Drummer and Generate. To keep the whole kick, switch to **Drummer** and lock the **Kick** card: Drummer plays around it instead of overwriting it.
6. **Add micro-timing feel.** Click **Tracks** in the grid bar and drag **SD → Offset** up to **+12 ms** for a laid-back snare. Double-click the value to reset it.
7. **Save as your own song.** Open **File (≡) → Song info…** to tag it (genre, use, energy, BPM, feel), then **File (≡) → Save as…** and name the file. Saved in the Songs folder, it appears in **Presets** with `Yours` in the Source column.
8. **Turn on Song Mode or drag MIDI out.** Open the gear icon (**Settings**) and switch **SONG → Loop | Song** to **Song** to hear all nine parts play end-to-end automatically. When you are ready to print to your DAW timeline, drag **Part** or **Song** from the top bar's export control directly onto your drum track.

## Interface

![Trado Sequencer view with Song bar, 16-step grid, and Generate panel](img/trado-sequencer.png)

*Main Sequencer view: top bar, Song bar, edit-mode bar, 16-step drum grid, and the collapsible Generate panel.*

| Area | Controls |
| --- | --- |
| **Top bar** | **File (≡)** opens song, MIDI, folder, and help commands. **Presets** (or the current song name) opens the song browser; its **◀ ▶** arrows step through songs in the browser's filtered order. **Sequencer / Drummer** switches between the step grid and the Drummer workspace; a new instance opens in **Drummer**, then in whichever view you chose last. **↶ / ↷** undo and redo. **Part \| Song** (`.mid` handle) drags or exports MIDI. **Sync** locks to the host transport and shows its tempo. The **gear icon** opens Settings, where **Zoom** enlarges the window to 125 or 150 %. |
| **Song bar** | One block per part showing name, bar count, hit histogram, and Drummer style (or *Sequencer*). The amber outline marks the part you are editing, **▶** marks the part currently playing, and a dashed **next** badge marks the queued part. Click **+ Part** to insert a new section or **⤢** to open the Expanded Song View. |
| **Grid controls** | **Step**, **Velocity**, **Repeat**, **Chance**, and **Condition** switch the grid's edit mode (clicking the active mode returns to **Step**). **Tracks** opens per-track parameters and **CC** opens MIDI controller lanes. When a part has more than 16 steps, page tabs (`1–16`, `17–32`…) appear and **Follow** tracks playback across pages. |
| **Pattern controls** | **Steps**, **Rate**, and **Groove** apply to the selected part. The two small lights on the far right show that the DAW is running Trado (**blocks**) and that Trado is sending notes (**MIDI**). |
| **Track strip** | Left of each row: **triangle** opens sub-rows; **drum icon** auditions that row's MIDI note (and blinks when triggered); **name + piece role**; editable **MIDI note** (`C1`, `F#1`, or `0–127`); and **M** (mute) / **S** (solo). Right-click any strip for **Rename…**, **Icon**, **Piece**, **Copy/Paste/Clear track**, and row insert/delete. If the song plays an instrument your kit has no row for, the same menu offers **Add row for song instrument**. Use **+ Add row** below the grid for extra pads (up to 32). |
| **Bottom panel** | **Generate**, in Sequencer view. **Basic / Advanced** shows fewer or more controls, and the chevron folds the panel while keeping its header visible. Hover any control to read its hint in the panel header. |

You can also **drag and drop files** straight onto the Trado window: dropping a `.tradosong` loads the song, and dropping a `.mid` or `.midi` file imports it into the selected part.

### Cell marks at a glance

Every active step shows subtle corner and edge marks in all edit modes so you can read a pattern without switching views:

![Close-up of the seven Trado cell marks: plain step, accent, chance, repeat, condition, flam, and cell lock](img/trado-cell-marks.png)

*From left to right: plain active hit, Accent, Chance (< 100%), Repeat (> 1), Condition, Flam, and Cell lock.*

| Mark | Position | Meaning | How to set |
| --- | --- | --- | --- |
| **Amber corner wedge** | Top-left | **Accent** — plays at the part's *Accent velocity*. | `Cmd`-click an active step |
| **White triangle** | Top-right | **Chance** < 100% — probabilistic hit. | **Chance** mode or sub-row |
| **White diamond** | Bottom-right | **Repeat** > 1 — subdivides the step into 2–4 hits. | **Repeat** mode or sub-row |
| **Light-blue wedge** | Bottom-left | **Condition** — plays only on matching loop laps. | **Condition** mode |
| **Two vertical bars** | Left edge | **Flam** — quiet grace note right before the hit. | `Cmd+Shift`-click an active step |
| **Dark dot** | Bottom-right | **Cell lock** — protected from Drummer & Generate. | Automatic on manual edits |

**File (≡) → User manual…** opens this guide in your default browser. **File (≡) → Open folder → Logs** holds the log file to attach if you report a problem.

## Edit steps

Select **Step** for ordinary on/off editing. A white outline traces the playing step on each track. When a track has a shorter cycle than the grid (polyrhythm), its extra cells are dimmed but stay editable.

| Gesture | Result |
| --- | --- |
| Click a cell | Toggle a step. In **Condition** mode, click an active step to pick a condition. |
| Drag horizontally | Paint or erase steps based on the first cell's state. |
| Drag vertically in a value mode or sub-row | Adjust the step value. Hold **Shift** for finer changes. |
| `Shift`-click another step on the same track in a value mode | Draw a linear ramp from the last clicked step. |
| `Option`-click in a value mode or sub-row | Reset the step value to its default. In **Condition** mode, back to **Always**. |
| `Cmd`-click an active step | Toggle **Accent**. |
| `Cmd+Shift`-click an active step | Toggle **Flam**. |
| Right-click the grid | Open the **Edit** and **Range** context menu. |
| Click a track icon | Audition that row's MIDI note. |

### Step attributes

| Attribute | Effect |
| --- | --- |
| **Velocity** | MIDI hit strength, `1–127` (default `100`). |
| **Chance** | Playback probability, `0–100%` (default `100%`). Each repeat hit rolls on its own, and the same place in the DAW timeline always gives the same result. |
| **Repeat** | Splits one step into `1–4` evenly spaced hits (rolls, trap hi-hat ratchets). Default `1`. |
| **Accent** | Uses the part's **Accent velocity** instead of the step's own velocity, so one slider moves every accent in the part together. Track Level and Groove still shape the output. |
| **Flam** | Fires a quieter grace note (60% velocity) ahead of the main hit. **Groove → Flam time** (`5–50 ms`) sets the spacing. |
| **Condition** | **Always**, **First lap**, **Not first lap**, or a numbered cycle such as **2 of 4** or **4 of 4**. Cycles count from project start. A hit must pass both its condition and chance. |
| **Cell lock** | Any hit you turn on or edit by hand is locked against Drummer and Generate. Turning the step off clears the lock. |
| **Offset** | Shifts the entire hit (including repeats and flam) by `−63` to `+63 ms`. Adds to the track's global offset. Edit it in an **Offset** sub-row. |

### Sub-rows and draw lanes

![Velocity and Chance tall draw lanes with a Repeat sub-row open under BD and CH](img/trado-subrows.png)

*Sub-rows open under BD (Velocity draw lane) and CH (Chance draw lane + Repeat row).*

- Click the small **triangle** on any track strip to unfold its sub-rows. Click **+** to stack multiple attributes (**Velocity**, **Chance**, **Repeat**, and **Offset**) on the same track at once.
- Open a sub-row's header dropdown and choose **Draw lane (tall)** to sketch smooth curves by dragging across steps. In an **Offset** draw lane, the center line is `0 ms` — drag up for later (`+`) and down for earlier (`−`).
- Scroll vertically with the mouse wheel or trackpad to reach rows below open sub-rows.

### Selection, range operations and undo

- Click the numbered step ruler to select a step on the active track; drag for a range or `Shift`-click to extend it.
- Use **Edit** or right-click the grid for copy, cut, paste, duplicate, clear, accent, flam, and condition commands. With no selection, copy, cut, and clear apply to the whole track.
- Paste starts at the selection or the first step of the visible page. The system clipboard transfers on/off, velocity, chance, and repeat between open Trado instances.
- With a range selected in a value mode or sub-row, right-click → **Range** for **Ramp up**, **Ramp down**, **Flat**, **Random**, **Invert**, step nudges (`±10%` or `±6 ms` for Offset), and **Reset value (default)**.
- **Undo / Redo (`↶ / ↷`, `Cmd+Z` / `Cmd+Shift+Z`)**: each part keeps up to 100 edits, with an entire drag counted as one step. Step edits, most Tracks and CC edits, Generate/Drummer gestures, note-map changes, MIDI imports, and single-part loads are undoable. Mute, solo, **Lock**, **Hide**, Groove, Settings, and full-song loads are outside undo history. When you lengthen a part, one undo removes the steps copied into the new space but keeps the new length.

## Feel, dynamics and classic drum patterns

Programming the right grid cells is half the beat; the other half is **dynamics**, **timing**, and **variation**:

- **Dynamics:** Avoid leaving every hit at velocity `100`. Accent quarter-note pulses (`1, 5, 9, 13`) on the hi-hat (`95–110`), drop the offbeats (`65–80`), and add snare ghost notes around velocity `30–45`. Use **Groove → Beat emphasis** to lift downbeats automatically.
- **Timing:** Straight `50%` Swing works for rock and techno; `54–60%` gives funk and boom bap a loose pocket; `66%` at `1/8` Rate creates a triplet shuffle. For human push-and-pull independent of tempo, use **Tracks → Offset** (`+10` to `+15 ms` on snare for laid-back hip-hop; `−5` to `−8 ms` on hats for forward drive).
- **Variation without writing more bars:** Put snare ghosts at `55–70%` **Chance** so they breathe across loops, or paint a bar-4 tom fill with **Condition: 4 of 4** inside a single 16-step part.

### Eight classic patterns to try right now

Each pattern below shows one 4/4 bar of 16 sixteenth-note steps (beats **1, 5, 9, 13** highlighted in amber), except Blues shuffle (`1/8` Rate, spanning two bars). Full-height cells are strong hits (`100–115`), half-height cells are softer hits (`65–80`), cells marked `g` are ghost notes (`30–45`), and white diamonds mark **Repeat** steps.

![Basic rock drum pattern: eighth-note hi-hat, snare on 5 and 13, kick on 1, 9, and 11](img/pattern-rock.svg)

*Basic rock: accent step 1 on `BD` and add light Humanize velocity (`5–8`).*

![Four-on-the-floor house, techno, and disco pattern: kick on 1, 5, 9, 13, clap on 5 and 13, open hat on offbeats](img/pattern-four-on-the-floor.svg)

*Four-on-the-floor: if you add a continuous `CH` line alongside `OH`, move them to separate Choke groups on the Tracks page so `CH` does not cut the open hats off early.*

![Funk backbeat pattern: sixteenth-note hi-hat with accented pulses, snare on 5 and 13 with ghost notes, syncopated kick](img/pattern-funk.svg)

*Funk backbeat: set the `g` ghosts to velocity `~35` and Chance `60%` so the pocket breathes across bars.*

![Boom bap hip-hop pattern: eighth-note hi-hat, snare with ghost notes, syncopated kick](img/pattern-boom-bap.svg)

*Boom bap: open Tracks and push `SD` Offset to `+10` to `+15 ms` so the snare sits comfortably behind the grid.*

![Dembow reggaeton pattern: four-on-the-floor kick with snare or rim on steps 4, 7, 12, and 15](img/pattern-dembow.svg)

*Dembow: snare (or `RS` rim) hits steps 4, 7, 12, and 15 over a steady four-on-the-floor kick.*

![Half-time trap pattern: snare on beat 3, syncopated kick, and hi-hat Repeat rolls on steps 15 and 16](img/pattern-trap.svg)

*Half-time trap: switch to Repeat mode and set steps 15 and 16 of `CH` to `3` (plus `65%` Chance for evolving hi-hat rolls).*

![Blues shuffle pattern at 1/8 Rate and 66 percent Swing across two bars](img/pattern-shuffle.svg)

*Blues shuffle: set part Rate to `1/8` and Swing to `66%` — 16 steps span two bars and every even eighth swings into a triplet feel.*

![Reggae one drop pattern: beat 1 left open, kick and rim together on beat 3](img/pattern-one-drop.svg)

*Reggae one drop: leave beat 1 open so kick and rim drop together on beat 3.*

> **Tip:** Once you like a groove you built, save it as a reusable building block with **File (≡) → Save part as song…**.

## Tracks and CC

### Tracks page

Click **Tracks** in the grid bar to view and edit per-track parameters for every row at once. Non-default values are highlighted, and **track settings are shared across all parts**.

![Trado Tracks page showing BD at -8 ms offset and CH with 1/8T rate, Ping-pong direction, +3 rotation, 62% swing, and +5 ms offset](img/trado-tracks.png)

*Tracks page: BD pushed 8 ms early, and CH running in 1/8T ping-pong with +3 rotation, 62% own swing, and +5 ms offset.*

| Column | Effect & practical use |
| --- | --- |
| **Level** | Velocity scale (`0–150%`). Lower a loud hi-hat to `70%` while preserving your velocity curve. Use **M** for silence. |
| **Steps** | Independent track cycle length (`1–64`; `—` follows the part). Set percussion to `5` or `7` steps against a 16-step beat for evolving polyrhythms. |
| **Rate** | Independent track subdivision (`—` follows each part). Put hats on `1/8T` over a `1/16` kick/snare for a 12/8 cross-rhythm. |
| **Direction** | Click to cycle **Forward**, **Backward**, **Ping-pong**, or repeatable **Random** playback order. |
| **Rotate** | Shift the playback start within the cycle (`−32` to `+32` steps) without moving cells — ideal for auditioning Euclidean shifts. |
| **Choke** | Tracks in the same group (`1–8`) send note-offs to cut each other. `CH` and `OH` share group 1 by default. |
| **Note len** | `10–100%` of a step, or **Auto** to follow the part's Groove. |
| **Swing** | `50–75%`, or **Auto** to follow the part's Groove (e.g. swung hats over a straight kick and snare). |
| **Offset** | Shift all hits on the row by `−63` to `+63 ms`. Adds to each step's own Offset sub-row. |
| **Chan** | **Global** (`—`) uses the instance's MIDI output channel, or pick a dedicated channel `1–16`. |
| **Lock** | Protect the track globally from Generate and Drummer. Manual editing stays available. |
| **Hide** | Hide the row in the grid while keeping its MIDI playing. At least one row stays visible. |

Drag **Level**, **Steps**, **Rotate**, **Swing** and **Offset** to change them (`Shift` for finer steps) and double-click to reset. **Rate**, **Choke**, **Note len** and **Chan** open a menu.

### CC page

Click **CC** to sequence up to four lanes of MIDI Control Change alongside your drums (filter cutoff, snare reverb send, synth modulation, kit macros). CC lanes follow the playing part's **Rate** and **Swing** and run independently of drum mute and solo.

![Trado CC page with three active MIDI CC lanes in Slide and Latch modes](img/trado-cc.png)

*CC page: CC 74 (Cutoff) and CC 1 (Mod) interpolating in Slide mode, plus CC 11 (Expr) stepped in Latch mode over a 12-step polymetric loop.*

- Toggle the lane **ON**, choose its controller number under **CC**, and set **Ch** (`Ch G` = global channel, or fixed `1–16`) and **Len** (`Len Part` = part length, or fixed `1–64` steps).
- **Latch** sends a value on step boundaries whenever it changes. **Slide** interpolates smoothly from step to step, including across the loop wrap.
- Click or drag to draw values (`0–127`), `Shift`-drag for a ramp, and `Option`-click or double-click a step to reset it to `0`. Right-click for ramps, fill, clear, and reset.
- Lane configuration is shared across parts, while each part holds its own step values. Save your DAW project to keep both.

## Per-part Rate and Groove

**Steps** sets the selected part's length: `8`, `12`, `16`, `20`, `24`, `28`, `32`, `48` or `64` steps. Lengthening a part repeats what it already plays into the new steps. **Rate** sets its step subdivision (`1/4`, `1/8`, `1/16`, `1/32`, `1/8T`, `1/16T`, `1/32T`). Track overrides on the **Tracks** page take precedence. Click **Groove** to open the selected part's seven timing, velocity, and articulation controls:

![Trado Groove overlay showing Timing, Velocity, and Notes sliders with Apply to all parts](img/trado-groove.png)

*Per-part Groove controls: each part can have its own pocket, or click **Apply to all parts** to share it across the song.*

| Control | Effect |
| --- | --- |
| **Swing** | Delays even-numbered steps (`50–75%`). `50%` is straight; `66%` is a triplet shuffle. |
| **Humanize timing** | Adds repeatable timing drift (`0–20 ms`). |
| **Humanize velocity** | Adds repeatable velocity variation (`±0–30`). |
| **Beat emphasis** | Boosts hits on quarter-note beats (`0–20`), with half the boost on eighth-note offbeats. |
| **Accent velocity** | Velocity (`1–127`) fired by accented steps. |
| **Note length** | Default MIDI note gate (`10–100%` of a step). |
| **Flam time** | Lead time (`5–50 ms`) between a flam's grace note and main hit. |

Each Groove slider drag is one undo step in that part, as are text edits, resets, Rate choices, and one continuous scroll of the mouse wheel or trackpad. Host automation adds no undo steps. Double-click any slider to reset it. **Apply to all parts** copies the selected part's seven Groove settings and its **Rate** to every existing part in the song, with one undo step in each part that changes.

## Drummer

A new instance starts with the factory **Synth-Pop · Horizon Drive** style written into its first part, so pressing Play makes sound at once. Pick another style, move the pad, or use **New song** for an empty grid.

Switch the top bar to **Drummer**, check that **Kit** at the top left names the note map of your drum instrument, and choose a style. Drummer writes ordinary, fully editable steps straight into the selected part while remembering its **recipe** (style, XY position, take, active pieces, Ways, and Fills). Switching parts recalls each part's own recipe and steps.

![Trado Drummer view showing the style selector, XY pad, kit piece cards, Fills, Reroll, the Groove strip and the live pattern preview](img/trado-drummer.png)

*Drummer view: pick a style, drag the XY pad from Simple/Soft to Complex/Hard, shape each kit piece on its card, choose Fills, or click Reroll.*

- **Style** opens the style browser with **81 built-in factory styles** plus your own (`Yours`) and any styles embedded in the active song (`Song`); **All**, **Factory**, **Yours** and **Song** choose which ones are listed. Click a column header to sort. Filter by search text, **Genre**, **Tempo**, **Character**, or the drum pieces a style uses. The detail panel shows an example groove; your part can differ with its pad position and locks. Clicking a style (or moving with the up and down arrow keys) writes it immediately for instant auditioning, along with the swing, humanization and choke groups the style asks for; **Done** commits it as one undoable edit, while **Cancel** or **Esc** restores what you had. **Save to Yours** copies a style that came with the song into your own styles, to use it in other projects. The **◀ ▶** arrows beside the style name step through the filtered list.
- **Explore filters** opens a panel with searchable **Genre**, **Character**, **Pieces** and **Tempo** lists while keeping the results in view; the button counts active filters, and **+N more** in the compact bar opens the same panel. **Pieces** finds styles that have material for *every* drum piece you tick (Kick and Snare together returns only styles with both). Multiple choices in the other groups are alternatives, and different groups combine.
- **XY pad**: drag horizontally from **Simple** to **Complex** and vertically from **Soft** to **Hard**. Styles can shift instrumentation as well as velocity (for example, moving from closed hats to ride and crash near the top).
- **Kit pieces**: each card has an **ON / OFF** switch, a part lock, its own **dice** and a **Way** slider. Click a card to turn that piece on or off; hover it to see highlighted zones on the XY pad where the piece has material.
- **Fills**: choose **None**, **Beat**, **Half**, or **Bar** to add a turnaround fill at the end of 32- or 64-step parts.
- **Reroll**: searches for another take using the same style, pad position, and pieces, preferring changes in hit positions. If no different figure is found, it may change only dynamics or timing, or report that it found no variation. Locked tracks stay untouched.

- **Your own styles** are `.style` or `.json` files in `Valongo Audio/Trado/Styles/` in your user data folder: macOS `~/Library/Application Support`, Windows `%APPDATA%`, Linux `~/.local/share` (**File (≡) → Open folder → Styles**), in sub-folders if you like. The style browser reads the folder each time you open it; press **Reload** if you add one while it is open. The factory styles are built into Trado; the installer also leaves a copy to look at or copy from: in `/Library/Application Support/Valongo Audio/Trado/Styles/` (macOS), `C:\ProgramData\Valongo Audio\Trado\Styles\` (Windows) or `~/.local/share/Valongo Audio/Factory/Trado/Styles/` (Linux).
- **Way** nudges each piece simpler or richer independently, and its individual **dice** button rerolls just that piece while keeping the rest of the kit in place. The slider changes the figure at its notches. Unavailable controls are dimmed; hover over them for the reason. A piece can still have no alternate figure at the current position even when its dice is enabled.
- **Groove · this part**: adjust **Swing**, **Humanize timing**, **Steps** and **Rate** directly, or open **Groove…** for the full panel. **Apply style groove** copies the style's recommended swing and timing/velocity humanization into the part as one undo step. Groove has three rows: title and Rate, Swing and Humanize timing, then Steps and the two actions.
- **Live pattern**: shows active voices in Sequencer order, with beat numbers and a live playhead. With many active voices, the hats and the toms share a line; scroll over the preview if some rows do not fit. **Edit in Sequencer →** opens the full grid.

### Drummer parts, locks and guides

- A **Drummer part** holds a recipe; a **Sequencer part** holds manual steps with no recipe. Selecting a style or dragging the inactive XY pad on a Sequencer part starts a recipe for that part (copied from the last style you used) and writes steps.
- Each kit piece card has a **part lock** (padlock). Clicking it keeps that piece as it is in this part.
- **Locked rows act as guides:** draw your own kick pattern on `BD` in **Sequencer**, switch to **Drummer**, lock the **Kick** card and move the XY pad. Drummer keeps your kick untouched, chooses figures that fit around it, and avoids colliding snare ghosts. An empty locked row tells Drummer to leave that piece silent.
- Drummer is designed for **16, 32, or 64 steps** on a straight 4/4 sixteenth-note grid and writes to rows with matching **Piece** roles. Track overrides (rate, length, direction, swing, rotation) still apply during playback.

## Generate

In **Sequencer** view, select a track and open the **Generate** bottom panel. Moving any control writes straight to the selected track in real time, respecting both track locks and individual cell locks, with single-step undo.

| Control | Effect |
| --- | --- |
| **Euclid** | **Hits** distributes hits as evenly as possible across the cycle; **Rot** rotates them. In **Advanced**, set **Steps** (`1–64`) and **Feel** to vary velocities on newly generated hits. |
| **Random** | **Density** controls the percentage of active steps. In **Advanced**, choose which attributes Random touches (**On**, **Vel**, **Chance**, **Repeat**, **Cond**). |
| **Vary** | Mutates a percentage of existing steps on the track. |
| **Dice** | Another take of **Random**, or of **Vary** if that was the last slider you moved. |
| **Lock track** | Excludes the selected track from both Generate and Drummer. |

## Songs and parts

A **`.tradosong`** is Trado's song and preset format. One file holds **1 to 32 parts** — their steps, bar lengths, Rates, Grooves, Drummer recipes, embedded styles, and musical track settings — so an entire drum arrangement travels cleanly between projects, DAWs, and computers.

Use **New song** for a guided starting point, build parts in the **Song bar**, or adapt a factory song from **Presets**. For a custom arrangement with specific section lengths and fills, [use Pazo](#way-4-generate-a-custom-song-with-pazo).

### Way 1: Create a song with the New song wizard

Open **File (≡) → New song** to build a multi-part arrangement with the wizard.

![Trado New song dialog with Genre and tempo, Structure, and Kit columns](img/trado-new-song.png)

*The New song wizard: choose Genre & Feel, pick a Structure with per-part intensity and fills, and select your Kit note map.*

1. **Genre and tempo:** pick one of 20 genres and set the feel (**Straight**, **Swing**, or **Shuffle**). Tempo always follows your DAW host.
2. **Structure:** choose **Verse / Chorus** (7 parts), **Loop A / B** (2 parts), or **Build and drop** (6 parts), tweak the **Intensity per part** bars if desired, and keep **Fill at the end of each part, a transition before each Chorus** checked for automatic turnarounds. (Click **Start from a factory song…** to browse the 34 factory songs instead, or **Start empty** for a single blank part.)
3. **Kit:** confirm your note map (**All note maps…** and **Your note maps…** list the rest) and click **Create song**.

Trado creates all parts in the Song bar ready to play. Open **Settings → SONG → Loop | Song → Song** to hear the arrangement play through automatically.

> **Tip:** With Casal in the same session, **Settings → SONG → Pazo Link** (on by default) sends every part change — including the ones Song mode makes — to the Casal instances that follow Trado, so the band changes section with the drummer. Turned off, Trado stops sending its changes and Pazo can no longer edit this instance live. Trado still follows part selections made in linked Casal instances, including a return to part 1; during playback they switch together at the bar line. A request for a part that Trado does not have is ignored.

### Way 2: Build part by part in the Song bar and Expanded Song View

![Trado Song bar showing Rock · Live Band (120) with playing Chorus and queued Tom Break](img/trado-song-bar.png)

*Song bar: playing part marked with `▶`, queued part marked with `next`, hit histograms inside each block, and `+ Part` / `⤢` on the right.*

1. **Name and organize sections:** click any block in the Song bar to edit it, **double-click** its title to rename it (*Intro, Verse, Pre-Chorus, Chorus, Bridge, Outro*), and **drag** blocks left or right to reorder the song. Right-click a block for **Duplicate**, **Repeat ▸**, **Move earlier / later**, **Clear**, and **Delete…**.
2. **Add musical sections with `+ Part`:** clicking **+ Part** inserts a new block right after the selected part with smart presets:
   - **Empty part** — same kit and rows, blank grid.
   - **Variation of…** — the same style, busier. Needs a selected part with a Drummer style.
   - **Fill from…** — a 1-bar fill in the same style. Needs a selected part with a Drummer style.
   - **Break / Stop** — one bar: hits on beat 1, silence, and a crash to come back in.
   - **Transition ▸** — one bar of *Clap roll*, *Tom break*, *Build*, or *Rim roll*. Those your kit has no pieces for are dimmed.
3. **Set how many bars each part lasts in Song mode:** right-click a part → **Repeat ▸** and choose `×1` (its natural loop length), a multiplier (`×2`, `×4`, `×8`, `×16`, `×32`), or **Bars…** (`1–64` bars). A `×N` badge appears on the block whenever the bar count is an exact multiple of the pattern length.
4. **Zoom out with Expanded Song View (`⤢`):** click **⤢** at the right end of the Song bar to inspect your entire song across drum families (*Kick, Snare, Hats, Toms, Cymbals, Perc*) and the **Style** row:

![Trado Expanded Song View showing drum families and Style row across all nine parts of Rock · Live Band](img/trado-song-view.png)

*Expanded Song View (`⤢`): compare density across every section, change or reroll a part's Drummer style inline, or click any cell to jump straight back to that part's grid.*

Click any family cell to return to the grid on that part, click a Style cell to swap or reroll its Drummer recipe, or press **Esc** / **⤡ SEQUENCER** to close.

### Way 3: Start from a factory song or single-part library

Click **Presets** in the top bar to browse the **34 factory songs** alongside your own saved songs:

![Trado Presets browser with search, filter chips, sortable song table, and right-hand part breakdown](img/trado-presets.png)

*Presets browser: search, tick **Favorites**, or filter by Use and Tempo; open **Explore filters** for Genre and Energy. Click a row to inspect its parts before clicking Apply.*

- Click a song once to read its description, BPM, styles, and part list without touching your current project. **Double-click** or click **Apply** to load it. (Loading a multi-part song replaces the part bank and is not undoable — save first if needed.)
- Star rows to mark **Favorites** and show them with the **Favorites** chip, or right-click a row to put it in a list of your own (**New list with this song…**, **Manage lists**). **Delete** removes a song you saved; factory songs cannot be deleted. **Clear all** empties the search and every filter.
- If your current song has unsaved changes and you load a whole song, Trado asks: **Save, then load**, **Discard changes**, or **Cancel**. A song without a file (new, factory or from Pazo) is saved through **Save as…**; cancelling or failing to save leaves your current work in place.
- **Single-part library:** use **File (≡) → Save part as song…** (or **Save part as song** in Presets) to store a favorite groove or fill as a 1-part `.tradosong`. When you load a 1-part song into a modified project, Trado offers **Replace part N** (loads into the selected part only and **is undoable** with `Cmd+Z`) or **Whole song**.

### Way 4: Generate a custom song with Pazo

**Pazo is the recommended way to create a custom `.tradosong` from a musical brief.** Describe the groove and arrangement in plain language to an AI assistant connected to Pazo. The assistant uses Pazo to write and validate the song file, and you can fine-tune the resulting parts in Trado. [Connect your AI assistant](#pazo).

1. Give Pazo the style, BPM, time signature, feel, bar count for each section, and where you want fills. For example, “Create a `.tradosong` at 118 BPM in 4/4 with a straight indie-rock feel, a 4-bar intro, an 8-bar verse, and an 8-bar chorus. Add a short fill before the chorus.”
2. In Trado, choose **File (≡) → Open…** and select the generated file. You can also drag the file onto Trado or paste its JSON using **File (≡) → Import song from clipboard**.
3. Set the tempo in your DAW, switch **Settings → SONG → Loop | Song** to **Song**, and press Play. Adjust the steps or Drummer settings in Trado, then choose **File (≡) → Save as…** to keep your version.

For more examples, follow the [Pazo guide to full Song Mode arrangements](https://valongoaudio.com/docs/pazo/#full-song-mode-arrangements) or try the [example prompts](https://valongoaudio.com/docs/pazo/#example-prompts), including writing drums around an existing demo and creating a reusable Drummer style.

### Play parts in sequence (Song mode)

- Open **Settings (gear) → SONG → Loop | Song**:
  - **Loop** (default) repeats the selected part until you switch manually, via MIDI input, or via the **Active Part** automation parameter.
  - **Song** plays each part for its configured bar count, advances automatically to the next part, and wraps back to part 1 after the last part.
- **Switch timing:** under **File (≡) → This part**, choose when a queued part takes over: **Bar** (default, switches cleanly on the next bar line), **Part end** (waits for the current pattern loop to finish), or **Immediate**.
- Note: a DAW timeline loop that is equal to or shorter than the playing part resets Trado's bar counter when it wraps, keeping the song on that part until the loop extends or opens.

### Save, organize and share `.tradosong` files

- **File (≡) → Save** overwrites the current song's file without asking, wherever it is. Without a file (a new, factory, pasted or Pazo song) it is **Save as…**. **File (≡) → Open…** loads a `.tradosong` from any folder, and **Save** then writes back to it.
- **File (≡) → Save as…** opens your system's file window, starting in `Valongo Audio/Trado/Songs/`; the new file becomes the current song. Songs in that folder show in **Presets**. Description, genre, use, energy `1–5`, BPM and feel tags, which drive the **Presets** filters, are in **File (≡) → Song info…**.
- **Presets → Save as…** is the same command as in the File menu.
- **Portable and kit-independent:** every `.tradosong` embeds the styles its recipes use and maps hits by **Piece** role (or row name if unmapped), never hardcoding your DAW kit's MIDI notes. If you open a 16-row song on an 8-row kit, unmapped instruments stay silent without being lost when you re-save.

### Inside a `.tradosong` file (JSON format)

A `.tradosong` is a JSON text file you can write or edit yourself: a `name` and an ordered `parts` list of 1–32 sections. Each part sets its length in steps (`length`), how many bars it plays in Song Mode (`bars`), and its hits (`rows`), a Drummer `recipe`, or both. `bpm` is only a label in the browser: Trado follows the tempo and time signature of the DAW. For meters other than 4/4, use `rows`.

For every field, see the [song schema](https://github.com/valongo-audio/trado-casal/blob/main/docs/song.schema.json), the [Drummer style schema](https://github.com/valongo-audio/trado-casal/blob/main/docs/style.schema.json), and the [Pazo CLI reference](https://valongoaudio.com/docs/pazo/#mcp-tools-and-cli-reference).

## Note maps

Open **Settings (gear) → MIDI OUT → Note map** to match Trado's rows, MIDI notes, and drum roles to your drum instrument. Trado carries over existing steps by **Piece** role when switching maps and warns before removing any row that contains steps.

| Factory note map | Target drum instrument |
| --- | --- |
| **General MIDI** | Default 14-row GM layout; works with standard GM kits. |
| **Reza** | Valongo Audio Reza, one row per voice (16 rows). |
| **Logic Drum Kit Designer** | Apple Logic Pro Drum Kit Designer, with its **Input Mapping** set to **GM**. |
| **BFD (BFD Player)** | BFD Player default keymap. |
| **Groove Agent** | Steinberg Groove Agent / Groove Agent SE (24 rows with extra articulations). |
| **MODO DRUM** | IK Multimedia MODO DRUM (18 rows covering all 21 Drummer roles). |
| **MY DRUM CORE** | MY DRUM CORE default map (13 mapped rows). |
| **Tekno** | Tekno 18-voice layout. |
| **Drumazon 2 / TR-909** | D16 Drumazon 2 and classic TR-909 maps. |
| **TR-808** | Classic TR-808 layout including cowbell. |

- **Channel:** defaults to MIDI channel `1` (many GM kits listen on channel `10`). Set it under **MIDI OUT → Channel**, or override per row with **Chan** on the **Tracks** page.
- **Roles (`Piece`):** right-click any row strip → **Piece** to assign its Drummer role. Some maps assign multiple roles to one row so a smaller kit covers all song parts.
- **Custom kits (Drum Rack, Bitwig Drum Machine, Impact XT, Battery, Kontakt):** edit the MIDI notes on each row strip, then choose **Note map → Save the current notes and channel as a note map…** so it appears under **Your note maps**. To add an existing XML map, open **File (≡) → Open folder → Note maps**, drop it in, and select it. You can also let Pazo build and verify an XML map from a screenshot of your pads — see [Pazo User Guide — Custom XML note maps](https://valongoaudio.com/docs/pazo/#custom-xml-note-maps).
- You can also switch maps from **Kit** in the Drummer view. Applying a note map is undoable with `Cmd+Z`. Every new Trado instance opens with the last note map you selected.

## Import and export MIDI

- **Drag out to DAW:** drag **Part** (selected part) or **Song** (full arrangement in sequence) from the top bar's export control directly onto your drum track's DAW timeline.
- **Save `.mid` files:** click **Part** or **Song**, or open the dropdown / **File (≡) → Export .mid** for **Active part**, **Whole song**, **All parts to folder…**, and **Custom…**. **Custom…** sets the bars per part and the tempo. Toggle **Include muted tracks** if you want muted/non-soloed rows included.
- **What gets exported** is the performance with its swing, humanization, chance, conditions, repeats, flams, offsets, track levels, note lengths, choke, and per-track timing. Export uses the last host tempo (120 BPM fallback) unless you specify a tempo in **Custom…**. CC lanes stay in the DAW project. **Whole song** is rendered as **Song** mode plays it from bar 1, so humanization, chance, conditions and tracks with their own length follow the position in the song; a single part starts from its own bar 1. Turn **Sync** off in Trado when auditioning the exported clip on its own.
- **Import `.mid`:** use **File (≡) → Import a .mid into this part…** or drop a `.mid` or `.midi` file onto Trado. Notes match the current note map first, then General MIDI roles, quantize to the nearest sixteenth, and fill up to 4 bars (stronger velocity wins if two hits share a cell). `Cmd+Z` restores the previous cells.

## Sync, MIDI input and automation

![Trado Settings panel showing MIDI OUT, MIDI IN, SONG Loop/Song and Pazo Link toggles, and Display Zoom](img/trado-settings.png)

*Settings (gear icon): MIDI output channel and note map, MIDI input control notes, Song Mode and Pazo Link toggles, and UI Zoom.*

**Sync** locks Trado to the DAW transport. Turn **Sync** off when playing back MIDI clips already exported or recorded onto the track (or automate **Sync** to switch between live Trado grooves and printed MIDI sections). In Logic Pro, **Trado MIDI** passes incoming MIDI straight through when **Sync** is off; with **Sync** and MIDI input enabled, it consumes mapped pads and control notes and passes everything else through.

### MIDI input

Open **Settings → MIDI IN**. **Enabled** is on by default. Choose **Omni** or a specific **Channel** and set **Base note** (default MIDI note `52`, `E2` in Trado).

| Incoming note | Result |
| --- | --- |
| A row's assigned MIDI note | Trigger that pad at incoming velocity regardless of mute/solo (takes priority over control notes). |
| `Base + 0–13` | Toggle mute on rows `1–14`. |
| `Base + 14` | Restart the pattern from step 1. |
| `Base + 15–46` | Select parts `1–32` using the part switch mode. |
| `Base + 47` / `+ 48` | Transpose output down or up a semitone (within `±24`). |

Live transpose resets when reopening a project. Pads, auditions, and exported MIDI always use untransposed notes. To confirm that your DAW is sending MIDI to Trado, point at a **MIDI IN** control and watch **Host events** on the right of Settings: the count goes up with every message.

### Host automation

Trado exposes **37 automatable parameters** to your DAW:

| Scope | Parameters |
| --- | --- |
| **Global** | **Sync**, **Active Part** (`1–32`), **Generate Density** (`0–100%`). |
| **Selected part** | **Swing**, **Humanize Velocity**, **Humanize Timing**, **Accent Velocity**. |
| **Rows 1–14** | **Mute 1–14** and **Solo 1–14**. |
| **Playing Drummer part** | **Drummer Complexity** and **Drummer Intensity** (`0–100%`). Rewrite the unlocked steps as the song plays, even with Trado's window closed. Locked cells and rows, and manual parts, stay as they are. These changes are not in the undo history. |

#### Use cases

- **Independent dynamics across Trado and Casal:** Pazo Link syncs songs, chords, and part switches, while **Drummer Complexity** and **Drummer Intensity** stay independent per track. Automating them from your DAW lets drums, bass, and chords build on their own schedule (for example, pushing Casal's bass intensity up two bars before Trado climbs into a crash-heavy chorus), anchored to your arrangement timeline.
- **Keep a locked anchor while the groove evolves:** Lock your kick (`BD`) or snare (`SD`) row and automate **Drummer Complexity** / **Drummer Intensity** across a pre-chorus. Trado rewrites the rest of the kit around your locked hits without overwriting them.
- **Mix live grooves with printed MIDI:** Automate **Sync** off on sections where you dragged out and hand-edited a MIDI clip, and back on for live Drummer sections.
- **Drops and breakdowns without new parts:** Automate **Mute 1–14** (for example, muting `BD` for the last two bars before a drop) or raise **Swing** / **Accent Velocity** on a bridge.
- **Move multiple instances together when needed:** If you want one control to steer Trado and several Casal instances at once, link their `Complexity` and `Intensity` parameters through your DAW's macro or parameter-linking tools (such as **Macro Controls** in Fender Studio Pro 8 or **Parameter Modulation / Link** in REAPER).

#### Reference example: Fender Studio Pro 8

1. **Touch-record live:** Open Trado, set the device automation mode to **Touch** (or **Latch**), start playback, and drag the XY pad. Studio Pro creates **Drummer Complexity** and **Drummer Intensity** lanes automatically. (Remember that Studio Pro only processes FX inserts while the transport is running.)
2. **Draw lanes manually:** Press `A` on the track (or click **Show Automation**), open the parameter menu (`Display: Off`), choose **Add/Remove…**, and add **Drummer Complexity** and **Drummer Intensity** to draw curves directly on the timeline.
3. **Link Trado and Casal with Macro Controls:** Open the **Macro Controls** panel on your track or Multi Instrument / FX Chain, map `Complexity` from each Trado/Casal instance to Macro X and `Intensity` to Macro Y, and automate the single Macro XY pad.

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
| **MorningDAW** | Expose **Drummer Complexity** / **Drummer Intensity** on the track's automation lane. | — |

<span id="daw-integrations-optional-experimental"></span>
<span id="daw-integrations-optional-alpha"></span>

## Working with a DAW MCP server

If your DAW has an MCP server connected to your AI app, Pazo can use it to add the Trado track, place Trado in front of your drum instrument and route it, then write into Trado over Link as usual. Pazo neither bundles nor depends on any DAW MCP server. See [how Pazo works with a DAW MCP server](https://valongoaudio.com/docs/pazo/#working-with-a-daw-mcp-server) and the [list of DAW MCP servers](https://valongoaudio.com/docs/daw-mcp-servers/).

## Pazo

Connect your own AI app (Claude, Codex, LM Studio and others) to **Pazo**, the free local MCP server and CLI, to develop editable drum arrangements in conversation, then shape them directly in Trado. Ask for music the way you would brief a drummer or a producer:

- **A full drum song.** *"Write a 118 BPM indie song in Song Mode: 4-bar intro on hat and rim, tight verses, a snare build into an open-hat chorus, a half-time bridge and a 1-bar tom fill."* Pazo writes a validated `.tradosong` you open with **File (≡) → Open…**.
- **A feel you can keep playing.** Describe an era or a drummer's pocket and get a custom Drummer `.style` that still moves on the XY pad and with Reroll.
- **Your kit, mapped.** Share a screenshot of your Drum Rack or Battery pads and Pazo stages a verified note map under **Your note maps**.
- **The rest of the band.** Chords, bass, arps and melodies in Casal that follow your drums part by part, and original Vital and Surge XT presets to play them. Add the tracks you want in your DAW, and Pazo fills the open Trado, Casal and Reza instances live.
- **Changes while you listen.** With **Settings → SONG → Pazo Link** on, ask for ghost notes in part 2 or a fill before the chorus while your DAW keeps playing. Your hand edits are never overwritten, and **Cmd-Z** undoes.

To get started, follow the [Pazo installation guide](https://valongoaudio.com/docs/pazo/#requirements-and-install) (`pazo setup`) and try the [example prompts](https://valongoaudio.com/docs/pazo/#example-prompts). Live editing in detail: [Pazo User Guide — Live DAW editing with Pazo Link](https://valongoaudio.com/docs/pazo/#live-daw-editing-with-pazo-link).

## Recipes

### 1. Adapt Trado to any custom drum kit

1. Open **Settings → MIDI OUT → Note map** and pick your instrument's factory map if listed.
2. For pad-by-pad samplers (Ableton Drum Rack, Bitwig Drum Machine, Impact XT), click each row's note field and type the matching note (`C1`, `D1`, `F#1`, or MIDI number `0–127`), auditioning each row via its drum icon.
3. Set **MIDI OUT → Channel** if your kit listens on channel `10` (or another channel).
4. Choose **Note map → Save the current notes and channel as a note map…** so every future project opens ready to play.

### 2. Turn a stiff grid into a living groove

1. Open a **Velocity** sub-row on `CH`, switch its header to **Draw lane (tall)**, and sketch a gentle accent wave across the bar.
2. Add two ghost snares on `SD` (steps 8 and 10) at velocity `~35` and set their **Chance** to `60%`.
3. In **Groove**, set **Swing** `56%`, **Humanize velocity** `6`, and **Humanize timing** `3 ms`.
4. In **Tracks**, nudge `SD` **Offset** to `+12 ms` (laid-back) and `CH` **Offset** to `−5 ms` (forward push).

### 3. Build a 4-bar fill inside a 1-bar pattern

1. Keep your 16-step groove on `BD`, `SD`, and `CH`.
2. Add tom hits on steps 13–16 of `Tom H`, `Tom LM`, and `Tom LF`.
3. Switch to **Condition** mode and set those tom hits to **4 of 4** — they stay silent on bars 1–3 and fire automatically as a turnaround every fourth bar.
4. Put a **Crash** on step 1 with **First lap** (or **1 of 4**) to punctuate the downbeat after the fill.

### 4. Polyrhythmic percussion and Euclidean techno

1. Select `RS` or a percussion row and open **Generate → Euclid**. Raise **Hits** to `5` (or `7`) and nudge **Rot** until it locks against your kick.
2. Open the **Tracks** page and drag that row's **Steps** column down to `7` (or `12` at `1/8T` Rate). The pattern now shifts phase across the 16-step beat for a hypnotic, non-repeating groove.

### 5. Make Drummer play around your own kick

1. Switch to **Drummer** view and pick a style.
2. In **Sequencer**, click your custom kick pattern on the `BD` row; then return to **Drummer** and lock the **Kick** card (padlock).
3. Drag the **XY pad** or click **Reroll**. Drummer keeps your `BD` untouched and adapts snare, hats, and fills around it. The box beside **Reroll** shows how many rows are locked; hover it to see which ones.

## Troubleshooting

### No sound

In **Sequencer** view, check the two small lights at the far right of the grid bar (**blocks** and **MIDI**):

| `blocks` | `MIDI` | Likely cause & fix |
| --- | --- | --- |
| Dark | Dark | The DAW is not processing the plug-in. Start the transport, verify the track/plug-in is enabled, and check that Studio Pro's transport is running. |
| Lit | Dark | Trado is running but not firing notes. Turn **Sync** on, check that the active part has enabled steps with > 0% Chance and **Always**, and check **M** / **S** (including hidden rows on the **Tracks** page). |
| Lit | Flashes | Trado is sending MIDI. Check that the drum track is monitoring Trado, a kit is loaded, and the output **Note map** and **Channel** match the kit. Click a track icon to audition. |

- **Only some hits are missing:** check track **Steps** length, **Chance**, **Condition**, and **Piece** role mapping. If Drummer skips a row, check its track lock, Drummer part lock, cell locks, and whether the chosen style uses that piece at the current XY position.
- **Choke or Note length has no audible effect:** verify that your drum instrument responds to MIDI Note-Off. One-shot pads play the entire sample regardless of note length or choke note-offs.

Drummer warnings use kit card names, such as **Kick**. A repair button appears only when there is one clear correction. Clicking it changes only that cause and adds one undo step. Showing a warning changes nothing. Unsupported lengths, missing styles, and ambiguous hat choke groups need your choice and have no repair button.

### What gets saved

- **DAW project** saves the entire part bank, selection, rows and routing, mute/solo, CC lanes, per-part Groove and Rate, recipes, Sync, MIDI input, switch mode, and Song/Loop state.
- **`.tradosong` file** saves all parts, embedded recipe styles, step data, Groove/Rate/bar counts, and musical track settings. Keep your DAW project for kit routing and CC lanes.
- Undo history, the visible grid page, unfolded sub-rows, the selection, and Generate slider positions are not saved.

### Limits

- Up to **32 tracks**, **32 parts**, **64 steps per part**, and **4 CC lanes**. Drummer writes 16, 32, or 64 steps in 4/4 at sixteenth-note resolution.
- MIDI import accepts beat-timed files up to `4 MB`, quantized to sixteenth notes up to 4 bars.

## Keyboard shortcuts

Click the grid to give Trado keyboard focus. Your DAW may intercept some shortcuts; use the on-screen controls or the **Edit** menu whenever the host reserves a key.

| Shortcut | Action |
| --- | --- |
| `Cmd+Z` / `Cmd+Shift+Z` | Undo / redo. On Windows and Linux, `Ctrl` in place of `Cmd` throughout |
| `Cmd+C` / `Cmd+X` / `Cmd+V` | Copy / cut / paste |
| `Cmd+D` | Duplicate selected steps |
| `Cmd+A` | Select all steps on the current track |
| `Delete` / `Backspace` | Clear the selection or track |
| `Esc` | Clear the selection or close the open view |
| `M` / `S` | Toggle mute / solo on the selected track, in Sequencer view |
| `Cmd+Up` / `Cmd+Down` | Select the previous / next part |
| `Cmd+Left` / `Cmd+Right` | Load the previous / next filtered style in Drummer view |

On the **Tracks** and **CC** pages, undo/redo, mute/solo and part navigation work too; the copy, selection and clear shortcuts belong to the step grid.
