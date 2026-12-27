#include "BuiltinFx.h"
#include "ParamEq.h"
#include <complex>

namespace fc
{
namespace
{
const char* const kIds[BuiltinFx::numKinds] = { "filter", "deesser", "gate", "multiband", "reverb", "delay", "saturator", "chorus", "pitch", "scene", "comp", "denoise", "curveeq", "clonereverb", "outdoor" };

juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
float gainToDb (float g) noexcept { return 20.0f * std::log10 (g + 1.0e-9f); }

/** Lettura con interpolazione lineare, `delay` campioni indietro rispetto alla posizione di scrittura. */
float readFrac (const std::vector<float>& b, int writePos, float delay) noexcept
{
    const int n = (int) b.size();
    float rp = (float) writePos - delay;
    while (rp < 0.0f) rp += (float) n;
    int i0 = (int) rp;
    const float f = rp - (float) i0;
    i0 %= n;
    const int i1 = i0 + 1 == n ? 0 : i0 + 1;
    return b[(size_t) i0] * (1.0f - f) + b[(size_t) i1] * f;
}
} // namespace

//==============================================================================
BuiltinFx::BuiltinFx (Kind k)
    : juce::AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())),
      kind (k)
{
    switch (kind)
    {
        case Filter:
            addFloat ("hp", TRANS ("Passa-alto"), 20.0f, 1000.0f, 20.0f, " Hz", 100.0f);        // 0: 20 Hz = spento
            addFloat ("lp", TRANS ("Passa-basso"), 1000.0f, 20000.0f, 20000.0f, " Hz", 5000.0f); // 1: 20 kHz = spento
            break;
        case DeEsser:
            addFloat ("freq", TRANS ("Frequenza"), 2000.0f, 12000.0f, 6500.0f, " Hz", 6000.0f);  // 0
            addFloat ("thr", TRANS ("Soglia"), -50.0f, 0.0f, -30.0f, " dB");                      // 1
            addFloat ("max", TRANS ("Riduzione max"), 0.0f, 18.0f, 9.0f, " dB");                  // 2
            break;
        case Gate:
            addFloat ("thr", TRANS ("Soglia"), -80.0f, 0.0f, -50.0f, " dB");                      // 0
            addFloat ("range", TRANS ("Attenuazione"), 0.0f, 80.0f, 40.0f, " dB");                // 1
            addFloat ("att", TRANS ("Attacco"), 0.1f, 50.0f, 1.0f, " ms", 5.0f);                  // 2
            addFloat ("rel", TRANS ("Rilascio"), 5.0f, 1000.0f, 120.0f, " ms", 150.0f);           // 3
            break;
        case Multiband:
            addFloat ("xo1", TRANS ("Crossover basso/medio"), 50.0f, 1000.0f, 200.0f, " Hz", 250.0f);   // 0
            addFloat ("xo2", TRANS ("Crossover medio/alto"), 1000.0f, 12000.0f, 3000.0f, " Hz", 3500.0f); // 1
            addFloat ("att", TRANS ("Attacco"), 0.5f, 100.0f, 10.0f, " ms", 15.0f);                      // 2
            addFloat ("rel", TRANS ("Rilascio"), 20.0f, 1000.0f, 150.0f, " ms", 200.0f);                 // 3
            addFloat ("out", TRANS ("Uscita"), -12.0f, 12.0f, 0.0f, " dB");                              // 4
            for (const char* band : { "low", "mid", "high" })                                   // 5.. : soglia, rapporto, guadagno di ogni banda
            {
                const juce::String id (band), nm = id == "low" ? TRANS ("Bassi") : id == "mid" ? TRANS ("Medi") : TRANS ("Alti");
                addFloat (id + "Thr", nm + TRANS (" - soglia"), -60.0f, 0.0f, -24.0f, " dB");
                addFloat (id + "Ratio", nm + TRANS (" - rapporto"), 1.0f, 20.0f, 3.0f, ":1", 4.0f);
                addFloat (id + "Gain", nm + TRANS (" - guadagno"), -12.0f, 12.0f, 0.0f, " dB");
            }
            break;
        case Reverb:
            addFloat ("size", TRANS ("Dimensione"), 0.0f, 1.0f, 0.5f);                            // 0
            addFloat ("damp", TRANS ("Smorzamento"), 0.0f, 1.0f, 0.5f);                           // 1
            addFloat ("width", TRANS ("Larghezza"), 0.0f, 1.0f, 1.0f);                            // 2
            addFloat ("mix", TRANS ("Mix"), 0.0f, 100.0f, 25.0f, " %");                           // 3
            addFloat ("pre", TRANS ("Pre-ritardo"), 0.0f, 200.0f, 0.0f, " ms");                   // 4: quanto tarda la stanza a rispondere
            addFloat ("decay", TRANS ("Durata"), 0.1f, 10.0f, 2.5f, " s", 1.5f);                  // 5: tempo di decadimento (-60 dB)
            addFloat ("early", TRANS ("Prime riflessioni"), 0.0f, 100.0f, 50.0f, " %");           // 6
            break;
        case Delay:
            addFloat ("time", TRANS ("Tempo"), 1.0f, 1500.0f, 250.0f, " ms", 300.0f);             // 0
            addFloat ("fb", TRANS ("Feedback"), 0.0f, 90.0f, 35.0f, " %");                        // 1
            addFloat ("mix", TRANS ("Mix"), 0.0f, 100.0f, 30.0f, " %");                           // 2
            addBool ("pingpong", TRANS ("Ping-pong"), false);                                     // 3
            break;
        case Saturator:
            addFloat ("drive", TRANS ("Drive"), 0.0f, 30.0f, 10.0f, " dB");                       // 0
            addFloat ("tone", TRANS ("Tono (passa-basso)"), 1000.0f, 20000.0f, 20000.0f, " Hz", 5000.0f); // 1
            addFloat ("mix", TRANS ("Mix"), 0.0f, 100.0f, 100.0f, " %");                          // 2
            addFloat ("out", TRANS ("Uscita"), -12.0f, 12.0f, 0.0f, " dB");                       // 3
            break;
        case Chorus:
            addFloat ("rate", TRANS ("Frequenza"), 0.1f, 5.0f, 0.8f, " Hz", 1.0f);                // 0
            addFloat ("depth", u8 ("Profondit\xc3\xa0"), 0.0f, 10.0f, 4.0f, " ms");       // 1
            addFloat ("mix", TRANS ("Mix"), 0.0f, 100.0f, 50.0f, " %");                           // 2
            break;
        case Pitch:
            addFloat ("semi", TRANS ("Tono"), -12.0f, 12.0f, 0.0f, " st");                        // 0: semitoni
            addFloat ("formant", TRANS ("Timbro"), -6.0f, 6.0f, 0.0f, " st");                     // 1
            addFloat ("mix", TRANS ("Mix"), 0.0f, 100.0f, 100.0f, " %");                          // 2
            shifter = std::make_unique<PitchShifter>();
            break;
        case Scene:   // i valori iniziali sono quelli del telefono
            addFloat ("hp", TRANS ("Passa-alto"), 20.0f, 1500.0f, 350.0f, " Hz", 200.0f);          // 0
            addFloat ("lp", TRANS ("Passa-basso"), 500.0f, 20000.0f, 3400.0f, " Hz", 4000.0f);     // 1
            addFloat ("res", TRANS ("Risonanza"), 200.0f, 5000.0f, 1800.0f, " Hz", 1000.0f);       // 2
            addFloat ("resGain", TRANS ("Intensita'"), 0.0f, 18.0f, 6.0f, " dB");                  // 3
            addFloat ("drive", TRANS ("Distorsione"), 0.0f, 30.0f, 8.0f, " dB");                   // 4
            addFloat ("noise", TRANS ("Fruscio"), 0.0f, 100.0f, 8.0f, " %");                       // 5
            addFloat ("room", TRANS ("Stanza"), 0.0f, 100.0f, 0.0f, " %");                         // 6
            addFloat ("mix", TRANS ("Mix"), 0.0f, 100.0f, 100.0f, " %");                           // 7
            addFloat ("out", TRANS ("Uscita"), -12.0f, 12.0f, 0.0f, " dB");                        // 8
            break;
        case Compressor:
            addFloat ("thr", TRANS ("Soglia"), -60.0f, 0.0f, -24.0f, " dB");                       // 0
            addFloat ("ratio", TRANS ("Rapporto"), 1.0f, 20.0f, 3.0f, ":1", 4.0f);                 // 1
            addFloat ("knee", TRANS ("Ginocchio"), 0.0f, 24.0f, 6.0f, " dB");                      // 2
            addFloat ("att", TRANS ("Attacco"), 0.1f, 200.0f, 10.0f, " ms", 20.0f);                // 3
            addFloat ("rel", TRANS ("Rilascio"), 10.0f, 1000.0f, 150.0f, " ms", 200.0f);           // 4
            addFloat ("makeup", TRANS ("Recupero"), 0.0f, 24.0f, 0.0f, " dB");                     // 5
            break;
        case Denoise:
            addFloat ("red", TRANS ("Riduzione"), 0.0f, 40.0f, 18.0f, " dB");                      // 0
            addFloat ("sens", TRANS ("Sensibilita'"), -6.0f, 18.0f, 6.0f, " dB");                  // 1
            addFloat ("smooth", TRANS ("Morbidezza"), 20.0f, 500.0f, 80.0f, " ms", 100.0f);        // 2
            reducer = std::make_unique<NoiseReducer>();
            break;
        case CurveEq:
            for (int i = 0; i < numBands; ++i)                                                     // 0 .. 30
                addFloat (bandId (i), juce::String (juce::roundToInt (bandHz (i))) + " Hz", -18.0f, 18.0f, 0.0f, " dB");
            addFloat ("out", TRANS ("Uscita"), -12.0f, 12.0f, 0.0f, " dB");                        // 31
            addFloat ("amount", TRANS ("Intensita'"), 0.0f, 150.0f, 100.0f, " %");                 // 32: quanto della curva si applica
            curveStft = std::make_unique<Stft>();
            break;
        case Outdoor:
            addFloat ("level", TRANS ("Livello"), -48.0f, 0.0f, -26.0f, " dB");                    // 0
            addFloat ("wind", TRANS ("Vento"), 0.0f, 100.0f, 30.0f, " %");                         // 1
            addFloat ("birds", TRANS ("Uccelli"), 0.0f, 100.0f, 40.0f, " %");                      // 2
            addFloat ("crickets", TRANS ("Grilli"), 0.0f, 100.0f, 0.0f, " %");                     // 3
            addFloat ("waves", TRANS ("Onde"), 0.0f, 100.0f, 0.0f, " %");                          // 4
            addFloat ("traffic", TRANS ("Traffico"), 0.0f, 100.0f, 0.0f, " %");                    // 5
            break;
        case CloneReverb:
            addFloat ("amount", TRANS ("Quantita'"), -18.0f, 12.0f, 0.0f, " dB");                  // 0: rispetto a quella copiata
            addFloat ("length", TRANS ("Durata"), 50.0f, 200.0f, 100.0f, " %");                    // 1
            addFloat ("pre", TRANS ("Pre-ritardo"), 0.0f, 100.0f, 10.0f, " ms");                   // 2
            convolution = std::make_unique<juce::dsp::Convolution>();
            useCopiedReverb();
            break;
        default: break;
    }
}

