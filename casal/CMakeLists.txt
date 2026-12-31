# Casal is a melodic polyrhythmic MIDI sequencer.
# Own folder inside the Trado repo; shared code lives in common/ (moved there from Source/ when Casal first needs it, never copied).
# Same two-format scheme as Trado:
# - Casal (VST3): audio FX, stereo pass-through, MIDI in and out. Deliberately NOT IS_MIDI_EFFECT (as Trado).
# - Casal MIDI (AU, Logic's MIDI FX slot): IS_MIDI_EFFECT TRUE, no audio. Plugin codes Csal and Csam.
juce_add_plugin(Casal
    COMPANY_NAME                "Valongo Audio"
    BUNDLE_ID                   "com.valongoaudio.casal"
    PRODUCT_NAME                "Casal"
    PLUGIN_NAME                 "Casal"
    DESCRIPTION                 "Melodic polyrhythmic step sequencer (FX that emits MIDI)"
    PLUGIN_MANUFACTURER_CODE    Vlng
    PLUGIN_CODE                 Csal
    FORMATS                     VST3
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     ${VALONGO_COPY_PLUGINS}
)

set(CASAL_PLUGINS Casal)
if(APPLE) # AU exists only on macOS
    juce_add_plugin(CasalMIDI
        COMPANY_NAME                "Valongo Audio"
        BUNDLE_ID                   "com.valongoaudio.casal.midi"
        PRODUCT_NAME                "Casal MIDI"
        PLUGIN_NAME                 "Casal MIDI"
        DESCRIPTION                 "Melodic polyrhythmic step sequencer (MIDI FX)"
        PLUGIN_MANUFACTURER_CODE    Vlng
        PLUGIN_CODE                 Csam
        FORMATS                     AU
        IS_SYNTH                    FALSE
        IS_MIDI_EFFECT              TRUE
        NEEDS_MIDI_INPUT            TRUE
        NEEDS_MIDI_OUTPUT           TRUE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD     ${VALONGO_COPY_PLUGINS}
    )
    list(APPEND CASAL_PLUGINS CasalMIDI)
endif()

