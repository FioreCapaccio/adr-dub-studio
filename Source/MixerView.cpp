#include "MixerView.h"
#include "TrackIcons.h"

namespace fc
{
using namespace theme;

//==============================================================================
float LevelMeter::toPos (float db) { return juce::jlimit (0.0f, 1.0f, juce::jmap (db, -60.0f, 6.0f, 0.0f, 1.0f)); }

void LevelMeter::setLevels (float l, float r)
{
    const float in[2] = { l, r };
    for (int i = 0; i < 2; ++i)
    {
        const float db = juce::Decibels::gainToDecibels (in[i], -80.0f);
        dispDb[i] = db > dispDb[i] ? db : juce::jmax (db, dispDb[i] - 1.6f);
        peakMaxDb = juce::jmax (peakMaxDb, db);
        if (db >= holdDb[i]) { holdDb[i] = db; holdCount[i] = 45; }
        else if (--holdCount[i] <= 0) holdDb[i] = juce::jmax (-80.0f, holdDb[i] - 1.0f);
    }
    // ridisegna solo se qualcosa si vede cambiare: con molte tracce ferme o silenziose evita decine di ridisegni al secondo
    const float now[5] { juce::jmax (-61.0f, dispDb[0]), juce::jmax (-61.0f, dispDb[1]), juce::jmax (-61.0f, holdDb[0]), juce::jmax (-61.0f, holdDb[1]), peakMaxDb };
    bool changed = false;
    for (int k = 0; k < 5; ++k)
        if (std::abs (now[k] - shown[k]) > (k == 4 ? 0.05f : 0.25f)) { changed = true; break; }
    if (! changed) return;
    std::copy (std::begin (now), std::end (now), std::begin (shown));
    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    if (isOpaque())
    {
        g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, b.getBottom(), false));
        g.fillRect (b);
    }
    if (onLight) { paintConsole (g); return; }
    if (showScale)
    {
        // valore numerico del picco massimo (clic per azzerare); rosso se ha superato 0 dBFS
        auto ro = b.removeFromTop ((float) readoutHeight).reduced (1.0f, 1.0f);
        const bool over = peakMaxDb > 0.0f;
        g.setColour (over ? accent.withAlpha (0.9f) : well);
        g.fillRoundedRectangle (ro, 3.0f);
        g.setColour (over ? accent : border);
        g.drawRoundedRectangle (ro.reduced (0.5f), 3.0f, 1.0f);
        g.setFont (mono (10.0f));
        g.setColour (over ? juce::Colours::white : (peakMaxDb > -6.0f ? yellow : text));
        g.drawText (peakMaxDb <= -79.0f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (peakMaxDb, 1),
                    ro.toNearestInt(), juce::Justification::centred);
        b.removeFromTop (2.0f);

        auto scale = b.removeFromRight ((float) scaleWidth);

        // etichette in ordine di priorita', saltando quelle troppo vicine
        struct L { float db; const char* t; };
        static const L labels[] = { { 0.0f, "0" }, { -12.0f, "-12" }, { -24.0f, "-24" }, { -48.0f, "-48" }, { 6.0f, "+6" },
                                    { -6.0f, "-6" }, { -36.0f, "-36" }, { -60.0f, "-60" } };
        std::vector<float> placed;
        g.setFont (font (8.5f, true));
        for (auto& l : labels)
        {
            const float y = b.getBottom() - 1.5f - toPos (l.db) * (b.getHeight() - 3.0f);
            bool clash = false;
            for (float p : placed) clash = clash || std::abs (y - p) < 10.0f;
            if (clash) continue;
            placed.push_back (y);
            g.setColour (l.db == 0.0f ? (onLight ? ink : text) : (l.db > 0.0f ? (onLight ? accent.darker (0.3f) : accent.withAlpha (0.9f)) : (onLight ? ink.withAlpha (0.75f) : dim)));
            g.fillRect (scale.getX() + 1.0f, y - 0.5f, 3.0f, 1.0f);
            g.drawText (l.t, juce::Rectangle<float> (scale.getX() + 5.0f, y - 6.0f, scale.getWidth() - 5.0f, 12.0f).toNearestInt(),
                        juce::Justification::centredLeft, false);
        }
    }
    g.setColour (well);
    g.fillRoundedRectangle (b, 3.0f);
    g.setColour (border);
    g.drawRoundedRectangle (b.reduced (0.5f), 3.0f, 1.0f);

    const float barW = (b.getWidth() - 4.0f) * 0.5f;
    for (int i = 0; i < 2; ++i)
    {
        juce::Rectangle<float> bar (b.getX() + 1.5f + (float) i * (barW + 1.0f), b.getY() + 1.5f, barW, b.getHeight() - 3.0f);
        const float h = toPos (dispDb[i]) * bar.getHeight();
        juce::Rectangle<float> fill (bar.getX(), bar.getBottom() - h, bar.getWidth(), h);

        juce::ColourGradient grad (accent, bar.getX(), bar.getY(), green, bar.getX(), bar.getBottom(), false);
        grad.addColour (0.10, accent);
        grad.addColour (0.20, yellow);
        grad.addColour (0.42, green);
        g.setGradientFill (grad);
        g.fillRect (fill);

        g.setColour (text);
        g.fillRect (bar.getX(), bar.getBottom() - toPos (holdDb[i]) * bar.getHeight() - 1.0f, bar.getWidth(), 1.5f);
    }

    // tacche (-6, -12, -24, -48 dB) e linea dello 0 dB
    for (float db : { 0.0f, -6.0f, -12.0f, -24.0f, -48.0f })
    {
        const int y = (int) (b.getBottom() - 1.5f - toPos (db) * (b.getHeight() - 3.0f));
        g.setColour (juce::Colours::black.withAlpha (db == 0.0f ? 0.0f : 0.55f));
        g.drawHorizontalLine (y, b.getX() + 1.0f, b.getRight() - 1.0f);
        if (db == 0.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.4f));
            g.drawHorizontalLine (y, b.getX(), b.getRight());
        }
    }
}

/** Misuratore in stile console: vano incassato scuro, due barre a segmenti verdi, scala 0..60 dB dentro il vano,
    spia rossa in alto se si e' superato 0 dBFS (clic per spegnerla) e il valore del fader in fondo. */