void BuiltinFx::addFloat (const juce::String& id, const juce::String& name, float lo, float hi, float def, const juce::String& unit, float centre)
{
    juce::NormalisableRange<float> r (lo, hi);
    if (centre > 0.0f) r.setSkewForCentre (centre);
    const int decimals = unit.isEmpty() ? 2 : unit.contains ("Hz") ? 0 : 1;   // senza unita' (0..1) due decimali, Hz interi, altrimenti uno; interi oltre 100
    auto attrs = juce::AudioParameterFloatAttributes().withLabel (unit)
                     .withStringFromValueFunction ([decimals] (float v, int) { return juce::String (v, std::abs (v) >= 100.0f ? 0 : decimals); });
    auto* p = new juce::AudioParameterFloat (juce::ParameterID (id, 1), name, r, def, attrs);
    addParameter (p);
    params.push_back (p);
}

void BuiltinFx::addBool (const juce::String& id, const juce::String& name, bool def)
{
    auto* p = new juce::AudioParameterBool (juce::ParameterID (id, 1), name, def);
    addParameter (p);
    params.push_back (p);
}

juce::RangedAudioParameter* BuiltinFx::param (const juce::String& id) const
{
    for (auto* p : params) if (p->getParameterID() == id) return p;
    return nullptr;
}

const char* BuiltinFx::bandId (int i) noexcept
{
    static const char* const ids[numBands] = { "g0",  "g1",  "g2",  "g3",  "g4",  "g5",  "g6",  "g7",  "g8",  "g9",  "g10", "g11", "g12", "g13", "g14", "g15",
                                               "g16", "g17", "g18", "g19", "g20", "g21", "g22", "g23", "g24", "g25", "g26", "g27", "g28", "g29", "g30" };
    return ids[i];
}

float BuiltinFx::curveDbAt (float hz) const noexcept
{
    const float at = juce::jlimit (0.0f, (float) (numBands - 1), std::log (juce::jmax (1.0f, hz) / 20.0f) / std::log (1000.0f) * (float) (numBands - 1));
    const int i = juce::jmin (numBands - 2, (int) at);
    return (get (i) + (get (i + 1) - get (i)) * (at - (float) i)) * get (numBands + 1) * 0.01f;
}

//==============================================================================
juce::String BuiltinFx::kindName (Kind k)
{
    switch (k)
    {
        case Filter:    return TRANS ("Filtro HP/LP");
        case DeEsser:   return TRANS ("De-esser");
        case Gate:      return TRANS ("Gate / Expander");
        case Multiband: return TRANS ("Compressore multibanda");
        case Reverb:    return TRANS ("Riverbero");
        case Delay:     return TRANS ("Delay");
        case Saturator: return TRANS ("Saturazione");
        case Chorus:    return TRANS ("Chorus");
        case Pitch:     return TRANS ("Pitch voce");
        case Scene:     return TRANS ("Voci ambientate");
        case Compressor: return TRANS ("Compressore");
        case Denoise:   return TRANS ("Riduzione rumore");
        case CurveEq:   return TRANS ("EQ a curva libera");
        case CloneReverb: return TRANS ("Clona riverbero");
        case Outdoor:   return TRANS ("Fondo esterno");
        default:        return {};
    }
}

juce::String BuiltinFx::kindHelp (Kind k)
{
    switch (k)
    {
        case Filter:    return TRANS ("Taglia i bassi (rumble, vento, pop) e gli alti: filtri a 24 dB/ottava.");
        case DeEsser:   return TRANS ("Riduce le sibilanti (s, sc) del dialogo senza toccare il resto della voce.");
        case Gate:      return TRANS ("Abbassa il segnale sotto soglia: elimina rumore di fondo e rientri fra le battute.");
        case Multiband: return TRANS ("Comprime separatamente bassi, medi e alti: uniforma la voce senza pompare.");
        case Reverb:    return TRANS ("Riverbero stereo a stanza: per dare ambiente a un dialogo registrato in studio.");
        case Delay:     return TRANS ("Eco stereo con feedback e modalita' ping-pong.");
        case Saturator: return TRANS ("Saturazione morbida (tanh): scalda e fa emergere la voce o gli effetti.");
        case Chorus:    return TRANS ("Raddoppio modulato: allarga e ispessisce il suono.");
        case Pitch:     return TRANS ("Rende la voce piu' grave o piu' acuta, timbro a parte. Una voce per volta.");
        case Scene:     return TRANS ("Voce vicina o lontana, al telefono, alla radio, al megafono, dietro una porta.");
        case Compressor: return TRANS ("Riduce i picchi sopra la soglia: voce piu' uniforme e presente.");
        case Denoise:   return TRANS ("Impara il rumore di fondo da un tratto senza voce, poi lo toglie.");
        case CurveEq:   return TRANS ("Disegna col mouse l'equalizzazione sopra lo spettro della voce.");
        case Outdoor:   return TRANS ("Fondo di esterni (vento, uccelli, grilli, onde, traffico), anche tra le battute: su una traccia vuota.");
        case CloneReverb: return TRANS ("Rifa' il riverbero di uno spezzone: prima clic destro su quello, Copia il riverbero.");
        default:        return {};
    }
}

juce::PluginDescription BuiltinFx::describe (Kind k)
{
    juce::PluginDescription d;
    d.name = kindName (k);
    d.descriptiveName = kindHelp (k);
    d.pluginFormatName = formatName;
    d.fileOrIdentifier = juce::String ("builtin:") + kIds[k];
    d.manufacturerName = "ADR Dub Studio";
    d.category = TRANS ("Effetto");
    d.version = "1.0";
    d.isInstrument = false;
    d.numInputChannels = 2;
    d.numOutputChannels = 2;
    d.uniqueId = d.deprecatedUid = juce::String (kIds[k]).hashCode();
    return d;
}

std::unique_ptr<BuiltinFx> BuiltinFx::create (const juce::PluginDescription& d)
{
    if (d.pluginFormatName != formatName) return nullptr;
    for (int k = 0; k < numKinds; ++k)
        if (d.fileOrIdentifier == juce::String ("builtin:") + kIds[k])
            return std::make_unique<BuiltinFx> ((Kind) k);
    return nullptr;
}

juce::String BuiltinFx::kindCategory (Kind k)
{
    switch (k)
    {
        case Filter:    return TRANS ("Filtro");
        case DeEsser:
        case Gate:
        case Multiband: return TRANS ("Dinamica");
        case Reverb:
        case Delay:     return TRANS ("Spazio");
        case Saturator: return TRANS ("Colore");
        case Chorus:    return TRANS ("Modulazione");
        case Pitch:
        case Scene:     return TRANS ("Voce");
        case Compressor: return TRANS ("Dinamica");
        case Denoise:   return TRANS ("Restauro");
        case CurveEq:   return TRANS ("Filtro");
        case CloneReverb:
        case Outdoor:   return TRANS ("Spazio");
        default:        return {};
    }
}

juce::String BuiltinFx::kindBadge (Kind k)
{
    static const char* const b[numKinds] = { "HP", "DS", "GT", "MB", "RV", "DL", "ST", "CH", "PT", "AM", "CP", "NR", "EQ", "CR", "FE" };
    return b[k];
}

