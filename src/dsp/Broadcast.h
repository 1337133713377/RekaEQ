// Le son « antenne » : densité multibande, basses et aigus enrichis d'harmoniques. Pour la voix comme pour la musique.
#pragma once

#include "Core.h"

namespace reka::dsp {

inline Coefs allPass(double sampleRate, double freq, double q) {
    const double w = 2.0 * pi * std::min(freq, sampleRate * 0.49) / sampleRate, alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
    const double b0 = (1.0 - alpha) / a0, b1 = -2.0 * std::cos(w) / a0;
    return {b0, b1, 1.0, b1, b0};
}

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

inline constexpr int broadcastBands = 4;

struct BroadcastTuning {
    std::array<double, 3> splits;                 // Hz
    std::array<float, broadcastBands> balanceDb;  // place de chaque bande par rapport au niveau d'ensemble
    std::array<float, broadcastBands> attackMs, releaseMs;
};

inline constexpr BroadcastTuning voiceTuning{{170.0, 900.0, 3800.0}, {-7, -4, -9, -16}, {6, 4, 3, 2}, {60, 30, 22, 18}};
inline constexpr BroadcastTuning musicTuning{{110.0, 700.0, 5000.0}, {-4, -6, -9, -15}, {30, 18, 10, 5}, {320, 240, 160, 110}};

// Compresseur à quatre bandes, vers le haut et vers le bas. Tout est mesuré par rapport au niveau d'ensemble :
// le réglage reste juste, que la source soit forte ou faible.
class MultibandDensity {
public:
    void prepare(double sampleRate, const BroadcastTuning& tuning) {
        tuning_ = tuning;
        for (size_t i = 0; i < 3; ++i) splits_[i].set(sampleRate, tuning.splits[i]);
        lowAlign_.set(allPass(sampleRate, tuning.splits[2], 0.70710678));
        highAlign_.set(allPass(sampleRate, tuning.splits[0], 0.70710678));
        for (size_t b = 0; b < broadcastBands; ++b) {
            power_[b].prepare(sampleRate, tuning.attackMs[b], tuning.releaseMs[b]);
            gain_[b].prepare(sampleRate, 4.0f);
        }
        fast_.prepare(sampleRate, 10.0f, 60.0f);
        slow_ = onePole(900.0f, sampleRate);
        quick_ = onePole(60.0f, sampleRate);
        reset();
    }
    void reset() {
        for (auto& s : splits_) s.reset();
        lowAlign_.reset();
        highAlign_.reset();
        for (auto& p : power_) p.reset();
        for (auto& g : gain_) g.snap(1.0f);
        fast_.reset();
        program_ = 0.0f;
        gainDb_ = {};
        countdown_ = 0;
    }
    void process(float& left, float& right, float amount) {
        const float now = 0.5f * (left * left + right * right), fast = fast_.next(now);
        // Le niveau d'ensemble ne descend pas pendant les silences : le souffle ne remonte pas entre deux mots.
        if (fast > 1.0e-6f && fast > program_ * 0.03f) program_ = now + (now > program_ && program_ < fast * 0.1f ? quick_ : slow_) * (program_ - now);

        std::array<std::array<float, broadcastBands>, 2> bands{};
        const float input[2] = {left, right};
        for (int ch = 0; ch < 2; ++ch) {
            auto& b = bands[static_cast<size_t>(ch)];
            float low = 0, high = 0;
            splits_[1].process(ch, input[ch], low, high);
            splits_[0].process(ch, lowAlign_.process(ch, low), b[0], b[1]);
            splits_[2].process(ch, highAlign_.process(ch, high), b[2], b[3]);
        }
        for (size_t b = 0; b < broadcastBands; ++b) power_[b].next(0.5f * (bands[0][b] * bands[0][b] + bands[1][b] * bands[1][b]));

        if (--countdown_ <= 0) {
            countdown_ = 16;
            const float program = 10.0f * std::log10(program_ + 1.0e-12f);
            for (size_t b = 0; b < broadcastBands; ++b) {
                const float relative = 10.0f * std::log10(power_[b].value() + 1.0e-12f) - program;
                const float wanted = (tuning_.balanceDb[b] - relative) * 0.85f * amount;
                // Une bande presque vide n'est pas remontée : ce serait du bruit.
                const float trust = std::clamp((relative + 42.0f) / 14.0f, 0.0f, 1.0f);
                gainDb_[b] = std::clamp(wanted, -14.0f, 9.0f * trust);
                target_[b] = toGain(gainDb_[b]);
            }
        }
        left = right = 0.0f;
        for (size_t b = 0; b < broadcastBands; ++b) {
            const float g = gain_[b].next(target_[b]);
            left += bands[0][b] * g;
            right += bands[1][b] * g;
        }
    }
    const std::array<float, broadcastBands>& gainsDb() const { return gainDb_; }

private:
    BroadcastTuning tuning_{};
    std::array<Crossover, 3> splits_;
    Biquad lowAlign_, highAlign_;
    std::array<Envelope, broadcastBands> power_;
    std::array<Smooth, broadcastBands> gain_;
    std::array<float, broadcastBands> gainDb_{}, target_{1, 1, 1, 1};
    Envelope fast_;
    float program_ = 0.0f, slow_ = 0.0f, quick_ = 0.0f;
    int countdown_ = 0;
};

// Fabrique les harmoniques 2 et 3 d'une bande. Le son est ramené à la même amplitude avant d'être plié :
// l'effet est le même à bas et à haut volume.
class Harmonics {
public:
    // Bande écoutée, puis bande gardée dans les harmoniques.
    void prepare(double sampleRate, double fromHz, double toHz, double keepFromHz, double keepToHz) {
        in_[0].set(Coefs::make(FilterType::LowCut, sampleRate, fromHz, 0.707, 0.0));
        in_[1].set(Coefs::make(FilterType::HighCut, sampleRate, toHz, 0.707, 0.0));
        out_[0].set(Coefs::make(FilterType::LowCut, sampleRate, keepFromHz, 0.707, 0.0));
        out_[1].set(Coefs::make(FilterType::HighCut, sampleRate, keepToHz, 0.707, 0.0));
        level_.prepare(sampleRate, 1.0f, 60.0f);
        reset();
    }
    void reset() {
        for (auto& f : in_) f.reset();
        for (auto& f : out_) f.reset();
        level_.reset();
    }
    void process(float& left, float& right, float amount) {
        float x[2] = {in_[1].process(0, in_[0].process(0, left)), in_[1].process(1, in_[0].process(1, right))};
        const float level = level_.next(std::max(std::abs(x[0]), std::abs(x[1])));
        float* output[2] = {&left, &right};
        for (int ch = 0; ch < 2; ++ch) {
            const float n = std::clamp(x[ch] / (level + 1.0e-5f), -1.0f, 1.0f);
            const float shaped = (0.6f * (2.0f * n * n - 1.0f) + 0.5f * (4.0f * n * n * n - 3.0f * n)) * level;
            *output[ch] += amount * out_[1].process(ch, out_[0].process(ch, shaped));
        }
    }

private:
    std::array<Biquad, 2> in_, out_;
    Envelope level_;
};

} // namespace reka::dsp
