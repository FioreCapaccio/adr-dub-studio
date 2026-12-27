#pragma once

#include "RoomFdn.h"
#include <JuceHeader.h>
#include "PitchShifter.h"
#include "ReverbClone.h"
#include "Spectral.h"
#include <array>
#include <vector>

namespace fc
{
/** Effetti integrati ("ADR Built-in"): processori stereo semplici, senza dipendenze esterne, che si inseriscono come i VST3
    (stessa catena di insert, stesso PDC, stesso export). L'editor e' quello generico di JUCE; lo stato e' l'insieme dei parametri. */
class BuiltinFx : public juce::AudioProcessor
{
public:
    enum Kind { Filter, DeEsser, Gate, Multiband, Reverb, Delay, Saturator, Chorus, Pitch, Scene, Compressor, Denoise, CurveEq, CloneReverb, Outdoor, numKinds };
    static constexpr const char* formatName = "ADR Built-in";

    explicit BuiltinFx (Kind);

    static juce::String kindName (Kind);
    static juce::String kindHelp (Kind);
    static juce::String kindCategory (Kind);   // Filtro, Dinamica, Spazio, Colore, Modulazione
    static juce::String kindBadge (Kind);      // sigla di 1-2 lettere per le icone

    /** Come l'editor dispone i controlli: gruppi di manopole (o interruttori) con un titolo; 'meter' >= 0 aggiunge il misuratore di riduzione. */
    struct Knob { juce::String id, label; };
    struct Group { juce::String title; std::vector<Knob> knobs; int meter = -1; bool newRow = false; };
    static std::vector<Group> layout (Kind);
    /** Impostazioni pronte, mostrate come tasti nell'editor (vuoto se l'effetto non ne ha). */
    struct Preset { juce::String name; std::vector<std::pair<const char*, float>> values; };
    static std::vector<Preset> presets (Kind);
    /** Riduzione di guadagno in dB (>= 0) letta dall'editor: de-esser e gate usano il misuratore 0, il multibanda 0..2. */
    float meterDb (int i) const noexcept { return meters[(size_t) i].load(); }
    /** Riduzione (dB) del compressore per un ingresso di `inDb`, con ginocchio morbido: la usano l'audio e il grafico. */
    static float compReductionDb (float inDb, float thr, float ratio, float knee) noexcept
    {
        const float over = inDb - thr, slope = 1.0f - 1.0f / ratio;
        if (2.0f * over <= -knee) return 0.0f;
        if (2.0f * over < knee) return slope * (over + 0.5f * knee) * (over + 0.5f * knee) / (2.0f * knee);
        return slope * over;
    }
    // EQ a curva libera: 31 punti a terzi d'ottava da 20 Hz a 20 kHz
    static constexpr int numBands = 31;
    static float bandHz (int i) noexcept { return 20.0f * std::pow (1000.0f, (float) i / (float) (numBands - 1)); }
    static const char* bandId (int i) noexcept;
    /** La curva disegnata (dB) alla frequenza hz: tra un punto e l'altro si va in linea retta sulla scala logaritmica. */
    float curveDbAt (float hz) const noexcept;
    /** Riduzione del rumore (nullptr per gli altri effetti): l'editor la usa per imparare e disegnare il profilo. */
    NoiseReducer* noiseReducer() const noexcept { return reducer.get(); }
    /** Equalizzatore a curva creato da "Equalizzazione come...": da dove e' copiata (vuoto = messo a mano). */
    juce::String eqFrom;
    // Clona riverbero: il profilo copiato da uno spezzone (clic destro > Copia il riverbero)
    const reverbclone::Profile& clonedReverb() const noexcept { return cloned; }
    const juce::String& clonedFrom() const noexcept { return clonedName; }
    /** Prende l'ultimo riverbero copiato. */
    void useCopiedReverb();
    /** Ricostruisce la risposta all'impulso se profilo, durata o pre-ritardo sono cambiati (mai dal thread audio). */
    void refreshReverb (bool force = false);
    /** Risposta in ampiezza (dB) del filtro HP/LP (e della risonanza delle voci ambientate) alla frequenza hz, per disegnare la curva. */
    float filterResponseDb (float hz) const;
    /** Descrizione da salvare nella sessione (format "ADR Built-in", identificatore "builtin:<id>"). */
    static juce::PluginDescription describe (Kind);
    /** Crea l'effetto descritto, oppure nullptr se la descrizione non e' di un integrato. */
    static std::unique_ptr<BuiltinFx> create (const juce::PluginDescription&);

    // Dati per la grafica dell'editor: scritti dal thread audio, letti dall'interfaccia.
    static constexpr int scopeLen = 400, specLen = 8192;
    /** Picchi (lineari) di una fetta di 10 ms: ingresso, uscita, banda delle sibilanti (solo de-esser). */
    struct Peaks { float in, out, det; };
    /** age 0 = l'ultima fetta completa. */
    Peaks scopeAt (int age) const noexcept
    {
        const auto& s = scope[(size_t) ((scopeHead.load() - 1 - age + 2 * scopeLen) % scopeLen)];
        return { s.in.load(), s.out.load(), s.det.load() };
    }
    /** Ultimi specLen campioni d'ingresso (mono), dal piu' vecchio. */
    void copyInput (float* dest) const noexcept
    {
        const int head = specHead.load();
        for (int i = 0; i < specLen; ++i) dest[i] = specRing[(size_t) ((head + i) % specLen)].load (std::memory_order_relaxed);
    }
    double currentRate() const noexcept { return rate; }

