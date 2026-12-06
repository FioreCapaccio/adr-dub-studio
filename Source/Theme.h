#pragma once

#include <JuceHeader.h>
#include "Lang.h"

namespace fc::theme
{
// superfici
// stile "console": grigi antracite, zona fader argentata, accenti giallo-arancio
inline juce::Colour bg        { 0xff2b2e32 };
inline juce::Colour panel     { 0xff3a3d42 };
inline juce::Colour panelHi   { 0xff4c5057 };
inline juce::Colour panelTop  { 0xff44484e };
inline juce::Colour lane      { 0xff303338 };
inline juce::Colour laneAlt   { 0xff35383d };
inline juce::Colour grid      { 0xff41454b };
inline juce::Colour border    { 0xff1e2023 };
// testo
inline juce::Colour text      { 0xffe0e2e4 };
inline juce::Colour dim       { 0xff9a9ea5 };
// accenti: il rosso e' riservato a registrazione e testina, il blu agli stati attivi
inline juce::Colour accent    { 0xffff5a47 };
inline juce::Colour blue      { 0xff4a90d9 };
inline juce::Colour playhead  { 0xffff4136 };
inline juce::Colour green     { 0xff4cd27a };
inline juce::Colour yellow    { 0xfff2b53c };
inline juce::Colour muteCol   { 0xff4a90d9 };
inline juce::Colour soloCol   { 0xfff2b53c };

// derivati dalla palette (ricalcolati da apply()): fondi incassati, controlli in rilievo, manopole, cursori, popup
inline juce::Colour well        { 0xff08090b };   // sfondo incassato (misuratori, caselle di valore, aree scure)
inline juce::Colour raised      { 0xff23262c };   // corpo di piccoli controlli e tasti spenti
inline juce::Colour raisedHi    { 0xff2b2f37 };
inline juce::Colour knobHi      { 0xff3a3e46 };   // gradiente delle manopole e delle impugnature
inline juce::Colour knobLo      { 0xff1a1c20 };
inline juce::Colour capHi       { 0xffeceef0 };   // cursore del fader (metallo chiaro)
inline juce::Colour capLo       { 0xff9ea2a7 };
// zona fader della console: pannello argentato, targhetta del nome chiara, inchiostro scuro per scritte su fondo chiaro
inline juce::Colour silverHi    { 0xffb2b2b2 };   // grigio neutro, come il pannello fader delle console
inline juce::Colour silverLo    { 0xff8c8c8c };
inline juce::Colour plate       { 0xffe6e7e9 };
inline juce::Colour ink         { 0xff1f2124 };
inline juce::Colour scrollThumb { 0xff4a505b };
inline juce::Colour popupBg     { 0xff1f2227 };
inline juce::Colour tooltipBg   { 0xff2a2e35 };
inline juce::Colour hilite      { 0xff8ab4ff };   // azzurro chiaro per selezioni e contorni attivi

inline juce::Colour trackPalette[] = {
    juce::Colour (0xffe5584c), juce::Colour (0xffe9944a), juce::Colour (0xffe7c44a), juce::Colour (0xff6fbf73),
    juce::Colour (0xff4aa8c9), juce::Colour (0xff6f7be0), juce::Colour (0xffb36fd6), juce::Colour (0xffd66fa3)
};
constexpr int numPaletteColours = 8;

// carattere e grandezza dei testi scelti dall'utente (applyFonts)
inline float fontScale = 1.0f;
// il centesimo in piu' distingue un'altezza gia' scalata dal 15 esatto delle etichette senza font proprio (vedi getLabelFont)
inline float scaled (float h) { return fontScale == 1.0f ? h : h * fontScale + 0.01f; }

inline juce::Font font (float h, bool bold = false)
{
    return juce::Font (juce::FontOptions (scaled (h), bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font mono (float h)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), scaled (h), juce::Font::bold));
}

/** Casella di testo che segue la grandezza scelta (quella di JUCE nasce con un 14 fisso). */
struct TextBox : juce::TextEditor { TextBox() { setFont (font (14.0f)); } };

/** Modulo in stile console: corpo grigio squadrato, con una barra-titolo scura alta headH in cima (0 = senza). */
inline void drawConsoleModule (juce::Graphics& g, juce::Rectangle<float> b, float headH)
{
    g.setColour (panel);
    g.fillRect (b);
    if (headH > 0.0f)
    {
        g.setColour (well.interpolatedWith (panel, 0.35f));
        g.fillRect (b.withHeight (headH));
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawHorizontalLine ((int) (b.getY() + headH) - 1, b.getX(), b.getRight());
    }
    g.setColour (border);
    g.drawRect (b, 1.0f);
}

/** Vano incavato con una cornicetta in rilievo intorno (capsule della barra in alto, timecode): la cornice sta 3 px fuori da r. */
inline void drawRecessedPanel (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour top, juce::Colour bottom)
{
    const auto frame = r.expanded (3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));   // filo scuro intorno alla cornice
    g.drawRect (frame.expanded (1.0f), 1.0f);
    g.setGradientFill (juce::ColourGradient (panelHi.brighter (0.25f), 0.0f, frame.getY(), panel.darker (0.25f), 0.0f, frame.getBottom(), false));
    g.fillRect (frame);   // cornice: luce in alto, ombra in basso

    g.setGradientFill (juce::ColourGradient (top, 0.0f, r.getY(), bottom, 0.0f, r.getBottom(), false));
    g.fillRect (r);       // fondo del vano
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), 0.0f, r.getY(), juce::Colours::transparentBlack, 0.0f, r.getY() + 7.0f, false));
    g.fillRect (r.withHeight (7.0f));   // ombra interna dall'alto
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.35f), r.getX(), 0.0f, juce::Colours::transparentBlack, r.getX() + 5.0f, 0.0f, false));
    g.fillRect (r.withWidth (5.0f));    // e da sinistra
    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawHorizontalLine ((int) r.getBottom() - 1, r.getX(), r.getRight());   // luce sul bordo basso interno
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawRect (r, 1.0f);
}

