#include "PluginUi.h"
#include "RoomData.h"

namespace fc
{
using namespace theme;

namespace
{
juce::Colour kindColour (BuiltinFx::Kind k)
{
    static const int idx[BuiltinFx::numKinds] = { 4, 1, 3, 5, 6, 2, 0, 7, 6, 1, 3, 4, 2, 6, 0 };   // dalla palette delle tracce
    return trackPalette[idx[k]];
}

/** Tasto di un ambiente del Riverbero: la foto con il nome in basso. */
class RoomTile : public juce::TextButton
{
public:
    RoomTile (const juce::String& name, int index, juce::Colour accent) : juce::TextButton (name), colour (accent)
    {
        int size = 0;
        if (const auto* data = RoomData::getNamedResource (("room_" + juce::String (index).paddedLeft ('0', 2) + "_jpg").toRawUTF8(), size))
            photo = juce::ImageFileFormat::loadFrom (data, (size_t) size);
        setClickingTogglesState (false);
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        juce::Path clip;
        clip.addRoundedRectangle (r, 5.0f);
        g.saveState();
        g.reduceClipRegion (clip);
        if (photo.isValid()) g.drawImage (photo, r, juce::RectanglePlacement::fillDestination | juce::RectanglePlacement::centred);
        else g.fillAll (juce::Colours::darkgrey);
        const bool on = getToggleState();
        if (! on) { g.setColour (juce::Colours::black.withAlpha (over ? 0.05f : 0.25f)); g.fillRect (r); }   // le altre si abbassano un poco
        const auto band = r.removeFromBottom (18.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, 0.0f, band.getY() - 10.0f, juce::Colours::black.withAlpha (0.8f), 0.0f, band.getBottom(), false));
        g.fillRect (band.withTop (band.getY() - 10.0f));
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (11.5f, on ? juce::Font::bold : juce::Font::plain));
        g.drawFittedText (getButtonText(), band.toNearestInt().reduced (3, 0), juce::Justification::centred, 1, 0.7f);
        g.restoreState();
        g.setColour (on ? colour.brighter (0.3f) : juce::Colours::white.withAlpha (down ? 0.6f : 0.15f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 5.0f, on ? 2.5f : 1.0f);
    }

private:
    juce::Image photo;
    juce::Colour colour;
};
} // namespace

