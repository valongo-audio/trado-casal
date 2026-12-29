# Plug-in checks (macOS)

Loads the built VST3s of Trado, Casal and Reza in a minimal host and checks what a user would notice: they sound, they
follow the host's transport, they leave no hanging notes, a saved project comes back as it was (also one saved by the
previous version), and Casal follows Trado over Link.

It does not look at the editor, at the Audio Unit versions or at any particular DAW.

```sh
tools/plugin-check/plugin-check.sh <folder with the three .vst3> <JUCE source folder> [previous version's .pkg]
```

Without a previous package the comparison with it is reported as skipped. The script builds the `plugin_check` target
(`TRADO_BUILD_PLUGIN_CHECK=ON`) and runs it through CTest, one process per subject. Each gets an empty `HOME` and a Link
segment of its own, so a run does not touch your session, songs or kits.
