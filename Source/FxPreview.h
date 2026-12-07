#pragma once

#include "BuiltinFx.h"
#include "Model.h"

namespace fc
{
/** Il pezzo di clip che si ascolta nell'anteprima di un effetto (stereo, alla frequenza della scheda). */
struct PreviewSource
{
    juce::AudioBuffer<float> audio;
    juce::String name;
    bool isEmpty() const noexcept { return audio.getNumSamples() == 0; }
};

inline PreviewSource previewOfClip (const Clip&, float trimDb, int64_t playhead, double rate);

/** Il clip selezionato; altrimenti quello sotto la testina (o il primo) della traccia a cui si aggiunge l'effetto, o della traccia selezionata
    per master e bus. Al massimo 30 secondi, dalla testina se e' dentro il clip, col guadagno del clip e quello in ingresso della traccia. */
inline PreviewSource makePreviewSource (const Session& s, const TrackLive* target, const std::set<int64_t>& selection,
                                        int selectedTrackId, int64_t playhead, double rate)
{
    const auto usable = [] (const Clip& c) { return c.asset != nullptr && ! c.asset->offline && c.asset->audio.getNumSamples() > 0 && c.length > 0; };
    const Clip* clip = nullptr;
    const Track* track = nullptr;
    for (auto& t : s.tracks)
        for (auto& c : t.clips)
            if (clip == nullptr && selection.count (c.id) != 0 && usable (c)) { clip = &c; track = &t; }
    for (const bool wantTarget : { true, false })
        for (auto& t : s.tracks)
        {
            if (clip != nullptr || (wantTarget ? t.live.get() != target : t.id != selectedTrackId)) continue;
            for (auto& c : t.clips)
                if (usable (c) && ! c.muted && (clip == nullptr || (playhead >= c.start && playhead < c.end()))) { clip = &c; track = &t; }
        }

    if (clip == nullptr) return {};
    return previewOfClip (*clip, track->live->trimDb.load(), playhead, rate);
}

/** Il pezzo di uno spezzone da ascoltare (vedi makePreviewSource). */
inline PreviewSource previewOfClip (const Clip& c, float trimDb, int64_t playhead, double rate)
{
    PreviewSource out;
    const auto* clip = &c;
    const auto& in = clip->asset->audio;
    const int64_t end = juce::jmin (clip->offset + clip->length, (int64_t) in.getNumSamples());
    int64_t from = clip->offset;
    if (playhead >= clip->start && playhead < clip->end()) from += playhead - clip->start;
    from = juce::jlimit (clip->offset, juce::jmax (clip->offset, end - (int64_t) (rate * 2.0)), from);   // almeno 2 secondi, se ci sono
    const int n = (int) juce::jmin (end - from, (int64_t) (rate * 30.0));
    if (n <= 0) return out;

    out.audio.setSize (2, n);
    for (int ch = 0; ch < 2; ++ch) out.audio.copyFrom (ch, 0, in, juce::jmin (ch, in.getNumChannels() - 1), (int) from, n);
    out.audio.applyGain (juce::Decibels::decibelsToGain (clip->gainDb + trimDb));
    const int fade = juce::jmin (n / 2, (int) (rate * 0.005));   // niente scatto quando il ciclo ricomincia
    out.audio.applyGainRamp (0, fade, 0.0f, 1.0f);
    out.audio.applyGainRamp (n - fade, fade, 1.0f, 0.0f);
    out.name = clip->name.isNotEmpty() ? clip->name : clip->asset->name;
    return out;
}

/** Per l'anteprima della riduzione del rumore: impara dal mezzo secondo piu' basso del clip (il silenzio digitale non vale). */
inline void learnFromQuietest (BuiltinFx& fx, const juce::AudioBuffer<float>& audio)
{
    auto* nr = fx.noiseReducer();
    if (nr == nullptr || nr->learnedSeconds() > 0.0) return;
    const int total = audio.getNumSamples(), len = juce::jmin (total, (int) (fx.currentRate() * 0.5));
    int best = 0;
    float quiet = std::numeric_limits<float>::max();
    for (int at = 0; at + len <= total; at += juce::jmax (1, len / 2))
    {
        const float level = audio.getRMSLevel (0, at, len);
        if (level > 1.0e-5f && level < quiet) { quiet = level; best = at; }
    }
    juce::AudioBuffer<float> piece (2, len);
    for (int c = 0; c < 2; ++c) piece.copyFrom (c, 0, audio, c, best, len);
    juce::MidiBuffer midi;
    nr->startLearn();
    fx.processBlock (piece, midi);
    nr->stopLearn();
    fx.reset();
}

/** Suona in ciclo la sorgente attraverso un effetto, sulla scheda del motore ma senza toccare il trasporto.
    set() si chiama solo con il lettore staccato dalla scheda. */
class FxPreviewPlayer : public juce::AudioIODeviceCallback
{
public:
    static constexpr int kBlock = 512;

    void set (juce::AudioProcessor* p, const juce::AudioBuffer<float>* a, const std::atomic<bool>* b) { fx = p; audio = a; bypass = b; }

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int num,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], num);
        if (audio == nullptr || audio->getNumSamples() == 0) return;
        juce::MidiBuffer midi;
        for (int done = 0; done < num;)
        {
            const int n = juce::jmin (num - done, kBlock);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i) scratch.setSample (c, i, audio->getSample (c, (pos + i) % audio->getNumSamples()));
            pos = (pos + n) % audio->getNumSamples();
            if (fx != nullptr && ! (bypass != nullptr && bypass->load()))
            {
                juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), 2, n);
                fx->processBlock (view, midi);
            }
            for (int c = 0; c < juce::jmin (2, numOut); ++c)
                if (out[c] != nullptr) juce::FloatVectorOperations::copy (out[c] + done, scratch.getReadPointer (c), n);
            done += n;
        }
    }
    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}

private:
    juce::AudioProcessor* fx = nullptr;
    const juce::AudioBuffer<float>* audio = nullptr;
    const std::atomic<bool>* bypass = nullptr;
    juce::AudioBuffer<float> scratch { 2, kBlock };
    int pos = 0;
};
} // namespace fc