std::vector<BuiltinFx::Group> BuiltinFx::layout (Kind k)
{
    switch (k)
    {
        case Filter:    return { { TRANS ("Filtro"), { { "hp", TRANS ("Passa-alto") }, { "lp", TRANS ("Passa-basso") } }, -1 } };
        case DeEsser:   return { { TRANS ("De-esser"), { { "freq", TRANS ("Frequenza") }, { "thr", TRANS ("Soglia") }, { "max", TRANS ("Riduzione max") } }, 0 } };
        case Gate:      return { { TRANS ("Soglia"), { { "thr", TRANS ("Soglia") }, { "range", TRANS ("Attenuazione") } }, 0 },
                                 { TRANS ("Tempi"), { { "att", TRANS ("Attacco") }, { "rel", TRANS ("Rilascio") } }, -1 } };
        case Multiband: return { { TRANS ("Crossover"), { { "xo1", TRANS ("Bassi / medi") }, { "xo2", TRANS ("Medi / alti") } }, -1 },
                                 { TRANS ("Tempi e uscita"), { { "att", TRANS ("Attacco") }, { "rel", TRANS ("Rilascio") }, { "out", TRANS ("Uscita") } }, -1 },
                                 { TRANS ("Bassi"), { { "lowThr", TRANS ("Soglia") }, { "lowRatio", TRANS ("Rapporto") }, { "lowGain", TRANS ("Guadagno") } }, 0, true },
                                 { TRANS ("Medi"), { { "midThr", TRANS ("Soglia") }, { "midRatio", TRANS ("Rapporto") }, { "midGain", TRANS ("Guadagno") } }, 1 },
                                 { TRANS ("Alti"), { { "highThr", TRANS ("Soglia") }, { "highRatio", TRANS ("Rapporto") }, { "highGain", TRANS ("Guadagno") } }, 2 } };
        case Reverb:    return { { TRANS ("Ambiente"), { { "size", TRANS ("Dimensione") }, { "decay", TRANS ("Durata") }, { "damp", TRANS ("Smorzamento") }, { "early", TRANS ("Prime riflessioni") }, { "width", TRANS ("Larghezza") }, { "pre", TRANS ("Pre-ritardo") } }, -1 },
                                 { TRANS ("Uscita"), { { "mix", TRANS ("Mix") } }, -1 } };
        case Delay:     return { { TRANS ("Eco"), { { "time", TRANS ("Tempo") }, { "fb", TRANS ("Feedback") }, { "mix", TRANS ("Mix") } }, -1 },
                                 { TRANS ("Stereo"), { { "pingpong", TRANS ("Ping-pong") } }, -1 } };
        case Saturator: return { { TRANS ("Saturazione"), { { "drive", TRANS ("Drive") }, { "tone", TRANS ("Tono") } }, -1 },
                                 { TRANS ("Uscita"), { { "mix", TRANS ("Mix") }, { "out", TRANS ("Livello") } }, -1 } };
        case Chorus:    return { { TRANS ("Modulazione"), { { "rate", TRANS ("Frequenza") }, { "depth", u8 ("Profondit\xc3\xa0") } }, -1 },
                                 { TRANS ("Uscita"), { { "mix", TRANS ("Mix") } }, -1 } };
        case Pitch:     return { { TRANS ("Voce"), { { "semi", TRANS ("Tono") }, { "formant", TRANS ("Timbro") } }, -1 },
                                 { TRANS ("Uscita"), { { "mix", TRANS ("Mix") } }, -1 } };
        case Scene:     return { { TRANS ("Banda"), { { "hp", TRANS ("Passa-alto") }, { "lp", TRANS ("Passa-basso") } }, -1 },
                                 { TRANS ("Risonanza"), { { "res", TRANS ("Frequenza") }, { "resGain", TRANS ("Intensita'") } }, -1 },
                                 { TRANS ("Carattere"), { { "drive", TRANS ("Distorsione") }, { "noise", TRANS ("Fruscio") }, { "room", TRANS ("Stanza") } }, -1 },
                                 { TRANS ("Uscita"), { { "mix", TRANS ("Mix") }, { "out", TRANS ("Livello") } }, -1 } };
        case Compressor: return { { TRANS ("Soglia"), { { "thr", TRANS ("Soglia") }, { "ratio", TRANS ("Rapporto") }, { "knee", TRANS ("Ginocchio") } }, 0 },
                                  { TRANS ("Tempi"), { { "att", TRANS ("Attacco") }, { "rel", TRANS ("Rilascio") } }, -1 },
                                  { TRANS ("Uscita"), { { "makeup", TRANS ("Recupero") } }, -1 } };
        case Denoise:   return { { TRANS ("Riduzione"), { { "red", TRANS ("Riduzione") }, { "sens", TRANS ("Sensibilita'") } }, 0 },
                                 { TRANS ("Tempi"), { { "smooth", TRANS ("Morbidezza") } }, -1 } };
        case CurveEq:   return { { TRANS ("Curva"), { { "amount", TRANS ("Intensita'") } }, -1 }, { TRANS ("Uscita"), { { "out", TRANS ("Livello") } }, -1 } };
        case Outdoor:   return { { TRANS ("Elementi"), { { "wind", TRANS ("Vento") }, { "birds", TRANS ("Uccelli") }, { "crickets", TRANS ("Grilli") }, { "waves", TRANS ("Onde") }, { "traffic", TRANS ("Traffico") } }, -1 },
                                 { TRANS ("Uscita"), { { "level", TRANS ("Livello") } }, -1 } };
        case CloneReverb: return { { TRANS ("Riverbero copiato"), { { "amount", TRANS ("Quantita'") }, { "length", TRANS ("Durata") }, { "pre", TRANS ("Pre-ritardo") } }, -1 } };
        default:        return {};
    }
}

