#include "Eq.h"
#include "common/Ui.h"

#include <juce_dsp/juce_dsp.h>

namespace reka {

using namespace juce;
using dsp::eqBands;
using dsp::FilterType;

static StringArray typeNames() {
    return {"Coupe-bas", "Plateau grave", "Cloche", "Plateau aigu", "Coupe-haut", String::fromUTF8("Réjection")};
}

static Layout eqLayout() {
    static constexpr struct { int type; float freq; } start[eqBands] = {{0, 80}, {1, 120}, {2, 250}, {2, 500}, {2, 1500}, {2, 4000}, {3, 10000}, {4, 16000}};
    Layout l;
    for (int b = 0; b < eqBands; ++b) {
        const auto name = [b](const char* what) { return ("Bande " + String(b + 1) + " " + String::fromUTF8(what)).toStdString(); };
        const auto id = [b](const char* field) { return EqProcessor::id(b, field).toStdString(); };
        addBool(l, id("on").c_str(), name("active").c_str(), false);
        addChoice(l, id("type").c_str(), name("forme").c_str(), typeNames(), start[b].type);
        addFloat(l, id("freq").c_str(), name("fréquence").c_str(), 20, 20000, start[b].freq, "Hz", 0, 640);
        addFloat(l, id("gain").c_str(), name("gain").c_str(), -18, 18, 0, "dB");
        addFloat(l, id("q").c_str(), name("largeur (Q)").c_str(), 0.1f, 24, 0.71f, "", 2, 1);
        addChoice(l, id("slope").c_str(), name("pente").c_str(), {"12 dB/oct", "24 dB/oct", "48 dB/oct"}, 0);
        addChoice(l, id("channel").c_str(), name("canal").c_str(), {String::fromUTF8("Stéréo"), "Milieu", String::fromUTF8("Côtés")}, 0);
        addFloat(l, id("range").c_str(), name("dynamique").c_str(), -18, 18, 0, "dB");
        addFloat(l, id("threshold").c_str(), name("seuil").c_str(), -70, 0, -36, "dB", 0);
    }
    addFloat(l, "output", "Sortie", -24, 24, 0, "dB");
    return l;
}

static std::vector<Preset> eqPresets() {
    const auto n = [](const char* text) { return String::fromUTF8(text); };
    return {
        {n("À plat"), {}},
        {n("Voix claire"), {{"b1_on", 1}, {"b1_freq", 90}, {"b3_on", 1}, {"b3_freq", 300}, {"b3_gain", -3}, {"b3_q", 1}, {"b6_on", 1}, {"b6_freq", 3800}, {"b6_gain", 3}, {"b7_on", 1}, {"b7_gain", 2}}},
        {n("Voix pro, dynamique"), {{"b1_on", 1}, {"b1_freq", 80}, {"b1_slope", 1}, {"b2_on", 1}, {"b2_type", 2}, {"b2_freq", 220}, {"b2_q", 1.2f}, {"b2_range", -6}, {"b2_threshold", -34}, {"b4_on", 1}, {"b4_freq", 450}, {"b4_gain", -2}, {"b4_q", 1.2f}, {"b6_on", 1}, {"b6_freq", 3500}, {"b6_gain", 2.5f}, {"b6_range", -4}, {"b6_threshold", -32}, {"b7_on", 1}, {"b7_freq", 11000}, {"b7_gain", 3}}},
        {n("Musique large, basse au centre"), {{"b1_on", 1}, {"b1_freq", 130}, {"b1_slope", 1}, {"b1_channel", 2}, {"b2_on", 1}, {"b2_freq", 70}, {"b2_gain", 3}, {"b7_on", 1}, {"b7_freq", 9000}, {"b7_gain", 3}, {"b7_channel", 2}}},
        {n("Voix radio"), {{"b1_on", 1}, {"b1_freq", 60}, {"b2_on", 1}, {"b2_freq", 150}, {"b2_gain", 4}, {"b4_on", 1}, {"b4_freq", 450}, {"b4_gain", -4}, {"b4_q", 1}, {"b6_on", 1}, {"b6_freq", 4500}, {"b6_gain", 3}}},
        {n("Micro trop nasillard"), {{"b1_on", 1}, {"b1_freq", 90}, {"b5_on", 1}, {"b5_freq", 1000}, {"b5_gain", -5}, {"b5_q", 1.6f}, {"b7_on", 1}, {"b7_gain", 1.5f}}},
        {n("Ronflement 50 Hz"), {{"b1_on", 1}, {"b1_freq", 70}, {"b2_on", 1}, {"b2_type", 5}, {"b2_freq", 50}, {"b2_q", 8}, {"b3_on", 1}, {"b3_type", 5}, {"b3_freq", 100}, {"b3_q", 8}, {"b4_on", 1}, {"b4_type", 5}, {"b4_freq", 150}, {"b4_q", 8}}},
        {n("Musique sous une voix"), {{"b1_on", 1}, {"b1_freq", 40}, {"b5_on", 1}, {"b5_freq", 2200}, {"b5_gain", -4}, {"b5_q", 0.6f}}},
        {n("Effet téléphone"), {{"b1_on", 1}, {"b1_freq", 400}, {"b1_q", 0.9f}, {"b5_on", 1}, {"b5_freq", 1500}, {"b5_gain", 5}, {"b8_on", 1}, {"b8_freq", 3200}, {"b8_q", 0.9f}}},
    };
}

EqProcessor::EqProcessor() : RekaProcessor("REKA EQ", eqLayout(), eqPresets()) {
    for (int b = 0; b < eqBands; ++b) {
        const auto get = [&](const char* field) { return apvts.getRawParameterValue(id(b, field)); };
        raw_[static_cast<size_t>(b)] = {get("on"), get("type"), get("freq"), get("gain"), get("q"), get("slope"), get("channel"), get("range"), get("threshold")};
    }
}

void EqProcessor::prepareDsp(double sampleRate, int) {
    eq_.prepare(sampleRate);
    for (auto& f : soloFilter_) f.reset();
    soloMix_.prepare(sampleRate, 8.0f);
    soloMix_.snap(0.0f);
}

dsp::EqParams EqProcessor::params() const {
    dsp::EqParams p;
    for (size_t b = 0; b < eqBands; ++b) {
        const auto& r = raw_[b];
        p.bands[b] = {r.on->load() > 0.5f, static_cast<FilterType>(static_cast<int>(r.type->load())), r.freq->load(), r.gain->load(), r.q->load(),
                      static_cast<int>(r.slope->load()), static_cast<dsp::EqChannel>(static_cast<int>(r.channel->load())), r.range->load(), r.threshold->load()};
    }
    p.outputDb = value("output");
    return p;
}

void EqProcessor::processDsp(float* left, float* right, int count) {
    const auto p = params();
    eq_.process(left, right, count, p);
    const int band = solo.load(std::memory_order_relaxed);
    if (band >= 0 || soloMix_.value() > 1.0e-4f) {
        if (band >= 0) {
            const auto& b = p.bands[static_cast<size_t>(std::min(band, eqBands - 1))];
            const double q = jlimit(0.7, 6.0, static_cast<double>(b.q)), rate = getSampleRate(), freq = static_cast<double>(b.freq);
            soloFilter_[0].set(dsp::Coefs::make(FilterType::LowCut, rate, freq * std::pow(2.0, -0.5 / q), 0.9, 0));
            soloFilter_[1].set(dsp::Coefs::make(FilterType::HighCut, rate, freq * std::pow(2.0, 0.5 / q), 0.9, 0));
        }
        for (int i = 0; i < count; ++i) {
            const float mix = soloMix_.next(band >= 0 ? 1.0f : 0.0f);
            left[i] += mix * (soloFilter_[1].process(0, soloFilter_[0].process(0, left[i])) - left[i]);
            right[i] += mix * (soloFilter_[1].process(1, soloFilter_[0].process(1, right[i])) - right[i]);
        }
    }
    for (size_t b = 0; b < eqBands; ++b) dynamicDb[b].store(eq_.dynamicDb()[b], std::memory_order_relaxed);
    const auto scope = fifo.write(count); // plein (fenêtre fermée) : on n'écrit pas
    int at = 0;
    scope.forEach([&](int index) {
        fifoData[static_cast<size_t>(index)] = 0.5f * (left[at] + right[at]);
        ++at;
    });
}

namespace {

Colour bandColour(int band) { return Colour::fromHSV(std::fmod(0.58f + 0.125f * static_cast<float>(band), 1.0f), 0.62f, 0.98f, 1.0f); }

// Spectre, courbe et points à déplacer.
class Graph : public Component, public SettableTooltipClient {
public:
    explicit Graph(EqProcessor& p) : eq_(p) {
        setTooltip(ui::utf8("Double-clic : ajouter ou retirer une bande. Glisser : fréquence et gain. Molette : largeur. Clic droit : forme. Alt + glisser : écouter la bande seule."));
        for (size_t i = 0; i < fftSize; ++i)
            window_[i] = 0.5f - 0.5f * std::cos(MathConstants<float>::twoPi * static_cast<float>(i) / static_cast<float>(fftSize));
        spectrum_.fill(-120.0f);
    }

