#pragma once

#include "common/RekaProcessor.h"
#include "dsp/Equalizer.h"

namespace reka {

class EqProcessor : public RekaProcessor {
public:
    static constexpr int fifoSize = 1 << 14;

    EqProcessor();
    juce::AudioProcessorEditor* createEditor() override;

    static juce::String id(int band, const char* field) { return "b" + juce::String(band + 1) + "_" + field; }
    dsp::EqParams params() const;

    std::array<std::atomic<float>, dsp::eqBands> dynamicDb{};

    // Bande écoutée seule, ou -1. Jamais enregistré : ce n'est qu'une aide pour chercher une fréquence.
    std::atomic<int> solo{-1};

    // Son de sortie, pour l'analyseur de spectre. Lu seulement par l'interface.
    juce::AbstractFifo fifo{fifoSize};
    std::array<float, fifoSize> fifoData{};

protected:
    void prepareDsp(double sampleRate, int maxBlock) override;
    void processDsp(float* left, float* right, int count) override;
    int dspLatency() const override { return 0; }

private:
    struct Raw {
        std::atomic<float>*on, *type, *freq, *gain, *q, *slope, *channel, *range, *threshold;
    };
    std::array<Raw, dsp::eqBands> raw_{};
    dsp::Equalizer eq_;
    std::array<dsp::Biquad, 2> soloFilter_;
    dsp::Smooth soloMix_;
};

} // namespace reka