void LevelMeter::paintConsole (juce::Graphics& g)
{
    // scala a tratti uguali, come sulle console: fitta in alto, larga in basso
    static const float marks[] = { 0.0f, 3.0f, 6.0f, 9.0f, 12.0f, 15.0f, 18.0f, 21.0f, 27.0f, 36.0f, 46.0f, 60.0f };
    constexpr int nMarks = 12;
    auto frac = [] (float db)   // 0 = 0 dBFS (in alto), 1 = -60 (in fondo)
    {
        const float d = juce::jlimit (0.0f, 60.0f, -db);
        for (int i = 1; i < nMarks; ++i)
            if (d <= marks[i]) return ((float) (i - 1) + (d - marks[i - 1]) / (marks[i] - marks[i - 1])) / (float) (nMarks - 1);
        return 1.0f;
    };

    auto box = getLocalBounds().toFloat().reduced (1.0f);
    for (int k = 2; k >= 1; --k)   // ombra del vano sul pannello
    {
        g.setColour (juce::Colours::black.withAlpha (0.12f * (float) (3 - k)));
        g.fillRoundedRectangle (box.translated (0.0f, (float) k), 4.0f);
    }
    g.setColour (juce::Colour (0xff2e302e));   // vano scuro con cornice grigio chiaro
    g.fillRoundedRectangle (box, 5.0f);
    g.setColour (juce::Colour (0xff747474));
    g.drawRoundedRectangle (box.reduced (0.75f), 5.0f, 1.5f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (box.reduced (2.0f), 4.0f, 1.0f);

    auto in = box.reduced (5.0f, 6.0f);
    auto foot = in.removeFromBottom (17.0f);
    in.removeFromBottom (4.0f);
    // fondo: linea puntinata e valore
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    for (float x = foot.getX(); x < foot.getRight(); x += 3.0f) g.fillRect (x, foot.getY() - 2.0f, 1.0f, 1.0f);
    g.setColour (juce::Colours::white);
    g.setFont (font (12.5f, true));
    g.drawText (footer, foot.toNearestInt(), juce::Justification::centred, false);

    // spia del clip in alto
    const auto led = in.removeFromTop (5.0f);
    in.removeFromTop (3.0f);
    auto barsArea = in.removeFromLeft (juce::jmin (12.0f, in.getWidth() * 0.4f));
    g.setColour (peakMaxDb > 0.0f ? accent : juce::Colour (0xff3a1d1b));
    g.fillRoundedRectangle (led.withWidth (barsArea.getWidth()), 1.0f);

    // barre a segmenti: spente verde scuro, accese verde / giallo / rosso
    g.setColour (juce::Colours::black.withAlpha (0.7f));   // la colonna delle barre ha un bordo scuro: sembra una sola barra, come sulle console
    g.drawRect (barsArea.expanded (1.0f), 1.0f);
    const float bw = (barsArea.getWidth() - 1.0f) * 0.5f;
    for (int i = 0; i < 2; ++i)
    {
        const juce::Rectangle<float> bar (barsArea.getX() + (float) i * (bw + 1.0f), barsArea.getY(), bw, barsArea.getHeight());
        g.setColour (juce::Colour (0xff1d2b1d));
        g.fillRect (bar);
        const float top = bar.getY() + frac (dispDb[i]) * bar.getHeight();
        if (dispDb[i] > -60.0f)
        {
            juce::ColourGradient grad (juce::Colour (0xffff4a3a), 0.0f, bar.getY(), juce::Colour (0xff36c24a), 0.0f, bar.getBottom(), false);
            grad.addColour (frac (-3.0f), juce::Colour (0xffffc23a));
            grad.addColour (frac (-9.0f), juce::Colour (0xff9fdc3c));
            grad.addColour (frac (-18.0f), juce::Colour (0xff36c24a));
            g.setGradientFill (grad);
            g.fillRect (bar.withTop (top));
        }
        if (holdDb[i] > -60.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.fillRect (bar.getX(), bar.getY() + frac (holdDb[i]) * bar.getHeight() - 1.0f, bar.getWidth(), 1.5f);
        }
    }

    // scala dentro il vano, a destra delle barre
    auto scale = in.withTrimmedLeft (3.0f);
    g.setFont (font (9.0f));
    for (int k = 0; k < nMarks; ++k)
    {
        const float y = barsArea.getY() + frac (-marks[k]) * barsArea.getHeight();
        g.setColour (juce::Colour (0xff8e938e));
        g.fillRect (scale.getX(), y - 0.5f, 3.0f, 1.0f);   // trattino prima del numero
        if (k + 1 < nMarks)   // puntini a meta' tratto
            g.fillRect (scale.getX() + 1.0f, (y + barsArea.getY() + frac (-marks[k + 1]) * barsArea.getHeight()) * 0.5f, 1.0f, 1.0f);
        g.setColour (juce::Colour (0xff9da29d));
        g.drawText (juce::String ((int) marks[k]), juce::Rectangle<float> (scale.getX() + 4.0f, y - 6.0f, scale.getWidth() - 4.0f, 12.0f).toNearestInt(),
                    juce::Justification::centredLeft, false);
    }
}

//==============================================================================
void InsertButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f, 0.5f);
    if (slot == nullptr)
    {
        g.setColour (well);   // slot vuoto incassato con il "+" al centro, come sulle console
        g.fillRect (r);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawHorizontalLine ((int) r.getY(), r.getX(), r.getRight());
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        g.drawHorizontalLine ((int) r.getBottom() - 1, r.getX(), r.getRight());
        g.setColour (dim.withAlpha (0.6f));
        g.setFont (font (12.0f));
        g.drawText ("+", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const bool err = slot->error.isNotEmpty();
    const bool ready = slot->ready.load();
    const bool byp = slot->bypass.load();

    const auto body = byp ? juce::Colour (0xff6b2b2b) : panelHi;   // in bypass lo slot diventa rosso scuro
    g.setGradientFill (juce::ColourGradient (body.brighter (0.12f), 0.0f, r.getY(), body, 0.0f, r.getBottom(), false));
    g.fillRect (r);
    g.setColour (err ? accent.withAlpha (0.7f) : border);
    g.drawRect (r, 1.0f);

    const auto led = juce::Rectangle<float> (r.getX() + 6.0f, r.getCentreY() - 3.0f, 6.0f, 6.0f);
    g.setColour (err ? accent : (! ready ? yellow : (byp ? dim : green)));
    g.fillEllipse (led);

    g.setColour (err ? dim : (byp ? text.withAlpha (0.6f) : text));
    g.setFont (font (10.5f, true));
    g.drawText (slot->name, getLocalBounds().withTrimmedLeft (18).withTrimmedRight (4), juce::Justification::centredLeft, true);
}

/** Nel mixer tutti i tasti sono rettangolari, come su una console. */
static void makeButtonsSquare (juce::Component& c)
{
    for (auto* ch : c.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*> (ch)) b->getProperties().set ("square", true);
}

//==============================================================================
ChannelStrip::ChannelStrip (Project& p, PluginHost& h, std::shared_ptr<TrackLive> l, int id, bool isMaster, bool isAux)
    : trackId (id), project (p), host (h), live (std::move (l)), master (isMaster), aux (isAux)
{
    for (size_t i = 0; i < inserts.size(); ++i)
    {
        inserts[i].onMouse = [this, i] (const juce::MouseEvent& e) { onInsert ((int) i, e); };
        addAndMakeVisible (inserts[i]);
    }

    if (master)
    {
        limBtn.setClickingTogglesState (true);
        limBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2f8f5b));
        monoBtn.setClickingTogglesState (true);
        monoBtn.setColour (juce::TextButton::buttonOnColourId, yellow);
        monoBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        monoBtn.setTooltip (TRANS ("Ascolto in mono (controllo di compatibilita'): non influisce su export e misure"));
        monoBtn.onClick = [this] { live->monoMon = monoBtn.getToggleState(); };
        addAndMakeVisible (monoBtn);
        dimBtn.setClickingTogglesState (true);
        dimBtn.setColour (juce::TextButton::buttonOnColourId, yellow);
        dimBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        dimBtn.setTooltip (TRANS ("Abbassa l'ascolto di 20 dB: non influisce su export e misure"));
        dimBtn.onClick = [this] { live->dimMon = dimBtn.getToggleState(); };
        addAndMakeVisible (dimBtn);
        limBtn.setTooltip (TRANS ("Limiter del master: nessun picco supera il tetto. Lookahead 3 ms, rilascio 80 ms"));
        limBtn.onClick = [this] { live->limiterOn = limBtn.getToggleState(); project.liveChanged(); };
        addAndMakeVisible (limBtn);

        ceil.getProperties().set ("ticks", 13);
        ceil.getProperties().set ("majorEvery", 3);
        ceil.getProperties().set ("lblMin", "-12");
        ceil.getProperties().set ("lblMax", "0");
        ceil.setRange (-12.0, 0.0, 0.1);
        ceil.setDoubleClickReturnValue (true, -1.0);
        ceil.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        ceil.setTooltip (TRANS ("Tetto del limiter (dBFS). Doppio clic: -1 dB"));
        ceil.onValueChange = [this] { live->ceilingDb = (float) ceil.getValue(); project.liveChanged(); repaint (ceilLabel); };
        addAndMakeVisible (ceil);
    }

    fader.setRange (-80.0, 12.0, 0.1);   // fino a +12 dB, come sulle console
    fader.setSkewFactorFromMidPoint (-18.0);
    fader.setDoubleClickReturnValue (true, 0.0);
    fader.onDragEnd = [this] { project.endAutoTouch(); };
    fader.onValueChange = [this]
    {
        live->volumeDb = (float) fader.getValue();
        // modalita' Scrivi: muovere il fader durante la riproduzione registra l'automazione
        if (! master && ! aux && live->autoMode.load() == 2 && fader.isMouseButtonDown() && project.isPlayingFn && project.isPlayingFn())
            project.writeAuto (trackId, AutoVolume, project.positionFn(), (float) fader.getValue());
        dbLabel.setText (fader.getValue() <= -79.5 ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e"))
                                                    : juce::String (fader.getValue(), 1), juce::dontSendNotification);
    meter.setFooter (dbLabel.getText());   // il valore del fader sta in fondo al vano del misuratore
        project.liveChanged();
    };
    addAndMakeVisible (fader);

    dbLabel.setJustificationType (juce::Justification::centred);
    dbLabel.setFont (mono (12.0f));
    dbLabel.setColour (juce::Label::backgroundColourId, well);
    addAndMakeVisible (dbLabel);
    meter.setShowScale (true);
    meter.setOnLight (true);
    fader.getProperties().set ("onLight", true);
    meter.setTooltip (TRANS ("Picco massimo (dBFS). Clic per azzerare"));
    addAndMakeVisible (meter);

    if (! master && ! aux)
    {
        pan.getProperties().set ("ticks", 9);
        pan.getProperties().set ("majorEvery", 4);
        pan.getProperties().set ("centered", true);
        pan.getProperties().set ("onLight", true);
        pan.getProperties().set ("lblMin", "L");
        pan.getProperties().set ("lblMax", "R");
        pan.setRange (-1.0, 1.0, 0.01);
        pan.setDoubleClickReturnValue (true, 0.0);
        pan.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        pan.onDragEnd = [this] { project.endAutoTouch(); };
        pan.onValueChange = [this]
        {
            live->pan = (float) pan.getValue();
            if (live->autoMode.load() == 2 && pan.isMouseButtonDown() && project.isPlayingFn && project.isPlayingFn())
                project.writeAuto (trackId, AutoPan, project.positionFn(), (float) pan.getValue());
            project.liveChanged();
            repaint (panLabel);
        };
        addAndMakeVisible (pan);

        muteBtn.setClickingTogglesState (true);
        muteBtn.setColour (juce::TextButton::buttonOnColourId, muteCol);
        muteBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        muteBtn.onClick = [this] { live->mute = muteBtn.getToggleState(); project.liveChanged(); };
        soloBtn.setClickingTogglesState (true);
        soloBtn.setColour (juce::TextButton::buttonOnColourId, soloCol);
        soloBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        soloBtn.onClick = [this] { live->solo = soloBtn.getToggleState(); project.liveChanged(); };
        addAndMakeVisible (muteBtn);
        addAndMakeVisible (soloBtn);
        invertBtn.setClickingTogglesState (true);
        invertBtn.setColour (juce::TextButton::buttonOnColourId, accent);
        invertBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        invertBtn.setTooltip (TRANS ("Inverte la polarita' (fase) della traccia"));
        invertBtn.onClick = [this] { live->invert = invertBtn.getToggleState(); project.liveChanged(); };
        addAndMakeVisible (invertBtn);
        matchBtn.setTooltip (TRANS ("Porta il volume di ogni spezzone a quello dell'originale (traccia Guida) nello stesso punto"));
        matchBtn.onClick = [this] { if (onMatch) onMatch(); };
        addChildComponent (matchBtn);

        routeBtn.setTooltip (TRANS ("Uscita della traccia: master oppure un bus di gruppo"));
        routeBtn.onClick = [this]
        {
            juce::PopupMenu m;
            m.addItem (1, TRANS ("Master"), true, live->outBus.load() == 0);
            for (int g = 0; g < Session::kNumGroups; ++g) m.addItem (2 + g, juce::String (groupBusName (g)), true, live->outBus.load() == g + 1);
            juce::Component::SafePointer<ChannelStrip> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&routeBtn), [safe] (int r)
            {
                if (safe == nullptr || r == 0) return;
                safe->live->outBus = r == 1 ? 0 : r - 1;
                safe->project.liveChanged();
                safe->syncFromLive();
            });
        };
        addAndMakeVisible (routeBtn);
        trackLimBtn.setClickingTogglesState (false);
        trackLimBtn.setColour (juce::TextButton::buttonOnColourId, green.darker (0.15f));
        trackLimBtn.setTooltip (TRANS ("Limiter della traccia (dopo il fader): nessun picco supera il tetto. Aggiunge 3 ms di latenza, compensata. Si accende di giallo quando interviene"));
        trackLimBtn.onClick = [this] { live->limiterOn = ! live->limiterOn.load(); project.liveChanged(); };
        addAndMakeVisible (trackLimBtn);
        trackLimMenuBtn.setTooltip (TRANS ("Tetto del limiter della traccia"));
        trackLimMenuBtn.onClick = [this]
        {
            juce::PopupMenu m;
            const float cur = live->ceilingDb.load();
            static const float values[] = { -0.1f, -1.0f, -3.0f, -6.0f, -9.0f, -12.0f, -18.0f };
            for (int i = 0; i < 7; ++i) m.addItem (i + 1, TRANS ("Tetto ") + juce::String (values[i], 1) + TRANS (" dB"), true, std::abs (cur - values[i]) < 0.05f);
            juce::Component::SafePointer<ChannelStrip> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&trackLimMenuBtn), [safe] (int r)
            {
                if (safe == nullptr || r == 0) return;
                safe->live->ceilingDb = values[r - 1];
                safe->live->limiterOn = true;
                safe->project.liveChanged();
                safe->syncFromLive();
            });
        };
        addAndMakeVisible (trackLimMenuBtn);
        eqBtn.setTooltip (TRANS ("EQ a 4 bande, compressore e tipo di traccia (preset per dialogo, musica, effetti). Acceso = colorato"));
        eqBtn.onClick = [this] { if (onEq) onEq(); };
        addAndMakeVisible (eqBtn);

        // send verso i ritorni FX (-60 = spento)
        juce::Slider* knobs[2] = { &sendA, &sendB };
        for (int k = 0; k < 2; ++k)
        {
            auto* sl = knobs[k];
            sl->getProperties().set ("ticks", 7);
            sl->getProperties().set ("majorEvery", 2);
            sl->setRange (-60.0, 0.0, 0.5);
            sl->setDoubleClickReturnValue (true, -60.0);
            sl->setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
            sl->onValueChange = [this, k, sl]
            {
                const float v = (float) sl->getValue();
                live->sendDb[k] = v <= -59.5f ? -80.0f : v;
                if (live->autoMode.load() == 2 && sl->isMouseButtonDown() && project.isPlayingFn && project.isPlayingFn())
                    project.writeAuto (trackId, k == 0 ? AutoSendA : AutoSendB, project.positionFn(), live->sendDb[k].load());
                sl->setTooltip (juce::String (k == 0 ? "Send A" : "Send B") + (v <= -59.5f ? TRANS (": spento") : ": " + juce::String (v, 1) + " dB")
                                + TRANS ("  (post-fader, verso il ritorno FX). Doppio clic: spento"));
                project.liveChanged();
                repaint (sendCaptionA.getUnion (sendCaptionB));
            };
            sl->onDragStart = [this, k]   // clic sulla manopola: questa mandata diventa la curva mostrata sulla timeline
            {
                live->autoParam = k == 0 ? AutoSendA : AutoSendB;
                project.selectedTrackId = trackId;
                showSelectedSend();
                project.liveChanged();
            };
            sl->onDragEnd = [this] { project.endAutoTouch(); };
            sl->setTooltip (juce::String (k == 0 ? "Send A" : "Send B") + TRANS (" verso il ritorno FX (post-fader). Doppio clic: spento"));
            addAndMakeVisible (*sl);
        }
    }
    else if (aux)
    {
        muteBtn.setClickingTogglesState (true);
        muteBtn.setColour (juce::TextButton::buttonOnColourId, muteCol);
        muteBtn.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        muteBtn.onClick = [this] { live->mute = muteBtn.getToggleState(); project.liveChanged(); };
        addAndMakeVisible (muteBtn);
    }
    makeButtonsSquare (*this);
    syncFromLive();
}

