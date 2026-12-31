#include "Voice.h"
#include "common/Ui.h"

namespace reka {

using namespace juce;

static Layout voiceLayout() {
    Layout l;
    addChoice(l, "mode", "Entrée", {"Mono", "Gauche", "Droite", String::fromUTF8("Stéréo")}, 0);
    addFloat(l, "input", "Gain d'entrée", -24, 36, 0, "dB");
    addFloat(l, "lowcut", "Coupe-bas", 20, 300, 80, "Hz", 0, 90);
    addFloat(l, "pop", "Anti-pop", 0, 100, 60, "%", 0);
    addBool(l, "denoise_on", "Anti-bruit", true);
    addFloat(l, "denoise", "Force de l'anti-bruit", 0, 100, 85, "%", 0);
    addBool(l, "gate_on", "Porte", true);
    addChoice(l, "gate_mode", "Ouverture de la porte", {"Voix seulement", "Niveau seul"}, 0);
    addFloat(l, "gate", "Seuil de la porte", -80, -10, -50, "dB", 0);
    addFloat(l, "gate_release", "Fermeture de la porte", 40, 1000, 180, "ms", 0, 200);
    addBool(l, "deess_on", "Dé-esseur", true);
    addFloat(l, "deess", "Force du dé-esseur", 0, 100, 50, "%", 0);
    addFloat(l, "deess_freq", "Fréquence du dé-esseur", 3000, 10000, 6000, "Hz", 0);
    addFloat(l, "low", "Grave", -12, 12, 0, "dB");
    addFloat(l, "presence", "Présence", -12, 12, 0, "dB");
    addFloat(l, "air", "Air", -12, 12, 0, "dB");
    addFloat(l, "warmth", "Chaleur", 0, 100, 0, "%", 0);
    addBool(l, "comp_on", "Compresseur", true);
    addFloat(l, "comp", "Seuil du compresseur", -50, 0, -20, "dB", 0);
    addFloat(l, "ratio", "Ratio", 1, 12, 2, ": 1", 1, 3.5f);
    addChoice(l, "comp_style", "Style du compresseur", {"Voix", "Doux", "Punch", String::fromUTF8("Serré")}, 2);
    addFloat(l, "comp_attack", "Attaque du compresseur", 0.5f, 80, 15, "ms", 1, 10);
    addFloat(l, "comp_release", "Relâchement du compresseur", 20, 1000, 120, "ms", 0, 150);
    addFloat(l, "comp_mix", "Mélange du compresseur", 0, 100, 100, "%", 0);
    addFloat(l, "makeup", "Gain du compresseur", 0, 24, 2, "dB");
    addBool(l, "radio_on", "Radio", true);
    addFloat(l, "density", "Densité", 0, 100, 75, "%", 0);
    addFloat(l, "body", "Corps", 0, 100, 60, "%", 0);
    addFloat(l, "shine", "Brillance", 0, 100, 55, "%", 0);
    addFloat(l, "impact", "Impact", 0, 100, 75, "%", 0);
    addFloat(l, "power", "Puissance", 0, 12, 4, "dB");
    for (int b = 1; b <= 4; ++b) addFloat(l, ("trim" + String(b)).toRawUTF8(), ("Bande " + String(b)).toRawUTF8(), -12, 12, 0, "dB");
    addFloat(l, "output", "Sortie", -24, 12, 0, "dB");
    addFloat(l, "ceiling", "Plafond", -12, 0, -2, "dB");
    addLink(l);
    return l;
}

static std::vector<Preset> voicePresets() {
    const auto n = [](const char* text) { return String::fromUTF8(text); };
    return {
        {n("Radio FM"), {}},
        {n("Impact maximum"), {{"impact", 100}, {"density", 65}, {"body", 65}, {"shine", 75}, {"power", 2}, {"presence", 1.5f}, {"comp_attack", 25}}},
        {n("Radio de nuit : grave et intime"), {{"density", 80}, {"body", 90}, {"shine", 35}, {"power", 3}, {"impact", 45}, {"warmth", 30}, {"lowcut", 55}, {"presence", -1}}},
        {n("Animateur matinale : ça claque"), {{"density", 95}, {"body", 45}, {"shine", 80}, {"power", 7}, {"impact", 90}, {"comp_style", 3}, {"comp_attack", 8}, {"presence", 2}, {"deess", 70}}},
        {n("Bande-annonce de cinéma"), {{"density", 90}, {"body", 100}, {"shine", 50}, {"power", 5}, {"warmth", 45}, {"low", 3}, {"lowcut", 45}}},
        {n("Pièce bruyante, son radio"), {{"denoise", 100}, {"gate", -42}, {"gate_release", 120}, {"lowcut", 100}, {"density", 60}}},
        {n("Discord : voix claire"), {{"radio_on", 0}, {"comp_style", 0}, {"comp_attack", 6}, {"comp", -24}, {"ratio", 3}, {"makeup", 4}, {"presence", 2.5f}, {"air", 1.5f}, {"low", -1.5f}}},
        {n("Naturel, délai minimum"), {{"radio_on", 0}, {"denoise_on", 0}, {"comp_style", 1}, {"comp", -20}, {"ratio", 2}, {"makeup", 2}, {"deess", 30}}},
        {n("Chant sur la musique"), {{"radio_on", 0}, {"denoise_on", 0}, {"gate_on", 0}, {"comp_style", 0}, {"comp_attack", 6}, {"comp", -26}, {"ratio", 3.5f}, {"makeup", 6}, {"air", 3}, {"warmth", 20}}},
    };
}

VoiceProcessor::VoiceProcessor() : RekaProcessor("REKA Voice", voiceLayout(), voicePresets()) {}

void VoiceProcessor::prepareDsp(double sampleRate, int) {
    chain_.prepare(sampleRate);
    meter_.prepare(sampleRate);
}

dsp::VoiceParams VoiceProcessor::params() const {
    dsp::VoiceParams p;
    p.mode = static_cast<dsp::InputMode>(static_cast<int>(value("mode")));
    p.inputDb = value("input");
    p.popFilter = value("pop") * 0.01f;
    p.lowCutHz = value("lowcut");
    p.denoiseOn = isOn("denoise_on");
    p.denoise = value("denoise") * 0.01f;
    p.gateOn = isOn("gate_on");
    p.gateSpeechOnly = value("gate_mode") < 0.5f;
    p.gateDb = value("gate");
    p.gateReleaseMs = value("gate_release");
    p.deessOn = isOn("deess_on");
    p.deess = value("deess") * 0.01f;
    p.lowDb = value("low");
    p.presenceDb = value("presence");
    p.airDb = value("air");
    p.warmth = value("warmth") * 0.01f;
    p.compOn = isOn("comp_on");
    p.compDb = value("comp");
    p.compRatio = value("ratio");
    p.compGainDb = value("makeup");
    p.radioOn = isOn("radio_on");
    p.density = value("density") * 0.01f;
    p.body = value("body") * 0.01f;
    p.shine = value("shine") * 0.01f;
    p.impact = value("impact") * 0.01f;
    p.powerDb = value("power");
    p.trimDb = {value("trim1"), value("trim2"), value("trim3"), value("trim4")};
    p.deessHz = value("deess_freq");
    p.compStyle = static_cast<dsp::CompStyle>(static_cast<int>(value("comp_style")));
    p.compAttackMs = value("comp_attack");
    p.compReleaseMs = value("comp_release");
    p.compMix = value("comp_mix") * 0.01f;
    p.outputDb = value("output");
    p.ceilingDb = value("ceiling");
    return p;
}

void VoiceProcessor::startCalibration() {
    recording_ = false;
    const auto samples = static_cast<size_t>(std::max(8000.0, getSampleRate()) * calibrationSeconds);
    std::array<std::vector<float>, 2> fresh{std::vector<float>(samples, 0.0f), std::vector<float>(samples, 0.0f)};
    const SpinLock::ScopedLockType lock(takeLock_);
    std::swap(take_, fresh);
    recorded_ = 0;
    recording_ = true;
}

dsp::Calibration VoiceProcessor::finishCalibration() {
    std::array<std::vector<float>, 2> heard;
    {
        const SpinLock::ScopedLockType lock(takeLock_);
        recording_ = false;
        std::swap(take_, heard);
        recorded_ = 0;
    }
    const auto c = dsp::calibrate(heard[0], heard[1], getSampleRate());
    if (c.problem != dsp::Calibration::Problem::None) return c;
    markUndo();
    const auto apply = [this](const char* id, float v) {
        auto* p = apvts.getParameter(id);
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(v));
        p->endChangeGesture();
    };
    apply("mode", static_cast<float>(c.input));
    apply("input", c.inputGainDb);
    apply("gate_on", 1);
    apply("gate", c.gateDb);
    apply("denoise", c.denoise);
    apply("lowcut", c.lowCutHz);
    apply("low", c.lowDb);
    apply("presence", c.presenceDb);
    apply("air", c.airDb);
    apply("deess_on", 1);
    apply("deess", c.deess);
    apply("deess_freq", c.deessHz);
    markUndo();
    return c;
}

