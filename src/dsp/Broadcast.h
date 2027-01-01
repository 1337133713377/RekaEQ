// Le son « antenne » : densité multibande, basses et aigus enrichis d'harmoniques. Pour la voix comme pour la musique.
#pragma once

#include "Crossover.h"

namespace reka::dsp {

inline Coefs allPass(double sampleRate, double freq, double q) {
    const double w = 2.0 * pi * std::min(freq, sampleRate * 0.49) / sampleRate, alpha = std::sin(w) / (2.0 * q), a0 = 1.0 + alpha;
    const double b0 = (1.0 - alpha) / a0, b1 = -2.0 * std::cos(w) / a0;
    return {b0, b1, 1.0, b1, b0};
}

inline constexpr int broadcastBands = 4;

struct BroadcastTuning {
    std::array<double, 3> splits;                 // Hz
    std::array<float, broadcastBands> balanceDb;  // place de chaque bande par rapport au niveau d'ensemble
    std::array<float, broadcastBands> attackMs, releaseMs;
    std::array<float, broadcastBands> impact, impactMs; // part des attaques renforcée, et durée au-delà de laquelle un son est « tenu »
    float maxBoostDb; // au-delà, les consonnes s'aplatissent : mesuré sur de vraies voix
};

inline constexpr BroadcastTuning voiceTuning{{170.0, 900.0, 3800.0}, {-7, -4.5f, -6.5f, -12.5f}, {12, 8, 6, 4}, {60, 30, 22, 18}, {0.35f, 0.8f, 1.0f, 0.7f}, {220, 150, 110, 80}, 4.0f};
inline constexpr BroadcastTuning musicTuning{{110.0, 700.0, 5000.0}, {-5, -7, -8.5f, -12.5f}, {30, 18, 10, 5}, {320, 240, 160, 110}, {1.0f, 0.7f, 1.0f, 0.8f}, {180, 120, 75, 55}, 6.0f};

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
            // Le coup, puis ce qui l'entoure : leur écart n'est grand que pendant une attaque.
            hit_[b].prepare(sampleRate, b == 0 ? 3.0f : 0.8f, b == 0 ? 45.0f : 20.0f);
            around_[b].prepare(sampleRate, tuning.impactMs[b], 180.0f);
            punch_[b].prepare(sampleRate, b == 0 ? 1.5f : 0.35f, b == 0 ? 30.0f : 12.0f);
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
        for (auto* group : {&hit_, &around_, &punch_})
            for (auto& e : *group) e.reset();
        punchDb_ = {};
        fast_.reset();
        program_ = 0.0f;
        gainDb_ = {};
        countdown_ = 0;
    }
    // trimDb : la place voulue pour chaque bande, en plus de l'équilibre de départ.
    // impact : 0 à 1, renforce les attaques après la compression, qui les aurait rabotées.
    void process(float& left, float& right, float amount, const std::array<float, broadcastBands>& trimDb, float impact = 0.0f) {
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
        for (size_t b = 0; b < broadcastBands; ++b) {
            const float power = 0.5f * (bands[0][b] * bands[0][b] + bands[1][b] * bands[1][b]);
            power_[b].next(power);
            around_[b].next(hit_[b].next(power));
        }

        if (--countdown_ <= 0) {
            countdown_ = 8;
            const float program = 10.0f * std::log10(program_ + 1.0e-12f);
            for (size_t b = 0; b < broadcastBands; ++b) {
                const float relative = 10.0f * std::log10(power_[b].value() + 1.0e-12f) - program;
                const float wanted = (tuning_.balanceDb[b] - relative) * 0.7f * amount;
                // Une bande presque vide n'est pas remontée : ce serait du bruit.
                const float trust = std::clamp((relative + 42.0f) / 14.0f, 0.0f, 1.0f);
                gainDb_[b] = std::clamp(wanted, -14.0f, tuning_.maxBoostDb * trust);
                const float rise = 10.0f * std::log10((hit_[b].value() + 1.0e-10f) / (around_[b].value() + 1.0e-10f)) - 1.0f;
                punchDb_[b] = std::clamp(rise * 1.8f, 0.0f, 10.0f) * tuning_.impact[b] * impact * trust;
                target_[b] = toGain(gainDb_[b] + trimDb[b]);
            }
        }
        left = right = 0.0f;
        for (size_t b = 0; b < broadcastBands; ++b) {
            const float g = gain_[b].next(target_[b]) * toGain(punch_[b].next(punchDb_[b]));
            left += bands[0][b] * g;
            right += bands[1][b] * g;
        }
    }
    const std::array<float, broadcastBands>& gainsDb() const { return gainDb_; } // sans les décalages choisis

private:
    BroadcastTuning tuning_{};
    std::array<Crossover, 3> splits_;
    Biquad lowAlign_, highAlign_;
    std::array<Envelope, broadcastBands> power_, hit_, around_, punch_;
    std::array<Smooth, broadcastBands> gain_;
    std::array<float, broadcastBands> gainDb_{}, punchDb_{}, target_{1, 1, 1, 1};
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

// Crée l'octave du dessous de la basse (28 à 60 Hz). Un Discord ordinaire la baisse d'environ 6 dB ; en
// stéréo et en mode musique, elle passe entière. Un casque ou un caisson la rend bien. Le signe est inversé une période sur deux, ce qui divise la fréquence par deux.
class SubOctave {
public:
    void prepare(double sampleRate) {
        in_[0].set(Coefs::make(FilterType::LowCut, sampleRate, 52.0, 0.8, 0));
        in_[1].set(Coefs::make(FilterType::HighCut, sampleRate, 105.0, 0.8, 0));
        out_[0].set(Coefs::make(FilterType::HighCut, sampleRate, 58.0, 0.8, 0));
        out_[1].set(Coefs::make(FilterType::HighCut, sampleRate, 75.0, 0.707, 0));
        out_[2].set(Coefs::make(FilterType::LowCut, sampleRate, 27.0, 0.707, 0));
        reset();
    }
    void reset() {
        for (auto& f : in_) f.reset();
        for (auto& f : out_) f.reset();
        previous_ = 0.0f;
        sign_ = 1.0f;
    }
    float next(float mono) {
        const float x = in_[1].process(0, in_[0].process(0, mono));
        if (previous_ < 0.0f && x >= 0.0f) sign_ = -sign_;
        previous_ = x;
        float y = x * sign_;
        for (auto& f : out_) y = f.process(0, y);
        return y;
    }

private:
    std::array<Biquad, 2> in_;
    std::array<Biquad, 3> out_;
    float previous_ = 0.0f, sign_ = 1.0f;
};

} // namespace reka::dsp
