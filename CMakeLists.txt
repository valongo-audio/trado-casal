cmake_minimum_required(VERSION 3.22)

# macOS: x86_64 for local builds; CI and releases build Universal with
# -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" (make build-universal, D154).
# Must be set BEFORE project(). Not FORCEd.
set(CMAKE_OSX_ARCHITECTURES "x86_64" CACHE STRING "Build architecture")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")

project(Trado VERSION 1.0.0 LANGUAGES C CXX)

# A release supplies the suite tag at build time; unlabelled development builds
# use 0.9.0 and must not be mistaken for a published beta.
set(VALONGO_RELEASE_TAG "$ENV{VALONGO_RELEASE_TAG}")
if(VALONGO_RELEASE_TAG STREQUAL "")
    set(PROJECT_VERSION "0.9.0")
elseif(VALONGO_RELEASE_TAG MATCHES "^v?1\\.0\\.0-beta\\.([1-9][0-9]*)$")
    set(_valongo_beta "${CMAKE_MATCH_1}")
    if(_valongo_beta GREATER 255)
        message(FATAL_ERROR "Beta number exceeds the Audio Unit version limit")
    endif()
    set(PROJECT_VERSION "0.9.${_valongo_beta}")
else()
    message(FATAL_ERROR "Invalid VALONGO_RELEASE_TAG: ${VALONGO_RELEASE_TAG}")
endif()
message(STATUS "Valongo plug-in version: ${PROJECT_VERSION}")


set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(VALONGO_COPY_PLUGINS "Copy built plug-ins to the user plug-in directories" ON)

# --- Windows and Linux (before JUCE, so its modules get the same flags) ------
if(MSVC)
    # Static C runtime: the plug-ins run on a clean PC, without the Visual C++ redistributable.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    # Not for the resource compiler (JUCE generates .rc files), which rejects these.
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8;/bigobj>" "$<$<COMPILE_LANGUAGE:CXX>:/permissive-;/Zc:__cplusplus>")
    add_compile_definitions(NOMINMAX _USE_MATH_DEFINES)
    # .pdb files for Release too (M1-33.10): tools/win-installer/archive_pdbs.py keeps them; the installer never ships them.
    # /Z7 keeps the debug information in each object file, so that a compiler cache can store it (/Zi shares one .pdb
    # between objects). The linker writes the same .pdb next to each binary.
    add_compile_options("$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/Z7>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG:FULL>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>")
endif()
if(UNIX AND NOT APPLE)
    include(CheckSymbolExists)
    check_symbol_exists(shm_open "sys/mman.h" VALONGO_SHM_OPEN_IN_LIBC) # the Link bus; librt before glibc 2.34
    if(NOT VALONGO_SHM_OPEN_IN_LIBC)
        link_libraries(rt)
    endif()
endif()

# --- JUCE 8 (pinned) ---------------------------------------------------------
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.16-security   # ea77444750de45e036e0279bb0291144bf8e3688
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

include(cmake/ApplyJuceLinuxXdndPatch.cmake)
FetchContent_GetProperties(JUCE SOURCE_DIR _valongo_juce_source_dir)
valongo_apply_juce_linux_xdnd_patch("${_valongo_juce_source_dir}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/juce-linux-xdnd.patch")

include(cmake/EmbedText.cmake)