void ChannelStrip::setInfo (const juce::String& n, juce::Colour c, bool sel)
{
    if (name != n || colour != c || selected != sel)
    {
        name = n; colour = c; selected = sel;
        repaint();
    }
}

void ChannelStrip::setBadge (const juce::Image& image, int icon)
{
    if (image.isValid() != badgeImage.isValid() || (image.isValid() && image.getPixelData() != badgeImage.getPixelData()) || icon != badgeIcon)
    {
        badgeImage = image; badgeIcon = icon;
        repaint();
    }
}

void ChannelStrip::syncFromLive()
{
    fader.setValue (live->volumeDb.load(), juce::dontSendNotification);
    dbLabel.setText (live->volumeDb.load() <= -79.5f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e"))
                                                      : juce::String (live->volumeDb.load(), 1), juce::dontSendNotification);
    meter.setFooter (dbLabel.getText());   // il valore del fader sta in fondo al vano del misuratore
    if (! master && ! aux)
    {
        pan.setValue (live->pan.load(), juce::dontSendNotification);
        muteBtn.setToggleState (live->mute.load(), juce::dontSendNotification);
        soloBtn.setToggleState (live->solo.load(), juce::dontSendNotification);
        invertBtn.setToggleState (live->invert.load(), juce::dontSendNotification);
        trackLimBtn.setToggleState (live->limiterOn.load(), juce::dontSendNotification);
        trackLimBtn.setButtonText (live->limiterOn.load() ? TRANS ("LIM ") + juce::String (live->ceilingDb.load(), 0) : juce::String ("LIM"));
        eqBtn.setToggleState ((live->eq.enabled.load() && ! live->eq.isNeutral()) || live->comp.enabled.load(), juce::dontSendNotification);
        repaint (0, 0, getWidth(), 30);
        routeBtn.setButtonText (live->outBus.load() == 0 ? juce::String ("MASTER") : juce::String (groupBusName (live->outBus.load() - 1)));
        sendA.setValue (live->sendDb[0].load() <= -79.5f ? -60.0 : (double) live->sendDb[0].load(), juce::dontSendNotification);
        sendB.setValue (live->sendDb[1].load() <= -79.5f ? -60.0 : (double) live->sendDb[1].load(), juce::dontSendNotification);
        showSelectedSend();
    }
    else if (aux)
        muteBtn.setToggleState (live->mute.load(), juce::dontSendNotification);
    else
    {
        limBtn.setToggleState (live->limiterOn.load(), juce::dontSendNotification);
        monoBtn.setToggleState (live->monoMon.load(), juce::dontSendNotification);
        dimBtn.setToggleState (live->dimMon.load(), juce::dontSendNotification);
        ceil.setValue (live->ceilingDb.load(), juce::dontSendNotification);
        ceil.setEnabled (live->limiterOn.load());
        repaint (ceilLabel);
    }
    refreshInserts();
}

