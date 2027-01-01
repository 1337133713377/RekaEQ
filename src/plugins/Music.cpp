#include "Music.h"

namespace reka {

using namespace juce;

static Layout musicLayout() {
    Layout l;
    addFloat(l, "input", "Gain d'entrée", -24, 24, 0, "dB");
    addMusicParameters(l, 14);
    return l;
}

static std::vector<Preset> musicPresets() {
    const auto n = [](const char* text) { return String::fromUTF8(text); };
    return {
        {n("Apple Music : gros son"), {}},
        {n("Apple Music : basses énormes"), {{"impact", 80}, {"sub", 60}, {"bass", 90}, {"punch", 85}, {"clarity", 50}, {"density", 50}, {"target", -18}}},
        {n("Discord stéréo : pleine qualité"), {{"impact", 75}, {"sub", 50}, {"bass", 60}, {"punch", 30}, {"clarity", 50}, {"density", 35}, {"width", 125}, {"target", -18}}},
        {n("Discord stéréo : impact maximum"), {{"impact", 100}, {"sub", 75}, {"bass", 70}, {"punch", 35}, {"clarity", 60}, {"density", 40}, {"width", 135}, {"target", -17}}},
        {n("Retour casque : impact maximum"), {{"impact", 100}, {"sub", 70}, {"bass", 65}, {"punch", 40}, {"clarity", 60}, {"density", 45}, {"width", 115}, {"target", -15}}},
        {n("Rap / trap"), {{"impact", 75}, {"sub", 45}, {"bass", 75}, {"punch", 80}, {"clarity", 40}, {"density", 45}, {"target", -18}}},
        {n("Électro / soirée"), {{"impact", 80}, {"sub", 35}, {"bass", 65}, {"punch", 55}, {"clarity", 60}, {"density", 65}, {"target", -16}, {"duck", 10}, {"release", 900}}},
        {n("Vieux morceau, son terne"), {{"impact", 70}, {"bass", 50}, {"punch", 65}, {"clarity", 90}, {"density", 60}}},
        {n("Discord : fond discret"), {{"impact", 25}, {"sub", 0}, {"target", -26}, {"duck", 14}, {"bass", 30}, {"punch", 30}, {"clarity", 25}}},
        {n("Animateur radio"), {{"target", -18}, {"duck", 20}, {"attack", 25}, {"hold", 700}, {"release", 1400}, {"carve", 60}}},
        {n("Karaoké : chant effacé"), {{"karaoke", 100}, {"target", -20}, {"duck_on", 0}, {"ceiling", -3}}},
        {n("Musique jamais baissée"), {{"duck_on", 0}, {"ceiling", -3}}},
        {n("Jeu sous la voix"), {{"enhance_on", 0}, {"level_on", 0}, {"duck", 8}, {"attack", 20}, {"hold", 200}, {"release", 350}}},
    };
}

MusicProcessor::MusicProcessor() : RekaProcessor("REKA Music", musicLayout(), musicPresets()) {}

void MusicProcessor::prepareDsp(double sampleRate, int) {
    chain_.prepare(sampleRate);
    meter_.prepare(sampleRate);
}

void MusicProcessor::processDsp(float* left, float* right, int count) {
    auto p = readMusicParameters(*this);
    p.inputDb = value("input");
    const int channel = static_cast<int>(value("link"));
    const float voice = link_.read(channel);
    chain_.process(left, right, count, p, voice);
    const auto& m = chain_.meters();
    for (int i = 0; i < count; ++i) meter_.next(left[i], right[i], false, 0);
    duck.outputLoudness.store(meter_.loudness(), std::memory_order_relaxed);
    duck.voiceDb.store(voice, std::memory_order_relaxed);
    duck.linked.store(link_.isAlive(channel), std::memory_order_relaxed);
    for (size_t b = 0; b < dsp::broadcastBands; ++b) duck.bands[b].store(m.bandsDb[b], std::memory_order_relaxed);
    duck.duckDb.store(m.duckDb, std::memory_order_relaxed);
    duck.levelDb.store(m.levelDb, std::memory_order_relaxed);
    duck.loudness.store(m.loudness, std::memory_order_relaxed);
}

namespace {

class MusicEditor : public ui::RekaEditor {
public:
    explicit MusicEditor(MusicProcessor& p)
        : RekaEditor(p, "REKA Music", "du gros son, qui s'efface quand tu parles", ui::colour::violet, 1000, 650), music_(p), graph_(p) {
        for (Component* c : std::initializer_list<Component*>{&graph_, &enhance_, &duckPanel_, &level_, &output_}) content.addAndMakeVisible(*c);
        bands_ = setUpEnhancer(enhance_, p);
        duckPanel_.setToggle(p, "duck_on");
        duckPanel_.addKnob(p, "duck", "Baisse");
        duckPanel_.addKnob(p, "threshold", "Seuil");
        duckPanel_.addKnob(p, "carve", "Place voix");
        duckPanel_.addKnob(p, "attack", "Attaque");
        duckPanel_.addKnob(p, "hold", "Maintien");
        duckPanel_.addKnob(p, "release", "Retour");
        duckPanel_.setFooter(std::unique_ptr<Component>(link_ = new ui::LinkBox(p)));
        link_->setTooltip(ui::utf8("Le même lien que dans REKA Voice. Vert : la voix est reçue."));
        level_.setToggle(p, "level_on");
        level_.addKnob(p, "target", "Volume visé");
        output_.addKnob(p, "input", "Entrée");
        output_.addKnob(p, "lowcut", "Coupe-bas");
        output_.addKnob(p, "width", "Largeur");
        output_.addKnob(p, "output", "Niveau");
        output_.setSide(std::unique_ptr<Component>(meter_ = new ui::LevelMeter), 34);

        auto area = body();
        auto bottom = area.removeFromBottom(200);
        area.removeFromBottom(10);
        enhance_.setBounds(area.removeFromTop(180));
        area.removeFromTop(10);
        graph_.setBounds(area);
        duckPanel_.setBounds(bottom.removeFromLeft(464));
        bottom.removeFromLeft(10);
        level_.setBounds(bottom.removeFromLeft(150));
        bottom.removeFromLeft(10);
        output_.setBounds(bottom);
        start();
    }

private:
    void refresh() override {
        const float left = take(music_.outputPeak[0]), right = take(music_.outputPeak[1]);
        meter_->push(left, right);
        graph_.push(music_.duck, std::max(left, right));
        output_.setNote(ui::lufs(music_.duck.outputLoudness.load()));
        bands_->push(music_.duck.bands);
        const float gain = music_.duck.levelDb.load();
        level_.setNote((gain > 0 ? "+" : "") + String(gain, 1) + " dB");
        link_->setAlive(music_.duck.linked.load());
    }

    MusicProcessor& music_;
    DuckGraph graph_;
    ui::Panel enhance_{"Son XXL"}, duckPanel_{"Baisse sous la voix"}, level_{"Volume"}, output_{"Son et sortie"};
    ui::BandBars* bands_ = nullptr;
    ui::LinkBox* link_ = nullptr;
    ui::LevelMeter* meter_ = nullptr;
};

} // namespace

AudioProcessorEditor* MusicProcessor::createEditor() { return new MusicEditor(*this); }

} // namespace reka
