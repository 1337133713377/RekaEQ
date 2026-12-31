#include "Deck.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new reka::DeckProcessor(); }
