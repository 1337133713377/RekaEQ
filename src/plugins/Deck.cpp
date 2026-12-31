#include "Deck.h"

namespace reka {

using namespace juce;

static Layout deckLayout() {
    Layout l;
    addFloat(l, "voice", "Niveau de la voix", -60, 12, 0, "dB", 1, -6);
    addChoice(l, "loop", "Répétition", {"Une fois", "Toute la liste", "Ce morceau"}, 1);
    addFloat(l, "crossfade", "Enchaînement", 0, 12, 4, "s");
    addFloat(l, "jingles", "Niveau des jingles", -40, 6, 0, "dB", 1, -6);
    addBool(l, "shuffle", "Aléatoire", false);
    addMusicParameters(l, 14);
    return l;
}

static std::vector<Preset> deckPresets() {
    const auto n = [](const char* text) { return String::fromUTF8(text); };
    return {
        {n("Gros son"), {}},
        {n("Basses énormes"), {{"bass", 90}, {"punch", 85}, {"clarity", 50}, {"density", 50}, {"target", -18}}},
        {n("Soirée"), {{"bass", 65}, {"punch", 55}, {"clarity", 60}, {"density", 65}, {"target", -16}, {"duck", 10}, {"release", 900}}},
        {n("Fond discret"), {{"target", -28}, {"duck", 14}, {"bass", 30}, {"punch", 30}, {"clarity", 25}}},
        {n("Animateur radio"), {{"target", -18}, {"duck", 20}, {"attack", 25}, {"hold", 700}, {"release", 1400}, {"carve", 60}}},
        {n("Karaoké : chant effacé"), {{"karaoke", 100}, {"target", -20}, {"duck_on", 0}, {"loop", 0}}},
    };
}

DeckProcessor::DeckProcessor() : RekaProcessor("REKA Deck", deckLayout(), deckPresets()) {
    player.loop = [this] { return static_cast<Player::Loop>(static_cast<int>(value("loop"))); };
    player.crossfade = [this] { return static_cast<double>(value("crossfade")); };
    player.evenVolume = [this] { return isOn("level_on"); };
    player.shuffle = [this] { return isOn("shuffle"); };
}

void DeckProcessor::prepareDsp(double sampleRate, int maxBlock) {
    chain_.prepare(sampleRate);
    limiter_.prepare(sampleRate);
    meter_.prepare(sampleRate);
    voiceDelay_.prepare(chain_.latency());
    voice_.prepare(sampleRate, 5.0f, 60.0f);
    voice_.reset();
    voiceGain_.prepare(sampleRate, 20.0f);
    voiceGain_.snap(dsp::toGain(value("voice")));
    music_.setSize(2, maxBlock);
    jingleMix_.setSize(2, maxBlock);
    jingle_.prepare(sampleRate, 5.0f, 60.0f);
    jingle_.reset();
    jingleGain_.prepare(sampleRate, 20.0f);
    jingleGain_.snap(dsp::toGain(value("jingles")));
    jingles.prepare(sampleRate);
    voiceDb_.assign(static_cast<size_t>(maxBlock), -120.0f);
    player.prepare(sampleRate, maxBlock);
}

void DeckProcessor::processDsp(float* left, float* right, int count) {
    // La voix vient de cette strip, d'un REKA Voice ailleurs, ou des deux.
    float loudest = -120.0f;
    jingleMix_.clear(0, count);
    float* jl = jingleMix_.getWritePointer(0);
    float* jr = jingleMix_.getWritePointer(1);
    jingles.render(jl, jr, count);
    const float jingleLevel = dsp::toGain(value("jingles"));
    for (int i = 0; i < count; ++i) {
        const float jg = jingleGain_.next(jingleLevel);
        jl[i] *= jg;
        jr[i] *= jg;
        const float db = dsp::toDb(voice_.next(std::max(std::abs(left[i]), std::abs(right[i]))));
        // Un jingle fait baisser la musique, comme la voix.
        voiceDb_[static_cast<size_t>(i)] = std::max(db, dsp::toDb(jingle_.next(std::max(std::abs(jl[i]), std::abs(jr[i])))));
        loudest = std::max(loudest, db);
    }
    const int channel = static_cast<int>(value("link"));
    const float linked = link_.read(channel);

    player.render(music_, count);
    float* ml = music_.getWritePointer(0);
    float* mr = music_.getWritePointer(1);
    const auto p = readMusicParameters(*this);
    chain_.process(ml, mr, count, p, linked, voiceDb_.data());
    const auto range = music_.getMagnitude(0, count);
    musicPeak.store(std::max(musicPeak.load(std::memory_order_relaxed), range), std::memory_order_relaxed);

    const float ceiling = dsp::toGain(p.ceilingDb), gain = dsp::toGain(value("voice"));
    for (int i = 0; i < count; ++i) {
        voiceDelay_.process(left[i], right[i], chain_.latency());
        const float g = voiceGain_.next(gain);
        left[i] = left[i] * g + ml[i] + jl[i];
        right[i] = right[i] * g + mr[i] + jr[i];
        limiter_.process(left[i], right[i], ceiling); // voix + musique ne saturent jamais Discord
    }

    const auto& m = chain_.meters();
    for (int i = 0; i < count; ++i) meter_.next(left[i], right[i], false, 0);
    duck.outputLoudness.store(meter_.loudness(), std::memory_order_relaxed);
    duck.voiceDb.store(std::max(loudest, linked), std::memory_order_relaxed);
    duck.linked.store(link_.isAlive(channel) || loudest > -80.0f, std::memory_order_relaxed);
    for (size_t b = 0; b < dsp::broadcastBands; ++b) duck.bands[b].store(m.bandsDb[b], std::memory_order_relaxed);
    duck.duckDb.store(m.duckDb, std::memory_order_relaxed);
    duck.levelDb.store(m.levelDb, std::memory_order_relaxed);
    duck.loudness.store(m.loudness, std::memory_order_relaxed);
}

void DeckProcessor::saveExtra(ValueTree& state) {
    state.removeChild(state.getChildWithName("LISTE"), nullptr);
    state.removeChild(state.getChildWithName("JINGLES"), nullptr);
    ValueTree pads("JINGLES");
    for (const auto& path : jingles.snapshot()) pads.appendChild(ValueTree("JINGLE", {{"chemin", path}}), nullptr);
    state.appendChild(pads, nullptr);
    int current = -1;
    ValueTree list("LISTE");
    for (const auto& path : player.snapshot(current)) list.appendChild(ValueTree("MORCEAU", {{"chemin", path}}), nullptr);
    list.setProperty("actuel", current, nullptr);
    state.appendChild(list, nullptr);
}

void DeckProcessor::loadExtra(const ValueTree& state) {
    StringArray pads;
    for (const auto& item : state.getChildWithName("JINGLES")) {
        const auto path = item["chemin"].toString();
        pads.add(File::isAbsolutePath(path) ? path : String());
    }
    jingles.restore(pads);
    StringArray files;
    const auto list = state.getChildWithName("LISTE");
    for (const auto& item : list)
        if (const auto path = item["chemin"].toString(); File::isAbsolutePath(path)) files.add(path);
    player.restore(files, list.getProperty("actuel", 0));
}

namespace {

String clock(double seconds) {
    const int s = std::max(0, static_cast<int>(seconds));
    return String(s / 60) + ":" + String(s % 60).paddedLeft('0', 2);
}

class IconButton : public Button {
public:
    enum Icon { Previous, Play, Next };
    IconButton(Icon icon, const char* title) : Button(ui::utf8(title)), icon_(icon) { setTitle(ui::utf8(title)); }
    bool active = false;
    void paintButton(Graphics& g, bool over, bool down) override {
        const auto area = getLocalBounds().toFloat().reduced(1.0f);
        const auto* look = dynamic_cast<ui::Look*>(&getLookAndFeel());
        const auto accent = look != nullptr ? look->accent : ui::colour::amber;
        g.setColour(icon_ == Play ? (down ? accent.darker(0.2f) : accent) : over ? ui::colour::buttonHover : ui::colour::button);
        g.fillEllipse(area);
        const auto c = area.getCentre();
        const float s = area.getWidth() * 0.18f;
        Path path;
        if (icon_ == Play && active) {
            path.addRoundedRectangle(c.x - s, c.y - s * 1.1f, s * 0.7f, s * 2.2f, 1.0f);
            path.addRoundedRectangle(c.x + s * 0.3f, c.y - s * 1.1f, s * 0.7f, s * 2.2f, 1.0f);
        } else {
            const float d = icon_ == Previous ? -1.0f : 1.0f, shift = icon_ == Play ? s * 0.2f : 0.0f;
            path.addTriangle(c.x - d * s + shift, c.y - s * 1.15f, c.x - d * s + shift, c.y + s * 1.15f, c.x + d * s + shift, c.y);
            if (icon_ != Play) path.addRectangle(c.x + d * s - 1.2f, c.y - s * 1.1f, 2.4f, s * 2.2f);
        }
        g.setColour(icon_ == Play ? ui::colour::deep : ui::colour::text);
        g.fillPath(path);
    }

private:
    Icon icon_;
};

// Un jingle : clic pour lancer ou arrêter, clic droit pour choisir le fichier, ou glisser un fichier dessus.
class PadButton : public Component, public FileDragAndDropTarget, public SettableTooltipClient {
public:
    PadButton(Jingles& jingles, int index) : jingles_(jingles), index_(index) {
        setTitle("Jingle " + String(index + 1));
        setTooltip(ui::utf8("Clic : lancer ou arrêter. Clic droit : choisir ou retirer. Tu peux aussi glisser un fichier dessus."));
    }
    bool isInterestedInFileDrag(const StringArray&) override { return true; }
    void fileDragEnter(const StringArray&, int, int) override { over_ = true, repaint(); }
    void fileDragExit(const StringArray&) override { over_ = false, repaint(); }
    void filesDropped(const StringArray& files, int, int) override {
        over_ = false;
        jingles_.load(index_, File(files[0]));
        repaint();
    }
    void mouseEnter(const MouseEvent&) override { repaint(); }
    void mouseExit(const MouseEvent&) override { repaint(); }
    void mouseDown(const MouseEvent& e) override {
        const bool empty = jingles_.file(index_).isEmpty();
        if (!e.mods.isPopupMenu() && !empty) {
            jingles_.trigger(index_);
            return;
        }
        if (empty) {
            choose();
            return;
        }
        PopupMenu menu;
        menu.setLookAndFeel(&getLookAndFeel());
        menu.addItem(1, "Changer le son...");
        menu.addItem(2, "Retirer");
        menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this), [safe = SafePointer<PadButton>(this)](int choice) {
            if (safe == nullptr) return;
            if (choice == 1) safe->choose();
            if (choice == 2) safe->jingles_.clear(safe->index_);
            safe->repaint();
        });
    }
    void refresh() {
        const float now = jingles_.progress(index_);
        const auto name = jingles_.file(index_);
        if (now != progress_ || name != name_) {
            progress_ = now;
            name_ = name;
            repaint();
        }
    }
    void paint(Graphics& g) override {
        const auto area = getLocalBounds().toFloat().reduced(1.0f);
        const bool empty = name_.isEmpty();
        g.setColour(isMouseOver() ? ui::colour::buttonHover : ui::colour::button);
        g.fillRoundedRectangle(area, 9.0f);
        if (progress_ > 0.0f) {
            const Graphics::ScopedSaveState save(g);
            g.reduceClipRegion(area.withWidth(area.getWidth() * progress_).toNearestInt());
            g.setColour(ui::colour::amber.withAlpha(0.55f));
            g.fillRoundedRectangle(area, 9.0f);
        }
        g.setColour(over_ || progress_ > 0.0f ? ui::colour::amber : ui::colour::border);
        g.drawRoundedRectangle(area, 9.0f, over_ ? 2.0f : 1.0f);
        g.setFont(ui::font(13.0f));
        g.setColour(empty ? ui::colour::textMuted : ui::colour::text);
        g.drawFittedText(empty ? "+ Jingle" : File(name_).getFileNameWithoutExtension(), getLocalBounds().reduced(8, 4), Justification::centred, 2, 0.85f);
    }

private:
    void choose() {
        chooser_ = std::make_unique<FileChooser>("Choisir un jingle", File::getSpecialLocation(File::userMusicDirectory), "*.wav;*.mp3;*.ogg;*.flac;*.aif;*.aiff;*.opus;*.m4a;*.wma");
        chooser_->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [safe = SafePointer<PadButton>(this)](const FileChooser& chooser) {
            if (safe != nullptr && chooser.getResult() != File()) safe->jingles_.load(safe->index_, chooser.getResult());
        });
    }
    Jingles& jingles_;
    int index_;
    float progress_ = 0;
    String name_;
    bool over_ = false;
    std::unique_ptr<FileChooser> chooser_;
};

