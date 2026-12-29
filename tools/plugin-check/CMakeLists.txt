# Checks that load the built VST3s the way a host does (macOS). See README.md.
set(PLUGIN_CHECK_VST3_DIR "" CACHE PATH "Folder with the Trado, Casal and Reza VST3s to check")
set(PLUGIN_CHECK_PREVIOUS_DIR "" CACHE PATH "Folder with the previous version's VST3s (optional)")

juce_add_console_app(plugin_check PRODUCT_NAME plugin_check)
target_sources(plugin_check PRIVATE
    main.cpp
    SequencerChecks.cpp
    DrumSynthChecks.cpp
    SavedStateChecks.cpp
    LinkChecks.cpp
)
# casal: the Link checks build a two-part project with Casal's own state code.
target_include_directories(plugin_check PRIVATE
    ${CMAKE_SOURCE_DIR}/common
    ${CMAKE_SOURCE_DIR}/tools
    ${CMAKE_SOURCE_DIR}/casal/src
)
target_include_directories(plugin_check SYSTEM PRIVATE ${CMAKE_BINARY_DIR}/casal/generated)
target_compile_definitions(plugin_check PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_MODAL_LOOPS_PERMITTED=1 # the checker is its own message loop
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
)
target_link_libraries(plugin_check PRIVATE
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

add_library(plugin_check_isolate SHARED isolate.cpp)
target_include_directories(plugin_check_isolate PRIVATE ${CMAKE_SOURCE_DIR}/common)
set_target_properties(plugin_check_isolate PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

if(NOT PLUGIN_CHECK_VST3_DIR)
    return()
endif()

# One test per subject, each in its own process, with an empty HOME and its own Link segment.
set(homes "${CMAKE_CURRENT_BINARY_DIR}/home")
set(library "${CMAKE_CURRENT_BINARY_DIR}/libplugin_check_isolate.dylib")
add_test(NAME plugin_check_empty_homes COMMAND ${CMAKE_COMMAND} -E rm -rf "${homes}")
set_tests_properties(plugin_check_empty_homes PROPERTIES FIXTURES_SETUP plugin_check_homes LABELS plugin_check)

foreach(subject IN ITEMS trado casal reza together)
    add_test(NAME plugin_check_${subject}
             COMMAND plugin_check ${subject} "${PLUGIN_CHECK_VST3_DIR}" ${PLUGIN_CHECK_PREVIOUS_DIR})
    set_tests_properties(plugin_check_${subject} PROPERTIES
        ENVIRONMENT "HOME=${homes}/${subject};CFFIXED_USER_HOME=${homes}/${subject};DYLD_INSERT_LIBRARIES=${library};PAZO_LIVE_DIR="
        FIXTURES_REQUIRED plugin_check_homes
        LABELS plugin_check
        TIMEOUT 170) # several times what the slowest subject takes: only a hang reaches it
endforeach()
