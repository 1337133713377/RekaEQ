#pragma once

#include "MusicShared.h"
#include "link/VoiceLink.h"

namespace reka {

class MusicProcessor : public RekaProcessor {
public:
    MusicProcessor();
    juce::AudioProcessorEditor* createEditor() override;
    DuckState duck;

protected:
    void prepareDsp(double sampleRate, int maxBlock) override;
    void processDsp(float* left, float* right, int count) override;
    int dspLatency() const override { return chain_.latency(); }

private:
    dsp::MusicChain chain_;
    dsp::Leveler meter_; // volume de sortie, pour l'affichage
    VoiceLink link_;
};

} // namespace reka
