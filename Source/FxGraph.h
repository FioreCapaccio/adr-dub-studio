#pragma once

#include "BuiltinFx.h"
#include "Theme.h"
#include <set>

namespace fc
{
/** Lo schermo dell'editor di un effetto integrato: in alto il grafico proprio dell'effetto, sotto la forma d'onda che scorre
    (ingresso grigio, uscita colorata). I punti e le linee luminose si trascinano e muovono i parametri; doppio clic = valore iniziale. */
class FxGraph : public juce::Component
{
public:
    FxGraph (BuiltinFx&, juce::Colour accent);

    int preferredHeight() const;
    void refresh();   // nuovi dati dal thread audio

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    // usati anche dall'autotest
    int numHandles() const { return (int) handles.size(); }
    juce::Point<float> handlePos (int i) const { return handles[(size_t) i].pos(); }
    void moveHandle (int i, juce::Point<float>);

private:
    struct Handle
    {
        enum Shape { Dot, VLine, HLine } shape = Dot;
        juce::RangedAudioParameter* x = nullptr;
        juce::RangedAudioParameter* y = nullptr;
        std::function<juce::Point<float>()> pos;
        std::function<float (float)> xValue, yValue;   // coordinata -> valore del parametro
        std::function<juce::Range<float>()> span;      // HLine: estensione orizzontale
        juce::String name;
    };

    int handleAt (juce::Point<float>) const;
    float value (const char* id) const;
    void addHandles();
    void drawCurve (juce::Point<float>);          // EQ: disegno a mano libera
    void paintScreen (juce::Graphics&, juce::Rectangle<float>) const;
    void paintWave (juce::Graphics&);
    void paintTop (juce::Graphics&);
    void paintSpectrum (juce::Graphics&, float dbMin, float dbMax);
    void glow (juce::Graphics&, const juce::Path&, juce::Colour) const;

    bool usesSpectrum() const;
    float waveFloor() const { return fx.getKind() == BuiltinFx::Gate ? -80.0f : -60.0f; }
    float xOfHz (float hz) const;
    float hzOfX (float x) const;
    float waveY (float db) const;                  // meta' superiore della forma d'onda
    float topY (float v, float lo, float hi) const;
    float topValue (float y, float lo, float hi) const;
    float freqWidth() const { return top.getWidth() - (fx.getKind() == BuiltinFx::Denoise ? 110.0f : 0.0f); }
    float reverbBase() const { return top.getBottom() - 20.0f; }
    float compOut (float db) const { return db - BuiltinFx::compReductionDb (db, value ("thr"), value ("ratio"), juce::jmax (0.01f, value ("knee"))); }
    float compX (float db) const { return top.getX() + 9.0f + (top.getWidth() - 18.0f) * (db + 60.0f) / 60.0f; }
    juce::Range<float> timbreRail() const { return { top.getX() + 110.0f, top.getRight() - 140.0f }; }

    BuiltinFx& fx;
    juce::Colour accent;
    juce::Rectangle<float> top, wave;              // top vuoto: solo forma d'onda
    std::vector<Handle> handles;
    std::vector<float> samples, bins, shown;       // spettro
    int hover = -1, drag = -1;
    bool drawing = false;
    std::set<int> drawn;                          // punti toccati dal disegno in corso (gesti aperti)
    juce::Point<float> lastDraw;
};
} // namespace fc