//==============================================================================
BuiltinEditor::BuiltinEditor (BuiltinFx& f, std::atomic<bool>& byp, std::function<void()> onBypass)
    : juce::AudioProcessorEditor (f), fx (f), bypass (byp), bypassChanged (std::move (onBypass))
{
    constexpr int cellW = 84, sliderH = 90, nameH = 16, pad = 12, titleH = 24, gap = 10, margin = 14, headerH = 60;
    const bool wide = fx.getKind() == BuiltinFx::Multiband;
    const int maxRowW = wide ? 970 : fx.getKind() == BuiltinFx::Compressor ? 640 : 520;

    bypassButton.setClickingTogglesState (true);
    bypassButton.setToggleState (bypass.load(), juce::dontSendNotification);
    bypassButton.setColour (juce::TextButton::buttonOnColourId, soloCol.darker (0.35f));
    bypassButton.setTooltip (TRANS ("Esclude l'effetto senza rimuoverlo dalla catena"));
    bypassButton.onClick = [this]
    {
        bypass = bypassButton.getToggleState();
        if (bypassChanged) bypassChanged();
        repaint();
    };
    addAndMakeVisible (bypassButton);

    graph = std::make_unique<FxGraph> (fx, kindColour (fx.getKind()));
    addAndMakeVisible (*graph);

    // righe di pannelli, poi ognuna allargata alla larghezza dello schermo
    const int h = titleH + nameH + sliderH + pad + 6;
    auto widthOf = [&] (const BuiltinFx::Group& g) { return pad * 2 + (int) g.knobs.size() * cellW + (g.meter >= 0 ? 30 : 0); };
    std::vector<std::vector<BuiltinFx::Group>> rows (1);
    int x = 0, widest = 0;
    for (auto& g : BuiltinFx::layout (fx.getKind()))
    {
        if (x > 0 && (g.newRow || x + gap + widthOf (g) > maxRowW)) { rows.emplace_back(); x = 0; }
        x += (x > 0 ? gap : 0) + widthOf (g);
        widest = juce::jmax (widest, x);
        rows.back().push_back (g);
    }
    const int inner = juce::jmax (widest, 640);
    graph->setBounds (margin, headerH + margin, inner, graph->preferredHeight());

    int y = graph->getBottom() + gap;

    if (fx.noiseReducer() != nullptr)   // impara il rumore: tasto e stato
    {
        learnButton = std::make_unique<juce::TextButton> (TRANS ("IMPARA IL RUMORE"));
        learnButton->setColour (juce::TextButton::buttonOnColourId, soloCol.darker (0.35f));
        learnButton->setBounds (margin, y, 200, 34);
        learnButton->onClick = [this]
        {
            auto& nr = *fx.noiseReducer();
            if (nr.isLearning()) { nr.stopLearn(); if (bypassChanged) bypassChanged(); }   // il profilo nuovo va salvato col progetto
            else nr.startLearn();
            updateLearn();
        };
        addAndMakeVisible (*learnButton);
        learnStatus.setBounds (margin + 212, y, inner - 212, 34);
        learnStatus.setColour (juce::Label::textColourId, text);
        learnStatus.setFont (font (12.0f));
        learnStatus.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (learnStatus);
        updateLearn();
        y += 34 + gap;
    }

    if (fx.getKind() == BuiltinFx::CloneReverb)
    {
        copiedButton.setButtonText (TRANS ("USA L'ULTIMO COPIATO"));
        copiedButton.setBounds (margin, y, 220, 34);
        copiedButton.onClick = [this]
        {
            fx.useCopiedReverb();
            if (bypassChanged) bypassChanged();   // va salvato col progetto
            graph->repaint();
        };
        addAndMakeVisible (copiedButton);
        y += 34 + gap;
    }

    // tasti delle impostazioni pronte, in una o due righe
    const auto presets = BuiltinFx::presets (fx.getKind());
    const bool rooms = fx.getKind() == BuiltinFx::Reverb;   // gli ambienti hanno la foto
    const int perRow = rooms ? 7 : presets.size() <= 4 ? juce::jmax (1, (int) presets.size()) : presets.size() == 6 ? 3 : presets.size() == 12 ? 6 : 5;
    const int presetH = rooms ? 62 : 28;
    constexpr int presetGap = 6;
    const int presetW = (inner - presetGap * (perRow - 1)) / perRow;
    for (int i = 0; i < (int) presets.size(); ++i)
    {
        auto* b = presetButtons.add (rooms ? new RoomTile (presets[(size_t) i].name, i, kindColour (fx.getKind())) : new juce::TextButton (presets[(size_t) i].name));
        b->setColour (juce::TextButton::buttonOnColourId, kindColour (fx.getKind()).darker (0.35f));
        b->setBounds (margin + (i % perRow) * (presetW + presetGap), y + (i / perRow) * (presetH + presetGap), presetW, presetH);
        b->onClick = [this, values = presets[(size_t) i].values]
        {
            for (auto& v : values)
                if (auto* p = fx.param (v.first))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (v.second));
                    p->endChangeGesture();
                }
        };
        addAndMakeVisible (b);
    }
    if (! presets.empty()) y += (((int) presets.size() + perRow - 1) / perRow) * (presetH + presetGap) + gap - presetGap;
    for (auto& row : rows)
    {
        int used = gap * ((int) row.size() - 1);
        for (auto& g : row) used += widthOf (g);
        const int extra = (inner - used) / (int) row.size();
        x = margin;
        for (auto& g : row)
        {
            auto p = std::make_unique<Panel>();
            p->group = g;
            const int meterW = g.meter >= 0 ? 30 : 0;
            const int w = widthOf (g) + extra;
            p->bounds = { x, y, w, h };
            if (g.meter >= 0) p->meterBounds = { x + w - pad - 18, y + titleH + nameH + 4, 18, sliderH - 16 };
            x += w + gap;

        int cx = p->bounds.getX() + (p->bounds.getWidth() - meterW - (int) g.knobs.size() * cellW) / 2;
        for (auto& k : g.knobs)
        {
            auto* param = fx.param (k.id);
            if (param == nullptr) continue;
            auto c = std::make_unique<Control>();
            c->name.setText (k.label, juce::dontSendNotification);
            c->name.setJustificationType (juce::Justification::centred);
            c->name.setFont (font (11.0f, true));
            c->name.setColour (juce::Label::textColourId, dim);
            c->name.setBounds (cx, p->bounds.getY() + titleH, cellW, nameH);
            addAndMakeVisible (c->name);

            if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
            {
                c->toggle = std::make_unique<juce::TextButton> ("OFF");
                c->toggle->setClickingTogglesState (true);
                c->toggle->setColour (juce::TextButton::buttonOnColourId, blue);
                c->toggle->setBounds (cx + 8, p->bounds.getY() + titleH + nameH + 24, cellW - 16, 30);
                c->buttonAttach = std::make_unique<juce::ButtonParameterAttachment> (*param, *c->toggle);
                auto* tb = c->toggle.get();
                tb->onStateChange = [tb] { tb->setButtonText (tb->getToggleState() ? TRANS ("ON") : TRANS ("OFF")); };
                tb->onStateChange();
                addAndMakeVisible (*c->toggle);
            }
            else
            {
                auto s = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
                s->setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
                s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, cellW - 8, 18);
                s->setColour (juce::Slider::textBoxTextColourId, text);
                s->setColour (juce::Slider::textBoxBackgroundColourId, bg);
                s->setColour (juce::Slider::textBoxOutlineColourId, border);
                s->setMouseDragSensitivity (180);
                s->setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
                s->setTooltip (TRANS ("Trascina per regolare, doppio clic per il valore iniziale, rotellina per i passi fini"));
                const auto range = param->getNormalisableRange();
                if (range.start < 0.0f && range.end > 0.0f) s->getProperties().set ("centered", true);   // arco dal centro: guadagni e uscite
                s->getProperties().set ("ticks", 9);
                s->getProperties().set ("majorEvery", 4);
                s->getProperties().set ("accent", (juce::int64) kindColour (fx.getKind()).getARGB());
                s->setBounds (cx, p->bounds.getY() + titleH + nameH, cellW, sliderH);
                c->sliderAttach = std::make_unique<juce::SliderParameterAttachment> (*param, *s);
                s->textFromValueFunction = [param] (double v) { return param->getText (param->convertTo0to1 ((float) v), 0) + param->getLabel(); };   // valore con unita'
                s->valueFromTextFunction = [] (const juce::String& t) { return (double) t.retainCharacters ("0123456789.-").getFloatValue(); };
                s->updateText();
                c->slider = std::move (s);
                addAndMakeVisible (*c->slider);
            }
            cx += cellW;
            p->controls.push_back (std::move (c));
        }
        panels.push_back (std::move (p));
        }
        y += h + gap;
    }

    const int width = inner + margin * 2;
    headerArea = { 0, 0, width, headerH };
    setSize (width, y - gap + margin);
    setResizable (false, false);
    startTimerHz (30);
}

