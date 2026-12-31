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
        {n("Discord : fond discret"), {{"target", -26}, {"duck", 14}}},
        {n("Discord : soirée musique"), {{"target", -17}, {"duck", 10}, {"release", 900}}},
        {n("Animateur radio"), {{"target", -18}, {"duck", 20}, {"attack", 25}, {"hold", 700}, {"release", 1400}, {"carve", 60}}},
        {n("Karaoké : la musique reste"), {{"target", -20}, {"duck_on", 0}, {"ceiling", -3}}},
        {n("Jeu sous la voix"), {{"level_on", 0}, {"duck", 8}, {"attack", 20}, {"hold", 200}, {"release", 350}}},
    };
}

MusicProcessor::MusicProcessor() : RekaProcessor("REKA Music", musicLayout(), musicPresets()) {}

void MusicProcessor::prepareDsp(double sampleRate, int) { chain_.prepare(sampleRate); }

void MusicProcessor::processDsp(float* left, float* right, int count) {
    auto p = readMusicParameters(*this);
    p.inputDb = value("input");
    const int channel = static_cast<int>(value("link"));
    const float voice = link_.read(channel);
    chain_.process(left, right, count, p, voice);
    const auto& m = chain_.meters();
    duck.voiceDb.store(voice, std::memory_order_relaxed);
    duck.linked.store(link_.isAlive(channel), std::memory_order_relaxed);
    duck.duckDb.store(m.duckDb, std::memory_order_relaxed);
    duck.levelDb.store(m.levelDb, std::memory_order_relaxed);
    duck.loudness.store(m.loudness, std::memory_order_relaxed);
}

namespace {

class MusicEditor : public ui::RekaEditor {
public:
    explicit MusicEditor(MusicProcessor& p)
        : RekaEditor(p, "REKA Music", "la musique s'efface quand tu parles", ui::colour::violet, 1000, 500), music_(p), graph_(p) {
        for (Component* c : std::initializer_list<Component*>{&graph_, &duckPanel_, &level_, &output_}) content.addAndMakeVisible(*c);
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
        const float gain = music_.duck.levelDb.load();
        level_.setNote((gain > 0 ? "+" : "") + String(gain, 1) + " dB");
        link_->setAlive(music_.duck.linked.load());
    }

    MusicProcessor& music_;
    DuckGraph graph_;
    ui::Panel duckPanel_{"Baisse sous la voix"}, level_{"Volume"}, output_{"Son et sortie"};
    ui::LinkBox* link_ = nullptr;
    ui::LevelMeter* meter_ = nullptr;
};

} // namespace

AudioProcessorEditor* MusicProcessor::createEditor() { return new MusicEditor(*this); }

} // namespace reka
