#include "ControlSurface.h"
#include "Settings.h"

namespace fc::surface
{
using namespace theme;

Event decode (const juce::MidiMessage& m)
{
    Event e;
    if (m.isPitchWheel() && m.getChannel() <= 8)
    {
        e.kind = Event::Fader; e.index = m.getChannel() - 1; e.value = (float) m.getPitchWheelValue() / 16383.0f;
    }
    else if (m.isController() && m.getControllerNumber() >= 0x10 && m.getControllerNumber() <= 0x17)
    {
        const int v = m.getControllerValue();
        e.kind = Event::Knob; e.index = m.getControllerNumber() - 0x10; e.value = (float) (v < 0x40 ? v : -(v - 0x40));
    }
    else if (m.isController() && (m.getControllerNumber() == 0x3D || m.getControllerNumber() == 0x3E))
    {
        // frecce sinistra/destra senza Shift del SINCO SMC-Mixer: CC 0x3D e 0x3E, 0x7F alla pressione e 0 al rilascio. Spostano di 8 tracce la finestra dei fader
        if (m.getControllerValue() >= 0x40) e.kind = m.getControllerNumber() == 0x3E ? Event::BankUp : Event::BankDown;
    }
    else if (m.isNoteOn())   // note off e note on con velocita' 0 (tasto rilasciato) sono ignorati
    {
        const int n = m.getNoteNumber();
        if (n < 0x20) { e.kind = n < 8 ? Event::Rec : n < 16 ? Event::Solo : n < 24 ? Event::Mute : Event::Select; e.index = n & 7; }
        else switch (n)
        {
            case 0x2E: e.kind = Event::BankDown; break;
            case 0x2F: e.kind = Event::BankUp; break;
            case 0x5B: e.kind = Event::Rewind; break;
            case 0x5C: e.kind = Event::Forward; break;
            case 0x5D: e.kind = Event::Stop; break;
            case 0x5E: e.kind = Event::Play; break;
            case 0x5F: e.kind = Event::Record; break;
            default: break;
        }
    }
    return e;
}

Event SecondBank::feed (int cc, int v, double now)
{
    Event e;
    if (! handles (cc)) return e;
    const double gap = now - lastMs[cc];
    const int prev = lastVal[cc];
    lastMs[cc] = now; lastVal[cc] = v;
    if (down[cc]) { down[cc] = false; if (v == 0 && gap < 1500.0) return e; }   // rilascio del tasto

    const bool isFader = cc >= 0x28 && cc <= 0x2F, isKnob = cc >= 0x1E && cc <= 0x25;
    // tasto premuto: 0x7F isolato (dopo una pausa) e non vicino all'ultimo valore di un fader o di una manopola sullo stesso numero
    if (v == 0x7F && gap > 150.0 && ! ((isFader || isKnob) && std::abs (v - prev) <= 8 && prev != v))
    {
        down[cc] = true;
        if (cc == 0x34) e.kind = Event::Play;
        else if (cc == 0x35) e.kind = Event::Stop;
        else
        {
            static const Event::Kind kinds[] = { Event::Mute, Event::Solo, Event::Rec, Event::Select };
            e.kind = kinds[(cc - 0x14) / 8]; e.index = 8 + (cc - 0x14) % 8;
        }
        return e;
    }
    if (isFader) { e.kind = Event::Fader; e.index = 8 + cc - 0x28; e.value = (float) v / 127.0f; }
    else if (isKnob)
    {
        int& kp = knobPrev[cc - 0x1E];
        if (kp >= 0 && v != kp) { e.kind = Event::Knob; e.index = 8 + cc - 0x1E; e.value = (float) (v - kp); }   // la manopola manda un valore assoluto: si usano gli scatti
        kp = v;
    }
    return e;
}

float faderToDb (float pos)
{
    juce::NormalisableRange<double> r (-80.0, 12.0, 0.1);   // come i fader del mixer
    r.setSkewForCentre (-18.0);
    return pos <= 0.0f ? -80.0f : (float) r.convertFrom0to1 (juce::jlimit (0.0, 1.0, (double) pos));
}

juce::String savedDevice() { return settings().getValue ("surface.device", ""); }

Surface::Surface (Project& p, Transport t) : project (p), tr (std::move (t)) { std::fill (std::begin (leds), std::end (leds), -1); setScrubFrames (settings().getIntValue ("surface.scrubFrames", 1)); }

Surface::~Surface() { *alive = false; stopTimer(); allLedsOff(); for (auto& i : inputs) i->stop(); }

juce::String Surface::open (const juce::String& id)
{
    stopTimer();
    allLedsOff();
    outputs.clear();
    for (auto& i : inputs) i->stop();
    inputs.clear();
    if (id.isEmpty()) return {};
    juce::StringArray names;
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (id == "*" || d.identifier == id)
            if (auto in = juce::MidiInput::openDevice (d.identifier, this)) { in->start(); inputs.push_back (std::move (in)); names.add (d.name); }
    // i led dei tasti: il mixer li accende solo se l'app gli rimanda lo stato. Se non c'e' un'uscita con lo stesso nome si va avanti senza led
    for (auto& d : juce::MidiOutput::getAvailableDevices())
        if (names.contains (d.name))
            if (auto out = juce::MidiOutput::openDevice (d.identifier)) outputs.push_back (std::move (out));
    std::fill (std::begin (leds), std::end (leds), -1);
    if (! outputs.empty()) { refreshLeds(); startTimerHz (15); }
    return inputs.empty() ? TRANS ("Impossibile aprire l'ingresso MIDI.") : juce::String();
}

void Surface::handleIncomingMidiMessage (juce::MidiInput* src, const juce::MidiMessage& m)
{
    auto e = decode (m);
    // Mute 9-12 sono i CC 0x14-0x17, gli stessi delle manopole 5-8 del primo banco: le manopole mandano scatti relativi, mai 0x7F o 0, i tasti solo quelli
    const bool muteCc = m.isController() && m.getControllerNumber() >= 0x14 && m.getControllerNumber() <= 0x17 && (m.getControllerValue() == 0x7F || m.getControllerValue() == 0);
    const bool second2 = (e.kind == Event::None || muteCc) && m.isController() && SecondBank::handles (m.getControllerNumber());
    if (e.kind == Event::None && ! second2) return;
    {
        // il mixer ripete gli stessi messaggi su due porte (Master e Private): con "tutti gli ingressi" un tasto verrebbe contato due volte e si annullerebbe
        const juce::ScopedLock sl (lock);
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const juce::String raw = juce::String::toHexString (m.getRawData(), m.getRawDataSize());
        if (src != lastSrc && raw == lastRaw && now - lastMs < 30.0) return;
        lastSrc = src; lastRaw = raw; lastMs = now;
        if (second2) e = second.feed (m.getControllerNumber(), m.getControllerValue(), now);
    }
    if (e.kind == Event::None) return;
    juce::MessageManager::callAsync ([this, e, a = alive] { if (*a) apply (e); });
}

void Surface::setLed (int note, bool on)
{
    if (note < 0 || note >= 0x60 || leds[note] == (on ? 1 : 0)) return;
    leds[note] = on ? 1 : 0;
    const auto m = juce::MidiMessage::noteOn (1, note, (juce::uint8) (on ? 127 : 0));
    for (auto& o : outputs) o->sendMessageNow (m);
}

void Surface::refreshLeds()
{
    if (outputs.empty()) return;
    for (int s = 0; s < 8; ++s)
    {
        const auto* t = trackAt (s);
        setLed (s,      t != nullptr && t->live->armed.load());
        setLed (8 + s,  t != nullptr && t->live->solo.load());
        setLed (16 + s, t != nullptr && t->live->mute.load());
        setLed (24 + s, t != nullptr && project.isTrackSelected (t->id));
    }
    const bool playing = tr.isPlaying && tr.isPlaying(), recording = tr.isRecording && tr.isRecording();
    setLed (0x5E, playing);
    setLed (0x5F, recording);
    setLed (0x5D, ! playing && ! recording);
}

void Surface::allLedsOff()
{
    for (int n = 0; n < 0x60; ++n) if (leds[n] == 1) setLed (n, false);
}

Track* Surface::trackAt (int strip)
{
    int n = 0;
    for (auto& t : project.edit().tracks)
        if (! t.hidden && n++ == bank + strip) return &t;
    return nullptr;
}

juce::String Surface::lastEvent() const { const juce::ScopedLock sl (lock); return last; }

void Surface::apply (const Event& e)
{
    static const char* names[] = { "", "fader", "manopola", "rec", "solo", "mute", "select", "rew", "ff", "stop", "play", "record", "banco -", "banco +" };
    auto* t = e.kind >= Event::Fader && e.kind <= Event::Select ? trackAt (e.index) : nullptr;
    {
        juce::String s = names[e.kind];
        if (e.kind >= Event::Fader && e.kind <= Event::Select) s << " " << (e.index + 1) << (t != nullptr ? " -> " + t->name : " (" + TRANS ("nessuna traccia") + ")");
        const juce::ScopedLock sl (lock);
        last = s;
    }
    switch (e.kind)
    {
        case Event::Fader:  if (t) { t->live->volumeDb = faderToDb (e.value); project.liveChanged(); } break;
        case Event::Knob:   if (e.index == 0) { if (tr.scrub) tr.scrub ((int) e.value * scrubFrames); }   // la prima manopola fa scorrere il video, non regola il pan
                            else if (t) { t->live->pan = juce::jlimit (-1.0f, 1.0f, t->live->pan.load() + 0.05f * e.value); project.liveChanged(); } break;
        case Event::Rec:    if (t && tr.arm) tr.arm (*t); break;
        case Event::Solo:   if (t) { t->live->solo = ! t->live->solo.load(); project.liveChanged(); } break;
        case Event::Mute:   if (t) { t->live->mute = ! t->live->mute.load(); project.liveChanged(); } break;
        case Event::Select: if (t) { project.selectOnlyTrack (t->id); project.sendChangeMessage(); } break;
        case Event::Rewind:  if (tr.rewind) tr.rewind(); break;
        case Event::Forward: if (tr.forward) tr.forward(); break;
        case Event::Stop:    if (tr.stop) tr.stop(); break;
        case Event::Play:    if (tr.play) tr.play(); break;
        case Event::Record:  if (tr.record) tr.record(); break;
        case Event::BankDown: bank = juce::jmax (0, bank - 8); break;
        case Event::BankUp:  { int vis = 0; for (auto& x : project.getSession().tracks) vis += ! x.hidden; if (bank + 8 < vis) bank += 8; break; }
        default: break;
    }
}

Panel::Panel (Surface& s) : surface (s)
{
    deviceLbl.setText (TRANS ("CONTROLLER MIDI (MACKIE CONTROL)"), juce::dontSendNotification);
    deviceLbl.setFont (font (12.0f, true));
    deviceLbl.setColour (juce::Label::textColourId, dim);
    fillDevices();
    btBtn.setTooltip (TRANS ("Apre il pannello di macOS per collegare un mixer MIDI Bluetooth (BLE MIDI): metti prima il mixer in modalita' di abbinamento"));
    btBtn.onClick = [this]
    {
        juce::Component::SafePointer<Panel> safe (this);
        juce::BluetoothMidiDevicePairingDialogue::open (juce::ModalCallbackFunction::create ([safe] (int)
        {
            // il mixer appena collegato compare tra gli ingressi dopo un attimo
            juce::Timer::callAfterDelay (1500, [safe] { if (safe != nullptr) { safe->fillDevices(); safe->apply(); } });
        }));
    };
    scrubLbl.setText (TRANS ("MANOPOLA 1: FOTOGRAMMI PER SCATTO (scorrimento del video)"), juce::dontSendNotification);
    scrubLbl.setFont (font (12.0f, true));
    scrubLbl.setColour (juce::Label::textColourId, dim);
    scrubStep.setSliderStyle (juce::Slider::LinearHorizontal);
    scrubStep.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 24);
    scrubStep.setRange (1.0, 60.0, 1.0);
    scrubStep.setValue (surface.getScrubFrames(), juce::dontSendNotification);
    scrubStep.onValueChange = [this]
    {
        surface.setScrubFrames ((int) scrubStep.getValue());
        settings().setValue ("surface.scrubFrames", surface.getScrubFrames());
        settings().saveIfNeeded();
    };
    status.setFont (font (14.0f, true));
    hint.setFont (font (12.0f));
    hint.setColour (juce::Label::textColourId, dim);
    hint.setJustificationType (juce::Justification::topLeft);
    hint.setText (TRANS ("Fader 1-8: volume delle 8 tracce visibili. Manopola 1: scorre il video avanti e indietro (fotogrammi per scatto: vedi sopra). Manopole 2-8: pan. Tasti Rec, Solo, Mute, Select per traccia; Stop, Play, Record per il trasporto; « e » per la battuta ADR (o il marker, se non ci sono battute) precedente/successiva; "
                         "Banco -/+ per passare alle 8 tracce successive. I fader non sono motorizzati: se la posizione non corrisponde al volume, il volume salta al primo movimento. "
                         "Se il mixer ha piu' porte MIDI e non risponde, scegli \"Tutti gli ingressi MIDI\". Per un mixer Bluetooth usa il pulsante qui sopra (il mixer va messo prima in abbinamento)."), juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &deviceLbl, &devices, &btBtn, &scrubLbl, &scrubStep, &status, &hint }) addAndMakeVisible (*c);
    loading = false;
    devices.onChange = [this] { apply(); };
    apply();
    startTimerHz (5);
}

