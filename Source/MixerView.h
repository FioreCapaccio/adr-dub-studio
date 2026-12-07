#pragma once

#include "Model.h"
#include "Loudness.h"
#include "PluginHost.h"
#include "SpectrumView.h"
#include "EqEditor.h"
#include "Theme.h"

namespace fc
{
class LevelMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    void setLevels (float l, float r);
    void paint (juce::Graphics&) override;
    /** Mostra la scala numerica (dB) a destra delle barre: serve una larghezza di almeno 36 px. */
    void setShowScale (bool on) { showScale = on; repaint(); }
    void setOnLight (bool on) { onLight = on; repaint(); }   // scala con scritte scure (sul pannello argentato)
    /** Sfondo proprio (sfumato dall'alto in basso): il misuratore diventa opaco e ridisegnarlo non ridisegna la striscia sotto. */
    void setBackground (juce::Colour top, juce::Colour bottom) { bgTop = top; bgBottom = bottom; setOpaque (true); repaint(); }
    /** Testo in fondo al vano del misuratore (stile console: il valore del fader). */
    void setFooter (const juce::String& t) { if (t != footer) { footer = t; repaint(); } }
    static constexpr int scaleWidth = 20, readoutHeight = 15;
    /** Azzera il picco massimo mostrato. */
    void resetPeak() { peakMaxDb = -80.0f; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { resetPeak(); }

private:
    static float toPos (float lin);
    float dispDb[2] { -80.0f, -80.0f }, holdDb[2] { -80.0f, -80.0f };
    int holdCount[2] { 0, 0 };
    bool showScale = false, onLight = false;
    float peakMaxDb = -80.0f;   // picco massimo dall'ultimo azzeramento
    float shown[5] { 1.0e9f, 1.0e9f, 1.0e9f, 1.0e9f, 1.0e9f };   // valori dell'ultimo disegno: se non cambiano non si ridisegna
    juce::Colour bgTop, bgBottom;
    juce::String footer;
    void paintConsole (juce::Graphics&);   // vano scuro con barre a segmenti e scala interna (mixer)
};

/** Una riga della pila degli inserti plug-in. */
class InsertButton : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (const juce::MouseEvent&)> onMouse;

    void setSlot (std::shared_ptr<InsertSlot> s) { slot = std::move (s); repaint(); }
    const std::shared_ptr<InsertSlot>& getSlot() const noexcept { return slot; }
    void paint (juce::Graphics&) override;
    // il clic vale al rilascio, cosi' trascinando l'effetto non si apre il suo editor
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && onMouse) onMouse (e); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown() && contains (e.getPosition()) && onMouse) onMouse (e);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (slot == nullptr || e.mods.isPopupMenu() || e.getDistanceFromDragStart() < 5) return;
        if (auto* box = juce::DragAndDropContainer::findParentDragContainerFor (this); box != nullptr && ! box->isDragAndDropActive())
            box->startDragging ("insert", this);
    }

private:
    std::shared_ptr<InsertSlot> slot;
};

class ChannelStrip : public juce::Component, public juce::DragAndDropTarget
{
public:
    ChannelStrip (Project&, PluginHost&, std::shared_ptr<TrackLive>, int trackId, bool isMaster, bool isAux = false);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    // trascinare un effetto su un altro canale lo sposta; con Maiusc lo copia
    bool isInterestedInDragSource (const SourceDetails& d) override { return d.description == "insert"; }
    void itemDragMove (const SourceDetails& d) override { showDrop (insertAtPoint (d.localPosition)); }
    void itemDragExit (const SourceDetails&) override { showDrop (-1); }
    void itemDropped (const SourceDetails&) override;
    void paintOverChildren (juce::Graphics&) override;

    void setInfo (const juce::String& n, juce::Colour c, bool selected);
    void setBadge (const juce::Image& image, int icon);   // icona o immagine della traccia (accanto al nome)
    void syncFromLive();
    void updateMeter();
    /** Mostra il valore dell'automazione sul fader (senza modificarlo). */
    void showAutomatedVolume (float db);
    void showAutomatedPan (float pan);
    void showAutomatedSend (int k, float db);
    void showSelectedSend();   // anello e nome in giallo sulla mandata scelta per l'automazione
    void resetPeak() { meter.resetPeak(); }
    const std::shared_ptr<TrackLive>& getLive() const noexcept { return live; }

