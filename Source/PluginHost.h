#pragma once

#include "AudioEngine.h"
#include "BuiltinFx.h"
#include "FxPreview.h"
#include "Theme.h"

namespace fc
{
class PluginBrowser;
/** Finestra con l'editor di un plug-in. */
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (std::shared_ptr<InsertSlot> s, const juce::String& title, std::function<void (PluginWindow*)> onClose, std::function<void()> onBypassChanged = {});
    void closeButtonPressed() override { if (closeCallback) closeCallback (this); }
    std::shared_ptr<InsertSlot> slot;

private:
    std::function<void (PluginWindow*)> closeCallback;
};

/** Gestisce gli inserti VST3 (per traccia e sul master): ricerca, caricamento, editor, ripristino dalla sessione. */
class PluginHost : private juce::Timer
{
public:
    static constexpr int kBlock = Mixer::kChunk;   // dimensione massima dei blocchi con cui si chiama processBlock

    explicit PluginHost (AudioEngine&);
    ~PluginHost();

    std::function<void()> onChanged;                       // la catena di una traccia e' cambiata (aggiorna la UI)
    std::function<void()> onEdited;                        // l'utente ha regolato un plug-in: la sessione e' da salvare
    void checkEdited() { if (edited->exchange (false) && onEdited) onEdited(); }
    std::function<void (const juce::String&)> onError;

    /** Apre il browser degli effetti (integrati e VST3) e aggiunge quello scelto in coda alla catena. */
    void pickAndAdd (std::shared_ptr<TrackLive> live, juce::Component* centreAround);
    void removeSlot (TrackLive&, int index);
    void moveSlot (TrackLive&, int index, int delta);
    void setBypass (TrackLive&, int index, bool bypass);
    void openEditor (std::shared_ptr<InsertSlot>, const juce::String& ownerName);

    /** Dopo il caricamento di una sessione: istanzia i plug-in salvati (in modo asincrono). */
    void restoreAll (const Session&);
    /** Alla variazione della frequenza di campionamento. */
    void reprepareAll (const Session&);
    /** Chiude gli editor dei plug-in che non esistono piu' nella sessione. */
    void pruneWindows (const Session&);
    void closeAllWindows();

    void addFromFile (std::shared_ptr<TrackLive> live, const juce::File&, std::function<void (juce::String)> done = {});
    /** Aggiunge in coda un effetto integrato (stateB64: le regolazioni fatte nell'anteprima). */
    void addBuiltin (std::shared_ptr<TrackLive> live, BuiltinFx::Kind, std::function<void (juce::String)> done = {}, const juce::String& stateB64 = {});
    /** Sceglie un effetto per un singolo spezzone (o, con 'editing', ne cambia le regolazioni) e lo consegna a 'done'. */
    void chooseForClip (PreviewSource, const ClipFx::Item* editing, juce::Component* centreAround, std::function<void (ClipFx::Item)> done);
    /** Istanzia la catena di uno spezzone (i VST3 in modo asincrono); se un effetto non si carica 'done' riceve una catena vuota. */
    void createChain (const std::vector<ClipFx::Item>&, std::function<void (std::vector<std::shared_ptr<InsertSlot>>)> done);
    /** Trascinamento nel mixer: sposta l'effetto in 'to' alla posizione 'at', o ne mette li' una copia. */
    void transferSlot (std::shared_ptr<TrackLive> from, std::shared_ptr<InsertSlot>, std::shared_ptr<TrackLive> to, int at, bool copy);
    static constexpr int kMaxSlots = 4;   // quanti se ne vedono nel mixer
    /** Il pezzo di clip da far sentire nell'anteprima del browser, per la traccia a cui si aggiunge l'effetto. */
    std::function<PreviewSource (const TrackLive&)> previewSource;

    static juce::Array<juce::File> findInstalledVST3();

private:
    juce::String prepareInstance (juce::AudioProcessor&);
    void instantiate (std::shared_ptr<InsertSlot>, std::function<void (juce::String)> done);
    void append (TrackLive&, std::shared_ptr<InsertSlot>);
    void insertAt (TrackLive&, std::shared_ptr<InsertSlot>, int at);
    juce::Array<juce::PluginDescription> effectsInFile (const juce::File&);
    void showBrowser (PluginBrowser*, const juce::String& title, juce::Component* centreAround);
    void editClipPlugin (ClipFx::Item, std::function<void (ClipFx::Item)> done);
    std::unique_ptr<PluginWindow> clipWindow;   // editor VST3 di un effetto da spezzone: chiudendolo si applica

    AudioEngine& engine;
    juce::AudioPluginFormatManager formats;
    juce::OwnedArray<PluginWindow> windows;
    juce::Component::SafePointer<juce::Component> browser;   // l'elenco aperto: va zittito prima che il motore audio sparisca
    std::shared_ptr<std::atomic<bool>> edited = std::make_shared<std::atomic<bool>> (false);
    void timerCallback() override { checkEdited(); }
    void stopPreview();
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace fc