BuiltinEditor::~BuiltinEditor() { stopTimer(); }

void BuiltinEditor::resized()
{
    bypassButton.setBounds (getWidth() - 14 - 92, (headerArea.getHeight() - 28) / 2, 92, 28);
}

void BuiltinEditor::timerCallback()
{
    for (auto& p : panels)
        if (p->group.meter >= 0)
        {
            const float v = fx.meterDb (p->group.meter);
            auto& shown = shownMeter[(size_t) p->group.meter];
            const float next = v > shown ? v : juce::jmax (v, shown - 0.9f);   // sale subito, scende piano
            if (std::abs (next - shown) > 0.05f) { shown = next; repaint (p->meterBounds.expanded (6, 16)); }
        }
    const auto presets = BuiltinFx::presets (fx.getKind());   // acceso il preset che coincide con i valori
    for (int i = 0; i < presetButtons.size(); ++i)
    {
        bool same = true;
        for (auto& v : presets[(size_t) i].values)
            if (auto* p = fx.param (v.first)) same = same && std::abs (p->convertFrom0to1 (p->getValue()) - v.second) < 0.05f;
        presetButtons[i]->setToggleState (same, juce::dontSendNotification);
    }
    if (learnButton != nullptr) updateLearn();
    fx.refreshReverb();   // durata e pre-ritardo cambiati con le manopole
    graph->refresh();
}