    Kind getKind() const noexcept { return kind; }
    /** Traccia o spezzone mono: l'effetto si applica ma non apre la stereofonia (destra = sinistra). Da chiamare prima di processBlock. */
    static void setMono (juce::AudioProcessor& p, bool m) { if (auto* fx = dynamic_cast<BuiltinFx*> (&p)) fx->mono = m; }

    /** Parametro per identificatore (nei test). */
    juce::RangedAudioParameter* param (const juce::String& id) const;

    const juce::String getName() const override { return kindName (kind); }
    void prepareToPlay (double rate, int maxBlock) override;
    void releaseResources() override {}
    void reset() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

private:
    float get (int i) const { return static_cast<juce::AudioParameterFloat*> (params[(size_t) i])->get(); }
    void addFloat (const juce::String& id, const juce::String& name, float lo, float hi, float def, const juce::String& unit = {}, float centre = 0.0f);
    void addBool (const juce::String& id, const juce::String& name, bool def);
    bool getBool (int i) const { return static_cast<juce::AudioParameterBool*> (params[(size_t) i])->get(); }

    void doFilter (juce::AudioBuffer<float>&);
    void doDeEsser (juce::AudioBuffer<float>&);
    void doGate (juce::AudioBuffer<float>&);
    void doMultiband (juce::AudioBuffer<float>&);
    void doReverb (juce::AudioBuffer<float>&);
    void doDelay (juce::AudioBuffer<float>&);
    void doSaturator (juce::AudioBuffer<float>&);
    void doChorus (juce::AudioBuffer<float>&);
    void doPitch (juce::AudioBuffer<float>&);
    void doScene (juce::AudioBuffer<float>&);
    void doCompressor (juce::AudioBuffer<float>&);
    void doDenoise (juce::AudioBuffer<float>&);
    void doOutdoor (juce::AudioBuffer<float>&);
    void doCurveEq (juce::AudioBuffer<float>&);
    void doCloneReverb (juce::AudioBuffer<float>&);

    void process (juce::AudioBuffer<float>&);

    Kind kind;
    std::array<std::atomic<float>, 3> meters {};
    struct Slice { std::atomic<float> in { 0.0f }, out { 0.0f }, det { 0.0f }; };
    std::array<Slice, scopeLen> scope;
    std::array<std::atomic<float>, specLen> specRing {};
    std::atomic<int> scopeHead { 0 }, specHead { 0 };
    int sliceFill = 0;
    float inPk = 0.0f, outPk = 0.0f, detPk = 0.0f;
    std::vector<juce::RangedAudioParameter*> params;   // di proprieta' del processore (addParameter)
    double rate = 48000.0;

    // filtri (filtro HP/LP, de-esser, tono della saturazione): [canale][stadio]
    std::array<std::array<juce::IIRFilter, 2>, 2> hp, lp;
    float lastHp = -1.0f, lastLp = -1.0f;
    // dinamica
    float env = 0.0f, gainNow = 1.0f;
    bool gateOpen = false;
    // multibanda: 6 filtri LR4 (2 biquad ciascuno) per canale, e riduzione di guadagno (dB) di ogni banda
    std::array<std::array<std::array<juce::IIRFilter, 2>, 2>, 6> mbf;
    std::array<float, 3> mbGr {};
    float mbXo1 = -1.0f, mbXo2 = -1.0f;
    // riverbero, delay, chorus
    juce::Reverb reverb;   // solo per le voci ambientate
    RoomFdn fdn;           // il riverbero
    float reverbDry = -1.0f;
    std::array<std::vector<float>, 2> ring;
    int ringPos = 0;
    float delayNow = -1.0f;
    std::array<float, 2> fbLp {};
    double lfoPhase = 0.0;
    std::unique_ptr<PitchShifter> shifter;   // solo per il pitch
    // voci ambientate: risonanza e fruscio (il generatore riparte uguale a ogni reset, cosi' l'export non cambia)
    std::array<juce::IIRFilter, 2> peak;
    float lastRes = -1.0f, lastResGain = -1.0f, noiseGate = 0.0f;
    std::array<float, 2> noiseLp {};
    juce::Random noise;
    float compGr = 0.0f;
    std::unique_ptr<NoiseReducer> reducer;   // solo per la riduzione del rumore
    std::unique_ptr<Stft> curveStft;         // solo per l'EQ a curva libera
    std::vector<float> curveGain;
    std::unique_ptr<juce::dsp::Convolution> convolution;   // solo per il riverbero clonato
    juce::AudioBuffer<float> wetBuffer;
    std::vector<float> fdnIn;
    reverbclone::Profile cloned;
    juce::String clonedName, builtKey;
    std::atomic<bool> hasImpulse { false };
    bool mono = false;
    // fondo esterno: tutto generato (vento, uccelli, grilli, onde, traffico); riparte uguale a ogni reset
    struct Ambience
    {
        struct Bird { int phraseLeft = 0, chirpLeft = 0, chirpLen = 1, gapLeft = 0, wait = 1; double ph = 0.0; float f0 = 0, f1 = 0, pan = 0.5f, amp = 0; };
        std::array<Bird, 2> birds;
        std::array<float, 2> w1 {}, w2 {}, t1 {}, t2 {}, c1 {}, c2 {}, sea {}, foam {};   // filtri a un polo per canale
        float gust = 0.3f, gustTarget = 0.3f, rumble = 0.5f, rumbleTarget = 0.5f;
        int gustLeft = 0, rumbleLeft = 0, carLeft = 0, carLen = 1, carWait = 1;
        float carPan = 0.5f;
        double wavePh = 0.0, wavePeriod = 9.0, cricketPh[2] {}, cricketPulse[2] {}, cricketGroup[2] {};
    } amb;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BuiltinFx)
};
} // namespace fc