/** Etichetta in maiuscolo piccolo, per titoli di sezione. */
inline void drawCaption (juce::Graphics& g, const juce::String& s, juce::Rectangle<int> r,
                         juce::Justification j = juce::Justification::centredLeft, juce::Colour c = dim)
{
    g.setColour (c);
    g.setFont (font (10.0f, true));
    g.drawText (s.toUpperCase(), r, j, true);
}

//==============================================================================
/** Pulsante con icona vettoriale (trasporto). */
/** Tasto in rilievo: ombra sotto, corpo a gradiente con riflesso in alto e bordo luminoso; premuto diventa incassato.
    'bounds' e' l'area del componente: il corpo lascia 2 px in basso per l'ombra. Ritorna l'area del corpo (dove stanno testo e icone). */
inline juce::Rectangle<float> draw3dButton (juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour base, float radius, bool on, bool down, juce::Colour edgeOn = juce::Colours::transparentBlack)
{
    radius = juce::jmin (radius, 1.5f);   // stile console: tutti i tasti dell'app sono rettangolari
    auto body = bounds.reduced (1.0f, 1.0f);
    body.removeFromBottom (2.0f);
    if (down) body = body.translated (0.0f, 1.0f);

    if (! down)   // ombra proiettata
    {
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.fillRoundedRectangle (body.translated (0.0f, 2.0f), radius);
    }

    const auto top = down ? base.darker (0.30f) : base.brighter (on ? 0.20f : 0.26f);
    const auto bottom = down ? base.brighter (0.04f) : base.darker (0.30f);
    g.setGradientFill (juce::ColourGradient (top, 0.0f, body.getY(), bottom, 0.0f, body.getBottom(), false));
    g.fillRoundedRectangle (body, radius);

    if (! down)   // riflesso sulla meta' alta
    {
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.12f), 0.0f, body.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), 0.0f, body.getCentreY(), false));
        g.fillRoundedRectangle (body.reduced (1.0f, 1.0f).withHeight (body.getHeight() * 0.5f), radius - 1.0f);
    }

    // bordo luminoso in alto (luce dall'alto), scuro in basso
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (down ? 0.05f : 0.34f), 0.0f, body.getY(),
                                             juce::Colours::black.withAlpha (down ? 0.5f : 0.35f), 0.0f, body.getBottom(), false));
    g.drawRoundedRectangle (body.reduced (0.5f), radius, 1.0f);
    if (on && ! edgeOn.isTransparent())
    {
        g.setColour (edgeOn.withAlpha (0.55f));
        g.drawRoundedRectangle (body.reduced (1.5f), radius - 1.0f, 1.0f);
    }
    return body;
}

class IconButton : public juce::Button
{
public:
    enum class Icon { Rewind, Play, Pause, Stop, Record };

    IconButton (Icon i, juce::Colour activeColour) : juce::Button ({}), icon (i), active (activeColour) {}

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();

        juce::Colour base = on ? active.darker (0.45f) : panelHi;
        if (over && ! down) base = base.brighter (0.10f);
        r = draw3dButton (g, getLocalBounds().toFloat(), base, 1.5f, on, down, active);   // tasti del trasporto rettangolari, come sulla console

        auto ir = r.withSizeKeepingCentre (r.getHeight() * 0.38f, r.getHeight() * 0.38f);
        juce::Colour ic = theme::text;
        if (icon == Icon::Record) ic = on ? juce::Colours::white : accent;
        else if (icon == Icon::Play || icon == Icon::Pause) ic = on ? active.brighter (0.5f) : theme::text;
        g.setColour (ic.withAlpha (isEnabled() ? 1.0f : 0.4f));

        juce::Path p;
        switch (icon)
        {
            case Icon::Play:
                p.addTriangle (ir.getX() + ir.getWidth() * 0.1f, ir.getY(), ir.getX() + ir.getWidth() * 0.1f, ir.getBottom(),
                               ir.getRight() + ir.getWidth() * 0.1f, ir.getCentreY());
                break;
            case Icon::Pause:
                p.addRectangle (ir.getX() + ir.getWidth() * 0.08f, ir.getY(), ir.getWidth() * 0.3f, ir.getHeight());
                p.addRectangle (ir.getX() + ir.getWidth() * 0.62f, ir.getY(), ir.getWidth() * 0.3f, ir.getHeight());
                break;
            case Icon::Stop:  p.addRoundedRectangle (ir, 1.5f); break;
            case Icon::Record: p.addEllipse (ir.expanded (ir.getWidth() * 0.05f)); break;
            case Icon::Rewind:
                p.addRectangle (ir.getX() - 1.0f, ir.getY(), ir.getWidth() * 0.18f, ir.getHeight());
                p.addTriangle (ir.getRight(), ir.getY(), ir.getRight(), ir.getBottom(), ir.getX() + ir.getWidth() * 0.28f, ir.getCentreY());
                break;
        }
        g.fillPath (p);
    }

private:
    Icon icon;
    juce::Colour active;
};