void BuiltinEditor::updateLearn()
{
    const auto& nr = *fx.noiseReducer();
    const bool on = nr.isLearning();
    const auto secs = juce::String (nr.learnedSeconds(), 1) + " s";
    learnButton->setToggleState (on, juce::dontSendNotification);
    learnButton->setButtonText (on ? TRANS ("FERMA") : TRANS ("IMPARA IL RUMORE"));
    learnStatus.setText (on ? TRANS ("Sto ascoltando il rumore: ") + secs
                         : nr.learnedSeconds() > 0.0 ? TRANS ("Rumore imparato da ") + secs
                         : TRANS ("Premi il tasto mentre suona un tratto senza voce, poi premilo di nuovo."), juce::dontSendNotification);
}

void BuiltinEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (panel.brighter (0.06f), 0.0f, 0.0f, panel.darker (0.25f), 0.0f, (float) getHeight(), false));
    g.fillAll();

    // intestazione
    g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, 0.0f, panelTop, 0.0f, (float) headerArea.getHeight(), false));
    g.fillRect (headerArea);
    g.setColour (border);
    g.drawHorizontalLine (headerArea.getBottom() - 1, 0.0f, (float) getWidth());
    const auto colour = kindColour (fx.getKind());
    auto badge = juce::Rectangle<float> (14.0f, (float) (headerArea.getHeight() - 36) * 0.5f, 36.0f, 36.0f);
    g.setColour (colour.withAlpha (0.9f));
    g.fillRoundedRectangle (badge, 9.0f);
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.setFont (font (14.0f, true));
    g.drawText (BuiltinFx::kindBadge (fx.getKind()), badge.toNearestInt(), juce::Justification::centred);
    g.setColour (text);
    g.setFont (font (17.0f, true));
    g.drawText (BuiltinFx::kindName (fx.getKind()), 62, 10, getWidth() - 62 - 120, 22, juce::Justification::centredLeft, true);
    g.setColour (dim);
    g.setFont (font (11.5f));
    g.drawText (BuiltinFx::kindHelp (fx.getKind()), 62, 32, getWidth() - 62 - 120, 18, juce::Justification::centredLeft, true);

    for (auto& p : panels)
    {
        auto b = p->bounds.toFloat();
        juce::Path shape;
        shape.addRoundedRectangle (b, 8.0f);
        juce::DropShadow (juce::Colours::black.withAlpha (0.45f), 9, { 0, 4 }).drawForPath (g, shape);   // pannello in rilievo
        g.setGradientFill (juce::ColourGradient (panelHi, 0.0f, b.getY(), panelTop.darker (0.15f), 0.0f, b.getBottom(), false));
        g.fillPath (shape);
        g.setColour (border);
        g.drawRoundedRectangle (b.reduced (0.5f), 8.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.drawLine (b.getX() + 8.0f, b.getY() + 1.5f, b.getRight() - 8.0f, b.getY() + 1.5f, 1.0f);
        g.setColour (colour.withAlpha (0.85f));
        g.fillRoundedRectangle (b.getX() + 12.0f, b.getY() + 10.0f, 3.0f, 11.0f, 1.5f);
        drawCaption (g, p->group.title, { p->bounds.getX() + 20, p->bounds.getY() + 6, p->bounds.getWidth() - 30, 18 });

        if (p->group.meter >= 0)
        {
            const float v = shownMeter[(size_t) p->group.meter];
            auto m = p->meterBounds.toFloat();
            g.setColour (bg);
            g.fillRoundedRectangle (m, 3.0f);
            const float full = fx.getKind() == BuiltinFx::Gate ? 40.0f : 18.0f;   // fondo scala della riduzione (dB)
            const float fill = juce::jlimit (0.0f, 1.0f, v / full);
            if (fill > 0.0f)
            {
                g.setGradientFill (juce::ColourGradient (accent, 0.0f, m.getY(), yellow, 0.0f, m.getBottom(), false));
                g.fillRoundedRectangle (m.withHeight (m.getHeight() * fill), 3.0f);
            }
            g.setColour (border);
            g.drawRoundedRectangle (m.reduced (0.5f), 3.0f, 1.0f);
            g.setColour (dim.withAlpha (0.7f));
            for (int db = 6; db < 18; db += 6)
                g.drawHorizontalLine ((int) (m.getY() + m.getHeight() * (float) db / 18.0f * (18.0f / full)), m.getX() - 3.0f, m.getX());
            g.setColour (v > 0.1f ? yellow : dim);
            g.setFont (mono (9.0f));
            g.drawText (juce::String (v, 1), p->meterBounds.getX() - 10, p->meterBounds.getBottom() + 2, p->meterBounds.getWidth() + 20, 12, juce::Justification::centred);
            g.setColour (dim);
            g.setFont (font (8.5f, true));
            g.drawText (TRANS ("GR dB"), p->meterBounds.getX() - 10, p->meterBounds.getY() - 12, p->meterBounds.getWidth() + 20, 11, juce::Justification::centred);
        }
    }
}

