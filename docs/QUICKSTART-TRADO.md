# Trado quick start

Get your first beat playing in about three minutes once Trado is installed. You'll need a Mac, one of the DAWs below and a drum instrument with a kit loaded. Trado sends the notes and your instrument makes the sound. The Drummer, Song Mode and MIDI export work with this setup alone.

## 1. Connect Trado to your drum instrument

Double-click **`Trado-Casal-macOS-beta14.pkg`** to install the signed and notarized Universal (`arm64` + `x86_64`) VST3 plug-in, AU MIDI FX plug-in, and Pazo local helpers into `/Library/Audio/Plug-Ins/` and `/Library/Application Support/Valongo Audio/`. Untick **Pazo — AI assistant** if you only want the plug-ins. Restart your DAW (and rescan plug-ins if needed). A manual install from source puts `Trado.vst3` in `~/Library/Audio/Plug-Ins/VST3` or `Trado MIDI.component` in `~/Library/Audio/Plug-Ins/Components` for Logic Pro and UA LUNA.

### Logic Pro

1. Create a **Software Instrument** track and load your drum instrument.
2. On that same channel strip, open the **MIDI FX** slot above the instrument and choose **Audio Units → Valongo Audio → Trado MIDI**.
3. If the AU is missing, open Logic Pro's **Plug-in Manager**, select **Trado MIDI** and choose **Reset & Rescan Selection**.

### UA LUNA

1. Create an **Instrument** track and load your drum instrument.
2. Open the **MIDI FX** slot above the instrument and choose **Trado MIDI**.

### Bitwig Studio

1. Create an instrument track and add **Trado** (VST3) as its first device.
2. Add **Drum Machine** with a kit loaded, or your drum instrument, immediately after Trado on the same track.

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
2. Create a separate instrument track with your drum instrument. Set its MIDI input to **Trado / MIDI out 1** and enable input monitoring.
3. Keep the transport running when checking the routing or auditioning rows in Trado.

### Ableton Live 12

1. Add **Trado** (VST3) to a MIDI track. Load your drum instrument on a second MIDI track.
2. On the drum track, choose the Trado track in the upper **MIDI From** chooser and **Trado** in the lower chooser.
3. Set **Monitor** to **In** on the drum track.

## 2. Make a beat and arrange it

1. Open Trado, turn **Sync** on and start your DAW's transport. Select **Drummer**, click the style selector, choose a factory style and click **Done**.
2. Move the XY pad right for a more complex pattern or up for a harder feel. The Drummer writes editable steps into the selected part. If the wrong drums fire, use the gear icon to set **MIDI OUT → Note map** for your kit, or match the row notes to its pads.
3. For an arrangement, choose **≡ (File) → New song**, pick a structure such as **Verse / Chorus**, then click **Create song**. Use **+ Part** on the song bar to add parts. In the gear panel, under **SONG**, set **Loop | Song** to **Song**. Trado plays each part for its set number of bars, then moves to the next and wraps back to the first.

## 3. Drag MIDI into your DAW

Drag **Part** or **Song** from the **.mid** control in Trado's top bar onto your drum instrument track in the DAW timeline. **Part** exports the selected part and **Song** exports the full arrangement. You can also save a MIDI file from **≡ (File) → Export .mid** and import it into your DAW. Turn **Sync** off to hear the exported clip on its own.

## Pair Trado with Pazo

Trado is a complete, independent sequencer on its own. Pair it with [Pazo](https://valongoaudio.com/pazo/) — its local AI MCP server and CLI — to generate multi-part `.tradosong` arrangements, author custom Drummer styles, and iterate live inside your open DAW:

1. Install Trado with the macOS `.pkg` installer (which installs the VST3, AU MIDI FX, and local Pazo bridge automatically).
2. Install Pazo and run `pazo setup --profile trado`, then verify with `pazo --profile trado doctor`.
3. Enable **Settings → SONG → Pazo Link** in Trado for live DAW editing, or load generated songs with **≡ (File) → Import song from file...** / **Import song from clipboard**.

[Trado user guide](https://valongoaudio.com/docs/trado/) · [Pazo user guide](https://valongoaudio.com/docs/pazo/) · [Reza user guide](https://valongoaudio.com/docs/reza/)
