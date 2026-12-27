#include "FxGraph.h"
#include "SpectrumView.h"

namespace fc
{
using namespace theme;

namespace
{
const juce::Colour screenInk (0xffaab4c0);   // testi e griglia sullo schermo, scuro in tutti i temi
constexpr float delayAxisMs = 2000.0f, chorusAxisSec = 2.6f;
float toDb (float g) { return 20.0f * std::log10 (g + 1.0e-9f); }
float satOut (float driveDb, float in) { const float g = std::pow (10.0f, driveDb * 0.05f); return std::tanh (g * in) / std::tanh (g); }
} // namespace

FxGraph::FxGraph (BuiltinFx& f, juce::Colour c) : fx (f), accent (c)
{
    if (usesSpectrum())
    {
        samples.assign (SpectrumView::kSize, 0.0f);
        shown.assign (SpectrumView::kSize / 2 + 1, -120.0f);
    }
    addHandles();
}

bool FxGraph::usesSpectrum() const
{
    const auto k = fx.getKind();
    return k == BuiltinFx::Filter || k == BuiltinFx::DeEsser || k == BuiltinFx::Multiband || k == BuiltinFx::Scene || k == BuiltinFx::CurveEq;
}

int FxGraph::preferredHeight() const { return fx.getKind() == BuiltinFx::Gate || fx.getKind() == BuiltinFx::Outdoor ? 250 : fx.getKind() == BuiltinFx::Compressor ? 280 : fx.getKind() == BuiltinFx::CurveEq ? 360 : 300; }

void FxGraph::resized()
{
    auto r = getLocalBounds().toFloat().reduced (10.0f);
    if (fx.getKind() == BuiltinFx::Gate || fx.getKind() == BuiltinFx::Outdoor) { top = {}; wave = r; return; }
    if (fx.getKind() == BuiltinFx::Compressor)   // forma d'onda a sinistra, curva ingresso/uscita quadrata a destra
    {
        top = r.removeFromRight (r.getHeight());
        r.removeFromRight (8.0f);
        wave = r;
        return;
    }
    top = r.removeFromTop (r.getHeight() * (fx.getKind() == BuiltinFx::CurveEq ? 0.72f : 0.62f));
    r.removeFromTop (8.0f);
    wave = r;
}

float FxGraph::value (const char* id) const { auto* p = fx.param (id); return p->convertFrom0to1 (p->getValue()); }

float FxGraph::xOfHz (float hz) const { return top.getX() + freqWidth() * std::log (juce::jmax (20.0f, hz) / 20.0f) / std::log (1000.0f); }
float FxGraph::hzOfX (float x) const { return 20.0f * std::pow (1000.0f, juce::jlimit (0.0f, 1.0f, (x - top.getX()) / freqWidth())); }
float FxGraph::waveY (float db) const { return wave.getCentreY() - juce::jlimit (0.0f, 1.0f, 1.0f - db / waveFloor()) * wave.getHeight() * 0.48f; }
float FxGraph::topY (float v, float lo, float hi) const { return top.getBottom() - top.getHeight() * (juce::jlimit (lo, hi, v) - lo) / (hi - lo); }
float FxGraph::topValue (float y, float lo, float hi) const { return lo + (hi - lo) * juce::jlimit (0.0f, 1.0f, (top.getBottom() - y) / top.getHeight()); }

void FxGraph::addHandles()
{
    auto add = [this] (Handle::Shape shape, const char* xId, const char* yId, juce::String name) -> Handle&
    {
        Handle h;
        h.shape = shape;
        if (xId != nullptr) h.x = fx.param (xId);
        if (yId != nullptr) h.y = fx.param (yId);
        h.name = std::move (name);
        handles.push_back (std::move (h));
        return handles.back();
    };
    auto freq = [this] (Handle& h) { h.xValue = [this] (float x) { return hzOfX (x); }; };
    auto threshold = [this] (Handle& h)   // linea di soglia sulla forma d'onda
    {
        h.pos = [this] { return juce::Point<float> (wave.getCentreX(), waveY (value ("thr"))); };
        h.yValue = [this] (float y) { return waveFloor() * (1.0f - juce::jlimit (0.0f, 1.0f, (wave.getCentreY() - y) / (wave.getHeight() * 0.48f))); };
        h.span = [this] { return juce::Range<float> (wave.getX(), wave.getRight()); };
    };

    switch (fx.getKind())
    {
        case BuiltinFx::Filter:
            for (const char* id : { "hp", "lp" })
            {
                auto& h = add (Handle::Dot, id, nullptr, juce::String (id) == "hp" ? "HP" : "LP");
                freq (h);
                h.pos = [this, id] { return juce::Point<float> (xOfHz (value (id)), topY (-3.0f, -36.0f, 6.0f)); };
            }
            break;
        case BuiltinFx::DeEsser:
        {
            auto& h = add (Handle::VLine, "freq", nullptr, TRANS ("Frequenza"));
            freq (h);
            h.pos = [this] { return juce::Point<float> (xOfHz (value ("freq")), top.getCentreY()); };
            threshold (add (Handle::HLine, nullptr, "thr", TRANS ("Soglia")));
            break;
        }
        case BuiltinFx::Gate:
            threshold (add (Handle::HLine, nullptr, "thr", TRANS ("Soglia")));
            break;
        case BuiltinFx::Multiband:
        {
            for (const char* id : { "xo1", "xo2" })
            {
                auto& h = add (Handle::VLine, id, nullptr, "Crossover");
                freq (h);
                h.pos = [this, id] { return juce::Point<float> (xOfHz (value (id)), top.getY() + 12.0f); };
            }
            const char* ids[3] = { "lowThr", "midThr", "highThr" };
            const juce::String names[3] = { TRANS ("Bassi"), TRANS ("Medi"), TRANS ("Alti") };
            for (int b = 0; b < 3; ++b)
            {
                auto& h = add (Handle::HLine, nullptr, ids[b], names[b]);
                h.span = [this, b] { return juce::Range<float> (b == 0 ? top.getX() : xOfHz (value (b == 1 ? "xo1" : "xo2")),
                                                                b == 2 ? top.getRight() : xOfHz (value (b == 0 ? "xo1" : "xo2"))); };
                h.pos = [this, b, id = ids[b], span = h.span] { const auto s = span(); return juce::Point<float> (s.getStart() + s.getLength() * 0.5f, topY (value (id), -72.0f, 6.0f)); };
                h.yValue = [this] (float y) { return topValue (y, -72.0f, 6.0f); };
            }
            break;
        }
        case BuiltinFx::Reverb:
        {
            auto& a = add (Handle::Dot, "decay", "mix", TRANS ("Durata") + " / Mix");
            a.pos = [this] { return juce::Point<float> (top.getX() + top.getWidth() * (0.15f + 0.8f * value ("decay") / 10.0f),
                                                        reverbBase() - (reverbBase() - top.getY()) * (0.25f + 0.7f * value ("mix") * 0.01f)); };
            a.xValue = [this] (float x) { return ((x - top.getX()) / top.getWidth() - 0.15f) / 0.8f * 10.0f; };
            a.yValue = [this] (float y) { return ((reverbBase() - y) / (reverbBase() - top.getY()) - 0.25f) / 0.7f * 100.0f; };
            auto& d = add (Handle::Dot, "damp", nullptr, TRANS ("Smorzamento"));
            d.pos = [this] { return juce::Point<float> (top.getX() + top.getWidth() * (0.9f - 0.8f * value ("damp")), reverbBase()); };
            d.xValue = [this] (float x) { return (0.9f - (x - top.getX()) / top.getWidth()) / 0.8f; };
            break;
        }
        case BuiltinFx::CloneReverb:
        {
            auto& a = add (Handle::Dot, "length", "amount", TRANS ("Durata") + " / " + TRANS ("Quantita'"));
            a.pos = [this] { return juce::Point<float> (top.getX() + top.getWidth() * (0.1f + 0.8f * (value ("length") - 50.0f) / 150.0f), topY (value ("amount"), -24.0f, 18.0f)); };
            a.xValue = [this] (float x) { return 50.0f + ((x - top.getX()) / top.getWidth() - 0.1f) / 0.8f * 150.0f; };
            a.yValue = [this] (float y) { return topValue (y, -24.0f, 18.0f); };
            break;
        }
        case BuiltinFx::Delay:
        {
            auto& a = add (Handle::Dot, "time", "mix", TRANS ("Tempo") + " / Mix");
            a.pos = [this] { return juce::Point<float> (top.getX() + top.getWidth() * value ("time") / delayAxisMs, topY (value ("mix"), 0.0f, 100.0f)); };
            a.xValue = [this] (float x) { return (x - top.getX()) / top.getWidth() * delayAxisMs; };
            a.yValue = [this] (float y) { return topValue (y, 0.0f, 100.0f); };
            auto& f = add (Handle::Dot, nullptr, "fb", "Feedback");
            auto first = [this] { return juce::jmax (8.0f, value ("mix")); };   // altezza del primo eco (minima, per poter afferrare il feedback)
            f.pos = [this, first] { return juce::Point<float> (top.getX() + juce::jmin (top.getWidth(), top.getWidth() * 2.0f * value ("time") / delayAxisMs),
                                                               topY (first() * value ("fb") * 0.01f, 0.0f, 100.0f)); };
            f.yValue = [this, first] (float y) { return topValue (y, 0.0f, 100.0f) / first() * 100.0f; };
            break;
        }
        case BuiltinFx::Saturator:
        {
            auto& h = add (Handle::Dot, nullptr, "drive", "Drive");
            h.pos = [this] { return juce::Point<float> (top.getX() + top.getWidth() * 0.625f, topY (satOut (value ("drive"), 0.25f), -1.05f, 1.05f)); };
            h.yValue = [this] (float y)   // la curva passa per il punto: drive trovato per bisezione
            {
                const float want = topValue (y, -1.05f, 1.05f);
                float lo = 0.0f, hi = 30.0f;
                for (int i = 0; i < 24; ++i) { const float m = 0.5f * (lo + hi); (satOut (m, 0.25f) < want ? lo : hi) = m; }
                return lo;
            };
            break;
        }
        case BuiltinFx::Chorus:
        {
            auto& h = add (Handle::Dot, "rate", "depth", TRANS ("Frequenza") + " / " + juce::String (juce::CharPointer_UTF8 ("Profondit\xc3\xa0")));
            h.pos = [this] { return juce::Point<float> (top.getX() + top.getWidth() * (0.25f / value ("rate")) / chorusAxisSec, topY (value ("depth"), -11.0f, 11.0f)); };
            h.xValue = [this] (float x) { return 0.25f * top.getWidth() / (chorusAxisSec * juce::jmax (1.0f, x - top.getX())); };
            h.yValue = [this] (float y) { return topValue (y, -11.0f, 11.0f); };
            break;
        }
        case BuiltinFx::Pitch:
        {
            auto& t = add (Handle::Dot, nullptr, "semi", TRANS ("Tono"));   // cursore verticale a destra
            t.pos = [this] { return juce::Point<float> (top.getRight() - 28.0f, topY (value ("semi"), -13.0f, 13.0f)); };
            t.yValue = [this] (float y) { const float v = topValue (y, -13.0f, 13.0f); return std::abs (v) < 0.3f ? 0.0f : v; };
            auto& f = add (Handle::Dot, "formant", nullptr, TRANS ("Timbro"));   // cursore orizzontale in basso
            f.pos = [this] { const auto r = timbreRail(); return juce::Point<float> (r.getStart() + r.getLength() * (value ("formant") + 6.0f) / 12.0f, top.getBottom() - 14.0f); };
            f.xValue = [this] (float x) { const auto r = timbreRail(); const float v = 12.0f * (x - r.getStart()) / r.getLength() - 6.0f; return std::abs (v) < 0.15f ? 0.0f : v; };
            break;
        }
        case BuiltinFx::Scene:
        {
            for (const char* id : { "hp", "lp" })
            {
                auto& h = add (Handle::Dot, id, nullptr, juce::String (id) == "hp" ? "HP" : "LP");
                freq (h);
                h.pos = [this, id] { return juce::Point<float> (xOfHz (value (id)), topY (-3.0f, -36.0f, 21.0f)); };
            }
            auto& r = add (Handle::Dot, "res", "resGain", TRANS ("Risonanza"));
            freq (r);
            r.pos = [this] { return juce::Point<float> (xOfHz (value ("res")), topY (value ("resGain"), -36.0f, 21.0f)); };
            r.yValue = [this] (float y) { return topValue (y, -36.0f, 21.0f); };
            break;
        }
        case BuiltinFx::Compressor:
        {
            threshold (add (Handle::HLine, nullptr, "thr", TRANS ("Soglia")));
            auto& k = add (Handle::Dot, "thr", nullptr, TRANS ("Soglia"));   // il ginocchio della curva
            k.pos = [this] { const float t = value ("thr"); return juce::Point<float> (compX (t), topY (compOut (t), -60.0f, 6.0f)); };
            k.xValue = [this] (float x) { return -60.0f + 60.0f * (x - top.getX() - 9.0f) / (top.getWidth() - 18.0f); };
            auto& r = add (Handle::Dot, nullptr, "ratio", TRANS ("Rapporto"));   // l'estremo della curva (ingresso a 0 dB)
            r.pos = [this] { return juce::Point<float> (compX (0.0f), topY (compOut (0.0f), -60.0f, 6.0f)); };
            r.yValue = [this] (float y)
            {
                const float over = -value ("thr"), kept = topValue (y, -60.0f, 6.0f) - value ("thr");
                return over < 1.0f ? value ("ratio") : over / juce::jmax (over / 20.0f, kept);
            };
            break;
        }
        case BuiltinFx::Denoise:   // due cursori verticali a destra dello spettro
        {
            auto& s = add (Handle::Dot, nullptr, "sens", TRANS ("Sensibilita'"));
            s.pos = [this] { return juce::Point<float> (top.getRight() - 78.0f, topY (value ("sens"), -9.0f, 21.0f)); };
            s.yValue = [this] (float y) { return topValue (y, -9.0f, 21.0f); };
            auto& r = add (Handle::Dot, nullptr, "red", TRANS ("Riduzione"));
            r.pos = [this] { return juce::Point<float> (top.getRight() - 28.0f, topY (value ("red"), -5.0f, 45.0f)); };
            r.yValue = [this] (float y) { return topValue (y, -5.0f, 45.0f); };
            break;
        }
        case BuiltinFx::CurveEq:
            for (int i = 0; i < BuiltinFx::numBands; ++i)
            {
                const char* id = BuiltinFx::bandId (i);
                auto& h = add (Handle::Dot, nullptr, id, juce::String (juce::roundToInt (BuiltinFx::bandHz (i))) + " Hz");
                h.pos = [this, i] { return juce::Point<float> (xOfHz (BuiltinFx::bandHz (i)), topY (fx.curveDbAt (BuiltinFx::bandHz (i)), -21.0f, 21.0f)); };
                h.yValue = [this] (float y) { const float v = topValue (y, -21.0f, 21.0f) / juce::jmax (0.05f, value ("amount") * 0.01f); return std::abs (v) < 0.5f ? 0.0f : v; };
            }
            break;
        default: break;
    }
}

//==============================================================================
void FxGraph::refresh()
{
    if (usesSpectrum())
    {
        fx.copyInput (samples.data());
        SpectrumView::magnitudesDb (samples.data(), bins);
        for (size_t i = 0; i < shown.size() && i < bins.size(); ++i) shown[i] = juce::jmax (bins[i], shown[i] - 3.0f);   // sale subito, scende piano
    }
    repaint();
}

void FxGraph::glow (juce::Graphics& g, const juce::Path& p, juce::Colour c) const
{
    g.setColour (c.withAlpha (0.12f)); g.strokePath (p, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved));
    g.setColour (c.withAlpha (0.30f)); g.strokePath (p, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved));
    g.setColour (c.brighter (0.35f));  g.strokePath (p, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved));
}

