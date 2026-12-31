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
    addFloat(l, "deess_freq", "Fréquence du dé-esseur", 3000, 10000, 6000, "Hz", 0);
    addFloat(l, "low", "Grave", -12, 12, 0, "dB");
    addFloat(l, "presence", "Présence", -12, 12, 0, "dB");
    addFloat(l, "air", "Air", -12, 12, 0, "dB");
    addFloat(l, "warmth", "Chaleur", 0, 100, 0, "%", 0);
    addBool(l, "comp_on", "Compresseur", true);
    addFloat(l, "comp", "Seuil du compresseur", -50, 0, -24, "dB", 0);
    addFloat(l, "ratio", "Ratio", 1, 12, 3, ": 1", 1, 3.5f);
    addChoice(l, "comp_style", "Style du compresseur", {"Voix", "Doux", "Punch", String::fromUTF8("Serré")}, 0);
    addFloat(l, "comp_attack", "Attaque du compresseur", 0.5f, 80, 6, "ms", 1, 10);
    addFloat(l, "comp_release", "Relâchement du compresseur", 20, 1000, 120, "ms", 0, 150);
    addFloat(l, "comp_mix", "Mélange du compresseur", 0, 100, 100, "%", 0);
    addFloat(l, "makeup", "Gain du compresseur", 0, 24, 4, "dB");
    addBool(l, "radio_on", "Radio", true);
    addFloat(l, "density", "Densité", 0, 100, 75, "%", 0);
    addFloat(l, "body", "Corps", 0, 100, 60, "%", 0);
    addFloat(l, "shine", "Brillance", 0, 100, 55, "%", 0);
    addFloat(l, "power", "Puissance", 0, 12, 6, "dB");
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
        {n("Radio de nuit : grave et intime"), {{"density", 80}, {"body", 90}, {"shine", 35}, {"power", 5}, {"warmth", 30}, {"lowcut", 55}, {"presence", -1}}},
        {n("Animateur matinale : ça claque"), {{"density", 95}, {"body", 45}, {"shine", 80}, {"power", 9}, {"comp_style", 3}, {"presence", 2}, {"deess", 70}}},
        {n("Bande-annonce de cinéma"), {{"density", 90}, {"body", 100}, {"shine", 50}, {"power", 7}, {"warmth", 45}, {"low", 3}, {"lowcut", 45}}},
        {n("Pièce bruyante, son radio"), {{"denoise", 100}, {"gate", -42}, {"gate_release", 120}, {"lowcut", 100}, {"density", 60}}},
        {n("Discord : voix claire"), {{"radio_on", 0}, {"presence", 2.5f}, {"air", 1.5f}, {"low", -1.5f}}},
        {n("Naturel, délai minimum"), {{"radio_on", 0}, {"denoise_on", 0}, {"comp_style", 1}, {"comp", -20}, {"ratio", 2}, {"makeup", 2}, {"deess", 30}}},
        {n("Chant sur la musique"), {{"radio_on", 0}, {"denoise_on", 0}, {"gate_on", 0}, {"comp", -26}, {"ratio", 3.5f}, {"makeup", 6}, {"air", 3}, {"warmth", 20}}},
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
    p.radioOn = isOn("radio_on");
    p.density = value("density") * 0.01f;
    p.body = value("body") * 0.01f;
    p.shine = value("shine") * 0.01f;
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

void VoiceProcessor::processDsp(float* left, float* right, int count) {
    chain_.process(left, right, count, params());
    const auto& m = chain_.meters();
    link_.publish(static_cast<int>(value("link")), m.voiceDb);
    gateDb.store(-dsp::toDb(m.gateGain), std::memory_order_relaxed);
    deessDb.store(m.deessDb, std::memory_order_relaxed);
    for (size_t b = 0; b < dsp::broadcastBands; ++b) bands[b].store(m.bandsDb[b], std::memory_order_relaxed);
    compDb.store(m.compDb, std::memory_order_relaxed);
}

namespace {

class VoiceEditor : public ui::RekaEditor {
public:
    explicit VoiceEditor(VoiceProcessor& p)
        : RekaEditor(p, "REKA Voice", "ta voix comme à la radio", ui::colour::green, 1000, 660), voice_(p) {
        for (auto* panel : {&input_, &noise_, &gate_, &deess_, &tone_, &comp_, &radio_, &output_}) content.addAndMakeVisible(*panel);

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
        radio_.addKnob(p, "body", "Corps");
        radio_.addKnob(p, "shine", "Brillance");
        radio_.addKnob(p, "power", "Puissance");
        radio_.setSide(own(bands_ = new ui::BandBars(p)), 160);
        output_.addKnob(p, "output", "Niveau");
        output_.addKnob(p, "ceiling", "Plafond");
        auto link = std::make_unique<ui::LinkBox>(p);
        link->setTooltip(ui::utf8("REKA Music et REKA Deck réglés sur le même lien baissent la musique quand tu parles."));
        link->setAlive(true);
        output_.setFooter(std::move(link));
        output_.setSide(own(outMeter_ = new ui::LevelMeter), 34);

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

    void refresh() override {
        inMeter_->push(take(voice_.inputPeak[0]), take(voice_.inputPeak[1]));
        outMeter_->push(take(voice_.outputPeak[0]), take(voice_.outputPeak[1]));
        gateBar_->push(voice_.isOn("gate_on") ? voice_.gateDb.load() : 0.0f);
        deessBar_->push(voice_.deessDb.load());
        bands_->push(voice_.bands);
        compBar_->push(voice_.compDb.load());
        const double rate = voice_.getSampleRate();
        output_.setNote(rate > 0 ? "+" + String(1000.0 * voice_.getLatencySamples() / rate, 1) + " ms" : String());
    }

    VoiceProcessor& voice_;
    ui::Panel input_{"Entrée"}, noise_{"Anti-bruit"}, gate_{"Porte"}, deess_{"Dé-esseur"}, tone_{"Timbre"}, comp_{"Compresseur"}, radio_{"Radio"}, output_{"Sortie"};
    ui::BandBars* bands_ = nullptr;
    ui::LevelMeter *inMeter_ = nullptr, *outMeter_ = nullptr;
    ui::ReductionBar *gateBar_ = nullptr, *deessBar_ = nullptr, *compBar_ = nullptr;
};

} // namespace

AudioProcessorEditor* VoiceProcessor::createEditor() { return new VoiceEditor(*this); }

} // namespace reka