void BuiltinEditor::paintOverChildren (juce::Graphics& g)
{
    if (! bypass.load()) return;
    g.setColour (bg.withAlpha (0.55f));
    g.fillRect (getLocalBounds().withTrimmedTop (headerArea.getHeight()));
    auto pill = getLocalBounds().withTrimmedTop (headerArea.getHeight()).toFloat().withSizeKeepingCentre (170.0f, 30.0f);
    g.setColour (panel);
    g.fillRoundedRectangle (pill, 15.0f);
    g.setColour (yellow);
    g.drawRoundedRectangle (pill.reduced (0.5f), 15.0f, 1.0f);
    g.setFont (font (12.0f, true));
    g.drawText (TRANS ("EFFETTO ESCLUSO"), pill.toNearestInt(), juce::Justification::centred);
}

//==============================================================================
PluginBrowser::PluginBrowser (juce::Array<juce::File> vst3Files, Callbacks callbacks, PreviewSource preview, juce::AudioDeviceManager* dm)
    : cb (std::move (callbacks)), source (std::move (preview)), devices (dm)
{
    for (int k = 0; k < BuiltinFx::numKinds; ++k)
    {
        const auto kind = (BuiltinFx::Kind) k;
        Entry e;
        e.builtin = true;
        e.kind = kind;
        e.title = BuiltinFx::kindName (kind);
        e.desc = BuiltinFx::kindHelp (kind);
        e.tag = BuiltinFx::kindCategory (kind);
        e.badge = BuiltinFx::kindBadge (kind);
        e.colour = kindColour (kind);
        all.push_back (e);
    }
    for (auto& f : vst3Files)
    {
        Entry e;
        e.file = f;
        e.title = f.getFileNameWithoutExtension();
        e.desc = f.getParentDirectory().getFullPathName();
        e.tag = "VST3";
        e.badge = "V3";
        e.colour = juce::Colour (0xff5b6472);
        all.push_back (e);
    }

    search.setTextToShowWhenEmpty (TRANS ("Cerca per nome o categoria (es. riverbero, dinamica, EQ)"), dim);
    search.setFont (font (14.0f));
    search.onTextChange = [this] { applyFilter(); };
    search.onReturnKey = [this] { choose (list.getSelectedRow()); };
    search.onEscapeKey = [this] { closeDialog(); };
    search.onKey = [this] (const juce::KeyPress& k)
    {
        const int dir = k == juce::KeyPress::downKey ? 1 : k == juce::KeyPress::upKey ? -1 : 0;
        if (dir == 0) return false;
        const int next = juce::jlimit (0, juce::jmax (0, (int) shown.size() - 1), list.getSelectedRow() + dir);
        list.selectRow (next);
        return true;
    };
    addAndMakeVisible (search);

    for (int i = 0; i < 3; ++i)
    {
        tabs[i].setClickingTogglesState (true);
        tabs[i].setRadioGroupId (7);
        tabs[i].setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
        tabs[i].onClick = [this, i] { tab = i; applyFilter(); };
        addAndMakeVisible (tabs[i]);
    }
    tabs[0].setToggleState (true, juce::dontSendNotification);

    list.setRowHeight (56);
    list.setColour (juce::ListBox::backgroundColourId, bg);
    list.setColour (juce::ListBox::outlineColourId, border);
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    addButton.onClick = [this] { choose (list.getSelectedRow()); };
    cancelButton.onClick = [this] { closeDialog(); };
    browseButton.setTooltip (TRANS ("Scegli un file .vst3 da una cartella qualsiasi"));
    browseButton.onClick = [this]
    {
        auto callback = cb.browse;
        closeDialog();
        if (callback) callback();
    };
    addAndMakeVisible (addButton);
    addAndMakeVisible (cancelButton);
    addAndMakeVisible (browseButton);

    listenButton.setColour (juce::TextButton::buttonOnColourId, blue);
    listenButton.onClick = [this] { if (listening) stopListening(); else listen(); };
    addChildComponent (listenButton);
    listenInfo.setColour (juce::Label::textColourId, dim);
    listenInfo.setFont (font (12.0f));
    listenInfo.setMinimumHorizontalScale (0.7f);
    addChildComponent (listenInfo);

    applyFilter();
    juce::Component::SafePointer<PluginBrowser> safe (this);
    juce::Timer::callAfterDelay (150, [safe] { if (safe != nullptr) safe->search.grabKeyboardFocus(); });   // la finestra deve essere gia' attiva
}