void FxGraph::paintScreen (juce::Graphics& g, juce::Rectangle<float> r) const
{
    // incassato: fondo scuro, ombra in alto, filo di luce in basso
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff07090c), 0.0f, r.getY(), juce::Colour (0xff151b23), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 7.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.6f), 0.0f, r.getY(), juce::Colours::transparentBlack, 0.0f, r.getY() + 14.0f, false));
    g.fillRoundedRectangle (r.withHeight (14.0f), 7.0f);
    g.setColour (juce::Colours::black);
    g.drawRoundedRectangle (r, 7.0f, 1.2f);
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.drawLine (r.getX() + 7.0f, r.getBottom() + 1.2f, r.getRight() - 7.0f, r.getBottom() + 1.2f, 1.0f);
}

void FxGraph::paintWave (juce::Graphics& g)
{
    paintScreen (g, wave);
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (wave.reduced (2.0f).toNearestInt());

    const float mid = wave.getCentreY();
    auto shape = [&] (auto pick)
    {
        juce::Path p;
        const float step = wave.getWidth() / (float) (BuiltinFx::scopeLen - 1);
        std::array<float, BuiltinFx::scopeLen> h;
        for (int i = 0; i < BuiltinFx::scopeLen; ++i) h[(size_t) i] = mid - waveY (toDb (pick (fx.scopeAt (BuiltinFx::scopeLen - 1 - i))));
        p.startNewSubPath (wave.getX(), mid - h[0]);
        for (int i = 1; i < BuiltinFx::scopeLen; ++i) p.lineTo (wave.getX() + step * (float) i, mid - h[(size_t) i]);
        for (int i = BuiltinFx::scopeLen - 1; i >= 0; --i) p.lineTo (wave.getX() + step * (float) i, mid + h[(size_t) i]);
        p.closeSubPath();
        return p;
    };
    g.setColour (screenInk.withAlpha (0.28f));
    g.fillPath (shape ([] (BuiltinFx::Peaks p) { return p.in; }));
    const auto out = shape ([] (BuiltinFx::Peaks p) { return p.out; });
    g.setGradientFill (juce::ColourGradient::vertical (accent.withAlpha (0.8f), mid, accent.withAlpha (0.4f), wave.getBottom()));
    g.fillPath (out);
    g.setColour (accent.brighter (0.4f));
    g.strokePath (out, juce::PathStrokeType (0.8f));
    if (fx.getKind() == BuiltinFx::DeEsser)
    {
        g.setColour (yellow.withAlpha (0.9f));
        g.strokePath (shape ([] (BuiltinFx::Peaks p) { return p.det; }), juce::PathStrokeType (1.0f));
    }
    g.setColour (screenInk.withAlpha (0.25f));
    g.drawHorizontalLine ((int) mid, wave.getX(), wave.getRight());

    if (fx.getKind() == BuiltinFx::Compressor)   // la riduzione pende dall'alto
    {
        juce::Path gr;
        gr.startNewSubPath (wave.getX(), wave.getY());
        for (int i = 0; i < BuiltinFx::scopeLen; ++i)
            gr.lineTo (wave.getX() + wave.getWidth() * (float) i / (float) (BuiltinFx::scopeLen - 1),
                       wave.getY() + wave.getHeight() * 0.5f * juce::jlimit (0.0f, 1.0f, fx.scopeAt (BuiltinFx::scopeLen - 1 - i).det / 24.0f));
        gr.lineTo (wave.getRight(), wave.getY());
        gr.closeSubPath();
        g.setColour (yellow.withAlpha (0.5f));
        g.fillPath (gr);
    }

    const auto legend = fx.getKind() == BuiltinFx::DeEsser ? TRANS ("grigio: ingresso - colore: uscita - giallo: sibilanti")
                      : fx.getKind() == BuiltinFx::Compressor ? TRANS ("grigio: ingresso - colore: uscita - giallo: riduzione")
                      : TRANS ("grigio: ingresso - colore: uscita");
    const auto small = font (9.5f, true);
    const auto box = juce::Rectangle<float> (juce::jmin (wave.getWidth() - 12.0f, juce::GlyphArrangement::getStringWidth (small, legend) + 12.0f), 15.0f)
                         .withPosition (wave.getX() + 6.0f, wave.getBottom() - 19.0f);
    g.setColour (juce::Colour (0xcc0a0d11));
    g.fillRoundedRectangle (box, 4.0f);
    g.setColour (screenInk);
    g.setFont (small);
    g.drawFittedText (legend, box.toNearestInt(), juce::Justification::centred, 1, 0.7f);
}