void VoiceProcessor::processDsp(float* left, float* right, int count) {
    if (const SpinLock::ScopedTryLockType lock(takeLock_); lock.isLocked() && recording_.load()) { // le son brut, avant tout traitement
        const size_t at = recorded_.load(std::memory_order_relaxed), n = std::min(static_cast<size_t>(count), take_[0].size() - at);
        std::copy_n(left, n, take_[0].begin() + static_cast<std::ptrdiff_t>(at));
        std::copy_n(right, n, take_[1].begin() + static_cast<std::ptrdiff_t>(at));
        recorded_.store(at + n, std::memory_order_release);
        if (at + n == take_[0].size()) recording_ = false;
    }
    chain_.process(left, right, count, params());
    const auto& m = chain_.meters();
    link_.publish(static_cast<int>(value("link")), m.voiceDb);
    for (int i = 0; i < count; ++i) meter_.next(left[i], right[i], false, 0);
    loudness.store(meter_.loudness(), std::memory_order_relaxed);
    gateDb.store(-dsp::toDb(m.gateGain), std::memory_order_relaxed);
    deessDb.store(m.deessDb, std::memory_order_relaxed);
    for (size_t b = 0; b < dsp::broadcastBands; ++b) bands[b].store(m.bandsDb[b], std::memory_order_relaxed);
    compDb.store(m.compDb, std::memory_order_relaxed);
}

