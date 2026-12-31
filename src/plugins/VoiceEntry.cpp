#include "Voice.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new reka::VoiceProcessor(); }
