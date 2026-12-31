#pragma once

#include "common/RekaProcessor.h"
#include "dsp/VoiceChain.h"
#include "link/VoiceLink.h"

namespace reka {

class VoiceProcessor : public RekaProcessor {
public:
    VoiceProcessor();
    juce::AudioProcessorEditor* createEditor() override;

    // Pour l'interface.
    std::array<std::atomic<float>, dsp::broadcastBands> bands{};
    std::atomic<float> gateDb{0}, deessDb{0}, compDb{0};

protected:
    void prepareDsp(double sampleRate, int maxBlock) override;
    void processDsp(float* left, float* right, int count) override;
    int dspLatency() const override { return chain_.latencyFor(params()); }

private:
    dsp::VoiceParams params() const;

    dsp::VoiceChain chain_;
    VoiceLink link_;
};

} // namespace reka