    std::function<void(int)> onSelect;
    int selected = 0;

    void refresh() {
        int read = 0;
        for (;;) {
            const auto scope = eq_.fifo.read(std::min(512, eq_.fifo.getNumReady()));
            if (scope.blockSize1 + scope.blockSize2 == 0) break;
            scope.forEach([&](int index) {
                history_[static_cast<size_t>(write_)] = eq_.fifoData[static_cast<size_t>(index)];
                write_ = (write_ + 1) % fftSize;
            });
            read += scope.blockSize1 + scope.blockSize2;
        }
        if (read > 0) analyse();
        else
            for (auto& bin : spectrum_) bin = std::max(-120.0f, bin - 2.5f);
        repaint();
    }

    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat();
        g.setColour(ui::colour::section);
        g.fillRoundedRectangle(area, 12.0f);
        Path clip;
        clip.addRoundedRectangle(area, 12.0f);
        {
            const Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(clip);
            drawGrid(g);
            drawSpectrum(g);
            drawCurve(g);
        }
        g.setColour(ui::colour::border);
        g.drawRoundedRectangle(area.reduced(0.5f), 12.0f, 1.0f);
        drawNodes(g);
    }

    void mouseDown(const MouseEvent& e) override {
        const int band = bandAt(e.position);
        dragging_ = -1;
        if (band < 0) return;
        select(band);
        if (e.mods.isPopupMenu()) {
            showTypes(band);
            return;
        }
        dragging_ = band;
        if (e.mods.isAltDown()) eq_.solo = band;
        parameter(band, "freq").beginChangeGesture();
        parameter(band, "gain").beginChangeGesture();
    }
    void mouseDrag(const MouseEvent& e) override {
        if (dragging_ < 0) return;
        set(dragging_, "freq", static_cast<float>(freqAt(e.position.x)));
        if (dsp::usesGain(typeOf(dragging_))) set(dragging_, "gain", gainAt(e.position.y));
    }
    void mouseUp(const MouseEvent&) override {
        eq_.solo = -1;
        if (dragging_ < 0) return;
        parameter(dragging_, "freq").endChangeGesture();
        parameter(dragging_, "gain").endChangeGesture();
        dragging_ = -1;
    }
    void mouseDoubleClick(const MouseEvent& e) override {
        const int band = bandAt(e.position);
        if (band >= 0) {
            gesture(band, "on", 0.0f);
            return;
        }
        // Une bande éteinte de forme « cloche » si possible, sinon la première libre.
        int free = -1;
        const auto p = eq_.params();
        for (int b = 0; b < eqBands; ++b)
            if (!p.bands[static_cast<size_t>(b)].on && (free < 0 || (typeOf(free) != FilterType::Bell && typeOf(b) == FilterType::Bell))) free = b;
        if (free < 0) return;
        gesture(free, "type", 2.0f);
        gesture(free, "freq", static_cast<float>(freqAt(e.position.x)));
        gesture(free, "gain", gainAt(e.position.y));
        gesture(free, "q", 1.0f);
        gesture(free, "on", 1.0f);
        select(free);
    }
    void mouseWheelMove(const MouseEvent& e, const MouseWheelDetails& wheel) override {
        const int band = bandAt(e.position);
        const int target = band >= 0 ? band : selected;
        const float q = eq_.params().bands[static_cast<size_t>(target)].q;
        gesture(target, "q", q * std::exp(wheel.deltaY * 0.8f));
    }

private:
    static constexpr int order = 12, fftSize = 1 << order, points = 220;
    static constexpr float maxGain = 18.0f;

