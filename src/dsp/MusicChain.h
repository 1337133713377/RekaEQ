// La musique, préparée pour passer sous une voix : volume égalisé, place pour la parole, baisse automatique.
#pragma once

#include "Dynamics.h"

namespace reka::dsp {

// Décide de combien baisser la musique, d'après le niveau de la voix.
class Ducker {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        reset();
    }
    void reset() {
        amount_ = 0.0f;
        hold_ = 0;
    }
    void set(float thresholdDb, float attackMs, float holdMs, float releaseMs) {
        threshold_ = thresholdDb;
        // Durées affichées = 90 % du chemin, soit 2,3 constantes de temps.
        attack_ = onePole(attackMs / 2.3f, rate_);
        release_ = onePole(releaseMs / 2.3f, rate_);
        holdSamples_ = static_cast<int>(rate_ * static_cast<double>(holdMs) * 0.001);
    }
    // 0 : musique normale ; 1 : baisse complète.
    float next(float voiceDb) {
        if (voiceDb > threshold_) hold_ = holdSamples_ + 1;
        else if (hold_ > 0) --hold_;
        const float target = hold_ > 0 ? 1.0f : 0.0f;
        amount_ = target + (target > amount_ ? attack_ : release_) * (amount_ - target);
        return amount_;
    }

private:
    double rate_ = 48000.0;
    float threshold_ = -45.0f, attack_ = 0.0f, release_ = 0.0f, amount_ = 0.0f;
    int hold_ = 0, holdSamples_ = 0;
};

// Rapproche doucement tous les morceaux du même volume perçu (pondération K de l'UIT-R BS.1770).
class Leveler {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        shelf_.set(kShelf(sampleRate));
        cut_.set(Coefs::make(FilterType::LowCut, sampleRate, 38.13, 0.5003, 0.0));
        slow_ = onePole(1500.0f, sampleRate);
        glide_ = onePole(700.0f, sampleRate);
        reset();
    }
    void reset() {
        shelf_.reset();
        cut_.reset();
        power_ = 0.0;
        weight_ = 0.0;
        gainDb_ = 0.0f;
    }
    float loudness() const {
        return weight_ > 1.0e-6 && power_ > 1.0e-12 ? static_cast<float>(-0.691 + 10.0 * std::log10(power_ / weight_)) : silenceDb;
    }
    float next(float left, float right, bool on, float targetLufs) {
        const double l = cut_.process(0, shelf_.process(0, left)), r = cut_.process(1, shelf_.process(1, right));
        const double now = l * l + r * r;
        const double slow = static_cast<double>(slow_);
        power_ = now + slow * (power_ - now);
        weight_ = 1.0 + slow * (weight_ - 1.0); // corrige le départ à zéro : la mesure est juste dès le début
        if (--countdown_ <= 0) {
            countdown_ = 64;
            const float measured = loudness();
            if (!on) target_ = 0.0f;
            else if (measured > -50.0f && weight_ > 0.1) target_ = std::clamp(targetLufs - measured, -18.0f, 12.0f);
            // Silence entre deux morceaux : on garde le gain au lieu de monter le souffle.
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

    double rate_ = 48000.0, power_ = 0.0, weight_ = 0.0;
    Biquad shelf_, cut_;
    float slow_ = 0.0f, glide_ = 0.0f, gainDb_ = 0.0f, target_ = 0.0f;
    int countdown_ = 0;
};

struct MusicParams {
    float inputDb = 0, lowCutHz = 30;
    bool levelOn = true;
    float targetLufs = -20;
    bool duckOn = true;
    float duckDb = 14, thresholdDb = -45, attackMs = 40, holdMs = 350, releaseMs = 600;
    float carve = 0.4f;  // 0 à 1 : creux dans les médiums pendant la parole
    float width = 1.0f;  // 0 mono, 1 d'origine, 1,5 élargi
    float outputDb = 0, ceilingDb = -2;
};

struct MusicMeters {
    float duckDb = 0, levelDb = 0, loudness = silenceDb;
};

class MusicChain {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        ducker_.prepare(sampleRate);
        leveler_.prepare(sampleRate);
        limiter_.prepare(sampleRate);
        for (auto* s : {&input_, &output_, &width_, &duckRange_}) s->prepare(sampleRate, 20.0f);
        reset();
    }
    void reset() {
        ducker_.reset();
        leveler_.reset();
        limiter_.reset();
        cut_.reset();
        carve_.reset();
        duck_ = 0.0f;
        fresh_ = true;
    }
    // Nouveau morceau : la mesure de volume repart de zéro.
    void restartLeveler() { leveler_.reset(); }
    int latency() const { return limiter_.latency(); }

    // voiceDb : niveau de la voix pendant ce bloc, ou `voice` par échantillon s'il est donné.
    void process(float* left, float* right, int count, const MusicParams& p, float voiceDb, const float* voice = nullptr) {
        const float in = toGain(p.inputDb), out = toGain(p.outputDb), ceiling = toGain(p.ceilingDb);
        const float range = p.duckOn ? p.duckDb : 0.0f;
        if (fresh_) {
            input_.snap(in);
            output_.snap(out);
            width_.snap(p.width);
            duckRange_.snap(range);
            fresh_ = false;
        }
        ducker_.set(p.thresholdDb, p.attackMs, p.holdMs, p.releaseMs);
        cut_.set(Coefs::make(FilterType::LowCut, rate_, p.lowCutHz, 0.707, 0.0));
        meters_ = {};
        for (int i = 0; i < count; ++i) {
            if (i % 32 == 0) carve_.set(Coefs::make(FilterType::Bell, rate_, 2200.0, 0.6, p.duckOn ? -12.0f * p.carve * duck_ : 0.0f));
            const float gain = input_.next(in);
            float l = cut_.process(0, left[i] * gain), r = cut_.process(1, right[i] * gain);
            const float level = leveler_.next(l, r, p.levelOn, p.targetLufs);
            duck_ = ducker_.next(voice != nullptr ? std::max(voice[i], voiceDb) : voiceDb);
            l = carve_.process(0, l);
            r = carve_.process(1, r);
            const float reduction = duck_ * duckRange_.next(range);
            const float g = toGain(level - reduction) * output_.next(out);
            const float mid = 0.5f * (l + r) * g, side = 0.5f * (l - r) * g * width_.next(p.width);
            l = mid + side;
            r = mid - side;
            limiter_.process(l, r, ceiling);
            meters_.duckDb = reduction;
            meters_.levelDb = level;
            left[i] = l;
            right[i] = r;
        }
        meters_.loudness = leveler_.loudness();
    }

    const MusicMeters& meters() const { return meters_; }

private:
    double rate_ = 48000.0;
    Ducker ducker_;
    Leveler leveler_;
    Limiter limiter_;
    Biquad cut_, carve_;
    Smooth input_, output_, width_, duckRange_;
    MusicMeters meters_;
    float duck_ = 0.0f;
    bool fresh_ = true;
};

} // namespace reka::dsp