std::vector<BuiltinFx::Preset> BuiltinFx::presets (Kind k)
{
    if (k == Reverb)
    {
        auto room = [] (juce::String name, float size, float decay, float damp, float width, float mix, float pre, float early)
        {
            return Preset { std::move (name), { { "size", size }, { "decay", decay }, { "damp", damp }, { "width", width }, { "mix", mix }, { "pre", pre }, { "early", early } } };
        };
        // l'ordine e' quello delle foto Resources/rooms/room_NN.jpg. Ogni ambiente ha dimensione, durata (-60 dB), smorzamento delle alte (pareti dure o morbide), prime riflessioni
        // esterni: la stanza non c'e' (il riverbero e' una traccia appena percettibile), solo cortile, strada e vicolo hanno muri che rimandano
        return { room (TRANS ("Camera da letto"), 0.05f, 0.45f, 0.85f, 0.7f, 16.0f, 3.0f, 60.0f),
                 room (TRANS ("Soggiorno"), 0.12f, 0.6f, 0.6f, 0.8f, 22.4f, 5.0f, 55.0f),
                 room (TRANS ("Cucina"), 0.15f, 0.85f, 0.15f, 0.6f, 20.7f, 2.0f, 70.0f),
                 room (TRANS ("Aula magna"), 0.4f, 1.4f, 0.45f, 0.9f, 26.2f, 15.0f, 50.0f),
                 room (TRANS ("Bagno"), 0.1f, 1.3f, 0.05f, 0.6f, 17.7f, 1.0f, 80.0f),
                 room (TRANS ("Cantina"), 0.3f, 1.7f, 0.5f, 0.7f, 26.5f, 12.0f, 45.0f),
                 room (TRANS ("Corridoio"), 0.35f, 1.2f, 0.3f, 0.3f, 22.8f, 10.0f, 85.0f),
                 room (TRANS ("Cinema"), 0.55f, 1.1f, 0.8f, 1.0f, 33.8f, 15.0f, 30.0f),
                 room (TRANS ("Garage"), 0.5f, 2.2f, 0.15f, 0.9f, 21.5f, 14.0f, 55.0f),
                 room (TRANS ("Teatro"), 0.65f, 1.6f, 0.55f, 1.0f, 30.7f, 22.0f, 40.0f),
                 room (TRANS ("Cappella"), 0.6f, 2.8f, 0.35f, 0.9f, 24.9f, 18.0f, 35.0f),
                 room (TRANS ("Magazzino"), 0.8f, 3.0f, 0.2f, 1.0f, 22.3f, 26.0f, 40.0f),
                 room (TRANS ("Palestra"), 0.75f, 2.4f, 0.2f, 1.0f, 22.2f, 30.0f, 45.0f),
                 room (TRANS ("Tunnel"), 0.7f, 3.6f, 0.05f, 0.4f, 19.5f, 20.0f, 50.0f),
                 room (TRANS ("Sala concerti"), 0.8f, 2.2f, 0.6f, 1.0f, 28.6f, 32.0f, 30.0f),
                 room (TRANS ("Chiesa"), 0.9f, 4.2f, 0.4f, 1.0f, 25.2f, 35.0f, 25.0f),
                 room (TRANS ("Parcheggio"), 0.85f, 3.2f, 0.12f, 0.9f, 20.6f, 40.0f, 45.0f),
                 room (TRANS ("Hangar"), 0.95f, 4.5f, 0.15f, 1.0f, 19.6f, 55.0f, 35.0f),
                 room (TRANS ("Stadio"), 0.95f, 3.5f, 0.65f, 1.0f, 31.7f, 130.0f, 20.0f),
                 room (TRANS ("Cattedrale"), 1.0f, 6.5f, 0.35f, 1.0f, 21.4f, 60.0f, 25.0f),
                 room (TRANS ("Spiaggia"), 0.1f, 0.3f, 1.0f, 0.4f, 2.0f, 0.0f, 20.0f),
                 room (TRANS ("Campo aperto"), 0.1f, 0.25f, 1.0f, 0.6f, 3.3f, 5.0f, 10.0f),
                 room (TRANS ("Montagna"), 0.5f, 1.2f, 0.8f, 1.0f, 8.4f, 180.0f, 0.0f),
                 room (TRANS ("Bosco"), 0.3f, 0.5f, 0.95f, 1.0f, 6.4f, 10.0f, 15.0f),
                 room (TRANS ("Parco"), 0.25f, 0.4f, 0.7f, 0.9f, 3.5f, 20.0f, 15.0f),
                 room (TRANS ("Cortile"), 0.5f, 0.9f, 0.4f, 0.8f, 6.8f, 30.0f, 60.0f),
                 room (TRANS ("Strada"), 0.6f, 0.8f, 0.35f, 0.6f, 6.5f, 45.0f, 40.0f),
                 room (TRANS ("Vicolo"), 0.4f, 0.9f, 0.25f, 0.3f, 7.3f, 15.0f, 75.0f) };
    }
    if (k == Scene)
    {
        auto scene = [] (juce::String name, float hp, float lp, float res, float resGain, float drive, float noise, float room, float out)
        {
            return Preset { std::move (name), { { "hp", hp }, { "lp", lp }, { "res", res }, { "resGain", resGain }, { "drive", drive },
                                                { "noise", noise }, { "room", room }, { "mix", 100.0f }, { "out", out } } };
        };
        // le distanze: piu' la voce e' lontana, meno bassi, alti e livello, e piu' stanza
        return { scene (TRANS ("All'orecchio"),      60.0f, 20000.0f,  200.0f,  4.0f,  0.0f,  0.0f,  0.0f,   0.0f),
                 scene (TRANS ("Presente"),          80.0f, 20000.0f, 3500.0f,  4.0f,  0.0f,  0.0f,  0.0f,   0.0f),
                 scene (TRANS ("Vicina"),            90.0f, 16000.0f, 2500.0f,  1.5f,  0.0f,  0.0f,  8.0f,  -1.0f),
                 scene (TRANS ("Media distanza"),   150.0f, 11000.0f, 1200.0f,  0.0f,  0.0f,  0.0f, 25.0f,  -4.0f),
                 scene (TRANS ("Lontana"),          220.0f,  6500.0f, 1500.0f,  0.0f,  0.0f,  0.0f, 55.0f,  -8.0f),
                 scene (TRANS ("Molto lontana"),    300.0f,  3800.0f, 1800.0f,  0.0f,  0.0f,  0.0f, 85.0f, -12.0f),
                 scene (TRANS ("Telefono"),         350.0f, 3400.0f, 1800.0f,  6.0f,  8.0f,  8.0f,  0.0f,  0.0f),
                 scene (TRANS ("Radio"),            250.0f, 5000.0f, 2500.0f,  4.0f, 10.0f, 20.0f,  0.0f,  0.0f),
                 scene (TRANS ("Megafono"),         600.0f, 4000.0f, 1600.0f, 12.0f, 22.0f,  0.0f, 12.0f,  0.0f),
                 scene (TRANS ("Interfono"),        400.0f, 3000.0f, 1000.0f,  9.0f, 12.0f, 10.0f, 10.0f,  0.0f),
                 scene (TRANS ("TV in altra stanza"), 150.0f, 3500.0f,  800.0f,  3.0f,  3.0f,  4.0f, 45.0f, -6.0f),
                 scene (TRANS ("Dietro una porta"),  60.0f,  700.0f,  250.0f,  4.0f,  0.0f,  0.0f, 25.0f, -3.0f) };
    }
    if (k == Compressor)
    {
        auto comp = [] (juce::String name, float thr, float ratio, float knee, float att, float rel, float makeup)
        {
            return Preset { std::move (name), { { "thr", thr }, { "ratio", ratio }, { "knee", knee }, { "att", att }, { "rel", rel }, { "makeup", makeup } } };
        };
        return { comp (TRANS ("Dialogo leggero"), -20.0f, 2.0f, 8.0f, 15.0f, 200.0f, 2.0f),
                 comp (TRANS ("Dialogo deciso"),  -28.0f, 4.0f, 6.0f,  8.0f, 150.0f, 6.0f),
                 comp (TRANS ("Voce avanti"),     -32.0f, 6.0f, 8.0f,  3.0f, 100.0f, 9.0f),
                 comp (TRANS ("Frena le urla"),   -20.0f, 10.0f, 4.0f, 1.0f, 120.0f, 0.0f) };
    }
    if (k == Denoise)
    {
        auto nr = [] (juce::String name, float red, float sens) { return Preset { std::move (name), { { "red", red }, { "sens", sens }, { "smooth", 80.0f } } }; };
        return { nr (TRANS ("Leggera"), 10.0f, 3.0f), nr (TRANS ("Media"), 18.0f, 6.0f), nr (TRANS ("Forte"), 30.0f, 9.0f) };
    }
    if (k == CurveEq)
    {
        // pochi punti (frequenza, dB) in ordine, uniti in linea retta sulla scala logaritmica
        auto eq = [] (juce::String name, std::initializer_list<std::pair<float, float>> points)
        {
            Preset p { std::move (name), {} };
            for (int i = 0; i < numBands; ++i)
            {
                const float hz = bandHz (i);
                float db = points.begin()->second;
                for (auto it = points.begin(); it + 1 != points.end(); ++it)
                {
                    const auto& a = *it;
                    const auto& b = *(it + 1);
                    if (hz >= b.first) db = b.second;
                    else if (hz > a.first) { db = a.second + (b.second - a.second) * std::log (hz / a.first) / std::log (b.first / a.first); break; }
                }
                p.values.push_back ({ bandId (i), db });
            }
            return p;
        };
        std::vector<Preset> list { eq (TRANS ("Piatta"),         { { 20.0f, 0.0f }, { 20000.0f, 0.0f } }),
                 eq (TRANS ("Voce chiara"),    { { 20.0f, -14.0f }, { 80.0f, -8.0f }, { 160.0f, 0.0f }, { 350.0f, -2.0f }, { 1000.0f, 0.0f }, { 3200.0f, 4.0f }, { 7000.0f, 3.0f }, { 20000.0f, 1.0f } }),
                 eq (TRANS ("Voce calda"),     { { 20.0f, -6.0f }, { 70.0f, -2.0f }, { 160.0f, 3.5f }, { 350.0f, 1.5f }, { 1000.0f, 0.0f }, { 3500.0f, -1.5f }, { 9000.0f, -2.5f }, { 20000.0f, -3.0f } }),
                 eq (TRANS ("Meno rimbombo"),  { { 20.0f, -15.0f }, { 60.0f, -10.0f }, { 120.0f, -5.0f }, { 260.0f, -5.0f }, { 600.0f, 0.0f }, { 20000.0f, 0.0f } }),
                 eq (TRANS ("Meno nasale"),    { { 20.0f, 0.0f }, { 350.0f, 0.0f }, { 700.0f, -6.0f }, { 1600.0f, -6.0f }, { 3200.0f, 0.0f }, { 5000.0f, 1.5f }, { 20000.0f, 0.0f } }) };
        for (int v = 0; v < ParamEq::kVoices; ++v)
        {
            ParamEq voiceEq;
            voiceEq.setVoice (v);
            Preset p { juce::translate (ParamEq::voice (v).name), {} };
            for (int i = 0; i < numBands; ++i)
                p.values.push_back ({ bandId (i), juce::jlimit (-18.0f, 18.0f, (float) voiceEq.responseDb (bandHz (i), 48000.0)) });
            list.push_back (std::move (p));
        }
        return list;
    }
    if (k == Filter)
    {
        auto f = [] (juce::String name, float low, float high) { return Preset { std::move (name), { { "hp", low }, { "lp", high } } }; };
        return { f (TRANS ("Dialogo pulito"), 110.0f, 12000.0f), f (TRANS ("Presa diretta"), 160.0f, 9000.0f), f (TRANS ("Meno fruscio"), 90.0f, 7000.0f),
                 f (TRANS ("Voce ovattata"), 20.0f, 2500.0f), f (TRANS ("Vecchia registrazione"), 300.0f, 4500.0f) };
    }
    if (k == DeEsser)
    {
        auto d = [] (juce::String name, float freq, float thr, float max) { return Preset { std::move (name), { { "freq", freq }, { "thr", thr }, { "max", max } } }; };
        return { d (TRANS ("Leggero"), 6500.0f, -42.0f, 4.0f), d (TRANS ("Uomo"), 5500.0f, -46.0f, 8.0f), d (TRANS ("Donna"), 7500.0f, -50.0f, 8.0f),
                 d (TRANS ("Bambino"), 8500.0f, -50.0f, 7.0f), d (TRANS ("Forte"), 6500.0f, -50.0f, 14.0f) };
    }
    if (k == Gate)
    {
        auto g = [] (juce::String name, float thr, float range, float att, float rel)
        {
            return Preset { std::move (name), { { "thr", thr }, { "range", range }, { "att", att }, { "rel", rel } } };
        };
        return { g (TRANS ("Fondo di sala"), -55.0f, 12.0f, 2.0f, 200.0f), g (TRANS ("Dialogo"), -48.0f, 24.0f, 1.0f, 150.0f),
                 g (TRANS ("Presa diretta"), -40.0f, 14.0f, 3.0f, 250.0f), g (TRANS ("Rientro cuffie"), -45.0f, 40.0f, 1.0f, 120.0f),
                 g (TRANS ("Muto tra le battute"), -42.0f, 60.0f, 1.0f, 200.0f) };
    }
    if (k == Multiband)
    {
        struct Band { float thr, ratio, gain; };
        auto m = [] (juce::String name, float xo1, float xo2, float att, float rel, float out, Band low, Band mid, Band high)
        {
            return Preset { std::move (name), { { "xo1", xo1 }, { "xo2", xo2 }, { "att", att }, { "rel", rel }, { "out", out },
                                                { "lowThr", low.thr }, { "lowRatio", low.ratio }, { "lowGain", low.gain },
                                                { "midThr", mid.thr }, { "midRatio", mid.ratio }, { "midGain", mid.gain },
                                                { "highThr", high.thr }, { "highRatio", high.ratio }, { "highGain", high.gain } } };
        };
        return { m (TRANS ("Dialogo uniforme"), 200.0f, 3000.0f, 10.0f, 150.0f, 4.0f, { -40.0f, 3.0f,  0.0f }, { -38.0f, 2.5f, 0.0f }, { -52.0f, 2.5f, 0.0f }),
                 m (TRANS ("Voce avanti"),      200.0f, 3500.0f,  8.0f, 120.0f, 4.0f, { -42.0f, 3.0f, -1.5f }, { -40.0f, 3.0f, 2.5f }, { -54.0f, 2.5f, 2.0f }),
                 m (TRANS ("Meno rimbombo"),    250.0f, 3000.0f, 15.0f, 200.0f, 0.0f, { -46.0f, 6.0f, -2.0f }, { -24.0f, 1.0f, 0.0f }, { -24.0f, 1.0f, 0.0f }),
                 m (TRANS ("Meno asprezza"),    200.0f, 4000.0f,  2.0f,  80.0f, 0.0f, { -24.0f, 1.0f,  0.0f }, { -24.0f, 1.0f, 0.0f }, { -58.0f, 6.0f, 0.0f }),
                 m (TRANS ("Mix finale TV"),    150.0f, 4000.0f, 20.0f, 250.0f, 3.0f, { -38.0f, 3.0f,  1.0f }, { -36.0f, 2.5f, 0.0f }, { -50.0f, 2.5f, 1.0f }) };
    }
    if (k == Outdoor)
    {
        auto o = [] (juce::String name, float wind, float birds, float crickets, float waves, float traffic, float level)
        {
            return Preset { std::move (name), { { "wind", wind }, { "birds", birds }, { "crickets", crickets }, { "waves", waves }, { "traffic", traffic }, { "level", level } } };
        };
        return { o (TRANS ("Campagna"), 25, 55, 0, 0, 0, -26), o (TRANS ("Bosco"), 35, 70, 0, 0, 0, -27), o (TRANS ("Notte d'estate"), 10, 0, 80, 0, 0, -28),
                 o (TRANS ("Spiaggia"), 30, 10, 0, 85, 0, -25), o (TRANS ("Montagna ventosa"), 80, 5, 0, 0, 0, -25),
                 o (TRANS ("Strada lontana"), 15, 10, 0, 0, 70, -26), o (TRANS ("Parco in citta'"), 15, 45, 0, 0, 35, -26) };
    }
    if (k == Delay)
    {
        auto d = [] (juce::String name, float time, float fb, float mix, bool ping)
        {
            return Preset { std::move (name), { { "time", time }, { "fb", fb }, { "mix", mix }, { "pingpong", ping ? 1.0f : 0.0f } } };
        };
        return { d (TRANS ("Raddoppio voce"), 25.0f, 0.0f, 40.0f, false), d (TRANS ("Slapback"), 110.0f, 10.0f, 20.0f, false),
                 d (TRANS ("Voce interiore"), 70.0f, 35.0f, 25.0f, false), d (TRANS ("Sogno / flashback"), 380.0f, 45.0f, 30.0f, true),
                 d (TRANS ("Altoparlanti in piazza"), 220.0f, 35.0f, 30.0f, false), d (TRANS ("Eco in montagna"), 650.0f, 45.0f, 25.0f, false),
                 d (TRANS ("Eco tra i palazzi"), 140.0f, 12.0f, 20.0f, false), d (TRANS ("Eco di valle"), 1100.0f, 30.0f, 22.0f, false) };
    }
    if (k == Saturator)
    {
        auto s = [] (juce::String name, float drive, float tone, float mix, float out) { return Preset { std::move (name), { { "drive", drive }, { "tone", tone }, { "mix", mix }, { "out", out } } }; };
        return { s (TRANS ("Calore leggero"), 4.0f, 16000.0f, 50.0f, -1.0f), s (TRANS ("Voce avanti"), 8.0f, 20000.0f, 40.0f, -2.0f),
                 s (TRANS ("Nastro d'epoca"), 12.0f, 7000.0f, 100.0f, -6.0f), s (TRANS ("Altoparlante rotto"), 24.0f, 5000.0f, 100.0f, -10.0f) };
    }
    if (k == Chorus)
    {
        auto c = [] (juce::String name, float hz, float depth, float mix) { return Preset { std::move (name), { { "rate", hz }, { "depth", depth }, { "mix", mix } } }; };
        return { c (TRANS ("Raddoppio voce"), 0.4f, 2.5f, 45.0f), c (TRANS ("Piu' voci"), 1.0f, 5.0f, 75.0f),
                 c (TRANS ("Sogno"), 0.15f, 9.0f, 65.0f), c (TRANS ("Voce aliena"), 5.0f, 4.0f, 90.0f) };
    }
    if (k == CloneReverb)
    {
        auto r = [] (juce::String name, float amount, float length, float pre) { return Preset { std::move (name), { { "amount", amount }, { "length", length }, { "pre", pre } } }; };
        return { r (TRANS ("Come l'originale"), 0.0f, 100.0f, 10.0f), r (TRANS ("Un po' meno"), -4.0f, 100.0f, 10.0f),
                 r (TRANS ("Appena accennato"), -9.0f, 80.0f, 10.0f), r (TRANS ("Piu' lontana"), 4.0f, 110.0f, 0.0f) };
    }
    if (k != Pitch) return {};
    auto voice = [] (juce::String name, float semi, float formant) { return Preset { std::move (name), { { "semi", semi }, { "formant", formant }, { "mix", 100.0f } } }; };
    return { voice (TRANS ("Naturale"), 0.0f, 0.0f),
             voice (TRANS ("Voce grave"), -3.0f, -1.0f),    voice (TRANS ("Molto grave"), -6.0f, -2.0f),
             voice (TRANS ("Voce acuta"), 3.0f, 1.0f),      voice (TRANS ("Molto acuta"), 6.0f, 2.0f),
             voice (TRANS ("Uomo > donna"), 8.0f, 3.0f),    voice (TRANS ("Donna > uomo"), -8.0f, -3.0f),
             voice (TRANS ("Bambino"), 6.0f, 4.5f),         voice (TRANS ("Gigante"), -10.0f, -5.0f) };
}

