#include "Ui.h"

#include <BinaryData.h>

namespace reka::ui {

using namespace juce;

static Typeface::Ptr typeface(bool bold) {
    static const Typeface::Ptr medium = Typeface::createSystemTypefaceFor(BinaryData::InterMedium_ttf, BinaryData::InterMedium_ttfSize);
    static const Typeface::Ptr semiBold = Typeface::createSystemTypefaceFor(BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize);
    return bold ? semiBold : medium;
}

Font font(float height, bool bold) { return Font(FontOptions(typeface(bold)).withHeight(height)); }

static void drawBox(Graphics& g, Rectangle<float> area, Colour fill, Colour line, float corner) {
    g.setColour(fill);
    g.fillRoundedRectangle(area, corner);
    g.setColour(line);
    g.drawRoundedRectangle(area.reduced(0.5f), corner, 1.0f);
}

// --- Look -------------------------------------------------------------------------------------------------------

Look::Look(Colour a) : accent(a) {
    setColour(Slider::textBoxTextColourId, colour::text);
    setColour(Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour(Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour(Slider::textBoxHighlightColourId, accent.withAlpha(0.5f));
    setColour(Label::textWhenEditingColourId, colour::text);
    setColour(Label::outlineWhenEditingColourId, accent);
    setColour(TextEditor::backgroundColourId, colour::deep);
    setColour(TextEditor::textColourId, colour::text);
    setColour(TextEditor::highlightColourId, accent.withAlpha(0.5f));
    setColour(ComboBox::textColourId, colour::text);
    setColour(TextButton::textColourOffId, colour::text);
    setColour(TextButton::textColourOnId, colour::text);
    setColour(PopupMenu::backgroundColourId, colour::panel);
    setColour(PopupMenu::textColourId, colour::text);
    setColour(PopupMenu::highlightedBackgroundColourId, accent);
    setColour(PopupMenu::highlightedTextColourId, colour::text);
    setColour(TooltipWindow::backgroundColourId, colour::button);
    setColour(TooltipWindow::textColourId, colour::text);
    setColour(TooltipWindow::outlineColourId, colour::border);
    setColour(ScrollBar::thumbColourId, colour::border);
}

Typeface::Ptr Look::getTypefaceForFont(const Font& f) { return typeface(f.isBold()); }

void Look::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float position, float start, float end, Slider& slider) {
    const auto area = Rectangle<int>(x, y, w, h).toFloat();
    const float size = std::min(area.getWidth(), area.getHeight()) - 6.0f, radius = size * 0.5f, line = size * 0.09f;
    const auto centre = area.getCentre();
    const float angle = start + position * (end - start);
    const bool enabled = slider.isEnabled();
    const auto tint = enabled ? accent : colour::textMuted;

    Path track;
    track.addCentredArc(centre.x, centre.y, radius - line, radius - line, 0.0f, start, end, true);
    g.setColour(tint.withMultipliedSaturation(0.7f).withMultipliedBrightness(0.35f));
    g.strokePath(track, PathStrokeType(line, PathStrokeType::curved, PathStrokeType::rounded));

    // L'arc part de zéro quand le réglage va du négatif au positif.
    float origin = start;
    if (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0) origin = start + static_cast<float>(slider.valueToProportionOfLength(0.0)) * (end - start);
    if (std::abs(angle - origin) > 0.01f) {
        Path arc;
        arc.addCentredArc(centre.x, centre.y, radius - line, radius - line, 0.0f, std::min(origin, angle), std::max(origin, angle), true);
        g.setColour(tint);
        g.strokePath(arc, PathStrokeType(line, PathStrokeType::curved, PathStrokeType::rounded));
    }

    const float cap = radius - line * 2.6f;
    const auto disc = Rectangle<float>(cap * 2, cap * 2).withCentre(centre);
    g.setGradientFill(ColourGradient(Colour(0xff3a4152), centre.x, disc.getY(), Colour(0xff1b1f29), centre.x, disc.getBottom(), false));
    g.fillEllipse(disc);
    g.setColour(colour::border);
    g.drawEllipse(disc, 1.0f);

    Path pointer;
    pointer.addRoundedRectangle(-1.5f, -cap * 0.86f, 3.0f, cap * 0.5f, 1.5f);
    g.setColour(enabled ? colour::text : colour::textDim);
    g.fillPath(pointer, AffineTransform::rotation(angle).translated(centre));
}

void Look::drawLinearSlider(Graphics& g, int x, int y, int w, int h, float position, float, float, Slider::SliderStyle, Slider&) {
    const float middle = static_cast<float>(y) + static_cast<float>(h) * 0.5f, left = static_cast<float>(x);
    g.setColour(colour::button);
    g.fillRoundedRectangle(left, middle - 3.0f, static_cast<float>(w), 6.0f, 3.0f);
    g.setColour(accent);
    g.fillRoundedRectangle(left, middle - 3.0f, std::max(0.0f, position - left), 6.0f, 3.0f);
    g.setColour(colour::text);
    g.fillEllipse(Rectangle<float>(14.0f, 14.0f).withCentre({position, middle}));
}

Label* Look::createSliderTextBox(Slider& slider) {
    auto* label = LookAndFeel_V4::createSliderTextBox(slider);
    label->setFont(font(14.0f));
    return label;
}

Slider::SliderLayout Look::getSliderLayout(Slider& slider) {
    auto layout = LookAndFeel_V4::getSliderLayout(slider);
    if (slider.isRotary()) {
        auto area = slider.getLocalBounds();
        layout.textBoxBounds = area.removeFromBottom(18);
        layout.sliderBounds = area;
    }
    return layout;
}

void Look::drawToggleButton(Graphics& g, ToggleButton& button, bool over, bool) {
    const auto area = Rectangle<float>(30.0f, 16.0f).withCentre(button.getLocalBounds().toFloat().getCentre());
    const bool on = button.getToggleState();
    g.setColour(on ? accent : (over ? colour::buttonHover : colour::button));
    g.fillRoundedRectangle(area, 8.0f);
    if (!on) {
        g.setColour(colour::border);
        g.drawRoundedRectangle(area.reduced(0.5f), 8.0f, 1.0f);
    }
    g.setColour(on ? colour::text : colour::textMuted);
    g.fillEllipse(Rectangle<float>(10.0f, 10.0f).withCentre({on ? area.getRight() - 8.0f : area.getX() + 8.0f, area.getCentreY()}));
}

void Look::drawButtonBackground(Graphics& g, Button& button, const Colour&, bool over, bool down) {
    const auto area = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState();
    drawBox(g, area, on ? accent.withMultipliedBrightness(down ? 0.85f : 1.0f) : (over || down ? colour::buttonHover : colour::button),
            on ? accent : colour::border, 8.0f);
}

void Look::drawComboBox(Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box) {
    drawBox(g, Rectangle<int>(w, h).toFloat(), box.isMouseOver(true) ? colour::buttonHover : colour::button, colour::border, 8.0f);
    const float x = static_cast<float>(w) - 15.0f, y = static_cast<float>(h) * 0.5f;
    Path arrow;
    arrow.startNewSubPath(x - 4.0f, y - 2.0f);
    arrow.lineTo(x, y + 2.0f);
    arrow.lineTo(x + 4.0f, y - 2.0f);
    g.setColour(colour::textDim);
    g.strokePath(arrow, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded));
}

void Look::positionComboBoxText(ComboBox& box, Label& label) {
    label.setBounds(6, 1, box.getWidth() - 28, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

void Look::drawPopupMenuBackground(Graphics& g, int w, int h) {
    g.fillAll(colour::panel);
    g.setColour(colour::border);
    g.drawRect(0, 0, w, h);
}

// --- Éléments ---------------------------------------------------------------------------------------------------

Knob::Knob(RekaProcessor& p, const String& id, const char* label) : slider(Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow), label_(utf8(label)) {
    auto* parameter = p.apvts.getParameter(id);
    jassert(parameter != nullptr);
    addAndMakeVisible(slider);
    slider.setTextBoxStyle(Slider::TextBoxBelow, false, 84, 18);
    slider.setMouseDragSensitivity(180);
    attachment_ = std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(p.apvts, id, slider);
    slider.setTextValueSuffix(" " + parameter->getLabel());
    slider.setDoubleClickReturnValue(true, static_cast<double>(parameter->convertFrom0to1(parameter->getDefaultValue())));
    slider.setTitle(parameter->getName(100));
    slider.updateText();
}

void Knob::resized() { slider.setBounds(getLocalBounds().withTrimmedBottom(18)); }

void Knob::paint(Graphics& g) {
    g.setColour(colour::textDim);
    g.setFont(font(13.0f));
    g.drawFittedText(label_, getLocalBounds().removeFromBottom(18), Justification::centred, 1, 0.8f);
}

Choice::Choice(RekaProcessor& p, const String& id) {
    if (auto* choice = dynamic_cast<AudioParameterChoice*>(p.apvts.getParameter(id))) {
        addItemList(choice->choices, 1);
        setTitle(choice->getName(100));
    }
    attachment_ = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(p.apvts, id, *this);
}

Toggle::Toggle(RekaProcessor& p, const String& id) {
    setTitle(p.apvts.getParameter(id)->getName(100));
    attachment_ = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, id, *this);
}

void Panel::setToggle(RekaProcessor& p, const String& id) {
    toggle_ = std::make_unique<Toggle>(p, id);
    toggle_->onStateChange = [this] {
        for (auto& knob : knobs_) knob->setAlpha(toggle_->getToggleState() ? 1.0f : 0.4f);
    };
    addAndMakeVisible(*toggle_);
}

void Panel::addKnob(RekaProcessor& p, const String& id, const char* label) {
    knobs_.push_back(std::make_unique<Knob>(p, id, label));
    if (toggle_ != nullptr) knobs_.back()->setAlpha(toggle_->getToggleState() ? 1.0f : 0.4f);
    addAndMakeVisible(*knobs_.back());
}

void Panel::setFooter(std::unique_ptr<Component> footer) {
    footer_ = std::move(footer);
    addAndMakeVisible(*footer_);
}

void Panel::setSide(std::unique_ptr<Component> side, int width) {
    side_ = std::move(side);
    sideWidth_ = width;
    addAndMakeVisible(*side_);
}

void Panel::setNote(const String& note) {
    if (note != note_) {
        note_ = note;
        repaint(0, 0, getWidth(), 34);
    }
}

void Panel::paint(Graphics& g) {
    drawBox(g, getLocalBounds().toFloat(), colour::panel, colour::border, 12.0f);
    auto title = getLocalBounds().reduced(14, 0).removeFromTop(36);
    title.removeFromRight(side_ != nullptr ? sideWidth_ : 0);
    if (toggle_ != nullptr) title.removeFromRight(36);
    g.setColour(colour::text);
    g.setFont(font(15.0f, true));
    g.drawText(title_, title, Justification::centredLeft);
    g.setColour(colour::textMuted);
    g.setFont(font(12.0f));
    g.drawText(note_, title, Justification::centredRight);
}

void Panel::resized() {
    auto area = getLocalBounds().reduced(10, 0).withTrimmedBottom(10);
    if (side_ != nullptr) side_->setBounds(area.removeFromRight(sideWidth_).withTrimmedTop(12));
    auto title = area.removeFromTop(36);
    if (toggle_ != nullptr) toggle_->setBounds(title.removeFromRight(36));
    // Réservé même vide dans les grandes sections : les boutons restent alignés d'une section à l'autre.
    const auto footer = area.removeFromBottom(footer_ != nullptr || getHeight() > 170 ? 26 : 0).reduced(4, 0);
    if (footer_ != nullptr) footer_->setBounds(footer);
    if (knobs_.empty()) return;
    const int width = area.getWidth() / static_cast<int>(knobs_.size());
    for (auto& knob : knobs_) knob->setBounds(area.removeFromLeft(width).withSizeKeepingCentre(std::min(width, 96), std::min(area.getHeight(), 116)));
}

void LevelMeter::push(float left, float right) {
    const float peaks[2] = {left, right};
    for (size_t ch = 0; ch < 2; ++ch) {
        const float db = dsp::toDb(peaks[ch]);
        level_[ch] = std::max(db, level_[ch] - 1.3f);
        if (db >= hold_[ch]) {
            hold_[ch] = db;
            holdTicks_[ch] = 30;
        } else if (--holdTicks_[ch] < 0) {
            hold_[ch] = std::max(-80.0f, hold_[ch] - 0.8f);
        }
    }
    repaint();
}

void LevelMeter::paint(Graphics& g) {
    constexpr float bottom = -60.0f;
    const auto* current = dynamic_cast<Look*>(&getLookAndFeel());
    const auto accent = current != nullptr ? current->accent : colour::blue;
    const auto area = getLocalBounds().toFloat();
    const float width = std::min(9.0f, (area.getWidth() - 3.0f) * 0.5f);
    const int segments = static_cast<int>(area.getHeight() / 4.0f);
    for (int ch = 0; ch < 2; ++ch) {
        const float x = area.getCentreX() + (ch == 0 ? -width - 1.5f : 1.5f);
        const auto index = static_cast<size_t>(ch);
        for (int s = 0; s < segments; ++s) {
            const float db = bottom * (1.0f - static_cast<float>(s + 1) / static_cast<float>(segments));
            const auto tint = db > -2.0f ? colour::red : db > -12.0f ? colour::yellow : accent;
            const bool lit = level_[index] >= db, held = std::abs(hold_[index] - db) < -bottom * 0.5f / static_cast<float>(segments) && hold_[index] > bottom;
            g.setColour(held ? colour::text : lit ? tint : tint.withAlpha(0.13f));
            g.fillRect(x, area.getBottom() - 4.0f * static_cast<float>(s + 1), width, 3.0f);
        }
    }
}

void ReductionBar::push(float db) {
    shown_ = std::max(db, shown_ * 0.85f);
    repaint();
}

void ReductionBar::paint(Graphics& g) {
    auto area = getLocalBounds().toFloat();
    auto text = area.removeFromRight(52.0f);
    const auto bar = area.withSizeKeepingCentre(area.getWidth(), 6.0f);
    g.setColour(colour::button);
    g.fillRoundedRectangle(bar, 3.0f);
    const float part = jlimit(0.0f, 1.0f, shown_ / range_);
    if (part > 0.01f) {
        g.setColour(colour::amber);
        g.fillRoundedRectangle(bar.withLeft(bar.getRight() - bar.getWidth() * part), 3.0f);
    }
    g.setColour(colour::textDim);
    g.setFont(font(12.0f));
    g.drawText(shown_ < 0.05f ? String("0 dB") : "-" + String(std::min(shown_, range_), 1) + " dB", text, Justification::centredRight);
}

BandBars::BandBars(RekaProcessor& p) {
    for (int b = 0; b < 4; ++b) trims_[static_cast<size_t>(b)] = p.apvts.getParameter("trim" + String(b + 1));
    setTooltip(utf8("Ce que fait la densité, bande par bande. Glisse une bande pour la monter ou la baisser, double-clic pour revenir à zéro."));
}

void BandBars::mouseDown(const MouseEvent& e) {
    dragging_ = jlimit(0, 3, e.x * 4 / std::max(1, getWidth()));
    auto& p = *trims_[static_cast<size_t>(dragging_)];
    startDb_ = p.convertFrom0to1(p.getValue());
    p.beginChangeGesture();
}

void BandBars::mouseDrag(const MouseEvent& e) {
    if (dragging_ < 0) return;
    auto& p = *trims_[static_cast<size_t>(dragging_)];
    p.setValueNotifyingHost(p.convertTo0to1(jlimit(-12.0f, 12.0f, startDb_ - static_cast<float>(e.getDistanceFromDragStartY()) * 0.15f)));
}

void BandBars::mouseUp(const MouseEvent&) {
    if (dragging_ >= 0) trims_[static_cast<size_t>(dragging_)]->endChangeGesture();
    dragging_ = -1;
}

void BandBars::mouseDoubleClick(const MouseEvent&) {
    if (dragging_ >= 0) trims_[static_cast<size_t>(dragging_)]->setValueNotifyingHost(0.5f);
}

void BandBars::push(const std::array<std::atomic<float>, 4>& gains) {
    for (size_t b = 0; b < shown_.size(); ++b) shown_[b] += 0.4f * (gains[b].load(std::memory_order_relaxed) - shown_[b]);
    repaint();
}

void BandBars::paint(Graphics& g) {
    const auto* lookNow = dynamic_cast<Look*>(&getLookAndFeel());
    const auto accent = lookNow != nullptr ? lookNow->accent : colour::blue;
    auto area = getLocalBounds().toFloat().reduced(4.0f);
    auto names = area.removeFromBottom(16.0f);
    const float width = area.getWidth() / 4.0f, middle = area.getCentreY(), half = area.getHeight() * 0.5f;
    g.setFont(font(11.0f));
    for (int b = 0; b < 4; ++b) {
        const auto slot = Rectangle<float>(area.getX() + width * static_cast<float>(b), area.getY(), width, area.getHeight()).reduced(5.0f, 0.0f);
        g.setColour(colour::section);
        g.fillRoundedRectangle(slot, 4.0f);
        const float gain = shown_[static_cast<size_t>(b)], y = middle - jlimit(-1.0f, 1.0f, gain / 14.0f) * half;
        g.setColour(gain >= 0.0f ? accent : colour::amber);
        g.fillRect(slot.withTop(std::min(y, middle)).withBottom(std::max(y, middle) + 1.0f));
        const float trim = trims_[static_cast<size_t>(b)]->convertFrom0to1(trims_[static_cast<size_t>(b)]->getValue());
        const float mark = middle - trim / 14.0f * half;
        g.setColour(colour::text);
        g.fillRoundedRectangle(slot.getX() - 2.0f, mark - 1.5f, slot.getWidth() + 4.0f, 3.0f, 1.5f);
        if (dragging_ == b || std::abs(trim) > 0.05f) g.drawText((trim > 0 ? "+" : "") + String(trim, 1), slot.withHeight(14.0f).expanded(6.0f, 0.0f), Justification::centred);
        g.setColour(colour::textDim);
        static const char* const labels[] = {"Grave", "Bas", "Haut", "Aigu"};
        g.drawText(labels[b], names.withX(area.getX() + width * static_cast<float>(b)).withWidth(width), Justification::centred);
    }
}

LinkBox::LinkBox(RekaProcessor& p) : choice_(p, "link") { addAndMakeVisible(choice_); }

void LinkBox::setAlive(bool alive) {
    if (alive != alive_) {
        alive_ = alive;
        repaint();
    }
}

void LinkBox::paint(Graphics& g) {
    const auto dot = Rectangle<float>(8.0f, 8.0f).withCentre({8.0f, static_cast<float>(getHeight()) * 0.5f});
    g.setColour(alive_ ? colour::green : colour::textMuted);
    g.fillEllipse(dot);
    if (alive_) {
        g.setColour(colour::green.withAlpha(0.25f));
        g.fillEllipse(dot.expanded(3.0f));
    }
}

void LinkBox::resized() { choice_.setBounds(getLocalBounds().withTrimmedLeft(20)); }

// --- Fenêtre ----------------------------------------------------------------------------------------------------

struct RekaEditor::Header : public Component {
    static constexpr int userFirst = 1000, saveId = 9001, deleteId = 9002;

    // Réglages fournis, puis ceux de l'utilisateur, puis enregistrer et supprimer.
    void fill() {
        presets.clear(dontSendNotification);
        for (size_t i = 0; i < processor.presets().size(); ++i) presets.addItem(processor.presets()[i].name, static_cast<int>(i) + 1);
        mine = processor.userPresets();
        if (!mine.isEmpty()) presets.addSectionHeading(utf8("Mes réglages"));
        for (int i = 0; i < mine.size(); ++i) presets.addItem(mine[i], userFirst + i);
        presets.addSeparator();
        presets.addItem("Enregistrer sous...", saveId);
        if (mine.contains(processor.presetName())) presets.addItem(utf8("Supprimer « ") + processor.presetName() + utf8(" »"), deleteId);
    }

    void chosen(int id) {
        if (id == saveId) {
            askName();
        } else if (id == deleteId) {
            processor.deleteUserPreset(processor.presetName());
            processor.apvts.state.setProperty("preset", "", nullptr);
        } else if (id >= userFirst) {
            processor.loadUserPreset(mine[id - userFirst]);
        } else if (id > 0) {
            processor.applyPreset(id - 1);
        }
        if (id > 0) fill();
    }

    void askName() {
        dialog = std::make_unique<AlertWindow>(utf8("Enregistrer mes réglages"), utf8("Donne-leur un nom :"), MessageBoxIconType::NoIcon, this);
        dialog->setLookAndFeel(&getLookAndFeel());
        dialog->addTextEditor("nom", mine.contains(processor.presetName()) ? processor.presetName() : String());
        dialog->addButton("Enregistrer", 1, KeyPress(KeyPress::returnKey));
        dialog->addButton("Annuler", 0, KeyPress(KeyPress::escapeKey));
        dialog->enterModalState(true, ModalCallbackFunction::create([safe = SafePointer<Header>(this)](int result) {
            if (safe == nullptr || safe->dialog == nullptr) return;
            if (result == 1) safe->processor.saveUserPreset(safe->dialog->getTextEditorContents("nom"));
            safe->dialog->setVisible(false);
            safe->fill();
        }));
    }

    ~Header() override {
        if (dialog != nullptr) dialog->setLookAndFeel(nullptr);
    }

    Header(RekaProcessor& p, const char* title, const char* subtitle) : processor(p), title_(utf8(title)), subtitle_(utf8(subtitle)), power(p, "bypass") {
        logo_ = ImageCache::getFromMemory(BinaryData::reka_mark_png, BinaryData::reka_mark_pngSize);
        presets.setTextWhenNothingSelected(utf8("Réglages prêts…"));
        fill();
        presets.onChange = [this] { chosen(presets.getSelectedId()); };
        for (auto* b : {&undo, &redo}) addAndMakeVisible(*b);
        help.setTooltip(utf8("Mode d'emploi et réglages de Discord (ouvre le navigateur)"));
        help.onClick = [] { URL("https://github.com/1337133713377/RekaEQ#readme").launchInDefaultBrowser(); };
        addAndMakeVisible(help);
        undo.setTooltip("Annuler");
        redo.setTooltip(utf8("Rétablir"));
        undo.onClick = [&p] { p.markUndo(), p.undo.undo(); };
        redo.onClick = [&p] { p.undo.redo(); };
        compare.onClick = [this, &p] {
            p.swapAB();
            compare.setButtonText(p.showingB() ? "B" : "A");
        };
        compare.setButtonText(p.showingB() ? "B" : "A");
        compare.setTooltip(utf8("Comparer : garde deux versions de tes réglages, A et B, et passe de l'une à l'autre."));
        addAndMakeVisible(compare);
        addAndMakeVisible(presets);
        addAndMakeVisible(power);
    }
    void paint(Graphics& g) override {
        auto area = getLocalBounds().reduced(16, 10);
        g.setImageResamplingQuality(Graphics::highResamplingQuality);
        g.drawImageWithin(logo_, area.getX(), area.getY(), 76, area.getHeight(), RectanglePlacement::centred);
        area.removeFromLeft(90);
        const auto name = font(21.0f, true);
        g.setFont(name);
        g.setColour(colour::text);
        g.drawText(title_, area, Justification::centredLeft);
        area.removeFromLeft(GlyphArrangement::getStringWidthInt(name, title_) + 14);
        g.setFont(font(13.0f));
        g.setColour(colour::textDim);
        g.drawText(subtitle_, area.withTrimmedRight(416), Justification::centredLeft);
    }
    void resized() override {
        auto area = getLocalBounds().reduced(16, 15);
        power.setBounds(area.removeFromRight(30));
        area.removeFromRight(10);
        compare.setBounds(area.removeFromRight(34));
        area.removeFromRight(10);
        redo.setBounds(area.removeFromRight(28));
        area.removeFromRight(4);
        undo.setBounds(area.removeFromRight(28));
        area.removeFromRight(10);
        presets.setBounds(area.removeFromRight(206));
        area.removeFromRight(8);
        help.setBounds(area.removeFromRight(26));
    }

    // Le réglage « bypass » se lit à l'envers : allumé quand le plugin travaille.
    struct Power : public Button {
        Power(RekaProcessor& p, const char* id) : Button("power"), attachment(*p.apvts.getParameter(id), [this](float v) {
            setToggleState(v < 0.5f, dontSendNotification);
        }) {
            setTitle(utf8("Marche / arrêt"));
            setTooltip(utf8("Marche / arrêt : laisse passer le son d'origine"));
            onClick = [this] { attachment.setValueAsCompleteGesture(getToggleState() ? 1.0f : 0.0f); };
            attachment.sendInitialUpdate();
        }
        void paintButton(Graphics& g, bool over, bool) override {
            const auto* current = dynamic_cast<Look*>(&getLookAndFeel());
            const auto accent = current != nullptr ? current->accent : colour::blue;
            const bool on = getToggleState();
            drawBox(g, getLocalBounds().toFloat(), on ? accent : (over ? colour::buttonHover : colour::button), on ? accent : colour::border, 8.0f);
            const auto c = getLocalBounds().toFloat().getCentre();
            Path icon;
            icon.addCentredArc(c.x, c.y + 1.0f, 6.5f, 6.5f, 0.0f, 0.6f, MathConstants<float>::twoPi - 0.6f, true);
            icon.startNewSubPath(c.x, c.y - 7.5f);
            icon.lineTo(c.x, c.y - 0.5f);
            g.setColour(on ? colour::text : colour::textDim);
            g.strokePath(icon, PathStrokeType(2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        ParameterAttachment attachment;
    };

    // Flèche courbe, vers la gauche ou la droite.
    struct Arrow : public Button {
        explicit Arrow(bool back) : Button(back ? "Annuler" : "Refaire"), back_(back) {}
        void paintButton(Graphics& g, bool over, bool) override {
            drawBox(g, getLocalBounds().toFloat(), over && isEnabled() ? colour::buttonHover : colour::button, colour::border, 8.0f);
            g.setColour(isEnabled() ? colour::text : colour::textMuted.withAlpha(0.5f));
            const auto place = AffineTransform::scale(back_ ? 1.0f : -1.0f, 1.0f).translated(getLocalBounds().toFloat().getCentre());
            Path arc;
            arc.addCentredArc(0, 1.5f, 5.0f, 5.0f, 0.0f, -1.3f, 2.2f, true);
            g.strokePath(arc, PathStrokeType(1.8f), place);
            Path head;
            head.addTriangle(-8.5f, -0.5f, -1.8f, -0.5f, -5.2f, 4.2f);
            g.fillPath(head, place);
        }
        bool back_;
    };

    RekaProcessor& processor;
    StringArray mine;
    std::unique_ptr<AlertWindow> dialog;
    Arrow undo{true}, redo{false};
    String title_, subtitle_;
    Image logo_;
    ComboBox presets;
    TextButton compare, help{"?"};
    Power power;
};

RekaEditor::RekaEditor(RekaProcessor& p, const char* title, const char* subtitle, Colour accent, int width, int height)
    : AudioProcessorEditor(p), processor_(p), look(accent), width_(width), height_(height) {
    setLookAndFeel(&look);
    header_ = std::make_unique<Header>(p, title, subtitle);
    content.addAndMakeVisible(*header_);
    header_->setBounds(0, 0, width, headerHeight);
    content.setSize(width, height);
    addAndMakeVisible(content);
}

RekaEditor::~RekaEditor() {
    stopTimer();
    setLookAndFeel(nullptr);
}

void RekaEditor::start() {
    setResizable(true, true);
    setResizeLimits(width_ * 6 / 10, height_ * 6 / 10, width_ * 2, height_ * 2);
    getConstrainer()->setFixedAspectRatio(static_cast<double>(width_) / height_);
    // La taille choisie est gardée avec les réglages.
    const int saved = processor_.apvts.state.getProperty("largeur", width_);
    const int width = jlimit(width_ * 6 / 10, width_ * 2, saved);
    setSize(width, roundToInt(static_cast<double>(width) * height_ / width_));
    sendLookAndFeelChange(); // les éléments créés avant d'être placés prennent nos couleurs
    refresh();
    showPreset();
    startTimerHz(30);
}

void RekaEditor::resized() {
    content.setTransform(AffineTransform::scale(static_cast<float>(getWidth()) / static_cast<float>(width_)));
    processor_.apvts.state.setProperty("largeur", getWidth(), nullptr);
}

void RekaEditor::paint(Graphics& g) { g.fillAll(colour::window); }

void RekaEditor::showPreset() {
    const auto name = processor_.presetName();
    if (header_->presets.getText() == name || header_->presets.isPopupActive()) return;
    if (name.isEmpty()) header_->presets.setSelectedId(0, dontSendNotification);
    for (int i = 0; i < header_->presets.getNumItems(); ++i)
        if (header_->presets.getItemText(i) == name) header_->presets.setSelectedItemIndex(i, dontSendNotification);
}

void RekaEditor::timerCallback() {
    // Un geste complet s'annule d'un coup : on ne coupe pas pendant qu'un bouton de souris est enfoncé.
    const bool pressed = ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown();
    if (!pressed && (wasPressed_ || processor_.undo.getNumActionsInCurrentTransaction() > 0)) processor_.markUndo();
    wasPressed_ = pressed;
    header_->undo.setEnabled(processor_.undo.canUndo());
    header_->redo.setEnabled(processor_.undo.canRedo());
    showPreset();
    refresh();
}

} // namespace reka::ui