void PluginBrowser::applyFilter()
{
    const auto terms = juce::StringArray::fromTokens (search.getText().trim(), " ", "");
    auto matches = [&] (const Entry& e)
    {
        if (tab == 1 && ! e.builtin) return false;
        if (tab == 2 && e.builtin) return false;
        for (auto& t : terms)
            if (! (e.title.containsIgnoreCase (t) || e.desc.containsIgnoreCase (t) || e.tag.containsIgnoreCase (t))) return false;
        return true;
    };

    shown.clear();
    for (int pass = 0; pass < 2; ++pass)   // prima gli integrati, poi i VST3
    {
        std::vector<Entry> part;
        for (auto& e : all) if (e.builtin == (pass == 0) && matches (e)) part.push_back (e);
        if (part.empty()) continue;
        Entry h;
        h.header = true;
        h.title = (pass == 0 ? juce::String (TRANS ("Effetti integrati")) : juce::String (TRANS ("Plug-in VST3 installati"))) + "  (" + juce::String ((int) part.size()) + ")";
        shown.push_back (h);
        for (auto& e : part) shown.push_back (e);
    }
    list.updateContent();
    list.repaint();
    lastRow = -1;
    for (int i = 0; i < (int) shown.size(); ++i)
        if (! shown[(size_t) i].header) { list.selectRow (i); break; }
    showPreview (list.getSelectedRow());   // se la riga scelta ha lo stesso numero di prima la lista non avvisa
    repaint();
}

void PluginBrowser::selectedRowsChanged (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    if (shown[(size_t) row].header)   // le intestazioni non si selezionano: si salta nella direzione del movimento
    {
        const int dir = row >= lastRow ? 1 : -1;
        int next = row + dir;
        if (! juce::isPositiveAndBelow (next, (int) shown.size())) next = row - dir;
        if (juce::isPositiveAndBelow (next, (int) shown.size()) && ! shown[(size_t) next].header) list.selectRow (next);
        return;
    }
    lastRow = row;
    showPreview (row);
}

void PluginBrowser::select (BuiltinFx::Kind k)
{
    for (int i = 0; i < (int) shown.size(); ++i)
        if (! shown[(size_t) i].header && shown[(size_t) i].builtin && shown[(size_t) i].kind == k) list.selectRow (i);
    showPreview (list.getSelectedRow());
}

void PluginBrowser::forClip (const BuiltinFx::Kind* editing, const juce::String& stateB64)
{
    clipMode = true;
    addButton.setButtonText (TRANS ("Applica"));
    if (editing == nullptr) return;
    select (*editing);
    juce::MemoryBlock mb;
    if (previewFx == nullptr || ! mb.fromBase64Encoding (stateB64)) return;
    previewFx->setStateInformation (mb.getData(), (int) mb.getSize());
    previewEditor = std::make_unique<BuiltinEditor> (*previewFx, previewBypass, std::function<void()>());
    addAndMakeVisible (*previewEditor);
    placePreview();
}

