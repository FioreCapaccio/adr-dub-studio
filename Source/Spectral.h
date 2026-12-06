#pragma once

#include <JuceHeader.h>
#include <signalsmith-linear/fft.h>
#include <array>
#include <atomic>
#include <complex>
#include <vector>

namespace fc
{
/** Scompone un segnale stereo in frequenze a blocchi sovrapposti (finestra a seno, passo di un quarto), lascia modificare ogni
    blocco e lo ricompone. Ritardo = lunghezza del blocco (2048 campioni fino a 48 kHz). */
class Stft
{
public:
    void prepare (double rate)
    {
        n = rate > 100000.0 ? 8192 : rate > 50000.0 ? 4096 : 2048;
        fft.resize ((size_t) n);
        window.resize ((size_t) n);
        for (int i = 0; i < n; ++i) window[(size_t) i] = std::sin (juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) n);
        for (int c = 0; c < 2; ++c) { in[c].assign ((size_t) n, 0.0f); out[c].assign ((size_t) n, 0.0f); spec[c].assign ((size_t) n / 2, {}); }
        time.assign ((size_t) n, 0.0f);
        pos = 0;
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { std::fill (in[c].begin(), in[c].end(), 0.0f); std::fill (out[c].begin(), out[c].end(), 0.0f); }
        pos = 0;
    }
    int size() const noexcept { return n; }

    /** Potenza del canale c alla frequenza di indice k (0 .. size/2). La continua e Nyquist stanno insieme nel primo elemento. */
    float power (int c, int k) const noexcept
    {
        if (k == 0) return spec[c][0].real() * spec[c][0].real();
        if (k == n / 2) return spec[c][0].imag() * spec[c][0].imag();
        return std::norm (spec[c][(size_t) k]);
    }
    /** Moltiplica i due canali per un guadagno per frequenza (size/2 + 1 valori). */
    void applyGains (const float* g) noexcept
    {
        for (auto& s : spec)
        {
            s[0] = { s[0].real() * g[0], s[0].imag() * g[n / 2] };
            for (int k = 1; k < n / 2; ++k) s[(size_t) k] *= g[k];
        }
    }

    template <typename Edit>
    void process (float* l, float* r, int num, Edit&& edit)
    {
        float* io[2] = { l, r };
        const float scale = 1.0f / (2.0f * (float) n);   // l'inversa non e' normalizzata, e quattro finestre si sommano a 2
        for (int i = 0; i < num; ++i)
        {
            for (int c = 0; c < 2; ++c) { in[c][(size_t) pos] = io[c][i]; io[c][i] = out[c][(size_t) pos]; out[c][(size_t) pos] = 0.0f; }
            pos = (pos + 1) % n;
            if (pos % (n / 4) != 0) continue;
            for (int c = 0; c < 2; ++c)
            {
                for (int k = 0; k < n; ++k) time[(size_t) k] = in[c][(size_t) ((pos + k) % n)] * window[(size_t) k];
                fft.fft (time.data(), spec[c].data());
            }
            edit();
            for (int c = 0; c < 2; ++c)
            {
                fft.ifft (spec[c].data(), time.data());
                for (int k = 0; k < n; ++k) out[c][(size_t) ((pos + k) % n)] += time[(size_t) k] * window[(size_t) k] * scale;
            }
        }
    }

private:
    signalsmith::linear::RealFFT<float> fft;
    std::vector<float> window, time, in[2], out[2];
    std::vector<std::complex<float>> spec[2];
    int n = 2048, pos = 0;
};

/** Riduzione del rumore: impara il profilo di un tratto senza voce, poi attenua ogni frequenza quanto e' vicina a quel rumore
    (filtro di Wiener con stima "decision directed", che non lascia i cinguettii della sottrazione secca). */
class NoiseReducer
{
public:
    static constexpr int maxBins = 4097;

    void prepare (double sampleRate)
    {
        const double oldRate = rate;
        const int oldN = stft.size();
        rate = sampleRate;
        stft.prepare (rate);
        if (profileFrames.load() > 0 && (stft.size() != oldN || std::abs (rate - oldRate) > 1.0))
        {
            std::vector<float> old ((size_t) (oldN / 2 + 1));
            for (size_t k = 0; k < old.size(); ++k) old[k] = profile[k].load();
            remap (old, oldRate, oldN);
        }
        gain.assign ((size_t) bins(), 1.0f);
        smoothed.assign ((size_t) bins(), 1.0f);
        shaped.assign ((size_t) bins(), 1.0f);
        clean.assign ((size_t) bins(), 0.0f);
    }
    void reset()   // il profilo resta
    {
        stft.reset();
        std::fill (smoothed.begin(), smoothed.end(), 1.0f);
        std::fill (clean.begin(), clean.end(), 0.0f);
    }

    int latency() const noexcept { return stft.size(); }
    int size() const noexcept { return stft.size(); }
    int bins() const noexcept { return stft.size() / 2 + 1; }
    double binHz() const noexcept { return rate / (double) stft.size(); }
    /** Potenza del rumore imparato e dell'ingresso di adesso, per il grafico. */
    float noiseAt (int k) const noexcept { return profile[(size_t) k].load(); }
    float inputAt (int k) const noexcept { return current[(size_t) k].load(); }

    void startLearn() noexcept { profileFrames = 0; learning = true; }
    void stopLearn() noexcept { learning = false; }
    bool isLearning() const noexcept { return learning.load(); }
    /** Secondi di rumore ascoltati (0 = nessun profilo). */
    double learnedSeconds() const noexcept { return profileFrames.load() * (stft.size() / 4) / rate; }