    std::function<void()> onEq;   // apre l'equalizzatore della traccia
    std::function<void()> onMatch;   // = ORIG
    int trackId;

private:
    void refreshInserts();
    void onInsert (int index, const juce::MouseEvent&);
    int insertAtPoint (juce::Point<int>) const;   // lo slot sotto il punto, o il primo libero
    void showDrop (int index) { if (index != dropSlot) { dropSlot = index; repaint(); } }
    int dropSlot = -1;

    Project& project;
    PluginHost& host;
    std::shared_ptr<TrackLive> live;
    bool master;
    bool aux;
    juce::String name;
    juce::Colour colour;
    juce::Image badgeImage;
    int badgeIcon = 0;
    bool selected = false;

    juce::Slider pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::Slider fader { juce::Slider::LinearVertical, juce::Slider::NoTextBox };
    juce::TextButton muteBtn { "M" }, soloBtn { "S" }, invertBtn { juce::String (juce::CharPointer_UTF8 ("\xc3\x98")) };
    juce::TextButton monoBtn { TRANS ("MONO") }, dimBtn { "DIM" }, matchBtn { "= ORIG" };
    juce::Label dbLabel;
    juce::TextButton eqBtn { TRANS ("EQ") }, trackLimBtn { "LIM" }, trackLimMenuBtn { juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe")) }, routeBtn;   // uscita della traccia: master o bus di gruppo
    LevelMeter meter;
    juce::Rectangle<int> panLabel, ceilLabel, grRect, sendCaptionA, sendCaptionB, sendLabelA, sendLabelB;
    juce::Rectangle<int> faderZone, nameplate;                  // stile console: pannello argentato del fader e targhetta del nome
    std::array<juce::Rectangle<int>, 3> secRect;                // intestazioni delle sezioni (ingresso/limiter, inserti, mandate)
    std::array<juce::String, 3> secName;
    juce::Slider sendA { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox },
                 sendB { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    std::array<InsertButton, 4> inserts;

    // limiter (solo master)
    juce::TextButton limBtn { TRANS ("LIMITER") };
    juce::Slider ceil { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    float grDisp = 0.0f, grHold = 0.0f;   // riduzione di guadagno del limiter mostrata e picco mantenuto (dB)
    bool limActive = false;
};

/** Pannello di misura del loudness (LUFS) con scelta dello standard di riferimento. */
class LoudnessPanel : public juce::Component, private juce::Timer
{
public:
    LoudnessPanel (Project&, Loudness::Meter&);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    Project& project;
    Loudness::Meter& meter;
    juce::ComboBox standard;
    juce::TextButton resetBtn { TRANS ("AZZERA") };
    juce::TextButton gateBtn { TRANS ("SOLO PARLATO") };   // misura dialogue-gated
    float mom = -100.0f, st = -100.0f, integ = -100.0f, lra = 0.0f, tpDb = -100.0f;
    juce::Rectangle<int> bigBox, barBox;
};

class MixerView : public juce::Component, public juce::ChangeListener, public juce::Timer, public juce::DragAndDropContainer
{
public:
    static inline int stripW = 108;   // larghezza di una striscia: cambia con il layout (Vista > Layout)

    MixerView (Project&, PluginHost&, Loudness::Meter&, SpectrumView::Reader, std::function<double()> sampleRate);
    std::function<void (int trackId)> onMatchRequest;
    ~MixerView() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    /** Azzera il picco massimo mostrato su tutti i canali. */
    void resetPeaks();
    void openEq (int trackId);   // apre l'editor di EQ e compressore della traccia

private:
    void rebuild();

    Project& project;
    PluginHost& host;
    LoudnessPanel loudnessPanel;
    SpectrumView spectrum;
    juce::TextButton tabLoud { TRANS ("LOUDNESS") }, tabSpec { TRANS ("SPETTRO") };   // schede del pannello di analisi
    void showAnalysis (bool spec);
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<ChannelStrip>> strips;
    std::unique_ptr<ChannelStrip> masterStrip;
    std::unique_ptr<ChannelStrip> auxStrips[2];
    bool groupInUse (int k) const;   // un bus di gruppo si vede solo se serve: ha tracce, inserti o un fader/mute/solo cambiati
    int groupUseMask = 0;
    unsigned hiddenSignature = 0;   // quali tracce sono nascoste: se cambia si rifa' il layout
    unsigned computeHiddenSignature() const;
    std::unique_ptr<ChannelStrip> groupStrips[Session::kNumGroups];   // a destra delle tracce, nell'area scorrevole
    void makeAux (int k);
    std::vector<std::pair<std::shared_ptr<TrackLive>, std::unique_ptr<EqWindow>>> eqWindows;
    void makeGroup (int k);
};

} // namespace fc