void PluginBrowser::showPreview (int row)
{
    const bool builtin = juce::isPositiveAndBelow (row, (int) shown.size()) && ! shown[(size_t) row].header && shown[(size_t) row].builtin;
    if (builtin && previewFx != nullptr && previewFx->getKind() == shown[(size_t) row].kind) return;

    const bool was = listening;
    stopListening();
    previewEditor.reset();
    previewFx.reset();
    previewBypass = false;
    if (builtin)
    {
        const double rate = devices != nullptr && devices->getCurrentAudioDevice() != nullptr ? devices->getCurrentAudioDevice()->getCurrentSampleRate() : 48000.0;
        previewFx = std::make_unique<BuiltinFx> (shown[(size_t) row].kind);
        previewFx->setRateAndBufferSizeDetails (rate, FxPreviewPlayer::kBlock);
        previewFx->prepareToPlay (rate, FxPreviewPlayer::kBlock);
        previewEditor = std::make_unique<BuiltinEditor> (*previewFx, previewBypass, std::function<void()>());
        addAndMakeVisible (*previewEditor);
    }
    listenButton.setVisible (builtin);
    listenInfo.setVisible (builtin);
    listenButton.setEnabled (! source.isEmpty());
    listenInfo.setText (source.isEmpty() ? TRANS ("Per ascoltare seleziona un clip, poi riapri questo elenco.")
                                         : TRANS ("Sul clip: ") + source.name + "  -  " + TRANS ("BYPASS per sentire l'originale"), juce::dontSendNotification);
    placePreview();
    repaint();
    if (was && builtin) listen();   // scorrendo l'elenco si continua a sentire
}

void PluginBrowser::listen()
{
    if (previewFx == nullptr || source.isEmpty() || devices == nullptr || (cb.beforeListen && ! cb.beforeListen())) return;
    learnFromQuietest (*previewFx, source.audio);
    player.set (previewFx.get(), &source.audio, &previewBypass);
    devices->addAudioCallback (&player);
    listening = true;
    listenButton.setButtonText (TRANS ("FERMA ASCOLTO"));
    listenButton.setToggleState (true, juce::dontSendNotification);
}

void PluginBrowser::stopListening()
{
    if (! listening) return;
    devices->removeAudioCallback (&player);   // al ritorno il thread audio non lo usa piu'
    listening = false;
    listenButton.setButtonText (TRANS ("ASCOLTA"));
    listenButton.setToggleState (false, juce::dontSendNotification);
}

PluginBrowser::~PluginBrowser() { stopListening(); }

void PluginBrowser::placePreview()
{
    if (previewEditor == nullptr || previewArea.isEmpty()) return;
    // l'editor intero, rimpicciolito quanto serve per stare nel riquadro
    const float w = (float) previewEditor->getWidth(), h = (float) previewEditor->getHeight();
    const float scale = juce::jmin (1.0f, (float) previewArea.getWidth() / w, (float) previewArea.getHeight() / h);
    previewEditor->setTopLeftPosition (0, 0);
    previewEditor->setTransform (juce::AffineTransform::scale (scale).translated ((float) previewArea.getX() + ((float) previewArea.getWidth() - w * scale) * 0.5f,
                                                                                  (float) previewArea.getY()));
}

void PluginBrowser::choose (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size()) || shown[(size_t) row].header) return;
    const auto e = shown[(size_t) row];
    auto callbacks = cb;
    juce::String state;
    if (e.builtin && previewFx != nullptr && previewFx->getKind() == e.kind)
    {
        // sullo spezzone la riduzione del rumore non si puo' imparare dopo: se manca il profilo si prende dal punto piu' basso
        if (clipMode && ! source.isEmpty()) { stopListening(); learnFromQuietest (*previewFx, source.audio); }
        juce::MemoryBlock mb;
        previewFx->getStateInformation (mb);
        state = mb.toBase64Encoding();
    }
    stopListening();
    closeDialog();
    if (e.builtin) { if (callbacks.builtin) callbacks.builtin (e.kind, state); }
    else if (callbacks.vst3) callbacks.vst3 (e.file);
}