void FxGraph::paintSpectrum (juce::Graphics& g, float dbMin, float dbMax)
{
    g.setFont (font (9.0f, true));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        g.setColour (screenInk.withAlpha (0.13f));
        g.drawVerticalLine ((int) xOfHz (hz), top.getY(), top.getBottom());
        g.setColour (screenInk.withAlpha (0.6f));
        g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz), (int) xOfHz (hz) - 15, (int) top.getBottom() - 12, 30, 11, juce::Justification::centred);
    }
    const float binHz = (float) fx.currentRate() / (float) SpectrumView::kSize;
    juce::Path p;
    p.startNewSubPath (top.getX(), top.getBottom());
    for (float x = top.getX(); x <= top.getRight(); x += 3.0f)
    {
        const int a = juce::jlimit (0, (int) shown.size() - 1, (int) (hzOfX (x) / binHz));
        const int b = juce::jlimit (a + 1, (int) shown.size(), (int) (hzOfX (x + 3.0f) / binHz) + 1);
        p.lineTo (x, topY (*std::max_element (shown.begin() + a, shown.begin() + b), dbMin, dbMax));
    }
    p.lineTo (top.getRight(), top.getBottom());
    p.closeSubPath();
    g.setGradientFill (juce::ColourGradient (screenInk.withAlpha (0.35f), 0.0f, top.getY(), screenInk.withAlpha (0.06f), 0.0f, top.getBottom(), false));
    g.fillPath (p);
}