void Panel::timerCallback()
{
    if (surface.isOpen()) status.setText (TRANS ("Attivo - ultimo comando ricevuto: ") + (surface.lastEvent().isEmpty() ? TRANS ("nessuno") : surface.lastEvent()), juce::dontSendNotification);
}

void Panel::fillDevices()
{
    infos = juce::MidiInput::getAvailableDevices();
    devices.clear (juce::dontSendNotification);
    devices.addItem (TRANS ("(disattivato)"), 1);
    devices.addItem (TRANS ("Tutti gli ingressi MIDI"), 2);
    for (int i = 0; i < infos.size(); ++i) devices.addItem (infos[i].name, i + 3);
    const auto saved = savedDevice();
    devices.setSelectedId (saved.isEmpty() ? 1 : saved == "*" ? 2 : 1, juce::dontSendNotification);
    for (int i = 0; i < infos.size(); ++i) if (infos[i].identifier == saved) devices.setSelectedId (i + 3, juce::dontSendNotification);
}

void Panel::apply()
{
    if (loading) return;
    const int id = devices.getSelectedId();
    const juce::String dev = id <= 1 ? juce::String() : id == 2 ? juce::String ("*") : infos[id - 3].identifier;
    const auto err = surface.open (dev);
    settings().setValue ("surface.device", dev);
    settings().saveIfNeeded();
    status.setColour (juce::Label::textColourId, err.isNotEmpty() ? yellow : surface.isOpen() ? green : dim);
    status.setText (err.isNotEmpty() ? err : surface.isOpen() ? TRANS ("Attivo") : TRANS ("Disattivato"), juce::dontSendNotification);
}

void Panel::resized()
{
    auto r = getLocalBounds().reduced (18);
    deviceLbl.setBounds (r.removeFromTop (22));
    devices.setBounds (r.removeFromTop (28));
    r.removeFromTop (6);
    btBtn.setBounds (r.removeFromTop (28).removeFromLeft (260));
    r.removeFromTop (10);
    scrubLbl.setBounds (r.removeFromTop (22));
    scrubStep.setBounds (r.removeFromTop (28));
    r.removeFromTop (10);
    status.setBounds (r.removeFromTop (28));
    r.removeFromTop (8);
    hint.setBounds (r);
}
} // namespace fc::surface