void ChannelStrip::refreshInserts()
{
    auto chain = live->getChain();
    for (size_t i = 0; i < inserts.size(); ++i)
    {
        std::shared_ptr<InsertSlot> slot = (chain != nullptr && i < chain->slots.size()) ? chain->slots[i] : nullptr;
        inserts[i].setSlot (slot);
        juce::String tip = slot == nullptr ? juce::String (TRANS ("Clic per aggiungere un effetto o un plug-in VST3"))
                         : slot->error.isNotEmpty() ? slot->error
                         : slot->name + (slot->desc.manufacturerName.isNotEmpty() ? " (" + slot->desc.manufacturerName + ")" : juce::String())
                               + (slot->ready.load() && slot->plugin != nullptr && slot->plugin->getLatencySamples() > 0
                                      ? TRANS ("\nLatenza: ") + juce::String (slot->plugin->getLatencySamples()) + TRANS (" campioni (")
                                            + juce::String (slot->plugin->getLatencySamples() * 1000.0 / juce::jmax (1.0, project.getSampleRate()), 1) + TRANS (" ms), compensata")
                                      : juce::String())
                               + TRANS ("\nClic: apre l'editor.  Clic destro: bypass, sposta, rimuovi")
                               + TRANS ("\nTrascina su un altro canale per spostarlo (Maiusc: lo copia)");
        inserts[i].setTooltip (tip);
    }
}

void ChannelStrip::onInsert (int index, const juce::MouseEvent& e)
{
    auto chain = live->getChain();
    std::shared_ptr<InsertSlot> slot = (chain != nullptr && index < (int) chain->slots.size()) ? chain->slots[(size_t) index] : nullptr;

    if (slot == nullptr) { host.pickAndAdd (live, this); return; }

    if (! e.mods.isPopupMenu())
    {
        if (slot->ready.load()) host.openEditor (slot, master ? juce::String ("Master") : name);
        return;
    }

    juce::PopupMenu m;
    m.addItem (1, TRANS ("Apri l'editor"), slot->ready.load());
    m.addItem (2, TRANS ("Bypass"), true, slot->bypass.load());
    m.addSeparator();
    m.addItem (3, TRANS ("Sposta su"), index > 0);
    m.addItem (4, juce::translate (juce::String (juce::CharPointer_UTF8 ("Sposta gi\xc3\xb9"))), index + 1 < (int) chain->slots.size());
    m.addSeparator();
    m.addItem (5, TRANS ("Rimuovi"));

    juce::Component::SafePointer<ChannelStrip> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, index, slot] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& h = safe->host;
        auto& l = *safe->live;
        if (r == 1) h.openEditor (slot, safe->master ? juce::String ("Master") : safe->name);
        else if (r == 2) h.setBypass (l, index, ! slot->bypass.load());
        else if (r == 3) h.moveSlot (l, index, -1);
        else if (r == 4) h.moveSlot (l, index, +1);
        else if (r == 5) h.removeSlot (l, index);
    });
}

int ChannelStrip::insertAtPoint (juce::Point<int> p) const
{
    for (int i = 0; i < (int) inserts.size(); ++i)
        if (inserts[(size_t) i].isVisible() && inserts[(size_t) i].getBounds().contains (p)) return i;
    const auto chain = live->getChain();
    return juce::jmin ((int) inserts.size() - 1, chain != nullptr ? (int) chain->slots.size() : 0);
}

void ChannelStrip::itemDropped (const SourceDetails& d)
{
    const int at = insertAtPoint (d.localPosition);
    showDrop (-1);
    auto* button = dynamic_cast<InsertButton*> (d.sourceComponent.get());
    auto* from = button != nullptr ? button->findParentComponentOfClass<ChannelStrip>() : nullptr;
    if (from != nullptr)
        host.transferSlot (from->live, button->getSlot(), live, at, juce::ModifierKeys::currentModifiers.isShiftDown());
}

void ChannelStrip::paintOverChildren (juce::Graphics& g)
{
    if (dropSlot < 0) return;
    g.setColour (yellow);
    if (inserts[(size_t) dropSlot].isVisible()) g.drawRect (inserts[(size_t) dropSlot].getBounds(), 2);
    else g.drawRect (getLocalBounds(), 2);   // inserti nascosti (mixer basso): si evidenzia il canale
}

void ChannelStrip::showAutomatedVolume (float db)
{
    if (fader.isMouseButtonDown()) return;
    fader.setValue (db, juce::dontSendNotification);
    dbLabel.setText (db <= -79.5f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (db, 1), juce::dontSendNotification);
    meter.setFooter (dbLabel.getText());   // il valore del fader sta in fondo al vano del misuratore
}

void ChannelStrip::showAutomatedPan (float v)
{
    if (pan.isMouseButtonDown()) return;
    pan.setValue (v, juce::dontSendNotification);
    repaint (panLabel);
}

void ChannelStrip::showAutomatedSend (int k, float db)
{
    auto& sl = k == 0 ? sendA : sendB;
    if (sl.isMouseButtonDown()) return;
    const double v = db <= -59.5f ? -60.0 : (double) db;
    if (v != sl.getValue()) { sl.setValue (v, juce::dontSendNotification); repaint (sendCaptionA.getUnion (sendCaptionB)); }
}

void ChannelStrip::showSelectedSend()
{
    const int p = live->autoParam.load();
    juce::Slider* knobs[2] = { &sendA, &sendB };
    for (int k = 0; k < 2; ++k)
    {
        const bool sel = p == AutoSendA + k;
        if ((bool) knobs[k]->getProperties().getWithDefault ("selected", false) == sel) continue;
        knobs[k]->getProperties().set ("selected", sel);
        knobs[k]->repaint();
        repaint (sendCaptionA.getUnion (sendCaptionB));
    }
}

void ChannelStrip::updateMeter()
{
    meter.setLevels (live->peakL.exchange (0.0f), live->peakR.exchange (0.0f));
    if (! master && ! aux)
    {
        const float gr = live->grDb.exchange (0.0f);
        const bool active = live->limiterOn.load() && gr > 0.2f;
        if (active != limActive)
        {
            limActive = active;
            trackLimBtn.setColour (juce::TextButton::buttonOnColourId, active ? yellow : green.darker (0.15f));
            trackLimBtn.setColour (juce::TextButton::textColourOnId, active ? juce::Colours::black : juce::Colours::white);
            trackLimBtn.repaint();
        }
    }
    if (master)
    {
        const float gr = live->grDb.exchange (0.0f);
        const float next = juce::jmax (gr, grDisp - 0.7f);
        const float nextHold = juce::jmax (gr, grHold - 0.04f);   // il valore numerico scende piano, cosi' si legge
        if (std::abs (next - grDisp) > 0.01f || std::abs (nextHold - grHold) > 0.02f) { grDisp = next; grHold = nextHold; repaint (grRect.expanded (12, 18)); }
    }
}