void FxGraph::paintTop (juce::Graphics& g)
{
    paintScreen (g, top);
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (top.reduced (2.0f).toNearestInt());

    auto curve = [this] (auto yAt)
    {
        juce::Path p;
        for (float x = top.getX(); x <= top.getRight(); x += 2.0f)
            if (x == top.getX()) p.startNewSubPath (x, yAt (x)); else p.lineTo (x, yAt (x));
        return p;
    };
    auto under = [&] (juce::Path p, float base)
    {
        p.lineTo (top.getRight(), base);
        p.lineTo (top.getX(), base);
        p.closeSubPath();
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.35f), 0.0f, top.getY(), accent.withAlpha (0.03f), 0.0f, top.getBottom(), false));
        g.fillPath (p);
    };
    g.setColour (screenInk.withAlpha (0.12f));
    for (int i = 1; i < 4; ++i) g.drawHorizontalLine ((int) (top.getY() + top.getHeight() * (float) i / 4.0f), top.getX(), top.getRight());

    switch (fx.getKind())
    {
        case BuiltinFx::CurveEq:
        {
            paintSpectrum (g, -90.0f, 0.0f);
            g.setFont (font (9.0f, true));
            for (int db : { 12, 0, -12 })
            {
                g.setColour (screenInk.withAlpha (db == 0 ? 0.45f : 0.18f));
                g.drawHorizontalLine ((int) topY ((float) db, -21.0f, 21.0f), top.getX(), top.getRight());
                g.setColour (screenInk.withAlpha (0.7f));
                g.drawText ((db > 0 ? "+" : "") + juce::String (db) + " dB", (int) top.getX() + 5, (int) topY ((float) db, -21.0f, 21.0f) - 12, 44, 11, juce::Justification::centredLeft);
            }
            const auto p = curve ([this] (float x) { return topY (fx.curveDbAt (hzOfX (x)), -21.0f, 21.0f); });
            under (p, topY (0.0f, -21.0f, 21.0f));
            glow (g, p, accent);
            g.setColour (screenInk);
            g.drawText (TRANS ("disegna la curva trascinando il mouse"), top.reduced (8.0f, 5.0f).toNearestInt(), juce::Justification::topRight);
            break;
        }
        case BuiltinFx::Denoise:
        {
            const auto& nr = *fx.noiseReducer();
            const float right = top.getX() + freqWidth(), bottom = top.getBottom() - 14.0f;
            const float ref = 20.0f * std::log10 ((float) nr.size() / juce::MathConstants<float>::pi);   // 0 dB = sinusoide a fondo scala
            // media per colonna, in dB sulla scala da -120 a -20
            auto line = [&] (auto at, float offsetDb)
            {
                juce::Path p;
                bool first = true;
                for (float x = top.getX(); x <= right; x += 3.0f)
                {
                    const int a = juce::jlimit (0, nr.bins() - 1, (int) (hzOfX (x) / nr.binHz()));
                    const int b = juce::jlimit (a + 1, nr.bins(), (int) (hzOfX (x + 3.0f) / nr.binHz()) + 1);
                    float sum = 0.0f;
                    for (int k = a; k < b; ++k) sum += at (k);
                    const float y = topY (10.0f * std::log10 (sum / (float) (b - a) + 1.0e-20f) - ref + offsetDb, -120.0f, -20.0f);
                    if (first) p.startNewSubPath (x, y); else p.lineTo (x, y);
                    first = false;
                }
                return p;
            };
            g.setFont (font (9.0f, true));
            for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
            {
                g.setColour (screenInk.withAlpha (0.13f));
                g.drawVerticalLine ((int) xOfHz (hz), top.getY(), bottom);
                g.setColour (screenInk.withAlpha (0.6f));
                g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz), (int) xOfHz (hz) - 15, (int) bottom + 1, 30, 11, juce::Justification::centred);
            }
            auto in = line ([&nr] (int k) { return nr.inputAt (k); }, 0.0f);
            in.lineTo (right, top.getBottom());
            in.lineTo (top.getX(), top.getBottom());
            in.closeSubPath();
            g.setColour (screenInk.withAlpha (0.28f));
            g.fillPath (in);
            if (nr.learnedSeconds() > 0.0)
            {
                auto noiseAt = [&nr] (int k) { return nr.noiseAt (k); };
                g.setColour (yellow);
                g.strokePath (line (noiseAt, 0.0f), juce::PathStrokeType (1.4f));
                glow (g, line (noiseAt, value ("sens")), accent);   // sotto questa linea e' considerato rumore
                g.setColour (screenInk);
                g.drawText (TRANS ("grigio: ingresso - giallo: rumore imparato - colore: soglia"), top.reduced (8.0f, 5.0f).toNearestInt(), juce::Justification::topLeft);
            }
            else
            {
                g.setColour (screenInk);
                g.setFont (font (13.0f, true));
                g.drawText (TRANS ("Nessun rumore imparato: l'audio passa invariato"), top.withRight (right).toNearestInt(), juce::Justification::centred);
            }
            // i due binari a destra
            struct Rail { float x, lo, hi, min, max; const char* id; juce::String name; };
            for (const auto& r : { Rail { top.getRight() - 78.0f, -9.0f, 21.0f, -6.0f, 18.0f, "sens", TRANS ("soglia") },
                                   Rail { top.getRight() - 28.0f, -5.0f, 45.0f, 0.0f, 40.0f, "red", TRANS ("taglio") } })
            {
                g.setColour (juce::Colours::black);
                g.fillRoundedRectangle (r.x - 3.0f, topY (r.max, r.lo, r.hi), 6.0f, topY (r.min, r.lo, r.hi) - topY (r.max, r.lo, r.hi), 3.0f);
                g.setColour (accent);
                g.fillRect (r.x - 2.0f, topY (value (r.id), r.lo, r.hi), 4.0f, topY (r.min, r.lo, r.hi) - topY (value (r.id), r.lo, r.hi));
                g.setColour (screenInk);
                g.setFont (font (9.5f, true));
                g.drawText (r.name, (int) r.x - 25, (int) top.getBottom() - 14, 50, 11, juce::Justification::centred);
            }
            break;
        }
        case BuiltinFx::Filter:
        case BuiltinFx::Scene:
        {
            paintSpectrum (g, -90.0f, 0.0f);
            const float hiDb = fx.getKind() == BuiltinFx::Scene ? 21.0f : 6.0f;
            const auto p = curve ([this, hiDb] (float x) { return topY (fx.filterResponseDb (hzOfX (x)), -36.0f, hiDb); });
            under (p, top.getBottom());
            glow (g, p, accent);
            break;
        }
        case BuiltinFx::DeEsser:
        {
            paintSpectrum (g, -90.0f, 0.0f);
            const float x = xOfHz (value ("freq"));
            g.setColour (accent.withAlpha (0.18f));   // la banda su cui agisce
            g.fillRect (juce::Rectangle<float> (x, top.getY(), top.getRight() - x, top.getHeight()));
            const float red = fx.meterDb (0) / 18.0f;
            g.setColour (yellow.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (x, top.getY(), top.getRight() - x, top.getHeight() * juce::jlimit (0.0f, 1.0f, red)));
            break;
        }
        case BuiltinFx::Multiband:
        {
            paintSpectrum (g, -72.0f, 6.0f);
            const float edges[4] = { top.getX(), xOfHz (value ("xo1")), xOfHz (value ("xo2")), top.getRight() };
            for (int b = 0; b < 3; ++b)
            {
                const juce::Rectangle<float> band (edges[b], top.getY(), juce::jmax (0.0f, edges[b + 1] - edges[b]), top.getHeight());
                g.setColour (accent.withAlpha (b == 1 ? 0.12f : 0.06f));
                g.fillRect (band);
                g.setColour (yellow.withAlpha (0.55f));   // riduzione di guadagno, dall'alto
                g.fillRect (band.reduced (3.0f, 0.0f).withHeight (top.getHeight() * juce::jlimit (0.0f, 1.0f, fx.meterDb (b) / 18.0f)));
                g.setColour (screenInk);
                g.setFont (font (11.0f, true));
                g.drawText (b == 0 ? TRANS ("Bassi") : b == 1 ? TRANS ("Medi") : TRANS ("Alti"), band.withTrimmedTop (24.0f).withHeight (14.0f).toNearestInt(), juce::Justification::centred);
            }
            break;
        }
        case BuiltinFx::Reverb:
        {
            const float len = 0.15f + 0.8f * value ("decay") / 10.0f, mix = value ("mix") / 100.0f, damp = value ("damp");
            const float base = reverbBase(), amp = (base - top.getY()) * (0.25f + 0.7f * mix);
            auto tail = [&] (float x, float length) { const float t = (x - top.getX()) / top.getWidth(); return base - amp * std::exp (-3.5f * t / length); };
            juce::Random rnd (7);
            for (float x = top.getX() + 14.0f; x < top.getRight(); x += 4.0f)   // riflessioni
            {
                g.setColour (accent.withAlpha (0.55f));
                g.drawLine (x, base, x, base - (base - tail (x, len)) * (0.35f + 0.65f * rnd.nextFloat()), 1.5f);
            }
            const auto p = curve ([&] (float x) { return tail (x, len); });
            under (p, base);
            glow (g, p, accent);
            g.setColour (screenInk.withAlpha (0.8f));
            g.strokePath (curve ([&] (float x) { return tail (x, len * (1.0f - 0.75f * damp)); }), juce::PathStrokeType (1.2f));   // alte frequenze
            const float dashes[2] = { 4.0f, 4.0f };
            g.drawDashedLine ({ top.getX(), base - amp, top.getX() + top.getWidth() * len, base - amp }, dashes, 2, 1.0f);
            g.drawDashedLine ({ top.getX() + top.getWidth() * len, base - amp, top.getX() + top.getWidth() * len, base }, dashes, 2, 1.0f);
            g.drawHorizontalLine ((int) base, top.getX(), top.getRight());
            g.setFont (font (9.5f, true));
            g.drawText (TRANS ("Smorzamento"), (int) (top.getX() + top.getWidth() * (0.9f - 0.8f * damp)) - 50, (int) base + 6, 100, 11, juce::Justification::centred);
            break;
        }
        case BuiltinFx::Delay:
        {
            const float time = value ("time"), fb = value ("fb") * 0.01f;
            const bool ping = fx.param ("pingpong")->getValue() > 0.5f;
            auto bar = [&] (float ms, float level, juce::Colour c)
            {
                juce::Path p;
                const float x = top.getX() + top.getWidth() * ms / delayAxisMs;
                p.startNewSubPath (x, top.getBottom());
                p.lineTo (x, topY (level, 0.0f, 100.0f));
                glow (g, p, c);
            };
            bar (8.0f, 100.0f, screenInk);   // segnale diretto
            g.setFont (font (9.0f, true));
            for (int ms = 500; ms < (int) delayAxisMs; ms += 500)
            {
                const float x = top.getX() + top.getWidth() * (float) ms / delayAxisMs;
                g.setColour (screenInk.withAlpha (0.13f));
                g.drawVerticalLine ((int) x, top.getY(), top.getBottom());
                g.setColour (screenInk.withAlpha (0.6f));
                g.drawText (juce::String (ms) + " ms", (int) x + 3, (int) top.getY() + 3, 50, 11, juce::Justification::centredLeft);
            }
            float level = value ("mix");
            for (int n = 1; n < 40 && time * (float) n < delayAxisMs && level > 0.5f; ++n, level *= fb)
                bar (time * (float) n, level, ping && n % 2 == 0 ? yellow : accent);
            break;
        }
        case BuiltinFx::Saturator:
        {
            g.setColour (screenInk.withAlpha (0.35f));
            g.drawLine (top.getX(), topY (-1.0f, -1.05f, 1.05f), top.getRight(), topY (1.0f, -1.05f, 1.05f), 1.0f);   // senza effetto
            const float drive = value ("drive");
            glow (g, curve ([&] (float x) { return topY (satOut (drive, 2.0f * (x - top.getX()) / top.getWidth() - 1.0f), -1.05f, 1.05f); }), accent);
            break;
        }
        case BuiltinFx::Chorus:
        {
            const float hz = value ("rate"), depth = value ("depth");
            auto lfo = [&] (float x, float phase) { return topY (depth * std::sin (juce::MathConstants<float>::twoPi * hz * chorusAxisSec * (x - top.getX()) / top.getWidth() + phase), -11.0f, 11.0f); };
            g.setColour (screenInk.withAlpha (0.55f));
            g.strokePath (curve ([&] (float x) { return lfo (x, juce::MathConstants<float>::halfPi); }), juce::PathStrokeType (1.2f));   // canale destro
            glow (g, curve ([&] (float x) { return lfo (x, 0.0f); }), accent);
            break;
        }
        case BuiltinFx::Pitch:
        {
            // andamento del tono nel tempo: ingresso grigio, uscita colorata (scala logaritmica 50 - 800 Hz)
            const float right = top.getRight() - 56.0f, bottom = top.getBottom() - 30.0f;
            auto yOf = [&] (float hz) { return bottom - (bottom - top.getY() - 6.0f) * juce::jlimit (0.0f, 1.0f, std::log (hz / 50.0f) / std::log (16.0f)); };
            g.setFont (font (9.0f, true));
            for (int hz : { 100, 200, 400 })
            {
                g.setColour (screenInk.withAlpha (0.2f));
                g.drawHorizontalLine ((int) yOf ((float) hz), top.getX(), right);
                g.setColour (screenInk.withAlpha (0.65f));
                g.drawText (juce::String (hz) + " Hz", (int) top.getX() + 5, (int) yOf ((float) hz) - 12, 50, 11, juce::Justification::centredLeft);
            }
            const float ratio = std::pow (2.0f, value ("semi") / 12.0f), step = (right - top.getX()) / (float) BuiltinFx::scopeLen;
            for (int age = 0; age < BuiltinFx::scopeLen; ++age)
                if (const float hz = fx.scopeAt (age).det; hz > 0.0f)
                {
                    const float x = right - step * (float) age;
                    g.setColour (screenInk.withAlpha (0.55f));
                    g.fillEllipse (x - 1.5f, yOf (hz) - 1.5f, 3.0f, 3.0f);
                    g.setColour (accent.withAlpha (0.25f));
                    g.fillEllipse (x - 4.0f, yOf (hz * ratio) - 4.0f, 8.0f, 8.0f);
                    g.setColour (accent.brighter (0.4f));
                    g.fillEllipse (x - 2.0f, yOf (hz * ratio) - 2.0f, 4.0f, 4.0f);
                }

            // binario del tono, a destra
            const float rx = top.getRight() - 28.0f;
            g.setColour (juce::Colours::black);
            g.fillRoundedRectangle (rx - 3.0f, topY (12.0f, -13.0f, 13.0f), 6.0f, topY (-12.0f, -13.0f, 13.0f) - topY (12.0f, -13.0f, 13.0f), 3.0f);
            g.setColour (accent);
            const float y0 = topY (0.0f, -13.0f, 13.0f), y1 = topY (value ("semi"), -13.0f, 13.0f);
            g.fillRect (rx - 2.0f, juce::jmin (y0, y1), 4.0f, std::abs (y1 - y0));
            g.setColour (screenInk);
            for (int st : { 12, 6, 0, -6, -12 })
                g.drawText ((st > 0 ? "+" : "") + juce::String (st), (int) rx - 30, (int) topY ((float) st, -13.0f, 13.0f) - 6, 20, 12, juce::Justification::centredRight);

            // binario del timbro, in basso
            const auto rail = timbreRail();
            const float ry = top.getBottom() - 14.0f;
            g.setColour (juce::Colours::black);
            g.fillRoundedRectangle (rail.getStart(), ry - 3.0f, rail.getLength(), 6.0f, 3.0f);
            const float mid = rail.getStart() + rail.getLength() * 0.5f, fxPos = rail.getStart() + rail.getLength() * (value ("formant") + 6.0f) / 12.0f;
            g.setColour (accent);
            g.fillRect (juce::jmin (mid, fxPos), ry - 2.0f, std::abs (fxPos - mid), 4.0f);
            g.setColour (screenInk);
            g.drawText (TRANS ("Timbro scuro"), (int) top.getX() + 5, (int) ry - 6, (int) (rail.getStart() - top.getX()) - 14, 12, juce::Justification::centredRight);
            g.drawText (TRANS ("chiaro"), (int) rail.getEnd() + 10, (int) ry - 6, 60, 12, juce::Justification::centredLeft);
            break;
        }
        case BuiltinFx::Compressor:
        {
            g.setColour (screenInk.withAlpha (0.4f));
            g.drawLine (compX (-60.0f), topY (-60.0f, -60.0f, 6.0f), compX (0.0f), topY (0.0f, -60.0f, 6.0f), 1.0f);   // senza compressione
            juce::Path p;
            for (float db = -60.0f; db <= 0.01f; db += 1.0f)
                if (db == -60.0f) p.startNewSubPath (compX (db), topY (compOut (db), -60.0f, 6.0f)); else p.lineTo (compX (db), topY (compOut (db), -60.0f, 6.0f));
            glow (g, p, accent);
            float level = 0.0f;
            for (int a = 0; a < 5; ++a) level = juce::jmax (level, fx.scopeAt (a).in);
            if (const float in = juce::jmin (0.0f, toDb (level)); in > -60.0f)   // dove si trova adesso il segnale
            {
                g.setColour (yellow);
                g.fillEllipse (compX (in) - 4.0f, topY (compOut (in), -60.0f, 6.0f) - 4.0f, 8.0f, 8.0f);
            }
            g.setColour (screenInk);
            g.setFont (font (9.5f, true));
            g.drawText (TRANS ("uscita"), top.reduced (7.0f, 5.0f).toNearestInt(), juce::Justification::topLeft);
            g.drawText (TRANS ("ingresso"), top.reduced (7.0f, 5.0f).toNearestInt(), juce::Justification::bottomRight);
            break;
        }
        case BuiltinFx::CloneReverb:   // durata della coda per ottava
        {
            const auto& p = fx.clonedReverb();
            g.setColour (screenInk);
            if (! p.valid())
            {
                g.setFont (font (13.0f, true));
                g.drawFittedText (TRANS ("Nessun riverbero copiato: clic destro su uno spezzone, Copia il riverbero"), top.reduced (20.0f).toNearestInt(), juce::Justification::centredBottom, 2);
                break;
            }
            const float scale = value ("length") * 0.01f, most = juce::jmax (1.0f, p.longest() * scale);
            const float w = top.getWidth() / (float) reverbclone::numBands, base = top.getBottom() - 16.0f;
            g.setFont (font (10.0f, true));
            g.drawText (TRANS ("coda per frequenza - copiato da ") + fx.clonedFrom(), top.reduced (8.0f, 5.0f).toNearestInt(), juce::Justification::topLeft, true);
            for (int b = 0; b < reverbclone::numBands; ++b)
            {
                const float seconds = p.rt[(size_t) b] * scale, h = (base - top.getY() - 38.0f) * seconds / most, x = top.getX() + w * (float) b;
                g.setColour (accent.withAlpha (0.55f));
                g.fillRoundedRectangle (x + w * 0.2f, base - h, w * 0.6f, h, 3.0f);
                g.setColour (screenInk);
                g.drawText (juce::String (seconds, 2) + " s", (int) x, (int) (base - h) - 13, (int) w, 12, juce::Justification::centred);
                const float hz = reverbclone::bandHz (b);
                g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz), (int) x, (int) base + 2, (int) w, 12, juce::Justification::centred);
            }
            break;
        }
        default: break;
    }
}

