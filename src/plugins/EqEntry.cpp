#include "Eq.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new reka::EqProcessor(); }