    /** Per la sessione: "frequenza;blocco;fotogrammi;profilo". Vuoto se non c'e' un profilo. */
    juce::String save() const
    {
        if (profileFrames.load() == 0) return {};
        std::vector<float> p ((size_t) bins());
        for (size_t k = 0; k < p.size(); ++k) p[k] = profile[k].load();
        return juce::String (rate) + ";" + juce::String (stft.size()) + ";" + juce::String (profileFrames.load()) + ";"
               + juce::MemoryBlock (p.data(), p.size() * sizeof (float)).toBase64Encoding();
    }
    void load (const juce::String& s)
    {
        learning = false;
        profileFrames = 0;
        const auto parts = juce::StringArray::fromTokens (s, ";", "");
        juce::MemoryBlock mb;
        if (parts.size() != 4 || ! mb.fromBase64Encoding (parts[3])) return;
        const int n = parts[1].getIntValue();
        if (n < 2 || n / 2 + 1 > maxBins || mb.getSize() != (size_t) (n / 2 + 1) * sizeof (float) || parts[0].getDoubleValue() <= 0.0) return;
        std::vector<float> p ((size_t) (n / 2 + 1));
        std::memcpy (p.data(), mb.getData(), mb.getSize());
        for (auto& v : p) if (! std::isfinite (v) || v < 0.0f) v = 0.0f;
        remap (p, parts[0].getDoubleValue(), n);
        profileFrames = juce::jmax (1, parts[2].getIntValue());
    }

    /** reductionDb = quanto scende al massimo il rumore, sensDb = quanto sopra il profilo si considera ancora rumore.
        Ritorna la riduzione media (dB) dell'ultimo blocco, per il misuratore. */
    float process (float* l, float* r, int num, float reductionDb, float sensDb, float releaseMs)
    {
        const float floorGain = std::pow (10.0f, -reductionDb * 0.05f), over = std::pow (10.0f, sensDb * 0.1f);
        const float rel = std::exp (-(float) (stft.size() / 4) / (float) (rate * releaseMs * 0.001));
        stft.process (l, r, num, [&]
        {
            const int last = bins() - 1;
            bool learn = learning.load();
            const bool listening = learn;
            if (learn)   // a trasporto fermo arriva silenzio digitale: non e' il rumore da imparare
            {
                float total = 0.0f;
                for (int k = 0; k <= last; ++k) total += stft.power (0, k) + stft.power (1, k);
                learn = total > 1.0e-9f;
            }
            const int frame = learn ? ++profileFrames : profileFrames.load();
            const bool active = ! listening && frame > 0;
            double before = 0.0, after = 0.0;
            for (int k = 0; k <= last; ++k)
            {
                const float p = 0.5f * (stft.power (0, k) + stft.power (1, k));
                current[(size_t) k] = p;
                if (learn)   // media di tutti i blocchi ascoltati
                {
                    const float mean = frame > 1 ? profile[(size_t) k].load() : 0.0f;
                    profile[(size_t) k] = mean + (p - mean) / (float) frame;
                }
                float g = 1.0f;
                const float noise = profile[(size_t) k].load() * over;
                if (active && noise > 1.0e-12f)
                {
                    const float xi = 0.96f * clean[(size_t) k] / noise + 0.04f * juce::jmax (0.0f, p / noise - 1.0f);
                    g = juce::jmax (floorGain, xi / (1.0f + xi));
                    clean[(size_t) k] = g * g * p;
                    if (g < smoothed[(size_t) k]) g += (smoothed[(size_t) k] - g) * rel;   // scende piano: le code delle parole restano
                }
                smoothed[(size_t) k] = g;
                gain[(size_t) k] = g;
            }
            for (int k = 0; k <= last; ++k)   // media con le frequenze vicine
            {
                shaped[(size_t) k] = 0.25f * gain[(size_t) juce::jmax (0, k - 1)] + 0.5f * gain[(size_t) k] + 0.25f * gain[(size_t) juce::jmin (last, k + 1)];
                const double p = current[(size_t) k].load();
                before += p;
                after += p * shaped[(size_t) k] * shaped[(size_t) k];
            }
            stft.applyGains (shaped.data());
            reduced = after > 0.0 ? (float) (10.0 * std::log10 (before / after)) : 0.0f;
        });
        return reduced;
    }

private:
    void remap (const std::vector<float>& old, double oldRate, int oldN)
    {
        // il rumore per frequenza cresce con la lunghezza del blocco e con la frequenza di campionamento
        const float level = (float) ((stft.size() * rate) / (oldN * oldRate));
        for (int k = 0; k < bins(); ++k)
        {
            const double at = juce::jmin ((double) old.size() - 1.0, k * (rate / stft.size()) / (oldRate / oldN));
            const auto i = (size_t) at;
            const float f = (float) (at - (double) i);
            profile[(size_t) k] = level * (old[i] * (1.0f - f) + old[juce::jmin (i + 1, old.size() - 1)] * f);
        }
    }

    Stft stft;
    double rate = 48000.0;
    std::array<std::atomic<float>, maxBins> profile {}, current {};
    std::atomic<int> profileFrames { 0 };
    std::atomic<bool> learning { false };
    std::vector<float> gain, smoothed, shaped, clean;
    float reduced = 0.0f;
};
} // namespace fc