void FxGraph::paint (juce::Graphics& g)
{
    if (! top.isEmpty()) paintTop (g);
    paintWave (g);

    for (int i = 0; i < numHandles(); ++i)
    {
        const auto& h = handles[(size_t) i];
        const bool hot = i == hover || i == drag;
        const auto p = h.pos();
        const auto& area = ! top.isEmpty() && top.expanded (4.0f).contains (p) ? top : wave;
        const auto colour = hot ? juce::Colours::white : accent.brighter (0.5f);

        if (h.shape == Handle::VLine)
        {
            juce::Path l; l.startNewSubPath (p.x, area.getY() + 2.0f); l.lineTo (p.x, area.getBottom() - 14.0f);
            glow (g, l, colour);
        }
        else if (h.shape == Handle::HLine)
        {
            const auto s = h.span();
            juce::Path l; l.startNewSubPath (s.getStart() + 2.0f, p.y); l.lineTo (s.getEnd() - 2.0f, p.y);
            if (&area == &wave) { const float my = 2.0f * wave.getCentreY() - p.y; l.startNewSubPath (s.getStart() + 2.0f, my); l.lineTo (s.getEnd() - 2.0f, my); }
            glow (g, l, colour);
        }

        // il punto in rilievo: ombra, sfera, riflesso (piccolo nell'EQ, dove i punti sono 31)
        const float r = fx.getKind() == BuiltinFx::CurveEq ? (hot ? 6.0f : 3.8f) : hot ? 8.0f : 6.5f;
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (p.x - r, p.y - r + 2.5f, r * 2.0f, r * 2.0f);
        g.setGradientFill (juce::ColourGradient (colour.brighter (0.7f), p.x - r * 0.4f, p.y - r * 0.5f, accent.darker (0.5f), p.x + r, p.y + r, true));
        g.fillEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f);
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.drawEllipse (p.x - r, p.y - r, r * 2.0f, r * 2.0f, 1.0f);

        if (hot)
        {
            juce::String t = h.name;
            for (auto* pr : { h.x, h.y })
                if (pr != nullptr) t << "  " << pr->getText (pr->getValue(), 0) << pr->getLabel();
            const auto font_ = font (11.0f, true);
            const float w = juce::GlyphArrangement::getStringWidth (font_, t) + 16.0f;
            auto tip = juce::Rectangle<float> (w, 20.0f).withCentre ({ p.x, p.y - 20.0f }).constrainedWithin (getLocalBounds().toFloat());
            g.setColour (juce::Colour (0xee10141a));
            g.fillRoundedRectangle (tip, 5.0f);
            g.setColour (juce::Colours::white);
            g.setFont (font_);
            g.drawText (t, tip.toNearestInt(), juce::Justification::centred);
        }
    }
}