//==============================================================================
/** Insieme dei colori di base di un tema. Il valore predefinito e' il tema scuro dell'app. */
struct Palette
{
    juce::String name { "Scuro" };
    juce::Colour bg { 0xff2b2e32 }, panel { 0xff3a3d42 }, panelHi { 0xff4c5057 }, panelTop { 0xff44484e },
                 lane { 0xff303338 }, laneAlt { 0xff35383d }, grid { 0xff41454b }, border { 0xff1e2023 },
                 text { 0xffe0e2e4 }, dim { 0xff9a9ea5 }, accent { 0xffff5a47 }, blue { 0xff4a90d9 },
                 playhead { 0xffff4136 }, green { 0xff4cd27a }, yellow { 0xfff2b53c }, muteCol { 0xff4a90d9 }, soloCol { 0xfff2b53c };

    static Palette dark() { return {}; }
    static Palette light()
    {
        Palette p;
        p.name = "Chiaro";
        p.bg = juce::Colour (0xffcfd3da);      p.panel = juce::Colour (0xffe8eaee);   p.panelHi = juce::Colour (0xfff7f8fa);
        p.panelTop = juce::Colour (0xffeceef2); p.lane = juce::Colour (0xfff4f5f7);    p.laneAlt = juce::Colour (0xffeceef1);
        p.grid = juce::Colour (0xffd3d6dc);     p.border = juce::Colour (0xffb9bec7);  p.text = juce::Colour (0xff1b1e24);
        p.dim = juce::Colour (0xff5d6471);      p.accent = juce::Colour (0xffe03a28);  p.blue = juce::Colour (0xff2f6fe0);
        p.playhead = juce::Colour (0xffe02f26); p.green = juce::Colour (0xff1f9d55);   p.yellow = juce::Colour (0xffc98a00);
        p.muteCol = p.blue;                     p.soloCol = juce::Colour (0xffd9a100);
        return p;
    }
    static Palette highContrast()
    {
        Palette p;
        p.name = "Alto contrasto";
        p.bg = juce::Colour (0xff000000);      p.panel = juce::Colour (0xff0a0a0a);   p.panelHi = juce::Colour (0xff1a1a1a);
        p.panelTop = juce::Colour (0xff101010); p.lane = juce::Colour (0xff000000);    p.laneAlt = juce::Colour (0xff0a0a0a);
        p.grid = juce::Colour (0xff3a3a3a);     p.border = juce::Colour (0xff8a8a8a);  p.text = juce::Colour (0xffffffff);
        p.dim = juce::Colour (0xffc0c0c0);      p.accent = juce::Colour (0xffff4d3a);  p.blue = juce::Colour (0xff4da3ff);
        p.playhead = juce::Colour (0xffff3b30); p.green = juce::Colour (0xff3dff8a);   p.yellow = juce::Colour (0xffffe14d);
        p.muteCol = p.blue;                     p.soloCol = juce::Colour (0xffffe14d);
        return p;
    }

    /** Alto contrasto con superfici blu notte e accenti saturi (ciano, magenta, verde, giallo): testo bianco su fondi molto scuri. */
    static Palette highContrastColour()
    {
        Palette p;
        p.name = "Alto contrasto colorato";
        p.bg = juce::Colour (0xff04051a);      p.panel = juce::Colour (0xff0a1038);   p.panelHi = juce::Colour (0xff1a2478);
        p.panelTop = juce::Colour (0xff121a58); p.lane = juce::Colour (0xff060924);    p.laneAlt = juce::Colour (0xff0d1240);
        p.grid = juce::Colour (0xff2c3da6);     p.border = juce::Colour (0xff00d9ff);  p.text = juce::Colour (0xffffffff);
        p.dim = juce::Colour (0xffffd166);      p.accent = juce::Colour (0xffff2e93);  p.blue = juce::Colour (0xff00b8ff);
        p.playhead = juce::Colour (0xffff1744); p.green = juce::Colour (0xff00ff85);   p.yellow = juce::Colour (0xffffe600);
        p.muteCol = juce::Colour (0xff00b8ff);  p.soloCol = juce::Colour (0xffffe600);
        return p;
    }

    /** Copia dei colori attuali (i token vivi dell'app). */
    static Palette current();

    juce::var toVar() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("name", name);
        auto put = [o] (const char* k, juce::Colour c) { o->setProperty (k, c.toDisplayString (true)); };
        put ("bg", bg); put ("panel", panel); put ("panelHi", panelHi); put ("panelTop", panelTop); put ("lane", lane); put ("laneAlt", laneAlt);
        put ("grid", grid); put ("border", border); put ("text", text); put ("dim", dim); put ("accent", accent); put ("blue", blue);
        put ("playhead", playhead); put ("green", green); put ("yellow", yellow); put ("muteCol", muteCol); put ("soloCol", soloCol);
        return juce::var (o);
    }
    static Palette fromVar (const juce::var& v)
    {
        Palette p;
        if (! v.isObject()) return p;
        if (v.hasProperty ("name")) p.name = v["name"].toString();
        auto get = [&v] (const char* k, juce::Colour& c)
        {
            if (v.hasProperty (k)) c = juce::Colour::fromString (v[k].toString());
        };
        get ("bg", p.bg); get ("panel", p.panel); get ("panelHi", p.panelHi); get ("panelTop", p.panelTop); get ("lane", p.lane); get ("laneAlt", p.laneAlt);
        get ("grid", p.grid); get ("border", p.border); get ("text", p.text); get ("dim", p.dim); get ("accent", p.accent); get ("blue", p.blue);
        get ("playhead", p.playhead); get ("green", p.green); get ("yellow", p.yellow); get ("muteCol", p.muteCol); get ("soloCol", p.soloCol);
        return p;
    }
};