namespace {

// Compte rendu du réglage automatique, posé sur la fenêtre. Un clic le ferme.
class Report : public Component {
public:
    Report() { setInterceptsMouseClicks(true, false); }
    void show(const String& title, const StringArray& lines) {
        title_ = title;
        lines_ = lines;
        setVisible(true);
        toFront(false);
        repaint();
    }
    void mouseUp(const MouseEvent&) override { setVisible(false); }
    void paint(Graphics& g) override {
        g.fillAll(ui::colour::window.withAlpha(0.82f));
        auto card = getLocalBounds().withSizeKeepingCentre(620, 130 + 30 * lines_.size());
        g.setColour(ui::colour::panel);
        g.fillRoundedRectangle(card.toFloat(), 14.0f);
        g.setColour(ui::colour::green);
        g.drawRoundedRectangle(card.toFloat(), 14.0f, 1.5f);
        card.reduce(30, 22);
        g.setColour(ui::colour::text);
        g.setFont(ui::font(20.0f, true));
        g.drawText(title_, card.removeFromTop(38), Justification::centredLeft);
        g.setFont(ui::font(15.0f));
        g.setColour(ui::colour::textDim);
        for (const auto& line : lines_) g.drawFittedText(line, card.removeFromTop(30), Justification::centredLeft, 1, 0.8f);
        g.setColour(ui::colour::textMuted);
        g.setFont(ui::font(13.0f));
        g.drawText("Clique pour fermer", card, Justification::bottomRight);
    }

private:
    String title_;
    StringArray lines_;
};

class VoiceEditor : public ui::RekaEditor {
public:
    explicit VoiceEditor(VoiceProcessor& p)
        : RekaEditor(p, "REKA Voice", "ta voix comme à la radio", ui::colour::green, 1000, 660), voice_(p) {
        for (auto* panel : {&input_, &noise_, &gate_, &deess_, &tone_, &comp_, &radio_, &output_}) content.addAndMakeVisible(*panel);

        input_.addKnob(p, "input", "Gain");
        input_.addKnob(p, "lowcut", "Coupe-bas");
        input_.addKnob(p, "pop", "Anti-pop");
        auto mode = std::make_unique<ui::Choice>(p, "mode");
        mode->setTooltip(ui::utf8("Ton micro n'est que d'un côté ? Choisis Gauche ou Droite."));
        input_.setFooter(std::move(mode));
        input_.setSide(own(inMeter_ = new ui::LevelMeter), 34);

        noise_.setToggle(p, "denoise_on");
        noise_.addKnob(p, "denoise", "Force");
        gate_.setToggle(p, "gate_on");
        gate_.addKnob(p, "gate", "Seuil");
        gate_.addKnob(p, "gate_release", "Fermeture");
        auto gateMode = std::make_unique<ui::Choice>(p, "gate_mode");
        gateMode->setTooltip(ui::utf8("Voix seulement : un clavier ou une porte qui claque ne passent pas, même forts. Demande l'anti-bruit."));
        gate_.setFooter(std::make_unique<ui::Row>(std::move(gateMode), 136, own(gateBar_ = new ui::ReductionBar(60.0f))));
        deess_.setToggle(p, "deess_on");
        deess_.addKnob(p, "deess", "Force");
        deess_.addKnob(p, "deess_freq", "Fréquence");
        deess_.setFooter(own(deessBar_ = new ui::ReductionBar(12.0f)));

        tone_.addKnob(p, "low", "Grave");
        tone_.addKnob(p, "presence", "Présence");
        tone_.addKnob(p, "air", "Air");
        tone_.addKnob(p, "warmth", "Chaleur");
        comp_.setToggle(p, "comp_on");
        comp_.addKnob(p, "comp", "Seuil");
        comp_.addKnob(p, "ratio", "Ratio");
        comp_.addKnob(p, "comp_attack", "Attaque");
        comp_.addKnob(p, "comp_release", "Relâche");
        comp_.addKnob(p, "comp_mix", "Mélange");
        comp_.addKnob(p, "makeup", "Gain");
        auto style = std::make_unique<ui::Choice>(p, "comp_style");
        style->setTooltip(ui::utf8("Voix : polyvalent. Doux : lent et transparent. Punch : garde l'attaque des mots. Serré : rapide et ferme."));
        comp_.setFooter(std::make_unique<ui::Row>(std::move(style), 130, own(compBar_ = new ui::ReductionBar(20.0f))));
        radio_.setToggle(p, "radio_on");
        radio_.addKnob(p, "density", "Densité");
        radio_.addKnob(p, "impact", "Impact");
        radio_.addKnob(p, "body", "Corps");
        radio_.addKnob(p, "shine", "Brillance");
        radio_.addKnob(p, "power", "Puissance");
        radio_.setSide(own(bands_ = new ui::BandBars(p)), 160);
        output_.addKnob(p, "output", "Niveau");
        output_.addKnob(p, "ceiling", "Plafond");
        auto link = std::make_unique<ui::LinkBox>(p);
        link->setTooltip(ui::utf8("REKA Music réglé sur le même lien baisse la musique quand tu parles."));
        link->setAlive(true);
        output_.setFooter(std::move(link));
        output_.setSide(own(outMeter_ = new ui::LevelMeter), 34);

        learn_.setTooltip(ui::utf8("Parle normalement pendant dix secondes, avec quelques pauses : le micro, la porte, l'anti-bruit et le timbre se règlent tout seuls."));
        learn_.onClick = [this] {
            if (voice_.isCalibrating()) voice_.cancelCalibration(), learning_ = false;
            else voice_.startCalibration(), learning_ = true;
        };
        content.addAndMakeVisible(learn_);
        learn_.setBounds(396, 15, 180, 30);
        content.addChildComponent(report_);
        report_.setBounds(content.getLocalBounds());

        auto area = body();
        auto top = area.removeFromTop((area.getHeight() - 20) / 3);
        area.removeFromTop(10);
        auto last = area.removeFromBottom(top.getHeight());
        area.removeFromBottom(10);
        const auto place = [](Rectangle<int>& row, Component& c, int width) {
            c.setBounds(row.removeFromLeft(width));
            row.removeFromLeft(10);
        };
        place(top, input_, 296);
        place(top, noise_, 156);
        place(top, gate_, 248);
        place(top, deess_, top.getWidth());
        place(area, tone_, 390);
        place(area, comp_, area.getWidth());
        place(last, radio_, 676);
        place(last, output_, last.getWidth());
        start();
    }

private:
    static std::unique_ptr<Component> own(Component* c) { return std::unique_ptr<Component>(c); }

