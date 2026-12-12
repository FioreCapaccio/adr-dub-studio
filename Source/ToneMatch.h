#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

/** "Equalizzazione come...": dallo spettro medio del parlato di riferimento e di quello da correggere si ricava la curva
    dell'Equalizzatore a curva (31 bande) che avvicina il secondo al primo, come se fossero lo stesso microfono.
    shortcut: la differenza contiene anche quella tra le due voci; per questo la curva e' lisciata e limitata. */
namespace fc::tonematch
{
constexpr int numBands = 31;   // le stesse dell'Equalizzatore a curva
using Bands = std::array<float, numBands>;
inline float bandHz (int i) { return 20.0f * std::pow (1000.0f, (float) i / (float) (numBands - 1)); }

/** Energia media (dB) per banda nei soli tratti parlati. false se c'e' meno di circa un secondo di voce. */
inline bool spectrum (const float* x, int64_t n, double rate, Bands& out)
{
    constexpr int order = 13, size = 1 << order, hop = size / 2;
    if (n < size) return false;
    std::vector<float> win ((size_t) size), buf ((size_t) size * 2);
    for (int i = 0; i < size; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);

    std::vector<float> level;
    for (int64_t at = 0; at + size <= n; at += hop)
    {
        double e = 0.0;
        for (int i = 0; i < size; ++i) e += (double) x[at + i] * x[at + i];
        level.push_back ((float) (10.0 * std::log10 (e / size + 1.0e-20)));
    }
    auto sorted = level;
    std::sort (sorted.begin(), sorted.end());
    const float gate = juce::jmax (-60.0f, sorted[(sorted.size() - 1) * 95 / 100] - 25.0f);   // le pause (e il loro fruscio) non contano

    juce::dsp::FFT fft (order);
    std::vector<double> power ((size_t) hop + 1, 0.0);
    int used = 0;
    for (size_t k = 0; k < level.size(); ++k)
    {
        if (level[k] < gate) continue;
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < size; ++i) buf[(size_t) i] = x[(int64_t) k * hop + i] * win[(size_t) i];
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        for (int b = 0; b <= hop; ++b) power[(size_t) b] += (double) buf[(size_t) b] * buf[(size_t) b];
        ++used;
    }
    if (used < (int) (rate / hop)) return false;

    const double binHz = rate / size, side = std::pow (2.0, 1.0 / 6.0);   // un terzo di ottava
    for (int i = 0; i < numBands; ++i)
    {
        const int a = juce::jlimit (1, hop, juce::roundToInt (bandHz (i) / side / binHz));
        const int z = juce::jlimit (a, hop, juce::roundToInt (bandHz (i) * side / binHz));
        double sum = 0.0;
        for (int b = a; b <= z; ++b) sum += power[(size_t) b];
        out[(size_t) i] = (float) (10.0 * std::log10 (sum / ((z - a + 1) * used) + 1.0e-20));
    }
    return true;
}

/** Guadagni (dB) da dare a 'target' perche' abbia il timbro di 'source'. Il volume non cambia: per quello c'e' "Volume come l'originale". */
inline Bands curve (const Bands& source, const Bands& target)
{
    Bands d;
    std::vector<float> voice;
    for (int i = 0; i < numBands; ++i)
    {
        d[(size_t) i] = source[(size_t) i] - target[(size_t) i];
        if (bandHz (i) >= 200.0f && bandHz (i) <= 4000.0f) voice.push_back (d[(size_t) i]);
    }
    std::sort (voice.begin(), voice.end());
    const float level = voice[voice.size() / 2];   // la mediana: un taglio sugli acuti non sposta il resto
    for (auto& v : d) v -= level;
    // il colore di un microfono e' largo: si lisciano i picchi e le buche stretti, che sono della voce e delle parole dette
    for (int pass = 0; pass < 6; ++pass)
    {
        const auto was = d;
        for (int i = 0; i < numBands; ++i)
            d[(size_t) i] = 0.25f * was[(size_t) juce::jmax (0, i - 1)] + 0.5f * was[(size_t) i] + 0.25f * was[(size_t) juce::jmin (numBands - 1, i + 1)];
    }
    for (auto& v : d) v = juce::jlimit (-9.0f, 6.0f, v);
    // agli estremi, fuori dalla voce, non si amplificano rimbombi e fruscio
    for (int i = 0; i < numBands; ++i)
    {
        if (bandHz (i) < 100.0f) d[(size_t) i] = juce::jmin (0.0f, d[7]);       // banda 7 = 100 Hz
        if (bandHz (i) > 16000.0f) d[(size_t) i] = juce::jmin (0.0f, d[28]);    // banda 28 = 12,6 kHz
    }
    return d;
}
} // namespace fc::tonematch
