// Suréchantillonnage ×4 : une saturation y fabrique ses harmoniques sans qu'elles se replient dans l'audible.
#pragma once

#include "Core.h"

namespace reka::dsp {

class Oversampler {
public:
    static constexpr int factor = 4, taps = 129; // retard : (129 − 1) / 4 = 32 échantillons
    static constexpr int latency = (taps - 1) / factor;

    void prepare() {
        double sum = 0;
        for (int i = 0; i < taps; ++i) {
            const double t = i - (taps - 1) / 2, x = pi * t / factor;
            const double r = 2.0 * t / (taps - 1);
            fir_[static_cast<size_t>(i)] = static_cast<float>((i == (taps - 1) / 2 ? 1.0 : std::sin(x) / x) * bessel(8.0 * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel(8.0));
            sum += static_cast<double>(fir_[static_cast<size_t>(i)]);
        }
        for (auto& c : fir_) c = static_cast<float>(static_cast<double>(c) / sum);
        reset();
    }
    void reset() {
        for (auto& line : in_) line.fill(0.0f);
        for (auto& line : out_) line.fill(0.0f);
        inAt_ = outAt_ = 0;
    }
    // Passe les deux canaux par `shape`, appelée à quatre fois la fréquence de départ.
    template <typename Shape>
    void process(float& left, float& right, Shape&& shape) {
        float* io[2] = {&left, &right};
        inAt_ = inAt_ == 0 ? inLength - 1 : inAt_ - 1;
        for (size_t ch = 0; ch < 2; ++ch) in_[ch][at(inAt_)] = in_[ch][at(inAt_ + inLength)] = *io[ch];
        for (int phase = 0; phase < factor; ++phase) {
            outAt_ = outAt_ == 0 ? taps - 1 : outAt_ - 1;
            for (size_t ch = 0; ch < 2; ++ch) {
                float sum = 0.0f;
                const float* x = in_[ch].data() + inAt_;
                for (int k = phase, n = 0; k < taps; k += factor, ++n) sum += fir_[at(k)] * x[n];
                const float y = shape(sum * factor);
                out_[ch][at(outAt_)] = out_[ch][at(outAt_ + taps)] = y;
            }
            if (phase == 0)
                for (size_t ch = 0; ch < 2; ++ch) {
                    float sum = 0.0f;
                    const float* y = out_[ch].data() + outAt_;
                    for (int k = 0; k < taps; ++k) sum += fir_[at(k)] * y[k];
                    *io[ch] = sum;
                }
        }
    }

private:
    static constexpr int inLength = taps / factor + 1;
    static size_t at(int i) { return static_cast<size_t>(i); }
    static double bessel(double x) {
        double sum = 1, term = 1;
        for (int k = 1; k < 30; ++k) sum += term *= (x / (2 * k)) * (x / (2 * k));
        return sum;
    }
    std::array<float, taps> fir_{};
    std::array<std::array<float, 2 * inLength>, 2> in_{};
    std::array<std::array<float, 2 * taps>, 2> out_{};
    int inAt_ = 0, outAt_ = 0;
};

// Crête réelle du signal entre deux échantillons (×4), avec 16 échantillons de retard.
class TruePeak {
public:
    static constexpr int latency = 16;
    TruePeak() {
        for (int p = 0; p < 4; ++p)
            for (int k = 0; k < length; ++k) {
                const double t = p * 0.25 + k - latency, x = pi * t;
                fir_[static_cast<size_t>(p)][static_cast<size_t>(k)] =
                    static_cast<float>((std::abs(t) < 1e-9 ? 1.0 : std::sin(x) / x) * std::pow(std::cos(0.5 * pi * std::min(1.0, std::abs(t) / (latency + 0.5))), 2));
            }
    }
    void reset() {
        for (auto& line : x_) line.fill(0.0f);
        at_ = 0;
    }
    float next(float left, float right) {
        at_ = at_ == 0 ? length - 1 : at_ - 1;
        const float input[2] = {left, right};
        float peak = 0.0f;
        for (size_t ch = 0; ch < 2; ++ch) {
            x_[ch][static_cast<size_t>(at_)] = x_[ch][static_cast<size_t>(at_ + length)] = input[ch];
            const float* x = x_[ch].data() + at_;
            for (const auto& fir : fir_) {
                float sum = 0.0f;
                for (int k = 0; k < length; ++k) sum += fir[static_cast<size_t>(k)] * x[k];
                peak = std::max(peak, std::abs(sum));
            }
        }
        return peak;
    }

private:
    static constexpr int length = 2 * latency + 1;
    std::array<std::array<float, length>, 4> fir_{};
    std::array<std::array<float, 2 * length>, 2> x_{};
    int at_ = 0;
};

} // namespace reka::dsp