    float x(double freq) const { return static_cast<float>(std::log(freq / 20.0) / std::log(1000.0)) * static_cast<float>(getWidth()); }
    double freqAt(float px) const { return 20.0 * std::pow(1000.0, static_cast<double>(jlimit(0.0f, 1.0f, px / static_cast<float>(getWidth())))); }
    float y(double db) const { return static_cast<float>(getHeight()) * 0.5f - static_cast<float>(db) / (maxGain + 3.0f) * static_cast<float>(getHeight()) * 0.5f; }
    float gainAt(float py) const {
        const float half = static_cast<float>(getHeight()) * 0.5f;
        return jlimit(-maxGain, maxGain, (half - py) / half * (maxGain + 3.0f));
    }
    FilterType typeOf(int band) const { return eq_.params().bands[static_cast<size_t>(band)].type; }
    RangedAudioParameter& parameter(int band, const char* field) const { return *eq_.apvts.getParameter(EqProcessor::id(band, field)); }
    void set(int band, const char* field, float v) {
        auto& p = parameter(band, field);
        p.setValueNotifyingHost(p.convertTo0to1(p.getNormalisableRange().getRange().clipValue(v)));
    }
    void gesture(int band, const char* field, float v) {
        parameter(band, field).beginChangeGesture();
        set(band, field, v);
        parameter(band, field).endChangeGesture();
    }
    void select(int band) {
        selected = band;
        if (onSelect) onSelect(band);
    }
    Point<float> node(int band, const dsp::EqParams& p) const {
        const auto& b = p.bands[static_cast<size_t>(band)];
        return {x(b.freq), y(dsp::usesGain(b.type) ? static_cast<double>(b.gainDb) : 0.0)};
    }
    int bandAt(Point<float> position) const {
        const auto p = eq_.params();
        int best = -1;
        float distance = 14.0f;
        for (int b = 0; b < eqBands; ++b)
            if (p.bands[static_cast<size_t>(b)].on && node(b, p).getDistanceFrom(position) < distance) {
                distance = node(b, p).getDistanceFrom(position);
                best = b;
            }
        return best;
    }
    void showTypes(int band) {
        PopupMenu menu;
        const auto names = typeNames();
        for (int i = 0; i < names.size(); ++i) menu.addItem(i + 1, names[i], true, static_cast<int>(typeOf(band)) == i);
        menu.addSeparator();
        menu.addItem(100, "Retirer la bande");
        menu.setLookAndFeel(&getLookAndFeel());
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                           [safe = SafePointer<Graph>(this), band](int choice) {
                               if (safe == nullptr || choice == 0) return;
                               if (choice == 100) safe->gesture(band, "on", 0.0f);
                               else safe->gesture(band, "type", static_cast<float>(choice - 1));
                               safe->select(band);
                           });
    }

