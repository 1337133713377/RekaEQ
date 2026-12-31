// « Régler sur ma voix » : dix secondes de parole suffisent pour mesurer le micro, la pièce et la voix.
// Tout se fait hors du thread audio, sur un enregistrement brut.
#pragma once

#include "Matched.h"

#include <algorithm>
#include <vector>

namespace reka::dsp {

struct Calibration {
    enum class Problem { None, TooQuiet, NoSpeech };
    Problem problem = Problem::None;
    int input = 0;           // 0 mono, 1 gauche, 2 droite
    bool clipped = false;
    float noiseDb = -90, speechDb = -30, pitchHz = 0; // mesuré
    float inputGainDb = 0, gateDb = -50, denoise = 85, lowCutHz = 80;
    float lowDb = 0, presenceDb = 0, airDb = 0, deess = 50, deessHz = 6000;
};

namespace detail {

inline float percentile(std::vector<float> values, double part) {
    if (values.empty()) return silenceDb;
    const auto at = static_cast<size_t>(part * static_cast<double>(values.size() - 1));
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(at), values.end());
    return values[at];
}

// Énergie d'une bande dans chaque tranche de 20 ms.
inline std::vector<double> bandFrames(const std::vector<float>& x, double rate, double from, double to, size_t frame) {
    std::array<Biquad, 4> f;
    f[0].set(matched(FilterType::LowCut, rate, from, 0.5412, 0));
    f[1].set(matched(FilterType::LowCut, rate, from, 1.3066, 0));
    f[2].set(matched(FilterType::HighCut, rate, std::min(to, rate * 0.45), 0.5412, 0));
    f[3].set(matched(FilterType::HighCut, rate, std::min(to, rate * 0.45), 1.3066, 0));
    std::vector<double> out(x.size() / frame, 0.0);
    for (size_t i = 0; i < out.size() * frame; ++i) {
        float y = x[i];
        for (auto& filter : f) y = filter.process(0, y);
        out[i / frame] += static_cast<double>(y) * static_cast<double>(y) / static_cast<double>(frame);
    }
    return out;
}

// Hauteur médiane de la voix, par autocorrélation sur les tranches voisées.
inline float medianPitch(const std::vector<float>& x, double rate, const std::vector<float>& levels, float speechDb, size_t frame) {
    const int step = std::max(1, static_cast<int>(rate / 8000.0));
    Biquad low;
    low.set(Coefs::make(FilterType::HighCut, rate, 900.0, 0.707, 0));
    std::vector<float> small;
    small.reserve(x.size() / static_cast<size_t>(step) + 1);
    for (size_t i = 0; i < x.size(); ++i) {
        const float y = low.process(0, x[i]);
        if (i % static_cast<size_t>(step) == 0) small.push_back(y);
    }
    const double r = rate / step;
    const int shortest = static_cast<int>(r / 350.0), longest = static_cast<int>(r / 65.0), window = static_cast<int>(r * 0.04);
    std::vector<float> found;
    for (size_t k = 0; k < levels.size(); k += 2) {
        const size_t at = k * frame / static_cast<size_t>(step);
        if (levels[k] < speechDb - 6.0f || at + static_cast<size_t>(window + longest) >= small.size()) continue;
        std::vector<double> corr(static_cast<size_t>(longest) + 2, 0.0);
        double best = 0;
        for (int lag = shortest; lag <= longest; ++lag) {
            double xy = 0, xx = 1e-12, yy = 1e-12;
            for (int i = 0; i < window; ++i) {
                const double a = static_cast<double>(small[at + static_cast<size_t>(i)]), b = static_cast<double>(small[at + static_cast<size_t>(i + lag)]);
                xy += a * b;
                xx += a * a;
                yy += b * b;
            }
            corr[static_cast<size_t>(lag)] = xy / std::sqrt(xx * yy);
            best = std::max(best, corr[static_cast<size_t>(lag)]);
        }
        if (best < 0.6) continue;
        for (int lag = shortest + 1; lag < longest; ++lag) { // le premier sommet presque aussi haut : pas l'octave du dessous
            const auto c = corr[static_cast<size_t>(lag)];
            if (c > 0.95 * best && c >= corr[static_cast<size_t>(lag - 1)] && c >= corr[static_cast<size_t>(lag + 1)]) {
                found.push_back(static_cast<float>(r / lag));
                break;
            }
        }
    }
    return found.size() < 5 ? 0.0f : percentile(found, 0.5);
}

} // namespace detail

