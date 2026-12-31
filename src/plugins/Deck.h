#pragma once

#include "MusicShared.h"
#include "Jingles.h"
#include "Player.h"
#include "link/VoiceLink.h"

namespace reka {

class DeckProcessor : public RekaProcessor {
public:
    DeckProcessor();
    juce::AudioProcessorEditor* createEditor() override;
    // Sans fin : l'hôte ne doit pas endormir le lecteur quand le micro est silencieux.
    double getTailLengthSeconds() const override { return std::numeric_limits<double>::infinity(); }

    Player player;
    Jingles jingles;
    DuckState duck;
    std::atomic<float> musicPeak{0};

protected:
    void prepareDsp(double sampleRate, int maxBlock) override;
    void processDsp(float* left, float* right, int count) override;
    int dspLatency() const override { return chain_.latency() + limiter_.latency(); }
    void saveExtra(juce::ValueTree&) override;
    void loadExtra(const juce::ValueTree&) override;

private:
    dsp::MusicChain chain_;
    dsp::Limiter limiter_;
    dsp::Delay voiceDelay_;
    dsp::Envelope voice_;
    dsp::Smooth voiceGain_;
    dsp::Envelope jingle_;
    dsp::Smooth jingleGain_;
    juce::AudioBuffer<float> music_, jingleMix_;
    std::vector<float> voiceDb_;
    dsp::Leveler meter_; // volume de sortie, pour l'affichage
    VoiceLink link_;
};

} // namespace reka