void ChannelStrip::mouseDown (const juce::MouseEvent& e)
{
    if (! master && ! aux && e.y < 22)
    {
        project.selectedTrackId = trackId;
        project.sendChangeMessage();
    }
}

void ChannelStrip::paint (juce::Graphics& g)
{
    // corpo: colonna grigia squadrata, separata dalle vicine da un bordo scuro
    const auto b = getLocalBounds().toFloat().reduced (1.0f, 0.0f);
    g.setColour (selected ? panelTop.interpolatedWith (blue, 0.3f) : panel);
    g.fillRect (b);

    // striscia del colore della traccia in alto, con icona e tipo
    const juce::Colour c = master ? accent : colour;
    g.setColour (c);
    g.fillRect (b.getX(), b.getY(), b.getWidth(), 3.0f);
    const int type = (! master && ! aux) ? live->trackType.load() : 0;
    const bool badgeOn = ! master && ! aux && hasTrackBadge (badgeImage, badgeIcon, type);
    if (badgeOn) drawTrackBadge (g, badgeImage, badgeIcon, type, juce::Rectangle<float> (5.0f, 4.5f, 13.0f, 13.0f), colour);
    {
        auto head = getLocalBounds().withHeight (18).withTrimmedTop (3).reduced (4, 0).withTrimmedLeft (badgeOn ? 16 : 0);
        g.setFont (font (9.0f, true));
        g.setColour (type > 0 ? trackTypeColour (type) : dim);
        g.drawText (type > 0 ? trackTypeTag (type) : (master ? juce::String ("OUT") : (aux ? juce::String ("BUS") : juce::String())), head, juce::Justification::centred, true);
    }

    // intestazioni delle sezioni
    for (size_t k = 0; k < secRect.size(); ++k)
    {
        if (secRect[k].isEmpty()) continue;
        const auto sr = secRect[k].toFloat();
        g.setColour (well.interpolatedWith (panel, 0.35f));
        g.fillRect (sr);
        g.setColour (juce::Colours::white.withAlpha (0.07f));   // bordo alto in luce, basso in ombra: la barra sembra in rilievo
        g.drawHorizontalLine ((int) sr.getY(), sr.getX(), sr.getRight());
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawHorizontalLine ((int) sr.getBottom() - 1, sr.getX(), sr.getRight());
        drawCaption (g, secName[k], secRect[k], juce::Justification::centred, dim);
    }

    // mandate: etichetta AUX su un tasto scuro con il filo colorato sotto
    if (! master && ! aux)
    {
        const juce::Rectangle<int> labs[2] = { sendLabelA, sendLabelB };
        for (int k = 0; k < 2; ++k)
        {
            if (labs[k].isEmpty()) continue;
            const auto lr = labs[k].toFloat();
            g.setColour (well);
            g.fillRoundedRectangle (lr, 2.0f);
            g.setColour (k == 0 ? yellow : blue);
            g.fillRect (lr.getX() + 2.0f, lr.getBottom() - 2.0f, lr.getWidth() - 4.0f, 2.0f);
            g.setColour (text);
            g.setFont (font (9.0f, true));
            g.drawText (k == 0 ? "AUX A" : "AUX B", labs[k].withTrimmedBottom (2), juce::Justification::centred);
        }
    }

    // zona del fader: pannello argentato
    if (! faderZone.isEmpty())
    {
        const auto fz = faderZone.toFloat();
        g.setGradientFill (juce::ColourGradient (silverHi, 0.0f, fz.getY(), silverLo, 0.0f, fz.getBottom(), false));
        g.fillRect (fz);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.30f), 0.0f, fz.getY(),   // il pannello sembra incassato sotto la sezione sopra
                                                 juce::Colours::transparentBlack, 0.0f, fz.getY() + 8.0f, false));
        g.fillRect (fz.withHeight (8.0f));
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.drawHorizontalLine ((int) fz.getY(), fz.getX(), fz.getRight());
    }

    // targhetta del nome, chiara con scritta scura
    if (! nameplate.isEmpty())
    {
        g.setColour (plate);
        g.fillRect (nameplate);
        g.setColour (ink);
        g.setFont (font (11.0f, true));
        g.drawText (master ? TRANS ("MASTER") : name, nameplate.reduced (3, 0), juce::Justification::centred, true);
    }

    g.setColour (border);
    g.drawRect (b, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.06f));   // spigolo sinistro in luce: ogni canale sembra un modulo a se'
    g.drawVerticalLine ((int) b.getX() + 1, b.getY() + 3.0f, b.getBottom());
    if (selected)
    {
        g.setColour (blue.brighter (0.3f));
        g.drawRect (b, 3.0f);
    }

    if (master)
    {
        g.setColour (dim);
        g.setFont (mono (10.5f));
        g.drawText ((live->limiterOn.load() ? juce::String (live->ceilingDb.load(), 1) + " dB" : juce::String ("OFF")), ceilLabel, juce::Justification::centred);

        g.setColour (well);
        g.fillRoundedRectangle (grRect.toFloat(), 2.0f);
        const float frac = juce::jlimit (0.0f, 1.0f, grDisp / 12.0f);
        g.setColour (yellow);
        g.fillRect (grRect.toFloat().reduced (1.0f).withHeight ((float) (grRect.getHeight() - 2) * frac));
        for (int db = 3; db <= 12; db += 3)   // scala della riduzione: 3, 6, 9, 12 dB
        {
            const float ty = (float) grRect.getY() + 1.0f + (float) (grRect.getHeight() - 2) * (float) db / 12.0f;
            g.setColour (ink.withAlpha (0.7f));
            g.drawHorizontalLine ((int) ty, (float) grRect.getRight(), (float) grRect.getRight() + 3.0f);
        }
        drawCaption (g, TRANS ("GR"), juce::Rectangle<int> (grRect.getX() - 6, grRect.getBottom() + 1, grRect.getWidth() + 12, 12), juce::Justification::centred, ink);
        g.setColour (grHold > 0.1f ? juce::Colour (0xff8a5a00) : ink.withAlpha (0.8f));   // lettura numerica della riduzione
        g.setFont (mono (9.0f));
        g.drawText ((grHold > 0.05f ? "-" : "") + juce::String (grHold, 1), juce::Rectangle<int> (grRect.getX() - 3, grRect.getY() - 14, 30, 12), juce::Justification::centredLeft);
    }

    if (! master && ! aux)
    {
        // sotto ogni manopola il suo valore: spenta "A OFF" in grigio; aperta il livello in blu; scelta per l'automazione (clic sulla manopola): in giallo
        const juce::Slider* knobs[2] = { &sendA, &sendB };
        const juce::Rectangle<int> caps[2] = { sendCaptionA, sendCaptionB };
        for (int k = 0; k < 2; ++k)
        {
            const double v = knobs[k]->getValue();
            const bool on = v > -59.5, sel = live->autoParam.load() == AutoSendA + k;
            drawCaption (g, juce::String (k == 0 ? "A " : "B ") + (on ? juce::String (v, v > -9.95 ? 1 : 0) : juce::String ("off")),
                         caps[k], juce::Justification::centred, sel ? yellow : (on ? blue.brighter (0.3f) : dim));
        }

        const float pv = live->pan.load();
        const juce::String ps = std::abs (pv) < 0.01f ? "C" : (pv < 0 ? "L" + juce::String ((int) std::round (-pv * 100)) : "R" + juce::String ((int) std::round (pv * 100)));
        g.setColour (ink);
        g.setFont (mono (10.0f));
        g.drawText (ps, panLabel, juce::Justification::centred);
    }
}