inline Calibration calibrate(const std::vector<float>& left, const std::vector<float>& right, double rate) {
    using namespace detail;
    Calibration c;
    const auto frame = static_cast<size_t>(rate * 0.02);
    const size_t frames = std::min(left.size(), right.size()) / frame;
    if (frames < 50) {
        c.problem = Calibration::Problem::NoSpeech;
        return c;
    }
    const auto levelsOf = [&](const std::vector<float>& x) {
        std::vector<float> out(frames);
        for (size_t k = 0; k < frames; ++k) {
            double sum = 0;
            for (size_t i = 0; i < frame; ++i) sum += static_cast<double>(x[k * frame + i]) * static_cast<double>(x[k * frame + i]);
            out[k] = static_cast<float>(10.0 * std::log10(sum / static_cast<double>(frame) + 1e-12));
        }
        return out;
    };
    // Carte son à deux entrées : le micro n'est souvent que d'un côté.
    const float l = percentile(levelsOf(left), 0.85), r = percentile(levelsOf(right), 0.85);
    c.input = l > r + 12.0f ? 1 : r > l + 12.0f ? 2 : 0;
    std::vector<float> x(frames * frame);
    for (size_t i = 0; i < x.size(); ++i) {
        x[i] = c.input == 1 ? left[i] : c.input == 2 ? right[i] : 0.5f * (left[i] + right[i]);
        c.clipped = c.clipped || std::abs(left[i]) > 0.99f || std::abs(right[i]) > 0.99f;
    }
    // Le grondement (climatisation, table) ne compte ni comme voix, ni comme bruit audible.
    Biquad rumble;
    rumble.set(Coefs::make(FilterType::LowCut, rate, 70.0, 0.707, 0));
    for (float& v : x) v = rumble.process(0, v);
    const auto levels = levelsOf(x);
    c.noiseDb = percentile(levels, 0.08);
    c.speechDb = percentile(levels, 0.80);
    const float distance = c.speechDb - c.noiseDb;
    if (c.speechDb < -62.0f) c.problem = Calibration::Problem::TooQuiet;
    else if (distance < 9.0f) c.problem = Calibration::Problem::NoSpeech;
    if (c.problem != Calibration::Problem::None) return c;

    c.inputGainDb = std::clamp(-24.0f - c.speechDb, -24.0f, 30.0f);
    c.denoise = distance > 45.0f ? 60.0f : distance > 28.0f ? 85.0f : 100.0f;
    // La porte s'ouvre bien au-dessus du bruit, mais au moins 18 dB sous la voix : les fins de mots passent.
    c.gateDb = std::clamp(std::min(c.noiseDb + 0.45f * distance, c.speechDb - 18.0f) + c.inputGainDb, -75.0f, -30.0f);
    c.pitchHz = medianPitch(x, rate, levels, c.speechDb, frame);
    c.lowCutHz = c.pitchHz > 0 ? std::clamp(0.68f * c.pitchHz, 55.0f, 110.0f) : 80.0f;

    // Timbre : la moitié du chemin vers une voix d'antenne équilibrée. Au-delà, on n'entendrait plus la personne.
    const std::array<std::array<double, 2>, 6> edges{{{80, 170}, {170, 400}, {400, 1200}, {1200, 3500}, {3500, 7500}, {7500, 15000}}};
    std::array<float, 6> band{};
    std::vector<double> body(frames), hiss(frames);
    for (size_t b = 0; b < edges.size(); ++b) {
        const auto energy = bandFrames(x, rate, edges[b][0], edges[b][1], frame);
        double sum = 0;
        for (size_t k = 0; k < frames; ++k)
            if (levels[k] > c.speechDb - 15.0f) sum += energy[k];
        band[b] = static_cast<float>(10.0 * std::log10(sum + 1e-12));
        for (size_t k = 0; k < frames; ++k) (b < 4 ? body : hiss)[k] += energy[k];
    }
    const auto off = [&](size_t b, float wanted) { return wanted - (band[b] - band[2]); };
    c.lowDb = std::clamp(0.5f * std::min(off(0, 1.0f), off(1, 3.0f)), -5.0f, 3.5f);
    c.presenceDb = std::clamp(0.5f * (0.6f * off(3, -5.0f) + 0.4f * off(4, -12.0f)), -4.0f, 5.0f);
    // Presque rien au-dessus de 7,5 kHz : micro de casque ou Bluetooth. Pousser n'apporterait que du souffle.
    c.airDb = band[5] - band[2] < -32.0f ? 0.0f : std::clamp(0.4f * off(5, -20.0f), -3.0f, 5.0f);

    // Sifflantes : les tranches où l'aigu domine le reste de la voix.
    std::vector<float> ratio;
    std::vector<size_t> sharp;
    for (size_t k = 0; k < frames; ++k) {
        if (levels[k] < c.speechDb - 25.0f) continue;
        const auto part = static_cast<float>(10.0 * std::log10((hiss[k] + 1e-14) / (body[k] + 1e-14)));
        ratio.push_back(part);
        if (part > 0.0f) sharp.push_back(k);
    }
    const float strongest = percentile(ratio, 0.95);
    c.deess = std::clamp(45.0f + 4.0f * strongest, 20.0f, 85.0f);
    double best = 0;
    for (double f = 4000; f <= std::min(9500.0, rate * 0.4); f *= 1.15) {
        const auto energy = bandFrames(x, rate, f / 1.12, f * 1.12, frame);
        double sum = 0;
        for (size_t k : sharp) sum += energy[k];
        if (sum > best) {
            best = sum;
            c.deessHz = std::clamp(static_cast<float>(f * 0.85), 3500.0f, 8500.0f); // un peu en dessous du sommet
        }
    }
    return c;
}

} // namespace reka::dsp