inline Palette Palette::current()
{
    Palette p;
    p.bg = theme::bg; p.panel = theme::panel; p.panelHi = theme::panelHi; p.panelTop = theme::panelTop; p.lane = theme::lane; p.laneAlt = theme::laneAlt;
    p.grid = theme::grid; p.border = theme::border; p.text = theme::text; p.dim = theme::dim; p.accent = theme::accent; p.blue = theme::blue;
    p.playhead = theme::playhead; p.green = theme::green; p.yellow = theme::yellow; p.muteCol = theme::muteCol; p.soloCol = theme::soloCol;
    return p;
}

class StudioLookAndFeel;
inline StudioLookAndFeel* currentLaf = nullptr;

//==============================================================================
class StudioLookAndFeel : public juce::LookAndFeel_V4
{
public:
    StudioLookAndFeel() { currentLaf = this; refreshColours(); }
    ~StudioLookAndFeel() override { if (currentLaf == this) currentLaf = nullptr; }

    /** Riassegna i colori standard di JUCE dai token del tema (dopo un cambio di tema). */
    void refreshColours()
    {
        setColour (juce::ResizableWindow::backgroundColourId, bg);
        setColour (juce::TextButton::buttonColourId, panelHi);
        setColour (juce::TextButton::buttonOnColourId, blue);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::Label::textColourId, text);
        setColour (juce::PopupMenu::backgroundColourId, popupBg);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, blue);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::AlertWindow::backgroundColourId, popupBg);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, border);
        setColour (juce::TextEditor::backgroundColourId, bg);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, border);
        setColour (juce::TextEditor::focusedOutlineColourId, blue);
        setColour (juce::ScrollBar::thumbColourId, scrollThumb);
        setColour (juce::DocumentWindow::backgroundColourId, bg);
        setColour (juce::TooltipWindow::backgroundColourId, tooltipBg);
        setColour (juce::ComboBox::backgroundColourId, well);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::outlineColourId, border);
        setColour (juce::ComboBox::arrowColourId, dim);
        setColour (juce::ComboBox::buttonColourId, panelHi);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, text);
        setColour (juce::ListBox::textColourId, text);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, border);
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, border);
    }

    // --- pulsanti ---------------------------------------------------------
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        const bool on = b.getToggleState();
        juce::Colour base = on ? b.findColour (juce::TextButton::buttonOnColourId) : b.findColour (juce::TextButton::buttonColourId);
        if (! b.isEnabled()) base = base.withMultipliedSaturation (0.4f).darker (0.2f);
        else if (over && ! down) base = base.brighter (0.10f);
        const float radius = (bool) b.getProperties().getWithDefault ("square", false) ? 1.5f : 6.0f;   // "square": tasti rettangolari (mixer)
        draw3dButton (g, b.getLocalBounds().toFloat(), base, radius, on, down && b.isEnabled(), base.brighter (0.5f));
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down) override
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                         .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        auto area = b.getLocalBounds().reduced (3, 0).withTrimmedBottom (2);
        if (down) area.translate (0, 1);
        g.drawFittedText (b.getButtonText(), area, juce::Justification::centred, 1);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
    {
        return font (juce::jmin (12.0f, (float) buttonHeight * 0.36f), true);
    }

    // --- testi che JUCE disegna con misure proprie: seguono la grandezza scelta
    static juce::Font grow (juce::Font f) { return f.withHeight (scaled (f.getHeight())); }
    juce::Font getLabelFont (juce::Label& l) override { const auto f = l.getFont(); return f.getHeight() == 15.0f ? grow (f) : f; }   // 15 = etichetta senza font proprio
    juce::Font getPopupMenuFont() override { return grow (LookAndFeel_V4::getPopupMenuFont()); }
    juce::Font getComboBoxFont (juce::ComboBox& b) override { return grow (LookAndFeel_V4::getComboBoxFont (b)); }
    juce::Font getSliderPopupFont (juce::Slider& s) override { return grow (LookAndFeel_V4::getSliderPopupFont (s)); }
    juce::Font getAlertWindowTitleFont() override { return grow (LookAndFeel_V4::getAlertWindowTitleFont()); }
    juce::Font getAlertWindowMessageFont() override { return grow (LookAndFeel_V4::getAlertWindowMessageFont()); }
    juce::Font getAlertWindowFont() override { return grow (LookAndFeel_V4::getAlertWindowFont()); }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool down) override
    {
        const float size = juce::jmin (scaled (15.0f), (float) b.getHeight() * 0.85f), tick = juce::jmin (size * 1.1f, (float) b.getHeight() - 2.0f);
        drawTickBox (g, b, 4.0f, ((float) b.getHeight() - tick) * 0.5f, tick, tick, b.getToggleState(), b.isEnabled(), over, down);
        g.setColour (b.findColour (juce::ToggleButton::textColourId).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
        g.setFont (juce::FontOptions (size));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (juce::roundToInt (tick) + 10).withTrimmedRight (2), juce::Justification::centredLeft, 10);
    }

    static juce::TextLayout tooltipLayout (const juce::String& tip, juce::Colour c)
    {
        juce::AttributedString s;
        s.setJustification (juce::Justification::centred);
        s.append (tip, font (13.0f, true), c);
        juce::TextLayout t;
        t.createLayoutWithBalancedLineLengths (s, 400.0f * fontScale);
        return t;
    }
    juce::Rectangle<int> getTooltipBounds (const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        const auto t = tooltipLayout (tip, juce::Colours::black);
        const int w = (int) (t.getWidth() + 14.0f), h = (int) (t.getHeight() + 6.0f);
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24, pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h).constrainedWithin (parent);
    }
    void drawTooltip (juce::Graphics& g, const juce::String& tip, int width, int height) override
    {
        const juce::Rectangle<float> r (0.0f, 0.0f, (float) width, (float) height);
        g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (findColour (juce::TooltipWindow::outlineColourId));
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
        tooltipLayout (tip, findColour (juce::TooltipWindow::textColourId)).draw (g, r);
    }

    // --- barre di scorrimento ----------------------------------------------
    int getDefaultScrollbarWidth() override { return 12; }

    void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool down) override
    {
        g.setColour (well);
        g.fillRect (x, y, w, h);
        juce::Rectangle<float> thumb = vertical ? juce::Rectangle<float> ((float) x + 3.0f, (float) thumbStart, (float) w - 6.0f, (float) thumbSize)
                                                : juce::Rectangle<float> ((float) thumbStart, (float) y + 3.0f, (float) thumbSize, (float) h - 6.0f);
        g.setColour (scrollThumb.brighter (down ? 0.3f : over ? 0.15f : 0.0f));
        g.fillRoundedRectangle (thumb, 3.0f);
    }

    // --- fader e manopole ---------------------------------------------------
    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                           float minPos, float maxPos, juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearVertical)
        {
            LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, minPos, maxPos, style, s);
            return;
        }

        const bool onLight = (bool) s.getProperties().getWithDefault ("onLight", false);   // fader sul pannello argentato della console
        if (onLight) { drawConsoleFader (g, x, y, width, height, sliderPos, s); return; }
        // nel mixer il binario sta a sinistra, cosi' i numeri della scala non finiscono sotto il misuratore
        const float cx = (float) x + (onLight ? juce::jmin ((float) width * 0.5f, 19.0f) : (float) width * 0.5f);
        const juce::Colour tickCol = onLight ? ink.withAlpha (0.75f) : dim, zeroCol = onLight ? ink : text;
        // binario incassato: fessura scura con ombra interna in alto e luce sul bordo basso / destro
        const juce::Rectangle<float> slot (cx - 3.5f, (float) y - 2.0f, 7.0f, (float) height + 4.0f);
        g.setColour (juce::Colours::white.withAlpha (onLight ? 0.45f : 0.08f));
        g.drawRoundedRectangle (slot.translated (0.5f, 1.0f), 2.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.85f));
        g.fillRoundedRectangle (slot, 2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::black, cx, slot.getY(), well.brighter (0.15f), cx, slot.getY() + 10.0f, false));
        g.fillRoundedRectangle (slot.reduced (1.0f), 1.5f);

        // parte "piena" del canale, dal fondo alla posizione del cursore
        g.setColour (blue.withAlpha (0.55f));
        g.fillRoundedRectangle (cx - 1.5f, sliderPos, 3.0f, (float) (y + height) - sliderPos, 1.5f);

        // per gli slider a un solo valore minPos/maxPos coincidono con sliderPos: la scala si ricava dalla geometria
        auto yOf = [&] (float db) { return (float) y + (1.0f - (float) s.valueToProportionOfLength ((double) db)) * (float) height; };

        // tacche minori (ogni dB nella zona utile, poi piu' rade)
        static const float minors[] = { 5, 4, 3, 2, 1, -1, -2, -3, -4, -6, -7, -8, -9, -12, -14, -16, -18, -25, -35, -45, -55, -70 };
        float lastY = -1000.0f;
        g.setColour (tickCol.withAlpha (0.45f));
        for (float db : minors)
        {
            const float ty = yOf (db);
            if (std::abs (ty - lastY) < 3.0f) continue;
            lastY = ty;
            g.drawHorizontalLine ((int) ty, cx - 8.0f, cx - 5.5f);
            g.drawHorizontalLine ((int) ty, cx + 5.5f, cx + 8.0f);
        }

        // tacche maggiori con etichetta: in ordine di priorita', saltando quelle troppo vicine
        struct Major { float db; const char* label; };
        static const Major majors[] = { { 0.0f, "0" }, { 6.0f, "+6" }, { -10.0f, "-10" }, { -20.0f, "-20" }, { -40.0f, "-40" }, { -5.0f, "-5" },
                                        { -30.0f, "-30" }, { -15.0f, "-15" }, { -60.0f, "-60" }, { -50.0f, "-50" } };
        std::vector<float> placed;
        g.setFont (font (9.0f, true));
        auto drawMajor = [&] (float ty, const juce::String& label, bool zero)
        {
            g.setColour (zero ? zeroCol.withAlpha (0.95f) : tickCol.withAlpha (0.85f));
            g.drawHorizontalLine ((int) ty, cx - 12.0f, cx - 5.5f);
            g.drawHorizontalLine ((int) ty, cx + 5.5f, cx + 12.0f);
            g.setColour (zero ? zeroCol : tickCol);
            g.drawText (label, (int) cx + 13, (int) ty - 6, 24, 12, juce::Justification::centredLeft);
        };
        const float bottomY = yOf (-80.0f);
        for (auto& m : majors)
        {
            const float ty = yOf (m.db);
            bool clash = std::abs (ty - bottomY) < 11.0f;
            for (float p : placed) clash = clash || std::abs (ty - p) < 11.0f;
            if (clash) continue;
            placed.push_back (ty);
            drawMajor (ty, m.label, m.db == 0.0f);
        }
        drawMajor (bottomY, juce::String (juce::CharPointer_UTF8 ("-\xe2\x88\x9e")), false);

        // cursore
        const float capW = 32.0f, capH = 20.0f;
        juce::Rectangle<float> cap (cx - capW * 0.5f, sliderPos - capH * 0.5f, capW, capH);
        for (int k = 3; k >= 1; --k)   // ombra morbida sotto il cursore (a strati, senza sfocatura: costa poco)
        {
            g.setColour (juce::Colours::black.withAlpha (0.10f * (float) (4 - k)));
            g.fillRoundedRectangle (cap.expanded ((float) k * 0.8f).translated (0.0f, (float) k * 1.4f + 1.0f), 3.0f);
        }
        g.setGradientFill (juce::ColourGradient (capHi, cap.getX(), cap.getY(),
                                                 capLo, cap.getX(), cap.getBottom(), false));
        g.fillRoundedRectangle (cap, 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.7f));   // spigolo alto illuminato
        g.drawHorizontalLine ((int) cap.getY() + 1, cap.getX() + 2.0f, cap.getRight() - 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawRoundedRectangle (cap, 2.0f, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        for (int i = -1; i <= 1; i += 2)
            g.drawHorizontalLine ((int) (cap.getCentreY () + (float) i * 4.5f), cap.getX() + 4.0f, cap.getRight() - 4.0f);
        g.setColour (ink);
        g.fillRect (cap.getX() + 3.0f, cap.getCentreY() - 1.0f, cap.getWidth() - 6.0f, 2.0f);
    }

    // il cursore cromato e' alto 44 px: la corsa del fader lascia 25 px sopra e sotto, cosi' non viene tagliato
    int getSliderThumbRadius (juce::Slider& s) override
    {
        if ((bool) s.getProperties().getWithDefault ("onLight", false) && s.getSliderStyle() == juce::Slider::LinearVertical) return 25;
        return LookAndFeel_V4::getSliderThumbRadius (s);
    }

    /** Fader in stile console: binario nero sottile a sinistra, scala accanto (0 in alto, -inf in fondo con la staffa),
        cursore cromato alto. */
    static void drawConsoleFader (juce::Graphics& g, int x, int y, int width, int height, float sliderPos, juce::Slider& s)
    {
        const float cx = (float) x + juce::jmin ((float) width * 0.5f, 15.0f);
        auto yOf = [&] (float db) { return (float) y + (1.0f - (float) s.valueToProportionOfLength ((double) db)) * (float) height; };

        // binario: fessura nera con riflesso sul bordo destro
        const juce::Rectangle<float> slot (cx - 2.5f, (float) y - 4.0f, 5.0f, (float) height + 8.0f);
        g.setColour (juce::Colours::black.withAlpha (0.9f));
        g.fillRoundedRectangle (slot, 2.5f);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawVerticalLine ((int) slot.getRight(), slot.getY() + 2.0f, slot.getBottom() - 2.0f);

        // scala: trattino e numero (senza segno sotto lo zero, come sulle console)
        struct Mark { float db; const char* t; };
        static const Mark marks[] = { { 12.0f, "12" }, { 6.0f, "6" }, { 0.0f, "0" }, { -6.0f, "6" }, { -12.0f, "12" }, { -20.0f, "20" }, { -32.0f, "32" }, { -56.0f, "56" } };
        g.setFont (font (10.0f));
        float lastY = -100.0f;
        for (auto& m : marks)
        {
            const float ty = yOf (m.db);
            if (std::abs (ty - lastY) < 11.0f) continue;
            lastY = ty;
            g.setColour (ink.withAlpha (0.9f));
            g.fillRect (cx + 11.0f, ty - 0.6f, 4.0f, 1.2f);   // trattino, poi il numero
            g.drawText (m.t, juce::Rectangle<float> (cx + 18.0f, ty - 6.0f, 20.0f, 12.0f).toNearestInt(), juce::Justification::centredLeft, false);
        }
        // fondo scala: -inf con la staffa che parte dal binario
        const float by = (float) (y + height) + 2.0f;
        g.setColour (ink.withAlpha (0.85f));
        g.drawVerticalLine ((int) cx, slot.getBottom(), by + 5.0f);
        g.drawHorizontalLine ((int) (by + 5.0f), cx, cx + 14.0f);
        g.fillRect (cx + 11.0f, by - 0.6f, 4.0f, 1.2f);
        g.setFont (font (13.0f, true));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x9e")), juce::Rectangle<float> (cx + 18.0f, by - 8.0f, 20.0f, 16.0f).toNearestInt(), juce::Justification::centredLeft, false);

        // cursore cromato: ombra a strati, corpo con riflessi verticali e una gola scura al centro
        const float capW = 22.0f, capH = 44.0f;   // stretto e alto, angoli netti
        const juce::Rectangle<float> cap (cx - capW * 0.5f, sliderPos - capH * 0.5f, capW, capH);
        for (int k = 3; k >= 1; --k)
        {
            g.setColour (juce::Colours::black.withAlpha (0.15f * (float) (4 - k)));   // ombra marcata verso destra e in basso
            g.fillRoundedRectangle (cap.expanded ((float) k * 0.7f).translated ((float) k * 1.6f + 1.0f, (float) k * 1.6f + 1.0f), 1.0f);
        }
        // cromo: parte alta chiara, fascia scura incavata al centro con un filo di luce, parte bassa chiara che scurisce sul fondo
        juce::ColourGradient chrome (juce::Colour (0xffe9e9e9), 0.0f, cap.getY(), juce::Colour (0xff858585), 0.0f, cap.getBottom(), false);
        chrome.addColour (0.10, juce::Colour (0xffffffff));
        chrome.addColour (0.32, juce::Colour (0xffcfcfcf));
        chrome.addColour (0.40, juce::Colour (0xff8a8a8a));
        chrome.addColour (0.47, juce::Colour (0xff3c3c3c));
        chrome.addColour (0.51, juce::Colour (0xfff4f4f4));
        chrome.addColour (0.55, juce::Colour (0xff6a6a6a));
        chrome.addColour (0.64, juce::Colour (0xffcdcdcd));
        chrome.addColour (0.86, juce::Colour (0xfff2f2f2));
        g.setGradientFill (chrome);
        g.fillRoundedRectangle (cap, 1.0f);
        juce::ColourGradient side (juce::Colours::black.withAlpha (0.28f), cap.getX(), 0.0f, juce::Colours::black.withAlpha (0.38f), cap.getRight(), 0.0f, false);
        side.addColour (0.30, juce::Colours::transparentBlack);
        side.addColour (0.62, juce::Colours::transparentBlack);
        g.setGradientFill (side);   // bordi laterali piu' scuri: sembra un cilindro
        g.fillRoundedRectangle (cap, 1.0f);
        g.setColour (juce::Colours::black.withAlpha (0.75f));
        g.drawRoundedRectangle (cap, 1.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.drawHorizontalLine ((int) cap.getY() + 1, cap.getX() + 1.5f, cap.getRight() - 1.5f);
    }

    /** Manopola graduata. Proprieta' opzionali dello Slider: "ticks" (numero di tacche, default 11), "majorEvery" (default 5),
        "lblMin" / "lblMax" (etichette agli estremi), "centered" (l'arco parte dal centro, come per il pan). */
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                           float startAngle, float endAngle, juce::Slider& s) override
    {
        auto full = juce::Rectangle<int> (x, y, width, height).toFloat();
        const int nTicks = juce::jmax (2, (int) s.getProperties().getWithDefault ("ticks", 11));
        const int majorEvery = juce::jmax (1, (int) s.getProperties().getWithDefault ("majorEvery", 5));
        const bool centered = (bool) s.getProperties().getWithDefault ("centered", false);
        const juce::String lblMin = s.getProperties().getWithDefault ("lblMin", "").toString();
        const juce::String lblMax = s.getProperties().getWithDefault ("lblMax", "").toString();
        const juce::Colour tickCol = (bool) s.getProperties().getWithDefault ("onLight", false) ? ink.withAlpha (0.8f) : dim;

        const bool hasLabels = lblMin.isNotEmpty() || lblMax.isNotEmpty();
        auto knobArea = full.reduced (2.0f);
        if (hasLabels) knobArea.removeFromBottom (9.0f);
        const float R = juce::jmin (knobArea.getWidth(), knobArea.getHeight()) * 0.5f;
        const auto centre = knobArea.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float mid = startAngle + 0.5f * (endAngle - startAngle);
        const float lo = centered ? juce::jmin (mid, angle) : startAngle;
        const float hi = centered ? juce::jmax (mid, angle) : angle;

        // tacche
        for (int i = 0; i < nTicks; ++i)
        {
            const float a = startAngle + (float) i / (float) (nTicks - 1) * (endAngle - startAngle);
            const bool major = (i % majorEvery) == 0 || i == nTicks - 1;
            const bool lit = s.isEnabled() && a >= lo - 0.001f && a <= hi + 0.001f && (centered ? true : a <= angle + 0.001f);
            const float r1 = R - (major ? 5.0f : 3.0f), r2 = R;
            const float sa = std::sin (a), ca = -std::cos (a);   // 0 rad = in alto
            const juce::Colour litCol = s.getProperties().contains ("accent") ? juce::Colour ((juce::uint32) (juce::int64) s.getProperties()["accent"]) : blue;
            g.setColour (lit ? litCol : (major ? tickCol : tickCol.withAlpha (0.55f)));
            g.drawLine (centre.x + r1 * sa, centre.y + r1 * ca, centre.x + r2 * sa, centre.y + r2 * ca, major ? 1.6f : 1.0f);
        }

        // corpo: ombra a strati sotto, anello in rilievo (luce dall'alto), calotta con riflesso
        const float rBody = R - 8.0f;
        for (int k = 3; k >= 1; --k)
        {
            const float rr = rBody + (float) k * 0.9f;
            g.setColour (juce::Colours::black.withAlpha (0.12f * (float) (4 - k)));
            g.fillEllipse (centre.x - rr, centre.y - rr + (float) k * 1.2f + 1.0f, rr * 2.0f, rr * 2.0f);
        }
        g.setGradientFill (juce::ColourGradient (knobHi.brighter (0.5f), centre.x, centre.y - rBody,
                                                 knobLo.darker (0.4f), centre.x, centre.y + rBody, false));
        g.fillEllipse (centre.x - rBody, centre.y - rBody, rBody * 2.0f, rBody * 2.0f);
        const float rCap = rBody * 0.80f;
        g.setGradientFill (juce::ColourGradient (knobLo, centre.x, centre.y - rCap, knobHi, centre.x, centre.y + rCap, false));
        g.fillEllipse (centre.x - rCap, centre.y - rCap, rCap * 2.0f, rCap * 2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.22f), centre.x - rCap * 0.4f, centre.y - rCap * 0.7f,
                                                 juce::Colours::white.withAlpha (0.0f), centre.x, centre.y, true));
        g.fillEllipse (centre.x - rCap, centre.y - rCap, rCap * 2.0f, rCap * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.7f));
        g.drawEllipse (centre.x - rBody, centre.y - rBody, rBody * 2.0f, rBody * 2.0f, 1.0f);

        if ((bool) s.getProperties().getWithDefault ("selected", false))   // manopola scelta (es. mandata da automatizzare)
        {
            g.setColour (yellow);
            g.drawEllipse (centre.x - rBody - 2.5f, centre.y - rBody - 2.5f, (rBody + 2.5f) * 2.0f, (rBody + 2.5f) * 2.0f, 1.6f);
        }

        // indice
        juce::Path pointer;
        pointer.addRoundedRectangle (-1.3f, -rBody + 2.5f, 2.6f, rBody * 0.55f, 1.2f);
        g.setColour (s.isEnabled() ? juce::Colours::white : dim);
        g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));

        // etichette agli estremi
        if (hasLabels)
        {
            g.setFont (font (9.0f, true));
            g.setColour (tickCol);
            g.drawText (lblMin, juce::Rectangle<float> (full.getX(), full.getBottom() - 10.0f, full.getWidth() * 0.5f, 10.0f).toNearestInt(), juce::Justification::centredLeft);
            g.drawText (lblMax, juce::Rectangle<float> (full.getCentreX(), full.getBottom() - 10.0f, full.getWidth() * 0.5f, 10.0f).toNearestInt(), juce::Justification::centredRight);
        }
    }
};


