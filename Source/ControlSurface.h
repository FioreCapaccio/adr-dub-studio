#pragma once

#include "Model.h"
#include "Theme.h"

namespace fc::surface
{
/** Un comando del controller. Protocollo Mackie Control (quello dei mixer con fader come il SINCO SMC-Mixer): fader = pitch bend sui canali 1-8,
    manopole = CC 0x10-0x17 (1 = giro a destra, 0x41 = a sinistra), tasti = note on (0x7F premuto). */
struct Event
{
    enum Kind { None, Fader, Knob, Rec, Solo, Mute, Select, Rewind, Forward, Stop, Play, Record, BankDown, BankUp } kind = None;
    int index = 0;       // fader/manopola/tasto di traccia: 0..7 (fader del secondo banco del mixer: 8..15)
    float value = 0.0f;  // Fader: posizione 0..1; Knob: scatti (+ destra, - sinistra)
};

Event decode (const juce::MidiMessage&);
/** Posizione del fader (0..1) -> dB, con la stessa curva dei fader del mixer della app (-80..+6, meta' a -18 dB). */
float faderToDb (float pos01);

/** Secondo banco del SINCO SMC-Mixer (Shift + frecce sul mixer): il mixer manda tutto come CC (non lo si riconosce dal solo messaggio):
    mute 0x14-0x1B, solo 0x1C-0x23, rec 0x24-0x2B, select 0x2C-0x33, Play 0x34, Stop 0x35, manopole 1-8 = 0x1E-0x25 (valore assoluto), fader 1-8 = 0x28-0x2F.
    I numeri si sovrappongono (es. Rec 5 e fader 1 sono 0x28): un tasto manda solo 0x7F isolato e poi 0, un fader o una manopola un flusso di valori. */
class SecondBank
{
public:
    Event feed (int cc, int value, double nowMs);
    static bool handles (int cc) noexcept { return cc >= 0x14 && cc <= 0x35; }

private:
    double lastMs[0x36] {};
    int lastVal[0x36] {};
    bool down[0x36] {};
    int knobPrev[8] { -1, -1, -1, -1, -1, -1, -1, -1 };
};

/** Ingresso MIDI: applica i comandi alle tracce (8 per volta, a banchi) e al trasporto. */
class Surface : private juce::MidiInputCallback, private juce::Timer
{
public:
    struct Transport
    {
        std::function<void()> play, stop, record, rewind, forward;
        std::function<void (Track&)> arm;
        std::function<void (int frames)> scrub;   // manopola 1: sposta la testina di N fotogrammi (+ avanti)
        std::function<bool()> isPlaying, isRecording;   // per i led dei tasti Play, Stop e Record del mixer
    };
    Surface (Project&, Transport);
    ~Surface() override;
    /** Apre un ingresso (identifier), o tutti se "*", o nessuno se vuoto. Ritorna un errore, o stringa vuota. */
    juce::String open (const juce::String& identifier);
    void apply (const Event&);   // thread dei messaggi
    juce::String lastEvent() const;
    int getBank() const noexcept { return bank; }
    bool isOpen() const noexcept { return ! inputs.empty(); }
    /** Fotogrammi per scatto della manopola 1 (scorrimento del video). */
    int getScrubFrames() const noexcept { return scrubFrames; }
    void setScrubFrames (int n) noexcept { scrubFrames = juce::jlimit (1, 60, n); }

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void timerCallback() override { refreshLeds(); }
    Track* trackAt (int strip);
    /** Led dei tasti del mixer (Mackie Control: la stessa nota del tasto, velocita' 127 acceso e 0 spento), solo se cambiano. */
    void setLed (int note, bool on);
    void refreshLeds();
    void allLedsOff();

    Project& project;
    Transport tr;
    std::vector<std::unique_ptr<juce::MidiInput>> inputs;
    std::vector<std::unique_ptr<juce::MidiOutput>> outputs;   // le uscite con lo stesso nome degli ingressi aperti
    int leds[0x60];   // ultimo stato inviato di ogni led: -1 sconosciuto, 0 spento, 1 acceso
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    SecondBank second;
    int bank = 0;   // indice della prima traccia dei fader
    int scrubFrames = 1;
    mutable juce::CriticalSection lock;
    juce::String last, lastRaw;
    juce::MidiInput* lastSrc = nullptr;
    double lastMs = 0.0;
};

class Panel : public juce::Component, private juce::Timer
{
public:
    explicit Panel (Surface&);
    ~Panel() override { stopTimer(); }
    void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }
    void resized() override;

private:
    void apply();
    void fillDevices();   // rilegge gli ingressi MIDI (dopo aver collegato un mixer Bluetooth)
    void timerCallback() override;
    Surface& surface;
    juce::Label deviceLbl, scrubLbl, status, hint;
    juce::Slider scrubStep;
    juce::ComboBox devices;
    juce::TextButton btBtn { TRANS ("COLLEGA MIXER BLUETOOTH...") };
    juce::Array<juce::MidiDeviceInfo> infos;
    bool loading = true;
};

/** Il dispositivo scelto nelle preferenze ("*" = tutti), vuoto se nessuno. */
juce::String savedDevice();
} // namespace fc::surface
