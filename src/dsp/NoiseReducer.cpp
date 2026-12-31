#include "NoiseReducer.h"

#include <mutex>
#include <rnnoise.h>

namespace reka::dsp {

namespace {

// RNNoise remplit ses tables au premier appel, sans verrou : on le fait une fois pour toutes ici.
void warmUp() {
    static std::once_flag once;
    std::call_once(once, [] {
        auto* state = rnnoise_create(nullptr);
        std::array<float, 480> buffer{};
        rnnoise_process_frame(state, buffer.data(), buffer.data());
        rnnoise_destroy(state);
    });
}

} // namespace

void NoiseReducer::Fir::prepare(size_t taps) {
    history.assign(taps, 0.0f);
    position = 0;
}

void NoiseReducer::Fir::push(float x) {
    history[static_cast<size_t>(position)] = x;
    if (++position == static_cast<int>(history.size())) position = 0;
}

float NoiseReducer::Fir::run(const std::vector<float>& taps) const {
    float sum = 0.0f;
    size_t index = static_cast<size_t>(position);
    for (float tap : taps) { // réponse symétrique : le sens de lecture ne compte pas
        sum += tap * history[index];
        if (++index == history.size()) index = 0;
    }
    return sum;
}

NoiseReducer::NoiseReducer() { warmUp(); }
NoiseReducer::~NoiseReducer() = default;

void NoiseReducer::prepare(double sampleRate) {
    // Le réseau attend du 48 kHz. À 44,1 kHz il reste efficace tel quel ; au-delà de 50 kHz, on divise la fréquence.
    factor_ = sampleRate > 100000.0 ? 4 : sampleRate > 50000.0 ? 2 : 1;
    taps_.clear();
    if (factor_ > 1) {
        const int half = 16 * factor_;
        double sum = 0.0;
        for (int i = -half; i <= half; ++i) {
            const double x = pi * i * 0.9 / factor_;
            const double window = 0.5 + 0.5 * std::cos(pi * i / (half + 1));
            const double tap = (i == 0 ? 1.0 : std::sin(x) / x) * window;
            taps_.push_back(static_cast<float>(tap));
            sum += tap;
        }
        for (float& tap : taps_) tap = static_cast<float>(tap / sum);
    }
    for (auto& channel : channels_) {
        channel.down.prepare(std::max<size_t>(1, taps_.size()));
        channel.up.prepare(std::max<size_t>(1, taps_.size()));
    }
    // Une trame pour la remplir, une autre pour le recouvrement des fenêtres de RNNoise, puis les deux filtres.
    latency_ = 2 * frame * factor_ + (factor_ > 1 ? static_cast<int>(taps_.size()) - 1 : 0);
    dry_.prepare(latency_);
    mix_.prepare(sampleRate, 20.0f);
    reset();
}

void NoiseReducer::reset() {
    for (auto& channel : channels_) {
        channel.state = {rnnoise_create(nullptr), rnnoise_destroy};
        channel.in.fill(0.0f);
        channel.out.fill(0.0f);
        std::fill(channel.down.history.begin(), channel.down.history.end(), 0.0f);
        std::fill(channel.up.history.begin(), channel.up.history.end(), 0.0f);
    }
    dry_.reset();
    phase_ = position_ = 0;
    speech_ = 0.0f;
    wasStereo_ = false;
}

void NoiseReducer::process(float& left, float& right, float amount, bool stereo) {
    const std::array<float, 2> input{left, right};
    std::array<float, 2> wet{};
    const size_t used = stereo ? 2 : 1;
    if (stereo && !wasStereo_) { // le côté droit reprend sans l'ancien son resté dans ses tampons
        channels_[1].in.fill(0.0f);
        channels_[1].out.fill(0.0f);
    }
    wasStereo_ = stereo;

    const bool tick = phase_ == 0;
    for (size_t ch = 0; ch < used; ++ch) {
        auto& channel = channels_[ch];
        float sample = input[ch];
        if (factor_ > 1) {
            channel.down.push(sample);
            sample = tick ? channel.down.run(taps_) : 0.0f;
        }
        float fromFrame = 0.0f;
        if (tick) {
            fromFrame = channel.out[static_cast<size_t>(position_)] / 32768.0f;
            channel.in[static_cast<size_t>(position_)] = sample * 32768.0f; // RNNoise travaille à l'échelle 16 bits
        }
        if (factor_ > 1) {
            channel.up.push(fromFrame * static_cast<float>(factor_));
            wet[ch] = channel.up.run(taps_);
        } else {
            wet[ch] = fromFrame;
        }
    }
    if (tick && ++position_ == frame) {
        position_ = 0;
        speech_ = 0.0f;
        for (size_t ch = 0; ch < used; ++ch)
            speech_ = std::max(speech_, rnnoise_process_frame(channels_[ch].state.get(), channels_[ch].out.data(), channels_[ch].in.data()));
    }
    if (++phase_ == factor_) phase_ = 0;
    if (!stereo) wet[1] = wet[0];

    dry_.process(left, right, latency_);
    const float mix = mix_.next(amount);
    left += mix * (wet[0] - left);
    right += mix * (wet[1] - right);
}

} // namespace reka::dsp
