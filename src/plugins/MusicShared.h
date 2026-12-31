// Ce que REKA Music et REKA Deck ont en commun : les réglages de la musique et le graphique de la baisse.
#pragma once

#include "common/Ui.h"
#include "dsp/MusicChain.h"

namespace reka {

void addMusicParameters(Layout&, float defaultDuckDb);
dsp::MusicParams readMusicParameters(const RekaProcessor&);

// Section « Son XXL », la même dans les deux plugins.
ui::BandBars* setUpEnhancer(ui::Panel&, RekaProcessor&);

// Niveaux partagés entre le thread audio et l'interface.
struct DuckState {
    std::atomic<float> voiceDb{-120}, duckDb{0}, levelDb{0}, loudness{-120};
    std::atomic<float> outputLoudness{-120};
    std::atomic<bool> linked{false};
    std::array<std::atomic<float>, dsp::broadcastBands> bands{};
};

// La voix et la musique au fil du temps : on voit la musique s'effacer sous la parole.
class DuckGraph : public juce::Component {
public:
    explicit DuckGraph(const RekaProcessor& p) : processor_(p) {
        voice_.fill(-70.0f);
        music_.fill(-70.0f);
    }
    void push(const DuckState&, float musicPeak);
    void paint(juce::Graphics&) override;

private:
    static constexpr int length = 240; // 8 secondes à 30 images par seconde
    const RekaProcessor& processor_;
    std::array<float, length> voice_{}, music_{};
    int write_ = 0;
    float now_ = 0;
    bool linked_ = false;
};

} // namespace reka
