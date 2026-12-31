#include "Music.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new reka::MusicProcessor(); }
