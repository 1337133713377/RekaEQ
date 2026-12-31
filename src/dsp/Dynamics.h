// Porte de bruit, compresseur, dé-esseur et limiteur. Tous liés en stéréo : même gain à gauche et à droite.
#pragma once

#include "Crossover.h"
#include "Oversampler.h"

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
    // `allowed` faux : ce n'est pas de la parole, la porte ne s'ouvre pas, quel que soit le niveau.
    float next(float left, float right, bool allowed = true) {
        const float level = level_.next(std::max(std::abs(left), std::abs(right)));
        if (allowed && (level > openAt_ || (open_ && level > closeAt_))) {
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

// Quatre caractères. Voix : crêtes et moyenne mêlées. Doux : lent, à la manière d'un compresseur optique.
// Punch : laisse passer l'attaque des syllabes. Serré : rapide et ferme.
enum class CompStyle { Voice, Smooth, Punch, Tight };

class Compressor {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        set(CompStyle::Voice, -20.0f, 3.0f, 6.0f, 120.0f);
        reset();
    }
    void reset() {
        fast_.reset();
        slow_.reset();
        power_ = 0.0f;
        smooth_ = 0.0f;
    }
    void set(CompStyle style, float thresholdDb, float ratio, float attackMs, float releaseMs) {
        struct Shape {
            float rms, knee, attack, slowRelease, slowPart, rmsMs;
        };
        static constexpr Shape shapes[] = {{0.5f, 8, 1.0f, 4, 0.4f, 12}, {1.0f, 16, 2.0f, 8, 0.7f, 30}, {0.8f, 6, 2.5f, 2, 0.2f, 20}, {0.0f, 3, 0.4f, 3, 0.3f, 5}};
        shape_ = shapes[static_cast<size_t>(style)].rms;
        knee_ = shapes[static_cast<size_t>(style)].knee;
        slowPart_ = shapes[static_cast<size_t>(style)].slowPart;
        threshold_ = thresholdDb;
        slope_ = 1.0f - 1.0f / std::max(1.0f, ratio);
        const float attack = attackMs * shapes[static_cast<size_t>(style)].attack;
        fast_.prepare(rate_, attack, releaseMs);
        // Second étage : il ne s'installe que si la compression dure, puis se relâche lentement. Moins de pompage.
        slow_.prepare(rate_, releaseMs * 1.5f, releaseMs * shapes[static_cast<size_t>(style)].slowRelease);
        rmsCoef_ = onePole(shapes[static_cast<size_t>(style)].rmsMs, rate_);
        smoothCoef_ = onePole(0.3f, rate_);
    }
    // Renvoie la réduction en dB (positive).
    float next(float left, float right) {
        const float peak = std::max(std::abs(left), std::abs(right));
        power_ = peak * peak + rmsCoef_ * (power_ - peak * peak);
        // +3 dB : un son tenu donne le même niveau en crête et en moyenne.
        const float level = (1.0f - shape_) * toDb(peak) + shape_ * (toDb(std::sqrt(power_)) + 3.0f);
        const float over = level - threshold_;
        float wanted = 0.0f;
        if (over > knee_ * 0.5f) wanted = slope_ * over;
        else if (over > -knee_ * 0.5f) wanted = slope_ * (over + knee_ * 0.5f) * (over + knee_ * 0.5f) / (2.0f * knee_);
        const float fast = fast_.next(wanted), slow = slow_.next(fast) * slowPart_;
        const float reduction = std::max(fast, slow);
        smooth_ = reduction + smoothCoef_ * (smooth_ - reduction);
        return smooth_;
    }

private:
    double rate_ = 48000.0;
    Envelope fast_, slow_;
    float threshold_ = 0, slope_ = 0, knee_ = 8, shape_ = 0, slowPart_ = 0, power_ = 0, rmsCoef_ = 0, smooth_ = 0, smoothCoef_ = 0;
};

// Baisse les aigus seulement quand les sifflantes dépassent le reste de la voix : il suit donc le niveau tout seul.
class DeEsser {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        frequency_ = 0.0f;
        setFrequency(6000.0f);
        high_.prepare(sampleRate, 0.8f, 45.0f);
        full_.prepare(sampleRate, 4.0f, 90.0f);
        gain_.prepare(sampleRate, 1.5f);
        reset();
    }
    // Tout ce qui est au-dessus est surveillé et baissé.
    void setFrequency(float hz) {
        if (hz == frequency_) return;
        frequency_ = hz;
        detector_.set(Coefs::make(FilterType::LowCut, rate_, static_cast<double>(hz), 0.8, 0.0));
        split_.set(rate_, static_cast<double>(hz) * 0.8);
    }
    void reset() {
        detector_.reset();
        split_.reset();
        high_.reset();
        full_.reset();
        gain_.snap(1.0f);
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
        for (int ch = 0; ch < 2; ++ch) {
            float lowPart = 0, highPart = 0;
            split_.process(ch, *samples[ch], lowPart, highPart);
            *samples[ch] = lowPart + g * highPart;
        }
        return -toDb(g);
    }

private:
    double rate_ = 48000.0;
    Biquad detector_;
    Envelope high_, full_;
    Smooth gain_;
    Crossover split_;
    float frequency_ = 0.0f;
};

