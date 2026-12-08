#pragma once

#include <JuceHeader.h>
#include "Settings.h"
#include <signalsmith-linear/fft.h>
#include <algorithm>
#include <array>
#include <complex>
#include <vector>

/** "Clona riverbero": dalle code dopo le parole si ricava, per ottave, quanto dura il riverbero e quanto e' forte rispetto al
    suono diretto; poi si ricostruisce una risposta all'impulso con le stesse due misure.
    shortcut: e' un modello statistico della stanza (niente prime riflessioni vere); per una copia esatta servirebbe l'impulso. */
namespace fc::reverbclone
{
constexpr int numBands = 7;   // ottave da 125 Hz a 8 kHz
inline float bandHz (int b) { return 125.0f * (float) (1 << b); }

struct Profile
{
    std::array<float, numBands> rt {}, ratio {};   // durata della coda (s) ed energia riverberata / diretta

    bool valid() const { return rt[0] > 0.0f; }
    float longest() const { return *std::max_element (rt.begin(), rt.end()); }
    float typicalRt() const { return (rt[2] + rt[3] + rt[4]) / 3.0f; }                                   // 500 Hz - 2 kHz
    float typicalDb() const { return 10.0f * std::log10 ((ratio[2] + ratio[3] + ratio[4]) / 3.0f + 1.0e-6f); }