class DeckEditor : public ui::RekaEditor, public FileDragAndDropTarget, private ListBoxModel {
public:
    explicit DeckEditor(DeckProcessor& p)
        : RekaEditor(p, "REKA Deck", "tes musiques, directement dans le micro", ui::colour::amber, 1000, 790), deck_(p), graph_(p), loop_(p, "loop") {
        for (Component* c : std::initializer_list<Component*>{&list_, &previous_, &play_, &next_, &seek_, &add_, &remove_, &loop_, &shuffle_, &graph_, &enhance_, &padsPanel_, &duckPanel_, &music_, &voice_})
            content.addAndMakeVisible(*c);
        list_.setModel(this);
        list_.setRowHeight(30);
        list_.setColour(ListBox::backgroundColourId, Colours::transparentBlack);
        list_.setMultipleSelectionEnabled(true);

        previous_.onClick = [this] { deck_.player.next(-1); };
        next_.onClick = [this] { deck_.player.next(1); };
        play_.onClick = [this] { deck_.player.setPlaying(!deck_.player.isPlaying()); };
        seek_.setRange(0, 1);
        seek_.setTitle("Position");
        seek_.onDragStart = [this] { seeking_ = true; };
        seek_.onDragEnd = [this] {
            seeking_ = false;
            deck_.player.seek(seek_.getValue() * deck_.player.length());
        };
        add_.onClick = [this] { choose(); };
        remove_.onClick = [this] { deleteKeyPressed(0); };
        remove_.setTooltip(ui::utf8("Retire les morceaux sélectionnés de la liste, ou tous si rien n'est sélectionné. Les fichiers restent sur ton PC."));
        shuffle_.setClickingTogglesState(true);
        shuffleAttachment_ = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment>(p.apvts, "shuffle", shuffle_);

        bands_ = setUpEnhancer(enhance_, p);
        duckPanel_.setToggle(p, "duck_on");
        duckPanel_.addKnob(p, "duck", "Baisse");
        duckPanel_.addKnob(p, "threshold", "Seuil");
        duckPanel_.addKnob(p, "carve", "Place voix");
        duckPanel_.addKnob(p, "hold", "Maintien");
        duckPanel_.addKnob(p, "release", "Retour");
        duckPanel_.setFooter(std::unique_ptr<Component>(link_ = new ui::LinkBox(p)));
        link_->setTooltip(ui::utf8("Deck sur le micro : rien à régler. Sur une autre strip : le même lien que REKA Voice."));
        music_.setToggle(p, "level_on");
        music_.addKnob(p, "target", "Volume visé");
        music_.addKnob(p, "output", "Niveau");
        music_.addKnob(p, "crossfade", "Enchaîner");
        voice_.addKnob(p, "voice", "Voix");
        voice_.addKnob(p, "jingles", "Jingles");
        voice_.addKnob(p, "ceiling", "Plafond");
        voice_.setSide(std::unique_ptr<Component>(meter_ = new ui::LevelMeter), 34);

        auto area = body();
        auto bottom = area.removeFromBottom(190);
        area.removeFromBottom(10);
        auto middle = area.removeFromBottom(180);
        enhance_.setBounds(middle.removeFromLeft(560));
        middle.removeFromLeft(10);
        padsPanel_.setBounds(middle);
        auto grid = middle.reduced(12, 0).withTrimmedTop(38).withTrimmedBottom(12);
        for (int i = 0; i < Jingles::count; ++i) {
            auto* pad = pads_.add(new PadButton(p.jingles, i));
            content.addAndMakeVisible(pad);
            pad->setBounds(grid.getX() + (i % 3) * grid.getWidth() / 3, grid.getY() + (i / 3) * grid.getHeight() / 2, grid.getWidth() / 3 - 6, grid.getHeight() / 2 - 6);
        }
        area.removeFromBottom(10);
        duckPanel_.setBounds(bottom.removeFromLeft(400));
        bottom.removeFromLeft(10);
        music_.setBounds(bottom.removeFromLeft(262));
        bottom.removeFromLeft(10);
        voice_.setBounds(bottom);

        auto right = area.removeFromRight(436);
        area.removeFromRight(10);
        listArea_ = area;
        auto buttons = area.reduced(10).removeFromBottom(28);
        add_.setBounds(buttons.removeFromLeft(100));
        buttons.removeFromLeft(8);
        remove_.setBounds(buttons.removeFromLeft(80));
        shuffle_.setBounds(buttons.removeFromRight(90));
        buttons.removeFromRight(8);
        loop_.setBounds(buttons.removeFromRight(150));
        list_.setBounds(area.reduced(6).withTrimmedBottom(38));

        nowArea_ = right.removeFromTop(150);
        right.removeFromTop(10);
        graph_.setBounds(right);
        auto now = nowArea_.reduced(16, 12);
        auto controls = now.removeFromBottom(46);
        play_.setBounds(controls.withSizeKeepingCentre(46, 46));
        previous_.setBounds(controls.withSizeKeepingCentre(36, 36).translated(-54, 0));
        next_.setBounds(controls.withSizeKeepingCentre(36, 36).translated(54, 0));
        seek_.setBounds(now.removeFromBottom(26).reduced(44, 0));
        backdrop_.owner = this;
        content.addAndMakeVisible(backdrop_);
        backdrop_.setBounds(body());
        backdrop_.toBack();
        start();
    }