//==============================================================================
inline std::vector<juce::Colour> snapshot()
{
    return { bg, panel, panelHi, panelTop, lane, laneAlt, grid, border, text, dim, accent, blue, playhead, green, yellow, muteCol, soloCol,
             well, raised, raisedHi, scrollThumb, popupBg, tooltipBg, hilite };
}

/** Sostituisce, nei colori impostati sui componenti con setColour(), quelli uguali a un vecchio token con il token nuovo. */
inline void retheme (juce::Component& c, const std::vector<juce::Colour>& oldT, const std::vector<juce::Colour>& newT)
{
    std::vector<std::pair<int, juce::Colour>> changes;
    auto& props = c.getProperties();
    for (int i = 0; i < props.size(); ++i)
    {
        const auto name = props.getName (i).toString();
        if (! name.startsWith ("jcclr_")) continue;
        const auto& v = props.getValueAt (i);
        if (! v.isInt()) continue;
        const auto argb = (juce::uint32) (int) v;
        for (size_t k = 0; k < oldT.size(); ++k)
            if (oldT[k].getARGB() == argb) { if (oldT[k] != newT[k]) changes.emplace_back (name.substring (6).getHexValue32(), newT[k]); break; }
    }
    for (auto& ch : changes) c.setColour (ch.first, ch.second);
    for (auto* child : c.getChildren()) retheme (*child, oldT, newT);
}