    void analyse() {
        for (size_t i = 0; i < fftSize; ++i) work_[i] = history_[(static_cast<size_t>(write_) + i) % fftSize] * window_[i];
        std::fill(work_.begin() + fftSize, work_.end(), 0.0f);
        fft_.performFrequencyOnlyForwardTransform(work_.data(), true);
        const double rate = eq_.getSampleRate() > 0 ? eq_.getSampleRate() : 48000.0;
        for (size_t i = 0; i < points; ++i) {
            const auto bin = [&](double k) { return 20.0 * std::pow(1000.0, (static_cast<double>(i) + k) / (points - 1)) * fftSize / rate; };
            const int from = static_cast<int>(bin(-0.5)), to = std::max(from + 1, static_cast<int>(bin(0.5)));
            float magnitude = 0.0f;
            for (int b = from; b < to && b < fftSize / 2; ++b) magnitude = std::max(magnitude, work_[static_cast<size_t>(b)]);
            if (to - from == 1 && to < fftSize / 2) { // dans le grave, plusieurs points par raie : on relie en douceur
                const auto part = static_cast<float>(jlimit(0.0, 1.0, bin(0) - from));
                magnitude = work_[static_cast<size_t>(from)] * (1.0f - part) + work_[static_cast<size_t>(to)] * part;
            }
            // +4,5 dB par octave : une voix ou une musique équilibrée paraît plate.
            const float tilt = 4.5f * static_cast<float>(std::log2(bin(0) * rate / fftSize / 1000.0));
            const float db = dsp::toDb(magnitude * 4.0f / static_cast<float>(fftSize)) + tilt;
            spectrum_[i] = std::max(db, spectrum_[i] - 1.6f);
        }
    }

