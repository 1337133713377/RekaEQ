#pragma once

#include "Core.h"

namespace reka::dsp {

// Séparation Linkwitz-Riley du quatrième ordre : grave + aigu redonne le son d'origine, à la phase près.
class Crossover {
public:
    void set(double sampleRate, double freq) {
        for (auto& f : low_) f.set(Coefs::make(FilterType::HighCut, sampleRate, freq, 0.70710678, 0.0));
        for (auto& f : high_) f.set(Coefs::make(FilterType::LowCut, sampleRate, freq, 0.70710678, 0.0));
    }
    void reset() {
        for (auto& f : low_) f.reset();
        for (auto& f : high_) f.reset();
    }
    void process(int ch, float x, float& low, float& high) {
        low = low_[1].process(ch, low_[0].process(ch, x));
        high = high_[1].process(ch, high_[0].process(ch, x));
    }

private:
    std::array<Biquad, 2> low_, high_;
};

} // namespace reka::dsp