/** Applica un tema: aggiorna i token, ricalcola i derivati, riallinea i colori di JUCE e ridisegna tutte le finestre aperte. */
inline void apply (const Palette& p)
{
    const auto oldT = snapshot();
    bg = p.bg; panel = p.panel; panelHi = p.panelHi; panelTop = p.panelTop; lane = p.lane; laneAlt = p.laneAlt;
    grid = p.grid; border = p.border; text = p.text; dim = p.dim; accent = p.accent; blue = p.blue;
    playhead = p.playhead; green = p.green; yellow = p.yellow; muteCol = p.muteCol; soloCol = p.soloCol;

    const bool light = p.bg.getPerceivedBrightness() > 0.55f;
    auto mix = [] (juce::Colour a, juce::Colour b, float t) { return a.interpolatedWith (b, t); };
    well = mix (p.bg, juce::Colours::black, light ? 0.10f : 0.45f);
    raised = p.panelHi;
    raisedHi = p.border;
    scrollThumb = mix (p.panelHi, p.text, 0.28f);
    popupBg = mix (p.panelTop, p.panelHi, 0.5f);
    tooltipBg = p.panelHi;
    hilite = light ? p.blue.darker (0.2f) : p.blue.brighter (0.45f);

    const auto newT = snapshot();
    if (currentLaf != nullptr) currentLaf->refreshColours();
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* c = desktop.getComponent (i))
        {
            retheme (*c, oldT, newT);
            c->sendLookAndFeelChange();
            c->repaint();
        }
}