# Drummer factory styles: styles/**/*.json embedded in a generated header; empty folder = empty factory library.
include(cmake/GenerateFactoryStyles.cmake)
set(TRADO_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
trado_generate_factory_styles("${CMAKE_CURRENT_SOURCE_DIR}/styles" "${TRADO_GENERATED_DIR}/FactoryStyles.h")

# Factory note maps: kits/*.xml (TRADOKIT) embedded the same way; General MIDI is not a file, it comes from the voice table.
include(cmake/GenerateFactoryKits.cmake)
trado_generate_factory_kits("${CMAKE_CURRENT_SOURCE_DIR}/kits" "${TRADO_GENERATED_DIR}/FactoryKits.h")

# Factory songs: songs/factory/*.json embedded the same way; songs/examples is documentation, not embedded.
include(cmake/GenerateFactorySongs.cmake)
trado_generate_factory_songs("${CMAKE_CURRENT_SOURCE_DIR}/songs/factory" "${TRADO_GENERATED_DIR}/FactorySongs.h")

# --- Plugins -----------------------------------------------------------------
# Two plugins from the same sources, one per host role:
# - Trado (VST3, Studio Pro): an audio FX. IS_SYNTH FALSE, NEEDS_MIDI_OUTPUT TRUE, stereo audio passed through untouched.
#   MIDI input plays pads and controls the sequencer. Leave IS_MIDI_EFFECT unset for the VST3.
# - Trado MIDI (AU, Logic's MIDI FX slot): IS_MIDI_EFFECT TRUE, no audio buses, AU type
#   kAudioUnitType_MIDIProcessor (JUCE derives it from IS_MIDI_EFFECT). Own plugin code and bundle id, same state format.
# COPY_PLUGIN_AFTER_BUILD installs to ~/Library/Audio/Plug-Ins/VST3 and ~/Library/Audio/Plug-Ins/Components on macOS.
juce_add_plugin(Trado
    COMPANY_NAME                "Valongo Audio"
    BUNDLE_ID                   "com.valongoaudio.trado"
    PRODUCT_NAME                "Trado"
    PLUGIN_NAME                 "Trado"
    DESCRIPTION                 "TR-style step sequencer (FX that emits MIDI)"
    PLUGIN_MANUFACTURER_CODE    Vlng
    PLUGIN_CODE                 Trdo
    FORMATS                     VST3
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     ${VALONGO_COPY_PLUGINS}
)

set(TRADO_PLUGINS Trado)
if(APPLE) # AU exists only on macOS
    juce_add_plugin(TradoMIDI
        COMPANY_NAME                "Valongo Audio"
        BUNDLE_ID                   "com.valongoaudio.trado.midi"
        PRODUCT_NAME                "Trado MIDI"
        PLUGIN_NAME                 "Trado MIDI"
        DESCRIPTION                 "TR-style step sequencer (MIDI FX)"
        PLUGIN_MANUFACTURER_CODE    Vlng
        PLUGIN_CODE                 Trdm
        FORMATS                     AU
        IS_SYNTH                    FALSE
        IS_MIDI_EFFECT              TRUE
        NEEDS_MIDI_INPUT            TRUE
        NEEDS_MIDI_OUTPUT           TRUE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD     ${VALONGO_COPY_PLUGINS}
    )
    list(APPEND TRADO_PLUGINS TradoMIDI)
endif()

foreach(plugin IN LISTS TRADO_PLUGINS)
    target_sources(${plugin} PRIVATE
        Source/CcLanes.h
        Source/DrumMap.h
        Source/IconId.h
        Source/Pattern.h
        Source/Scheduler.h
        Source/Activity.h
        Source/OfflineRender.h
        Source/Clip.h
        Source/RangeOps.h
        Source/Generate.h
        Source/Undo.h
        Source/NoteNames.h
        Source/NoteMaps.h
        Source/NoteMaps.cpp
        Source/PatternState.cpp
        Source/Presets.cpp
        Source/Library.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
        Source/SongFile.h
        Source/SongFileParse.h
        Source/SongFileParse.cpp
        Source/SongFileValidate.h
        Source/SongFileValidate.cpp
        Source/SongLibrary.h
        Source/SongLibrary.cpp
        Source/SongFileSave.h
        Source/SongFileWrite.h
        Source/SongFileWrite.cpp
        Source/DrummerBatch.h
        Source/Drummer.cpp
        Source/DrummerLive.h
        Source/DrummerService.h
        Source/DrummerPanel.h
        Source/DrummerPanel.cpp
        Source/DrummerWidgets.h
        Source/DrummerPanelDetail.h
        Source/DrummerWidgets.cpp
        Source/StylePicker.h
        Source/StylePicker.cpp
        Source/MidiExport.h
        Source/MidiExport.cpp
        Source/MidiImport.cpp
        Source/MidiInput.h
        Source/MidiThru.h
        common/HostParamMath.h
        common/HostParamWatch.h
        common/DiagLog.h
        Source/HostParameters.h
        Source/PatternState.h
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/EditorParts.cpp
        Source/EditorUndo.cpp
        Source/EditorTimer.cpp
        Source/EditorView.cpp
        Source/EditorMidiFiles.cpp
        Source/EditorPresets.cpp
        Source/EditorRows.cpp
        Source/StepGrid.h
        Source/StepGridDetail.h
        Source/SubRows.h
        Source/TrackColumns.h
        Source/StepRuler.h
        Source/StepGrid.cpp
        Source/StepGridSubRows.cpp
        Source/StepGridTracks.cpp
        Source/StepGridEdit.cpp
        Source/StepGridCommands.cpp
        Source/CcLanesView.h
        Source/CcLanesView.cpp
        Source/StepRuler.cpp
        Source/TopBar.h
        Source/TopBar.cpp
        common/WindowLayer.h
        common/WindowPalette.h
        common/WindowLayer.cpp
        common/PartMenuItem.h
        common/SongBar.h
        common/SongBarView.h
        common/PartRepeat.h
        common/SongStructures.h
        common/SongCompanion.h
        common/NewSongSheet.h
        Source/PopupPanels.h
        Source/PopupPanels.cpp
        Source/BottomPanel.h
        Source/BottomPanel.cpp
        Source/GeneratePanel.h
        Source/GeneratePanel.cpp
        Source/Icons.h
        Source/Icons.cpp
        Source/Theme.h
        Source/Theme.cpp
    )

    target_include_directories(${plugin} PRIVATE Source common ${TRADO_GENERATED_DIR})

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

# --- Unit tests (optional) ---------------------------------------------------
#   cmake -S . -B build -G Ninja -DTRADO_BUILD_TESTS=ON
#   cmake --build build --target trado_tests
#   ctest --test-dir build --output-on-failure
option(TRADO_BUILD_TESTS "Build the unit tests" OFF)

# common/: code shared by Trado (target Trado) and Casal (today the test harness). A file moves here from Source/ the first time Casal needs it;
# Casal never includes Source/.
# Enable testing before Casal registers its tests.
if(TRADO_BUILD_TESTS)
    enable_testing()
endif()
# --- Stack frame guard -----------------------------------------------------------
# A Windows thread has 1 MB of stack. An optimised build fails if a function of the plug-in code takes more than 64 KB:
# keep banks, schedulers and songs on the heap. Clang and GCC only, not Debug (its frames are much bigger). It covers
# our plug-in .cpp files, not JUCE or the tests, and has to be called in every directory that builds them.
# It works because these targets do not use link time optimisation: with -flto, Clang and GCC do not report frames.
function(valongo_guard_stack_frames)
    if(MSVC OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        return()
    endif()
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set(flags -Werror=frame-larger-than=65536)
    else()
        set(flags -Wframe-larger-than=65536 -Werror=frame-larger-than) # Clang ignores the -Werror=...=65536 spelling
    endif()
    file(GLOB sources CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/Source/*.cpp" "${CMAKE_SOURCE_DIR}/casal/src/*.cpp")
    foreach(flag IN LISTS flags)
        set_property(SOURCE ${sources} APPEND PROPERTY COMPILE_OPTIONS "$<$<NOT:$<CONFIG:Debug>>:${flag}>")
    endforeach()
endfunction()
valongo_guard_stack_frames()

add_subdirectory(casal)

# Keep both installed helpers traceable to the same source revision.
execute_process(COMMAND git describe --tags --always --dirty WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE PAZO_HELPER_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT PAZO_HELPER_VERSION)
    set(PAZO_HELPER_VERSION "${PROJECT_VERSION}")
endif()

# pazo-link (E78.2; Casal C136, Trado D144): Pazo's helper over the Link bus, without JUCE. "make build" installs it.
add_executable(pazo_link EXCLUDE_FROM_ALL tools/pazo_link.cpp)
set_target_properties(pazo_link PROPERTIES OUTPUT_NAME pazo-link)
target_compile_features(pazo_link PRIVATE cxx_std_17)
target_include_directories(pazo_link PRIVATE tools common)
target_compile_definitions(pazo_link PRIVATE PAZO_LINK_VERSION="${PAZO_HELPER_VERSION}")

# pazo-midi: the MIDI of a song, played by the real processor without editor or GUI modules. Used by Pazo.
set(PAZO_MIDI_TRADO_SOURCES
    Source/PluginProcessor.cpp
    Source/NoteMaps.cpp
    Source/PatternState.cpp
    Source/Presets.cpp
    Source/Style.cpp
    Source/StyleParse.cpp
    Source/StyleValidate.cpp
    Source/Library.cpp
    Source/Drummer.cpp
    Source/SongFileParse.cpp
    Source/SongFileValidate.cpp
    Source/SongLibrary.cpp
    Source/SongFileWrite.cpp
)
add_executable(pazo_midi EXCLUDE_FROM_ALL tools/pazo_midi.cpp tools/pazo_midi_trado.cpp tools/pazo_midi_casal.cpp ${PAZO_MIDI_TRADO_SOURCES})
set_target_properties(pazo_midi PROPERTIES OUTPUT_NAME pazo-midi)
target_include_directories(pazo_midi PRIVATE Source casal/src common tools ${TRADO_GENERATED_DIR} ${CMAKE_CURRENT_BINARY_DIR}/casal/generated)
target_compile_definitions(pazo_midi PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JucePlugin_Name="Casal"
    JucePlugin_IsMidiEffect=0
    JucePlugin_WantsMidiInput=1
    JucePlugin_ProducesMidiOutput=1
    JucePlugin_IsSynth=0
    TRADO_PROCESSOR_NO_EDITOR=1
    CASAL_PROCESSOR_NO_EDITOR=1
    PAZO_MIDI_VERSION="${PAZO_HELPER_VERSION}"
)
target_link_libraries(pazo_midi PRIVATE juce::juce_audio_processors_headless)

if(TRADO_BUILD_TESTS)
    add_executable(trado_tests
        common/test_main.cpp
        tests/test_pattern.cpp
        tests/test_rows.cpp
        tests/test_rolerows.cpp
        tests/test_rowroles.cpp
        tests/test_rowdata.cpp
        tests/test_scheduler.cpp
        tests/test_tracks.cpp
        tests/test_audition.cpp
        tests/test_notes.cpp
        tests/test_drummap.cpp
        tests/test_noalloc.cpp
        tests/test_cellbits.cpp
        tests/test_valuedraw.cpp
        tests/test_undo.cpp
        tests/test_rangeops.cpp
        tests/test_stepsextend.cpp
        tests/test_clip.cpp
        tests/test_generate.cpp
        tests/test_livegenerate.cpp
        tests/test_choke.cpp
        tests/test_notelen.cpp
        tests/test_flam.cpp
        tests/test_tracklen.cpp
        tests/test_trackswing.cpp
        tests/test_trackchannel.cpp
        tests/test_beatemphasis.cpp
        tests/test_gridscroll.cpp
        tests/test_patterns.cpp
        tests/test_celllock.cpp
        tests/test_offset.cpp
        tests/test_offset_engine.cpp
        tests/test_offset_ui.cpp
        tests/test_parts.cpp
        tests/test_notemaps.cpp
        tests/test_midiimport.cpp
        tests/test_patswitch.cpp
        tests/test_songmode.cpp
        tests/test_activepart.cpp
        tests/test_hostparams.cpp
        tests/test_cclanes.cpp
        tests/test_link_mailbox.cpp
        tests/test_link_bus.cpp
        tests/test_pazo_link.cpp
        tests/test_songbar.cpp
        tests/test_songstructures.cpp
        tests/test_newsong.cpp
        tests/test_partblocks.cpp
        tests/test_songfamilies.cpp
        tests/test_partgroove.cpp
        tests/test_partrate.cpp
        tests/test_partrateplay.cpp
        tests/test_presets.cpp
        tests/test_starter.cpp
        tests/test_activity.cpp
        tests/test_offline.cpp
        tests/test_midiexport.cpp
        tests/test_externaldrag.cpp
        tests/test_midiinput.cpp
        tests/test_midithru.cpp
        tests/test_roles.cpp
        tests/test_style.cpp
        tests/test_feel.cpp
        tests/test_cellattrs.cpp
        tests/test_drummer.cpp
        tests/test_stylelibrary.cpp
        tests/test_stylefilter.cpp
        tests/test_drummerstate.cpp
        tests/test_drummerwrite.cpp
        tests/test_drummer_invariance.cpp
        tests/test_layers.cpp
        tests/test_drummerlive.cpp
        tests/test_drummerpreview.cpp
        tests/test_drummerlocks.cpp
        tests/test_drummergroove.cpp
        tests/test_drummernotices.cpp
        tests/test_drummerproject.cpp
        tests/test_songfile.cpp
        tests/test_drummerbatch.cpp
        tests/test_songlibrary.cpp
        tests/test_presetlist.cpp
        tests/test_songsave.cpp
        tests/test_songstyles.cpp
        tests/test_songportable.cpp
        tests/test_songimport.cpp
        tests/test_diaglog.cpp
        Source/NoteMaps.cpp
        Source/PatternState.cpp
        Source/Presets.cpp
        Source/MidiExport.cpp
        Source/MidiImport.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
        Source/Library.cpp
        Source/Drummer.cpp
        Source/SongFileParse.cpp
        Source/SongFileValidate.cpp
        Source/SongLibrary.cpp
        Source/SongFileWrite.cpp
    )
    target_include_directories(trado_tests PRIVATE Source tests common tools ${TRADO_GENERATED_DIR})
    target_compile_definitions(trado_tests PRIVATE JUCE_USE_CURL=0
                               TRADO_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
                               TRADO_SONGS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/songs"
                               TRADO_DOCS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/docs")
    target_link_libraries(trado_tests PRIVATE juce::juce_events juce::juce_audio_basics)

    add_test(NAME trado_tests COMMAND trado_tests)

    # every menu opens with the suite's style (common/MenuLook.h)
    add_test(NAME menu_style COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckMenus.cmake)

    # stress test of a part rewritten by the Drummer's live path (DrummerService, D129) while the Scheduler plays it (two threads,
    # 10^6 blocks; its own binary).
    add_executable(trado_part_tear
        common/test_main.cpp
        tests/stress_part_tear.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
        Source/Library.cpp
        Source/Drummer.cpp
    )
    target_include_directories(trado_part_tear PRIVATE Source tests common ${TRADO_GENERATED_DIR})
    target_compile_definitions(trado_part_tear PRIVATE JUCE_USE_CURL=0)
    target_link_libraries(trado_part_tear PRIVATE juce::juce_core juce::juce_audio_basics)
    add_test(NAME trado_part_tear COMMAND trado_part_tear)

    # full TradoProcessor::processBlock zero-allocation test and host simulator (headless, no UI).
    add_executable(trado_processor_tests
        common/test_main.cpp
        tests/test_processor_noalloc.cpp
        tests/test_trado_presence.cpp
        Source/PluginProcessor.cpp
        Source/NoteMaps.cpp
        Source/PatternState.cpp
        Source/Presets.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
        Source/Library.cpp
        Source/Drummer.cpp
        Source/SongFileParse.cpp
        Source/SongFileValidate.cpp
        Source/SongLibrary.cpp
        Source/SongFileWrite.cpp
    )
    target_include_directories(trado_processor_tests PRIVATE Source tests common tools ${TRADO_GENERATED_DIR})
    target_compile_definitions(trado_processor_tests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JucePlugin_WantsMidiInput=1
        TRADO_PROCESSOR_NO_EDITOR=1
    )
    target_link_libraries(trado_processor_tests PRIVATE juce::juce_audio_processors)

    add_test(NAME trado_processor_tests COMMAND trado_processor_tests)

    # two Casal and one Trado answering the real pazo_link.h in one binary: the all-or-nothing batch and its revert.
    get_target_property(_pazo_batch_sources trado_processor_tests SOURCES)
    list(REMOVE_ITEM _pazo_batch_sources tests/test_processor_noalloc.cpp tests/test_trado_presence.cpp)
    add_executable(pazo_batch_tests ${_pazo_batch_sources} tests/test_pazo_batch.cpp tests/pazo_batch_casal.cpp)
    target_include_directories(pazo_batch_tests PRIVATE Source casal/src tests common tools
                               ${TRADO_GENERATED_DIR} ${CMAKE_CURRENT_BINARY_DIR}/casal/generated)
    target_compile_definitions(pazo_batch_tests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JucePlugin_Name="Casal"
        JucePlugin_IsMidiEffect=0
        JucePlugin_WantsMidiInput=1
        JucePlugin_ProducesMidiOutput=1
        JucePlugin_IsSynth=0
        TRADO_PROCESSOR_NO_EDITOR=1
        CASAL_PROCESSOR_NO_EDITOR=1
    )
    target_link_libraries(pazo_batch_tests PRIVATE juce::juce_audio_processors_headless)
    add_test(NAME pazo_batch_tests COMMAND pazo_batch_tests)

    # the built pazo-midi against the factory songs, the offline renderers and CasalProcessor itself.
    set(_pazo_midi_test_sources ${PAZO_MIDI_TRADO_SOURCES})
    list(REMOVE_ITEM _pazo_midi_test_sources Source/PluginProcessor.cpp)
    add_executable(pazo_midi_tests common/test_main.cpp tests/test_pazo_midi.cpp tests/test_pazo_midi_casal.cpp
                   tests/pazo_batch_casal.cpp Source/MidiExport.cpp ${_pazo_midi_test_sources})
    add_dependencies(pazo_midi_tests pazo_midi)
    target_include_directories(pazo_midi_tests PRIVATE Source casal/src tests common tools
                               ${TRADO_GENERATED_DIR} ${CMAKE_CURRENT_BINARY_DIR}/casal/generated)
    target_compile_definitions(pazo_midi_tests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JucePlugin_Name="Casal"
        JucePlugin_IsMidiEffect=0
        JucePlugin_WantsMidiInput=1
        JucePlugin_ProducesMidiOutput=1
        JucePlugin_IsSynth=0
        CASAL_PROCESSOR_NO_EDITOR=1
        PAZO_MIDI_BIN="$<TARGET_FILE:pazo_midi>"
        PAZO_SONGS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/songs/factory"
        PAZO_CASAL_SONGS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/casal/data/songs"
    )
    target_link_libraries(pazo_midi_tests PRIVATE juce::juce_audio_processors_headless)
    add_test(NAME pazo_midi_tests COMMAND pazo_midi_tests)
endif()

# --- Style checker (optional, development only) ----------------------------------
# Validates Drummer style files  and dumps their grooves as ASCII. Needs only juce_core; never part of the.vst3.
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADO_BUILD_STYLECHECK=ON
#   cmake --build build --target trado_stylecheck && build/trado_stylecheck styles/rock/rock.json
option(TRADO_BUILD_STYLECHECK "Build the Drummer style validator CLI" OFF)

if(TRADO_BUILD_STYLECHECK)
    add_executable(trado_stylecheck
        tools/trado_stylecheck.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
    )
    target_include_directories(trado_stylecheck PRIVATE Source)
    target_compile_definitions(trado_stylecheck PRIVATE JUCE_USE_CURL=0)
    target_link_libraries(trado_stylecheck PRIVATE juce::juce_core
                          juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    # With the tests also enabled: the spec example must exit 0 and a broken file must exit non-zero.
    if(TRADO_BUILD_TESTS)
        add_test(NAME stylecheck_rock COMMAND trado_stylecheck ${CMAKE_CURRENT_SOURCE_DIR}/styles/rock/rock.json)
        add_test(NAME stylecheck_broken_style COMMAND trado_stylecheck ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/broken_style.json)
        set_tests_properties(stylecheck_broken_style PROPERTIES WILL_FAIL TRUE)
    endif()
endif()

# --- SongFile checker (optional, development only) -------------------------------
# Validates song files  against the embedded factory styles (and the styles a song carries itself, D91).
# Needs only juce_core; never part of the .vst3.
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADO_BUILD_SONGCHECK=ON
#   cmake --build build --target trado_songcheck && build/trado_songcheck tests/data/rock-example.json
option(TRADO_BUILD_SONGCHECK "Build the song validator CLI" OFF)

if(TRADO_BUILD_SONGCHECK)
    add_executable(trado_songcheck
        tools/trado_songcheck.cpp
        Source/SongFileParse.cpp
        Source/SongFileWrite.cpp
        Source/SongFileValidate.cpp
        Source/PatternState.cpp
        Source/Drummer.cpp
        Source/Library.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
        Source/NoteMaps.cpp
    )
    target_include_directories(trado_songcheck PRIVATE Source common ${TRADO_GENERATED_DIR})
    target_compile_definitions(trado_songcheck PRIVATE JUCE_USE_CURL=0)
    target_link_libraries(trado_songcheck PRIVATE juce::juce_core
                          juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    # With the tests also enabled: the example must exit 0 and a broken file must exit non-zero.
    if(TRADO_BUILD_TESTS)
        add_test(NAME songcheck_example COMMAND trado_songcheck ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/rock-example.json)
        add_test(NAME songcheck_broken_song COMMAND trado_songcheck ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/broken_song.json)
        set_tests_properties(songcheck_broken_song PROPERTIES WILL_FAIL TRUE)

        # Every factory song (the ones the plugin embeds) must exit 0.
        file(GLOB_RECURSE factory_templates CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/songs/factory/*.json")
        if(factory_templates)
            add_test(NAME songcheck_factory COMMAND trado_songcheck ${factory_templates})
        endif()
    endif()
endif()

# --- Factory song reference  -----------------------------------------------------
# The MIDI every factory song plays, in a canonical text format, kept in tests/reference/ as a regression test.
#   build/trado_song_reference songs/factory tests/reference                       (compares; exit 1 if anything differs)
#   build/trado_song_reference --update-reference songs/factory tests/reference    (regenerates; do it in the same commit as the song change)
if(TRADO_BUILD_TESTS)
    add_executable(trado_song_reference
        tools/trado_song_reference.cpp
        Source/SongFileParse.cpp
        Source/SongFileWrite.cpp
        Source/SongFileValidate.cpp
        Source/PatternState.cpp
        Source/Drummer.cpp
        Source/Library.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
        Source/NoteMaps.cpp
    )
    target_include_directories(trado_song_reference PRIVATE Source common ${TRADO_GENERATED_DIR})
    target_compile_definitions(trado_song_reference PRIVATE JUCE_USE_CURL=0
                               TRADO_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    target_link_libraries(trado_song_reference PRIVATE juce::juce_core
                          juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    add_test(NAME song_reference COMMAND trado_song_reference ${CMAKE_CURRENT_SOURCE_DIR}/songs/factory ${CMAKE_CURRENT_SOURCE_DIR}/tests/reference)
endif()

# --- Plug-in checks (optional, macOS) --------------------------------------------
# Loads the built VST3s in a minimal host: tools/plugin-check/README.md.
option(TRADO_BUILD_PLUGIN_CHECK "Build the checks that load the built VST3s" OFF)

if(TRADO_BUILD_PLUGIN_CHECK AND APPLE)
    enable_testing()
    add_subdirectory(tools/plugin-check)
endif()

# --- UI snapshot tool (optional, development only) -------------------------------
# Draws the editor to PNG (Component::createComponentSnapshot) so the design can be reviewed without a host.
# Not built by default and never part of the .vst3.
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DTRADO_BUILD_UI_SNAPSHOT=ON
#   cmake --build build --target trado_ui_snapshot && build/trado_ui_snapshot build/snapshots
option(TRADO_BUILD_UI_SNAPSHOT "Build the editor-to-PNG development tool" OFF)

if(TRADO_BUILD_UI_SNAPSHOT AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/ui_snapshot.cpp")
    add_executable(trado_ui_snapshot
        tools/ui_snapshot.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/EditorParts.cpp
        Source/EditorUndo.cpp
        Source/EditorTimer.cpp
        Source/EditorView.cpp
        Source/EditorMidiFiles.cpp
        Source/EditorPresets.cpp
        Source/EditorRows.cpp
        Source/StepGrid.cpp
        Source/StepGridSubRows.cpp
        Source/StepGridTracks.cpp
        Source/StepGridEdit.cpp
        Source/StepGridCommands.cpp
        Source/CcLanesView.h
        Source/CcLanesView.cpp
        Source/StepRuler.cpp
        Source/TopBar.cpp
        common/WindowLayer.cpp
        Source/PopupPanels.cpp
        Source/BottomPanel.cpp
        Source/GeneratePanel.cpp
        Source/DrummerPanel.cpp
        Source/DrummerWidgets.cpp
        Source/StylePicker.cpp
        Source/Drummer.cpp
        Source/Library.cpp
        Source/Style.cpp
        Source/StyleParse.cpp
        Source/StyleValidate.cpp
        Source/SongFileParse.cpp
        Source/SongFileValidate.cpp
        Source/SongLibrary.cpp
        Source/SongFileWrite.cpp
        Source/NoteMaps.cpp
        Source/PatternState.cpp
        Source/Presets.cpp
        Source/MidiExport.cpp
        Source/MidiImport.cpp
        Source/Icons.cpp
        Source/Theme.cpp
    )
    target_include_directories(trado_ui_snapshot PRIVATE Source common ${TRADO_GENERATED_DIR})
    target_compile_definitions(trado_ui_snapshot PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        TRADO_UI_SNAPSHOT=1
        JucePlugin_WantsMidiInput=1  # keep equal to NEEDS_MIDI_INPUT above (TRUE = 1): the snapshot target is not a juce_add_plugin target
    )
    target_link_libraries(trado_ui_snapshot PRIVATE juce::juce_audio_processors juce::juce_gui_basics
                          juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

# --- Test stack on Windows -----------------------------------------------------
# The tests keep patterns, banks and schedulers (up to 280 KB each) on the stack. Windows gives a program 1 MB of stack,
# macOS and Linux 8 MB: give the test programs, and only them, the same 8 MB.
if(WIN32 AND TRADO_BUILD_TESTS)
    foreach(test_program trado_tests trado_part_tear trado_processor_tests pazo_batch_tests pazo_midi_tests
                         casal_tests casal_part_tear casal_processor_tests)
        if(MSVC)
            target_link_options(${test_program} PRIVATE /STACK:8388608)
        else()
            target_link_options(${test_program} PRIVATE -Wl,--stack,8388608)
        endif()
    endforeach()
endif()
