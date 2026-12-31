// Volume perçu, mesuré et corrigé en continu.
#pragma once

#include "Core.h"

namespace reka::dsp {

// Rapproche doucement tous les morceaux du même volume perçu (pondération K de l'UIT-R BS.1770).
class Leveler {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        shelf_.set(kShelf(sampleRate));
        cut_.set(Coefs::make(FilterType::LowCut, sampleRate, 38.13, 0.5003, 0.0));
        slow_ = onePole(1500.0f, sampleRate);
        short_ = onePole(25.0f, sampleRate);
        glide_ = onePole(700.0f, sampleRate);
        reset();
    }
    void reset() {
        shelf_.reset();
        cut_.reset();
        power_ = moment_ = 0.0;
        dipSamples_ = 0;
        weight_ = 0.0;
        gainDb_ = 0.0f;
    }
    float loudness() const {
        return weight_ > 1.0e-6 && power_ > 1.0e-12 ? static_cast<float>(-0.691 + 10.0 * std::log10(power_ / weight_)) : silenceDb;
    }
    float next(float left, float right, bool on, float targetLufs, float maxBoostDb = 12.0f, bool listen = true) {
        const double l = cut_.process(0, shelf_.process(0, left)), r = cut_.process(1, shelf_.process(1, right));
        const double now = l * l + r * r;
        const double slow = static_cast<double>(slow_);
        moment_ = now + static_cast<double>(short_) * (moment_ - now);
        // Silence ou respiration : la mesure s'arrête, le gain reste. Un passage calme qui dure finit par compter.
        const bool silent = moment_ < 1.0e-5, dip = weight_ > 0.1 && moment_ < 0.06 * power_ / weight_;
        dipSamples_ = dip && !silent ? dipSamples_ + 1 : 0;
        if (listen && !silent && (!dip || dipSamples_ > static_cast<int>(rate_ * 2.0))) {
            power_ = now + slow * (power_ - now);
            weight_ = 1.0 + slow * (weight_ - 1.0); // corrige le départ à zéro : la mesure est juste dès le début
        }
        if (--countdown_ <= 0) {
            countdown_ = 64;
            const float measured = loudness();
            if (!on) target_ = 0.0f;
            else if (measured > -50.0f && weight_ > 0.1) target_ = std::clamp(targetLufs - measured, -18.0f, maxBoostDb);
        }
        gainDb_ = target_ + glide_ * (gainDb_ - target_);
        return gainDb_;
    }

private:
    // Plateau aigu de la norme : sa forme n'est pas tout à fait celle de Coefs::make.
    static Coefs kShelf(double sampleRate) {
        const double k = std::tan(pi * 1681.974450955533 / sampleRate), q = 0.7071752369554196;
        const double vh = std::pow(10.0, 3.999843853973347 / 20.0), vb = std::pow(vh, 0.4996667741545416);
        const double a0 = 1.0 + k / q + k * k;
        return {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
    }

    double rate_ = 48000.0, power_ = 0.0, weight_ = 0.0, moment_ = 0.0;
    Biquad shelf_, cut_;
    float slow_ = 0.0f, short_ = 0.0f, glide_ = 0.0f, gainDb_ = 0.0f, target_ = 0.0f;
    int countdown_ = 0, dipSamples_ = 0;
};

} // namespace reka::dsp