float BuiltinFx::filterResponseDb (float hz) const
{
    // Butterworth del 4 ordine (la coppia di biquad): |H|^2 = 1 / (1 + (fc/f)^8) per l'HP, 1 / (1 + (f/fc)^8) per l'LP
    const float hp = get (0), lp = get (1);
    double p = 1.0;
    if (hp > 20.5f) p *= 1.0 / (1.0 + std::pow ((double) hp / hz, 8.0));
    if (lp < 19500.0f) p *= 1.0 / (1.0 + std::pow ((double) hz / lp, 8.0));
    double db = 10.0 * std::log10 (p);
    if (kind == Scene)
    {
        const auto k = juce::IIRCoefficients::makePeakFilter (rate, get (2), 1.4, dbToGain (get (3)));
        const auto z = std::polar (1.0, -juce::MathConstants<double>::twoPi * hz / rate);
        const auto* c = k.coefficients;
        db += 20.0 * std::log10 (std::abs (((double) c[0] + (double) c[1] * z + (double) c[2] * z * z) / (1.0 + (double) c[3] * z + (double) c[4] * z * z)));
    }
    return (float) db;
}

bool BuiltinFx::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

double BuiltinFx::getTailLengthSeconds() const
{
    switch (kind)
    {
        case Reverb: return get (4) * 0.001 + get (5) + 0.3;
        case Delay:  return 6.0;
        case Chorus: return 0.05;
        case Pitch:  return 0.2;
        case Scene:  return 1.5;
        case Denoise:
        case CurveEq: return 0.1;
        case CloneReverb: return cloned.valid() ? get (2) * 0.001 + cloned.longest() * get (1) * 0.01 : 0.0;
        default:     return 0.0;
    }
}

//==============================================================================
void BuiltinFx::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement x ("fx");
    for (auto* p : params) x.setAttribute (p->getParameterID(), (double) p->getValue());
    if (reducer != nullptr) x.setAttribute ("noiseProfile", reducer->save());
    if (eqFrom.isNotEmpty()) x.setAttribute ("eqFrom", eqFrom);
    if (convolution != nullptr) { x.setAttribute ("reverbProfile", cloned.save()); x.setAttribute ("reverbFrom", clonedName); }
    copyXmlToBinary (x, dest);
}

void BuiltinFx::setStateInformation (const void* data, int size)
{
    if (auto x = getXmlFromBinary (data, size))
    {
        if (reducer != nullptr) reducer->load (x->getStringAttribute ("noiseProfile"));
        eqFrom = x->getStringAttribute ("eqFrom");
        for (auto* p : params)
            if (x->hasAttribute (p->getParameterID()))
                p->setValueNotifyingHost ((float) x->getDoubleAttribute (p->getParameterID()));
        if (convolution != nullptr)
        {
            cloned = reverbclone::Profile::load (x->getStringAttribute ("reverbProfile"));
            clonedName = x->getStringAttribute ("reverbFrom");
            refreshReverb();
        }
    }
}

void BuiltinFx::useCopiedReverb()
{
    cloned = reverbclone::Profile::load (settings().getValue ("clonedReverb"));
    clonedName = settings().getValue ("clonedReverbFrom");
    refreshReverb();
}

void BuiltinFx::refreshReverb (bool force)
{
    if (convolution == nullptr) return;
    const auto key = cloned.save() + "|" + juce::String (get (1), 1) + "|" + juce::String (get (2), 1) + "|" + juce::String (rate);
    if (! force && key == builtKey) return;
    builtKey = key;
    hasImpulse = cloned.valid();
    if (cloned.valid())
        convolution->loadImpulseResponse (reverbclone::impulse (cloned, rate, get (1) * 0.01f, get (2)), rate, juce::dsp::Convolution::Stereo::yes,
                                          juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
}

//==============================================================================
void BuiltinFx::prepareToPlay (double r, int maxBlock)
{
    rate = r;
    reverb.setSampleRate (rate);
    fdn.prepare (rate);
    const double seconds = kind == Delay ? 1.6 : kind == Chorus ? 0.1 : kind == Reverb ? 0.21 : 0.0;
    if (kind == Reverb) { wetBuffer.setSize (2, juce::jmax (16, maxBlock)); fdnIn.assign ((size_t) wetBuffer.getNumSamples(), 0.0f); }
    for (auto& rg : ring) rg.assign ((size_t) (seconds * rate) + 4, 0.0f);
    if (shifter != nullptr)
    {
        shifter->prepare (rate);
        setLatencySamples (shifter->latency());
    }
    if (reducer != nullptr)
    {
        reducer->prepare (rate);
        setLatencySamples (reducer->latency());
    }
    if (curveStft != nullptr)
    {
        curveStft->prepare (rate);
        curveGain.assign ((size_t) curveStft->size() / 2 + 1, 1.0f);
        setLatencySamples (curveStft->size());
    }
    if (convolution != nullptr)
    {
        const int block = juce::jmax (16, maxBlock);
        wetBuffer.setSize (2, block);
        refreshReverb (true);   // prima di prepare(): cosi' l'impulso e' pronto dal primo campione, anche nell'export
        convolution->prepare ({ rate, (juce::uint32) block, 2 });
    }
    reset();
}

void BuiltinFx::reset()
{
    for (auto& ch : hp) for (auto& f : ch) f.reset();
    for (auto& ch : lp) for (auto& f : ch) f.reset();
    lastHp = lastLp = -1.0f;
    env = 0.0f; gainNow = 1.0f; gateOpen = false;
    for (auto& f : mbf) for (auto& ch : f) for (auto& s : ch) s.reset();
    mbGr = {}; mbXo1 = mbXo2 = -1.0f;
    for (auto& m : meters) m = 0.0f;
    reverb.reset();
    fdn.reset();
    reverbDry = -1.0f;
    for (auto& rg : ring) std::fill (rg.begin(), rg.end(), 0.0f);
    ringPos = 0;
    delayNow = -1.0f;
    fbLp = {};
    lfoPhase = 0.0;
    if (shifter != nullptr) shifter->reset();
    if (convolution != nullptr) convolution->reset();
    for (auto& f : peak) f.reset();
    lastRes = lastResGain = -1.0f;
    noiseGate = compGr = 0.0f;
    noiseLp = {};
    noise.setSeed (1);
    amb = {};
    if (reducer != nullptr) reducer->reset();
    if (curveStft != nullptr) curveStft->reset();
    sliceFill = 0;
    inPk = outPk = detPk = 0.0f;
}

void BuiltinFx::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (b.getNumChannels() < 2 || b.getNumSamples() == 0) return;

    // a pezzi allineati alle fette di 10 ms, per misurare ingresso e uscita prima e dopo l'effetto
    const int slice = juce::jmax (1, (int) (rate * 0.01));
    int sp = specHead.load();
    for (int start = 0; start < b.getNumSamples();)
    {
        const int n = juce::jmin (juce::jmax (1, slice - sliceFill), b.getNumSamples() - start);
        juce::AudioBuffer<float> part (b.getArrayOfWritePointers(), 2, start, n);
        inPk = juce::jmax (inPk, part.getMagnitude (0, n));
        for (int i = 0; i < n; ++i, sp = (sp + 1) % specLen)
            specRing[(size_t) sp].store (0.5f * (part.getSample (0, i) + part.getSample (1, i)), std::memory_order_relaxed);
        process (part);
        outPk = juce::jmax (outPk, part.getMagnitude (0, n));
        start += n;
        if ((sliceFill += n) >= slice)
        {
            const int h = scopeHead.load();
            auto& s = scope[(size_t) h];
            s.in = inPk; s.out = outPk; s.det = detPk;
            scopeHead = (h + 1) % scopeLen;
            sliceFill = 0;
            inPk = outPk = detPk = 0.0f;
        }
    }
    specHead = sp;
}