void ChannelStrip::resized()
{
    constexpr int headH = 18, secH = 12, plateH = 18;
    const bool track = ! master && ! aux;
    auto r = getLocalBounds().reduced (4, 0);
    r.removeFromTop (headH);
    nameplate = getLocalBounds().reduced (2, 0).removeFromBottom (plateH + 2).withTrimmedBottom (2);
    r.removeFromBottom (plateH + 2);
    for (auto& sr : secRect) sr = {};
    panLabel = sendCaptionA = sendCaptionB = sendLabelA = sendLabelB = ceilLabel = {};

    // finestra del mixer bassa: spariscono prima ingresso e inserti, poi pan e mandate, cosi' il fader resta alto
    const int level = getHeight() >= 480 ? 0 : (getHeight() >= 350 ? 1 : 2);
    auto show = [] (bool on, std::initializer_list<juce::Component*> cs) { for (auto* c : cs) c->setVisible (on); };
    auto section = [&] (size_t k, const juce::String& n)
    {
        secRect[k] = juce::Rectangle<int> (1, r.getY(), getWidth() - 2, secH);
        secName[k] = n;
        r.removeFromTop (secH + 2);
    };

    if (track)
    {
        show (level < 2, { &pan, &sendA, &sendB });
        show (level < 1, { &eqBtn, &routeBtn, &trackLimBtn, &trackLimMenuBtn });
        if (level < 1)
        {
            section (0, TRANS ("INGRESSO"));
            {
                auto row2 = r.removeFromTop (21).reduced (0, 1);
                eqBtn.setBounds (row2.removeFromLeft (34));
                row2.removeFromLeft (3);
                routeBtn.setBounds (row2);
            }
            {
                auto row2 = r.removeFromTop (21).reduced (0, 1);
                trackLimMenuBtn.setBounds (row2.removeFromRight (24));
                row2.removeFromRight (2);
                trackLimBtn.setBounds (row2);
            }
            r.removeFromTop (2);
        }
    }
    else if (master)
    {
        show (level < 2, { &ceil });
        section (0, TRANS ("LIMITER"));
        limBtn.setBounds (r.removeFromTop (24).reduced (0, 1));
        {
            auto mrow = r.removeFromTop (22).reduced (0, 1);
            monoBtn.setBounds (mrow.removeFromLeft (mrow.getWidth() / 2 - 2));
            dimBtn.setBounds (mrow.withTrimmedLeft (4));
        }
        if (level < 2)
        {
            ceil.setBounds (r.removeFromTop (44).withSizeKeepingCentre (44, 44));
            ceilLabel = r.removeFromTop (13);
        }
        r.removeFromTop (2);
    }

    for (auto& ins : inserts) ins.setVisible (level < 1);
    if (level < 1)
    {
        section (1, TRANS ("INSERTI"));
        for (auto& ins : inserts)
        {
            ins.setBounds (r.removeFromTop (17));
            r.removeFromTop (1);
        }
        r.removeFromTop (2);
    }

    if (track && level < 2)
    {
        section (2, TRANS ("MANDATE"));
        auto labs = r.removeFromTop (13);
        sendLabelA = labs.removeFromLeft (labs.getWidth() / 2).reduced (3, 0);
        sendLabelB = labs.reduced (3, 0);
        const int ks = juce::jmin (46, r.getWidth() / 2);   // manopole delle mandate grandi quanto la meta' del canale
        auto knobs = r.removeFromTop (ks);
        sendA.setBounds (knobs.removeFromLeft (knobs.getWidth() / 2).withSizeKeepingCentre (ks, ks));
        sendB.setBounds (knobs.withSizeKeepingCentre (ks, ks));
        auto caps = r.removeFromTop (11);
        sendCaptionA = caps.removeFromLeft (caps.getWidth() / 2);
        sendCaptionB = caps;
        r.removeFromTop (2);
    }

    // zona del fader (argentata): pan e M/S/fase in alto, poi fader e misuratore
    faderZone = juce::Rectangle<int> (1, r.getY(), getWidth() - 2, nameplate.getY() - r.getY());
    r.removeFromTop (3);
    if (track)
    {
        if (level < 2)
        {
            pan.setBounds (r.removeFromTop (48).withSizeKeepingCentre (52, 48));
            panLabel = r.removeFromTop (10);
        }
        auto row = r.removeFromTop (22).reduced (0, 1);
        const int bw = (row.getWidth() - 8) / 3;
        muteBtn.setBounds (row.removeFromLeft (bw));
        row.removeFromLeft (4);
        soloBtn.setBounds (row.removeFromLeft (bw));
        row.removeFromLeft (4);
        invertBtn.setBounds (row);
        r.removeFromTop (2);
        matchBtn.setVisible (live->trackType.load() != TrackGuide);
        if (matchBtn.isVisible()) { matchBtn.setBounds (r.removeFromTop (20).reduced (0, 1)); r.removeFromTop (2); }
    }
    else if (aux)
    {
        muteBtn.setBounds (r.removeFromTop (24).reduced (4, 1));
        r.removeFromTop (2);
    }

    // stile console: fader a sinistra, vano del misuratore a destra con il valore del fader in fondo
    dbLabel.setVisible (false);
    const int mw = juce::jlimit (38, 48, (int) ((float) r.getWidth() * 0.46f));
    r.removeFromBottom (4);
    meter.setBounds (r.removeFromRight (mw));
    r.removeFromRight (2);
    {
        // il misuratore si disegna da solo lo sfondo argentato nel punto in cui sta: cosi' e' opaco
        auto at = [this] (int yy) { return silverHi.interpolatedWith (silverLo, juce::jlimit (0.0f, 1.0f, (float) (yy - faderZone.getY()) / (float) juce::jmax (1, faderZone.getHeight()))); };
        meter.setBackground (at (meter.getY()), at (meter.getBottom()));
    }
    if (master)   // riduzione del limiter a sinistra del fader: non copre la sua scala
    {
        r.removeFromLeft (4);
        grRect = r.removeFromLeft (12).withTrimmedTop (LevelMeter::readoutHeight + 4).withTrimmedBottom (20);
        r.removeFromLeft (2);
    }
    fader.setBounds (r);
}

//==============================================================================
LoudnessPanel::LoudnessPanel (Project& p, Loudness::Meter& m) : project (p), meter (m)
{
    const auto& list = Loudness::standards();
    for (size_t i = 0; i < list.size(); ++i) standard.addItem (juce::translate (list[i].name), (int) i + 1);
    standard.setSelectedId (project.loudnessStandard + 1, juce::dontSendNotification);
    standard.onChange = [this]
    {
        project.loudnessStandard = standard.getSelectedId() - 1;
        project.liveChanged();
        repaint();
    };
    addAndMakeVisible (standard);

    resetBtn.setTooltip (TRANS ("Azzera la misura integrata, il loudness range e i picchi"));
    resetBtn.onClick = [this] { meter.requestReset(); tpDb = -100.0f; integ = -100.0f; repaint(); };
    addAndMakeVisible (resetBtn);
    resetBtn.getProperties().set ("square", true);
    gateBtn.getProperties().set ("square", true);
    gateBtn.setClickingTogglesState (true);
    gateBtn.setTooltip (TRANS ("Misura dialogue-gated: il loudness integrato conta solo i blocchi in cui c'e' parlato (stima per banda 300-3400 Hz). Cambiando modo la misura riparte"));
    gateBtn.onClick = [this] { meter.dialogueGate = gateBtn.getToggleState(); meter.requestReset(); tpDb = -100.0f; integ = -100.0f; repaint(); };
    addAndMakeVisible (gateBtn);
    startTimerHz (15);
}

void LoudnessPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    r.removeFromTop (30);
    standard.setBounds (r.removeFromTop (26));
    r.removeFromTop (8);
    bigBox = r.removeFromTop (84);
    r.removeFromTop (8);
    barBox = r.removeFromTop (34);
    auto bottom = getLocalBounds().reduced (10).removeFromBottom (28);
    gateBtn.setBounds (bottom.removeFromRight (bottom.getWidth() / 2 - 3));
    bottom.removeFromRight (6);
    resetBtn.setBounds (bottom);
}

void LoudnessPanel::timerCallback()
{
    // l'indice dello standard puo' cambiare per una sessione appena caricata
    const int wanted = project.loudnessStandard + 1;
    if (standard.getSelectedId() != wanted) standard.setSelectedId (wanted, juce::dontSendNotification);

    const float tp = juce::Decibels::gainToDecibels (meter.truePeak.load(), -100.0f);
    const float nm = meter.momentary.load(), ns = meter.shortTerm.load(), ni = meter.integrated.load(), nl = meter.lra.load();
    if (nm != mom || ns != st || ni != integ || nl != lra || tp != tpDb)
    {
        mom = nm; st = ns; integ = ni; lra = nl; tpDb = tp;
        repaint();
    }
}