//==============================================================================
int FxGraph::handleAt (juce::Point<float> m) const
{
    int best = -1;
    float bestD = 12.0f;
    for (int i = 0; i < numHandles(); ++i)
    {
        const auto& h = handles[(size_t) i];
        const auto p = h.pos();
        float d = m.getDistanceFrom (p);
        if (h.shape == Handle::VLine && top.contains (m)) d = std::abs (m.x - p.x);
        if (h.shape == Handle::HLine && h.span().contains (m.x))
        {
            d = std::abs (m.y - p.y);
            if (wave.contains (p)) d = juce::jmin (d, std::abs (m.y - (2.0f * wave.getCentreY() - p.y)));
        }
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

void FxGraph::moveHandle (int i, juce::Point<float> m)
{
    const auto& h = handles[(size_t) i];
    auto set = [] (juce::RangedAudioParameter* p, float v)
    {
        const auto& r = p->getNormalisableRange();
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (r.start, r.end, v)));
    };
    // sulla forma d'onda la soglia e' specchiata: sotto la meta' vale la distanza dal centro
    const float y = h.shape == Handle::HLine && wave.contains (h.pos()) ? wave.getCentreY() - std::abs (m.y - wave.getCentreY()) : m.y;
    if (h.x != nullptr) set (h.x, h.xValue (m.x));
    if (h.y != nullptr) set (h.y, h.yValue (y));
    repaint();
}

