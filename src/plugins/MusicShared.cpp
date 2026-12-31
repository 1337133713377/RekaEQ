#include "MusicShared.h"

namespace reka {

using namespace juce;

void addMusicParameters(Layout& l, float defaultDuckDb) {
    addBool(l, "enhance_on", "Son XXL", true);
    addFloat(l, "impact", "Impact", 0, 100, 60, "%", 0);
    addFloat(l, "sub", "Sub (retour casque)", 0, 100, 25, "%", 0);
    addFloat(l, "bass", "Basses", 0, 100, 55, "%", 0);
    addFloat(l, "punch", "Rondeur des basses", 0, 100, 50, "%", 0);
    addFloat(l, "clarity", "Clarté", 0, 100, 45, "%", 0);
    addFloat(l, "density", "Densité", 0, 100, 40, "%", 0);
    addFloat(l, "karaoke", "Karaoké", 0, 100, 0, "%", 0);
    for (int b = 1; b <= 4; ++b) addFloat(l, ("trim" + String(b)).toRawUTF8(), ("Bande " + String(b)).toRawUTF8(), -12, 12, 0, "dB");
    addBool(l, "level_on", "Volume égalisé", true);
    addFloat(l, "target", "Volume visé", -36, -10, -17, "LUFS", 0);
    addBool(l, "duck_on", "Baisse sous la voix", true);
    addFloat(l, "duck", "Baisse", 0, 40, defaultDuckDb, "dB", 0);
    addFloat(l, "threshold", "Seuil de la voix", -70, -10, -45, "dB", 0);
    addFloat(l, "carve", "Place pour la voix", 0, 100, 40, "%", 0);
    addFloat(l, "attack", "Attaque", 5, 500, 40, "ms", 0, 60);
    addFloat(l, "hold", "Maintien", 0, 2000, 350, "ms", 0, 500);
    addFloat(l, "release", "Retour", 50, 4000, 600, "ms", 0, 700);
    addFloat(l, "lowcut", "Coupe-bas", 20, 300, 30, "Hz", 0, 90);
    addFloat(l, "width", "Largeur stéréo", 0, 150, 100, "%", 0);
    addFloat(l, "output", "Sortie", -40, 12, 0, "dB", 1, -6);
    addFloat(l, "ceiling", "Plafond", -12, 0, -2, "dB");
    addLink(l);
}

dsp::MusicParams readMusicParameters(const RekaProcessor& p) {
    dsp::MusicParams m;
    m.enhanceOn = p.isOn("enhance_on");
    m.impact = p.value("impact") * 0.01f;
    m.sub = p.value("sub") * 0.01f;
    m.bass = p.value("bass") * 0.01f;
    m.punch = p.value("punch") * 0.01f;
    m.clarity = p.value("clarity") * 0.01f;
    m.density = p.value("density") * 0.01f;
    m.karaoke = p.value("karaoke") * 0.01f;
    m.trimDb = {p.value("trim1"), p.value("trim2"), p.value("trim3"), p.value("trim4")};
    m.levelOn = p.isOn("level_on");
    m.targetLufs = p.value("target");
    m.duckOn = p.isOn("duck_on");
    m.duckDb = p.value("duck");
    m.thresholdDb = p.value("threshold");
    m.carve = p.value("carve") * 0.01f;
    m.attackMs = p.value("attack");
    m.holdMs = p.value("hold");
    m.releaseMs = p.value("release");
    m.lowCutHz = p.value("lowcut");
    m.width = p.value("width") * 0.01f;
    m.outputDb = p.value("output");
    m.ceilingDb = p.value("ceiling");
    return m;
}

ui::BandBars* setUpEnhancer(ui::Panel& panel, RekaProcessor& p) {
    panel.setToggle(p, "enhance_on");
    panel.addKnob(p, "impact", "Impact");
    panel.addKnob(p, "sub", "Sub");
    panel.addKnob(p, "bass", "Basses");
    panel.addKnob(p, "punch", "Rondeur");
    panel.addKnob(p, "clarity", "Clarté");
    panel.addKnob(p, "density", "Densité");
    panel.addKnob(p, "karaoke", "Karaoké");
    auto* bars = new ui::BandBars(p);
    panel.setSide(std::unique_ptr<Component>(bars), 150);
    return bars;
}

void DuckGraph::push(const DuckState& state, float musicPeak) {
    const auto i = static_cast<size_t>(write_);
    voice_[i] = std::max(state.voiceDb.load(), -70.0f);
    // Retombée douce : un hôte à gros blocs n'envoie pas un niveau à chaque image.
    const float last = music_[static_cast<size_t>((write_ + length - 1) % length)];
    music_[i] = std::max({dsp::toDb(musicPeak), last - 2.5f, -70.0f});
    now_ = state.duckDb.load();
    linked_ = state.linked.load();
    write_ = (write_ + 1) % length;
    repaint();
}

void DuckGraph::paint(Graphics& g) {
    const auto area = getLocalBounds().toFloat();
    const float w = area.getWidth(), h = area.getHeight();
    g.setColour(ui::colour::section);
    g.fillRoundedRectangle(area, 12.0f);
    const auto y = [h](float db) { return jmap(jlimit(-70.0f, 0.0f, db), -70.0f, 0.0f, h, 10.0f); };
    const auto trace = [&](const std::array<float, length>& values, bool closed) {
        Path path;
        for (int i = 0; i < length; ++i) {
            const float px = w * static_cast<float>(i) / (length - 1), py = y(values[static_cast<size_t>((write_ + i) % length)]);
            i == 0 ? path.startNewSubPath(px, py) : path.lineTo(px, py);
        }
        if (closed) {
            path.lineTo(w, h);
            path.lineTo(0.0f, h);
            path.closeSubPath();
        }
        return path;
    };
    const auto* look = dynamic_cast<ui::Look*>(&getLookAndFeel());
    const auto accent = look != nullptr ? look->accent : ui::colour::violet;
    {
        const Graphics::ScopedSaveState save(g);
        Path clip;
        clip.addRoundedRectangle(area, 12.0f);
        g.reduceClipRegion(clip);
        g.setColour(accent.withAlpha(0.3f));
        g.fillPath(trace(music_, true));
        g.setColour(accent);
        g.strokePath(trace(music_, false), PathStrokeType(1.6f));
        g.setColour(ui::colour::green.withAlpha(0.18f));
        g.fillPath(trace(voice_, true));
        g.setColour(ui::colour::green);
        g.strokePath(trace(voice_, false), PathStrokeType(1.6f));
        const float threshold = y(processor_.value("threshold"));
        const float dashes[] = {5.0f, 5.0f};
        g.setColour(ui::colour::textDim.withAlpha(0.7f));
        g.drawDashedLine({0.0f, threshold, w, threshold}, dashes, 2, 1.0f);
        g.setFont(ui::font(11.0f));
        g.drawText("seuil de la voix", roundToInt(w) - 110, roundToInt(threshold) - 16, 100, 14, Justification::right);
    }
    g.setColour(ui::colour::border);
    g.drawRoundedRectangle(area.reduced(0.5f), 12.0f, 1.0f);

    auto legend = getLocalBounds().reduced(14, 10).removeFromTop(18);
    g.setFont(ui::font(13.0f, true));
    g.setColour(ui::colour::green);
    g.drawText("Voix", legend.removeFromLeft(42), Justification::left);
    g.setColour(accent);
    g.drawText("Musique", legend.removeFromLeft(74), Justification::left);
    g.setFont(ui::font(13.0f));
    g.setColour(ui::colour::textDim);
    if (now_ > 0.3f) g.drawText("-" + String(roundToInt(now_)) + " dB pendant que tu parles", legend, Justification::left);
    else if (!linked_) g.drawText(ui::utf8("Aucun REKA Voice sur ce lien : pose-le sur ton micro"), legend, Justification::left);
}

} // namespace reka
