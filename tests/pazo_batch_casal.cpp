// Casal's processor inside the binary that also holds Trado's: both define JUCE's createPluginFilter, so Casal's is renamed.
#define createPluginFilter createCasalPluginFilter
#include "AudioProcessors.h"
#include "CasalProcessor.cpp"