    bool isInterestedInFileDrag(const StringArray&) override { return true; }
    void fileDragEnter(const StringArray&, int, int) override { setDropping(true); }
    void fileDragExit(const StringArray&) override { setDropping(false); }
    void filesDropped(const StringArray& files, int, int) override {
        setDropping(false);
        deck_.player.add(files);
    }

private:
    // Fonds dessinés derrière la liste et le morceau en cours.
    struct Backdrop : public Component {
        Backdrop() { setInterceptsMouseClicks(false, false); }
        void paint(Graphics& g) override { owner->paintBackdrop(g); }
        DeckEditor* owner = nullptr;
    };

    void paintBackdrop(Graphics& g) {
        g.setOrigin(-backdrop_.getPosition());
        for (const auto& area : {listArea_, nowArea_}) {
            g.setColour(ui::colour::panel);
            g.fillRoundedRectangle(area.toFloat(), 12.0f);
            g.setColour(dropping_ && area == listArea_ ? look.accent : ui::colour::border);
            g.drawRoundedRectangle(area.toFloat().reduced(0.5f), 12.0f, dropping_ && area == listArea_ ? 2.0f : 1.0f);
        }
        if (deck_.player.files().isEmpty()) {
            g.setColour(ui::colour::textDim);
            g.setFont(ui::font(15.0f));
            g.drawFittedText(ui::utf8("Glisse ici des musiques ou un dossier"), listArea_.withTrimmedBottom(40), Justification::centred, 2);
        }
        auto now = nowArea_.reduced(16, 12);
        g.setColour(ui::colour::text);
        g.setFont(ui::font(17.0f, true));
        g.drawFittedText(title_, now.removeFromTop(26), Justification::centred, 1, 0.8f);
        now.removeFromBottom(46);
        const auto line = now.removeFromBottom(26);
        g.setFont(ui::font(12.0f));
        g.setColour(ui::colour::textDim);
        g.drawText(clock(deck_.player.position()), line.withWidth(40), Justification::centredLeft);
        g.drawText(clock(deck_.player.length()), line.withLeft(line.getRight() - 40), Justification::centredRight);
    }