void FxGraph::mouseMove (const juce::MouseEvent& e)
{
    const int i = handleAt (e.position);
    if (i == hover) return;
    hover = i;
    setMouseCursor (i < 0 ? juce::MouseCursor::NormalCursor
                    : handles[(size_t) i].shape == Handle::VLine ? juce::MouseCursor::LeftRightResizeCursor
                    : handles[(size_t) i].shape == Handle::HLine ? juce::MouseCursor::UpDownResizeCursor
                    : juce::MouseCursor::DraggingHandCursor);
    repaint();
}

void FxGraph::mouseExit (const juce::MouseEvent&) { hover = -1; repaint(); }

void FxGraph::drawCurve (juce::Point<float> to)
{
    // anche i punti saltati da un movimento veloce seguono la linea tracciata dal mouse
    const float dx = to.x - lastDraw.x;
    for (int i = 0; i < numHandles(); ++i)
    {
        const float x = handlePos (i).x;
        const float half = 0.5f * (handlePos (1).x - handlePos (0).x);
        const bool crossed = x >= juce::jmin (lastDraw.x, to.x) - half && x <= juce::jmax (lastDraw.x, to.x) + half;
        if (! crossed) continue;
        const float t = std::abs (dx) < 0.01f ? 1.0f : juce::jlimit (0.0f, 1.0f, (x - lastDraw.x) / dx);
        auto* p = handles[(size_t) i].y;
        if (drawn.insert (i).second) p->beginChangeGesture();
        moveHandle (i, { x, lastDraw.y + (to.y - lastDraw.y) * t });
        hover = i;
    }
    lastDraw = to;
}

