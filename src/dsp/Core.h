// Briques communes du traitement. Aucune dépendance à JUCE : tout ce dossier se teste seul.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace reka::dsp {

inline constexpr double pi = 3.14159265358979323846;
inline constexpr float silenceDb = -120.0f;

inline float toGain(float db) { return std::pow(10.0f, db * 0.05f); }
inline float toDb(float gain) { return gain > 1.0e-6f ? 20.0f * std::log10(gain) : silenceDb; }

// Coefficient d'un lissage exponentiel qui parcourt 63 % du chemin en `ms`.
inline float onePole(float ms, double sampleRate) {
    return ms <= 0.0f ? 0.0f : static_cast<float>(std::exp(-1000.0 / (static_cast<double>(ms) * sampleRate)));
}

// Valeur qui rejoint sa cible sans claquement.
class Smooth {
public:
    void prepare(double sampleRate, float ms) { coef_ = onePole(ms, sampleRate); }
    void snap(float value) { value_ = value; }
    float next(float target) {
        value_ = target + coef_ * (value_ - target);
        return value_;
    }
    float value() const { return value_; }

private:
    float coef_ = 0.0f, value_ = 0.0f;
};

// Suiveur d'enveloppe, attaque et retour séparés.
class Envelope {
public:
    void prepare(double sampleRate, float attackMs, float releaseMs) {
        attack_ = onePole(attackMs, sampleRate);
        release_ = onePole(releaseMs, sampleRate);
    }
    void reset(float value = 0.0f) { value_ = value; }
    float next(float input) {
        value_ = input + (input > value_ ? attack_ : release_) * (value_ - input);
        return value_;
    }
    float value() const { return value_; }

private:
    float attack_ = 0.0f, release_ = 0.0f, value_ = 0.0f;
};

enum class FilterType { LowCut, LowShelf, Bell, HighShelf, HighCut, Notch };

struct Coefs {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    // Formules « Audio EQ Cookbook » de Robert Bristow-Johnson.
    static Coefs make(FilterType type, double sampleRate, double freq, double q, double gainDb) {
        freq = std::clamp(freq, 5.0, sampleRate * 0.49);
        q = std::max(q, 0.05);
        const double w = 2.0 * pi * freq / sampleRate, c = std::cos(w), alpha = std::sin(w) / (2.0 * q);
        const double A = std::pow(10.0, gainDb / 40.0), s = 2.0 * std::sqrt(A) * alpha;
        double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
        switch (type) {
        case FilterType::LowCut:
            b0 = (1 + c) / 2; b1 = -(1 + c); b2 = b0; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
            break;
        case FilterType::HighCut:
            b0 = (1 - c) / 2; b1 = 1 - c; b2 = b0; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
            break;
        case FilterType::Notch:
            b0 = 1; b1 = -2 * c; b2 = 1; a0 = 1 + alpha; a1 = -2 * c; a2 = 1 - alpha;
            break;
        case FilterType::Bell:
            b0 = 1 + alpha * A; b1 = -2 * c; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * c; a2 = 1 - alpha / A;
            break;
        case FilterType::LowShelf:
            b0 = A * ((A + 1) - (A - 1) * c + s); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - s);
            a0 = (A + 1) + (A - 1) * c + s; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - s;
            break;
        case FilterType::HighShelf:
            b0 = A * ((A + 1) + (A - 1) * c + s); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - s);
            a0 = (A + 1) - (A - 1) * c + s; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - s;
            break;
        }
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }

    double magnitude(double sampleRate, double freq) const {
        const double w = 2.0 * pi * freq / sampleRate, c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
        const double nr = b0 + b1 * c1 + b2 * c2, ni = b1 * s1 + b2 * s2;
        const double dr = 1 + a1 * c1 + a2 * c2, di = a1 * s1 + a2 * s2;
        return std::sqrt((nr * nr + ni * ni) / std::max(dr * dr + di * di, 1.0e-30));
    }
};

// Filtre du second ordre, stéréo (forme directe II transposée, en double : stable dans le grave).
class Biquad {
public:
    void set(const Coefs& coefs) { c_ = coefs; }
    void reset() { z_ = {}; }
    float process(int channel, float input) {
        auto& z = z_[static_cast<size_t>(channel)];
        const double x = input, y = c_.b0 * x + z[0];
        z[0] = c_.b1 * x - c_.a1 * y + z[1];
        z[1] = c_.b2 * x - c_.a2 * y;
        return static_cast<float>(y);
    }

private:
    Coefs c_;
    std::array<std::array<double, 2>, 2> z_{};
};

// Retard entier, stéréo.
class Delay {
public:
    void prepare(int maxSamples) {
        size_ = std::max(1, maxSamples + 1);
        for (auto& line : lines_) line.assign(static_cast<size_t>(size_), 0.0f);
        write_ = 0;
    }
    void reset() {
        for (auto& line : lines_) std::fill(line.begin(), line.end(), 0.0f);
    }
    // Un appel par échantillon : remplace `left` et `right` par leur valeur d'il y a `samples` échantillons.
    void process(float& left, float& right, int samples) {
        lines_[0][static_cast<size_t>(write_)] = left;
        lines_[1][static_cast<size_t>(write_)] = right;
        int read = write_ - std::clamp(samples, 0, size_ - 1);
        if (read < 0) read += size_;
        left = lines_[0][static_cast<size_t>(read)];
        right = lines_[1][static_cast<size_t>(read)];
        if (++write_ == size_) write_ = 0;
    }

private:
    std::array<std::vector<float>, 2> lines_;
    int size_ = 1, write_ = 0;
};

} // namespace reka::dsp