# Casal's musical data (casal/data/**/*.json) embedded into a generated header (C3).
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/CasalEmbed.cmake)
set(CASAL_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
casal_generate_data(${CMAKE_CURRENT_SOURCE_DIR}/data ${CASAL_GENERATED_DIR}/casal_data.h)

foreach(plugin IN LISTS CASAL_PLUGINS)
    target_sources(${plugin} PRIVATE
        src/CasalState.h
        src/CasalStarter.h
        src/CasalAudition.h
        src/CasalMidiBind.h
        src/CasalPalette.h
        src/CasalPaletteView.h
        src/CasalPattern.h
        src/CasalScale.h
        src/CasalChords.h
        src/CasalMusicData.h
        src/CasalProgressions.h
        src/CasalFigures.h
        src/CasalStyles.h
        src/CasalLibrary.h
        src/CasalDataFiles.h
        src/CasalUserData.h
        src/CasalSynthProfiles.h
        src/CasalAdvance.h
        src/CasalImport.h
        src/CasalGenerator.h
        src/CasalGeneratorService.h
        src/CasalHostParameters.h
        src/CasalNames.h
        src/CasalCapture.h
        src/CasalCaptureQueue.h
        src/CasalExport.h
        src/CasalCycle.h
        src/CasalGeneratePad.h
        src/CasalMenuButton.h
        src/CasalPreset.h
        src/CasalHarmony.h
        src/CasalChordLane.h
        src/CasalEngine.h
        src/CasalFreeClock.h
        src/CasalLookAndFeel.h
        src/CasalComposeWidgets.h
        src/CasalLaneView.h
        src/CasalLink.h
        src/CasalPeers.h
        src/CasalTrackRoles.h
        src/CasalProcessor.h
        src/CasalProcessor.cpp
        src/CasalEditor.h
        src/CasalEditor.cpp
        src/CasalCellData.h
        src/CasalCellCard.h
        src/CasalSongView.h
        src/CasalNewSong.h
        src/CasalNewSongSheet.h
        src/CasalBrowser.h
        src/CasalBrowser.cpp
        ${CMAKE_SOURCE_DIR}/common/WindowLayer.h
        ${CMAKE_SOURCE_DIR}/common/WindowPalette.h
        ${CMAKE_SOURCE_DIR}/common/WindowLayer.cpp
        ${CMAKE_SOURCE_DIR}/common/SongBar.h
        ${CMAKE_SOURCE_DIR}/common/SongStructures.h
        ${CMAKE_SOURCE_DIR}/common/SongCompanion.h
        ${CMAKE_SOURCE_DIR}/common/NewSongSheet.h
        ${CMAKE_SOURCE_DIR}/common/PartMenuItem.h
        ${CMAKE_SOURCE_DIR}/common/SongBarView.h
        ${CMAKE_SOURCE_DIR}/common/PartRepeat.h
        ${CMAKE_SOURCE_DIR}/common/BrowserFilter.h
        ${CMAKE_SOURCE_DIR}/common/HostParamMath.h
        ${CMAKE_SOURCE_DIR}/common/HostParamWatch.h
    )

    # src for its own headers; common/ for the code shared with Trado. Never Trado's Source/.
    target_include_directories(${plugin} PRIVATE src ${CMAKE_SOURCE_DIR}/common ${CASAL_GENERATED_DIR})

    target_compile_definitions(${plugin} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
    )

    target_link_libraries(${plugin}
        PRIVATE
            juce::juce_audio_processors
            juce::juce_gui_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
    )
endforeach()

valongo_guard_stack_frames() # root CMakeLists: source properties apply per directory

# Tests: same harness as Trado (common/check.h, no framework), own executable, same option.
if(TRADO_BUILD_TESTS)
    add_executable(casal_tests
        ${CMAKE_SOURCE_DIR}/common/test_main.cpp
        tests/test_casal_state.cpp
        tests/test_casal_link.cpp
        tests/test_casal_free_clock.cpp
        tests/test_casal_active_part.cpp
        tests/test_casal_harmony_link.cpp
        tests/test_casal_engine.cpp
        tests/test_casal_chords.cpp
        tests/test_casal_follow.cpp
        tests/test_casal_music_data.cpp
        tests/test_casal_progressions.cpp
        tests/test_casal_figures.cpp
        tests/test_casal_chordname.cpp
        tests/test_casal_chordanalysis.cpp
        tests/test_casal_styles.cpp
        tests/test_casal_import_midi.cpp
        tests/test_casal_song.cpp
        tests/test_casal_song_processor.cpp
        src/CasalProcessor.cpp
        tests/test_casal_song_mode.cpp
        tests/test_casal_browser.cpp
        tests/test_casal_undo.cpp
        tests/test_casal_song_templates.cpp
        tests/test_casal_library.cpp
        tests/test_casal_userdata.cpp
        tests/test_casal_synth_profiles.cpp
        tests/test_casal_user_save.cpp
        tests/test_casal_chord_steps.cpp
        tests/test_casal_advance.cpp
        tests/test_casal_generator.cpp
        tests/test_casal_capture.cpp
        tests/test_casal_export.cpp
        tests/test_casal_cycle.cpp
        tests/test_casal_preset.cpp
        tests/test_casal_portable.cpp
        tests/test_casal_factory_content.cpp
        tests/test_casal_voice_lock.cpp
        tests/test_casal_host_params.cpp
        tests/test_casal_borrowed_chords.cpp
        tests/test_casal_audition.cpp
        tests/test_casal_palette.cpp
        tests/test_casal_compose.cpp
        tests/test_casal_chord_edit.cpp
        tests/test_casal_peers.cpp
        tests/test_casal_track_roles.cpp
        tests/test_casal_new_song.cpp
        tests/test_casal_midi_bind.cpp
        tests/test_casal_window_size.cpp
        tests/test_casal_selector.cpp
        tests/test_casal_field_list.cpp
        tests/test_casal_cell_data.cpp
        tests/test_casal_preview.cpp
        tests/test_casal_starter.cpp
    )
    target_include_directories(casal_tests PRIVATE src ${CMAKE_SOURCE_DIR}/common ${CASAL_GENERATED_DIR})
    target_compile_definitions(casal_tests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0
        CASAL_DOCS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/docs")
    target_compile_definitions(casal_tests PRIVATE
        JucePlugin_Name="Casal"
        JucePlugin_IsMidiEffect=0
        JucePlugin_WantsMidiInput=1
        JucePlugin_ProducesMidiOutput=1
        JucePlugin_IsSynth=0
        CASAL_PROCESSOR_NO_EDITOR=1)
    target_link_libraries(casal_tests PRIVATE juce::juce_audio_processors_headless)
    add_test(NAME casal_tests COMMAND casal_tests)

    # stress test of a part rewritten with Pattern::load while the engine plays it (two threads, 10^6 blocks; its own binary).
    add_executable(casal_part_tear
        ${CMAKE_SOURCE_DIR}/common/test_main.cpp
        tests/stress_casal_part_tear.cpp
    )
    target_include_directories(casal_part_tear PRIVATE src ${CMAKE_SOURCE_DIR}/common ${CASAL_GENERATED_DIR})
    target_compile_definitions(casal_part_tear PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(casal_part_tear PRIVATE juce::juce_core juce::juce_audio_basics)
    add_test(NAME casal_part_tear COMMAND casal_part_tear)
    # Pattern::load publishes a whole part: its three passes must count 0 parts torn.

    # Full CasalProcessor::processBlock zero-allocation test and headless host simulator (C112, mirrors trado_processor_tests).
    add_executable(casal_processor_tests
        ${CMAKE_SOURCE_DIR}/common/test_main.cpp
        tests/test_casal_processor_noalloc.cpp
        src/CasalProcessor.cpp
    )
    target_include_directories(casal_processor_tests PRIVATE src ${CMAKE_SOURCE_DIR}/common ${CMAKE_SOURCE_DIR}/tools ${CASAL_GENERATED_DIR}) # tools: pazo_link.h (E78.3)
    target_compile_definitions(casal_processor_tests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JucePlugin_Name="Casal"
        JucePlugin_IsMidiEffect=0
        JucePlugin_WantsMidiInput=1
        JucePlugin_ProducesMidiOutput=1
        JucePlugin_IsSynth=0
        CASAL_PROCESSOR_NO_EDITOR=1
    )
    target_link_libraries(casal_processor_tests PRIVATE juce::juce_audio_processors)
    add_test(NAME casal_processor_tests COMMAND casal_processor_tests)
endif()

# Reads a song as "Import song from clipboard" does and prints what it plays (development only): casal/tools/check_song.cpp.
if(TRADO_BUILD_TESTS)
    add_executable(casal_check_song EXCLUDE_FROM_ALL tools/check_song.cpp)
    target_include_directories(casal_check_song PRIVATE src ${CMAKE_SOURCE_DIR}/common ${CASAL_GENERATED_DIR})
    target_compile_definitions(casal_check_song PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(casal_check_song PRIVATE juce::juce_core juce::juce_audio_basics)
endif()

# The MIDI every factory song plays, as a regression test: casal/tools/song_reference.cpp.
#   build/casal/casal_song_reference casal/tests/reference                     (compares; exit 1 if anything differs)
#   build/casal/casal_song_reference --update-reference casal/tests/reference  (regenerates, in the same commit as the song change)
if(TRADO_BUILD_TESTS)
    add_executable(casal_song_reference tools/song_reference.cpp)
    target_include_directories(casal_song_reference PRIVATE src ${CMAKE_SOURCE_DIR}/common ${CASAL_GENERATED_DIR})
    target_compile_definitions(casal_song_reference PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
    target_link_libraries(casal_song_reference PRIVATE juce::juce_core juce::juce_audio_basics)
    add_test(NAME casal_song_reference COMMAND casal_song_reference ${CMAKE_CURRENT_SOURCE_DIR}/tests/reference)
endif()

# UI snapshot tool (development only, never part of a plugin): draws Casal's editor to PNG, like Trado's trado_ui_snapshot.
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADO_BUILD_UI_SNAPSHOT=ON
#   cmake --build build --target casal_ui_snapshot && build/casal/casal_ui_snapshot build/snapshots
if(TRADO_BUILD_UI_SNAPSHOT AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/ui_snapshot.cpp")
    add_executable(casal_ui_snapshot tools/ui_snapshot.cpp src/CasalProcessor.cpp src/CasalEditor.cpp src/CasalBrowser.cpp ${CMAKE_SOURCE_DIR}/common/WindowLayer.cpp)
    target_include_directories(casal_ui_snapshot PRIVATE src ${CMAKE_SOURCE_DIR}/common ${CASAL_GENERATED_DIR})
    target_compile_definitions(casal_ui_snapshot PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        CASAL_UI_SNAPSHOT=1 JUCE_MODAL_LOOPS_PERMITTED=1 # a bounded message loop, for the answer of a menu
        JucePlugin_Name="Casal" JucePlugin_IsMidiEffect=0 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=1 JucePlugin_IsSynth=0)
    target_link_libraries(casal_ui_snapshot PRIVATE juce::juce_audio_processors juce::juce_gui_basics
                          juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