    void setDropping(bool on) {
        dropping_ = on;
        backdrop_.repaint();
    }

    void choose() {
        chooser_ = std::make_unique<FileChooser>("Ajouter des musiques", File::getSpecialLocation(File::userMusicDirectory), deck_.player.wildcard());
        chooser_->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                              [safe = SafePointer<DeckEditor>(this)](const FileChooser& chooser) {
                                  if (safe == nullptr) return;
                                  StringArray paths;
                                  for (const auto& file : chooser.getResults()) paths.add(file.getFullPathName());
                                  safe->deck_.player.add(paths);
                              });
    }

    int getNumRows() override { return deck_.player.files().size(); }
    void paintListBoxItem(int row, Graphics& g, int width, int height, bool selected) override {
        if (!isPositiveAndBelow(row, getNumRows())) return;
        const bool current = row == deck_.player.current();
        if (selected || current) {
            g.setColour(current ? look.accent.withAlpha(0.18f) : ui::colour::button);
            g.fillRoundedRectangle(Rectangle<int>(width, height).toFloat().reduced(2.0f, 1.0f), 7.0f);
        }
        g.setFont(ui::font(13.0f));
        g.setColour(ui::colour::textMuted);
        g.drawText(String(row + 1), 6, 0, 26, height, Justification::centredRight);
        g.setColour(current ? look.accent : ui::colour::text);
        g.drawText(File(deck_.player.files()[row]).getFileNameWithoutExtension(), 42, 0, width - 50, height, Justification::centredLeft);
    }
    void listBoxItemDoubleClicked(int row, const MouseEvent&) override { deck_.player.play(row); }
    void returnKeyPressed(int row) override { deck_.player.play(row); }
    void deleteKeyPressed(int) override {
        const auto rows = list_.getSelectedRows();
        if (rows.isEmpty()) deck_.player.clear();
        for (int i = rows.size(); --i >= 0;) deck_.player.remove(rows[i]);
        list_.deselectAllRows();
    }

    void refresh() override {
        auto& player = deck_.player;
        const float left = take(deck_.outputPeak[0]), right = take(deck_.outputPeak[1]);
        meter_->push(left, right);
        graph_.push(deck_.duck, take(deck_.musicPeak));
        voice_.setNote(ui::lufs(deck_.duck.outputLoudness.load()));
        for (auto* pad : pads_) pad->refresh();
        bands_->push(deck_.duck.bands);
        link_->setAlive(deck_.duck.linked.load());
        if (!seeking_) seek_.setValue(player.length() > 0 ? player.position() / player.length() : 0.0, dontSendNotification);
        if (play_.active != player.isPlaying()) {
            play_.active = player.isPlaying();
            play_.repaint();
        }
        remove_.setButtonText(list_.getNumSelectedRows() > 0 ? "Retirer" : "Vider");
        const auto title = player.current() >= 0 ? File(player.files()[player.current()]).getFileNameWithoutExtension() : ui::utf8("Aucune musique");
        const int second = static_cast<int>(player.position());
        if (title != title_ || second != second_ || shownFiles_ != player.files()) {
            if (shownFiles_ != player.files() || title != title_) {
                shownFiles_ = player.files();
                list_.updateContent();
                list_.repaint();
            }
            title_ = title;
            second_ = second;
            backdrop_.repaint();
        }
    }

    DeckProcessor& deck_;
    Backdrop backdrop_;
    ListBox list_;
    IconButton previous_{IconButton::Previous, "Précédent"}, play_{IconButton::Play, "Lecture / pause"}, next_{IconButton::Next, "Suivant"};
    Slider seek_{Slider::LinearHorizontal, Slider::NoTextBox};
    TextButton add_{"Ajouter..."}, remove_{"Retirer"}, shuffle_{ui::utf8("Aléatoire")};
    DuckGraph graph_;
    ui::Choice loop_;
    ui::Panel padsPanel_{"Jingles"};
    OwnedArray<PadButton> pads_;
    ui::Panel enhance_{"Son XXL"}, duckPanel_{"Baisse sous la voix"}, music_{"Musique"}, voice_{"Voix et sortie"};
    ui::BandBars* bands_ = nullptr;
    ui::LinkBox* link_ = nullptr;
    ui::LevelMeter* meter_ = nullptr;
    std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> shuffleAttachment_;
    std::unique_ptr<FileChooser> chooser_;
    Rectangle<int> listArea_, nowArea_;
    StringArray shownFiles_;
    String title_;
    int second_ = -1;
    bool seeking_ = false, dropping_ = false;
};

} // namespace

AudioProcessorEditor* DeckProcessor::createEditor() { return new DeckEditor(*this); }

} // namespace reka