void LoudnessPanel::paint (juce::Graphics& g)
{
    drawConsoleModule (g, getLocalBounds().toFloat().reduced (1.0f, 0.0f), 30.0f);

    const auto& std_ = Loudness::standards()[(size_t) juce::jlimit (0, (int) Loudness::standards().size() - 1, project.loudnessStandard)];
    const bool hasTarget = project.loudnessStandard > 0;
    auto fmt = [] (float v) { return v <= -99.0f ? juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")) : juce::String (v, 1); };

    // valore integrato, colorato secondo la distanza dal target
    {
        const float dev = integ > -99.0f && hasTarget ? integ - (float) std_.target : 0.0f;
        juce::Colour c = text;
        if (hasTarget && integ > -99.0f)
            c = std::abs (dev) <= (float) std_.tolerance ? green : (std::abs (dev) <= (float) std_.tolerance + 1.5f ? yellow : accent);

        auto f = bigBox.toFloat();
        g.setColour (well);
        g.fillRoundedRectangle (f, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawHorizontalLine ((int) f.getY(), f.getX(), f.getRight());
        g.setColour (hasTarget && integ > -99.0f ? c.withAlpha (0.7f) : border);
        g.drawRoundedRectangle (f.reduced (0.5f), 2.0f, 1.0f);
        drawCaption (g, meter.dialogueGate.load() ? TRANS ("Integrato - solo parlato (LUFS)") + "  " + juce::String ((int) std::lround (meter.speechShare.load() * 100.0f)) + "%" : TRANS ("Integrato (LUFS)"), bigBox.withTrimmedLeft (12).withHeight (18).translated (0, 4), juce::Justification::centredLeft);
        g.setColour (c);
        g.setFont (mono (34.0f));
        g.drawText (fmt (integ), bigBox.withTrimmedTop (16).withTrimmedBottom (18), juce::Justification::centred);
        g.setFont (font (11.0f));
        g.setColour (dim);
        juce::String sub = TRANS ("nessun obiettivo");
        if (hasTarget)
            sub = TRANS ("obiettivo ") + juce::String (std_.target, 0) + " LUFS" + (integ > -99.0f ? "   " + juce::String (dev >= 0 ? "+" : "") + juce::String (dev, 1) + " LU" : juce::String());
        g.drawText (sub, bigBox.withTrimmedTop (bigBox.getHeight() - 20), juce::Justification::centred);
    }

    // barra del momentary con il target
    {
        auto f = barBox.toFloat().withTrimmedTop (14.0f);
        auto toX = [&f] (float lufs) { return f.getX() + juce::jlimit (0.0f, 1.0f, (lufs + 50.0f) / 45.0f) * f.getWidth(); };
        drawCaption (g, TRANS ("Momentaneo"), barBox.withHeight (13), juce::Justification::centredLeft);
        g.setColour (dim);
        g.setFont (mono (11.0f));
        g.drawText (fmt (mom), barBox.withHeight (13), juce::Justification::centredRight);

        g.setColour (well);
        g.fillRoundedRectangle (f, 2.0f);
        if (hasTarget)
        {
            g.setColour (green.withAlpha (0.22f));
            g.fillRect (juce::Rectangle<float> (toX ((float) (std_.target - std_.tolerance)), f.getY(), toX ((float) (std_.target + std_.tolerance)) - toX ((float) (std_.target - std_.tolerance)), f.getHeight()));
        }
        if (mom > -99.0f)
        {
            const float x = toX (mom);
            g.setGradientFill (juce::ColourGradient (green, f.getX(), 0.0f, accent, f.getRight(), 0.0f, false));
            g.fillRect (juce::Rectangle<float> (f.getX(), f.getY() + 2.0f, x - f.getX(), f.getHeight() - 4.0f));
        }
        if (hasTarget)
        {
            g.setColour (text);
            g.fillRect (toX ((float) std_.target) - 0.75f, f.getY() - 1.0f, 1.5f, f.getHeight() + 2.0f);
        }
        g.setColour (dim.withAlpha (0.7f));
        g.setFont (font (8.5f));
        for (float v : { -40.0f, -30.0f, -20.0f, -10.0f })
            g.drawText (juce::String ((int) v), juce::Rectangle<float> (toX (v) - 10.0f, f.getBottom() - 0.0f, 20.0f, 10.0f).toNearestInt(), juce::Justification::centred);
    }

    // righe: short-term, LRA, true peak
    auto rows = getLocalBounds().reduced (12);
    rows.removeFromTop (30 + 26 + 8 + 84 + 8 + 34 + 12);
    auto row = [&] (const juce::String& label, const juce::String& value, juce::Colour c)
    {
        auto r = rows.removeFromTop (24);
        drawCaption (g, label, r.withTrimmedRight (90), juce::Justification::centredLeft);
        const auto box = r.removeFromRight (84).reduced (0, 2).toFloat();   // valore in una casella incassata, come un display della console
        g.setColour (well);
        g.fillRoundedRectangle (box, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.drawHorizontalLine ((int) box.getY(), box.getX(), box.getRight());
        g.setColour (c);
        g.setFont (mono (14.0f));
        g.drawText (value, box.toNearestInt().withTrimmedRight (6), juce::Justification::centredRight);
    };
    row (TRANS ("Short-term (LUFS)"), fmt (st), text);
    row (TRANS ("Loudness range (LU)"), lra > 0.0f ? juce::String (lra, 1) : juce::String (juce::CharPointer_UTF8 ("--")), text);
    const bool tpOver = hasTarget && tpDb > (float) std_.ceiling;
    row (TRANS ("True peak (dBTP)"), fmt (tpDb), tpOver ? accent : (tpDb > -1.0f ? yellow : text));
    if (hasTarget)
    {
        g.setColour (dim);
        g.setFont (font (10.0f));
        g.drawFittedText (juce::translate (std_.detail), rows.removeFromTop (60).reduced (0, 4), juce::Justification::topLeft, 4);
    }
}

//==============================================================================
MixerView::MixerView (Project& p, PluginHost& h, Loudness::Meter& lm, SpectrumView::Reader rd, std::function<double()> sr)
    : project (p), host (h), loudnessPanel (p, lm), spectrum (std::move (rd), std::move (sr))
{
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);
    masterStrip = std::make_unique<ChannelStrip> (project, host, project.getSession().master, -1, true);
    addAndMakeVisible (*masterStrip);
    addAndMakeVisible (loudnessPanel);
    addChildComponent (spectrum);
    for (auto* t : { &tabLoud, &tabSpec })
    {
        t->setClickingTogglesState (false);
        t->setColour (juce::TextButton::buttonOnColourId, yellow);
        t->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        t->getProperties().set ("square", true);
        addAndMakeVisible (*t);
    }
    tabLoud.onClick = [this] { showAnalysis (false); };
    tabSpec.onClick = [this] { showAnalysis (true); };
    showAnalysis (false);
    for (int k = 0; k < 2; ++k) makeAux (k);
    for (int k = 0; k < Session::kNumGroups; ++k) makeGroup (k);
    project.addChangeListener (this);
    rebuild();
    startTimerHz (30);
}

void MixerView::makeGroup (int k)
{
    if (groupStrips[k] != nullptr) content.removeChildComponent (groupStrips[k].get());
    groupStrips[k] = std::make_unique<ChannelStrip> (project, host, project.getSession().group[(size_t) k], -10 - k, false, true);
    groupStrips[k]->setInfo (groupBusName (k), juce::Colour (0xffb58cff), false);
    content.addAndMakeVisible (*groupStrips[k]);
}

void MixerView::makeAux (int k)
{
    if (auxStrips[k] != nullptr) removeChildComponent (auxStrips[k].get());
    auxStrips[k] = std::make_unique<ChannelStrip> (project, host, project.getSession().aux[(size_t) k], -2 - k, false, true);
    auxStrips[k]->setInfo (k == 0 ? TRANS ("FX A") : TRANS ("FX B"), juce::Colour (0xff4aa8c9), false);
    addAndMakeVisible (*auxStrips[k]);
}

MixerView::~MixerView() { project.removeChangeListener (this); }

void MixerView::openEq (int trackId)
{
    auto* t = project.findTrack (trackId);
    if (t == nullptr) return;
    for (auto& w : eqWindows)
        if (w.first == t->live) { w.second->setName (t->name + TRANS (" - EQ e compressore")); w.second->toFront (true); return; }

    auto live = t->live;
    juce::Component::SafePointer<MixerView> safe (this);
    auto win = std::make_unique<EqWindow> (t->name + TRANS (" - EQ e compressore"), [safe, live]
    {
        juce::MessageManager::callAsync ([safe, live]
        {
            if (safe == nullptr) return;
            auto& v = safe->eqWindows;
            v.erase (std::remove_if (v.begin(), v.end(), [&live] (auto& w) { return w.first == live; }), v.end());
        });
    });
    win->setContentOwned (new EqEditor (project, live, [this] { return project.getSampleRate(); }), true);
    win->centreAroundComponent (this, win->getWidth(), win->getHeight());
    win->setVisible (true);
    eqWindows.emplace_back (live, std::move (win));
}

void MixerView::showAnalysis (bool spec)
{
    loudnessPanel.setVisible (! spec);
    spectrum.setVisible (spec);
    tabLoud.setToggleState (! spec, juce::dontSendNotification);
    tabSpec.setToggleState (spec, juce::dontSendNotification);
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (border);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());
}

void MixerView::resized()
{
    auto r = getLocalBounds().withTrimmedTop (1);
    masterStrip->setBounds (r.removeFromRight (stripW + 24).reduced (2));   // piu' largo: fader, riduzione del limiter e misuratore senza sovrapporsi
    const auto analysis = r.removeFromRight (344).reduced (2);
    loudnessPanel.setBounds (analysis);
    spectrum.setBounds (analysis);
    auto tabs = analysis.withHeight (28).withTrimmedTop (5).reduced (12, 1);
    tabLoud.setBounds (tabs.removeFromLeft (tabs.getWidth() / 2 - 2));
    tabSpec.setBounds (tabs.withTrimmedLeft (4));
    for (int k = 1; k >= 0; --k) auxStrips[k]->setBounds (r.removeFromRight (stripW + 4).reduced (2));
    viewport.setBounds (r);
    const int h = r.getHeight() - viewport.getScrollBarThickness();
    const auto& allTracks = project.getSession().tracks;
    int visibleStrips = 0;
    for (size_t i = 0; i < strips.size(); ++i) if (! (i < allTracks.size() && allTracks[i].hidden)) ++visibleStrips;
    hiddenSignature = computeHiddenSignature();
    const int groupX = visibleStrips * stripW + 16;   // i bus di gruppo seguono le tracce, separati da uno spazio
    int shown = 0;
    groupUseMask = 0;
    for (int k = 0; k < Session::kNumGroups; ++k)
    {
        const bool used = groupInUse (k);
        groupStrips[k]->setVisible (used);
        if (! used) continue;
        groupUseMask |= 1 << k;
        groupStrips[k]->setBounds (groupX + shown++ * stripW, 0, stripW, h);
    }
    content.setSize (juce::jmax (r.getWidth(), groupX + shown * stripW + 8), h);
    int sx = 4;
    for (size_t i = 0; i < strips.size(); ++i)
    {
        const bool hide = i < allTracks.size() && allTracks[i].hidden;   // le tracce nascoste nella timeline sparisce anche dal mixer
        strips[i]->setVisible (! hide);
        if (hide) continue;
        strips[i]->setBounds (sx, 0, stripW, h);
        sx += stripW;
    }
}

unsigned MixerView::computeHiddenSignature() const
{
    unsigned sig = 0;
    const auto& t = project.getSession().tracks;
    for (size_t i = 0; i < t.size(); ++i) if (t[i].hidden) sig = sig * 31u + (unsigned) i + 1u;
    return sig;
}

bool MixerView::groupInUse (int k) const
{
    const auto& s = project.getSession();
    for (auto& t : s.tracks) if (t.live->outBus.load() == k + 1) return true;
    const auto& g = s.group[(size_t) k];
    if (std::abs (g->volumeDb.load()) > 0.01f || g->mute.load() || g->solo.load() || ! g->pending.empty()) return true;
    const auto chain = g->getChain();
    return chain != nullptr && ! chain->slots.empty();
}

void MixerView::rebuild()
{
    strips.clear();
    for (auto& gs : groupStrips) if (gs != nullptr) content.removeChildComponent (gs.get());   // restano di proprieta' di MixerView
    content.removeAllChildren();
    for (auto& gs : groupStrips) if (gs != nullptr) content.addAndMakeVisible (*gs);
    for (auto& t : project.getSession().tracks)
    {
        auto s = std::make_unique<ChannelStrip> (project, host, t.live, t.id, false);
        s->onEq = [this, id = t.id] { openEq (id); };
        s->onMatch = [this, id = t.id] { if (onMatchRequest) onMatchRequest (id); };
        content.addAndMakeVisible (*s);
        strips.push_back (std::move (s));
    }
    resized();
}

void MixerView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // le strip vanno ricostruite se cambiano le tracce o gli oggetti live (nuova sessione, undo di una cancellazione...)
    const auto& tracks = project.getSession().tracks;
    bool same = strips.size() == tracks.size();
    for (size_t i = 0; same && i < tracks.size(); ++i)
        same = strips[i]->trackId == tracks[i].id && strips[i]->getLive() == tracks[i].live;
    if (! same) rebuild();
    else if (computeHiddenSignature() != hiddenSignature) resized();
    eqWindows.erase (std::remove_if (eqWindows.begin(), eqWindows.end(), [&tracks] (auto& w)
    {
        for (auto& t : tracks) if (t.live == w.first) return false;
        return true;   // la traccia non c'e' piu': si chiude il suo equalizzatore
    }), eqWindows.end());

    if (masterStrip->getLive() != project.getSession().master)
    {
        removeChildComponent (masterStrip.get());
        masterStrip = std::make_unique<ChannelStrip> (project, host, project.getSession().master, -1, true);
        addAndMakeVisible (*masterStrip);
        resized();
    }

    for (int k = 0; k < 2; ++k)
    {
        if (auxStrips[k]->getLive() != project.getSession().aux[(size_t) k]) { makeAux (k); resized(); }
        auxStrips[k]->syncFromLive();
    }
    for (int k = 0; k < Session::kNumGroups; ++k)
    {
        if (groupStrips[k]->getLive() != project.getSession().group[(size_t) k]) { makeGroup (k); resized(); }
        groupStrips[k]->syncFromLive();
    }
    {
        int mask = 0;
        for (int k = 0; k < Session::kNumGroups; ++k) if (groupInUse (k)) mask |= 1 << k;
        if (mask != groupUseMask) resized();   // un bus compare quando una traccia ci viene instradata e sparisce quando non serve piu'
    }
    masterStrip->syncFromLive();
    for (size_t i = 0; i < strips.size() && i < tracks.size(); ++i)
    {
        strips[i]->setInfo (tracks[i].name, tracks[i].colour, project.isTrackSelected (tracks[i].id));
        strips[i]->setBadge (tracks[i].image, tracks[i].icon);
        strips[i]->syncFromLive();
    }
}

