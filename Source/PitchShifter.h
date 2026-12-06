#pragma once

#include "VoiceGender.h"
#include <signalsmith-stretch/signalsmith-stretch.h>
#include <array>
#include <vector>

namespace fc
{
/** Cambia il tono di una voce in tempo reale con Signalsmith Stretch (MIT): il timbro (formanti) resta quello originale
    mentre il tono cambia; `formant` lo sposta a parte. Il ritardo (blocco di analisi piu' un passo) e' dichiarato e compensato dal PDC.
    Il tono rilevato serve a trovare le formanti e a disegnare il grafico. */
class PitchShifter
{
public:
    void prepare (double sampleRate)
    {
        rate = sampleRate;
        // calcolo distribuito (ultimo argomento): niente picchi di CPU ogni passo, al prezzo di un passo di ritardo in piu'
        stretch.configure (2, (int) (rate * blockSec), (int) (rate * hopSec), true);
        delay = stretch.inputLatency() + stretch.outputLatency();
        for (auto& d : dry) d.assign ((size_t) delay + 1, 0.0f);
        reset();
    }

    void reset()
    {
        stretch.reset();
        for (auto& d : dry) std::fill (d.begin(), d.end(), 0.0f);
        pos = 0;
        history.fill (0.0f);
        historyPos = sinceDetect = 0;
        f0 = 0.0f;
    }

    int latency() const noexcept { return delay; }
    /** Tono rilevato all'ingresso (Hz), 0 se non sonoro. */
    float lastF0() const noexcept { return f0; }

    /** pitch e formant sono rapporti di frequenza (2 = un'ottava sopra), mix 0..1. */
    void process (float* l, float* r, int n, float pitch, float formant, float mix)
    {
        const bool neutral = std::abs (pitch - 1.0f) < 1.0e-4f && std::abs (formant - 1.0f) < 1.0e-4f;
        for (int done = 0; done < n;)
        {
            const int m = juce::jmin (n - done, chunk);
            for (int i = 0; i < m; ++i) { in[0][(size_t) i] = l[done + i]; in[1][(size_t) i] = r[done + i]; }
            listen (m);

            stretch.setTransposeFactor (pitch, (float) (8000.0 / rate));   // oltre gli 8 kHz il respiro non si trasporta
            stretch.setFormantFactor (formant, true);                      // true: le formanti non seguono il tono
            stretch.setFormantBase (f0 > 0.0f ? (float) (f0 / rate) : 0.0f);
            float* ins[2] = { in[0].data(), in[1].data() };
            float* outs[2] = { wet[0].data(), wet[1].data() };
            stretch.process (ins, m, outs, m);

            float* io[2] = { l + done, r + done };
            for (int i = 0; i < m; ++i)
            {
                for (int c = 0; c < 2; ++c)
                {
                    dry[c][pos] = in[c][(size_t) i];
                    const float d = dry[c][(pos + 1) % dry[c].size()];   // il campione di `delay` istanti fa
                    io[c][i] = neutral ? d : d + (outs[c][i] - d) * mix;
                }
                pos = (pos + 1) % dry[0].size();
            }
            done += m;
        }
    }

private:
    static constexpr double blockSec = 0.08, hopSec = 0.02;   // sul parlato la combinazione piu' pulita tra quelle provate (da 60 a 120 ms)
    static constexpr int chunk = 512;

    /** Tono della voce ogni 10 ms: l'ingresso portato a 16 kHz (media dei campioni come antialias). */
    void listen (int m)
    {
        const double step = rate / 16000.0;
        for (int i = 0; i < m; ++i)
        {
            acc += 0.5f * (in[0][(size_t) i] + in[1][(size_t) i]);
            ++accN;
            if ((phase += 1.0) < step) continue;
            phase -= step;
            history[(size_t) historyPos] = acc / (float) accN;
            historyPos = (historyPos + 1) % gender::kYinSpan;
            acc = 0.0f;
            accN = 0;
            if (++sinceDetect < 160) continue;
            sinceDetect = 0;
            float x[gender::kYinSpan];
            for (int k = 0; k < gender::kYinSpan; ++k) x[k] = history[(size_t) ((historyPos + k) % gender::kYinSpan)];
            f0 = gender::yinPitch16k (x);
        }
    }

    signalsmith::stretch::SignalsmithStretch<float> stretch;
    std::array<float, chunk> in[2] {}, wet[2] {};
    std::vector<float> dry[2];
    std::array<float, gender::kYinSpan> history {};
    double rate = 48000.0, phase = 0.0;
    size_t pos = 0;
    int delay = 0, historyPos = 0, sinceDetect = 0, accN = 0;
    float acc = 0.0f, f0 = 0.0f;
};
} // namespace fc