void BuiltinFx::process (juce::AudioBuffer<float>& b)
{
    switch (kind)
    {
        case Filter:    doFilter (b); break;
        case DeEsser:   doDeEsser (b); break;
        case Gate:      doGate (b); break;
        case Multiband: doMultiband (b); break;
        case Reverb:    doReverb (b); break;
        case Delay:     doDelay (b); break;
        case Saturator: doSaturator (b); break;
        case Chorus:    doChorus (b); break;
        case Pitch:     doPitch (b); break;
        case Scene:     doScene (b); break;
        case Compressor: doCompressor (b); break;
        case Denoise:   doDenoise (b); break;
        case CurveEq:   doCurveEq (b); break;
        case CloneReverb: doCloneReverb (b); break;
        case Outdoor:   doOutdoor (b); break;
        default: break;
    }
    if (mono) b.copyFrom (1, 0, b, 0, 0, b.getNumSamples());
}

//==============================================================================
// 4 ordine Butterworth = due biquad con Q 0.5412 e 1.3066.
void BuiltinFx::doFilter (juce::AudioBuffer<float>& b)
{
    const float h = get (0), l = juce::jmin (get (1), (float) (rate * 0.45));
    if (h != lastHp)
    {
        lastHp = h;
        for (int c = 0; c < 2; ++c)
        {
            hp[(size_t) c][0].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, h, 0.5412));
            hp[(size_t) c][1].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, h, 1.3066));
        }
    }
    if (l != lastLp)
    {
        lastLp = l;
        for (int c = 0; c < 2; ++c)
        {
            lp[(size_t) c][0].setCoefficients (juce::IIRCoefficients::makeLowPass (rate, l, 0.5412));
            lp[(size_t) c][1].setCoefficients (juce::IIRCoefficients::makeLowPass (rate, l, 1.3066));
        }
    }
    const bool useHp = h > 20.5f, useLp = get (1) < 19500.0f;
    for (int c = 0; c < 2; ++c)
    {
        float* d = b.getWritePointer (c);
        if (useHp) { hp[(size_t) c][0].processSamples (d, b.getNumSamples()); hp[(size_t) c][1].processSamples (d, b.getNumSamples()); }
        if (useLp) { lp[(size_t) c][0].processSamples (d, b.getNumSamples()); lp[(size_t) c][1].processSamples (d, b.getNumSamples()); }
    }
}

// Crossover Linkwitz-Riley a 4 poli: basso + alto sommati sono piatti in ampiezza; solo l'alto (le sibilanti) viene ridotto.
void BuiltinFx::doDeEsser (juce::AudioBuffer<float>& b)
{
    const float f = juce::jmin (get (0), (float) (rate * 0.45)), thr = get (1), maxRed = get (2);
    if (f != lastHp)
    {
        lastHp = f;
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < 2; ++s)
            {
                hp[(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, f, 0.7071));
                lp[(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeLowPass (rate, f, 0.7071));
            }
    }
    const float atk = std::exp (-1.0f / (0.001f * (float) rate)), rel = std::exp (-1.0f / (0.05f * (float) rate));
    float* d[2] = { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float lo[2], hi[2];
        for (int c = 0; c < 2; ++c)
        {
            lo[c] = lp[(size_t) c][1].processSingleSampleRaw (lp[(size_t) c][0].processSingleSampleRaw (d[c][i]));
            hi[c] = hp[(size_t) c][1].processSingleSampleRaw (hp[(size_t) c][0].processSingleSampleRaw (d[c][i]));
        }
        const float det = juce::jmax (std::abs (hi[0]), std::abs (hi[1]));
        const float k = det > env ? atk : rel;
        env = k * env + (1.0f - k) * det;
        detPk = juce::jmax (detPk, env);
        const float over = gainToDb (env) - thr;
        const float g = over > 0.0f ? dbToGain (-juce::jmin (over * 0.75f, maxRed)) : 1.0f;   // rapporto fisso 4:1
        d[0][i] = lo[0] + hi[0] * g;
        d[1][i] = lo[1] + hi[1] * g;
        meters[0] = -gainToDb (g);
    }
}

void BuiltinFx::doGate (juce::AudioBuffer<float>& b)
{
    const float thr = get (0), closed = dbToGain (-get (1));
    const float attK = std::exp (-1.0f / (get (2) * 0.001f * (float) rate)), relK = std::exp (-1.0f / (get (3) * 0.001f * (float) rate));
    const float detK = std::exp (-1.0f / (0.02f * (float) rate));
    float* L = b.getWritePointer (0);
    float* R = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float lvl = juce::jmax (std::abs (L[i]), std::abs (R[i]));
        env = lvl > env ? lvl : env * detK;
        const float db = gainToDb (env);
        if (! gateOpen && db > thr) gateOpen = true;
        else if (gateOpen && db < thr - 4.0f) gateOpen = false;   // isteresi 4 dB: niente battimenti sulla soglia
        const float target = gateOpen ? 1.0f : closed;
        const float k = target > gainNow ? attK : relK;
        gainNow = target + (gainNow - target) * k;
        L[i] *= gainNow;
        R[i] *= gainNow;
    }
    meters[0] = -gainToDb (gainNow);
}

// Divisione in 3 bande con filtri Linkwitz-Riley a 4 poli. Il ramo alto passa anche da un all-pass a xo1 (LP+HP), cosi' le tre
// bande risommate hanno risposta piatta in ampiezza. Ogni banda ha un compressore feed-forward con detector stereo collegato.
void BuiltinFx::doMultiband (juce::AudioBuffer<float>& b)
{
    const float x1 = juce::jmin (get (0), (float) (rate * 0.2));
    const float x2 = juce::jmin (juce::jmax (get (1), x1 * 1.5f), (float) (rate * 0.45));
    if (x1 != mbXo1 || x2 != mbXo2)
    {
        mbXo1 = x1; mbXo2 = x2;
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < 2; ++s)
            {
                mbf[0][(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeLowPass  (rate, x2, 0.7071));   // LP2
                mbf[1][(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, x2, 0.7071));   // HP2
                mbf[2][(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeLowPass  (rate, x1, 0.7071));   // LP1 (basso)
                mbf[3][(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, x1, 0.7071));   // HP1 (medio)
                mbf[4][(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeLowPass  (rate, x1, 0.7071));   // all-pass sull'alto
                mbf[5][(size_t) c][(size_t) s].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, x1, 0.7071));
            }
    }
    const float atk = std::exp (-1.0f / (get (2) * 0.001f * (float) rate)), rel = std::exp (-1.0f / (get (3) * 0.001f * (float) rate));
    const float outG = dbToGain (get (4));
    float thr[3], slope[3], gain[3];
    for (int k = 0; k < 3; ++k)
    {
        thr[k] = get (5 + 3 * k);
        slope[k] = 1.0f - 1.0f / get (6 + 3 * k);
        gain[k] = dbToGain (get (7 + 3 * k));
    }
    auto lr = [this] (int f, int c, float v) { return mbf[(size_t) f][(size_t) c][1].processSingleSampleRaw (mbf[(size_t) f][(size_t) c][0].processSingleSampleRaw (v)); };

    float* d[2] = { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float band[3][2];
        for (int c = 0; c < 2; ++c)
        {
            const float x = d[c][i];
            const float lowMid = lr (0, c, x), hi = lr (1, c, x);
            band[0][c] = lr (2, c, lowMid);
            band[1][c] = lr (3, c, lowMid);
            band[2][c] = lr (4, c, hi) + lr (5, c, hi);
        }
        for (int k = 0; k < 3; ++k)
        {
            const float lvl = gainToDb (juce::jmax (std::abs (band[k][0]), std::abs (band[k][1])));
            const float target = juce::jmax (0.0f, (lvl - thr[k]) * slope[k]);
            mbGr[(size_t) k] = target + (mbGr[(size_t) k] - target) * (target > mbGr[(size_t) k] ? atk : rel);
        }
        for (int c = 0; c < 2; ++c)
        {
            float sum = 0.0f;
            for (int k = 0; k < 3; ++k) sum += band[k][c] * dbToGain (-mbGr[(size_t) k]) * gain[k];
            d[c][i] = sum * outG;
        }
    }
    for (size_t k = 0; k < 3; ++k) meters[k] = mbGr[k];
}