void PluginBrowser::closeDialog()
{
    if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0);
}

void PluginBrowser::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
    const auto& e = shown[(size_t) row];
    if (e.header)
    {
        g.setColour (panelTop);
        g.fillRect (0, 0, w, h);
        drawCaption (g, e.title, { 14, h - 22, w - 28, 18 });
        return;
    }
    auto r = juce::Rectangle<float> (4.0f, 2.0f, (float) w - 8.0f, (float) h - 4.0f);
    if (selected)
    {
        g.setColour (blue.withAlpha (0.28f));
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (blue.withAlpha (0.7f));
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    }
    auto badge = juce::Rectangle<float> (r.getX() + 10.0f, r.getCentreY() - 17.0f, 34.0f, 34.0f);
    g.setColour (e.colour.withAlpha (0.9f));
    g.fillRoundedRectangle (badge, 8.0f);
    g.setColour (juce::Colours::black.withAlpha (0.75f));
    g.setFont (font (13.0f, true));
    g.drawText (e.badge, badge.toNearestInt(), juce::Justification::centred);

    const int tagW = 84;
    g.setColour (text);
    g.setFont (font (14.0f, true));
    g.drawText (e.title, (int) badge.getRight() + 12, (int) r.getY() + 7, w - (int) badge.getRight() - 12 - tagW - 16, 20, juce::Justification::centredLeft, true);
    g.setColour (dim);
    g.setFont (font (11.5f));
    g.drawText (e.desc, (int) badge.getRight() + 12, (int) r.getY() + 28, w - (int) badge.getRight() - 12 - 16, 18, juce::Justification::centredLeft, true);

    auto tag = juce::Rectangle<float> (r.getRight() - (float) tagW - 8.0f, r.getY() + 9.0f, (float) tagW, 17.0f);
    g.setColour (e.colour.withAlpha (0.18f));
    g.fillRoundedRectangle (tag, 8.5f);
    g.setColour (e.builtin ? e.colour.brighter (0.3f) : dim);
    g.setFont (font (10.0f, true));
    g.drawText (e.tag.toUpperCase(), tag.toNearestInt(), juce::Justification::centred);
}

void PluginBrowser::paint (juce::Graphics& g)
{
    g.fillAll (panel);
    if (previewEditor == nullptr)
    {
        g.setColour (dim);
        g.setFont (font (13.0f));
        g.drawFittedText (TRANS ("L'anteprima con ascolto c'e' per gli effetti integrati."), previewArea.reduced (30), juce::Justification::centred, 3);
    }
    bool any = false;
    for (auto& e : shown) any = any || ! e.header;
    if (any) return;
    g.setColour (dim);
    g.setFont (font (13.0f));
    const bool noVst = tab == 2 && search.getText().isEmpty();
    g.drawFittedText (noVst ? juce::String (TRANS ("Nessun plug-in VST3 trovato nelle cartelle standard.\nUsa \"Sfoglia...\" per sceglierne uno.")) : juce::String (TRANS ("Nessun risultato.")),
                      list.getBounds().reduced (30), juce::Justification::centred, 3);
}

void PluginBrowser::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto bottom = r.removeFromBottom (36);
    r.removeFromBottom (10);
    browseButton.setBounds (bottom.removeFromLeft (110));
    addButton.setBounds (bottom.removeFromRight (120));
    bottom.removeFromRight (8);
    cancelButton.setBounds (bottom.removeFromRight (100));

    auto right = r;
    r = right.removeFromLeft (juce::jmin (380, r.getWidth() * 2 / 5));
    right.removeFromLeft (14);
    auto head = right.removeFromTop (34);
    listenButton.setBounds (head.removeFromLeft (150));
    head.removeFromLeft (10);
    listenInfo.setBounds (head);
    right.removeFromTop (10);
    previewArea = right;
    placePreview();

    search.setBounds (r.removeFromTop (34));
    r.removeFromTop (10);
    auto tabRow = r.removeFromTop (28);
    const int tw = 86;
    for (int i = 0; i < 3; ++i) tabs[i].setBounds (tabRow.removeFromLeft (tw));
    r.removeFromTop (10);
    list.setBounds (r);
}
} // namespace fc