/** Riscala i testi gia' creati: etichette e caselle tengono il font con cui sono nate. */
inline void rescaleTexts (juce::Component& c, float ratio)
{
    if (auto* l = dynamic_cast<juce::Label*> (&c))
    {
        if (l->getFont().getHeight() != 15.0f) l->setFont (l->getFont().withHeight (l->getFont().getHeight() * ratio + 0.01f));   // mai 15 esatto: vedi scaled()
    }
    else if (auto* e = dynamic_cast<juce::TextEditor*> (&c))
        e->applyFontToAllText (e->getFont().withHeight (e->getFont().getHeight() * ratio));
    for (auto* child : c.getChildren()) rescaleTexts (*child, ratio);
}

/** Carattere (vuoto = quello di sistema) e grandezza (1 = normale) di tutti i testi. I timecode restano a spaziatura fissa. */
inline void applyFonts (const juce::String& family, float scale)
{
    scale = juce::jlimit (0.8f, 1.4f, scale);
    const float ratio = scale / fontScale;
    fontScale = scale;
    juce::LookAndFeel::getDefaultLookAndFeel().setDefaultSansSerifTypefaceName (family);
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* c = desktop.getComponent (i))
        {
            if (ratio != 1.0f) rescaleTexts (*c, ratio);
            c->sendLookAndFeelChange();
            c->resized();
            c->repaint();
        }
}

} // namespace fc::theme
