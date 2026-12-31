// Porte de bruit, compresseur, dé-esseur et limiteur. Tous liés en stéréo : même gain à gauche et à droite.
#pragma once

#include "Core.h"

namespace reka::dsp {

class Gate {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        level_.prepare(sampleRate, 1.0f, 40.0f);
        reset();
    }
    void reset() {
        level_.reset();
        gain_ = 0.0f;
        hold_ = 0;
        open_ = false;
    }
    // Hystérésis de 4 dB : une voix qui passe près du seuil ne fait pas battre la porte.
    void set(float thresholdDb, float releaseMs) {
        openAt_ = toGain(thresholdDb);
        closeAt_ = toGain(thresholdDb - 4.0f);
        attack_ = onePole(1.5f, rate_);
        release_ = onePole(releaseMs, rate_);
        holdSamples_ = static_cast<int>(rate_ * 0.12);
    }
    float next(float left, float right) {
        const float level = level_.next(std::max(std::abs(left), std::abs(right)));
        if (level > openAt_ || (open_ && level > closeAt_)) {
            open_ = true;
            hold_ = holdSamples_;
        } else if (hold_ > 0) {
            --hold_;
        } else {
            open_ = false;
        }
        const float target = open_ ? 1.0f : 0.0f;
        gain_ = target + (target > gain_ ? attack_ : release_) * (gain_ - target);
        return gain_;
    }

private:
    double rate_ = 48000.0;
    Envelope level_;
    float openAt_ = 0.0f, closeAt_ = 0.0f, attack_ = 0.0f, release_ = 0.0f, gain_ = 0.0f;
    int hold_ = 0, holdSamples_ = 0;
    bool open_ = false;
};

class Compressor {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        set(-20.0f, 3.0f, 6.0f, 120.0f);
        reset();
    }
    void reset() { reductionDb_.reset(); }
    void set(float thresholdDb, float ratio, float attackMs, float releaseMs) {
        threshold_ = thresholdDb;
        slope_ = 1.0f - 1.0f / std::max(1.0f, ratio);
        reductionDb_.prepare(rate_, attackMs, releaseMs);
    }
    // Renvoie la réduction en dB (positive).
    float next(float left, float right) {
        constexpr float knee = 8.0f;
        const float over = toDb(std::max(std::abs(left), std::abs(right))) - threshold_;
        float wanted = 0.0f;
        if (over > knee * 0.5f) wanted = slope_ * over;
        else if (over > -knee * 0.5f) wanted = slope_ * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
        return reductionDb_.next(wanted);
    }

private:
    double rate_ = 48000.0;
    Envelope reductionDb_;
    float threshold_ = 0.0f, slope_ = 0.0f;
};

// Baisse les aigus seulement quand les sifflantes dépassent le reste de la voix : il suit donc le niveau tout seul.
class DeEsser {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        detector_.set(Coefs::make(FilterType::LowCut, sampleRate, 5200.0, 0.8, 0.0));
        // Séparation complémentaire : grave + (entrée − grave) = entrée, exactement, au repos.
        splitCoef_ = static_cast<float>(1.0 - std::exp(-2.0 * pi * 3200.0 / sampleRate));
        high_.prepare(sampleRate, 0.8f, 45.0f);
        full_.prepare(sampleRate, 4.0f, 90.0f);
        gain_.prepare(sampleRate, 1.5f);
        reset();
    }
    void reset() {
        detector_.reset();
        high_.reset();
        full_.reset();
        gain_.snap(1.0f);
        low_ = {};
    }
    // amount : 0 à 1. Renvoie la réduction appliquée aux aigus, en dB (positive).
    float process(float& left, float& right, float amount) {
        const float dl = detector_.process(0, left), dr = detector_.process(1, right);
        const float high = high_.next(std::max(std::abs(dl), std::abs(dr)));
        const float full = full_.next(std::max(std::abs(left), std::abs(right)));
        // Une voyelle a ses aigus 20 dB sous le reste ; une sifflante les a presque au même niveau.
        const float excess = full > 1.0e-4f ? toDb(high) - toDb(full) + 12.0f : 0.0f;
        const float cut = std::clamp(excess * 1.5f, 0.0f, 15.0f) * amount;
        const float g = gain_.next(toGain(-cut));
        float* samples[2] = {&left, &right};
        for (size_t ch = 0; ch < 2; ++ch) {
            low_[ch] += splitCoef_ * (*samples[ch] - low_[ch]);
            *samples[ch] = low_[ch] + g * (*samples[ch] - low_[ch]);
        }
        return -toDb(g);
    }