void BuiltinFx::doReverb (juce::AudioBuffer<float>& b)
{
    const float mix = get (3) * 0.01f;
    fdn.setParams (get (0), get (1), get (2), get (5), get (6) * 0.01f);
    const int len = (int) ring[0].size();
    if (len == 0) return;
    const int delay = juce::jlimit (0, len - 1, (int) (get (4) * 0.001f * (float) rate));   // il pre-ritardo tocca solo la stanza
    for (int at = 0; at < b.getNumSamples(); at += wetBuffer.getNumSamples())
    {
        const int n = juce::jmin (wetBuffer.getNumSamples(), b.getNumSamples() - at);
        auto& tmp = fdnIn;
        for (int i = 0; i < n; ++i, ringPos = (ringPos + 1) % len)
        {
            ring[0][(size_t) ringPos] = b.getSample (0, at + i);
            ring[1][(size_t) ringPos] = b.getSample (1, at + i);
            const size_t rp = (size_t) ((ringPos - delay + len) % len);
            tmp[(size_t) i] = 0.5f * (ring[0][rp] + ring[1][rp]);
        }
        fdn.process (tmp.data(), wetBuffer.getWritePointer (0), wetBuffer.getWritePointer (1), n);
        const float dry = 1.0f - mix;
        for (int ch = 0; ch < 2; ++ch)
        {
            b.applyGainRamp (ch, at, n, reverbDry < 0.0f ? dry : reverbDry, dry);
            b.addFrom (ch, at, wetBuffer, ch, 0, n, mix);
        }
        reverbDry = dry;
    }
}

void BuiltinFx::doDelay (juce::AudioBuffer<float>& b)
{
    if (ring[0].empty()) return;
    const int n = (int) ring[0].size();
    const float target = juce::jlimit (1.0f, (float) (n - 2), get (0) * 0.001f * (float) rate);
    const float fb = get (1) * 0.01f, mix = get (2) * 0.01f;
    const bool ping = getBool (3) && ! mono;   // su una traccia mono il ping-pong perderebbe un'eco su due
    const float damp = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 6000.0f / (float) rate);   // passa-basso nel feedback
    if (delayNow < 0.0f) delayNow = target;
    float* L = b.getWritePointer (0);
    float* R = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        delayNow += (target - delayNow) * 0.0005f;   // il tempo scivola: niente scatti quando si gira la manopola
        const float wl = readFrac (ring[0], ringPos, delayNow), wr = readFrac (ring[1], ringPos, delayNow);
        fbLp[0] += damp * (wl - fbLp[0]);
        fbLp[1] += damp * (wr - fbLp[1]);
        const float inL = L[i], inR = R[i];
        if (ping) { ring[0][(size_t) ringPos] = 0.5f * (inL + inR) + fb * fbLp[1]; ring[1][(size_t) ringPos] = fb * fbLp[0]; }
        else      { ring[0][(size_t) ringPos] = inL + fb * fbLp[0];               ring[1][(size_t) ringPos] = inR + fb * fbLp[1]; }
        L[i] = inL + mix * wl;
        R[i] = inR + mix * wr;
        if (++ringPos == n) ringPos = 0;
    }
}

// shortcut: nessun sovracampionamento, con drive alto compare un po' di aliasing; da aggiungere se serve.
void BuiltinFx::doSaturator (juce::AudioBuffer<float>& b)
{
    const float g = dbToGain (get (0)), norm = 1.0f / std::tanh (g), mix = get (2) * 0.01f, outG = dbToGain (get (3));
    const float tone = juce::jmin (get (1), (float) (rate * 0.45));
    if (tone != lastLp)
    {
        lastLp = tone;
        for (int c = 0; c < 2; ++c) lp[(size_t) c][0].setCoefficients (juce::IIRCoefficients::makeLowPass (rate, tone, 0.7071));
    }
    const bool useTone = get (1) < 19500.0f;
    for (int c = 0; c < 2; ++c)
    {
        float* d = b.getWritePointer (c);
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            float wet = std::tanh (g * d[i]) * norm;
            if (useTone) wet = lp[(size_t) c][0].processSingleSampleRaw (wet);
            d[i] = ((1.0f - mix) * d[i] + mix * wet) * outG;
        }
    }
}

void BuiltinFx::doChorus (juce::AudioBuffer<float>& b)
{
    if (ring[0].empty()) return;
    const int n = (int) ring[0].size();
    const float hz = get (0), depth = get (1) * 0.001f * (float) rate, mix = get (2) * 0.01f;
    const float base[3] = { 0.011f * (float) rate, 0.016f * (float) rate, 0.022f * (float) rate };   // tre voci per canale, ognuna con il suo ritardo e la sua fase
    const double inc = (double) hz / rate;
    float* L = b.getWritePointer (0);
    float* R = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float wl = 0.0f, wr = 0.0f;
        for (int v = 0; v < 3; ++v)
        {
            const double pl = lfoPhase + v / 3.0, pr = lfoPhase + v / 3.0 + 1.0 / 6.0 + 0.25;   // la destra e' sfasata: la voce si allarga
            wl += readFrac (ring[0], ringPos, base[v] + depth * std::sin ((float) (juce::MathConstants<double>::twoPi * pl)));
            wr += readFrac (ring[1], ringPos, base[v] + depth * std::sin ((float) (juce::MathConstants<double>::twoPi * pr)));
        }
        ring[0][(size_t) ringPos] = L[i];
        ring[1][(size_t) ringPos] = R[i];
        L[i] = L[i] * (1.0f - 0.5f * mix) + wl * (0.5f / 3.0f) * mix;
        R[i] = R[i] * (1.0f - 0.5f * mix) + wr * (0.5f / 3.0f) * mix;
        if (++ringPos == n) ringPos = 0;
        lfoPhase += inc;
        if (lfoPhase >= 1.0) lfoPhase -= 1.0;
    }
}

void BuiltinFx::doPitch (juce::AudioBuffer<float>& b)
{
    shifter->process (b.getWritePointer (0), b.getWritePointer (1), b.getNumSamples(),
                      std::pow (2.0f, get (0) / 12.0f), std::pow (2.0f, get (1) / 12.0f), get (2) * 0.01f);
    detPk = juce::jmax (detPk, shifter->lastF0());   // per il grafico del tono
}

// Banda stretta + risonanza (il piccolo altoparlante), distorsione, fruscio, passa-basso e un po' di stanza.
void BuiltinFx::doScene (juce::AudioBuffer<float>& b)
{
    const float h = get (0), l = juce::jmin (get (1), (float) (rate * 0.45)), res = get (2), resGain = get (3);
    if (h != lastHp || l != lastLp)
    {
        lastHp = h; lastLp = l;
        for (int c = 0; c < 2; ++c)
        {
            hp[(size_t) c][0].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, h, 0.5412));
            hp[(size_t) c][1].setCoefficients (juce::IIRCoefficients::makeHighPass (rate, h, 1.3066));
            lp[(size_t) c][0].setCoefficients (juce::IIRCoefficients::makeLowPass (rate, l, 0.5412));
            lp[(size_t) c][1].setCoefficients (juce::IIRCoefficients::makeLowPass (rate, l, 1.3066));
        }
    }
    if (res != lastRes || resGain != lastResGain)
    {
        lastRes = res; lastResGain = resGain;
        for (auto& f : peak) f.setCoefficients (juce::IIRCoefficients::makePeakFilter (rate, res, 1.4, dbToGain (resGain)));
    }
    const float driveDb = get (4), g = dbToGain (driveDb), norm = 0.5f / std::tanh (g * 0.5f);   // a -6 dBFS il livello resta quello
    const float hiss = get (5) * 0.0005f, mix = get (7) * 0.01f, outG = dbToGain (get (8));
    const float room = get (6) * 0.01f;
    const float gateRel = std::exp (-1.0f / (0.4f * (float) rate)), lowK = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 800.0f / (float) rate);
    // al massimo una fetta di 10 ms per volta (processBlock divide in fette): 2048 basta fino a 192 kHz
    float dryData[2][2048];
    const int n = juce::jmin (b.getNumSamples(), 2048);
    for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::copy (dryData[c], b.getReadPointer (c), n);

    float* d[2] = { b.getWritePointer (0), b.getWritePointer (1) };
    for (int i = 0; i < n; ++i)
    {
        // il fruscio c'e' solo mentre si parla (e per poco dopo), non per tutta la traccia vuota
        noiseGate = juce::jmax (juce::jmax (std::abs (d[0][i]), std::abs (d[1][i])) * 50.0f, noiseGate * gateRel);
        const float white = noise.nextFloat() * 2.0f - 1.0f;
        for (int c = 0; c < 2; ++c)
        {
            float v = hp[(size_t) c][1].processSingleSampleRaw (hp[(size_t) c][0].processSingleSampleRaw (d[c][i]));
            v = peak[(size_t) c].processSingleSampleRaw (v);
            if (driveDb > 0.05f) v = std::tanh (g * v) * norm;
            noiseLp[(size_t) c] += lowK * (white - noiseLp[(size_t) c]);
            v += (white - noiseLp[(size_t) c]) * hiss * juce::jmin (1.0f, noiseGate);
            d[c][i] = lp[(size_t) c][1].processSingleSampleRaw (lp[(size_t) c][0].processSingleSampleRaw (v));
        }
    }
    if (room > 0.005f)
    {
        juce::Reverb::Parameters p;
        p.roomSize = 0.3f;
        p.damping = 0.6f;
        p.width = 0.7f;
        p.wetLevel = room * 0.35f;                   // juce::Reverb moltiplica dry per 2 e wet per 3
        p.dryLevel = (1.0f - 0.5f * room) * 0.5f;
        p.freezeMode = 0.0f;
        reverb.setParameters (p);
        reverb.processStereo (d[0], d[1], n);
    }
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            d[c][i] = (dryData[c][i] + (d[c][i] - dryData[c][i]) * mix) * outG;
}