    juce::String save() const
    {
        if (! valid()) return {};
        juce::StringArray v;
        for (float x : rt) v.add (juce::String (x, 3));
        for (float x : ratio) v.add (juce::String (x, 5));
        return v.joinIntoString (" ");
    }
    static Profile load (const juce::String& s)
    {
        Profile p;
        const auto v = juce::StringArray::fromTokens (s, " ", "");
        if (v.size() != 2 * numBands) return p;
        for (int b = 0; b < numBands; ++b)
        {
            p.rt[(size_t) b] = juce::jlimit (0.05f, 6.0f, v[b].getFloatValue());
            p.ratio[(size_t) b] = juce::jlimit (0.0f, 4.0f, v[numBands + b].getFloatValue());
        }
        return p;
    }
};

/** Il riverbero di una registrazione parlata, oppure un profilo non valido se non si sentono abbastanza code. */
inline Profile estimate (const float* x, int n, double rate)
{
    Profile out;
    const int size = rate > 50000.0 ? 2048 : 1024, hop = size / 4;
    const int frames = (n - size) / hop + 1;
    if (n < size || frames < 40) return out;

    signalsmith::linear::RealFFT<float> fft;
    fft.resize ((size_t) size);
    std::vector<float> time ((size_t) size), window ((size_t) size);
    std::vector<std::complex<float>> spec ((size_t) size / 2);
    for (int i = 0; i < size; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
    std::array<std::vector<double>, numBands> raw;
    for (auto& r : raw) r.assign ((size_t) frames, 0.0);
    for (int f = 0; f < frames; ++f)
    {
        for (int i = 0; i < size; ++i) time[(size_t) i] = x[f * hop + i] * window[(size_t) i];
        fft.fft (time.data(), spec.data());
        for (int k = 1; k < size / 2; ++k)
        {
            const int b = (int) std::floor (std::log2 ((double) k * rate / size / 125.0) + 0.5);
            if (b >= 0 && b < numBands) raw[(size_t) b][(size_t) f] += std::norm (spec[(size_t) k]);
        }
    }

    const double frameSec = hop / rate;
    std::array<float, numBands> rt {}, ratio {};
    std::vector<double> power ((size_t) frames), db ((size_t) frames);
    int measured = 0;
    for (int b = 0; b < numBands; ++b)
    {
        for (int f = 0; f < frames; ++f)   // media su 5 fotogrammi: le code sono rumore e oscillano
        {
            double sum = 0.0;
            for (int j = -2; j <= 2; ++j) sum += raw[(size_t) b][(size_t) juce::jlimit (0, frames - 1, f + j)];
            power[(size_t) f] = sum / 5.0;
            db[(size_t) f] = 10.0 * std::log10 (sum / 5.0 + 1.0e-20);
        }
        auto sorted = db;
        std::sort (sorted.begin(), sorted.end());
        const double floorDb = sorted[(size_t) (frames / 20)], peakDb = sorted[(size_t) (frames * 19 / 20)];
        const double startMin = juce::jmax (peakDb - 30.0, floorDb + 20.0, -90.0);

        std::vector<float> times, amounts;
        for (int i = 0; i + 1 < frames;)
        {
            if (db[(size_t) i] < startMin) { ++i; continue; }
            int low = i;   // si segue la discesa finche' non risale o arriva al rumore di fondo
            for (int j = i + 1; j < frames && db[(size_t) j] > floorDb + 8.0 && db[(size_t) j] > -120.0 && db[(size_t) j] <= db[(size_t) low] + 4.0; ++j)
                if (db[(size_t) j] < db[(size_t) low]) low = j;
            if (db[(size_t) i] - db[(size_t) low] < 15.0) { ++i; continue; }

            int end = i;   // fine del suono diretto
            while (end < low && db[(size_t) end + 1] > db[(size_t) i] - 3.0) ++end;
            int from = juce::jmin (low, end + 6);   // oltre il salto e la lunghezza della finestra
            while (from < low && db[(size_t) from] > db[(size_t) end] - 5.0) ++from;
            i = low + 1;
            int to = from;   // solo i primi 30 dB (come il T30): piu' giu' c'e' il fondo, che falsa la pendenza
            while (to < low && db[(size_t) to + 1] > db[(size_t) from] - 30.0) ++to;
            const int m = to - from + 1;
            if (m < 8 || db[(size_t) from] - db[(size_t) to] < 8.0) continue;

            double st = 0, sy = 0, stt = 0, sty = 0, syy = 0;
            for (int j = from; j <= to; ++j)
            {
                const double t = (j - end) * frameSec, y = db[(size_t) j];
                st += t; sy += y; stt += t * t; sty += t * y; syy += y * y;
            }
            const double vt = stt - st * st / m, vy = syy - sy * sy / m, cov = sty - st * sy / m;
            if (vt <= 0.0 || vy <= 0.0 || cov >= 0.0 || cov * cov / (vt * vy) < 0.85) continue;   // non e' una coda regolare
            const double slope = cov / vt, atZero = (sy - slope * st) / m, seconds = -60.0 / slope;
            if (seconds < 0.05 || seconds > 6.0) continue;
            auto level = [&] (int a, int z)
            {
                double sum = 0.0;
                for (int j = juce::jmax (0, a); j <= juce::jmax (0, z); ++j) sum += power[(size_t) j];
                return sum / (juce::jmax (0, z) - juce::jmax (0, a) + 1);
            };
            auto tailAt = [&] (int j) { return std::pow (10.0, (atZero + slope * (j - end) * frameSec) * 0.1); };
            // il diretto si ferma dove la potenza passa a meta' strada tra il livello di prima e la coda prolungata fin li'
            const double held = level (end - 14, end - 5);
            int stopped = from;
            while (stopped > juce::jmax (0, end - 12) && power[(size_t) stopped] < 0.5 * (held + juce::jmin (tailAt (stopped), 0.5 * held))) --stopped;
            times.push_back ((float) seconds);
            amounts.push_back ((float) (tailAt (stopped) / (level (stopped - 14, stopped - 5) + 1.0e-20)));
        }

        if (times.size() < 2) continue;
        std::sort (times.begin(), times.end());
        std::sort (amounts.begin(), amounts.end());
        rt[(size_t) b] = times[(times.size() - 1) / 2];
        // le parole non si spengono di colpo (circa 30 ms, tarato su parlato vero): la coda si legge quel tanto piu' avanti
        const double share = juce::jlimit (0.001, 0.8, amounts[(amounts.size() - 1) / 2] * std::pow (10.0, -6.0 * 0.03 / rt[(size_t) b]));
        ratio[(size_t) b] = (float) (share / (1.0 - share));
        ++measured;
    }

    if (measured < 3) return out;
    for (int b = 0; b < numBands; ++b)   // le ottave senza code prendono la vicina
    {
        for (int d = 1; rt[(size_t) b] <= 0.0f && d < numBands; ++d)
            for (int other : { b - d, b + d })
                if (rt[(size_t) b] <= 0.0f && other >= 0 && other < numBands && rt[(size_t) other] > 0.0f)
                {
                    rt[(size_t) b] = rt[(size_t) other];
                    ratio[(size_t) b] = ratio[(size_t) other];
                }
    }
    out.rt = rt;
    out.ratio = ratio;
    if (out.typicalRt() < 0.2f) return {};   // cosi' corta e' la fine naturale della voce, non una stanza
    return out;
}

/** La risposta all'impulso (stereo, i due lati diversi) del solo riverbero: il diretto lo lascia passare l'effetto. */
inline juce::AudioBuffer<float> impulse (const Profile& p, double rate, float lengthScale, float preDelayMs)
{
    const int pre = juce::jmax (0, (int) (rate * preDelayMs * 0.001));
    const int len = (int) (rate * juce::jlimit (0.1f, 6.0f, p.longest() * lengthScale));
    juce::AudioBuffer<float> ir (2, pre + len);
    ir.clear();
    juce::Random random (1234);   // sempre uguale: l'export non cambia da una volta all'altra
    std::vector<float> noise ((size_t) len);
    for (int c = 0; c < 2; ++c)
        for (int b = 0; b < numBands; ++b)
        {
            const double lo = bandHz (b) / juce::MathConstants<double>::sqrt2;
            const double hi = juce::jmin (rate * 0.45, b == numBands - 1 ? 16000.0 : bandHz (b) * juce::MathConstants<double>::sqrt2);
            for (auto& v : noise) v = random.nextFloat() * 2.0f - 1.0f;
            if (lo >= hi) continue;
            juce::IIRFilter filters[4];
            for (int i = 0; i < 4; ++i)
            {
                filters[i].setCoefficients (i < 2 ? juce::IIRCoefficients::makeHighPass (rate, lo) : juce::IIRCoefficients::makeLowPass (rate, hi));
                filters[i].processSamples (noise.data(), len);
            }
            const double decay = std::exp (-6.9078 / (rate * juce::jmax (0.05f, p.rt[(size_t) b] * lengthScale)));   // -60 dB in rt secondi
            double envelope = 1.0, energy = 0.0;
            for (auto& v : noise) { v = (float) (v * envelope); envelope *= decay; energy += (double) v * v; }
            if (energy <= 0.0) continue;
            // per un ingresso a banda larga l'energia di ogni ottava pesa quanto la sua larghezza
            const double gain = std::sqrt (p.ratio[(size_t) b] * (hi - lo) / (rate * 0.5) / energy);
            ir.addFrom (c, pre, noise.data(), len, (float) gain);
        }
    const int fade = juce::jmin (len, (int) (rate * 0.003));
    ir.applyGainRamp (pre, fade, 0.0f, 1.0f);
    return ir;
}

/** Misura il riverbero tra i campioni 'from' e 'to' (al massimo un minuto) e, se c'e', lo tiene da parte per gli effetti nuovi. */
inline Profile copyFrom (const juce::AudioBuffer<float>& audio, juce::int64 from, juce::int64 to, double rate, const juce::String& name)
{
    from = juce::jmax<juce::int64> (0, from);
    const int n = (int) juce::jlimit<juce::int64> (0, (juce::int64) (rate * 60.0), juce::jmin (to, (juce::int64) audio.getNumSamples()) - from);
    if (n <= 0 || audio.getNumChannels() == 0) return {};
    std::vector<float> mono ((size_t) n, 0.0f);
    for (int c = 0; c < audio.getNumChannels(); ++c)
        juce::FloatVectorOperations::addWithMultiply (mono.data(), audio.getReadPointer (c) + from, 1.0f / (float) audio.getNumChannels(), n);
    const auto p = estimate (mono.data(), n, rate);
    if (p.valid())
    {
        settings().setValue ("clonedReverb", p.save());
        settings().setValue ("clonedReverbFrom", name);
    }
    return p;
}
} // namespace fc::reverbclone
