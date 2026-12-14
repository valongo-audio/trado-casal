#pragma once

// The processor classes. A build without the editor (tests and pazo-midi, E79.1, D147) takes JUCE's headless module,
// which depends only on juce_audio_basics and juce_events: no GUI code is linked.

#if TRADO_PROCESSOR_NO_EDITOR || CASAL_PROCESSOR_NO_EDITOR
 #include <juce_audio_processors_headless/juce_audio_processors_headless.h>
#else
 #include <juce_audio_processors/juce_audio_processors.h>
#endif