    void refreshLearning() {
        if (!learning_) {
            learn_.setButtonText(ui::utf8("Régler sur ma voix"));
            learn_.setToggleState(false, dontSendNotification);
            return;
        }
        const float done = voice_.calibrationProgress();
        learn_.setToggleState(true, dontSendNotification);
        learn_.setButtonText("Parle... " + String(static_cast<int>(std::ceil(10.0f * (1.0f - done)))) + " s");
        if (done < 1.0f) return;
        learning_ = false;
        const auto c = voice_.finishCalibration();
        using Problem = dsp::Calibration::Problem;
        const auto db = [](float v) { return String(roundToInt(v)) + " dB"; };
        if (c.problem != Problem::None) {
            report_.show(ui::utf8("Je n'ai pas entendu ta voix"),
                         {c.problem == Problem::TooQuiet ? ui::utf8("Le micro est presque muet : vérifie son entrée dans REKA et son volume dans Windows.")
                                                         : ui::utf8("Le son ne ressemble pas à de la parole avec des pauses. Coupe la musique et réessaie."),
                          ui::utf8("Aucun réglage n'a été changé.")});
            return;
        }
        StringArray lines{ui::utf8("Voix : ") + db(c.speechDb) + ui::utf8(", bruit de fond : ") + db(c.noiseDb) + ui::utf8(". Anti-bruit à ") + String(roundToInt(c.denoise)) + " %, porte à " + db(c.gateDb),
                          "Gain du micro : " + String(c.inputGainDb > 0 ? "+" : "") + db(c.inputGainDb) + (c.input == 0 ? String() : ui::utf8(c.input == 1 ? ", micro pris à gauche" : ", micro pris à droite")),
                          ui::utf8("Timbre : grave ") + String(c.lowDb, 1) + ui::utf8(", présence ") + String(c.presenceDb, 1) + ", air " + String(c.airDb, 1) + " dB",
                          ui::utf8("Dé-esseur : ") + String(roundToInt(c.deess)) + ui::utf8(" % à ") + String(roundToInt(c.deessHz)) + " Hz"};
        if (c.pitchHz > 0) lines.add(ui::utf8("Hauteur de ta voix : ") + String(roundToInt(c.pitchHz)) + " Hz, coupe-bas à " + String(roundToInt(c.lowCutHz)) + " Hz");
        if (c.clipped) lines.add(ui::utf8("Attention : ton micro sature. Baisse son gain sur la carte son ou dans Windows, puis recommence."));
        report_.show(ui::utf8("C'est réglé sur ta voix"), lines);
    }

