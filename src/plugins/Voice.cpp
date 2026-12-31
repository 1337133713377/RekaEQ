#include "Voice.h"
#include "common/Ui.h"

namespace reka {

using namespace juce;

static Layout voiceLayout() {
    Layout l;
    addChoice(l, "mode", "Entrée", {"Mono", "Gauche", "Droite", String::fromUTF8("Stéréo")}, 0);
    addFloat(l, "input", "Gain d'entrée", -24, 36, 0, "dB");
    addFloat(l, "lowcut", "Coupe-bas", 20, 300, 80, "Hz", 0, 90);
    addBool(l, "denoise_on", "Anti-bruit", true);
    addFloat(l, "denoise", "Force de l'anti-bruit", 0, 100, 85, "%", 0);
    addBool(l, "gate_on", "Porte", true);
    addFloat(l, "gate", "Seuil de la porte", -80, -10, -50, "dB", 0);
    addFloat(l, "gate_release", "Fermeture de la porte", 40, 1000, 180, "ms", 0, 200);
    addBool(l, "deess_on", "Dé-esseur", true);
    addFloat(l, "deess", "Force du dé-esseur", 0, 100, 50, "%", 0);
    addFloat(l, "low", "Grave", -12, 12, 0, "dB");
    addFloat(l, "presence", "Présence", -12, 12, 0, "dB");
    addFloat(l, "air", "Air", -12, 12, 0, "dB");
    addFloat(l, "warmth", "Chaleur", 0, 100, 0, "%", 0);
    addBool(l, "comp_on", "Compresseur", true);
    addFloat(l, "comp", "Seuil du compresseur", -50, 0, -24, "dB", 0);
    addFloat(l, "ratio", "Ratio", 1, 12, 3, ": 1", 1, 3.5f);
    addFloat(l, "makeup", "Gain du compresseur", 0, 24, 4, "dB");
    addFloat(l, "output", "Sortie", -24, 12, 0, "dB");
    addFloat(l, "ceiling", "Plafond", -12, 0, -2, "dB");
    addLink(l);
    return l;
}

static std::vector<Preset> voicePresets() {
    const auto n = [](const char* text) { return String::fromUTF8(text); };
    return {
        {n("Discord : voix claire"), {{"presence", 2.5f}, {"air", 1.5f}, {"low", -1.5f}}},
        {n("Radio : grave et proche"), {{"low", 4}, {"presence", 2}, {"warmth", 35}, {"comp", -30}, {"ratio", 4.5f}, {"makeup", 8}, {"lowcut", 60}}},
        {n("Pièce bruyante"), {{"denoise", 100}, {"gate", -42}, {"gate_release", 120}, {"lowcut", 110}, {"presence", 2}}},
        {n("Micro-casque"), {{"low", 3}, {"presence", -1.5f}, {"air", 3}, {"deess", 65}, {"lowcut", 100}, {"warmth", 15}}},
        {n("Naturel, délai minimum"), {{"denoise_on", 0}, {"comp", -20}, {"ratio", 2}, {"makeup", 2}, {"deess", 30}}},
        {n("Chant sur la musique"), {{"denoise_on", 0}, {"gate_on", 0}, {"comp", -26}, {"ratio", 3.5f}, {"makeup", 6}, {"air", 3}, {"warmth", 20}}},
    };
}

VoiceProcessor::VoiceProcessor() : RekaProcessor("REKA Voice", voiceLayout(), voicePresets()) {}

void VoiceProcessor::prepareDsp(double sampleRate, int) { chain_.prepare(sampleRate); }

dsp::VoiceParams VoiceProcessor::params() const {
    dsp::VoiceParams p;
    p.mode = static_cast<dsp::InputMode>(static_cast<int>(value("mode")));
    p.inputDb = value("input");
    p.lowCutHz = value("lowcut");
    p.denoiseOn = isOn("denoise_on");
    p.denoise = value("denoise") * 0.01f;
    p.gateOn = isOn("gate_on");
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
    p.outputDb = value("output");
    p.ceilingDb = value("ceiling");
    return p;
}

void VoiceProcessor::processDsp(float* left, float* right, int count) {
    chain_.process(left, right, count, params());
    const auto& m = chain_.meters();
    link_.publish(static_cast<int>(value("link")), m.voiceDb);
    gateDb.store(-dsp::toDb(m.gateGain), std::memory_order_relaxed);
    deessDb.store(m.deessDb, std::memory_order_relaxed);
    compDb.store(m.compDb, std::memory_order_relaxed);
}

namespace {

class VoiceEditor : public ui::RekaEditor {
public:
    explicit VoiceEditor(VoiceProcessor& p)
        : RekaEditor(p, "REKA Voice", "ton micro, prêt pour Discord", ui::colour::green, 1000, 470), voice_(p) {
        for (auto* panel : {&input_, &noise_, &gate_, &deess_, &tone_, &comp_, &output_}) content.addAndMakeVisible(*panel);

        input_.addKnob(p, "input", "Gain");
        input_.addKnob(p, "lowcut", "Coupe-bas");
        auto mode = std::make_unique<ui::Choice>(p, "mode");
        mode->setTooltip(ui::utf8("Ton micro n'est que d'un côté ? Choisis Gauche ou Droite."));
        input_.setFooter(std::move(mode));
        input_.setSide(own(inMeter_ = new ui::LevelMeter), 34);

        noise_.setToggle(p, "denoise_on");
        noise_.addKnob(p, "denoise", "Force");
        gate_.setToggle(p, "gate_on");
        gate_.addKnob(p, "gate", "Seuil");
        gate_.addKnob(p, "gate_release", "Fermeture");
        gate_.setFooter(own(gateBar_ = new ui::ReductionBar(60.0f)));
        deess_.setToggle(p, "deess_on");
        deess_.addKnob(p, "deess", "Force");
        deess_.setFooter(own(deessBar_ = new ui::ReductionBar(12.0f)));

        tone_.addKnob(p, "low", "Grave");
        tone_.addKnob(p, "presence", "Présence");
        tone_.addKnob(p, "air", "Air");
        tone_.addKnob(p, "warmth", "Chaleur");
        comp_.setToggle(p, "comp_on");
        comp_.addKnob(p, "comp", "Seuil");
        comp_.addKnob(p, "ratio", "Ratio");
        comp_.addKnob(p, "makeup", "Gain");
        comp_.setFooter(own(compBar_ = new ui::ReductionBar(20.0f)));
        output_.addKnob(p, "output", "Niveau");
        output_.addKnob(p, "ceiling", "Plafond");
        auto link = std::make_unique<ui::LinkBox>(p);
        link->setTooltip(ui::utf8("REKA Music et REKA Deck réglés sur le même lien baissent la musique quand tu parles."));
        link->setAlive(true);
        output_.setFooter(std::move(link));
        output_.setSide(own(outMeter_ = new ui::LevelMeter), 34);

        auto area = body();
        auto top = area.removeFromTop((area.getHeight() - 10) / 2);
        area.removeFromTop(10);
        const auto place = [](Rectangle<int>& row, Component& c, int width) {
            c.setBounds(row.removeFromLeft(width));
            row.removeFromLeft(10);
        };
        place(top, input_, 296);
        place(top, noise_, 180);
        place(top, gate_, 260);
        place(top, deess_, top.getWidth());
        place(area, tone_, 366);
        place(area, comp_, 304);
        place(area, output_, area.getWidth());
        start();
    }

private:
    static std::unique_ptr<Component> own(Component* c) { return std::unique_ptr<Component>(c); }

    void refresh() override {
        inMeter_->push(take(voice_.inputPeak[0]), take(voice_.inputPeak[1]));
        outMeter_->push(take(voice_.outputPeak[0]), take(voice_.outputPeak[1]));
        gateBar_->push(voice_.isOn("gate_on") ? voice_.gateDb.load() : 0.0f);
        deessBar_->push(voice_.deessDb.load());
        compBar_->push(voice_.compDb.load());
        const double rate = voice_.getSampleRate();
        output_.setNote(rate > 0 ? "+" + String(1000.0 * voice_.getLatencySamples() / rate, 1) + " ms" : String());
    }

    VoiceProcessor& voice_;
    ui::Panel input_{"Entrée"}, noise_{"Anti-bruit"}, gate_{"Porte"}, deess_{"Dé-esseur"}, tone_{"Timbre"}, comp_{"Compresseur"}, output_{"Sortie"};
    ui::LevelMeter *inMeter_ = nullptr, *outMeter_ = nullptr;
    ui::ReductionBar *gateBar_ = nullptr, *deessBar_ = nullptr, *compBar_ = nullptr;
};

} // namespace

AudioProcessorEditor* VoiceProcessor::createEditor() { return new VoiceEditor(*this); }

} // namespace reka