// Anti-pop : le souffle d'un « P » ou d'un « B » est une bouffée de grave, soudaine et plus forte que la voix.
// Une voix grave, elle, est là depuis un moment et s'accompagne de médiums : elle n'est pas touchée.
class PopFilter {
public:
    void prepare(double sampleRate) {
        split_.set(sampleRate, 170.0);
        mids_.set(Coefs::make(FilterType::HighCut, sampleRate, 3000.0, 0.707, 0));
        fast_.prepare(sampleRate, 0.7f, 40.0f);
        slow_.prepare(sampleRate, 250.0f, 500.0f);
        mid_.prepare(sampleRate, 4.0f, 60.0f);
        gain_.prepare(sampleRate, 1.0f);
        reset();
    }
    void reset() {
        split_.reset();
        mids_.reset();
        fast_.reset();
        slow_.reset();
        mid_.reset();
        gain_.snap(1.0f);
    }
    // amount : 0 à 1. Renvoie la réduction du grave, en dB (positive).
    float process(float& left, float& right, float amount) {
        float low[2], high[2];
        split_.process(0, left, low[0], high[0]);
        split_.process(1, right, low[1], high[1]);
        const float fast = fast_.next(std::max(std::abs(low[0]), std::abs(low[1]))), slow = slow_.next(fast);
        const float mid = mid_.next(std::max(std::abs(mids_.process(0, high[0])), std::abs(mids_.process(1, high[1]))));
        float cut = 0.0f;
        if (fast > 0.004f) cut = std::clamp(1.6f * std::min(toDb(fast) - toDb(slow) - 4.0f, toDb(fast) - toDb(mid) - 3.0f), 0.0f, 24.0f);
        const float g = gain_.next(toGain(-cut * amount));
        left = low[0] * g + high[0];
        right = low[1] * g + high[1];
        return -toDb(g);
    }

private:
    Crossover split_;
    Biquad mids_;
    Envelope fast_, slow_, mid_;
    Smooth gain_;
};

// Arrondit les crêtes entre `from` et le plafond (1). En dessous, le son n'est pas touché.
inline float softClip(float x, float from = 0.5f) {
    const float a = std::abs(x);
    return a <= from ? x : std::copysign(from + (1.0f - from) * std::tanh((a - from) / (1.0f - from)), x);
}

// Limiteur à anticipation. Le minimum glissant suivi d'une moyenne de même longueur garantit qu'aucun
// échantillon ne dépasse le plafond, sans la distorsion d'un gain qui saute. La crête est mesurée entre les
// échantillons : c'est là que le convertisseur, ou l'encodeur de Discord, sature.
class Limiter {
public:
    static constexpr float lookaheadMs = 1.5f;

    void prepare(double sampleRate) {
        length_ = std::max(2, static_cast<int>(sampleRate * lookaheadMs * 0.001));
        delay_.prepare(length_ + TruePeak::latency);
        minValue_.assign(static_cast<size_t>(length_) + 1, 1.0f);
        minIndex_.assign(static_cast<size_t>(length_) + 1, 0);
        average_.assign(static_cast<size_t>(length_), 1.0f);
        release_ = onePole(45.0f, sampleRate);
        sustain_ = onePole(250.0f, sampleRate);
        sustainRelease_ = onePole(500.0f, sampleRate);
        reset();
    }
    void reset() {
        delay_.reset();
        detector_.reset();
        sustained_ = 1.0f;
        head_ = count_ = 0;
        time_ = 0;
        std::fill(average_.begin(), average_.end(), 1.0f);
        sum_ = static_cast<double>(length_);
        position_ = 0;
        held_ = 1.0f;
    }
    int latency() const { return length_ - 1 + TruePeak::latency; }

    // Renvoie le gain appliqué (1 : rien).
    float process(float& left, float& right, float ceiling) {
        const float peak = detector_.next(left, right);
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

        // Une crête isolée se relâche vite ; un passage fort garde un gain stable, qui remonte lentement.
        sustained_ = lowest + (lowest < sustained_ ? sustain_ : sustainRelease_) * (sustained_ - lowest);
        const float rest = std::min(1.0f, sustained_ * 1.12f);
        held_ = std::min(lowest, std::max(held_, rest + release_ * (held_ - rest)));
        auto& slot = average_[static_cast<size_t>(position_)];
        sum_ += static_cast<double>(held_) - static_cast<double>(slot);
        slot = held_;
        if (++position_ == length_) {
            position_ = 0;
            sum_ = 0.0; // recalculé à chaque tour : les arrondis ne s'accumulent pas
            for (float v : average_) sum_ += static_cast<double>(v);
        }
        const float gain = static_cast<float>(sum_ / length_);

        delay_.process(left, right, latency());
        left = std::clamp(left * gain, -ceiling, ceiling); // seulement pour l'arrondi du dernier bit
        right = std::clamp(right * gain, -ceiling, ceiling);
        return gain;
    }

private:
    static size_t at(int index, int capacity) { return static_cast<size_t>(index % capacity); }

    Delay delay_;
    TruePeak detector_;
    std::vector<float> minValue_, average_;
    std::vector<unsigned> minIndex_;
    double sum_ = 0.0;
    float release_ = 0.0f, sustain_ = 0.0f, sustainRelease_ = 0.0f, sustained_ = 1.0f, held_ = 1.0f;
    int length_ = 2, head_ = 0, count_ = 0, position_ = 0;
    unsigned time_ = 0;
};

} // namespace reka::dsp