private:
    double rate_ = 48000.0;
    Biquad detector_;
    Envelope high_, full_;
    Smooth gain_;
    float splitCoef_ = 0.0f;
    std::array<float, 2> low_{};
};

// Limiteur à anticipation. Le minimum glissant suivi d'une moyenne de même longueur garantit qu'aucun
// échantillon ne dépasse le plafond, sans la distorsion d'un gain qui saute.
class Limiter {
public:
    static constexpr float lookaheadMs = 1.5f;

    void prepare(double sampleRate) {
        length_ = std::max(2, static_cast<int>(sampleRate * lookaheadMs * 0.001));
        delay_.prepare(length_);
        minValue_.assign(static_cast<size_t>(length_) + 1, 1.0f);
        minIndex_.assign(static_cast<size_t>(length_) + 1, 0);
        average_.assign(static_cast<size_t>(length_), 1.0f);
        release_ = onePole(80.0f, sampleRate);
        reset();
    }
    void reset() {
        delay_.reset();
        head_ = count_ = 0;
        time_ = 0;
        std::fill(average_.begin(), average_.end(), 1.0f);
        sum_ = static_cast<double>(length_);
        position_ = 0;
        held_ = 1.0f;
    }
    int latency() const { return length_ - 1; }

    // Renvoie le gain appliqué (1 : rien).
    float process(float& left, float& right, float ceiling) {
        const float peak = std::max(std::abs(left), std::abs(right));
        const float wanted = peak > ceiling ? ceiling / peak : 1.0f;

        const int capacity = length_ + 1;
        while (count_ > 0 && minValue_[at(head_ + count_ - 1, capacity)] >= wanted) --count_;
        minValue_[at(head_ + count_, capacity)] = wanted;
        minIndex_[at(head_ + count_, capacity)] = time_;
        ++count_;
        if (time_ - minIndex_[static_cast<size_t>(head_)] >= static_cast<unsigned>(length_)) {
            head_ = (head_ + 1) % capacity;
            --count_;
        }
        ++time_;
        const float lowest = minValue_[static_cast<size_t>(head_)];

        held_ = std::min(lowest, 1.0f + release_ * (held_ - 1.0f));
        auto& slot = average_[static_cast<size_t>(position_)];
        sum_ += static_cast<double>(held_) - static_cast<double>(slot);
        slot = held_;
        if (++position_ == length_) {
            position_ = 0;
            sum_ = 0.0; // recalculé à chaque tour : les arrondis ne s'accumulent pas
            for (float v : average_) sum_ += static_cast<double>(v);
        }
        const float gain = static_cast<float>(sum_ / length_);

        delay_.process(left, right, length_ - 1);
        left = std::clamp(left * gain, -ceiling, ceiling); // seulement pour l'arrondi du dernier bit
        right = std::clamp(right * gain, -ceiling, ceiling);
        return gain;
    }

private:
    static size_t at(int index, int capacity) { return static_cast<size_t>(index % capacity); }

    Delay delay_;
    std::vector<float> minValue_, average_;
    std::vector<unsigned> minIndex_;
    double sum_ = 0.0;
    float release_ = 0.0f, held_ = 1.0f;
    int length_ = 2, head_ = 0, count_ = 0, position_ = 0;
    unsigned time_ = 0;
};

} // namespace reka::dsp
