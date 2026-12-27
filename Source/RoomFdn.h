#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <vector>

namespace fc
{
/** Riverbero a stanza: prime riflessioni (derivate dalla dimensione) + coda a 8 linee di ritardo con matrice di Householder.
    Ogni linea ha il suo guadagno per fare esattamente il tempo di decadimento chiesto, e un passa-basso per le alte frequenze che
    muoiono prima (smorzamento). Restituisce solo la stanza, senza il diretto. */
class RoomFdn
{
public:
    static constexpr int N = 8;

    void prepare (double r)
    {
        rate = r;
        const double k = rate / 48000.0;
        for (int i = 0; i < N; ++i) line[(size_t) i].assign ((size_t) (1.7 * kBase[i] * k) + 8, 0.0f);
        for (int i = 0; i < 2; ++i) { ap[(size_t) i].assign ((size_t) (kAp[i] * k) + 2, 0.0f); }
        er.assign ((size_t) (0.25 * rate) + 2, 0.0f);
        reset();
        lastKey = -1.0f;
    }

    void reset()
    {
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& a : ap) std::fill (a.begin(), a.end(), 0.0f);
        std::fill (er.begin(), er.end(), 0.0f);
        pos.fill (0); apPos.fill (0); erPos = 0;
        lp.fill (0.0f);
    }

    /** size 0..1, damp 0..1 (alte frequenze), width 0..1, decay in secondi (-60 dB), early 0..1 (livello prime riflessioni). */
    void setParams (float size, float damp, float width, float decay, float early)
    {
        const float key = size * 7.0f + damp * 13.0f + decay * 31.0f + width * 3.0f + early * 5.0f;
        w = width; erGain = early;
        if (key == lastKey) return;
        lastKey = key;
        const double k = rate / 48000.0;
        const float scale = 0.12f + 1.5f * size;
        const float dHf = decay * (1.0f - 0.92f * damp);   // le alte frequenze durano meno
        const float c = std::cos (juce::MathConstants<float>::twoPi * 4000.0f / (float) rate);
        for (int i = 0; i < N; ++i)
        {
            len[(size_t) i] = juce::jmax (4, (int) (kBase[i] * scale * k));
            const float secs = (float) len[(size_t) i] / (float) rate;
            const float gLf = std::pow (10.0f, -3.0f * secs / decay), gHf = std::pow (10.0f, -3.0f * secs / dHf);
            const float r2 = juce::jmin (1.0f, gHf / gLf) * juce::jmin (1.0f, gHf / gLf);
            // passa-basso a un polo che a 4 kHz ha il guadagno richiesto
            float kk = 0.0f;
            if (r2 < 0.9999f)
            {
                const float a = 1.0f - r2 * c, disc = a * a - (1.0f - r2) * (1.0f - r2);
                kk = (a - std::sqrt (juce::jmax (0.0f, disc))) / (1.0f - r2);
            }
            lpK[(size_t) i] = juce::jlimit (0.0f, 0.97f, kk);
            lpG[(size_t) i] = gLf * (1.0f - lpK[(size_t) i]);
        }
        const float e = 0.15f + 1.35f * size;
        for (int i = 0; i < 8; ++i)
        {
            erL[(size_t) i] = juce::jlimit (1, (int) er.size() - 1, (int) (kErL[i] * e * 0.001 * rate));
            erR[(size_t) i] = juce::jlimit (1, (int) er.size() - 1, (int) (kErR[i] * e * 0.001 * rate));
            erA[(size_t) i] = ((i & 1) ? -1.0f : 1.0f) * std::pow (0.8f, (float) i);
        }
    }

    void process (const float* in, float* outL, float* outR, int n)
    {
        for (int s = 0; s < n; ++s)
        {
            float x = in[s];
            er[(size_t) erPos] = x;
            float eL = 0.0f, eR = 0.0f;
            const int ne = (int) er.size();
            for (int t = 0; t < 8; ++t)
            {
                eL += erA[(size_t) t] * er[(size_t) ((erPos - erL[(size_t) t] + ne) % ne)];
                eR += erA[(size_t) t] * er[(size_t) ((erPos - erR[(size_t) t] + ne) % ne)];
            }
            erPos = (erPos + 1) % ne;
            for (int i = 0; i < 2; ++i)   // due passa-tutto in serie: la coda comincia diffusa
            {
                auto& a = ap[(size_t) i];
                const int m = (int) (kAp[i] * rate / 48000.0), ia = apPos[(size_t) i];
                const float d = a[(size_t) ia];
                const float v = x - 0.6f * d;
                a[(size_t) ia] = v;
                x = d + 0.6f * v;
                apPos[(size_t) i] = (ia + 1) % juce::jmax (1, juce::jmin (m, (int) a.size()));
            }
            std::array<float, N> u;
            float sum = 0.0f;
            for (int i = 0; i < N; ++i)
            {
                auto& l = line[(size_t) i];
                const int sz = (int) l.size();
                const float y = l[(size_t) ((pos[(size_t) i] - len[(size_t) i] + sz) % sz)];
                lp[(size_t) i] = lpG[(size_t) i] * y + lpK[(size_t) i] * lp[(size_t) i];
                u[(size_t) i] = lp[(size_t) i];
                sum += u[(size_t) i];
            }
            const float h = sum * (2.0f / N);
            float l2 = 0.0f, r2 = 0.0f;
            for (int i = 0; i < N; ++i)
            {
                auto& l = line[(size_t) i];
                l[(size_t) pos[(size_t) i]] = u[(size_t) i] - h + x * kIn[i];
                pos[(size_t) i] = (pos[(size_t) i] + 1) % (int) l.size();
                ((i & 1) ? r2 : l2) += kOut[i] * u[(size_t) i];
            }
            const float lateL = l2 * 1.5f, lateR = r2 * 1.5f, m = 0.5f * (lateL + lateR), sd = 0.5f * (lateL - lateR) * w;
            outL[s] = m + sd + erGain * 1.25f * eL;
            outR[s] = m - sd + erGain * 1.25f * eR;
        }
    }

private:
    static constexpr int kBase[N] = { 1031, 1327, 1523, 1801, 2111, 2381, 2693, 2999 };
    static constexpr int kAp[2] = { 113, 337 };
    static constexpr float kIn[N] = { 0.35f, -0.35f, 0.35f, 0.35f, -0.35f, 0.35f, -0.35f, -0.35f };
    static constexpr float kOut[N] = { 1.0f, 1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f };
    static constexpr double kErL[8] = { 5.1, 9.7, 14.3, 21.9, 28.7, 37.3, 46.1, 57.7 };
    static constexpr double kErR[8] = { 6.9, 11.3, 17.9, 24.3, 33.1, 41.9, 52.3, 63.9 };

    double rate = 48000.0;
    std::array<std::vector<float>, N> line;
    std::array<std::vector<float>, 2> ap;
    std::vector<float> er;
    std::array<int, N> pos {}, len {};
    std::array<int, 2> apPos {};
    std::array<float, N> lp {}, lpK {}, lpG {};
    std::array<int, 8> erL {}, erR {};
    std::array<float, 8> erA {};
    int erPos = 0;
    float w = 1.0f, erGain = 0.5f, lastKey = -1.0f;
};
}
