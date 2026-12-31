// Égaliseur paramétrique à huit bandes.
#pragma once

#include "Core.h"

namespace reka::dsp {

inline constexpr int eqBands = 8;

struct EqBand {
    bool on = false;
    FilterType type = FilterType::Bell;
    float freq = 1000, gainDb = 0, q = 0.71f;
};

struct EqParams {
    std::array<EqBand, eqBands> bands;
    float outputDb = 0;
};

inline bool usesGain(FilterType type) {
    return type == FilterType::Bell || type == FilterType::LowShelf || type == FilterType::HighShelf;
}

class Equalizer {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        output_.prepare(sampleRate, 20.0f);
        for (auto& mix : mixes_) mix.prepare(sampleRate, 8.0f);
        reset();
    }
    void reset() {
        for (auto& filter : filters_) filter.reset();
        fresh_ = true;
    }
    void process(float* left, float* right, int count, const EqParams& p) {
        const float out = toGain(p.outputDb);
        if (fresh_) {
            output_.snap(out);
            for (size_t b = 0; b < eqBands; ++b) {
                now_[b] = p.bands[b];
                mixes_[b].snap(p.bands[b].on ? 1.0f : 0.0f);
            }
            fresh_ = false;
        }
        for (int start = 0; start < count; start += 32) {
            const int end = std::min(count, start + 32);
            const float coef = onePole(20.0f, rate_ / (end - start));
            for (size_t b = 0; b < eqBands; ++b) {
                const auto& want = p.bands[b];
                auto& now = now_[b];
                if (now.type != want.type) { // changer de forme : fondu vers le son direct, puis retour
                    if (mixes_[b].value() < 0.003f) {
                        now = want;
                        filters_[b].reset();
                    }
                } else {
                    now.freq = std::exp(std::log(want.freq) + coef * (std::log(now.freq) - std::log(want.freq)));
                    now.gainDb = want.gainDb + coef * (now.gainDb - want.gainDb);
                    now.q = want.q + coef * (now.q - want.q);
                }
                const float target = want.on && now.type == want.type ? 1.0f : 0.0f;
                if (target == 0.0f && mixes_[b].value() < 1.0e-5f) continue; // bande éteinte : aucun calcul
                filters_[b].set(Coefs::make(now.type, rate_, now.freq, now.q, now.gainDb));
                for (int i = start; i < end; ++i) {
                    const float mix = mixes_[b].next(target);
                    left[i] += mix * (filters_[b].process(0, left[i]) - left[i]);
                    right[i] += mix * (filters_[b].process(1, right[i]) - right[i]);
                }
            }
            for (int i = start; i < end; ++i) {
                const float gain = output_.next(out);
                left[i] *= gain;
                right[i] *= gain;
            }
        }
    }

    static double responseDb(const EqParams& p, double sampleRate, double freq) {
        double gain = 1.0;
        for (const auto& band : p.bands)
            if (band.on) gain *= Coefs::make(band.type, sampleRate, band.freq, band.q, band.gainDb).magnitude(sampleRate, freq);
        return 20.0 * std::log10(std::max(gain, 1.0e-9)) + static_cast<double>(p.outputDb);
    }

private:
    double rate_ = 48000.0;
    std::array<Biquad, eqBands> filters_;
    std::array<EqBand, eqBands> now_;
    std::array<Smooth, eqBands> mixes_;
    Smooth output_;
    bool fresh_ = true;
};

} // namespace reka::dsp