    void drawGrid(Graphics& g) {
        g.setFont(ui::font(11.0f));
        for (const auto& [freq, text] : {std::pair{50, "50"}, {100, "100"}, {200, "200"}, {500, "500"}, {1000, "1k"}, {2000, "2k"}, {5000, "5k"}, {10000, "10k"}}) {
            const float px = x(freq);
            g.setColour(ui::colour::borderSoft);
            g.drawVerticalLine(roundToInt(px), 0.0f, static_cast<float>(getHeight()));
            g.setColour(ui::colour::textMuted);
            g.drawText(text, roundToInt(px) + 4, getHeight() - 18, 40, 14, Justification::left);
        }
        for (int db : {-12, -6, 0, 6, 12}) {
            g.setColour(db == 0 ? ui::colour::border.brighter(0.2f) : ui::colour::borderSoft);
            g.drawHorizontalLine(roundToInt(y(db)), 0.0f, static_cast<float>(getWidth()));
            g.setColour(ui::colour::textMuted);
            g.drawText((db > 0 ? "+" : "") + String(db), 8, roundToInt(y(db)) - 15, 30, 14, Justification::left);
        }
    }

    void drawSpectrum(Graphics& g) {
        const auto h = static_cast<float>(getHeight()), w = static_cast<float>(getWidth());
        Path path;
        path.startNewSubPath(-2.0f, h + 2.0f);
        for (size_t i = 0; i < points; ++i)
            path.lineTo(w * static_cast<float>(i) / (points - 1), jmap(jlimit(-84.0f, 0.0f, spectrum_[i]), -84.0f, 0.0f, h + 2.0f, h * 0.08f));
        path.lineTo(w + 2.0f, h + 2.0f);
        path.closeSubPath();
        g.setGradientFill(ColourGradient(ui::colour::blue.withAlpha(0.35f), 0, h * 0.2f, ui::colour::blue.withAlpha(0.05f), 0, h, false));
        g.fillPath(path);
    }

    void drawCurve(Graphics& g) {
        const auto p = eq_.params();
        const double rate = eq_.getSampleRate() > 0 ? eq_.getSampleRate() : 48000.0;
        std::array<float, eqBands> live{};
        bool moving = false;
        for (size_t b = 0; b < eqBands; ++b) {
            live[b] = eq_.dynamicDb[b].load();
            moving = moving || std::abs(live[b]) > 0.05f;
        }
        const auto trace = [&](const dsp::EqParams& params, const std::array<float, eqBands>* extra = nullptr) {
            Path path;
            for (int px = 0; px <= getWidth(); px += 2) {
                const double f = std::min(freqAt(static_cast<float>(px)), rate * 0.49);
                const float py = y(jlimit(-40.0, 40.0, dsp::Equalizer::responseDb(params, rate, f, extra)));
                px == 0 ? path.startNewSubPath(0.0f, py) : path.lineTo(static_cast<float>(px), py);
            }
            return path;
        };
        if (p.bands[static_cast<size_t>(selected)].on) {
            dsp::EqParams only;
            only.bands[static_cast<size_t>(selected)] = p.bands[static_cast<size_t>(selected)];
            auto path = trace(only);
            path.lineTo(static_cast<float>(getWidth()), y(0));
            path.lineTo(0.0f, y(0));
            path.closeSubPath();
            g.setColour(bandColour(selected).withAlpha(0.18f));
            g.fillPath(path);
        }
        if (moving) { // la courbe telle qu'elle agit en ce moment
            g.setColour(ui::colour::amber);
            g.strokePath(trace(p, &live), PathStrokeType(1.8f, PathStrokeType::curved));
        }
        g.setColour(ui::colour::text);
        g.strokePath(trace(p), PathStrokeType(2.2f, PathStrokeType::curved));
    }