void MixerView::resetPeaks()
{
    for (auto& s : strips) s->resetPeak();
    for (auto& a : auxStrips) a->resetPeak();
    for (auto& a : groupStrips) a->resetPeak();
    masterStrip->resetPeak();
}

void MixerView::timerCallback()
{
    // con l'automazione attiva i fader seguono la curva durante la riproduzione
    if (project.isPlayingFn && project.isPlayingFn())
    {
        const auto pos = project.positionFn();
        const auto& tracks = project.getSession().tracks;
        for (size_t i = 0; i < strips.size() && i < tracks.size(); ++i)
        {
            const auto& t = tracks[i];
            if (t.live->autoMode.load() == 0) continue;
            if (! t.volAuto.empty()) strips[i]->showAutomatedVolume (evalAutomationDb (t.volAuto, pos));
            if (! t.panAuto.empty()) strips[i]->showAutomatedPan (evalAutomationDb (t.panAuto, pos));
            if (! t.sendAAuto.empty()) strips[i]->showAutomatedSend (0, evalAutomationDb (t.sendAAuto, pos));
            if (! t.sendBAuto.empty()) strips[i]->showAutomatedSend (1, evalAutomationDb (t.sendBAuto, pos));
        }
    }
    for (auto& s : strips) s->updateMeter();
    for (auto& a : auxStrips) a->updateMeter();
    for (auto& a : groupStrips) a->updateMeter();
    masterStrip->updateMeter();
}

} // namespace fc