    void refresh() override {
        refreshLearning();
        inMeter_->push(take(voice_.inputPeak[0]), take(voice_.inputPeak[1]));
        outMeter_->push(take(voice_.outputPeak[0]), take(voice_.outputPeak[1]));
        gateBar_->push(voice_.isOn("gate_on") ? voice_.gateDb.load() : 0.0f);
        deessBar_->push(voice_.deessDb.load());
        bands_->push(voice_.bands);
        compBar_->push(voice_.compDb.load());
        const double rate = voice_.getSampleRate();
        output_.setNote(rate > 0 ? "+" + String(1000.0 * voice_.getLatencySamples() / rate, 1) + " ms, " + ui::lufs(voice_.loudness.load()) : String());
    }

    VoiceProcessor& voice_;
    TextButton learn_;
    Report report_;
    bool learning_ = false;
    ui::Panel input_{"Entrée"}, noise_{"Anti-bruit"}, gate_{"Porte"}, deess_{"Dé-esseur"}, tone_{"Timbre"}, comp_{"Compresseur"}, radio_{"Radio"}, output_{"Sortie"};
    ui::BandBars* bands_ = nullptr;
    ui::LevelMeter *inMeter_ = nullptr, *outMeter_ = nullptr;
    ui::ReductionBar *gateBar_ = nullptr, *deessBar_ = nullptr, *compBar_ = nullptr;
};

} // namespace

AudioProcessorEditor* VoiceProcessor::createEditor() { return new VoiceEditor(*this); }

} // namespace reka