    void drawNodes(Graphics& g) {
        const auto p = eq_.params();
        for (int b = 0; b < eqBands; ++b) {
            if (!p.bands[static_cast<size_t>(b)].on) continue;
            const auto at = node(b, p);
            const auto dot = Rectangle<float>(20.0f, 20.0f).withCentre(at);
            if (b == selected) {
                g.setColour(bandColour(b).withAlpha(0.3f));
                g.fillEllipse(dot.expanded(5.0f));
            }
            g.setColour(bandColour(b));
            g.fillEllipse(dot);
            g.setColour(ui::colour::deep);
            g.setFont(ui::font(12.0f, true));
            g.drawText(String(b + 1), dot, Justification::centred);
        }
    }

    EqProcessor& eq_;
    juce::dsp::FFT fft_{order};
    std::array<float, fftSize> window_{}, history_{};
    std::array<float, 2 * fftSize> work_{};
    std::array<float, points> spectrum_{};
    int write_ = 0, dragging_ = -1;
};

// Pastille d'une bande : clic pour la choisir, encore un clic pour l'allumer ou l'éteindre.
class Chip : public Button {
public:
    Chip(EqProcessor& p, int band) : Button("Bande " + String(band + 1)), eq_(p), band_(band) {}
    bool chosen = false;
    void paintButton(Graphics& g, bool over, bool) override {
        const auto area = getLocalBounds().toFloat().reduced(1.0f);
        const bool on = eq_.params().bands[static_cast<size_t>(band_)].on;
        g.setColour(on ? bandColour(band_) : over ? ui::colour::buttonHover : ui::colour::button);
        g.fillRoundedRectangle(area, 8.0f);
        g.setColour(chosen ? ui::colour::text : ui::colour::border);
        g.drawRoundedRectangle(area, 8.0f, chosen ? 1.8f : 1.0f);
        g.setColour(on ? ui::colour::deep : ui::colour::textDim);
        g.setFont(ui::font(14.0f, true));
        g.drawText(String(band_ + 1), area, Justification::centred);
    }

private:
    EqProcessor& eq_;
    int band_;
};