void FxGraph::mouseDown (const juce::MouseEvent& e)
{
    if (fx.getKind() == BuiltinFx::CurveEq && top.contains (e.position))
    {
        drawing = true;
        lastDraw = e.position;
        drawCurve (e.position);
        return;
    }
    drag = handleAt (e.position);
    if (drag < 0) return;
    for (auto* p : { handles[(size_t) drag].x, handles[(size_t) drag].y })
        if (p != nullptr) p->beginChangeGesture();
}

void FxGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (drawing) drawCurve (e.position);
    else if (drag >= 0) moveHandle (drag, e.position);
}

void FxGraph::mouseUp (const juce::MouseEvent&)
{
    if (drawing)
    {
        for (int i : drawn) handles[(size_t) i].y->endChangeGesture();
        drawn.clear();
        drawing = false;
        repaint();
        return;
    }
    if (drag < 0) return;
    for (auto* p : { handles[(size_t) drag].x, handles[(size_t) drag].y })
        if (p != nullptr) p->endChangeGesture();
    drag = -1;
    repaint();
}

void FxGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int i = handleAt (e.position);
    if (i < 0) return;
    for (auto* p : { handles[(size_t) i].x, handles[(size_t) i].y })
        if (p != nullptr) p->setValueNotifyingHost (p->getDefaultValue());   // dentro il gesto aperto da mouseDown o dal disegno
    repaint();
}
} // namespace fc
