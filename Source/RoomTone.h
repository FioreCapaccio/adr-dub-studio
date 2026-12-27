#pragma once

#include <JuceHeader.h>

namespace fc::roomtone
{
/** Il rumore di fondo (room tone) di un tratto breve, steso su 'length' campioni: il tratto si ripete con dissolvenze a potenza
    costante, cosi' dal rumore non si sente ne' lo stacco ne' un cambio di livello. Le copie si sovrappongono per un quarto della
    durata (al massimo 0,4 s). */
inline juce::AudioBuffer<float> makeBed (const juce::AudioBuffer<float>& src, double rate, int64_t length)
{
    const int channels = src.getNumChannels(), n = src.getNumSamples();
    juce::AudioBuffer<float> out (channels, (int) juce::jmax<int64_t> (0, length));
    out.clear();
    if (n < 2 || channels == 0 || length <= 0) return out;
    const int overlap = juce::jmax (1, juce::jmin (n / 4, (int) (0.4 * rate)));
    const int hop = n - overlap;
    const float halfPi = juce::MathConstants<float>::halfPi;
    for (int ch = 0; ch < channels; ++ch)
    {
        const float* s = src.getReadPointer (ch);
        float* o = out.getWritePointer (ch);
        for (int64_t at = 0, k = 0; at < length; at += hop, ++k)
        {
            const bool last = at + n >= length;   // l'ultima copia non sfuma in uscita
            for (int i = 0; i < n && at + i < length; ++i)
            {
                float w = 1.0f;
                if (k > 0 && i < overlap) w = std::sin (halfPi * (float) i / (float) overlap);
                if (! last && i >= n - overlap) w *= std::cos (halfPi * (float) (i - (n - overlap)) / (float) overlap);
                o[at + i] += s[i] * w;
            }
        }
    }
    return out;
}
} // namespace fc::roomtone