void BuiltinFx::doCompressor (juce::AudioBuffer<float>& b)
{
    const float thr = get (0), ratio = get (1), knee = juce::jmax (0.01f, get (2)), makeup = get (5);
    const float attK = std::exp (-1.0f / (get (3) * 0.001f * (float) rate)), relK = std::exp (-1.0f / (get (4) * 0.001f * (float) rate));
    const float detK = std::exp (-1.0f / (0.01f * (float) rate));
    float* L = b.getWritePointer (0);
    float* R = b.getWritePointer (1);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float lvl = juce::jmax (std::abs (L[i]), std::abs (R[i]));   // rivelatore stereo collegato
        env = lvl > env ? lvl : env * detK;
        const float target = compReductionDb (gainToDb (env), thr, ratio, knee);
        compGr = target + (compGr - target) * (target > compGr ? attK : relK);
        const float g = dbToGain (makeup - compGr);
        L[i] *= g;
        R[i] *= g;
    }
    meters[0] = compGr;
    detPk = juce::jmax (detPk, compGr);   // nel grafico: la riduzione nel tempo
}

void BuiltinFx::doDenoise (juce::AudioBuffer<float>& b)
{
    meters[0] = reducer->process (b.getWritePointer (0), b.getWritePointer (1), b.getNumSamples(), get (0), get (1), get (2));
}

void BuiltinFx::doCurveEq (juce::AudioBuffer<float>& b)
{
    const float out = dbToGain (get (numBands));
    curveStft->process (b.getWritePointer (0), b.getWritePointer (1), b.getNumSamples(), [this]
    {
        const float binHz = (float) rate / (float) curveStft->size();
        for (size_t k = 0; k < curveGain.size(); ++k) curveGain[k] = dbToGain (curveDbAt ((float) k * binHz));
        curveStft->applyGains (curveGain.data());
    });
    b.applyGain (out);
}

void BuiltinFx::doCloneReverb (juce::AudioBuffer<float>& b)
{
    if (! hasImpulse.load() || wetBuffer.getNumSamples() == 0) return;
    const float gain = dbToGain (get (0));
    for (int at = 0; at < b.getNumSamples(); at += wetBuffer.getNumSamples())
    {
        const int n = juce::jmin (wetBuffer.getNumSamples(), b.getNumSamples() - at);
        for (int c = 0; c < 2; ++c) wetBuffer.copyFrom (c, 0, b, c, at, n);
        auto block = juce::dsp::AudioBlock<float> (wetBuffer).getSubBlock (0, (size_t) n);
        convolution->process (juce::dsp::ProcessContextReplacing<float> (block));
        for (int c = 0; c < 2; ++c) b.addFrom (c, at, wetBuffer, c, 0, n, gain);
    }
}

//==============================================================================
// Fondo esterno: ogni elemento e' sintetizzato campione per campione e sommato al segnale in ingresso.
void BuiltinFx::doOutdoor (juce::AudioBuffer<float>& b)
{
    const float outG = dbToGain (get (0)), wind = get (1) * 0.01f, birds = get (2) * 0.01f, crick = get (3) * 0.01f, waves = get (4) * 0.01f, traffic = get (5) * 0.01f;
    const float sr = (float) rate, twoPi = juce::MathConstants<float>::twoPi;
    auto pole = [sr, twoPi] (float hz) { return 1.0f - std::exp (-twoPi * hz / sr); };
    auto rnd = [this] { return noise.nextFloat(); };   // 0..1
    auto& o = amb;
    float* d[2] = { b.getWritePointer (0), b.getWritePointer (1) };
    const float kGust = pole (0.3f), kRumble = pole (0.15f), kLo = pole (180.0f), kMid = pole (900.0f), kBand = pole (250.0f), kSea = pole (1200.0f), kFoam = pole (3000.0f);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        // vento: rumore passa-basso la cui apertura segue le raffiche
        if (--o.gustLeft <= 0) { o.gustTarget = 0.15f + 0.85f * rnd(); o.gustLeft = (int) ((1.5f + 3.0f * rnd()) * sr); }
        o.gust += (o.gustTarget - o.gust) * kGust;
        const float kWind = pole (120.0f + 700.0f * o.gust), windG = wind * (0.15f + 0.85f * o.gust) * 6.0f;
        // onde: la spinta sale e scende in 7-11 secondi
        o.wavePh += 1.0 / (o.wavePeriod * sr);
        if (o.wavePh >= 1.0) { o.wavePh -= 1.0; o.wavePeriod = 7.0 + 4.0 * rnd(); }
        const float swell = std::pow (0.5f + 0.5f * std::sin (twoPi * (float) o.wavePh), 2.2f);
        const float kSwell = pole (300.0f + 1500.0f * swell);
        // traffico: brontolio continuo e ogni tanto un'auto che passa (rumore a banda media che sale e scende)
        if (--o.rumbleLeft <= 0) { o.rumbleTarget = 0.4f + 0.6f * rnd(); o.rumbleLeft = (int) ((2.0f + 4.0f * rnd()) * sr); }
        o.rumble += (o.rumbleTarget - o.rumble) * kRumble;
        float car = 0.0f;
        if (o.carLeft > 0) { car = std::pow (std::sin (juce::MathConstants<float>::pi * (1.0f - (float) o.carLeft / (float) o.carLen)), 2.0f); --o.carLeft; }
        else if (traffic > 0.02f && --o.carWait <= 0) { o.carLen = (int) ((3.0f + 3.0f * rnd()) * sr); o.carLeft = o.carLen; o.carPan = rnd(); o.carWait = (int) ((6.0f + 10.0f * rnd()) / (0.3f + traffic) * sr); }

        float mix[2] = { 0.0f, 0.0f };
        for (int c = 0; c < 2; ++c)
        {
            const size_t k = (size_t) c;
            const float w = rnd() * 2.0f - 1.0f;
            o.w1[k] += (w - o.w1[k]) * kWind; o.w2[k] += (o.w1[k] - o.w2[k]) * kWind;
            float v = o.w2[k] * windG;
            const float s = rnd() * 2.0f - 1.0f;
            o.sea[k] += (s - o.sea[k]) * kSwell; o.foam[k] += (s - o.foam[k]) * kFoam;
            v += waves * (o.sea[k] * 3.0f * swell + (s - o.foam[k]) * 0.25f * swell * swell * swell);
            const float t = rnd() * 2.0f - 1.0f;
            o.t1[k] += (t - o.t1[k]) * kLo; o.t2[k] += (o.t1[k] - o.t2[k]) * kLo;
            o.c1[k] += (t - o.c1[k]) * kMid; o.c2[k] += (t - o.c2[k]) * kBand;
            v += traffic * (o.t2[k] * 5.0f * o.rumble + (o.c1[k] - o.c2[k]) * 1.8f * car * (c == 0 ? 1.0f - o.carPan : o.carPan) * 2.0f);
            mix[c] = v;
        }
        // uccelli: frasi di 2-5 trilli, ognuno uno scivolo di frequenza con inviluppo morbido
        for (auto& bd : o.birds)
        {
            float out = 0.0f;
            if (bd.chirpLeft > 0)
            {
                const float t = 1.0f - (float) bd.chirpLeft / (float) bd.chirpLen, f = bd.f0 + (bd.f1 - bd.f0) * t, e = std::sin (juce::MathConstants<float>::pi * t);
                bd.ph += twoPi * f / sr;
                out = (std::sin ((float) bd.ph) + 0.3f * std::sin (2.0f * (float) bd.ph)) * e * e * bd.amp;
                if (--bd.chirpLeft == 0) { --bd.phraseLeft; bd.gapLeft = (int) ((0.06f + 0.1f * rnd()) * sr); bd.f0 *= 0.9f + 0.2f * rnd(); }
            }
            else if (bd.gapLeft > 0) --bd.gapLeft;
            else if (bd.phraseLeft > 0)
            {
                bd.chirpLen = (int) ((0.05f + 0.07f * rnd()) * sr); bd.chirpLeft = bd.chirpLen;
                bd.f1 = bd.f0 * (0.7f + 0.7f * rnd());
            }
            else if (birds > 0.02f && --bd.wait <= 0)
            {
                bd.phraseLeft = 2 + (int) (rnd() * 4.0f); bd.f0 = 2200.0f + 2800.0f * rnd(); bd.pan = rnd(); bd.amp = 0.25f + 0.5f * rnd();
                bd.wait = (int) ((3.0f + 8.0f * rnd()) / (0.2f + 1.8f * birds) * sr);
            }
            mix[0] += out * birds * (1.0f - bd.pan) * 0.5f; mix[1] += out * birds * bd.pan * 0.5f;
        }
        // grilli: due voci, una portante a ~4,5 kHz a impulsi rapidi raggruppati
        for (size_t v = 0; v < 2 && crick > 0.0f; ++v)
        {
            o.cricketPh[v] += (double) (twoPi * (v == 0 ? 4300.0f : 4750.0f) / sr);
            o.cricketPulse[v] += (v == 0 ? 36.0 : 31.0) / (double) sr;
            o.cricketGroup[v] += (v == 0 ? 2.6 : 3.1) / (double) sr;
            const double pf = o.cricketPulse[v] - std::floor (o.cricketPulse[v]), gf = o.cricketGroup[v] - std::floor (o.cricketGroup[v]);
            const float pulse = pf < 0.5 ? (float) std::sin (pf * 2.0 * juce::MathConstants<double>::pi) : 0.0f, group = gf < 0.55 ? 1.0f : 0.0f;
            const float x = (float) std::sin (o.cricketPh[v]) * pulse * group * crick * 0.12f;
            mix[0] += x * (v == 0 ? 0.8f : 0.3f); mix[1] += x * (v == 0 ? 0.3f : 0.8f);
        }
        d[0][i] += mix[0] * outG;
        d[1][i] += mix[1] * outG;
    }
}

} // namespace fc