class EqEditor : public ui::RekaEditor {
public:
    explicit EqEditor(EqProcessor& p)
        : RekaEditor(p, "REKA EQ", "huit bandes dynamiques, précises jusqu'en haut", ui::colour::blue, 1000, 580), eq_(p), graph_(p) {
        auto area = body();
        auto bottom = area.removeFromBottom(160);
        area.removeFromBottom(10);
        content.addAndMakeVisible(graph_);
        graph_.setBounds(area);
        graph_.onSelect = [this](int band) { showBand(band); };

        output_.addKnob(p, "output", "Niveau");
        output_.setSide(std::unique_ptr<Component>(meter_ = new ui::LevelMeter), 34);
        content.addAndMakeVisible(output_);
        output_.setBounds(bottom.removeFromRight(170));
        bottom.removeFromRight(10);
        panelArea_ = bottom;
        content.addAndMakeVisible(chipsHolder_);
        chipsHolder_.setBounds(bottom.withWidth(200).reduced(14, 0).withTrimmedTop(40).withHeight(100));
        for (int b = 0; b < eqBands; ++b) {
            auto* chip = chips_.add(new Chip(p, b));
            chipsHolder_.addAndMakeVisible(chip);
            chip->setBounds((b % 4) * 43, (b / 4) * 44, 39, 38);
            chip->setTooltip(ui::utf8("Clic : choisir. Encore un clic : allumer ou éteindre."));
            chip->onClick = [this, b] {
                if (graph_.selected == b) {
                    auto* on = eq_.apvts.getParameter(EqProcessor::id(b, "on"));
                    on->beginChangeGesture();
                    on->setValueNotifyingHost(on->getValue() > 0.5f ? 0.0f : 1.0f);
                    on->endChangeGesture();
                } else {
                    showBand(b);
                }
            };
        }
        const auto params = p.params();
        int first = 0;
        while (first < eqBands - 1 && !params.bands[static_cast<size_t>(first)].on) ++first;
        showBand(params.bands[static_cast<size_t>(first)].on ? first : 4);
        start();
    }
    ~EqEditor() override { eq_.solo = -1; }

private:
    void showBand(int band) {
        graph_.selected = band;
        for (int b = 0; b < eqBands; ++b) {
            chips_[b]->chosen = b == band;
            chips_[b]->repaint();
        }
        panel_ = std::make_unique<ui::Panel>("");
        panel_->addKnob(eq_, EqProcessor::id(band, "freq"), "Fréquence");
        panel_->addKnob(eq_, EqProcessor::id(band, "gain"), "Gain");
        panel_->addKnob(eq_, EqProcessor::id(band, "q"), "Largeur (Q)");
        panel_->addKnob(eq_, EqProcessor::id(band, "range"), "Dynamique");
        panel_->addKnob(eq_, EqProcessor::id(band, "threshold"), "Seuil");
        content.addAndMakeVisible(*panel_);
        panel_->setBounds(panelArea_.withTrimmedLeft(210));
        type_ = std::make_unique<ui::Choice>(eq_, EqProcessor::id(band, "type"));
        slope_ = std::make_unique<ui::Choice>(eq_, EqProcessor::id(band, "slope"));
        channel_ = std::make_unique<ui::Choice>(eq_, EqProcessor::id(band, "channel"));
        slope_->setTooltip(ui::utf8("Raideur des coupe-bas et coupe-haut"));
        channel_->setTooltip(ui::utf8("Milieu : la voix et la basse. Côtés : l'ampleur."));
        on_ = std::make_unique<ui::Toggle>(eq_, EqProcessor::id(band, "on"));
        panel_->addAndMakeVisible(*type_);
        panel_->addAndMakeVisible(*on_);
        panel_->addAndMakeVisible(listen_);
        listen_.setBounds(408, 8, 92, 26);
        listen_.onStateChange = [this, band] { eq_.solo = listen_.isDown() ? band : -1; };
        panel_->addAndMakeVisible(*slope_);
        panel_->addAndMakeVisible(*channel_);
        type_->setBounds(12, 8, 150, 26);
        slope_->setBounds(170, 8, 118, 26);
        channel_->setBounds(296, 8, 104, 26);
        on_->setBounds(panel_->getWidth() - 48, 8, 36, 26);
        if (bandsPanel_ == nullptr) {
            bandsPanel_ = std::make_unique<ui::Panel>("Bandes");
            content.addAndMakeVisible(*bandsPanel_);
            bandsPanel_->setBounds(panelArea_.withWidth(200));
        }
        chipsHolder_.toFront(false);
    }

    void refresh() override {
        graph_.refresh();
        meter_->push(take(eq_.outputPeak[0]), take(eq_.outputPeak[1]));
        for (auto* chip : chips_) chip->repaint();
        slope_->setEnabled(dsp::isCut(eq_.params().bands[static_cast<size_t>(graph_.selected)].type));
        slope_->setAlpha(slope_->isEnabled() ? 1.0f : 0.35f);
    }

    EqProcessor& eq_;
    Graph graph_;
    ui::Panel output_{"Sortie"};
    ui::LevelMeter* meter_ = nullptr;
    std::unique_ptr<ui::Panel> panel_, bandsPanel_;
    std::unique_ptr<ui::Choice> type_, slope_, channel_;
    std::unique_ptr<ui::Toggle> on_;
    TextButton listen_{ui::utf8("Écouter"), ui::utf8("Garde le bouton enfoncé pour n'entendre que cette bande")};
    Component chipsHolder_;
    OwnedArray<Chip> chips_;
    Rectangle<int> panelArea_;
};

} // namespace

AudioProcessorEditor* EqProcessor::createEditor() { return new EqEditor(*this); }

} // namespace reka
