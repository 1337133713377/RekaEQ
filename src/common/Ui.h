// Interface commune : l'allure de REKA (thème « Dark Studio »), et les éléments dont chaque plugin est fait.
#pragma once

#include "RekaProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace reka::ui {

namespace colour {
inline const juce::Colour window{0xff0f1115}, panel{0xff161920}, section{0xff12151b}, deep{0xff0b0d11};
inline const juce::Colour border{0xff2a2f3d}, borderSoft{0xff232836}, button{0xff1f2430}, buttonHover{0xff272d3b};
inline const juce::Colour text{0xfff8fafc}, textDim{0xff94a3b8}, textMuted{0xff5b6577};
inline const juce::Colour red{0xffef4444}, yellow{0xffffcc00}, green{0xff22c55e};
inline const juce::Colour blue{0xff3b82f6}, violet{0xffa855f7}, amber{0xfff59e0b};
} // namespace colour

juce::Font font(float height, bool bold = false);
inline juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }

inline juce::String lufs(float v) { return v < -60.0f ? juce::String("silence") : juce::String(juce::roundToInt(v)) + " LUFS"; }

class Look : public juce::LookAndFeel_V4 {
public:
    explicit Look(juce::Colour accent);
    juce::Colour accent;

    juce::Typeface::Ptr getTypefaceForFont(const juce::Font&) override;
    void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    juce::Slider::SliderLayout getSliderLayout(juce::Slider&) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return font(13.0f); }
    void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return font(13.0f); }
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override { return font(14.0f); }
    void drawPopupMenuBackground(juce::Graphics&, int, int) override;
};

// Bouton rotatif lié à un réglage. Double-clic : valeur de départ ; clic sur la valeur : la taper.
class Knob : public juce::Component {
public:
    Knob(RekaProcessor&, const juce::String& id, const char* label);
    void resized() override;
    void paint(juce::Graphics&) override;
    juce::Slider slider;

private:
    juce::String label_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment_;
};

class Choice : public juce::ComboBox {
public:
    Choice(RekaProcessor&, const juce::String& id);

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attachment_;
};

class Toggle : public juce::ToggleButton {
public:
    Toggle(RekaProcessor&, const juce::String& id);

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment_;
};

// Section encadrée : un titre, un interrupteur facultatif, des boutons alignés et une ligne en bas.
class Panel : public juce::Component {
public:
    explicit Panel(const char* title) : title_(utf8(title)) {}
    void setToggle(RekaProcessor&, const juce::String& id);
    void addKnob(RekaProcessor&, const juce::String& id, const char* label);
    void setFooter(std::unique_ptr<juce::Component>);
    void setSide(std::unique_ptr<juce::Component>, int width); // à droite, sur toute la hauteur
    void setNote(const juce::String& note);                    // petit texte à droite du titre
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    juce::String title_, note_;
    std::unique_ptr<Toggle> toggle_;
    std::vector<std::unique_ptr<Knob>> knobs_;
    std::unique_ptr<juce::Component> footer_, side_;
    int sideWidth_ = 0;
};

// VU-mètre stéréo à LED, comme dans la console REKA. Retombe doucement, avec un trait sur les crêtes.
class LevelMeter : public juce::Component {
public:
    void push(float leftPeak, float rightPeak);
    void paint(juce::Graphics&) override;

private:
    std::array<float, 2> level_{-80.0f, -80.0f}, hold_{-80.0f, -80.0f};
    std::array<int, 2> holdTicks_{};
};

// Barre horizontale : réduction en dB, ou état de la porte.
class ReductionBar : public juce::Component {
public:
    explicit ReductionBar(float rangeDb) : range_(rangeDb) {}
    void push(float reductionDb);
    void paint(juce::Graphics&) override;

private:
    float range_, shown_ = 0.0f;
};

// Ce que fait la densité multibande : chaque bande monte ou descend en direct.
// Glisser une bande la monte ou la baisse (réglages trim1 à trim4), double-clic la remet à zéro.
class BandBars : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit BandBars(RekaProcessor&);
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void push(const std::array<std::atomic<float>, 4>& gainsDb);
    void paint(juce::Graphics&) override;

private:
    std::array<juce::RangedAudioParameter*, 4> trims_{};
    std::array<float, 4> shown_{};
    int dragging_ = -1;
    float startDb_ = 0;
};

// Deux éléments côte à côte sur la ligne du bas d'une section.
class Row : public juce::Component {
public:
    Row(std::unique_ptr<juce::Component> first, int firstWidth, std::unique_ptr<juce::Component> second)
        : first_(std::move(first)), second_(std::move(second)), width_(firstWidth) {
        addAndMakeVisible(*first_);
        addAndMakeVisible(*second_);
    }
    void resized() override {
        auto area = getLocalBounds();
        first_->setBounds(area.removeFromLeft(width_));
        second_->setBounds(area.withTrimmedLeft(12));
    }

private:
    std::unique_ptr<juce::Component> first_, second_;
    int width_;
};

// Pastille « voix reçue » et choix du lien.
class LinkBox : public juce::Component, public juce::SettableTooltipClient {
public:
    explicit LinkBox(RekaProcessor&);
    void setAlive(bool alive);
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    Choice choice_;
    bool alive_ = false;
};

// Fenêtre : bandeau (logo, nom, réglages prêts à l'emploi, marche/arrêt), contenu à l'échelle, rafraîchi 30 fois par seconde.
class RekaEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    RekaEditor(RekaProcessor&, const char* title, const char* subtitle, juce::Colour accent, int width, int height);
    ~RekaEditor() override;
    void resized() final;
    void paint(juce::Graphics&) override;

    static constexpr int headerHeight = 60, margin = 12;

protected:
    // Les composants vont dans `content`, dont la taille ne change jamais.
    juce::Component content;
    juce::Rectangle<int> body() const { return {margin, headerHeight, width_ - 2 * margin, height_ - headerHeight - margin}; }
    virtual void refresh() = 0;
    void start(); // à la fin du constructeur de chaque plugin
    static float take(std::atomic<float>& peak) { return peak.exchange(0.0f, std::memory_order_relaxed); }

    RekaProcessor& processor_;
    Look look;

private:
    void timerCallback() override;
    void showPreset();

    struct Header;
    std::unique_ptr<Header> header_;
    juce::TooltipWindow tooltips_{this, 600};
    int width_, height_;
    bool wasPressed_ = false;
};

} // namespace reka::ui
