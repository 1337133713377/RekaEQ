#pragma once

#include "common/RekaProcessor.h"
#include "dsp/VoiceCalibration.h"
#include "dsp/VoiceChain.h"
#include "link/VoiceLink.h"

namespace reka {

class VoiceProcessor : public RekaProcessor {
public:
    VoiceProcessor();
    juce::AudioProcessorEditor* createEditor() override;

    // « Régler sur ma voix ». Thread de l'interface : start, puis progress jusqu'à 1, puis finish.
    void startCalibration();
    void cancelCalibration() { recording_ = false; }
    bool isCalibrating() const { return recording_.load() || recorded_.load() > 0; }
    float calibrationProgress() const { return static_cast<float>(recorded_.load()) / static_cast<float>(std::max<size_t>(1, take_[0].size())); }
    dsp::Calibration finishCalibration(); // analyse, puis applique si tout va bien

    // Pour l'interface.
    std::array<std::atomic<float>, dsp::broadcastBands> bands{};
    std::atomic<float> gateDb{0}, deessDb{0}, compDb{0}, loudness{-120};

protected:
    void prepareDsp(double sampleRate, int maxBlock) override;
    void processDsp(float* left, float* right, int count) override;
    int dspLatency() const override { return chain_.latencyFor(params()); }

private:
    dsp::VoiceParams params() const;

    static constexpr double calibrationSeconds = 10.0;
    juce::SpinLock takeLock_; // l'audio n'attend jamais : il saute un bloc si l'interface prépare le tampon
    std::array<std::vector<float>, 2> take_;
    std::atomic<size_t> recorded_{0};
    std::atomic<bool> recording_{false};

    dsp::VoiceChain chain_;
    dsp::Leveler meter_; // volume de sortie, pour l'affichage
    VoiceLink link_;
};

} // namespace reka
