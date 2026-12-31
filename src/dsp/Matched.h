// Filtres accordés sur leur modèle analogique jusqu'à la fréquence de Nyquist.
//
// Les formules habituelles (Coefs::make) écrasent les aigus : à 48 kHz, une cloche à 15 kHz devient trop étroite.
// Ici, les pôles viennent du filtre analogique et les zéros sont calculés pour retrouver son gain en trois points
// (méthode de Martin Vicanek, « Matched Second Order Digital Filters », 2016).
#pragma once

#include "Core.h"

#include <complex>

namespace reka::dsp {

// Gain du filtre analogique, à la fréquence f / f0.
inline double analogMagnitude(FilterType type, double ratio, double q, double gainDb) {
    const std::complex<double> s(0.0, ratio), s2 = s * s;
    const double A = std::pow(10.0, gainDb / 40.0), root = std::sqrt(A) / q;
    switch (type) {
    case FilterType::LowCut: return std::abs(s2 / (s2 + s / q + 1.0));
    case FilterType::HighCut: return std::abs(1.0 / (s2 + s / q + 1.0));
    case FilterType::Notch: return std::abs((s2 + 1.0) / (s2 + s / q + 1.0));
    case FilterType::Bell: return std::abs((s2 + s * (A / q) + 1.0) / (s2 + s / (A * q) + 1.0));
    case FilterType::LowShelf: return std::abs(A * (s2 + root * s + A) / (A * s2 + root * s + 1.0));
    case FilterType::HighShelf: return std::abs(A * (A * s2 + root * s + 1.0) / (s2 + root * s + A));
    }
    return 1.0;
}

inline Coefs matched(FilterType type, double sampleRate, double freq, double q, double gainDb) {
    freq = std::clamp(freq, 5.0, sampleRate * 0.49);
    q = std::max(q, 0.05);
    const bool gained = type == FilterType::Bell || type == FilterType::LowShelf || type == FilterType::HighShelf;
    if (gained && std::abs(gainDb) < 1.0e-4) return {};
    // Une coupe est l'inverse exact d'une bosse. On calcule le sens dont les pôles restent loin de Nyquist.
    const bool invert = gained && (type == FilterType::HighShelf ? gainDb > 0.0 : gainDb < 0.0);
    const double gain = invert ? -gainDb : gainDb, A = std::pow(10.0, gain / 40.0);
    const double w0 = 2.0 * pi * freq / sampleRate;
    double pole = w0, poleQ = q;
    if (type == FilterType::Bell) poleQ = A * q;
    if (type == FilterType::LowShelf) pole = w0 / std::sqrt(A);
    if (type == FilterType::HighShelf) pole = w0 * std::sqrt(A);

    const double d = 1.0 / (2.0 * poleQ), decay = std::exp(-d * pole);
    const double a1 = d <= 1.0 ? -2.0 * decay * std::cos(std::sqrt(1.0 - d * d) * pole)
                               : -(std::exp((std::sqrt(d * d - 1.0) - d) * pole) + std::exp((-std::sqrt(d * d - 1.0) - d) * pole));
    const double a2 = decay * decay;
    const double A0 = (1 + a1 + a2) * (1 + a1 + a2), A1 = (1 - a1 + a2) * (1 - a1 + a2), A2 = -4 * a2;
    const double p1 = std::pow(std::sin(w0 * 0.5), 2), p0 = 1 - p1, p2 = 4 * p0 * p1;
    const double den = A0 * p0 + A1 * p1 + A2 * p2;
    const auto wanted = [&](double ratio) { return std::pow(analogMagnitude(type, ratio, q, gain), 2); };

    double b0, b1, b2;
    if (type == FilterType::LowCut) {
        b0 = std::sqrt(den) / (4 * p1) * q;
        b1 = -2 * b0;
        b2 = b0;
    } else {
        const double B0 = A0 * wanted(0.0), B1 = A1 * wanted(pi / w0), B2 = (den * wanted(1.0) - B0 * p0 - B1 * p1) / p2;
        const double r0 = std::sqrt(std::max(B0, 0.0)), r1 = std::sqrt(std::max(B1, 0.0)), W = 0.5 * (r0 + r1);
        b0 = 0.5 * (W + std::sqrt(std::max(W * W + B2, 0.0)));
        b1 = 0.5 * (r0 - r1);
        b2 = -B2 / (4 * std::max(b0, 1.0e-12));
    }
    if (!invert) return {b0, b1, b2, a1, a2};
    return {1.0 / b0, a1 / b0, a2 / b0, b1 / b0, b2 / b0};
}

} // namespace reka::dsp
