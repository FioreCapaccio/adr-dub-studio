#include "MainComponent.h"
#include "ThemeManager.h"
#include "ThemeEditor.h"
#include "DubWorkflow.h"
#include "CueSheet.h"
#include "AudioAlign.h"
#include "SampleEditor.h"
#include "Pool.h"
#include "LogicalEditor.h"
#include "BatchRename.h"
#include "DirectorMix.h"
#include "Manual.h"
#include "LicenseUi.h"
#include "StemSeparatorUi.h"
#include "AraEdit.h"
#include "AutoDuck.h"
#include "BoothTools.h"
#include "Relink.h"
#include "Versions.h"
#include "SessionCheck.h"
#include "WorkflowGuide.h"
#include "Conform.h"
#include "ExternalSync.h"
#include "VideoSupport.h"
#include "Commands.h"
#include "ExportDialog.h"
#include "Settings.h"
#include "SessionSettings.h"
#include "AdrImport.h"
#include "ProjectImport.h"
#include "TakeImport.h"
#include "AudioTools.h"

namespace fc
{
using namespace theme;

namespace
{
struct LayoutPreset { const char* id; const char* name; int headerW, stripW, trackH; float scale; };   // scale: ingrandimento di tutta l'interfaccia (testi e pulsanti compresi)
const LayoutPreset kLayouts[] = { { "compact", TRX ("Compatto"), 232, 96, 60, 0.85f }, { "standard", TRX ("Standard"), 264, 108, 96, 1.0f }, { "large", TRX ("Ampio"), 320, 136, 150, 1.15f } };


juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("ArotronStudio").getChildFile ("audio.xml");
}

juce::File appDataFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support").getChildFile ("ArotronStudio");
}
juce::File autosaveFile() { return appDataFolder().getChildFile ("autosave.arostudio"); }
juce::File autosaveInfo() { return appDataFolder().getChildFile ("autosave.info"); }
juce::File runningFlag() { return appDataFolder().getChildFile ("running.flag"); }

/** Le registrazioni stanno nella cartella dei media della sessione (si spostano insieme); senza file di sessione, in Musica, e al primo salvataggio vengono portate dentro. */
juce::File recordingsFolder (const Project& p) { return p.mediaFolder ("Registrazioni"); }
} // namespace

//==============================================================================
/** Esporta l'audio della sessione (mixdown o stem) con barra di avanzamento. */
class ExportJob : public juce::ThreadWithProgressWindow
{
public:
    ExportJob (Session s, double r, ExportOptions o, juce::File t, juce::String name, std::function<void (ExportResult)> d)
        : juce::ThreadWithProgressWindow (TRANS ("Esportazione in corso..."), true, true),
          session (std::move (s)), rate (r), options (std::move (o)), target (std::move (t)), baseName (std::move (name)), done (std::move (d)) {}

    void run() override
    {
        result = exportSession (session, rate, options, target, baseName, [this] (double p) { setProgress (p); return ! threadShouldExit(); });
    }

    void threadComplete (bool) override { if (done) done (result); }

private:
    Session session;
    double rate;
    ExportOptions options;
    juce::File target;
    juce::String baseName;
    std::function<void (ExportResult)> done;
    ExportResult result;
};

/** Esporta piu' preset in sequenza (esportazione in batch). */
class BatchExportJob : public juce::ThreadWithProgressWindow
{
public:
    struct Item { ExportOptions options; juce::File target; };
    BatchExportJob (Session s, double r, std::vector<Item> items, juce::String name, std::function<void (juce::StringArray, juce::StringArray)> d)
        : juce::ThreadWithProgressWindow (TRANS ("Esportazione in batch..."), true, true),
          session (std::move (s)), rate (r), list (std::move (items)), baseName (std::move (name)), done (std::move (d)) {}

    void run() override
    {
        for (size_t i = 0; i < list.size() && ! threadShouldExit(); ++i)
        {
            setStatusMessage (list[i].options.presetName);
            const double base = (double) i / (double) list.size(), span = 1.0 / (double) list.size();
            const auto r = exportSession (session, rate, list[i].options, list[i].target, baseName, [this, base, span] (double p) { setProgress (base + span * p); return ! threadShouldExit(); });
            if (r.ok) for (auto& f : r.files) files.add (f); else errors.add (list[i].options.presetName + ": " + r.message);
        }
    }
    void threadComplete (bool) override { if (done) done (files, errors); }

private:
    Session session;
    double rate;
    std::vector<Item> list;
    juce::String baseName;
    std::function<void (juce::StringArray, juce::StringArray)> done;
    juce::StringArray files, errors;
};

/** Ricerca dei media mancanti in una cartella, in un thread con barra di avanzamento. */
class RelinkJob : public juce::ThreadWithProgressWindow
{
public:
    RelinkJob (juce::AudioFormatManager& f, Session s, juce::File dir, double r, juce::String videoName, std::function<void (relink::Result)> d)
        : juce::ThreadWithProgressWindow (TRANS ("Cerco i media mancanti..."), true, true),
          fm (f), session (std::move (s)), folder (std::move (dir)), rate (r), video (std::move (videoName)), done (std::move (d)) {}

    void run() override { result = relink::search (fm, session, folder, rate, video, [this] (double p) { setProgress (p); return ! threadShouldExit(); }); }
    void threadComplete (bool) override { if (done) done (result); }

private:
    juce::AudioFormatManager& fm;
    Session session;
    juce::File folder;
    double rate;
    juce::String video;
    std::function<void (relink::Result)> done;
    relink::Result result;
};

/** Rilevamento dei tagli del video in un thread, con barra di avanzamento. */
class CutJob : public juce::ThreadWithProgressWindow
{
public:
    CutJob (juce::File v, double sens, std::function<void (bool, std::vector<double>, juce::String)> d)
        : juce::ThreadWithProgressWindow (TRANS ("Analisi del video: ricerca dei tagli..."), true, true), file (std::move (v)), sensitivity (sens), done (std::move (d)) {}

    void run() override
    {
        ok = video::detectCuts (file, sensitivity, [this] (double p) { setProgress (p); return ! threadShouldExit(); }, cuts, error);
    }
    void threadComplete (bool) override { if (done) done (ok, cuts, error); }

private:
    juce::File file;
    double sensitivity;
    std::function<void (bool, std::vector<double>, juce::String)> done;
    std::vector<double> cuts;
    juce::String error;
    bool ok = false;
};

/** Esporta un .mov con il video originale (non ricodificato) e il mix della sessione come audio. */
class VideoExportJob : public juce::ThreadWithProgressWindow
{
public:
    /** from/to: intervallo della timeline in campioni (to <= from = tutto il video). */
    VideoExportJob (Session s, double r, juce::File v, double off, juce::File o, int64_t from, int64_t to, std::shared_ptr<video::BurnIn> b, std::function<void (bool, juce::String)> d)
        : juce::ThreadWithProgressWindow (TRANS ("Esportazione video con mix..."), true, true),
          session (std::move (s)), rate (r), videoFile (std::move (v)), offset (off), outFile (std::move (o)), rangeFrom (from), rangeTo (to), burn (std::move (b)), done (std::move (d)) {}

    void run() override
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("arotron_mix", ".wav");
        juce::String msg;
        for (auto& t : session.tracks) if (t.live->trackType.load() == TrackGuide) t.live->mute = true;   // la Guida (dialogo originale) non entra nel video consegnato
        ok = renderMixdown (session, rate, tmp, [this] (double p) { setProgress (p * 0.4); return ! threadShouldExit(); }, msg, rangeFrom, rangeTo);
        if (ok)
        {
            auto prog = [this] (double p) { setProgress (0.4 + 0.6 * p); return ! threadShouldExit(); };
            const double a = rangeTo > rangeFrom ? (double) rangeFrom / rate : 0.0, b = rangeTo > rangeFrom ? (double) rangeTo / rate : -1.0;
            ok = burn != nullptr ? video::muxAudioBurnIn (videoFile, tmp, outFile, offset, *burn, prog, msg, a, b) : video::muxAudio (videoFile, tmp, outFile, offset, prog, msg, a, b);
        }
        tmp.deleteFile();
        message = ok ? TRANS ("Video esportato in ") + outFile.getFullPathName() : msg;
    }

    void threadComplete (bool) override { if (done) done (ok, message); }

private:
    Session session;
    double rate;
    juce::File videoFile;
    double offset = 0.0;
    juce::File outFile;
    int64_t rangeFrom = 0, rangeTo = -1;
    std::shared_ptr<video::BurnIn> burn;
    std::function<void (bool, juce::String)> done;
    bool ok = false;
    juce::String message;
};

//==============================================================================
MainComponent::MainComponent()
{
    formats.registerBasicFormats();

    std::unique_ptr<juce::XmlElement> saved = juce::XmlDocument::parse (settingsFile());
    engine.initialise (saved.get());

    pluginHost = std::make_unique<PluginHost> (engine);
    project = std::make_unique<Project> (formats, engine.getSampleRate());
    project->onPublish = [this] (std::shared_ptr<const Session> s) { engine.publish (std::move (s)); };
    project->onSessionLoaded = [this] { pluginHost->restoreAll (project->getSession()); };
    project->onAskDeleteAutomation = [this] (std::function<void (int)> answer)   // 0 annulla, 1 solo i clip, 2 clip e automazione
    {
        auto opts = juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon, TRANS ("Elimina take"),
                                                                    TRANS ("Le take da eliminare hanno dei punti di automazione. Eliminare anche l'automazione relativa a queste take?"),
                                                                    TRANS ("Elimina anche l'automazione"), TRANS ("Solo le take"), TRANS ("Annulla"));
        juce::NativeMessageBox::showAsync (opts, [answer] (int r) { answer (r == 0 ? 2 : (r == 1 ? 1 : 0)); });   // Si = 0, No = 1, Annulla = 2
    };
    project->isPlayingFn = [this] { return engine.isPlaying(); };
    project->positionFn = [this] { return engine.getPosition(); };
    pluginHost->onChanged = [this] { project->liveChanged(); adviseBuffer (false); };
    pluginHost->onEdited = [this] { project->liveChanged(); };
    pluginHost->previewSource = [this] (const TrackLive& live)
    {
        return makePreviewSource (project->getSession(), &live, project->selection, project->selectedTrackId, engine.getPosition(), engine.getSampleRate());
    };
    pluginHost->onError = [this] (const juce::String& m) { showError (m); };
    project->newSession (false);   // si parte senza tracce: si creano o si importano

    engine.onSampleRateChanged = [this] (double rate)
    {
        const double old = project->getSampleRate();
        if (std::abs (rate - old) < 0.5) return;
        const double ratio = rate / old;
        project->setSampleRate (rate);
        pluginHost->reprepareAll (project->getSession());
        engine.setPosition ((int64_t) ((double) engine.getPosition() * ratio));
        engine.setLoop (engine.isLooping(), (int64_t) ((double) engine.getLoopStart() * ratio),
                        (int64_t) ((double) engine.getLoopEnd() * ratio));
    };

    timeline = std::make_unique<TimelineView> (*project, engine);
    editBar = std::make_unique<EditBar> (commandManager);
    addAndMakeVisible (*editBar);
    addAndMakeVisible (mixerResizer);
    editBar->onToolSelected = [this] (Tool t) { timeline->setTool (t); };
    editBar->onHeightChanged = [this] (int h) { timeline->setAllTrackHeights (h); };
    editBar->onFitHeights = [this] { timeline->fitTrackHeights(); };
    editBar->onZoomChanged = [this] (double spp) { timeline->setSpp (spp); };
    timeline->onZoomChanged = [this] { editBar->setZoomValue (timeline->getSpp()); };
    editBar->setZoomValue (timeline->getSpp());
    timeline->onToolChanged = [this] (Tool t) { editBar->setTool (t); commandManager.commandStatusChanged(); };
    mixerResizer.onStart = [this] { mixerHeightAtDrag = mixerHeight; };
    mixerResizer.onDrag = [this] (int dy) { mixerUserSized = true; mixerHeight = juce::jlimit (240, 700, mixerHeightAtDrag - dy); layoutAll(); };
    mixer = std::make_unique<MixerView> (*project, *pluginHost, engine.loudness,
                                         [this] (float* dest, int n) { engine.readSpectrumSamples (dest, n); }, [this] { return engine.getSampleRate(); });
    addAndMakeVisible (*timeline);
    addAndMakeVisible (*mixer);
    timeline->onImportRequested = [this] { importDialog(); };
    timeline->onLoopChanged = [this] { syncToggles(); commandManager.commandStatusChanged(); };
    timeline->onVideoDropped = [this] (const juce::File& f) { loadVideo (f); };
    timeline->onAdrFileDropped = [this] (const juce::File& f) { importAdrFile (f); };
    timeline->onStretchRequest = [this] (bool toCue) { timeStretchSelected (toCue); };
    timeline->onClipFxRequest = [this] (int64_t id, int index, bool remove) { clipEffect (id, index, remove); };
    timeline->onMatchRequest = mixer->onMatchRequest = [this] (int trackId) { matchTrackLevel (trackId); };
    timeline->onJoinRequest = [this] { joinSelected(); };
    timeline->setControlMask (settings().getIntValue ("trackControls", TimelineView::CtlAll));
    timeline->onControlsChanged = [this] { settings().setValue ("trackControls", timeline->getControlMask()); settings().saveIfNeeded(); };
    timeline->onProcessRequest = [this] (int op) { processSelected (op); };
    timeline->onSilenceRequest = [this] { silenceDialog(); };
    timeline->onSeparateRequest = [this] { separateStemsDialog(); };
    timeline->onExportClipsRequest = [this] { exportSelectedClips(); };
    timeline->onExportOriginalRequest = [this] { exportOriginalFiles(); };
    timeline->onSplitVoicesRequest = [this] { splitVoicesDialog(); };
    timeline->onCrossfadeRequest = [this] { crossfadeDialog(); };
    timeline->onLevelRequest = [this] (const std::vector<int>& ids) { levelTrackDialog (ids); };
    timeline->onFreezeRequest = [this] (const std::vector<int>& ids) { freezeTracks (ids); };
    timeline->onStretchCommit = [this] (int64_t id, double ratio, int64_t newStart)
    {
        const auto folder = project->mediaFolder ("Elaborati");
        juce::Component::SafePointer<MainComponent> safe (this);
        project->stretchClip (id, ratio, true, folder, [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); }, newStart);
    };
    timeline->onWarpCommit = [this] (int64_t id, std::vector<warp::Anchor> anchors)
    {
        const auto folder = project->mediaFolder ("Elaborati");
        juce::Component::SafePointer<MainComponent> safe (this);
        project->warpClip (id, std::move (anchors), folder, [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); });
    };
    timeline->onOpenEditor = [this] (int64_t id) { openSampleEditor (id); };
    timeline->onExportRequested = [this] { exportDialog(); };
    timeline->onVideoOffsetChanged = [this] { viewer.refreshOffset(); };
    addChildComponent (viewer);
    viewer.onDetachToggle = [this] { setViewerDetached (videoWindow == nullptr); };
    viewer.onFullscreenToggle = [this] { toggleVideoFullscreen(); };
    viewer.onMirrorToggle = [this] { toggleVideoMirror(); };
    viewer.onOffsetChanged = [this] (double s) { project->setVideoOffset (s); timeline->repaint(); };
    viewer.tcFormatter = [this] (double s) { return project->formatTc (s); };
    addAndMakeVisible (inMeter);
    addAndMakeVisible (resMon);

    for (juce::Button* b : std::initializer_list<juce::Button*> { &rewindBtn, &playBtn, &pauseBtn, &stopBtn, &recBtn, &loopBtn, &snapBtn, &followBtn, &monBtn, &preBtn, &zoomOutBtn, &zoomInBtn,
                     &fitBtn, &importBtn, &exportBtn, &addTrackBtn, &videoBtn, &mixerBtn, &exitBtn })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    for (auto* b : { &loopBtn, &snapBtn, &followBtn, &monBtn, &preBtn, &videoBtn, &mixerBtn })
        b->setClickingTogglesState (true);
    exitBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff4a2523));
    exitBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffff8a7d));
    exitBtn.setTooltip (TRANS ("Esci dal programma (chiede se salvare le modifiche)"));
    exitBtn.onClick = [this] { requestQuit(); };
    returnToStart = settings().getBoolValue ("returnToStart", true);
    project->snapZero = settings().getBoolValue ("snapZero", false);
    project->autoFadeMs = settings().getIntValue ("autoFadeMs", 0);
    project->takeFadeInMs = settings().getIntValue ("takeFadeInMs", 0);
    project->takeFadeOutMs = settings().getIntValue ("takeFadeOutMs", 0);
    engine.defaultInput = settings().getIntValue ("defaultInput", 0);
    engine.recBits = juce::jlimit (16, 32, settings().getIntValue ("recBits", 24));
    engine.recRate = settings().getIntValue ("recRate", 48000);
    {
        const auto saved = settings().getValue ("layout", "standard");
        for (int i = 0; i < (int) std::size (kLayouts); ++i) if (saved == kLayouts[i].id) { applyLayout (i, false); break; }
    }
    recBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff5a2420));
    recBtn.setColour (juce::TextButton::buttonOnColourId, accent);
    recBtn.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffff8a7d));
    playBtn.setColour (juce::TextButton::buttonOnColourId, green.darker (0.3f));

    rewindBtn.onClick = [this] { engine.setPosition (0); };
    for (auto* ed : { &tcEdit, &markerEdit })
    {
        ed->setJustification (juce::Justification::centred);
        ed->setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff101418));
        ed->setColour (juce::TextEditor::textColourId, playhead);
        ed->setColour (juce::TextEditor::outlineColourId, border);
        ed->setColour (juce::TextEditor::focusedOutlineColourId, accent);
        ed->setSelectAllWhenFocused (true);
        ed->onEscapeKey = [this] { grabKeyboardFocus(); refreshTransportFields (true); };
        ed->onFocusLost = [this] { refreshTransportFields (true); };
    }
    tcEdit.setFont (mono (15.0f));
    tcEdit.setInputRestrictions (16, "0123456789:;.,");
    tcEdit.onReturnKey = [this] { commitTcEdit(); };
    tcEdit.setTooltip (TRANS ("Scrivi il timecode (hh:mm:ss:ff, oppure solo le cifre) e premi Invio; Esc annulla"));
    markerEdit.setFont (mono (14.0f));
    markerEdit.setInputRestrictions (4, "0123456789");
    markerEdit.onReturnKey = [this] { goToMarkerNumber(); };
    markerEdit.setTooltip (TRANS ("Scrivi il numero del marker (1 = il primo sulla timeline) e premi Invio"));
    // i campi timecode/marker restano attivi solo se ci si clicca dentro: dopo i tasti il focus torna alla finestra, cosi' lo spazio fa play/stop
    prevMarkBtn.onClick = [this] { grabKeyboardFocus(); commandManager.invokeDirectly (cmdPrevMarker, false); refreshTransportFields (true); };
    nextMarkBtn.onClick = [this] { grabKeyboardFocus(); commandManager.invokeDirectly (cmdNextMarker, false); refreshTransportFields (true); };
    // senza questo JUCE, al clic, passa il focus al primo campo della barra (il timecode)
    for (auto* c : { (juce::Component*) &rewindBtn, (juce::Component*) &playBtn, (juce::Component*) &pauseBtn, (juce::Component*) &stopBtn, (juce::Component*) &recBtn,
                     (juce::Component*) &prevMarkBtn, (juce::Component*) &nextMarkBtn, (juce::Component*) &stripPosBtn })
    { c->setWantsKeyboardFocus (false); c->setMouseClickGrabsKeyboardFocus (false); }
    prevMarkBtn.setTooltip (TRANS ("Marker precedente"));
    nextMarkBtn.setTooltip (TRANS ("Marker successivo"));
    prevMarkBtn.setWantsKeyboardFocus (false); nextMarkBtn.setWantsKeyboardFocus (false);
    stripPosBtn.setWantsKeyboardFocus (false);
    stripPosBtn.setTooltip (TRANS ("Posizione della barra: sotto o sopra il mixer, in alto, oppure staccata"));
    stripPosBtn.onClick = [this] { stripMenu(); };
    for (juce::Component* c : std::initializer_list<juce::Component*> { &rewindBtn, &playBtn, &pauseBtn, &stopBtn, &recBtn, &tcEdit, &prevMarkBtn, &markerEdit, &nextMarkBtn, &stripPosBtn })
        strip.addAndMakeVisible (c);
    strip.onPaint = [this] (juce::Graphics& g) { paintStrip (g); };
    strip.onLayout = [this] { layoutStrip(); };
    strip.onMenu = [this] { stripMenu(); };
    addAndMakeVisible (strip);
    {
        const int saved = settings().getIntValue ("transportPos", stripBelowMixer);
        if (saved != stripBelowMixer)   // la finestra flottante si crea quando la principale e' gia' sullo schermo
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), saved] { if (safe != nullptr) safe->setStripPos (saved); });
    }
    ThemeManager::onSelected = [this] { menuItemsChanged(); };   // la spunta del menu Tema segue il tema scelto, da qualunque parte
    if (surface::savedDevice().isNotEmpty()) { ensureSurface(); surface->open (surface::savedDevice()); }   // il controller scelto l'ultima volta si riattiva da solo
    playBtn.onClick = [this] { toggleTransport(); };
    pauseBtn.onClick = [this] { pauseOrResume(); };
    stopBtn.onClick = [this] { stopAll(); };
    recBtn.onClick = [this] { if (engine.isRecording()) finishRecording(); else startRecording(); };
    monBtn.onClick = [this] { applyMonitorArmed (monBtn.getToggleState()); };
    preBtn.setToggleState (project->recPreRoll, juce::dontSendNotification);
    preBtn.onClick = [this] { project->recPreRoll = preBtn.getToggleState(); };
    preBtn.setTooltip (TRANS ("Preroll nella registrazione libera: premendo Rec la testina torna indietro della durata del preroll (Impostazioni sessione) e parte il conto alla rovescia; si registra dal punto della testina"));
    loopBtn.onClick = [this] { toggleLoop(); };
    snapBtn.onClick = [this] { timeline->snapEnabled = snapBtn.getToggleState(); };
    followBtn.onClick = [this] { timeline->followEnabled = followBtn.getToggleState(); };
    zoomOutBtn.onClick = [this] { timeline->zoomBy (1.0 / 1.5); };
    zoomInBtn.onClick = [this] { timeline->zoomBy (1.5); };
    fitBtn.onClick = [this] { timeline->zoomToFit(); };
    importBtn.onClick = [this] { importDialog(); };
    exportBtn.onClick = [this] { exportDialog(); };
    addTrackBtn.onClick = [this] { project->addTrack(); };
    videoBtn.onClick = [this] { viewerVisible = videoBtn.getToggleState(); layoutAll(); };
    mixerBtn.onClick = [this] { mixerVisible = mixerBtn.getToggleState(); mixer->setVisible (mixerVisible); resized(); };

    rewindBtn.setTooltip (TRANS ("Vai all'inizio (Home)"));
    playBtn.setTooltip (TRANS ("Play / Stop (barra spaziatrice)"));
    pauseBtn.setTooltip (TRANS ("Pausa: ferma la riproduzione lasciando la testina dov'e'. Un altro clic (o Maiusc + spazio) riprende da li'"));
    stopBtn.setTooltip (TRANS ("Stop"));
    recBtn.setTooltip (TRANS ("Registra sulle tracce armate (R). Se nessuna e' armata usa la traccia selezionata"));
    loopBtn.setTooltip (TRANS ("Loop (L). Maiusc + trascina sul righello per definire la regione"));
    snapBtn.setTooltip (TRANS ("Aggancio ai bordi dei clip, alla testina e ai fotogrammi (N)"));
    followBtn.setTooltip (TRANS ("La vista segue la testina durante la riproduzione (F)"));
    monBtn.setTooltip (TRANS ("Ascolta in cuffia l'ingresso delle tracce armate (I). Si puo' scegliere per traccia con il tasto I nell'intestazione. Usa le cuffie per evitare il feedback"));
    zoomOutBtn.setTooltip (TRANS ("Zoom indietro (-)"));
    zoomInBtn.setTooltip (TRANS ("Zoom avanti (+)"));
    fitBtn.setTooltip (TRANS ("Adatta il progetto alla finestra (Maiusc + Z)"));
    addTrackBtn.setTooltip (TRANS ("Aggiunge una traccia (Maiusc + Cmd + T)"));
    importBtn.setTooltip (TRANS ("Importa file audio (Cmd + I)"));
    exportBtn.setTooltip (TRANS ("Esporta il mixdown in WAV, AIFF o FLAC (Cmd + E)"));
    videoBtn.setTooltip (TRANS ("Mostra o nasconde il video (Maiusc + V)"));
    mixerBtn.setTooltip (TRANS ("Mostra o nasconde il mixer (Maiusc + M)"));
    inMeter.setTooltip (TRANS ("Livello dell'ingresso audio"));

    snapBtn.setToggleState (true, juce::dontSendNotification);
    followBtn.setToggleState (true, juce::dontSendNotification);
    mixerBtn.setToggleState (true, juce::dontSendNotification);
    videoBtn.setToggleState (true, juce::dontSendNotification);

    commandManager.registerAllCommandsForTarget (this);
    if (auto xml = juce::XmlDocument::parse (settings().getValue ("keymap", "")))   // scorciatoie personalizzate
        commandManager.getKeyMappings()->restoreFromXml (*xml);
    commandManager.setFirstCommandTarget (this);
    setApplicationCommandManagerToWatch (&commandManager);
    addKeyListener (commandManager.getKeyMappings());
    timeline->addKeyListener (commandManager.getKeyMappings());
    setWantsKeyboardFocus (true);

    project->addChangeListener (this);
    setSize (1440, 900);
    startTimerHz (30);
    timeline->zoomToFit();
    updateTitle();
    checkRecovery();
    juce::Component::SafePointer<MainComponent> self (this);
    juce::MessageManager::callAsync ([self] { if (self != nullptr) self->startupChecks(); });
}

MainComponent::~MainComponent()
{
    stopTimer();
    project->removeChangeListener (this);
    engine.onSampleRateChanged = nullptr;
    if (engine.isRecording()) { engine.stop(); engine.stopRecording(); }
    pluginHost->closeAllWindows();
    runningFlag().deleteFile();      // chiusura regolare: niente recupero al prossimo avvio
    autosaveFile().deleteFile();
    autosaveInfo().deleteFile();
    closeVideoMirror();
    if (videoWindow != nullptr) { videoWindow->clearContentComponent(); videoWindow.reset(); }
    scriptWindow.reset();
    sampleWindow.reset();
    poolWindow.reset();
    directorWindow.reset();
    cueWindow.reset();
    mtcWindow.reset();
    mtcSync.reset();
    surfaceWindow.reset();
    surface.reset();
    themeWindow.reset();
    ThemeManager::onSelected = nullptr;
    adrWindow.reset();
    infoWindow.reset();
    notesWindow.reset();

    if (auto xml = engine.deviceManager.createStateXml())
    {
        engine.storePreferredInput (*xml);
        auto f = settingsFile();
        f.getParentDirectory().createDirectory();
        xml->writeTo (f);
    }
    engine.shutdown();
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    // barra degli strumenti
    g.fillAll (bg);
    g.setGradientFill (juce::ColourGradient (panelTop, 0.0f, 0.0f, panel, 0.0f, (float) toolbarH, false));
    g.fillRect (0, 0, getWidth(), toolbarH);
    g.setColour (border);
    g.drawHorizontalLine (toolbarH - 1, 0.0f, (float) getWidth());

    for (auto& c : capsules)
    {
        auto f = c.toFloat();
        drawRecessedPanel (g, f, well.darker (0.3f), well);   // capsule incavate con la cornicetta
    }

    if (resMon.isVisible())   // vano del monitor delle risorse (il componente disegna solo il contenuto)
        drawRecessedPanel (g, resMon.getBounds().toFloat(), well.darker (0.5f), well);

    // display del timecode
    {
        const bool rec = engine.isRecording();
        auto f = timeBox.toFloat();
        drawRecessedPanel (g, f, well.darker (0.5f), well);
        if (rec) { g.setColour (accent); g.drawRect (f, 2.0f); }

        const int64_t pos = engine.getPosition();
        const double rate = project->getSampleRate();
        const auto tc = project->formatTc ((double) pos / rate);
        auto digits = timeBox.withTrimmedTop (14).withTrimmedBottom (13);
        g.setFont (mono (27.0f));
        g.setColour (playhead.withAlpha (0.18f));
        g.drawText (tc, digits.translated (0, 1), juce::Justification::centred);   // alone luminoso
        g.setColour (rec ? juce::Colours::white : playhead);
        g.drawText (tc, digits, juce::Justification::centred);

        drawCaption (g, rec ? TRANS ("REC") : TRANS ("Timecode"), timeBox.withTrimmedLeft (12).withHeight (12).translated (0, 3), juce::Justification::centredLeft, rec ? accent : dim);
        drawCaption (g, juce::String (project->tcFmt().name), timeBox.withTrimmedRight (12).withHeight (12).translated (0, 3), juce::Justification::centredRight);
        g.setColour (dim);
        g.setFont (mono (10.5f));
        g.drawText (juce::String ((double) pos / rate, 3) + " s", timeBox.withTrimmedTop (timeBox.getHeight() - 15).translated (0, -1), juce::Justification::centred);
    }

    // barra di stato
    g.setColour (panel);
    g.fillRect (statusBox);
    g.setColour (border);
    g.drawHorizontalLine (statusBox.getY(), 0.0f, (float) getWidth());
    g.setFont (font (11.0f));
    juce::String info;
    if (auto* dev = engine.deviceManager.getCurrentAudioDevice())
    {
        info << TRANS ("Uscita: ") << dev->getName() << "   " << juce::String (dev->getCurrentSampleRate() / 1000.0, 1) << " kHz   "
             << dev->getCurrentBufferSizeSamples() << " spl";
        if (engine.getNumInputChannels() > 0) info << TRANS ("   Ingressi: ") << engine.getNumInputChannels();
    }
    else
        info << TRANS ("Nessun dispositivo audio");
    if (engine.getPdcLatency() > 0)
        info << TRANS ("   Latenza plug-in ") << juce::String (engine.getPdcLatency() * 1000.0 / project->getSampleRate(), 1) << " ms"
             << (engine.pdcOn.load() ? TRANS (" (compensata)") : TRANS (" (NON compensata)"));
    info << "   CPU " << juce::String ((int) std::round (engine.deviceManager.getCpuUsage() * 100.0)) << "%";
    g.setColour (dim);
    g.drawText (info, statusBox.reduced (10, 0), juce::Justification::centredRight, true);

    juce::String left;
    juce::Colour leftCol = dim;
    if (engine.isRecording())
    {
        left = TRANS ("REGISTRAZIONE IN CORSO");
        leftCol = accent;
        if (engine.getDroppedBlocks() > 0) left << TRANS ("  -  attenzione: blocchi persi");
    }
    else if (project->getBusyCount() > 0) { left = TRANS ("Caricamento..."); leftCol = yellow; }
    else if (project->getSession().video != nullptr) left = TRANS ("Video: ") + project->getSession().video->file.getFileName();
    g.setColour (leftCol);
    g.drawText (left, statusBox.reduced (10, 0), juce::Justification::centredLeft, true);

    // versione e copyright, al centro della barra
    g.setColour (dim.withAlpha (0.8f));
    g.setFont (font (10.5f));
    g.drawText (TRANS ("ADR Dub Studio ") + juce::JUCEApplication::getInstance()->getApplicationVersion() + juce::translate (juce::String (juce::CharPointer_UTF8 ("   \xc2\xb7   \xc2\xa9 2026 Fioravante Capaccio"))),
                statusBox, juce::Justification::centred);
}

void MainComponent::paintOverChildren (juce::Graphics& g)
{
    const float p = project->getTaskProgress();
    if (p < 0.0f) return;
    const auto label = project->getTaskLabel();
    const auto box = juce::Rectangle<int> (0, 0, 460, 92).withCentre (getLocalBounds().getCentre());
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRect (getLocalBounds());
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillRoundedRectangle (box.toFloat().translated (0.0f, 4.0f), 12.0f);
    g.setColour (panelHi);
    g.fillRoundedRectangle (box.toFloat(), 12.0f);
    g.setColour (border);
    g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 12.0f, 1.0f);
    g.setColour (text);
    g.setFont (font (14.0f, true));
    g.drawText (label.isEmpty() ? juce::String (TRANS ("Caricamento in corso...")) : label, box.reduced (22, 12).removeFromTop (24), juce::Justification::centredLeft, true);
    auto bar = box.reduced (22, 0).withTrimmedTop (44).withHeight (14).toFloat();
    g.setColour (well);
    g.fillRoundedRectangle (bar, 7.0f);
    g.setGradientFill (juce::ColourGradient (blue.brighter (0.2f), bar.getX(), 0.0f, green, bar.getRight(), 0.0f, false));
    g.fillRoundedRectangle (bar.withWidth (juce::jmax (14.0f, bar.getWidth() * juce::jlimit (0.0f, 1.0f, p))), 7.0f);
    g.setColour (dim);
    g.setFont (mono (12.0f));
    g.drawText (juce::String ((int) std::round (p * 100.0f)) + " %", box.reduced (22, 8).removeFromBottom (22), juce::Justification::centredRight);
}

void MainComponent::layoutAll()
{
    auto r = getLocalBounds();
    r.removeFromTop (toolbarH);
    statusBox = r.removeFromBottom (24);
    refreshTransportFields (false);
    if (stripPos == stripBelowMixer) strip.setBounds (r.removeFromBottom (stripH));
    else if (stripPos == stripTop) strip.setBounds (r.removeFromTop (stripH));
    mixerResizer.setVisible (mixerVisible);
    if (mixerVisible)
    {
        // finche' l'utente non lo ridimensiona, il mixer e' alto al massimo (700): alla timeline restano almeno 300 px sopra il mixer (barra strumenti e righello compresi)
        if (! mixerUserSized) mixerHeight = juce::jmin (700, juce::jmax (480, r.getHeight() - 7 - 300));   // mai sotto 480: i canali restano completi
        mixer->setBounds (r.removeFromBottom (mixerHeight));
        mixerResizer.setBounds (r.removeFromBottom (7));
    }
    if (stripPos == stripAboveMixer) strip.setBounds (r.removeFromBottom (stripH));

    const bool hasVideo = project->getSession().video != nullptr;
    const bool detached = videoWindow != nullptr;
    const bool showDocked = viewerVisible && hasVideo && ! detached;
    viewer.setVisible (detached ? true : showDocked);
    if (detached) videoWindow->setVisible (viewerVisible && hasVideo);
    if (showDocked) viewer.setBounds (r.removeFromRight (juce::jlimit (360, 620, (int) (r.getWidth() * 0.36))));
    editBar->setBounds (r.removeFromTop (40));
    timeline->setBounds (r);
    if (pendingFit && timeline->getHeight() > 120)   // all'avvio (e con un nuovo video) le tracce si adattano alla finestra: si vedono tutte
    {
        pendingFit = false;
        timeline->fitTrackHeights();
    }
    repaint();
}

void MainComponent::resized()
{
    capsules.clear();
    auto area = getLocalBounds().removeFromTop (toolbarH).reduced (12, 10);

    // ogni gruppo e' una "capsula" con i suoi controlli
    auto group = [&] (int contentW) -> juce::Rectangle<int>
    {
        auto c = area.removeFromLeft (contentW + 16);
        area.removeFromLeft (10);
        capsules.push_back (c);
        return c.reduced (8, 6);
    };
    auto put = [] (juce::Rectangle<int>& r, juce::Component& c, int w, int gap = 6)
    {
        c.setBounds (r.removeFromLeft (w));
        r.removeFromLeft (gap);
    };

    auto g3 = group (56 + 6 + 56 + 6 + 62);
    put (g3, loopBtn, 56); put (g3, snapBtn, 56); put (g3, followBtn, 62, 0);

    auto g4 = group (16 + 8 + 48 + 6 + 48);
    inMeter.setBounds (g4.removeFromLeft (16).reduced (0, 1));
    g4.removeFromLeft (8);
    put (g4, monBtn, 48); put (g4, preBtn, 48, 0);

    auto g5 = group (32 + 6 + 32 + 6 + 62);
    put (g5, zoomOutBtn, 32); put (g5, zoomInBtn, 32); put (g5, fitBtn, 62, 0);

    // a destra, allineati al bordo
    auto groupRight = [&] (int contentW) -> juce::Rectangle<int>
    {
        auto c = area.removeFromRight (contentW + 16);
        area.removeFromRight (10);
        capsules.push_back (c);
        return c.reduced (8, 6);
    };
    auto g7 = groupRight (44);
    put (g7, exitBtn, 44, 0);
    auto g6 = groupRight (84 + 6 + 66 + 6 + 66 + 6 + 54 + 6 + 58);
    put (g6, addTrackBtn, 84); put (g6, importBtn, 66); put (g6, exportBtn, 66); put (g6, videoBtn, 54); put (g6, mixerBtn, 58, 0);

    // timecode al centro della finestra (spostato se lo spazio libero non arriva al centro)
    const int tcW = 220;
    const int tcX = juce::jlimit (area.getX(), juce::jmax (area.getX(), area.getRight() - tcW), getWidth() / 2 - tcW / 2);
    timeBox = juce::Rectangle<int> (tcX, area.getY(), tcW, area.getHeight());
    {
        // monitor delle risorse a destra del timecode, se c'e' spazio prima dei pulsanti di destra
        const int rmW = 236, rmX = timeBox.getRight() + 10;
        const bool fits = rmX + rmW <= area.getRight();
        resMon.setVisible (fits);
        if (fits) resMon.setBounds (rmX, area.getY(), rmW, area.getHeight());
    }

    layoutAll();
    repaint (0, 0, getWidth(), toolbarH);
}

void MainComponent::setViewerDetached (bool detach)
{
    if (detach == (videoWindow != nullptr)) return;

    if (detach)
    {
        removeChildComponent (&viewer);
        videoWindow = std::make_unique<VideoWindow> ([this] { setViewerDetached (false); });
        videoWindow->setContentNonOwned (&viewer, false);
        videoWindow->addKeyListener (commandManager.getKeyMappings());
        videoWindow->setSize (960, 640);
        videoWindow->centreAroundComponent (this, 960, 640);
        viewer.setDetached (true);
        viewer.setVisible (true);
        videoWindow->setVisible (true);
    }
    else
    {
        videoWindow->setFullScreen (false);
        videoWindow->clearContentComponent();
        videoWindow.reset();
        addChildComponent (viewer);
        viewer.setDetached (false);
    }
    layoutAll();
    commandManager.commandStatusChanged();
}

void MainComponent::closeVideoMirror()
{
    if (mirrorWindow != nullptr)
    {
        mirrorWindow->setFullScreen (false);
        mirrorWindow->clearContentComponent();
        mirrorWindow.reset();
    }
    mirrorViewer.reset();
    viewer.setMirrorActive (false);
    commandManager.commandStatusChanged();
}

void MainComponent::toggleVideoMirror()
{
    if (mirrorWindow != nullptr) { closeVideoMirror(); return; }
    if (project->getSession().video == nullptr) return;

    // schermo di destinazione: il primo che non ospita la finestra principale
    const auto& displays = juce::Desktop::getInstance().getDisplays();
    const auto* mine = displays.getDisplayForRect (getTopLevelComponent()->getScreenBounds());
    const juce::Displays::Display* target = nullptr;
    for (const auto& d : displays.displays)
        if (&d != mine) { target = &d; break; }
    if (target == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Video sul secondo schermo"),
                                                TRANS ("Non c'e' un secondo schermo collegato: collega un monitor e riprova."));
        return;
    }

    mirrorViewer = std::make_unique<VideoViewer>();
    mirrorViewer->setClean (true);
    mirrorViewer->setVideo (shownVideo);
    mirrorWindow = std::make_unique<VideoWindow> ([this] { closeVideoMirror(); });
    mirrorWindow->escCloses = true;
    mirrorWindow->setContentNonOwned (mirrorViewer.get(), false);
    mirrorWindow->addKeyListener (commandManager.getKeyMappings());   // i tasti (spazio, ecc.) funzionano anche se il fuoco finisce qui
    mirrorWindow->setBounds (target->userArea.withSizeKeepingCentre (960, 540));
    mirrorWindow->setVisible (true);
    mirrorWindow->setFullScreen (true);
    viewer.setMirrorActive (true);
    adrViewerKey.clear();
    updateAdrViewer();
    commandManager.commandStatusChanged();
    // il fuoco torna alla finestra principale: si continua a lavorare da li'
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::Timer::callAfterDelay (900, [safe] { if (safe != nullptr && safe->mirrorWindow != nullptr) safe->getTopLevelComponent()->toFront (true); });
}

void MainComponent::toggleVideoFullscreen()
{
    if (project->getSession().video == nullptr) return;
    if (videoWindow == nullptr) setViewerDetached (true);
    videoWindow->setFullScreen (! videoWindow->isFullScreen());
}

namespace
{
bool hasExternalPlugin (const Session& s)
{
    auto check = [] (const TrackLive& l)
    {
        if (auto c = l.getChain())
            for (auto& sl : c->slots) if (! sl->bypass.load() && sl->desc.pluginFormatName != BuiltinFx::formatName) return true;
        return false;
    };
    if (check (*s.master) || check (*s.aux[0]) || check (*s.aux[1])) return true;
    for (auto& g : s.group) if (check (*g)) return true;
    for (auto& t : s.tracks) if (check (*t.live)) return true;
    return false;
}
} // namespace

/** Plug-in esterni con un buffer audio piccolo, o riproduzione che salta: propone un buffer piu' grande (una volta per tipo di avviso). */
void MainComponent::adviseBuffer (bool dropouts)
{
    auto* dev = engine.deviceManager.getCurrentAudioDevice();
    if (dev == nullptr || (dropouts ? dropoutAdviceShown : smallBufferAdviceShown)) return;
    const int buf = dev->getCurrentBufferSizeSamples();
    if (! dropouts && (buf >= 256 || ! hasExternalPlugin (project->getSession()))) return;
    if (dropouts && buf >= 2048) return;
    int target = juce::jmax (512, buf * 2);
    for (int b : dev->getAvailableBufferSizes()) if (b >= target) { target = b; break; }
    (dropouts ? dropoutAdviceShown : smallBufferAdviceShown) = true;

    const auto ms = [&] (int n) { return juce::String (n * 1000.0 / juce::jmax (1.0, dev->getCurrentSampleRate()), 1) + " ms"; };
    const juce::String msg = (dropouts ? TRANS ("La riproduzione salta: il computer non fa in tempo a calcolare i plug-in con il buffer audio attuale")
                                       : TRANS ("Hai inserito un plug-in esterno ma il buffer audio e' molto piccolo"))
        + " (" + juce::String (buf) + TRANS (" campioni, ") + ms (buf) + ").\n\n"
        + TRANS ("I plug-in pesanti (per esempio quelli di pulizia della voce) con un buffer piccolo suonano distorti e a scatti. Con ")
        + juce::String (target) + TRANS (" campioni il ritardo diventa ") + ms (target)
        + TRANS (": va bene per ascolto e mix; per registrare con l'attore in cuffia puoi tornare a un valore basso in File > Impostazioni > Audio.");
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle (TRANS ("Buffer audio"))
                                      .withMessage (msg).withButton (TRANS ("Usa ") + juce::String (target) + TRANS (" campioni")).withButton (TRANS ("Lascia cosi'"))
                                      .withAssociatedComponent (this),
                                  [safe, target] (int r)
    {
        if (safe == nullptr || r != 1) return;
        auto setup = safe->engine.deviceManager.getAudioDeviceSetup();
        setup.bufferSize = target;
        const auto err = safe->engine.deviceManager.setAudioDeviceSetup (setup, true);
        if (err.isNotEmpty()) safe->showError (err);
    });
}

/** Ogni ~1 s durante il play: buchi segnalati dalla scheda (xrun) o processore al limite con plug-in esterni. */
void MainComponent::watchDropouts()
{
    if (++dropoutTick < 30) return;
    dropoutTick = 0;
    auto* dev = engine.deviceManager.getCurrentAudioDevice();
    if (dev == nullptr) return;
    const int xr = dev->getXRunCount();
    const bool newXruns = xr > 0 && lastXruns >= 0 && xr - lastXruns >= 3;
    lastXruns = xr;
    const bool busy = engine.deviceManager.getCpuUsage() > 0.95;
    overloadSeconds = engine.isPlaying() && (newXruns || busy) && hasExternalPlugin (project->getSession()) ? overloadSeconds + 1 : 0;
    if (overloadSeconds >= 2) adviseBuffer (true);
}

void MainComponent::timerCallback()
{
    if (++licenseTick >= 60)   // ogni 2 s ripresenta il blocco se la finestra e' stata chiusa; ogni 30 s rilegge lo stato (la prova puo' scadere a programma aperto)
    {
        static int slow = 0;
        licenseTick = 0;
        if (++slow % 15 == 0 && license::eulaAccepted()) licenseStatus = license::current();   // la prova parte dopo le condizioni d'uso
        if (! license::allowed (licenseStatus) && ! nagDone && licenseWin == nullptr && eulaWin == nullptr) showLicenseDialog (true);
    }
    engine.cue.custom = project->directorMix;
    watchDropouts();
    const int64_t pos = engine.getPosition();
    if (pos != lastShownPos)
    {
        lastShownPos = pos;
        repaint (timeBox);
        refreshTransportFields (false);
    }
    const bool playing = engine.isPlaying();
    // mentre scorre il tempo la barra spazio deve fermare: i campi di testo della barra non devono tenere il focus
    if ((playing || engine.isRecording()) && (tcEdit.hasKeyboardFocus (false) || markerEdit.hasKeyboardFocus (false))) grabKeyboardFocus();

    const double videoT = (double) (pos - (playing ? engine.getPdcLatency() : 0)) / project->getSampleRate();
    viewer.sync (videoT, playing);   // il video segue cio' che si sente
    if (mirrorViewer != nullptr) mirrorViewer->sync (videoT, playing);
    if (playing || wasPlayingForAdr) updateAdrViewer();   // il testo del dialogo segue la testina (e da fermo torna al cue selezionato)
    wasPlayingForAdr = playing;
    inMeter.setLevels (engine.inPeakL.exchange (0.0f), engine.inPeakR.exchange (0.0f));

    // un ingresso audio che non risponde (di un'altra scheda o un driver virtuale) ferma il tempo del motore: la testina resta ferma mentre il play e' acceso
    if (playing && ! engine.isRecording() && engine.getNumInputChannels() > 0)
    {
        if (pos == stallPos) { if (++stallTicks == 45) onInputStalled(); }
        else { stallPos = pos; stallTicks = 0; }
    }
    else stallTicks = 0;

    if (engine.isRecording() && ! playing) { finishRecording(); return; }
    if (adrRecCue != 0 && engine.isRecording() && pos >= adrRecStop) { finishRecording(); return; }
    if (engine.getAuditionClip() != 0 && (! playing || pos >= auditionStop)) endAudition();
    if (recBtn.getToggleState() != engine.isRecording())
    {
        recBtn.setClickingTogglesState (false);
        recBtn.setToggleState (engine.isRecording(), juce::dontSendNotification);
        repaint (0, 0, getWidth(), toolbarH);
        repaint (statusBox);
    }
    if (playing || engine.isRecording()) paused = false;
    if (playBtn.getToggleState() != playing)
    {
        playBtn.setClickingTogglesState (false);
        playBtn.setToggleState (playing, juce::dontSendNotification);
    }
    if (pauseBtn.getToggleState() != paused)
    {
        pauseBtn.setClickingTogglesState (false);
        pauseBtn.setToggleState (paused, juce::dontSendNotification);
    }
    {
        const float tp = project->getTaskProgress();
        const int pct = tp < 0.0f ? -1 : (int) std::round (tp * 100.0f);
        if (pct != lastTaskPct) { lastTaskPct = pct; repaint(); }
    }
    if (++secondTick >= 30)
    {
        secondTick = 0;
        if (++secondsSinceAutosave >= 120) { secondsSinceAutosave = 0; autosaveTick(); }
    }
    if (++infoTick >= 15)
    {
        infoTick = 0;
        repaint (statusBox);
    }
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (shownVideo != project->getSession().video)
    {
        shownVideo = project->getSession().video;
        viewer.setVideo (shownVideo);
        if (mirrorViewer != nullptr) mirrorViewer->setVideo (shownVideo);
        if (shownVideo == nullptr) closeVideoMirror();
        if (shownVideo == nullptr && videoWindow != nullptr) setViewerDetached (false);
        pendingFit = true;
        layoutAll();
    }
    viewer.refreshOffset();
    updateAdrViewer();
    pluginHost->pruneWindows (project->getSession());
    editBar->setHeightValue (timeline->getTrackHeight());
    updateTitle();
    commandManager.commandStatusChanged();
    repaint (statusBox);
}

void MainComponent::updateTitle()
{
    if (onTitleChanged)
    {
        auto name = project->getFile() == juce::File() ? juce::String (TRANS ("Senza titolo")) : project->getFile().getFileNameWithoutExtension();
        onTitleChanged (name + (project->isDirty() ? " *" : "") + TRANS (" - ADR Dub Studio"));
    }
}

void MainComponent::syncToggles()
{
    loopBtn.setToggleState (engine.isLooping(), juce::dontSendNotification);
    preBtn.setToggleState (project->recPreRoll, juce::dontSendNotification);
}

void MainComponent::showError (const juce::String& msg)
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TRANS ("ADR Dub Studio"), msg);
}

//==============================================================================
void MainComponent::toggleTransport()
{
    if (engine.isRecording()) { finishRecording(); return; }
    if (engine.isPlaying()) { stopPlayback(); return; }
    if (! requireLicense()) return;
    playStartPos = engine.getPosition();   // da qui si ripartira' dopo lo stop
    startedFromPlay = true;
    mixer->resetPeaks();
    engine.play();
}

void MainComponent::onInputStalled()
{
    const auto name = engine.dropInput();
    if (name.isEmpty()) return;
    showError (TRANS ("L'ingresso audio \"") + name + TRANS ("\" non risponde e ferma la riproduzione: l'ho disattivato. Si riapre da solo quando registri; se serve un altro ingresso sceglilo in File > Impostazioni audio."));
}

void MainComponent::stopPlayback()
{
    const bool wasPlaying = engine.isPlaying();
    engine.stop();
    if (returnToStart && wasPlaying && startedFromPlay && engine.getAuditionClip() == 0) engine.setPosition (playStartPos);
    startedFromPlay = false;
}

void MainComponent::stopAll()
{
    paused = false;
    if (engine.isRecording()) finishRecording(); else stopPlayback();
}

// Pausa: come Stop ma la testina resta dov'e' e non torna al punto di partenza; con il programma in pausa riparte da li'
void MainComponent::pauseOrResume()
{
    if (engine.isRecording()) return;
    if (engine.isPlaying())
    {
        engine.stop();
        startedFromPlay = false;   // niente ritorno all'inizio
        paused = true;
    }
    else if (paused)
    {
        paused = false;
        toggleTransport();
    }
}

void MainComponent::armSelectedTrack()
{
    if (auto* t = project->findTrack (project->selectedTrackId))
    {
        t->live->armed = ! t->live->armed.load();
        if (t->live->armed.load()) engine.ensureInput();   // il vu-meter della traccia funziona anche prima di registrare
        project->liveChanged();
    }
}

// l'ascolto di tutte le tracce armate: il pulsante MON e' l'interruttore (anche senza tracce armate), si spegne con un altro clic
void MainComponent::applyMonitorArmed (bool on)
{
    for (auto& t : project->getSession().tracks) if (t.live->armed.load()) t.live->monitor = on;
    if (on) engine.ensureInput();
    project->liveChanged();
}

void MainComponent::startRecording()
{
    if (engine.isRecording()) return;
    if (! requireLicense()) return;

    bool any = false;
    for (auto& t : project->getSession().tracks) any |= t.live->armed.load();
    if (! any) armSelectedTrack();   // nessuna traccia armata: usa quella selezionata

    if (! engine.ensureInput())
    {
        showError (TRANS ("Non riesco ad aprire un ingresso audio.\n\nControlla che il microfono sia consentito in Impostazioni di Sistema > Privacy e sicurezza > Microfono, "
                   "e scegli l'ingresso in File > Impostazioni audio."));
        return;
    }

    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    const auto session = project->getFile() == juce::File() ? juce::String (TRANS ("Sessione")) : project->getFile().getFileNameWithoutExtension();
    std::vector<TakeSpec> specs;
    for (auto& t : project->getSession().tracks)
        if (t.live->armed.load())
            specs.push_back ({ t.id,
                               recordingsFolder (*project).getChildFile (juce::File::createLegalFileName (session + "_" + t.name + "_" + stamp) + ".wav"),
                               t.live->inputMode.load() });

    // preroll anche nella registrazione libera: si riparte prima della testina e si scrive solo da dove era la testina
    const double rate = project->getSampleRate();
    const int64_t here = engine.getPosition();
    const int64_t start = juce::jmax<int64_t> (0, here - (int64_t) (project->adrPreRoll * rate));
    const bool pre = project->recPreRoll && start < here;
    if (pre)
    {
        const auto beeps = adrBeepPositions (here, start, project->adrBeeps, rate);
        if (project->getSession().video != nullptr && ! viewerVisible)   // il conto alla rovescia sta sul video
        {
            viewerVisible = true;
            videoBtn.setToggleState (true, juce::dontSendNotification);
            layoutAll();
        }
        engine.setPosition (start);
        const auto err = engine.startRecording (specs);
        if (err.isNotEmpty()) { engine.setPosition (here); showError (err); return; }
        engine.setPunch (here, std::numeric_limits<int64_t>::max());
        engine.setBeeps (beeps);
        viewer.setCountIn ((double) here / rate, project->adrBeeps > 0 ? project->adrBeeps : 3);
        if (mirrorViewer != nullptr) mirrorViewer->setCountIn ((double) here / rate, project->adrBeeps > 0 ? project->adrBeeps : 3);
        engine.play();
        repaint();
        return;
    }
    const auto err = engine.startRecording (specs);
    if (err.isNotEmpty()) { showError (err); return; }
    engine.play();
    repaint();
}

/** Converte un WAV registrato alla frequenza voluta (a fine registrazione, fuori dal thread audio). Sostituisce il file; false se non riesce (resta l'originale). */
bool convertRecordingRate (const juce::File& f, double dstRate, int bits)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> rd (wav.createReaderFor (f.createInputStream().release(), true));
    if (rd == nullptr || dstRate <= 0.0 || std::abs (rd->sampleRate - dstRate) < 0.5) return rd != nullptr;
    const int nch = (int) juce::jmin (2u, rd->numChannels);
    const double ratio = rd->sampleRate / dstRate;
    const int64_t inTotal = rd->lengthInSamples, outTotal = (int64_t) std::llround ((double) inTotal / ratio);
    const auto tmp = f.getSiblingFile (f.getFileNameWithoutExtension() + "_conv.wav");
    tmp.deleteFile();
    std::unique_ptr<juce::FileOutputStream> os (tmp.createOutputStream());
    if (os == nullptr) return false;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), dstRate, (unsigned) nch, bits, {}, 0));
    if (w == nullptr) { tmp.deleteFile(); return false; }
    os.release();

    juce::WindowedSincInterpolator interp[2];
    const int numOut = 2048;
    const size_t needIn = (size_t) std::ceil ((double) numOut * ratio) + 8;
    int64_t dropOut = (int64_t) std::llround (interp[0].getBaseLatency() / ratio), readPos = 0, written = 0;
    std::vector<float> pending[2];
    juce::AudioBuffer<float> in (2, 4096), out (2, numOut);
    while (written < outTotal)
    {
        while (pending[0].size() < needIn)
        {
            const int cnt = (int) juce::jmax<int64_t> (0, juce::jmin<int64_t> (4096, inTotal - readPos));
            in.clear();
            if (cnt > 0) rd->read (&in, 0, cnt, readPos, true, nch > 1);
            readPos += cnt;
            for (int c = 0; c < nch; ++c)
                pending[c].insert (pending[c].end(), in.getReadPointer (c), in.getReadPointer (c) + (cnt > 0 ? cnt : 4096));   // oltre la fine: silenzio
        }
        int used = 0;
        for (int c = 0; c < nch; ++c) used = interp[c].process (ratio, pending[c].data(), out.getWritePointer (c), numOut);
        for (int c = 0; c < nch; ++c) pending[c].erase (pending[c].begin(), pending[c].begin() + juce::jmin ((size_t) used, pending[c].size()));
        const int from = (int) juce::jmin<int64_t> (dropOut, numOut);
        dropOut -= from;
        const int cnt = (int) juce::jmin<int64_t> (numOut - from, outTotal - written);
        if (cnt > 0) { w->writeFromAudioSampleBuffer (out, from, cnt); written += cnt; }
    }
    w.reset();
    rd.reset();
    f.deleteFile();
    return tmp.moveFileTo (f);
}

void MainComponent::finishRecording()
{
    engine.stop();
    engine.setExcludeTakes (false);
    engine.clearPunch();
    engine.clearBeeps();
    viewer.setCountIn (-1.0, 3);
    if (mirrorViewer != nullptr) mirrorViewer->setCountIn (-1.0, 3);
    const int drops = engine.getDroppedBlocks();
    const auto results = engine.stopRecording();
    const int cueId = adrRecCue;
    adrRecCue = 0;
    updateAdrViewer();
    repaint();
    if (results.empty()) return;

    if (const int target = engine.recRate.load(); target > 0)   // frequenza di registrazione scelta nelle Impostazioni
        for (auto& r : results)
            if (! convertRecordingRate (r.file, (double) target, engine.recBits.load()))
                showError (TRANS ("Non sono riuscito a convertire la registrazione alla frequenza scelta: resta alla frequenza della scheda audio."));

    juce::String takeName;
    if (const auto* cue = project->findCue (cueId))
        takeName = dub::expandNaming (project->adrNaming, *cue, project->getFile() == juce::File() ? juce::String (TRANS ("Sessione")) : project->getFile().getFileNameWithoutExtension());
    std::vector<Project::RecItem> items;
    for (auto& r : results) items.push_back ({ r.trackId, r.file, r.startPos, r.latency, cueId, takeName });

    juce::Component::SafePointer<MainComponent> safe (this);
    project->addRecordings (items, [safe, drops] (juce::StringArray errs)
    {
        if (safe == nullptr) return;
        if (drops > 0) errs.add (TRANS ("Durante la registrazione sono stati persi alcuni blocchi audio: il disco o il computer non reggevano il ritmo."));
        if (errs.size() > 0) safe->showError (errs.joinIntoString ("\n"));
    });
}

void MainComponent::toggleLoop()
{
    if (engine.isLooping())
        engine.setLoop (false, engine.getLoopStart(), engine.getLoopEnd());
    else
    {
        if (engine.getLoopEnd() <= engine.getLoopStart())
            setLoopFromSelection();
        else
            engine.setLoop (true, engine.getLoopStart(), engine.getLoopEnd());
    }
    syncToggles();
    timeline->repaint();
}

void MainComponent::setLoopFromSelection()
{
    int64_t a = std::numeric_limits<int64_t>::max(), b = 0;
    for (auto& t : project->getSession().tracks)
        for (auto& c : t.clips)
            if (project->selection.count (c.id) > 0) { a = juce::jmin (a, c.start); b = juce::jmax (b, c.end()); }
    if (b <= a) { a = 0; b = project->contentEnd(); }
    if (b > a) engine.setLoop (true, a, b);
    syncToggles();
    timeline->repaint();
}

void MainComponent::confirmDiscard (std::function<void()> proceed)
{
    if (! project->isDirty() || project->isEmpty()) { proceed(); return; }
    auto opts = juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon, TRANS ("Modifiche non salvate"),
                                                                 TRANS ("Vuoi salvare le modifiche alla sessione?"), TRANS ("Salva"), TRANS ("Non salvare"), TRANS ("Annulla"));
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::NativeMessageBox::showAsync (opts, [safe, proceed] (int r)
    {
        if (safe == nullptr) return;
        // NativeMessageBox restituisce l'indice del pulsante (da 0): 0 = Salva, 1 = Non salvare, 2 = Annulla
        if (r == 0)
        {
            if (safe->project->getFile() != juce::File())
            {
                const auto sf = safe->project->getFile();
                safe->project->saveToFolder (sf.getParentDirectory(), [safe, proceed] (juce::String err) { if (safe == nullptr) return; if (err.isEmpty()) proceed(); else safe->showError (err); }, sf.getFileNameWithoutExtension());
            }
            else
            {
                safe->chooser = std::make_unique<juce::FileChooser> (TRANS ("Salva sessione"), juce::File(), "*.adb");
                safe->chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                                | juce::FileBrowserComponent::warnAboutOverwriting,
                                            [safe, proceed] (const juce::FileChooser& fc)
                {
                    auto f = fc.getResult();
                    if (safe == nullptr || f == juce::File()) return;
                    const auto name = f.getFileNameWithoutExtension();
                    const auto folder = f.getParentDirectory().getFileName() == name ? f.getParentDirectory() : f.getParentDirectory().getChildFile (name);
                    safe->project->saveToFolder (folder, [safe, proceed] (juce::String err) { if (safe == nullptr) return; if (err.isEmpty()) proceed(); else safe->showError (err); }, name);
                });
            }
        }
        else if (r == 1) proceed();
    });
}

void MainComponent::autosaveTick()
{
    if (! project->isDirty() || project->getBusyCount() > 0 || engine.isRecording()) return;
    juce::String err;
    if (project->saveCopy (autosaveFile(), err))
        autosaveInfo().replaceWithText (project->getFile() == juce::File() ? juce::String() : project->getFile().getFullPathName());
}

void MainComponent::checkRecovery()
{
    const bool crashed = runningFlag().existsAsFile() && autosaveFile().existsAsFile();
    appDataFolder().createDirectory();
    runningFlag().replaceWithText (juce::Time::getCurrentTime().toString (true, true));
    if (! crashed) return;

    const auto when = autosaveFile().getLastModificationTime().toString (true, true);
    auto opts = juce::MessageBoxOptions::makeOptionsYesNo (juce::MessageBoxIconType::QuestionIcon, TRANS ("Recupero della sessione"),
                                                          TRANS ("ADR Dub Studio non e' stato chiuso correttamente.\n\nVuoi ripristinare la copia di sicurezza del ") + when + "?",
                                                          TRANS ("Ripristina"), TRANS ("Ignora"));
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::NativeMessageBox::showAsync (opts, [safe] (int r)
    {
        if (safe == nullptr || r != 0) return;   // 0 = Ripristina
        const auto original = autosaveInfo().loadFileAsString().trim();
        safe->project->loadSession (autosaveFile(), [safe, original] (juce::String errs)
        {
            if (safe == nullptr) return;
            safe->project->setFile (original.isNotEmpty() ? juce::File (original) : juce::File());
            safe->project->markDirty();
            safe->timeline->zoomToFit();
            safe->mixerUserSized = false; safe->layoutAll();   // con un progetto caricato il mixer torna alla massima altezza
            if (safe->project->hasOfflineMedia())
            {
                auto opts = juce::MessageBoxOptions::makeOptionsYesNo (juce::MessageBoxIconType::WarningIcon, TRANS ("Media mancanti"),
                    errs + TRANS ("\n\nI clip restano nella sessione come OFFLINE (senza audio) e non vanno persi se salvi. Vuoi cercare i file in una cartella?"), TRANS ("Cerca..."), TRANS ("Piu' tardi"));
                juce::NativeMessageBox::showAsync (opts, [safe] (int r) { if (r == 0 && safe != nullptr) safe->relinkMedia(); });
            }
            else if (errs.isNotEmpty()) safe->showError (errs);
        });
    });
}

void MainComponent::addRecent (const juce::File& f)
{
    auto& st = settings();
    juce::StringArray list = juce::StringArray::fromLines (st.getValue ("recent", ""));
    list.removeString (f.getFullPathName());
    list.insert (0, f.getFullPathName());
    while (list.size() > 10) list.remove (list.size() - 1);
    st.setValue ("recent", list.joinIntoString ("\n"));
    st.saveIfNeeded();
}

void MainComponent::openFile (const juce::File& f)
{
    if (! f.existsAsFile())
    {
        showError (TRANS ("Il file non esiste piu': ") + f.getFullPathName());
        return;
    }
    juce::Component::SafePointer<MainComponent> safe (this);
    confirmDiscard ([safe, f]
    {
        if (safe == nullptr) return;
        safe->engine.stop();
        safe->engine.setPosition (0);
        safe->project->loadSession (f, [safe, f] (juce::String errs)
        {
            if (safe == nullptr) return;
            safe->addRecent (f);
            safe->timeline->zoomToFit();
            safe->mixerUserSized = false; safe->layoutAll();
            if (errs.isNotEmpty()) safe->showError (errs);
        });
    });
}

void MainComponent::showSessionSettings()
{
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* dlg = new SessionSettingsDialog (*project, [safe] (const SessionSettingsDialog::Values& v)
    {
        if (safe == nullptr) return;
        auto& p = *safe->project;
        p.tcFormat = v.tcFormat;
        p.tcStartSec = v.tcStart;
        p.rulerTimecode = v.rulerTc;
        p.adrPreRoll = v.preRoll;
        p.adrPostRoll = v.postRoll;
        p.adrBeeps = v.beeps;
        p.adrStreamer = v.streamer;
        p.adrOverlay = v.overlay;
        p.adrDialogueSize = v.dialogueSize;
        p.adrNaming = v.naming;
        safe->adrViewerKey.clear();
        p.markDirty();
        safe->repaint();
        safe->timeline->repaint();
    });
    dlg->setSize (520, 640);
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (dlg);
    lo.dialogTitle = TRANS ("Impostazioni sessione: timecode e ADR");
    lo.dialogBackgroundColour = panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    lo.launchAsync();
}

void MainComponent::showShortcuts()
{
    juce::String t;
    t << TRANS ("SCORCIATOIE DA TASTIERA\n\n");
    juce::StringArray cats = commandManager.getCommandCategories();
    for (auto& cat : cats)
    {
        t << cat.toUpperCase() << "\n";
        for (auto id : commandManager.getCommandsInCategory (cat))
        {
            if (auto* info = commandManager.getCommandForID (id))
            {
                juce::String keys;
                for (auto& kp : commandManager.getKeyMappings()->getKeyPressesAssignedToCommand (id))
                    keys << (keys.isEmpty() ? "" : "  /  ") << kp.getTextDescriptionWithIcons();
                t << "  " << info->shortName.paddedRight (' ', 52) << keys << "\n";
            }
        }
        t << "\n";
    }
    t << TRANS ("MOUSE\n"
         "  Trascina il bordo inferiore di una traccia      altezza traccia (Maiusc: tutte)\n"
         "  Doppio clic sul nome della traccia              rinomina\n"
         "  Clic sul righello                               sposta la testina\n"
         "  Maiusc + trascina sul righello                  regione di loop\n"
         "  Doppio clic sul righello                        elimina la regione di loop\n"
         "  Cmd + rotella / pinch                           zoom orizzontale\n"
         "  Alt + rotella                                   altezza delle tracce\n"
         "  Clic destro su clip, traccia, marker            menu contestuale\n");

    auto* ed = new theme::TextBox();
    ed->setMultiLine (true);
    ed->setReadOnly (true);
    ed->setFont (mono (12.0f));
    ed->setColour (juce::TextEditor::backgroundColourId, bg);
    ed->setText (t, false);
    ed->setCaretPosition (0);
    ed->setSize (700, 640);

    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (ed);
    lo.dialogTitle = TRANS ("Guida rapida e scorciatoie");
    lo.dialogBackgroundColour = bg;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = true;
    lo.launchAsync();
}

/** Copia i file audio e video usati dalla sessione in una cartella accanto al file di sessione. */
class CollectJob : public juce::ThreadWithProgressWindow
{
public:
    struct Item { std::shared_ptr<Asset> asset; std::shared_ptr<VideoAsset> video; juce::File source, dest; };

    CollectJob (std::vector<Item> i, std::function<void (std::vector<Item>, juce::String)> d)
        : juce::ThreadWithProgressWindow (TRANS ("Raccolta dei media..."), true, true), items (std::move (i)), done (std::move (d)) {}

    void run() override
    {
        for (size_t k = 0; k < items.size() && ! threadShouldExit(); ++k)
        {
            setProgress ((double) k / (double) items.size());
            setStatusMessage (items[k].source.getFileName());
            if (! items[k].source.copyFileTo (items[k].dest)) { error = TRANS ("Impossibile copiare ") + items[k].source.getFileName(); return; }
        }
        ok = ! threadShouldExit();
    }
    void threadComplete (bool) override { if (done) done (ok ? items : std::vector<Item>(), ok ? juce::String() : error); }

private:
    std::vector<Item> items;
    std::function<void (std::vector<Item>, juce::String)> done;
    bool ok = false;
    juce::String error;
};

void MainComponent::collectMedia()
{
    if (project->getFile() == juce::File())
    {
        showError (TRANS ("Salva prima la sessione: i media vengono raccolti in una cartella accanto al file di sessione."));
        return;
    }
    const auto folder = project->getFile().getParentDirectory().getChildFile (project->getFile().getFileNameWithoutExtension() + "_media");
    folder.createDirectory();

    std::vector<CollectJob::Item> items;
    std::set<juce::String> seenPaths, usedNames;
    auto plan = [&] (const juce::File& src, std::shared_ptr<Asset> a, std::shared_ptr<VideoAsset> v)
    {
        if (src.isAChildOf (folder) || ! seenPaths.insert (src.getFullPathName()).second) return;
        auto name = src.getFileName();
        for (int n = 2; usedNames.count (name) > 0 || folder.getChildFile (name).existsAsFile(); ++n)
            name = src.getFileNameWithoutExtension() + "_" + juce::String (n) + src.getFileExtension();
        usedNames.insert (name);
        items.push_back ({ std::move (a), std::move (v), src, folder.getChildFile (name) });
    };
    std::map<const Asset*, juce::File> done;
    for (auto& t : project->getSession().tracks)
        for (auto& c : t.clips)
            if (c.asset != nullptr && done.emplace (c.asset.get(), c.asset->file).second) plan (c.asset->file, c.asset, nullptr);
    if (auto v = project->getSession().video) plan (v->file, nullptr, v);

    if (items.empty()) { showError (TRANS ("Tutti i media si trovano gia' nella cartella del progetto.")); return; }

    // i clip che condividono un file ne condividono anche l'oggetto Asset: basta ricollegare quello
    juce::Component::SafePointer<MainComponent> safe (this);
    auto job = std::make_shared<std::unique_ptr<CollectJob>>();
    *job = std::make_unique<CollectJob> (std::move (items), [safe, job] (std::vector<CollectJob::Item> copied, juce::String err)
    {
        juce::MessageManager::callAsync ([safe, job, copied, err]
        {
            if (safe != nullptr)
            {
                if (err.isNotEmpty()) safe->showError (err);
                else
                {
                    for (auto& it : copied)
                    {
                        if (it.asset != nullptr) it.asset->file = it.dest;
                        if (it.video != nullptr) it.video->file = it.dest;
                    }
                    safe->project->markDirty();
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Media raccolti"),
                                                            juce::String ((int) copied.size()) + TRANS (" file copiati nella cartella del progetto.\nSalva la sessione per mantenere i nuovi collegamenti."));
                }
            }
            job->reset();
        });
    });
    (*job)->launchThread();
}

void MainComponent::requestQuit()
{
    confirmDiscard ([] { juce::JUCEApplication::quit(); });
}

void MainComponent::importDialog()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Importa audio"), juce::File(), formats.getWildcardForAllFormats());
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [safe] (const juce::FileChooser& fc)
    {
        auto results = fc.getResults();
        if (safe == nullptr || results.isEmpty()) return;
        const bool wasEmpty = safe->project->contentEnd() == 0;
        safe->project->importFiles (results, safe->project->selectedTrackId, safe->engine.getPosition(),
                                    [safe, wasEmpty] (juce::StringArray errs)
        {
            if (safe == nullptr) return;
            if (wasEmpty) safe->timeline->zoomToFit();
            if (errs.size() > 0) safe->showError (errs.joinIntoString ("\n"));
        });
    });
}

void MainComponent::importFromCommandLine (const juce::StringArray& paths)
{
    juce::Array<juce::File> files;
    for (auto& p : paths)
    {
        juce::File f (p.unquoted());   // Finder passa i percorsi con spazi tra virgolette
        if (f.existsAsFile())
        {
            if (isSessionFile (f))
            {
                juce::Component::SafePointer<MainComponent> safe (this);
                confirmDiscard ([safe, f]
                {
                    if (safe == nullptr) return;
                    safe->engine.stop();
                    safe->engine.setPosition (0);
                    safe->project->loadSession (f, [safe, f] (juce::String errs)
                    {
                        if (safe == nullptr) return;
                        safe->addRecent (f);
                        safe->timeline->zoomToFit();
                        safe->mixerUserSized = false; safe->layoutAll();
                        if (errs.isNotEmpty()) safe->showError (errs);
                    });
                });
                return;
            }
            if (video::isVideoFile (f)) { loadVideo (f); continue; }
            if (adr::isCueFile (f)) { importAdrFile (f); continue; }
            files.add (f);
        }
    }
    if (! files.isEmpty())
    {
        juce::Component::SafePointer<MainComponent> safe (this);
        project->importFiles (files, project->selectedTrackId, 0, [safe] (juce::StringArray)
        {
            if (safe != nullptr) safe->timeline->zoomToFit();
        });
    }
}

void MainComponent::loadVideo (const juce::File& f)
{
    // macOS puo' consegnare lo stesso file due volte (argomento + evento "apri file")
    if (loadingVideo == f) return;
    if (auto v = project->getSession().video; v != nullptr && v->file == f) return;
    loadingVideo = f;

    juce::Component::SafePointer<MainComponent> safe (this);
    const int formatBefore = project->tcFormat;
    project->setVideo (f, [safe, formatBefore] (juce::String msg)
    {
        if (safe == nullptr) return;
        safe->loadingVideo = juce::File();
        if (msg.isNotEmpty()) safe->showError (msg);
        else if (auto v = safe->project->getSession().video; v != nullptr && safe->project->tcFormat != formatBefore)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Frequenza di fotogrammi"),
                                                    TRANS ("Il video e' a ") + juce::String (v->fps, 3) + TRANS (" fps: ho impostato il timecode della sessione su ")
                                                        + juce::String (safe->project->tcFmt().name) + TRANS (". Si cambia in ADR > Impostazioni sessione."));
        safe->timeline->zoomToFit();
    });
}

void MainComponent::importVideoDialog()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Importa video"), juce::File(), "*.mov;*.mp4;*.m4v");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe != nullptr && f.existsAsFile()) safe->loadVideo (f);
    });
}

void MainComponent::exportVideoDialog()
{
    if (! requireLicense()) return;
    auto video = project->getSession().video;
    if (video == nullptr) { showError (TRANS ("Importa prima un video.")); return; }
    if (videoJob != nullptr || exportJob != nullptr) return;

    // con un intervallo scelto sul righello si chiede se esportare solo quello
    const bool hasSel = project->exportOut > project->exportIn && project->exportIn >= 0;
    juce::Component::SafePointer<MainComponent> safe (this);
    auto chooseFile = [safe, video] (bool useRange, bool burnIn)
    {
        if (safe == nullptr) return;
        const auto def = video->file.getParentDirectory().getChildFile (video->file.getFileNameWithoutExtension() + (burnIn ? "_revisione" : (useRange ? "_intervallo" : "_mix"))).withFileExtension ("mov");
        safe->chooser = std::make_unique<juce::FileChooser> (TRANS ("Esporta video con mix"), def, "*.mov");
        safe->chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                        | juce::FileBrowserComponent::warnAboutOverwriting,
                                    [safe, video, useRange, burnIn] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        f = f.withFileExtension ("mov");
        if (f == video->file) { safe->showError (TRANS ("Scegli un nome diverso da quello del video originale.")); return; }

        const int64_t from = useRange ? safe->project->exportIn : 0, to = useRange ? safe->project->exportOut : -1;
        std::shared_ptr<video::BurnIn> burn;
        if (burnIn)
        {
            burn = std::make_shared<video::BurnIn>();
            const double rate = safe->project->getSampleRate();
            burn->timecodeAt = [fmt = safe->project->tcFmt(), start = safe->project->tcStartSec] (double t) { return secondsToTimecode (t + start, fmt); };
            for (auto& c : safe->project->getSession().cues)
                burn->lines.push_back ({ (double) c.inPos / rate - 1.0, (double) c.outPos / rate, c.character, c.dialogue, c.number });   // la battuta appare 1 s prima dell'ingresso
        }
        safe->videoJob = std::make_unique<VideoExportJob> (safe->project->getSession().cloneDetached(), safe->project->getSampleRate(),
                                                           video->file, video->offsetSec, f, from, to, burn, [safe] (bool ok, juce::String msg)
        {
            juce::MessageManager::callAsync ([safe, ok, msg]
            {
                if (safe == nullptr) return;
                safe->videoJob.reset();
                juce::AlertWindow::showMessageBoxAsync (ok ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                        TRANS ("Esportazione video"), msg);
            });
        });
        safe->videoJob->launchThread();
    });
    };

    // con il burn-in (timecode, personaggio e battuta incisi sul video) il video viene ricodificato: si chiede prima
    auto choose = [safe, chooseFile] (bool useRange)
    {
        if (safe == nullptr) return;
        if (! video::burnInSupported()) { chooseFile (useRange, false); return; }
        auto opts = juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon, TRANS ("Esporta video con mix"),
            TRANS ("Vuoi incidere sul video il timecode, il personaggio e la battuta di ogni cue (per la revisione)?\n\nCon il burn-in il video viene ricodificato in H.264: ci vuole piu' tempo."),
            TRANS ("Con burn-in"), TRANS ("Solo il mix"), TRANS ("Annulla"));
        juce::NativeMessageBox::showAsync (opts, [chooseFile, useRange] (int r)
        {
            if (r == 0) chooseFile (useRange, true); else if (r == 1) chooseFile (useRange, false);
        });
    };

    if (! hasSel) { choose (false); return; }
    const double rate = project->getSampleRate();
    auto opts = juce::MessageBoxOptions::makeOptionsYesNoCancel (juce::MessageBoxIconType::QuestionIcon, TRANS ("Esporta video con mix"),
        TRANS ("E' stato scelto un intervallo sul righello (") + project->formatTc ((double) project->exportIn / rate) + " - " + project->formatTc ((double) project->exportOut / rate)
            + TRANS (").\n\nVuoi esportare solo quello?"), TRANS ("Solo l'intervallo"), TRANS ("Tutto il video"), TRANS ("Annulla"));
    juce::NativeMessageBox::showAsync (opts, [choose] (int r)
    {
        // NativeMessageBox restituisce l'indice del pulsante (da 0): 0 = intervallo, 1 = tutto, 2 = annulla
        if (r == 0) choose (true); else if (r == 1) choose (false);
    });
}

void MainComponent::exportDialog()
{
    if (! requireLicense()) return;
    if (project->contentEnd() <= 0) { showError (TRANS ("La sessione e' vuota: importa prima dell'audio.")); return; }
    if (exportJob != nullptr || videoJob != nullptr) return;

    const bool hasLoop = engine.getLoopEnd() > engine.getLoopStart();
    juce::Component::SafePointer<MainComponent> safe (this);
    const bool hasSel = project->exportOut > project->exportIn && project->exportIn >= 0;
    const double rate = project->getSampleRate();
    const auto selLabel = hasSel ? project->formatTc ((double) project->exportIn / rate) + " - " + project->formatTc ((double) project->exportOut / rate) : juce::String();
    auto* dlg = new ExportDialog (hasLoop, engine.getLoopStart(), engine.getLoopEnd(), hasSel, project->exportIn, project->exportOut, selLabel,
                                  [safe] (const ExportOptions& o) { if (safe != nullptr) safe->runExport (o); });
    dlg->setSize (520, 646);

    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (dlg);
    lo.dialogTitle = TRANS ("Esporta audio");
    lo.dialogBackgroundColour = panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    lo.launchAsync();
}

void MainComponent::batchExportDialog()
{
    if (! requireLicense()) return;
    if (project->contentEnd() <= 0) { showError (TRANS ("La sessione e' vuota: importa prima dell'audio.")); return; }
    if (exportJob != nullptr || videoJob != nullptr) return;
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* dlg = new BatchExportDialog ([safe] (const std::vector<int>& chosen)
    {
        if (safe == nullptr) return;
        safe->chooser = std::make_unique<juce::FileChooser> (TRANS ("Cartella per l'esportazione in batch"), juce::File::getSpecialLocation (juce::File::userDesktopDirectory), "");
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe, chosen] (const juce::FileChooser& fc)
        {
            const auto dir = fc.getResult();
            if (safe == nullptr || ! dir.isDirectory()) return;
            const auto base = safe->project->getFile() == juce::File() ? juce::String ("Mixdown") : safe->project->getFile().getFileNameWithoutExtension();
            std::vector<BatchExportJob::Item> items;
            for (int i : chosen)
            {
                auto o = batchPresetOptions (i);
                const auto label = juce::File::createLegalFileName (o.presetName.upToFirstOccurrenceOf (" (", false, false).trim());
                BatchExportJob::Item it;
                it.options = o;
                it.target = (o.stems || o.delivery) ? dir.getChildFile (label) : dir.getChildFile (base + "_" + label + "." + o.format);
                items.push_back (it);
            }
            safe->batchJob = std::make_unique<BatchExportJob> (safe->project->getSession().cloneDetached(), safe->project->getSampleRate(), std::move (items), base,
                                                               [safe] (juce::StringArray files, juce::StringArray errors)
            {
                juce::MessageManager::callAsync ([safe, files, errors]
                {
                    if (safe == nullptr) return;
                    safe->batchJob.reset();
                    juce::String msg = juce::String (files.size()) + TRANS (" file creati.");
                    for (auto& e : errors) msg << "\n" << e;
                    juce::AlertWindow::showMessageBoxAsync (errors.isEmpty() ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, TRANS ("Esportazione in batch"), msg);
                });
            });
            safe->batchJob->launchThread();
        });
    });
    dlg->setSize (520, 70 + 26 * numBatchPresets() + 60);
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (dlg);
    lo.dialogTitle = TRANS ("Esporta in batch");
    lo.dialogBackgroundColour = panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    lo.launchAsync();
}

void MainComponent::runExport (const ExportOptions& o)
{
    const auto base = project->getFile() == juce::File() ? juce::String ("Mixdown") : project->getFile().getFileNameWithoutExtension();
    juce::Component::SafePointer<MainComponent> safe (this);

    auto start = [safe, o, base] (const juce::File& target)
    {
        if (safe == nullptr) return;
        safe->exportJob = std::make_unique<ExportJob> (safe->project->getSession().cloneDetached(), safe->project->getSampleRate(), o, target, base,
                                                       [safe, delivery = o.delivery] (ExportResult r)
        {
            juce::MessageManager::callAsync ([safe, r, delivery]
            {
                if (safe == nullptr) return;
                safe->exportJob.reset();
                if (r.ok && delivery) safe->deliveredThisSession = true;
                if (! r.ok)
                {
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TRANS ("Esportazione"), r.message);
                    return;
                }
                auto opts = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::InfoIcon, TRANS ("Esportazione completata"), r.message,
                                                                         TRANS ("Mostra nel Finder"), TRANS ("Chiudi"));
                juce::NativeMessageBox::showAsync (opts, [r] (int res)
                {
                    if (res == 0 && r.files.size() > 0) juce::File (r.files[0]).revealToUser();   // 0 = primo pulsante
                });
            });
        });
        safe->exportJob->launchThread();
    };

    if (o.stems || o.delivery)
    {
        chooser = std::make_unique<juce::FileChooser> (o.delivery ? TRANS ("Cartella per la consegna") : TRANS ("Cartella per gli stem"), juce::File::getSpecialLocation (juce::File::userDesktopDirectory), "");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [start, base, o] (const juce::FileChooser& fc)
        {
            auto dir = fc.getResult();
            if (dir != juce::File()) start (dir.getChildFile (base + (o.delivery ? "_consegna" : "_stems")));
        });
        return;
    }

    auto def = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (base).withFileExtension (o.format);
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Esporta audio"), def, "*." + o.format);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [start, o] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        start (f.withFileExtension (o.format));
    });
}

/** Esporta come file audio i clip selezionati (una take, o piu' clip mescolati), come suonano: guadagno, inviluppo, dissolvenze, EQ e plug-in della traccia. */
void MainComponent::exportSelectedClips()
{
    if (! requireLicense()) return;
    if (exportJob != nullptr || videoJob != nullptr) return;
    if (project->selection.empty()) { showError (TRANS ("Seleziona almeno un clip.")); return; }

    Session snap;
    ExportOptions o;
    juce::String name;
    if (! prepareClipExport (*project, snap, o, name)) { showError (TRANS ("I clip selezionati non hanno audio da esportare.")); return; }
    const auto base = juce::File::createLegalFileName (name);
    const auto def = juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (base).withFileExtension ("wav");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Esporta audio"), def, "*.wav;*.aif;*.aiff;*.flac;*.mp3");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, snap = std::make_shared<Session> (std::move (snap)), o, base] (const juce::FileChooser& fc) mutable
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        const auto ext = f.getFileExtension().toLowerCase().trimCharactersAtStart (".");
        o.format = ext == "aif" || ext == "aiff" ? "aiff" : ext == "flac" ? "flac" : ext == "mp3" ? "mp3" : "wav";
        o.bitDepth = 24;
        const auto target = f.withFileExtension (o.format);
        safe->exportJob = std::make_unique<ExportJob> (*snap, safe->project->getSampleRate(), o, target, base, [safe] (ExportResult r)
        {
            juce::MessageManager::callAsync ([safe, r]
            {
                if (safe == nullptr) return;
                safe->exportJob.reset();
                if (! r.ok) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, TRANS ("Esportazione"), r.message); return; }
                auto opts = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::InfoIcon, TRANS ("Esportazione completata"), r.message, TRANS ("Mostra nel Finder"), TRANS ("Chiudi"));
                juce::NativeMessageBox::showAsync (opts, [r] (int res) { if (res == 0 && r.files.size() > 0) juce::File (r.files[0]).revealToUser(); });
            });
        });
        safe->exportJob->launchThread();
    });
}

/** Copia i file audio originali dei clip selezionati, uguali a come sono stati registrati o importati (nessuna elaborazione, nessun taglio). */
void MainComponent::exportOriginalFiles()
{
    if (! requireLicense()) return;
    const auto files = originalFilesOfSelection (*project);
    if (files.empty()) { showError (TRANS ("I clip selezionati non hanno un file originale da esportare.")); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    const auto desktop = juce::File::getSpecialLocation (juce::File::userDesktopDirectory);
    auto report = [safe] (int copied, juce::String err, juce::File first)
    {
        if (safe == nullptr) return;
        if (err.isNotEmpty()) { safe->showError (err); return; }
        auto opts = juce::MessageBoxOptions::makeOptionsOkCancel (juce::MessageBoxIconType::InfoIcon, TRANS ("Esportazione completata"),
                                                                 juce::String (copied) + TRANS (" file originali copiati."), TRANS ("Mostra nel Finder"), TRANS ("Chiudi"));
        juce::NativeMessageBox::showAsync (opts, [first] (int res) { if (res == 0) first.revealToUser(); });
    };

    if (files.size() == 1)
    {
        const auto src = files[0].first;
        chooser = std::make_unique<juce::FileChooser> (TRANS ("Esporta file originale"), desktop.getChildFile (files[0].second), "*" + src.getFileExtension());
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [src, report] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            if (f.getFileExtension().isEmpty()) f = f.withFileExtension (src.getFileExtension());
            report (1, src.copyFileTo (f) ? juce::String() : TRANS ("Impossibile copiare ") + src.getFileName(), f);
        });
        return;
    }
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Cartella per i file originali"), desktop, "");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [files, report] (const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (! dir.isDirectory()) return;
        int n = 0;
        juce::String err;
        juce::File first;
        for (auto& [src, name] : files)
        {
            const auto dest = dir.getNonexistentChildFile (juce::File (name).getFileNameWithoutExtension(), juce::File (name).getFileExtension(), false);
            if (src.copyFileTo (dest)) { ++n; if (first == juce::File()) first = dest; }
            else err += (err.isEmpty() ? "" : "\n") + TRANS ("Impossibile copiare ") + src.getFileName();
        }
        report (n, err, first);
    });
}

void MainComponent::saveAs()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Salva sessione"), project->getFile(), "*.adb");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        // tutto in una cartella: sessione (con i cue), video, take ed elaborazioni; si puo' spostare o copiare intera
        const auto name = f.getFileNameWithoutExtension();
        const auto folder = f.getParentDirectory().getFileName() == name ? f.getParentDirectory() : f.getParentDirectory().getChildFile (name);
        safe->project->saveToFolder (folder, [safe, folder, name] (juce::String err)
        {
            if (safe == nullptr) return;
            if (err.isNotEmpty()) safe->showError (err);
            else
            {
                safe->addRecent (folder.getChildFile (name + ".adb"));
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Sessione salvata"), TRANS ("Tutto salvato nella cartella:\n") + folder.getFullPathName());
            }
        }, name);
    });
}

void MainComponent::saveCurrent()
{
    if (project->getFile() == juce::File()) { saveAs(); return; }
    // ogni salvataggio porta nella cartella della sessione anche i file arrivati da fuori (registrazioni fatte prima di salvare, importazioni)
    const auto f = project->getFile();
    juce::Component::SafePointer<MainComponent> safe (this);
    project->saveToFolder (f.getParentDirectory(), [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); }, f.getFileNameWithoutExtension());
}

void MainComponent::openDialog()
{
    juce::Component::SafePointer<MainComponent> safe (this);
    confirmDiscard ([safe]
    {
        if (safe == nullptr) return;
        safe->chooser = std::make_unique<juce::FileChooser> (TRANS ("Apri sessione"), juce::File(), "*.adb;*.arostudio");
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                    [safe] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (safe == nullptr || ! f.existsAsFile()) return;
            safe->engine.stop();
            safe->engine.setPosition (0);
            safe->project->loadSession (f, [safe, f] (juce::String errs)
            {
                if (safe != nullptr) safe->addRecent (f);
                if (safe != nullptr) { safe->timeline->zoomToFit(); safe->mixerUserSized = false; safe->layoutAll(); }
                if (safe != nullptr && errs.isNotEmpty()) safe->showError (errs);
            });
        });
    });
}

void MainComponent::importProjectDialog()
{
    juce::Component::SafePointer<MainComponent> safe (this);
    confirmDiscard ([safe]
    {
        if (safe == nullptr) return;
        safe->chooser = std::make_unique<juce::FileChooser> (TRANS ("Importa un progetto di Reaper (.rpp), Audition (.sesx) o AAF (Logic)"), juce::File(), "*.rpp;*.sesx;*.aaf");
        safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                    [safe] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (safe == nullptr || ! f.existsAsFile()) return;
            const auto dir = f.getParentDirectory();
            const auto name = f.getFileNameWithoutExtension();
            const auto r = foreign::read (f, dir.getChildFile (name + " - audio"));
            if (r.error.isNotEmpty()) { safe->showError (r.error); return; }
            const auto out = dir.getNonexistentChildFile (name, ".adb");
            if (! out.replaceWithText (juce::JSON::toString (r.session))) { safe->showError (TRANS ("Non riesco a scrivere in ") + dir.getFullPathName()); return; }

            juce::String summary = TRANS ("Tracce") + ": " + juce::String (r.tracks) + "\n" + TRANS ("Spezzoni") + ": " + juce::String (r.clips)
                                 + "\n" + TRANS ("Cue ADR") + ": " + juce::String (r.cues) + "\n" + TRANS ("Marker") + ": " + juce::String (r.markers)
                                 + "\n\n" + TRANS ("Sessione creata: ") + out.getFileName();
            if (! r.skipped.isEmpty()) summary << "\n\n" << TRANS ("Non importati: ") << r.skipped.joinIntoString (", ");

            safe->engine.stop();
            safe->engine.setPosition (0);
            safe->project->loadSession (out, [safe, out, summary] (juce::String errs)
            {
                if (safe == nullptr) return;
                safe->addRecent (out);
                safe->timeline->zoomToFit();
                safe->mixerUserSized = false; safe->layoutAll();
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Progetto importato"),
                                                        errs.isEmpty() ? summary : summary + "\n\n" + errs.substring (0, 1200));
            });
        });
    });
}

void MainComponent::audioSettings()
{
    auto* sel = new juce::AudioDeviceSelectorComponent (engine.deviceManager, 0, 8, 0, 2, false, false, true, false);
    sel->setSize (520, 440);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (sel);
    o.dialogTitle = TRANS ("Impostazioni audio");
    o.componentToCentreAround = this;
    o.dialogBackgroundColour = panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

//==============================================================================
void MainComponent::getAllCommands (juce::Array<juce::CommandID>& c)
{
    c.addArray ({ cmdNew, cmdOpen, cmdSave, cmdSaveAs, cmdImport, cmdExport, cmdAudioSettings, cmdSettings,
                  cmdUndo, cmdRedo, cmdSelectAll, cmdDelete, cmdDuplicate, cmdSplit,
                  cmdAddTrack, cmdRemoveTrack, cmdRenameTrack,
                  cmdPlay, cmdPause, cmdHome, cmdEnd, cmdLoop, cmdLoopFromSel, cmdNudgeL, cmdNudgeR, cmdNudgeLBig, cmdNudgeRBig,
                  cmdSnap, cmdFollow, cmdZoomIn, cmdZoomOut, cmdZoomFit, cmdMixer, cmdTaller, cmdShorter,
                  cmdRecord, cmdArm, cmdMonitor, cmdImportVideo, cmdRemoveVideo, cmdExportVideo, cmdShowVideo,
                  cmdDetachVideo, cmdFitTracks, cmdVideoOffsetMinus, cmdVideoOffsetPlus,
                  cmdToolSelect, cmdToolRazor, cmdToolSlip, cmdToolHand, cmdToolZoom,
                  cmdRippleDelete, cmdTrimStart, cmdTrimEnd, cmdTrackUp, cmdTrackDown, cmdDuplicateTrack,
                  cmdAddPlugin, cmdAddMasterPlugin, cmdPdc,
                  cmdAddMarker, cmdPrevMarker, cmdNextMarker, cmdExportMarkers, cmdToolAuto, cmdClearAutomation,
                  cmdShortcuts, cmdCollectMedia, cmdClearRecent, cmdSessionSettings, cmdRulerTc,
                  cmdAdrWindow, cmdAdrImport, cmdAdrAddCue, cmdAdrRecord, cmdAdrNextCue, cmdAdrPrevCue, cmdAdrExportCsv, cmdAdrExportPT, cmdAdrExportBwf, cmdTimeStretch, cmdToolStretch, cmdReturnToStart, cmdQuit, cmdAdrCueSheet, cmdAlignToGuide, cmdAutoDuck, cmdDetectCuts, cmdScriptReader, cmdCueMix, cmdRelink, cmdSaveVersion, cmdVersions, cmdCheckSession, cmdWorkflow, cmdReConform, cmdMtc, cmdSurface, cmdKeyEditor, cmdAdrImportTakes, cmdJoin,
                  cmdToolRange, cmdToolMute, cmdToolErase, cmdToolComp, cmdRangeSplit, cmdRangeDelete, cmdRangeRemove, cmdRangeTrim, cmdRangeLoop, cmdEditMode,
                  cmdStripSilence, cmdProcInvert, cmdProcReverse, cmdProcDc, cmdProcLufs, cmdInfoLine, cmdSnapZero, cmdAutoFade, cmdCrossfade, cmdBatchExport, cmdExportPackage, cmdExportTrackArchive, cmdImportTrackArchive, cmdNotes, cmdCycleMarker,
                  cmdToolWarp, cmdToolScrub, cmdWarpApply, cmdWarpCancel, cmdSyncSet, cmdSyncClear, cmdSyncToCue, cmdAlignPhrases, cmdToolEnvelope, cmdClearEnvelope, cmdSampleEditor, cmdSliceHits, cmdInsertTime, cmdRemoveTime, cmdPool, cmdLogicalEditor, cmdBatchRename, cmdRefAB, cmdRefTrack, cmdDirectorMix, cmdManual, cmdManualOther, cmdLicense, cmdEula, cmdThirdParty, cmdSeparateStems, cmdLevelTrack, cmdSplitVoices, cmdAraEdit,
                  cmdClipNudgeL, cmdClipNudgeR, cmdClipNudgeLBig, cmdClipNudgeRBig, cmdMirrorVideo, cmdImportProject });
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& i)
{
    using juce::KeyPress;
    using juce::ModifierKeys;
    const auto cmd = ModifierKeys::commandModifier, shift = ModifierKeys::shiftModifier;
    const bool hasSel = ! project->selection.empty();

    switch (id)
    {
        case cmdNew:           i.setInfo (TRANS ("Nuova sessione"), "", TRANS ("File"), 0); i.addDefaultKeypress ('n', cmd); break;
        case cmdOpen:          i.setInfo (TRANS ("Apri..."), "", TRANS ("File"), 0); i.addDefaultKeypress ('o', cmd); break;
        case cmdSave:          i.setInfo (TRANS ("Salva"), "", TRANS ("File"), 0); i.addDefaultKeypress ('s', cmd); break;
        case cmdSaveAs:        i.setInfo (TRANS ("Salva con nome..."), "", TRANS ("File"), 0); i.addDefaultKeypress ('s', cmd | shift); break;
        case cmdImport:        i.setInfo (TRANS ("Importa audio..."), "", TRANS ("File"), 0); i.addDefaultKeypress ('i', cmd); break;
        case cmdExport:        i.setInfo (TRANS ("Esporta audio..."), "", TRANS ("File"), 0); i.addDefaultKeypress ('e', cmd); break;
        case cmdAudioSettings: i.setInfo (TRANS ("Impostazioni audio..."), "", TRANS ("File"), 0); break;
        case cmdSettings:      i.setInfo (TRANS ("Impostazioni..."), "", TRANS ("File"), 0); i.addDefaultKeypress (',', cmd); break;

        case cmdUndo:          i.setInfo (TRANS ("Annulla (Undo)"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('z', cmd); i.setActive (project->canUndo()); break;
        case cmdRedo:          i.setInfo (TRANS ("Ripeti"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('z', cmd | shift); i.setActive (project->canRedo()); break;
        case cmdSelectAll:     i.setInfo (TRANS ("Seleziona tutto"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('a', cmd); break;
        case cmdDuplicate:     i.setInfo (TRANS ("Duplica"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('d', cmd); i.setActive (hasSel); break;
        case cmdDelete:        i.setInfo (TRANS ("Elimina"), "", TRANS ("Modifica"), 0);
                               i.addDefaultKeypress (KeyPress::deleteKey, 0); i.addDefaultKeypress (KeyPress::backspaceKey, 0);
                               i.setActive (hasSel); break;
        case cmdSplit:         i.setInfo (TRANS ("Dividi alla testina"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('s', 0); break;
        case cmdJoin:          i.setInfo (TRANS ("Unisci i clip selezionati (JOIN)"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('j', cmd); i.setActive (project->joinableGroups (project->selection) > 0); break;

        case cmdAddTrack:      i.setInfo (TRANS ("Nuova traccia"), "", TRANS ("Traccia"), 0); i.addDefaultKeypress ('t', cmd | shift); break;
        case cmdRemoveTrack:   i.setInfo (TRANS ("Elimina traccia selezionata"), "", TRANS ("Traccia"), 0); break;
        case cmdRenameTrack:   i.setInfo (TRANS ("Rinomina traccia selezionata..."), "", TRANS ("Traccia"), 0); break;

        case cmdPlay:          i.setInfo (engine.isPlaying() ? TRANS ("Stop") : TRANS ("Play"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::spaceKey, 0); break;
        case cmdPause:         i.setInfo (paused ? TRANS ("Riprendi") : TRANS ("Pausa"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::spaceKey, shift); i.setTicked (paused); break;
        case cmdHome:          i.setInfo (TRANS ("Vai all'inizio"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::homeKey, 0); break;
        case cmdEnd:           i.setInfo (TRANS ("Vai alla fine"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::endKey, 0); break;
        case cmdLoop:          i.setInfo (TRANS ("Loop"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress ('l', 0); i.setTicked (engine.isLooping()); break;
        case cmdLoopFromSel:   i.setInfo (TRANS ("Loop dalla selezione"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress ('l', shift); break;
        case cmdNudgeL:        i.setInfo (TRANS ("Indietro di un fotogramma"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::leftKey, 0); break;
        case cmdNudgeR:        i.setInfo (TRANS ("Avanti di un fotogramma"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::rightKey, 0); break;
        case cmdNudgeLBig:     i.setInfo (TRANS ("Indietro di un secondo"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::leftKey, shift); break;
        case cmdNudgeRBig:     i.setInfo (TRANS ("Avanti di un secondo"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress (KeyPress::rightKey, shift); break;

        case cmdSnap:          i.setInfo (TRANS ("Aggancio (snap)"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('n', 0); i.setTicked (timeline->snapEnabled); break;
        case cmdFollow:        i.setInfo (TRANS ("Segui la testina"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('f', 0); i.setTicked (timeline->followEnabled); break;
        case cmdZoomIn:        i.setInfo (TRANS ("Zoom avanti"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('=', 0); i.addDefaultKeypress ('+', 0); break;
        case cmdZoomOut:       i.setInfo (TRANS ("Zoom indietro"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('-', 0); break;
        case cmdZoomFit:       i.setInfo (TRANS ("Adatta allo schermo"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('z', shift); break;
        case cmdMixer:         i.setInfo (TRANS ("Mostra mixer"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('m', shift); i.setTicked (mixerVisible); break;
        case cmdRecord:        i.setInfo (engine.isRecording() ? TRANS ("Ferma registrazione") : TRANS ("Registra"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress ('r', 0); i.setTicked (engine.isRecording()); break;
        case cmdArm:           i.setInfo (TRANS ("Arma/disarma traccia selezionata"), "", TRANS ("Traccia"), 0); i.addDefaultKeypress ('a', 0); break;
        case cmdMonitor:       i.setInfo (TRANS ("Ascolta in cuffia l'ingresso delle tracce armate"), "", TRANS ("Trasporto"), 0); i.addDefaultKeypress ('i', 0); i.setTicked (monBtn.getToggleState()); break;
        case cmdImportVideo:   i.setInfo (TRANS ("Importa video..."), "", TRANS ("File"), 0); i.addDefaultKeypress ('i', cmd | shift); break;
        case cmdImportProject: i.setInfo (TRANS ("Importa progetto (Reaper, Audition, Logic)..."), "", TRANS ("File"), 0); break;
        case cmdRemoveVideo:   i.setInfo (TRANS ("Rimuovi video"), "", TRANS ("File"), 0); i.setActive (project->getSession().video != nullptr); break;
        case cmdExportVideo:   i.setInfo (TRANS ("Esporta video con mix..."), "", TRANS ("File"), 0); i.addDefaultKeypress ('e', cmd | shift); i.setActive (project->getSession().video != nullptr); break;
        case cmdShowVideo:     i.setInfo (TRANS ("Mostra video"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('v', shift); i.setTicked (viewerVisible); i.setActive (project->getSession().video != nullptr); break;
        case cmdToolSelect:    i.setInfo (TRANS ("Selezione"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('v', 0); i.setTicked (timeline->getTool() == Tool::Select); break;
        case cmdToolRazor:     i.setInfo (TRANS ("Lama"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('b', 0); i.setTicked (timeline->getTool() == Tool::Razor); break;
        case cmdToolStretch:   i.setInfo (TRANS ("Stretch"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('e', 0); i.setTicked (timeline->getTool() == Tool::Stretch); break;
        case cmdToolSlip:      i.setInfo (TRANS ("Slip"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('y', 0); i.setTicked (timeline->getTool() == Tool::Slip); break;
        case cmdExportPackage: i.setInfo (TRANS ("Esporta il pacchetto della sessione (Clip Package)..."), "", TRANS ("File"), 0); break;
        case cmdExportTrackArchive: i.setInfo (TRANS ("Esporta le tracce selezionate come archivio (Track Archive)..."), "", TRANS ("Traccia"), 0); break;
        case cmdImportTrackArchive: i.setInfo (TRANS ("Importa un archivio di tracce..."), "", TRANS ("Traccia"), 0); break;
        case cmdNotes:         i.setInfo (TRANS ("Note di sessione (Notepad)"), "", TRANS ("Vista"), 0); i.setTicked (notesWindow != nullptr); break;
        case cmdCycleMarker:   i.setInfo (TRANS ("Marker di ciclo dalla regione di loop"), "", TRANS ("Marker"), 0); i.setActive (engine.getLoopEnd() > engine.getLoopStart()); break;
        case cmdBatchExport:   i.setInfo (TRANS ("Esporta in batch (piu' formati insieme)..."), "", TRANS ("File"), 0); break;
        case cmdInfoLine:      i.setInfo (TRANS ("Info clip (Info Line)"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('i', cmd | juce::ModifierKeys::altModifier); i.setTicked (infoWindow != nullptr); break;
        case cmdSnapZero:      i.setInfo (TRANS ("Tagli sul passaggio per lo zero (Snap to Zero Crossing)"), "", TRANS ("Modifica"), 0); i.setTicked (project->snapZero); break;
        case cmdAutoFade:      i.setInfo (TRANS ("Dissolvenze automatiche: ") + (project->autoFadeMs == 0 ? TRANS ("spente") : juce::String (project->autoFadeMs) + " ms") + TRANS (" (clic per cambiare)"), "", TRANS ("Modifica"), 0); break;
        case cmdCrossfade:     i.setInfo (TRANS ("Crossfade tra due clip selezionati..."), "", TRANS ("Modifica"), 0); i.setActive (project->selection.size() >= 2); break;
        case cmdStripSilence:  i.setInfo (TRANS ("Rileva / elimina i silenzi dei clip selezionati..."), "", TRANS ("Modifica"), 0); i.setActive (hasSel); break;
        case cmdProcInvert:    i.setInfo (TRANS ("Elabora: inverti la fase dei clip selezionati"), "", TRANS ("Modifica"), 0); i.setActive (hasSel); break;
        case cmdProcReverse:   i.setInfo (TRANS ("Elabora: reverse dei clip selezionati"), "", TRANS ("Modifica"), 0); i.setActive (hasSel); break;
        case cmdProcDc:        i.setInfo (TRANS ("Elabora: rimuovi il DC offset dei clip selezionati"), "", TRANS ("Modifica"), 0); i.setActive (hasSel); break;
        case cmdProcLufs:      i.setInfo (TRANS ("Elabora: normalizza al loudness i clip selezionati..."), "", TRANS ("Modifica"), 0); i.setActive (hasSel); break;
        case cmdToolRange:     i.setInfo (TRANS ("Range"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('x', 0); i.setTicked (timeline->getTool() == Tool::Range); break;
        case cmdToolMute:      i.setInfo (TRANS ("Mute"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('k', 0); i.setTicked (timeline->getTool() == Tool::Mute); break;
        case cmdToolErase:     i.setInfo (TRANS ("Gomma"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('g', 0); i.setTicked (timeline->getTool() == Tool::Erase); break;
        case cmdToolComp:      i.setInfo (TRANS ("Comp"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('c', 0); i.setTicked (timeline->getTool() == Tool::Comp); break;
        case cmdRangeSplit:    i.setInfo (TRANS ("Range: dividi ai bordi"), "", TRANS ("Modifica"), 0); i.setActive (project->range.valid()); break;
        case cmdRangeDelete:   i.setInfo (TRANS ("Range: elimina (lascia il vuoto)"), "", TRANS ("Modifica"), 0); i.setActive (project->range.valid()); break;
        case cmdRangeRemove:   i.setInfo (TRANS ("Range: rimuovi (chiude il vuoto)"), "", TRANS ("Modifica"), 0); i.setActive (project->range.valid()); break;
        case cmdRangeTrim:     i.setInfo (TRANS ("Range: tieni solo il range"), "", TRANS ("Modifica"), 0); i.setActive (project->range.valid()); break;
        case cmdRangeLoop:     i.setInfo (TRANS ("Range: loop sul range"), "", TRANS ("Modifica"), 0); i.setActive (project->range.valid()); break;
        case cmdEditMode:      i.setInfo (TRANS ("Modalita' di modifica: cambia (Normale, Ripple, Shuffle)"), "", TRANS ("Modifica"), 0); break;
        case cmdToolHand:      i.setInfo (TRANS ("Mano"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('h', 0); i.setTicked (timeline->getTool() == Tool::Hand); break;
        case cmdToolZoom:      i.setInfo (TRANS ("Zoom"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('z', 0); i.setTicked (timeline->getTool() == Tool::Zoom); break;
        case cmdTimeStretch:   i.setInfo (TRANS ("Time-stretch dei clip selezionati..."), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('t', cmd | juce::ModifierKeys::altModifier); i.setActive (hasSel); break;
        case cmdAdrWindow:     i.setInfo (TRANS ("Finestra ADR"), "", TRANS ("ADR"), 0); i.addDefaultKeypress ('a', cmd | shift); i.setTicked (adrWindow != nullptr); break;
        case cmdAdrImport:     i.setInfo (TRANS ("Importa cue da Pro Tools / EDL / tabella..."), "", TRANS ("ADR"), 0); break;
        case cmdAdrImportTakes: i.setInfo (TRANS ("Importa take registrate da una cartella..."), "", TRANS ("ADR"), 0); break;
        case cmdAdrAddCue:     i.setInfo (TRANS ("Nuovo cue dalla regione di loop o dalla testina"), "", TRANS ("ADR"), 0); break;
        case cmdAdrRecord:     i.setInfo (adrRecCue != 0 ? TRANS ("Ferma la registrazione del cue") : TRANS ("Registra il cue selezionato"), "", TRANS ("ADR"), 0);
                               i.addDefaultKeypress ('r', cmd | shift); i.setActive (adrRecCue != 0 || project->findCue (project->selectedCueId) != nullptr); break;
        case cmdAdrNextCue:    i.setInfo (TRANS ("Cue successivo"), "", TRANS ("ADR"), 0); i.addDefaultKeypress (juce::KeyPress::rightKey, cmd | shift); i.setActive (! project->getSession().cues.empty()); break;
        case cmdAdrPrevCue:    i.setInfo (TRANS ("Cue precedente"), "", TRANS ("ADR"), 0); i.addDefaultKeypress (juce::KeyPress::leftKey, cmd | shift); i.setActive (! project->getSession().cues.empty()); break;
        case cmdAdrExportCsv:  i.setInfo (TRANS ("Esporta cue sheet (CSV)..."), "", TRANS ("ADR"), 0); i.setActive (! project->getSession().cues.empty()); break;
        case cmdAdrExportPT:   i.setInfo (TRANS ("Esporta cue come marker Pro Tools (testo)..."), "", TRANS ("ADR"), 0); i.setActive (! project->getSession().cues.empty()); break;
        case cmdAdrExportBwf:  i.setInfo (TRANS ("Esporta take attivi (BWF con timecode)..."), "", TRANS ("ADR"), 0); i.setActive (! project->getSession().cues.empty()); break;
        case cmdMtc:           i.setInfo (TRANS ("Sincronia esterna (MTC)..."), "", TRANS ("Trasporto"), 0); i.setTicked (mtcSync != nullptr && mtcSync->isEnabled()); break;
        case cmdSurface:       i.setInfo (TRANS ("Controller MIDI (mixer)..."), "", TRANS ("Trasporto"), 0); i.setTicked (surface != nullptr && surface->isOpen()); break;
        case cmdKeyEditor:     i.setInfo (TRANS ("Personalizza le scorciatoie da tastiera..."), "", TRANS ("Aiuto"), 0); break;
        case cmdReConform:     i.setInfo (TRANS ("ReConform: nuovo montaggio da EDL..."), "", TRANS ("Modifica"), 0); break;
        case cmdRelink:        i.setInfo (TRANS ("Ricollega i media mancanti..."), "", TRANS ("File"), 0); i.setActive (project->hasOfflineMedia()); break;
        case cmdSaveVersion:   i.setInfo (TRANS ("Salva una versione della sessione..."), "", TRANS ("File"), 0); i.setActive (project->getFile() != juce::File()); break;
        case cmdVersions:      i.setInfo (TRANS ("Versioni della sessione..."), "", TRANS ("File"), 0); i.setActive (project->getFile() != juce::File()); break;
        case cmdCheckSession:  i.setInfo (TRANS ("Controlla la sessione prima della consegna..."), "", TRANS ("File"), 0); break;
        case cmdManual:        i.setInfo (TRANS ("Manuale utente"), "", TRANS ("Aiuto"), 0); i.addDefaultKeypress (juce::KeyPress::F1Key, 0); break;
        case cmdManualOther:   i.setInfo (lang::savedCode() == "en" ? juce::String (juce::CharPointer_UTF8 ("Manuale utente (italiano)")) : juce::String ("User manual (English)"), "", TRANS ("Aiuto"), 0); break;
        case cmdWorkflow:      i.setInfo (TRANS ("Flusso di lavoro del doppiaggio"), "", TRANS ("Aiuto"), 0); break;
        case cmdLicense:       i.setInfo (TRANS ("Licenza...") + " (" + license::shortLabel (licenseStatus) + ")", "", TRANS ("Aiuto"), 0); break;
        case cmdEula:          i.setInfo (TRANS ("Condizioni d'uso..."), "", TRANS ("Aiuto"), 0); break;
        case cmdThirdParty:    i.setInfo (TRANS ("Licenze di terze parti..."), "", TRANS ("Aiuto"), 0); break;
        case cmdAraEdit:       i.setInfo (TRANS ("Modifica con plug-in ARA (Photon, Melodyne...)..."), "", TRANS ("Modifica"), 0); i.setActive (hasSel); break;
        case cmdSeparateStems: i.setInfo (TRANS ("Separa dialoghi / musica / effetti..."), "", TRANS ("Modifica"), 0); i.setActive (hasSel); break;
        case cmdSplitVoices:
        {
            bool stem = false;
            for (auto id : project->selection) if (const auto* c = project->findClip (id); c != nullptr && Project::isDialogueStem (*c)) { stem = true; break; }
            i.setInfo (TRANS ("Dividi le voci in maschile e femminile..."), "", TRANS ("Modifica"), 0);
            i.setActive (stem);
            break;
        }
        case cmdScriptReader:  i.setInfo (TRANS ("Lettore copione per l'attore"), "", TRANS ("ADR"), 0); i.setTicked (scriptWindow != nullptr); break;
        case cmdCueMix:        i.setInfo (TRANS ("Cuffie dell'attore e talkback..."), "", TRANS ("ADR"), 0); i.setTicked (cueWindow != nullptr); break;
        case cmdAlignToGuide:  i.setInfo (TRANS ("Allinea alla guida (sincronia automatica)..."), "", TRANS ("Modifica"), 0); break;
        case cmdAlignPhrases:  i.setInfo (TRANS ("Allinea alla guida frase per frase (Time Warp)..."), "", TRANS ("Modifica"), 0); break;
        case cmdToolWarp:      i.setInfo (TRANS ("Time Warp"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('o', 0); i.setTicked (timeline->getTool() == Tool::Warp); break;
        case cmdToolEnvelope:  i.setInfo (TRANS ("Inviluppo del clip"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('d', 0); i.setTicked (timeline->getTool() == Tool::Envelope); break;
        case cmdDirectorMix:   i.setInfo (TRANS ("Mix del direttore per le cuffie (livelli per traccia)..."), "", TRANS ("ADR"), 0); i.setTicked (directorWindow != nullptr); break;
        case cmdRefAB:         i.setInfo (TRANS ("Confronto A/B con il riferimento"), "", TRANS ("Traccia"), 0); i.addDefaultKeypress ('`', 0); i.setTicked (engine.isReferenceMode()); break;
        case cmdRefTrack:      i.setInfo (TRANS ("Traccia di riferimento (non suona, solo per il confronto A/B)"), "", TRANS ("Traccia"), 0); { const auto* t = project->findTrack (project->selectedTrackId); i.setActive (t != nullptr); i.setTicked (t != nullptr && t->reference); } break;
        case cmdBatchRename:   i.setInfo (TRANS ("Rinomina in blocco..."), "", TRANS ("Modifica"), 0); break;
        case cmdLogicalEditor: i.setInfo (TRANS ("Editor logico (seleziona o modifica i clip per condizione)..."), "", TRANS ("Modifica"), 0); break;
        case cmdPool:          i.setInfo (TRANS ("Pool dei media..."), "", TRANS ("File"), 0); i.setTicked (poolWindow != nullptr); break;
        case cmdInsertTime:    i.setInfo (TRANS ("Inserisci silenzio (sposta tutto)..."), "", TRANS ("Modifica"), 0); break;
        case cmdRemoveTime:    i.setInfo (TRANS ("Rimuovi tempo (chiude il vuoto su tutto)..."), "", TRANS ("Modifica"), 0); break;
        case cmdSliceHits:     i.setInfo (TRANS ("Dividi sui punti di attacco (hitpoints)..."), "", TRANS ("Modifica"), 0); i.setActive (! project->selection.empty()); break;
        case cmdSampleEditor:  i.setInfo (TRANS ("Sample Editor (clip selezionato)..."), "", TRANS ("Modifica"), 0); i.setActive (singleSelectedClip() != 0); break;
        case cmdClearEnvelope: i.setInfo (TRANS ("Cancella l'inviluppo di guadagno dei clip selezionati"), "", TRANS ("Modifica"), 0); break;
        case cmdToolScrub:     i.setInfo (TRANS ("Scrub"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('j', 0); i.setTicked (timeline->getTool() == Tool::Scrub); break;
        case cmdWarpApply:     i.setInfo (TRANS ("Time Warp: applica"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress (juce::KeyPress::returnKey, 0); i.setActive (timeline->warpActive()); break;
        case cmdWarpCancel:    i.setInfo (TRANS ("Time Warp: annulla i punti"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress (juce::KeyPress::escapeKey, 0); i.setActive (timeline->warpActive()); break;
        case cmdSyncSet:       i.setInfo (TRANS ("Punto di sincronia: imposta alla testina"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('s', juce::ModifierKeys::altModifier); i.setActive (singleSelectedClip() != 0); break;
        case cmdSyncClear:     i.setInfo (TRANS ("Punto di sincronia: togli"), "", TRANS ("Modifica"), 0); i.setActive (singleSelectedClip() != 0); break;
        case cmdClipNudgeL:    i.setInfo (TRANS ("Sposta i clip indietro di un fotogramma"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress (KeyPress::leftKey, juce::ModifierKeys::altModifier); i.setActive (hasSel); break;
        case cmdClipNudgeR:    i.setInfo (TRANS ("Sposta i clip avanti di un fotogramma"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress (KeyPress::rightKey, juce::ModifierKeys::altModifier); i.setActive (hasSel); break;
        case cmdClipNudgeLBig: i.setInfo (TRANS ("Sposta i clip indietro di un secondo"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress (KeyPress::leftKey, juce::ModifierKeys::altModifier | shift); i.setActive (hasSel); break;
        case cmdClipNudgeRBig: i.setInfo (TRANS ("Sposta i clip avanti di un secondo"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress (KeyPress::rightKey, juce::ModifierKeys::altModifier | shift); i.setActive (hasSel); break;
        case cmdSyncToCue:     i.setInfo (TRANS ("Punto di sincronia: porta sul cue (o sulla testina)"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('s', juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier); i.setActive (singleSelectedClip() != 0); break;
        case cmdAutoDuck:      i.setInfo (TRANS ("Ducking automatico del fondo sotto i dialoghi..."), "", TRANS ("Traccia"), 0); break;
        case cmdLevelTrack:    i.setInfo (TRANS ("Livella il volume della traccia (automazione)..."), "", TRANS ("Traccia"), 0); break;
        case cmdDetectCuts:    i.setInfo (TRANS ("Rileva i tagli del video (marker)..."), "", TRANS ("Marker"), 0); i.setActive (project->getSession().video != nullptr); break;
        case cmdAdrCueSheet:   i.setInfo (TRANS ("Foglio cue e copione per personaggio (stampabile)..."), "", TRANS ("ADR"), 0); i.setActive (! project->getSession().cues.empty()); break;
        case cmdSessionSettings: i.setInfo (TRANS ("Impostazioni sessione: timecode e ADR..."), "", TRANS ("File"), 0); break;
        case cmdRulerTc:       i.setInfo (TRANS ("Righello in timecode"), "", TRANS ("Vista"), 0); i.setTicked (project->rulerTimecode); break;
        case cmdShortcuts:     i.setInfo (TRANS ("Guida rapida e scorciatoie..."), "", TRANS ("Aiuto"), 0); i.addDefaultKeypress ('?', 0); break;
        case cmdCollectMedia:  i.setInfo (TRANS ("Raccogli i media nella cartella del progetto..."), "", TRANS ("File"), 0); break;
        case cmdClearRecent:   i.setInfo (TRANS ("Svuota l'elenco dei file recenti"), "", TRANS ("File"), 0); break;
        case cmdToolAuto:      i.setInfo (TRANS ("Automazione"), "", TRANS ("Strumenti"), 0); i.addDefaultKeypress ('u', 0); i.setTicked (timeline->getTool() == Tool::Automation); break;
        case cmdClearAutomation: i.setInfo (TRANS ("Cancella l'automazione mostrata (volume, pan o send) della traccia selezionata"), "", TRANS ("Traccia"), 0); break;
        case cmdRippleDelete:  i.setInfo (TRANS ("Elimina con ripple"), "", TRANS ("Modifica"), 0);
                               i.addDefaultKeypress (juce::KeyPress::deleteKey, shift); i.addDefaultKeypress (juce::KeyPress::backspaceKey, shift);
                               i.setActive (hasSel); break;
        case cmdTrimStart:     i.setInfo (TRANS ("Taglia l'inizio alla testina"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('q', 0); break;
        case cmdTrimEnd:       i.setInfo (TRANS ("Taglia la fine alla testina"), "", TRANS ("Modifica"), 0); i.addDefaultKeypress ('w', 0); break;
        case cmdTrackUp:       i.setInfo (TRANS ("Sposta la traccia su"), "", TRANS ("Traccia"), 0); i.addDefaultKeypress (juce::KeyPress::upKey, cmd | juce::ModifierKeys::altModifier); break;
        case cmdTrackDown:     i.setInfo (juce::translate (juce::String (juce::CharPointer_UTF8 ("Sposta la traccia gi\xc3\xb9"))), "", TRANS ("Traccia"), 0); i.addDefaultKeypress (juce::KeyPress::downKey, cmd | juce::ModifierKeys::altModifier); break;
        case cmdDuplicateTrack: i.setInfo (TRANS ("Duplica la traccia"), "", TRANS ("Traccia"), 0); i.addDefaultKeypress ('d', cmd | shift); break;
        case cmdAddPlugin:     i.setInfo (TRANS ("Aggiungi plug-in VST3 alla traccia selezionata..."), "", TRANS ("Traccia"), 0); i.addDefaultKeypress ('p', 0); break;
        case cmdAddMarker:     i.setInfo (TRANS ("Aggiungi marker alla testina"), "", TRANS ("Marker"), 0); i.addDefaultKeypress ('m', 0); break;
        case cmdPrevMarker:    i.setInfo (TRANS ("Marker precedente"), "", TRANS ("Marker"), 0); i.addDefaultKeypress (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier); break;
        case cmdNextMarker:    i.setInfo (TRANS ("Marker successivo"), "", TRANS ("Marker"), 0); i.addDefaultKeypress (juce::KeyPress::rightKey, juce::ModifierKeys::altModifier); break;
        case cmdExportMarkers: i.setInfo (TRANS ("Esporta elenco marker (CSV)..."), "", TRANS ("Marker"), 0); i.setActive (! project->getSession().markers.empty()); break;
        case cmdPdc:           i.setInfo (TRANS ("Compensazione latenza plug-in"), "", TRANS ("Trasporto"), 0); i.setTicked (engine.pdcOn.load()); break;
        case cmdReturnToStart: i.setInfo (TRANS ("Allo stop la testina torna al punto di partenza"), "", TRANS ("Trasporto"), 0); i.setTicked (returnToStart); break;
        case cmdQuit:          i.setInfo (TRANS ("Esci"), "", TRANS ("File"), 0);
#if ! JUCE_MAC
                               i.addDefaultKeypress ('q', cmd);
#endif
                               break;
        case cmdAddMasterPlugin: i.setInfo (TRANS ("Aggiungi plug-in VST3 al master..."), "", TRANS ("Traccia"), 0); break;
        case cmdMirrorVideo:   i.setInfo (mirrorWindow != nullptr ? TRANS ("Chiudi il video sul secondo schermo") : TRANS ("Video a tutto schermo sul secondo schermo"), "", TRANS ("Vista"), 0);
                               i.setActive (project->getSession().video != nullptr); break;
        case cmdDetachVideo:   i.setInfo (videoWindow != nullptr ? TRANS ("Aggancia la finestra video") : TRANS ("Stacca la finestra video"), "", TRANS ("Vista"), 0);
                               i.addDefaultKeypress ('d', shift); i.setActive (project->getSession().video != nullptr); break;
        case cmdFitTracks:     i.setInfo (TRANS ("Adatta l'altezza delle tracce"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('f', shift); break;
        case cmdVideoOffsetMinus: i.setInfo (TRANS ("Anticipa il video di 1 ms"), "", TRANS ("Vista"), 0); i.addDefaultKeypress (',', 0); i.setActive (project->getSession().video != nullptr); break;
        case cmdVideoOffsetPlus:  i.setInfo (TRANS ("Ritarda il video di 1 ms"), "", TRANS ("Vista"), 0); i.addDefaultKeypress ('.', 0); i.setActive (project->getSession().video != nullptr); break;
        case cmdTaller:        i.setInfo (TRANS ("Tracce piu' alte"), "", TRANS ("Vista"), 0); i.addDefaultKeypress (KeyPress::upKey, cmd); break;
        case cmdShorter:       i.setInfo (TRANS ("Tracce piu' basse"), "", TRANS ("Vista"), 0); i.addDefaultKeypress (KeyPress::downKey, cmd); break;
        default: break;
    }
}

bool MainComponent::perform (const InvocationInfo& info)
{
    const double rate = project->getSampleRate();
    switch (info.commandID)
    {
        case cmdNew:
        {
            juce::Component::SafePointer<MainComponent> safe (this);
            confirmDiscard ([safe] { if (safe != nullptr) { safe->engine.stop(); safe->engine.setPosition (0); safe->project->newSession (false); safe->pendingFit = true; safe->layoutAll(); } });
            break;
        }
        case cmdOpen:          openDialog(); break;
        case cmdSave:          saveCurrent(); break;
        case cmdSaveAs:        saveAs(); break;
        case cmdImport:        importDialog(); break;
        case cmdExport:        exportDialog(); break;
        case cmdAudioSettings: audioSettings(); break;
        case cmdSettings:      settingsDialog(); break;

        case cmdUndo:          project->undo(); break;
        case cmdRedo:          project->redo(); break;
        case cmdSelectAll:     project->selectAll(); break;
        case cmdDuplicate:     project->duplicateSelected(); break;
        case cmdDelete:        project->requestDelete (false); break;
        case cmdSplit:         project->splitAt (engine.getPosition()); break;
        case cmdJoin:          joinSelected(); break;

        case cmdAddTrack:      project->addTrack(); break;
        case cmdRemoveTrack:   project->removeTrack (project->selectedTrackId); break;
        case cmdRenameTrack:   timeline->renameTrackDialog (project->selectedTrackId); break;

        case cmdPlay:          toggleTransport(); break;
        case cmdPause:         pauseOrResume(); break;
        case cmdHome:          engine.setPosition (0); break;
        case cmdEnd:           engine.setPosition (project->contentEnd()); break;
        case cmdLoop:          toggleLoop(); break;
        case cmdLoopFromSel:   setLoopFromSelection(); break;
        case cmdNudgeL:        engine.setPosition (engine.getPosition() - (int64_t) (rate / project->frameRate())); break;
        case cmdNudgeR:        engine.setPosition (engine.getPosition() + (int64_t) (rate / project->frameRate())); break;
        case cmdRecord:        if (engine.isRecording()) finishRecording(); else startRecording(); break;
        case cmdArm:           armSelectedTrack(); break;
        case cmdMonitor:       monBtn.setToggleState (! monBtn.getToggleState(), juce::dontSendNotification); applyMonitorArmed (monBtn.getToggleState()); break;
        case cmdImportVideo:   importVideoDialog(); break;
        case cmdImportProject: importProjectDialog(); break;
        case cmdRemoveVideo:   project->clearVideo(); break;
        case cmdExportVideo:   exportVideoDialog(); break;
        case cmdToolSelect:    timeline->setTool (Tool::Select); break;
        case cmdToolRazor:     timeline->setTool (Tool::Razor); break;
        case cmdToolSlip:      timeline->setTool (Tool::Slip); break;
        case cmdToolStretch:   timeline->setTool (Tool::Stretch); break;
        case cmdToolHand:      timeline->setTool (Tool::Hand); break;
        case cmdInfoLine:
            if (infoWindow != nullptr) infoWindow.reset();
            else
            {
                juce::Component::SafePointer<MainComponent> safe (this);
                infoWindow = std::make_unique<InfoLineWindow> (*project, [safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->infoWindow.reset(); safe->commandManager.commandStatusChanged(); } }); });
                infoWindow->setVisible (true);
            }
            break;
        case cmdSnapZero:      project->snapZero = ! project->snapZero; settings().setValue ("snapZero", project->snapZero); settings().saveIfNeeded(); break;
        case cmdAutoFade:
        {
            static const int steps[] = { 0, 5, 10, 25 };
            int k = 0;
            for (int i = 0; i < 4; ++i) if (steps[i] == project->autoFadeMs) k = i;
            project->autoFadeMs = steps[(k + 1) % 4];
            settings().setValue ("autoFadeMs", project->autoFadeMs); settings().saveIfNeeded();
            break;
        }
        case cmdCrossfade:     crossfadeDialog(); break;
        case cmdBatchExport:   batchExportDialog(); break;
        case cmdExportPackage: exportPackageDialog (false); break;
        case cmdExportTrackArchive: exportPackageDialog (true); break;
        case cmdImportTrackArchive: importTrackArchiveDialog(); break;
        case cmdCycleMarker:   if (engine.getLoopEnd() > engine.getLoopStart()) project->addCycleMarker (engine.getLoopStart(), engine.getLoopEnd()); break;
        case cmdNotes:
            if (notesWindow != nullptr) notesWindow.reset();
            else
            {
                struct Pad : public juce::Component
                {
                    Pad (Project& p) : project (p)
                    {
                        ed.setMultiLine (true, true);
                        ed.setReturnKeyStartsNewLine (true);
                        ed.setFont (font (14.0f));
                        ed.setColour (juce::TextEditor::backgroundColourId, bg);
                        ed.setText (project.notes, false);
                        ed.onTextChange = [this] { project.notes = ed.getText(); };
                        ed.onFocusLost = [this] { project.notes = ed.getText(); project.markDirty(); };
                        addAndMakeVisible (ed);
                    }
                    void resized() override { ed.setBounds (getLocalBounds().reduced (8)); }
                    void paint (juce::Graphics& g) override { g.fillAll (panel); }
                    Project& project;
                    theme::TextBox ed;
                };
                struct Win : public juce::DocumentWindow
                {
                    Win (std::function<void()> c) : juce::DocumentWindow (TRANS ("Note di sessione"), bg, juce::DocumentWindow::closeButton), onClose (std::move (c)) {}
                    void closeButtonPressed() override { if (onClose) onClose(); }
                    std::function<void()> onClose;
                };
                juce::Component::SafePointer<MainComponent> safe (this);
                auto w = std::make_unique<Win> ([safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { if (safe->notesWindow != nullptr) safe->project->markDirty(); safe->notesWindow.reset(); safe->commandManager.commandStatusChanged(); } }); });
                w->setUsingNativeTitleBar (true);
                w->setContentOwned (new Pad (*project), true);
                w->setResizable (true, false);
                w->centreWithSize (520, 420);
                w->setVisible (true);
                notesWindow = std::move (w);
            }
            break;
        case cmdStripSilence:  silenceDialog(); break;
        case cmdProcInvert:    processSelected (21); break;
        case cmdProcReverse:   processSelected (22); break;
        case cmdProcDc:        processSelected (23); break;
        case cmdProcLufs:      processSelected (24); break;
        case cmdToolRange:     timeline->setTool (Tool::Range); break;
        case cmdToolMute:      timeline->setTool (Tool::Mute); break;
        case cmdToolErase:     timeline->setTool (Tool::Erase); break;
        case cmdToolComp:      timeline->setTool (Tool::Comp); break;
        case cmdRangeSplit:    project->rangeSplit(); break;
        case cmdRangeDelete:   project->rangeDelete (false); break;
        case cmdRangeRemove:   project->rangeDelete (true); break;
        case cmdRangeTrim:     project->rangeTrim(); break;
        case cmdRangeLoop:     if (project->range.valid()) { engine.setLoop (true, project->range.a, project->range.b); syncToggles(); timeline->repaint(); } break;
        case cmdEditMode:
        {
            using M = Project::EditMode;
            project->editMode = project->editMode == M::Normal ? M::Ripple : (project->editMode == M::Ripple ? M::Shuffle : M::Normal);
            editBar->setEditModeLabel (Project::editModeName (project->editMode));
            break;
        }
        case cmdToolZoom:      timeline->setTool (Tool::Zoom); break;
        case cmdSessionSettings: showSessionSettings(); break;
        case cmdTimeStretch:   timeStretchSelected (false); break;
        case cmdAdrWindow:     if (adrWindow != nullptr) { adrWindow.reset(); adrPanel = nullptr; } else showAdrWindow(); break;
        case cmdAdrImport:     importAdrDialog(); break;
        case cmdAdrImportTakes: importTakesDialog(); break;
        case cmdAdrAddCue:     addAdrCue(); break;
        case cmdAdrRecord:     if (adrRecCue != 0) finishRecording(); else recordAdrCue (project->selectedCueId); break;
        case cmdAdrNextCue: case cmdAdrPrevCue:
        {
            const auto& cues = project->getSession().cues;
            if (cues.empty()) break;
            int idx = -1;
            for (size_t k = 0; k < cues.size(); ++k) if (cues[k].id == project->selectedCueId) idx = (int) k;
            idx = juce::jlimit (0, (int) cues.size() - 1, idx + (info.commandID == cmdAdrNextCue ? 1 : -1));
            goToAdrCue (cues[(size_t) idx].id);
            break;
        }
        case cmdAdrExportCsv:  exportAdrCsv(); break;
        case cmdAdrExportPT:   exportAdrProTools(); break;
        case cmdAdrExportBwf:  exportAdrBwf(); break;
        case cmdAdrCueSheet:   exportCueSheet(); break;
        case cmdAlignToGuide:  alignSelectedToGuide(); break;
        case cmdSeparateStems: separateStemsDialog(); break;
        case cmdSplitVoices:   splitVoicesDialog(); break;
        case cmdAraEdit:       araEditDialog(); break;
        case cmdAlignPhrases:  alignPhrasesSelected(); break;
        case cmdToolWarp:      timeline->setTool (Tool::Warp); break;
        case cmdToolScrub:     timeline->setTool (Tool::Scrub); break;
        case cmdToolEnvelope:  timeline->setTool (Tool::Envelope); break;
        case cmdSliceHits:     sliceHitsDialog(); break;
        case cmdPool:          togglePoolWindow(); break;
        case cmdLogicalEditor: logicalEditorDialog(); break;
        case cmdBatchRename:   batchRenameDialog(); break;
        case cmdDirectorMix:   toggleDirectorWindow(); break;
        case cmdRefAB:
        {
            bool any = false;
            for (auto& t : project->getSession().tracks) any = any || t.reference;
            if (! any && ! engine.isReferenceMode()) { showError (TRANS ("Nessuna traccia di riferimento: importa il mix di confronto su una traccia e segnala con Traccia > Traccia di riferimento.")); break; }
            engine.setReferenceMode (! engine.isReferenceMode());
            commandManager.commandStatusChanged();
            timeline->repaint();
            break;
        }
        case cmdRefTrack:
        {
            const auto targets = project->isTrackSelected (project->selectedTrackId) ? project->selectedTracks() : std::vector<int> { project->selectedTrackId };
            const auto* t = project->findTrack (project->selectedTrackId);
            if (t != nullptr) project->setTracksReference (targets, ! t->reference);
            break;
        }
        case cmdInsertTime:    timeEditDialog (false); break;
        case cmdRemoveTime:    timeEditDialog (true); break;
        case cmdSampleEditor:  if (const auto id = singleSelectedClip(); id != 0) openSampleEditor (id); break;
        case cmdClearEnvelope: for (auto id : std::vector<int64_t> (project->selection.begin(), project->selection.end())) project->clearEnvelope (id); break;
        case cmdWarpApply:     timeline->applyWarp(); break;
        case cmdWarpCancel:    timeline->cancelWarp(); break;
        case cmdSyncSet:
            if (const auto id = singleSelectedClip(); id != 0 && ! project->setSyncPoint (id, engine.getPosition())) showError (TRANS ("Metti la testina dentro il clip, su una traccia non bloccata."));
            break;
        case cmdSyncClear:     if (const auto id = singleSelectedClip(); id != 0) project->setSyncPoint (id, -1); break;
        case cmdClipNudgeL:    project->nudgeSelected (-(int64_t) (rate / project->frameRate())); break;
        case cmdClipNudgeR:    project->nudgeSelected ((int64_t) (rate / project->frameRate())); break;
        case cmdClipNudgeLBig: project->nudgeSelected (-(int64_t) rate); break;
        case cmdClipNudgeRBig: project->nudgeSelected ((int64_t) rate); break;
        case cmdSyncToCue:
            if (const auto id = singleSelectedClip(); id != 0)
            {
                const auto* c = project->findClip (id);
                const auto* cue = c != nullptr && c->cueId != 0 ? project->findCue (c->cueId) : nullptr;
                if (c == nullptr || ! c->hasSync()) { showError (TRANS ("Prima imposta il punto di sincronia: testina sul suono da agganciare, poi Modifica > Punto di sincronia: imposta.")); break; }
                if (! project->moveSyncTo (id, cue != nullptr ? cue->inPos : engine.getPosition())) showError (TRANS ("Non si puo' spostare il clip li' (traccia bloccata o prima dell'inizio)."));
            }
            break;
        case cmdMtc:           toggleMtcWindow(); break;
        case cmdSurface:       toggleSurfaceWindow(); break;
        case cmdKeyEditor:     keyEditorDialog(); break;
        case cmdReConform:     reconformDialog(); break;
        case cmdRelink:        relinkMedia(); break;
        case cmdSaveVersion:   saveVersionDialog(); break;
        case cmdVersions:      versionsDialog(); break;
        case cmdCheckSession:  checkSessionDialog(); break;
        case cmdManual: case cmdManualOther:
        {
            const bool en = (lang::savedCode() == "en") == (info.commandID == cmdManual);
            const juce::String l = en ? "en" : "it";
            if (manualWindow == nullptr || manualLang != l)
            {
                manualWindow = manual::createWindow (l);   // nell'app; senza motore web di sistema ripiega sul browser
                manualLang = l;
            }
            if (manualWindow != nullptr) { manualWindow->setVisible (true); manualWindow->toFront (true); break; }
            juce::String err;
            if (! manual::open (l, err)) showError (err);
            break;
        }
        case cmdLicense:       showLicenseDialog (false); break;
        case cmdEula:          showEulaDialog (false); break;
        case cmdThirdParty:
        {
            auto win = std::make_shared<juce::Component::SafePointer<juce::DialogWindow>>();
            auto* panel = new license::EulaPanel (false, [win] (bool)
                { juce::MessageManager::callAsync ([win] { if (*win != nullptr) (*win)->exitModalState (0); }); }, license::thirdPartyText());
            panel->setSize (760, 560);
            juce::DialogWindow::LaunchOptions lo;
            lo.content.setOwned (panel);
            lo.dialogTitle = TRANS ("Licenze di terze parti");
            lo.dialogBackgroundColour = theme::panel;
            lo.componentToCentreAround = this;
            lo.escapeKeyTriggersCloseButton = true;
            lo.useNativeTitleBar = true;
            lo.resizable = true;
            *win = lo.launchAsync();
            break;
        }
        case cmdWorkflow:      workflowDialog(); break;
        case cmdScriptReader:  toggleScriptWindow(); break;
        case cmdCueMix:        toggleCueWindow(); break;
        case cmdAutoDuck:      autoDuckDialog(); break;
        case cmdLevelTrack:    levelTrackDialog(); break;
        case cmdDetectCuts:    detectVideoCuts(); break;
        case cmdRulerTc:       project->rulerTimecode = ! project->rulerTimecode; project->markDirty(); timeline->repaint(); break;
        case cmdShortcuts:     showShortcuts(); break;
        case cmdCollectMedia:  collectMedia(); break;
        case cmdClearRecent:   settings().setValue ("recent", ""); settings().saveIfNeeded(); break;
        case cmdToolAuto:      timeline->setTool (Tool::Automation); break;
        case cmdClearAutomation: project->clearAutomation (project->selectedTrackId); break;
        case cmdRippleDelete:  project->requestDelete (true); break;
        case cmdTrimStart:     project->trimToPlayhead (true, engine.getPosition()); break;
        case cmdTrimEnd:       project->trimToPlayhead (false, engine.getPosition()); break;
        case cmdTrackUp:       { const int i = project->trackIndexForId (project->selectedTrackId); if (i > 0) project->moveTrackTo (i, i - 1); break; }
        case cmdTrackDown:     { const int i = project->trackIndexForId (project->selectedTrackId); if (i >= 0) project->moveTrackTo (i, i + 1); break; }
        case cmdDuplicateTrack: project->duplicateTrack (project->selectedTrackId); break;
        case cmdAddPlugin:     if (auto* t = project->findTrack (project->selectedTrackId)) pluginHost->pickAndAdd (t->live, this); break;
        case cmdAddMarker:     project->addMarker (engine.getPosition()); break;
        case cmdPrevMarker:    { const auto p = project->previousMarkerPos (engine.getPosition() - (int64_t) (project->getSampleRate() * 0.05)); if (p >= 0) engine.setPosition (p); break; }
        case cmdNextMarker:    { const auto p = project->nextMarkerPos (engine.getPosition()); if (p >= 0) engine.setPosition (p); break; }
        case cmdExportMarkers: exportMarkersCsv(); break;
        case cmdPdc:           engine.pdcOn = ! engine.pdcOn.load(); break;
        case cmdReturnToStart: returnToStart = ! returnToStart; settings().setValue ("returnToStart", returnToStart); settings().saveIfNeeded(); break;
        case cmdQuit:          requestQuit(); break;
        case cmdAddMasterPlugin: pluginHost->pickAndAdd (project->getSession().master, this); break;
        case cmdDetachVideo:   setViewerDetached (videoWindow == nullptr); break;
        case cmdMirrorVideo:   toggleVideoMirror(); break;
        case cmdFitTracks:     timeline->fitTrackHeights(); break;
        case cmdVideoOffsetMinus: project->setVideoOffset (project->getSession().video ? project->getSession().video->offsetSec - 0.001 : 0.0); viewer.refreshOffset(); timeline->repaint(); break;
        case cmdVideoOffsetPlus:  project->setVideoOffset (project->getSession().video ? project->getSession().video->offsetSec + 0.001 : 0.0); viewer.refreshOffset(); timeline->repaint(); break;
        case cmdShowVideo:     viewerVisible = ! viewerVisible; videoBtn.setToggleState (viewerVisible, juce::dontSendNotification); layoutAll(); break;
        case cmdNudgeLBig:     engine.setPosition (engine.getPosition() - (int64_t) rate); break;
        case cmdNudgeRBig:     engine.setPosition (engine.getPosition() + (int64_t) rate); break;

        case cmdSnap:          timeline->snapEnabled = ! timeline->snapEnabled; snapBtn.setToggleState (timeline->snapEnabled, juce::dontSendNotification); break;
        case cmdFollow:        timeline->followEnabled = ! timeline->followEnabled; followBtn.setToggleState (timeline->followEnabled, juce::dontSendNotification); break;
        case cmdZoomIn:        timeline->zoomBy (1.5); break;
        case cmdZoomOut:       timeline->zoomBy (1.0 / 1.5); break;
        case cmdZoomFit:       timeline->zoomToFit(); break;
        case cmdMixer:         mixerVisible = ! mixerVisible; mixerBtn.setToggleState (mixerVisible, juce::dontSendNotification); mixer->setVisible (mixerVisible); resized(); break;
        case cmdTaller:        timeline->setAllTrackHeights (timeline->getTrackHeight() + 16); break;
        case cmdShorter:       timeline->setAllTrackHeights (timeline->getTrackHeight() - 16); break;
        default: return false;
    }
    commandManager.commandStatusChanged();
    return true;
}

void MainComponent::menuItemSelected (int id, int)
{
    if (id >= 32000 && id < 32100)
    {
        const size_t i = (size_t) (id - 32000);
        if (i < langActions.size() && lang::savedCode() != langActions[i])
        {
            lang::saveCode (langActions[i]);
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "ADR Dub Studio",
                                                    lang::translateTo (langActions[i], TRANS ("Il cambio di lingua si applica al riavvio dell'app.")));
        }
        return;
    }
    if (id >= 31000 && id < 31100)
    {
        newFromTemplate (id - 31000);
        return;
    }
    if (id >= 100000)
    {
        const size_t i = (size_t) (id - 100000);
        if (i < menuActions.size())
            juce::MessageManager::callAsync ([action = menuActions[i]] { action(); });
        return;
    }
    if (id >= 2000 && id < 2100)
    {
        const auto list = juce::StringArray::fromLines (settings().getValue ("recent", ""));
        if (id - 2000 < list.size()) openFile (juce::File (list[id - 2000]));
        return;
    }
    if (id >= 1000)
    {
        const auto& marks = project->getSession().markers;
        if ((size_t) (id - 1000) < marks.size()) engine.setPosition (marks[(size_t) (id - 1000)].pos);
    }
}

void MainComponent::exportMarkersCsv()
{
    const auto base = project->getFile() == juce::File() ? juce::String ("Marker") : project->getFile().getFileNameWithoutExtension() + "_marker";
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Esporta elenco marker"), juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (base).withFileExtension ("csv"), "*.csv");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        const double rate = safe->project->getSampleRate();
        juce::String csv = "Nome;Timecode;Secondi\n";
        for (auto& m : safe->project->getSession().markers)
            csv << m.name.replace (";", ",") << ";" << safe->project->formatTc ((double) m.pos / rate) << ";" << juce::String ((double) m.pos / rate, 3) << "\n";
        if (! f.withFileExtension ("csv").replaceWithText (csv)) safe->showError (TRANS ("Impossibile scrivere il file."));
    });
}

//==============================================================================
// Temi e layout
//==============================================================================
void MainComponent::clipEffect (int64_t clipId, int index, bool remove)
{
    auto* c = project->findClip (clipId);
    if (c == nullptr) return;

    // la catena si legge al momento di applicare: la finestra di un VST3 non blocca il resto
    auto apply = [this, clipId] (const std::function<void (std::vector<ClipFx::Item>&)>& change)
    {
        auto* cl = project->findClip (clipId);
        if (cl == nullptr) return;
        auto items = cl->effects() != nullptr ? cl->effects()->items : std::vector<ClipFx::Item>();
        change (items);
        pluginHost->createChain (items, [this, clipId, items] (std::vector<std::shared_ptr<InsertSlot>> chain)
        {
            if (! items.empty() && chain.empty()) return;   // l'errore e' gia' stato mostrato
            project->setClipEffects (clipId, items, std::move (chain), project->mediaFolder ("Elaborati"),
                                     [this] (juce::String err) { if (err.isNotEmpty()) showError (err); });
        });
    };

    if (remove)
    {
        apply ([index] (auto& items)
        {
            if (index < 0) items.clear();
            else if (index < (int) items.size()) items.erase (items.begin() + index);
        });
        return;
    }

    // si ascolta l'audio che entrera' nell'effetto: l'originale se si modifica, senza i guadagni (vengono dopo)
    Clip heard = *c;
    heard.gainDb = 0.0f;
    const auto* fx = c->effects();
    const bool editing = fx != nullptr && juce::isPositiveAndBelow (index, (int) fx->items.size());
    if (editing)
    {
        heard.asset = fx->dry;
        heard.offset += fx->dryOffset;
    }
    ClipFx::Item current;
    if (editing) current = fx->items[(size_t) index];
    pluginHost->chooseForClip (previewOfClip (heard, 0.0f, engine.getPosition(), project->getSampleRate()), editing ? &current : nullptr, this,
                               [apply, index, editing] (ClipFx::Item item)
    {
        apply ([&] (auto& items)
        {
            if (editing && index < (int) items.size()) items[(size_t) index] = item;
            else items.push_back (item);
        });
    });
}

juce::PopupMenu MainComponent::buildThemeMenu()
{
    juce::PopupMenu sub;
    const auto current = ThemeManager::currentId();
    auto addAction = [this] (juce::PopupMenu& menu, const juce::String& label, bool ticked, std::function<void()> f)
    {
        menu.addItem (100000 + (int) menuActions.size(), label, true, ticked);
        menuActions.push_back (std::move (f));
    };

    for (auto& t : ThemeManager::builtins())
        addAction (sub, t.name, current == t.id, [id = t.id] { ThemeManager::select (id); });

    sub.addSeparator();
    addAction (sub, TRANS ("Colori e testi..."), false, [this] { toggleThemeEditor(); });
    return sub;
}

void MainComponent::toggleThemeEditor()
{
    if (themeWindow != nullptr) { themeWindow->toFront (true); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    themeWindow = std::make_unique<BoothWindow> (TRANS ("Colori e testi - ADR Dub Studio"), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->themeWindow.reset(); });
    });
    themeWindow->setContentOwned (new ThemeEditor(), false);
    themeWindow->setResizable (false, false);
    themeWindow->setSize (440, 740);
    themeWindow->centreAroundComponent (this, 440, 740);
    themeWindow->setVisible (true);
}

void MainComponent::importThemeFile (const juce::File& f)
{
    ThemeEntry t;
    juce::String err;
    if (! ThemeManager::importReaperTheme (f, t, err)) { showError (TRANS ("Tema non importato: ") + err); return; }
    ThemeManager::select (t.id);
}

void MainComponent::chooseThemeFile()
{
    auto start = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    const auto installed = reaper::findInstalledThemes();
    if (installed.size() > 0) start = installed[0].getParentDirectory();
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Scegli un tema di Reaper (.ReaperThemeZip o .ReaperTheme)"), start, "*.ReaperThemeZip;*.ReaperTheme;*.zip");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
    {
        if (safe != nullptr && fc.getResult() != juce::File()) safe->importThemeFile (fc.getResult());
    });
}

juce::PopupMenu MainComponent::buildLayoutMenu()
{
    juce::PopupMenu sub;
    for (int i = 0; i < (int) std::size (kLayouts); ++i)
    {
        sub.addItem (100000 + (int) menuActions.size(), juce::translate (kLayouts[i].name), true, i == layoutIndex);
        menuActions.push_back ([this, i] { applyLayout (i, true); });
    }
    return sub;
}

void MainComponent::applyLayout (int index, bool resizeTracks)
{
    index = juce::jlimit (0, (int) std::size (kLayouts) - 1, index);
    layoutIndex = index;
    {   // l'ingrandimento non deve far uscire dallo schermo la finestra principale (minimo 1400 x 700 punti)
        auto& desk = juce::Desktop::getInstance();
        const float cur = desk.getGlobalScaleFactor();
        float s = kLayouts[index].scale;
        if (const auto* d = desk.getDisplays().getPrimaryDisplay())
            s = juce::jmin (s, (float) d->userArea.getWidth() * cur / 1400.0f, (float) d->userArea.getHeight() * cur / 700.0f);
        s = juce::jmax (0.7f, s);
        if (std::abs (s - cur) > 0.001f)
        {
            auto* top = getTopLevelComponent();
            const auto size = top != nullptr && top != this ? top->getBounds() : juce::Rectangle<int>();
            desk.setGlobalScaleFactor (s);
            if (! size.isEmpty()) top->setSize (juce::roundToInt ((float) size.getWidth() * cur / s), juce::roundToInt ((float) size.getHeight() * cur / s));   // stessa grandezza sullo schermo
        }
    }
    TimelineView::headerW = kLayouts[index].headerW;
    MixerView::stripW = kLayouts[index].stripW;
    if (timeline == nullptr) return;   // all'avvio: si imposta solo la misura, i componenti non ci sono ancora
    if (resizeTracks) timeline->setAllTrackHeights (kLayouts[index].trackH);
    settings().setValue ("layout", juce::String (kLayouts[index].id));
    settings().saveIfNeeded();
    resized();
    timeline->resized();
    mixer->resized();
    repaint();
}

juce::StringArray MainComponent::getMenuBarNames()
{
    return { TRANS ("File"), TRANS ("Modifica"), TRANS ("Traccia"), TRANS ("Strumenti"), TRANS ("Marker"), TRANS ("ADR"), TRANS ("Trasporto"), TRANS ("Vista"), TRANS ("Aiuto") };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    juce::PopupMenu m;
    auto add = [&] (std::initializer_list<juce::CommandID> ids)
    {
        for (auto id : ids)
        {
            if (id == 0) m.addSeparator(); else m.addCommandItem (&commandManager, id);
        }
    };
    if (menuActions.size() > 50000) menuActions.clear();   // le voci dinamiche restano valide finche' il menu puo' essere aperto: macOS costruisce tutti i menu in anticipo
    switch (index)
    {
        case 0:
        {
            add ({ cmdNew });
            {
                juce::PopupMenu models;
                const auto& list = dub::templates();
                for (size_t i = 0; i < list.size(); ++i)
                    models.addItem (31000 + (int) i, juce::translate (list[i].name) + "   -   " + juce::translate (list[i].description));
                m.addSubMenu (TRANS ("Nuovo da modello"), models);
            }
            add ({ cmdOpen });
            juce::PopupMenu recent;
            const auto list = juce::StringArray::fromLines (settings().getValue ("recent", ""));
            for (int i = 0; i < list.size(); ++i)
                if (list[i].isNotEmpty()) recent.addItem (2000 + i, juce::File (list[i]).getFileNameWithoutExtension() + "   -   " + juce::File (list[i]).getParentDirectory().getFileName());
            if (recent.getNumItems() > 0) { recent.addSeparator(); recent.addCommandItem (&commandManager, cmdClearRecent); }
            m.addSubMenu (TRANS ("Apri recente"), recent, recent.getNumItems() > 0);
            m.addSeparator();
            add ({ cmdSave, cmdSaveAs, cmdSaveVersion, cmdVersions, 0, cmdCollectMedia, cmdRelink, cmdPool, cmdCheckSession, 0, cmdSessionSettings, 0, cmdImport, cmdImportVideo, cmdImportProject, cmdRemoveVideo, 0, cmdExport, cmdBatchExport, cmdExportPackage, cmdExportVideo, 0, cmdSettings, cmdAudioSettings,
#if ! JUCE_MAC
                  0, cmdQuit
#endif
            });
            break;
        }
        case 99: add ({ cmdNew, cmdOpen, cmdImportProject, 0, cmdSave, cmdSaveAs, 0, cmdImport, cmdImportVideo, cmdRemoveVideo, 0, cmdExport, cmdExportVideo, 0, cmdAudioSettings }); break;
        case 1: add ({ cmdUndo, cmdRedo, 0, cmdSelectAll, cmdSplit, cmdJoin, cmdCrossfade, cmdSnapZero, cmdAutoFade, cmdStripSilence, cmdProcInvert, cmdProcReverse, cmdProcDc, cmdProcLufs, 0, cmdRangeSplit, cmdRangeDelete, cmdRangeRemove, cmdRangeTrim, cmdRangeLoop, cmdEditMode, 0, cmdTrimStart, cmdTrimEnd, cmdTimeStretch, cmdAlignToGuide, cmdAlignPhrases, cmdSeparateStems, cmdSplitVoices, cmdAraEdit, 0, cmdWarpApply, cmdWarpCancel, 0, cmdSyncSet, cmdSyncToCue, cmdSyncClear, 0, cmdClipNudgeL, cmdClipNudgeR, cmdClipNudgeLBig, cmdClipNudgeRBig, 0, cmdClearEnvelope, 0, cmdSampleEditor, cmdSliceHits, cmdLogicalEditor, cmdBatchRename, 0, cmdInsertTime, cmdRemoveTime, 0, cmdReConform, 0, cmdDuplicate, cmdDelete, cmdRippleDelete }); break;
        case 2:
            add ({ cmdAddTrack, cmdDuplicateTrack, cmdRenameTrack, cmdRemoveTrack, 0, cmdExportTrackArchive, cmdImportTrackArchive, 0, cmdTrackUp, cmdTrackDown, 0, cmdArm, cmdClearAutomation, 0, cmdRefTrack, cmdRefAB, 0, cmdAddPlugin, cmdAddMasterPlugin, 0, cmdAutoDuck, cmdLevelTrack });
            m.addSeparator();
            m.addSubMenu (TRANS ("Snapshot del mixer"), buildSnapshotMenu());
            m.addSubMenu (TRANS ("Preset di traccia"), buildPresetMenu());
            break;
        case 3: add ({ cmdToolSelect, cmdToolRazor, cmdToolSlip, cmdToolStretch, cmdToolRange, cmdToolMute, cmdToolErase, cmdToolComp, cmdToolWarp, cmdToolEnvelope, cmdToolScrub, cmdToolHand, cmdToolZoom, cmdToolAuto }); break;
        case 4:
        {
            add ({ cmdAddMarker, cmdCycleMarker, cmdPrevMarker, cmdNextMarker, cmdExportMarkers, cmdDetectCuts });
            const auto& marks = project->getSession().markers;
            if (! marks.empty()) m.addSeparator();
            for (size_t i = 0; i < marks.size() && i < 60; ++i)
                m.addItem (1000 + (int) i, marks[i].name + "   " + project->formatTc ((double) marks[i].pos / project->getSampleRate()));
            break;
        }
        case 5: add ({ cmdAdrWindow, 0, cmdAdrImport, cmdAdrImportTakes, cmdAdrAddCue, 0, cmdAdrPrevCue, cmdAdrNextCue, cmdAdrRecord, 0, cmdAdrExportCsv, cmdAdrExportPT, cmdAdrExportBwf, cmdAdrCueSheet, 0, cmdScriptReader, cmdCueMix, cmdDirectorMix, 0, cmdSessionSettings }); break;
        case 6: add ({ cmdPlay, cmdPause, cmdRecord, cmdMonitor, cmdPdc, cmdReturnToStart, 0, cmdHome, cmdEnd, 0, cmdLoop, cmdLoopFromSel, 0, cmdNudgeL, cmdNudgeR, cmdNudgeLBig, cmdNudgeRBig, 0, cmdMtc, cmdSurface }); break;
        case 8:
        {
            add ({ cmdManual, cmdManualOther, 0, cmdWorkflow, cmdShortcuts, cmdKeyEditor, 0, cmdLicense, cmdEula, cmdThirdParty });
            m.addSeparator();
            juce::PopupMenu langs;
            langActions.clear();
            for (auto& l : lang::languages())
            {
                langs.addItem (32000 + (int) langActions.size(), l.name, true, lang::savedCode() == l.code);
                langActions.push_back (l.code);
            }
            m.addSubMenu (TRANS ("Lingua / Language"), langs);
            break;
        }
        case 7:
            add ({ cmdSnap, cmdFollow, cmdInfoLine, cmdNotes, 0, cmdZoomIn, cmdZoomOut, cmdZoomFit, 0, cmdTaller, cmdShorter, cmdFitTracks, 0, cmdRulerTc, cmdShowVideo, cmdDetachVideo, cmdMirrorVideo, cmdMixer });
            m.addSeparator();
            m.addSubMenu (TRANS ("Tema"), buildThemeMenu());
            m.addSubMenu (TRANS ("Layout"), buildLayoutMenu());
            m.addSubMenu (TRANS ("Preset di vista e visibilita' delle tracce"), buildViewMenu());
            break;
        default: break;
    }
    return m;
}

//==============================================================================
void MainComponent::freezeTracks (const std::vector<int>& ids)
{
    if (engine.isRecording()) return;
    engine.stop();   // il rendering usa gli stessi plug-in del motore: il trasporto deve essere fermo
    const auto folder = project->mediaFolder ("Elaborati");
    juce::Component::SafePointer<MainComponent> safe (this);
    for (int id : ids)
    {
        const auto* t = project->findTrack (id);
        if (t == nullptr) continue;
        if (t->frozen != nullptr) { project->unfreezeTrack (id); continue; }
        project->freezeTrack (id, folder, [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); });
    }
}

void MainComponent::crossfadeDialog()
{
    // i due primi clip selezionati della stessa traccia, in ordine di posizione
    std::vector<std::pair<int64_t, int64_t>> order;   // (start, id)
    int track = -2;
    for (auto id : project->selection)
    {
        int ti = -1;
        if (const auto* c = project->findClip (id, &ti)) { if (track == -2) track = ti; if (ti == track) order.emplace_back (c->start, id); }
    }
    std::sort (order.begin(), order.end());
    if (order.size() < 2) { showError (TRANS ("Seleziona due clip vicini sulla stessa traccia.")); return; }
    const int64_t a = order[0].second, b = order[1].second;
    auto* aw = new juce::AlertWindow (TRANS ("Crossfade"), TRANS ("Crea o modifica il crossfade tra i primi due clip selezionati. Serve audio disponibile oltre i bordi di entrambi."), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("len", "30", TRANS ("Durata (ms)"));
    aw->addComboBox ("shape", { TRANS ("Automatica"), TRANS ("Lineare (stesso materiale)"), TRANS ("Potenza costante (materiale diverso)") }, TRANS ("Forma"));
    aw->addButton (TRANS ("Applica"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, a, b] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        const double ms = juce::jlimit (1.0, 2000.0, aw->getTextEditorContents ("len").replaceCharacter (',', '.').getDoubleValue());
        if (! safe->project->makeCrossfade (a, b, ms / 1000.0, aw->getComboBoxComponent ("shape")->getSelectedItemIndex()))
            safe->showError (TRANS ("Non si puo' creare il crossfade: manca audio oltre il bordo di uno dei due clip, o la traccia e' bloccata."));
    }), true);
}

void MainComponent::exportPackageDialog (bool tracksOnly)
{
    if (! requireLicense()) return;
    std::vector<int> ids;
    if (tracksOnly)
    {
        ids = project->selectedTracks();
        if (ids.empty()) { showError (TRANS ("Seleziona almeno una traccia.")); return; }
    }
    const auto base = (project->getFile() == juce::File() ? juce::String (TRANS ("Sessione")) : project->getFile().getFileNameWithoutExtension()) + (tracksOnly ? "_tracce" : "_pacchetto");
    chooser = std::make_unique<juce::FileChooser> (tracksOnly ? TRANS ("Salva l'archivio delle tracce") : TRANS ("Salva il pacchetto della sessione"),
                                                   juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (base).withFileExtension ("zip"), "*.zip");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, ids, tracksOnly] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        f = f.withFileExtension ("zip");
        safe->project->exportPackage (f, ids, [safe, f, tracksOnly] (juce::String err)
        {
            if (safe == nullptr) return;
            if (err.isNotEmpty()) { safe->showError (err); return; }
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, tracksOnly ? TRANS ("Archivio delle tracce") : TRANS ("Pacchetto della sessione"),
                                                    TRANS ("Creato ") + f.getFullPathName() + TRANS (". Dentro ci sono la sessione e tutti i file audio: si estrae e si apre il file session.adb."));
        });
    });
}

void MainComponent::importTrackArchiveDialog()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Importa un archivio di tracce"), juce::File(), "*.zip");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || ! f.existsAsFile()) return;
        const auto dest = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("ADR Dub Studio").getChildFile ("Archivi").getChildFile (f.getFileNameWithoutExtension());
        safe->project->importTrackArchive (f, dest.getNonexistentSibling(), [safe] (juce::String err)
        {
            if (safe != nullptr && err.isNotEmpty()) safe->showError (err);
        });
    });
}

void MainComponent::silenceDialog()
{
    std::vector<int64_t> ids (project->selection.begin(), project->selection.end());
    if (ids.empty()) { showError (TRANS ("Seleziona almeno un clip.")); return; }
    auto* aw = new juce::AlertWindow (TRANS ("Rileva / elimina i silenzi"), TRANS ("Cerca nei clip selezionati le pause e le divide o le toglie."), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("thr", "-40", TRANS ("Soglia del silenzio (dB)"));
    aw->addTextEditor ("min", "300", TRANS ("Pausa minima (ms)"));
    aw->addTextEditor ("pad", "50", TRANS ("Margine intorno al suono (ms)"));
    aw->addComboBox ("mode", { TRANS ("Elimina i silenzi (Strip Silence)"), TRANS ("Dividi soltanto, senza eliminare (Detect Silence)") }, TRANS ("Azione"));
    aw->addButton (TRANS ("Applica"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, ids] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        auto num = [aw] (const char* id) { return aw->getTextEditorContents (id).replaceCharacter (',', '.').getDoubleValue(); };
        const bool strip = aw->getComboBoxComponent ("mode")->getSelectedItemIndex() == 0;
        const int n = safe->project->stripSilence (ids, (float) juce::jlimit (-90.0, -5.0, num ("thr")), juce::jlimit (0.05, 10.0, num ("min") / 1000.0), juce::jlimit (0.0, 2.0, num ("pad") / 1000.0), strip);
        if (n == 0) safe->showError (TRANS ("Non ho trovato silenzi da togliere con queste impostazioni (prova una soglia piu' alta o una pausa piu' breve)."));
    }), true);
}

void MainComponent::processSelected (int op)
{
    std::vector<int64_t> ids (project->selection.begin(), project->selection.end());
    if (ids.empty()) { showError (TRANS ("Seleziona almeno un clip.")); return; }
    const auto folder = project->mediaFolder ("Elaborati");
    juce::Component::SafePointer<MainComponent> safe (this);
    auto report = [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); };
    if (op == 24)
    {
        auto* aw = new juce::AlertWindow (TRANS ("Normalizza al loudness"), TRANS ("Regola il guadagno di ogni clip selezionato per raggiungere il loudness integrato scelto."), juce::MessageBoxIconType::NoIcon);
        aw->addTextEditor ("lufs", "-23", TRANS ("Loudness obiettivo (LUFS)"));
        aw->addComboBox ("mode", { TRANS ("Tutto il clip"), TRANS ("Solo il parlato (dialogue-gated)") }, TRANS ("Misura"));
        aw->addButton (TRANS ("Applica"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, ids, folder, report] (int r)
        {
            if (r != 1 || safe == nullptr) return;
            const double target = juce::jlimit (-60.0, 0.0, aw->getTextEditorContents ("lufs").replaceCharacter (',', '.').getDoubleValue());
            const bool dialogue = aw->getComboBoxComponent ("mode")->getSelectedItemIndex() == 1;
            safe->project->processClips (ids, dialogue ? (int) tools::Op::NormalizeDialogueLufs : (int) tools::Op::NormalizeLufs, target, folder, report);
        }), true);
        return;
    }
    const auto toolOp = op == 21 ? tools::Op::InvertPolarity : (op == 22 ? tools::Op::Reverse : tools::Op::RemoveDc);
    project->processClips (ids, (int) toolOp, 0.0, folder, report);
}

void MainComponent::joinSelected()
{
    std::vector<int64_t> ids (project->selection.begin(), project->selection.end());
    if (project->joinableGroups (project->selection) == 0) { showError (TRANS ("Seleziona almeno due clip sulla stessa traccia (i clip silenziati non si uniscono).")); return; }
    const auto folder = project->mediaFolder ("Elaborati");
    juce::Component::SafePointer<MainComponent> safe (this);
    project->joinClips (ids, folder, [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); });
}

void MainComponent::timeStretchSelected (bool toCue)
{
    std::vector<int64_t> ids (project->selection.begin(), project->selection.end());
    if (ids.empty()) { showError (TRANS ("Seleziona almeno un clip.")); return; }
    const auto folder = project->mediaFolder ("Elaborati");
    juce::Component::SafePointer<MainComponent> safe (this);
    auto report = [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); };

    if (toCue)
    {
        // ogni clip di un cue ADR viene portato alla durata del suo cue
        int n = 0;
        for (auto id : ids)
        {
            const auto* c = project->findClip (id);
            const auto* cue = c != nullptr && c->cueId != 0 ? project->findCue (c->cueId) : nullptr;
            if (cue == nullptr || c->length <= 0) continue;
            const double ratio = (double) (cue->outPos - cue->inPos) / (double) c->length;
            if (ratio < 0.25 || ratio > 4.0) { report (TRANS ("La durata del cue ") + juce::String (cue->number) + TRANS (" e' troppo diversa dal take (oltre 4 volte).")); continue; }
            project->stretchClip (id, ratio, true, folder, report);
            ++n;
        }
        if (n == 0) report (TRANS ("Seleziona un clip collegato a un cue ADR."));
        return;
    }

    auto* aw = new juce::AlertWindow (TRANS ("Time-stretch"), TRANS ("Cambia la durata dei clip selezionati. Sopra 100% i clip diventano piu' lunghi (piu' lenti)."), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("pct", "100", TRANS ("Durata finale (% dell'originale, da 25 a 400)"));
    aw->addComboBox ("mode", { TRANS ("Mantieni il tono (voce, dialoghi)"), TRANS ("Cambia anche il tono (come un nastro)") }, TRANS ("Modo"));
    aw->addButton (TRANS ("Applica"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, ids, folder, report] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        const double pct = aw->getTextEditorContents ("pct").replaceCharacter (',', '.').getDoubleValue();
        if (pct < 25.0 || pct > 400.0) { safe->showError (TRANS ("Scrivi una percentuale tra 25 e 400.")); return; }
        if (std::abs (pct - 100.0) < 0.05) return;
        const bool keepPitch = aw->getComboBoxComponent ("mode")->getSelectedItemIndex() == 0;
        for (auto id : ids) safe->project->stretchClip (id, pct / 100.0, keepPitch, folder, report);
    }), true);
}

//==============================================================================
// ADR
//==============================================================================
void MainComponent::showAdrWindow()
{
    if (adrWindow != nullptr) { adrWindow->toFront (true); return; }

    AdrPanel::Actions a;
    a.importFile     = [this] { importAdrDialog(); };
    a.addCue         = [this] { addAdrCue(); };
    a.exportCsv      = [this] { exportAdrCsv(); };
    a.exportProTools = [this] { exportAdrProTools(); };
    a.exportBwf      = [this] { exportAdrBwf(); };
    a.settings       = [this] { showSessionSettings(); };
    a.stopRecording  = [this] { if (adrRecCue != 0) finishRecording(); };
    a.recordCue      = [this] (int id) { recordAdrCue (id); };
    a.goToCue        = [this] (int id) { goToAdrCue (id); };
    a.isRecording    = [this] { return adrRecCue != 0; };
    a.auditionTake   = [this] (int cue, int take) { auditionTake (cue, take); };
    a.stopAudition   = [this] { endAudition(); };
    a.auditionOriginal = [this] (int cue) { auditionOriginal (cue); };
    a.isAuditioning  = [this] { return engine.getAuditionClip() != 0; };

    juce::Component::SafePointer<MainComponent> safe (this);
    adrWindow = std::make_unique<AdrWindow> ([safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->adrPanel = nullptr; safe->adrWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    auto panel = std::make_unique<AdrPanel> (*project, a);
    adrPanel = panel.get();
    adrWindow->setContentOwned (panel.release(), false);
    adrWindow->addKeyListener (commandManager.getKeyMappings());
    adrWindow->setSize (1060, 640);
    adrWindow->centreAroundComponent (this, 1060, 640);
    adrWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

int MainComponent::cueAtPlayhead() const
{
    const double rate = project->getSampleRate();
    return adrCueAt (project->getSession().cues, engine.getPosition() - engine.getPdcLatency(), (int64_t) ((project->adrBeeps > 0 ? project->adrBeeps : 3) * rate));
}

void MainComponent::updateAdrViewer()
{
    VideoViewer::AdrInfo info;
    // in riproduzione (non in registrazione o in ascolto di un take) il testo segue la testina, come un sottotitolo; da fermo resta il cue selezionato
    const bool follow = engine.isPlaying() && adrRecCue == 0 && engine.getAuditionClip() == 0;
    const int cueId = follow ? cueAtPlayhead() : project->selectedCueId;
    if (cueId == 0 && ! project->getSession().cues.empty())
        info.active = true;   // tra una battuta e l'altra (o senza cue scelto) la striscia resta, vuota: il video non cambia dimensione tra play e stop
    if (const auto* c = project->findCue (cueId))
    {
        const double rate = project->getSampleRate();
        info.active = true;
        info.recording = adrRecCue == c->id;
        info.streamer = project->adrStreamer;
        info.countdown = project->adrBeeps > 0 ? project->adrBeeps : 3;
        info.inSec = (double) c->inPos / rate;
        info.outSec = (double) c->outPos / rate;
        const int ov = project->adrOverlay;   // cosa mostrare sopra il video (Impostazioni sessione)
        juce::StringArray parts;
        if (ov & 1) parts.add (TRANS ("ADR #") + juce::String (c->number));
        if (ov & 2) parts.add (c->character.toUpperCase());
        if ((ov & 4) && c->scene.isNotEmpty()) parts.add (TRANS ("Scena ") + c->scene);
        if (ov & 8) parts.add (project->formatTc (info.inSec) + " - " + project->formatTc (info.outSec));
        if (info.recording) parts.add (TRANS ("REGISTRAZIONE"));
        info.title = parts.joinIntoString ("   ");
        info.dialogue = (ov & 16) ? c->dialogue : juce::String();
        info.dialogueSize = project->adrDialogueSize;
    }
    const auto key = juce::String (info.active ? 1 : 0) + info.title + info.dialogue + juce::String (info.streamer ? 1 : 0) + juce::String (info.dialogueSize) + juce::String (info.inSec) + juce::String (info.outSec);
    if (key == adrViewerKey) return;
    adrViewerKey = key;
    viewer.setAdr (info);
    if (mirrorViewer != nullptr) mirrorViewer->setAdr (info);
}

void MainComponent::goToAdrCue (int cueId)
{
    const auto* c = project->findCue (cueId);
    if (c == nullptr) return;
    project->selectedCueId = cueId;
    project->sendChangeMessage();
    if (engine.isRecording()) return;
    if (engine.getAuditionClip() != 0) endAudition();
    const double rate = project->getSampleRate();
    const int64_t from = c->inPos - (int64_t) (project->adrPreRoll * rate);
    engine.setPosition (from);
    timeline->showRange (from, c->outPos + (int64_t) (project->adrPostRoll * rate));   // il cue scelto compare nella timeline
    timeline->repaint();
}

void MainComponent::auditionTake (int cueId, int takeNo)
{
    if (engine.isRecording()) return;
    const Clip* found = nullptr;
    for (auto& t : project->getSession().tracks)
        for (auto& c : t.clips)
            if (c.cueId == cueId && c.takeNo == takeNo) found = &c;
    if (found == nullptr) return;

    const double rate = project->getSampleRate();
    const int64_t id = found->id, start = juce::jmax<int64_t> (0, found->start - (int64_t) (0.7 * rate));
    engine.stop();
    engine.setAuditionClip (id);
    auditionStop = found->end() + (int64_t) (0.3 * rate);
    engine.setPosition (start);
    timeline->showRange (found->start, found->end());
    mixer->resetPeaks();
    engine.play();
    if (adrPanel != nullptr) adrPanel->refresh();
}

void MainComponent::auditionOriginal (int cueId)
{
    if (engine.isRecording()) return;
    const auto* cue = project->findCue (cueId);
    if (cue == nullptr) return;
    const double rate = project->getSampleRate();
    engine.stop();
    engine.setAuditionClip (-1);   // tutto tranne i take ADR
    auditionStop = cue->outPos + (int64_t) (0.3 * rate);
    engine.setPosition (juce::jmax<int64_t> (0, cue->inPos - (int64_t) (1.0 * rate)));
    timeline->showRange (cue->inPos, cue->outPos);
    mixer->resetPeaks();
    engine.play();
    if (adrPanel != nullptr) adrPanel->refresh();
}

void MainComponent::endAudition()
{
    engine.stop();
    engine.setAuditionClip (0);
    if (adrPanel != nullptr) adrPanel->refresh();
}

void MainComponent::addAdrCue()
{
    AdrCue c;
    const double rate = project->getSampleRate();
    if (engine.getLoopEnd() > engine.getLoopStart()) { c.inPos = engine.getLoopStart(); c.outPos = engine.getLoopEnd(); }
    else { c.inPos = engine.getPosition(); c.outPos = c.inPos + (int64_t) (4.0 * rate); }
    c.character = TRANS ("Personaggio");
    const int id = project->addCue (c);
    project->selectedCueId = id;
    project->sendChangeMessage();
    showAdrWindow();
}

void MainComponent::importAdrDialog()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Importa cue ADR (Pro Tools, EDL, CSV/TSV, SRT)"), juce::File(), "*.txt;*.csv;*.tsv;*.edl;*.tab;*.srt;*.vtt");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        safe->importAdrFile (f);
    });
}

/** Legge un file di cue (scelto dal dialogo o trascinato sulle tracce) e mostra il dialogo di importazione. */
void MainComponent::importAdrFile (const juce::File& f)
{
    juce::Component::SafePointer<MainComponent> safe (this);
    {
    const auto result = adr::parse (f.loadFileAsString());
    if (result.cues.empty())
    {
        safe->showError (TRANS ("Non ho trovato cue in questo file.\n\nFormati letti: testo Session Info di Pro Tools (elenco marker), EDL CMX3600 con locatori o commenti (anche Nuendo), "
                         "tabelle CSV/TSV con una colonna di timecode (Nuendo, Fairlight, Resolve, report ADR) e sottotitoli SRT / WebVTT."));
        return;
    }
    auto* dlg = new AdrImportDialog (*safe->project, result, [safe, result, folder = f.getParentDirectory()] (const AdrImportDialog::Values& v)
    {
        if (safe == nullptr) return;
        auto& p = *safe->project;
        p.tcFormat = v.tcFormat;
        p.tcStartSec = v.tcStart;
        juce::StringArray warnings;
        auto cues = adr::toCues (result, p, p.getSampleRate(), v.defaultDuration, warnings);
        const auto firstPos = cues.empty() ? int64_t (0) : cues.front().inPos;
        if (v.makeMarkers)
            for (auto& c : cues)
            {
                auto name = (c.character + " " + c.scene).trim();
                if (name.isEmpty()) name = c.dialogue.replaceCharacters ("\r\n", "  ").trim().substring (0, 60);
                if (name.isEmpty()) name = "Cue " + juce::String (c.number);
                p.addMarker (c.inPos, name);
            }
        if (! v.importCues)
        {
            juce::String msg = TRANS ("Importati ") + juce::String ((int) cues.size()) + TRANS (" marker.");
            if (warnings.size() > 0) msg << "\n\n" << warnings.joinIntoString ("\n");
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Importazione ADR"), msg);
            return;
        }
        if (v.makeTracks) { const int n = dub::createCharacterTracks (p, cues); if (n > 0) warnings.add (juce::String (n) + TRANS (" tracce Dialoghi create (una per personaggio).")); }
        p.addCues (cues, v.replace);
        if (! p.getSession().cues.empty()) { p.selectedCueId = p.getSession().cues.front().id; p.sendChangeMessage(); }
        (void) firstPos;
        safe->showAdrWindow();
        juce::String msg = TRANS ("Importati ") + juce::String ((int) cues.size()) + TRANS (" cue.");
        if (warnings.size() > 0) msg << "\n\n" << warnings.joinIntoString ("\n");
        safe->importTakesFrom (folder, true, msg);   // se vicino al file ci sono take registrate, si propone di importarle
    });
    dlg->setSize (560, 536);
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (dlg);
    lo.dialogTitle = TRANS ("Importa cue ADR");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = safe.getComponent();
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    lo.launchAsync();
    }
}

void MainComponent::importTakesDialog()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Cartella con le take registrate"), juce::File(), "");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& fc)
    {
        auto d = fc.getResult();
        if (safe != nullptr && d.isDirectory()) safe->importTakesFrom (d, false, {});
    });
}

/** Cerca le take registrate (file "Cue012_Marco_Take2_BEST.wav" e simili) nella cartella e sotto, e le importa sui cue della sessione. */
void MainComponent::importTakesFrom (const juce::File& folder, bool askFirst, const juce::String& intro)
{
    int dups = 0;
    const auto found = takes::scan (project->getFormats(), folder, dups);
    const int matching = takes::countMatches (*project, found);
    auto info = [this] (const juce::String& text)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Importazione ADR"), text);
    };
    if (matching == 0)
    {
        if (! askFirst) info (TRANS ("Non ho trovato take registrate per i cue della sessione in ") + folder.getFullPathName()
                              + TRANS (".\n\nCerco file audio con il numero del cue nel nome, per esempio Cue012_Marco_Take2_BEST.wav o 12_Marco_T2.wav."));
        else if (intro.isNotEmpty()) info (intro);
        return;
    }

    auto run = [safe = juce::Component::SafePointer<MainComponent> (this), found, dups, intro, folder]
    {
        if (safe == nullptr) return;
        auto& p = *safe->project;
        auto pl = std::make_shared<takes::Plan> (takes::plan (p, found));
        p.importTakes (pl->items, [safe, pl, dups, intro] (juce::StringArray errors, int imported)
        {
            if (safe == nullptr) return;
            juce::String msg = intro.isNotEmpty() ? intro + "\n\n" : juce::String();
            msg << imported << TRANS (" take importate su ") << pl->cues << TRANS (" cue. Le take indicate come BEST sono quelle attive.");
            if (dups > 0) msg << "\n" << dups << TRANS (" file uguali in altre cartelle sono stati ignorati.");
            for (auto& n : pl->notes) msg << "\n" << n;
            for (auto& e : errors) msg << "\n" << e;
            safe->showAdrWindow();
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Importazione ADR"), msg);
        });
    };

    if (! askFirst) { run(); return; }
    juce::String q = intro.isNotEmpty() ? intro + "\n\n" : juce::String();
    q << TRANS ("Ho trovato ") << matching << TRANS (" take registrate per questi cue in ") << folder.getFileName() << TRANS (". Le importo?");
    juce::NativeMessageBox::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle (TRANS ("Importazione ADR"))
                                           .withMessage (q).withButton (TRANS ("Importa le take")).withButton (TRANS ("No")),
                                       [run] (int r) { if (r == 0) run(); });   // 0 = primo pulsante
}

void MainComponent::recordAdrCue (int cueId)
{
    if (engine.isRecording()) return;
    if (engine.getAuditionClip() != 0) endAudition();
    const auto* cue = project->findCue (cueId);
    if (cue == nullptr) { showError (TRANS ("Seleziona un cue nell'elenco ADR.")); return; }

    int trackId = project->findTrack (project->adrTrackId) != nullptr ? project->adrTrackId : project->selectedTrackId;
    if (const int forCharacter = dub::trackForCue (*project, *cue); forCharacter >= 0 && project->findTrack (project->adrTrackId) == nullptr) trackId = forCharacter;   // traccia del personaggio, se non ne hai scelta una a mano
    if (project->findTrack (trackId) == nullptr) { showError (TRANS ("Crea o seleziona la traccia su cui registrare l'ADR.")); return; }
    if (! engine.ensureInput())
    {
        showError (TRANS ("Non riesco ad aprire un ingresso audio.\n\nControlla che il microfono sia consentito in Impostazioni di Sistema > Privacy e sicurezza > Microfono, "
                   "e scegli l'ingresso in File > Impostazioni audio."));
        return;
    }

    // si registra solo sulla traccia ADR
    for (auto& t : project->getSession().tracks) t.live->armed = (t.id == trackId);
    project->liveChanged();

    const double rate = project->getSampleRate();
    const int64_t in = cue->inPos, out = cue->outPos;
    const int64_t start = juce::jmax<int64_t> (0, in - (int64_t) (project->adrPreRoll * rate));
    const int64_t latency = engine.recordLatency();
    const int64_t punchIn = in - (int64_t) (0.5 * rate);
    const int64_t punchOut = out + (int64_t) (0.5 * rate) + latency;   // la voce arriva al disco con 'latency' campioni di ritardo

    const auto beeps = adrBeepPositions (in, start, project->adrBeeps, rate);
    if (project->getSession().video != nullptr && ! viewerVisible)   // il conto alla rovescia e la barra del cue stanno sotto il video
    {
        viewerVisible = true;
        videoBtn.setToggleState (true, juce::dontSendNotification);
        layoutAll();
    }

    const auto* track = project->findTrack (trackId);
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    const auto session = project->getFile() == juce::File() ? juce::String (TRANS ("Sessione")) : project->getFile().getFileNameWithoutExtension();
    const std::vector<TakeSpec> specs { { trackId,
        recordingsFolder (*project).getChildFile (juce::File::createLegalFileName (session + "_ADR" + juce::String (cue->number) + "_" + track->name + "_" + stamp) + ".wav"),
        track->live->inputMode.load() } };

    engine.setPosition (start);
    const auto err = engine.startRecording (specs);
    if (err.isNotEmpty()) { showError (err); return; }
    engine.setPunch (punchIn, punchOut);
    engine.setBeeps (beeps);
    adrRecCue = cueId;
    adrRecStop = punchOut + (int64_t) (project->adrPostRoll * rate);
    engine.setExcludeTakes (true);   // l'attore sente la guida e l'audio originale, non i take gia' registrati
    project->selectedCueId = cueId;
    updateAdrViewer();
    engine.play();
    repaint();
    if (adrPanel != nullptr) adrPanel->refresh();
}

//==============================================================================
namespace
{
juce::String csvField (const juce::String& s) { return "\"" + s.replace ("\"", "\"\"").replaceCharacters ("\r\n", "  ") + "\""; }
}

juce::String MainComponent::reconformRun (const juce::File& oldEdl, const juce::File& newEdl, bool markers, bool saveVersion, bool apply)
{
    if (! oldEdl.existsAsFile() || ! newEdl.existsAsFile()) return TRANS ("Scegli i due file EDL: quello del vecchio montaggio e quello del nuovo.");
    const auto po = conform::parseEdl (oldEdl.loadFileAsString(), project->tcFormat), pn = conform::parseEdl (newEdl.loadFileAsString(), project->tcFormat);
    juce::String out;
    for (auto& w : po.warnings) out << TRANS ("VECCHIO EDL: ") << w << "\n";
    for (auto& w : pn.warnings) out << TRANS ("NUOVO EDL: ") << w << "\n";
    if (po.events.empty() || pn.events.empty()) return out + TRANS ("\nUno dei due EDL non contiene eventi utilizzabili: niente da fare.");

    auto map = conform::buildMap (po.events, pn.events);
    for (auto& w : map.warnings) out << w << "\n";
    if (map.segments.empty()) return out;

    if (apply && saveVersion && project->getFile() != juce::File())
    {
        juce::String err;
        const auto v = versions::save (*project, TRANS ("prima del ReConform"), err);
        if (v == juce::File()) return out + TRANS ("\nNon sono riuscito a salvare la versione di sicurezza (") + err + TRANS ("): non applico nulla.");
        out << TRANS ("Versione di sicurezza salvata: ") << v.getFileName() << "\n";
    }
    const auto plan = conform::makePlan (map, project->tcStartSec, project->getSampleRate(), markers);
    const auto st = project->conform (plan, apply);
    if (! out.isEmpty()) out << "\n";
    out << conform::describe (map, st, project->getSampleRate()) << "\n\n"
        << (apply ? TRANS ("FATTO. Per tornare indietro: Modifica > Annulla.\nOra importa il video del nuovo montaggio (File > Importa video) e controlla la sincronia.")
                  : TRANS ("Questa e' solo un'anteprima: la sessione non e' cambiata. Premi Applica per eseguire."));
    if (apply) { timeline->repaint(); adrViewerKey.clear(); }
    return out;
}

namespace
{
/** Finestra del ReConform: due EDL, opzioni, anteprima e applicazione. */
class ReconformPanel : public juce::Component
{
public:
    using Runner = std::function<juce::String (const juce::File&, const juce::File&, bool, bool, bool)>;
    explicit ReconformPanel (Runner r, bool canSaveVersion) : run (std::move (r))
    {
        for (auto* l : { &oldLbl, &newLbl }) { l->setFont (font (12.0f, true)); l->setColour (juce::Label::textColourId, dim); addAndMakeVisible (*l); }
        oldLbl.setText (TRANS ("EDL DEL VECCHIO MONTAGGIO"), juce::dontSendNotification);
        newLbl.setText (TRANS ("EDL DEL NUOVO MONTAGGIO"), juce::dontSendNotification);
        for (auto* p : { &oldPath, &newPath }) { p->setReadOnly (true); p->setTextToShowWhenEmpty (TRANS ("(nessun file)"), dim); addAndMakeVisible (*p); }
        for (auto* b : { &oldBtn, &newBtn, &previewBtn, &applyBtn, &closeBtn }) addAndMakeVisible (*b);
        addAndMakeVisible (markers);
        addAndMakeVisible (saveVersion);
        markers.setToggleState (true, juce::dontSendNotification);
        saveVersion.setToggleState (canSaveVersion, juce::dontSendNotification);
        saveVersion.setEnabled (canSaveVersion);
        report.setMultiLine (true);
        report.setReadOnly (true);
        report.setFont (font (12.5f));
        report.setText (TRANS ("Scegli l'EDL del montaggio su cui hai lavorato fin qui e quello del nuovo montaggio (stessi nomi di bobina), poi premi Anteprima.\n\n"
                        "Audio, cue e marker vengono spostati dove si trova ora lo stesso materiale video. Il materiale tolto viene tagliato, i cue che cadono li' diventano \"Da rifare\", "
                        "il materiale nuovo resta senza audio. Il timecode degli EDL si legge nel formato della sessione."), false);
        addAndMakeVisible (report);
        applyBtn.setEnabled (false);
        oldBtn.onClick = [this] { choose (oldFile, oldPath); };
        newBtn.onClick = [this] { choose (newFile, newPath); };
        previewBtn.onClick = [this] { report.setText (run (oldFile, newFile, markers.getToggleState(), false, false), false); applyBtn.setEnabled (oldFile.existsAsFile() && newFile.existsAsFile()); };
        applyBtn.onClick = [this]
        {
            report.setText (run (oldFile, newFile, markers.getToggleState(), saveVersion.getToggleState(), true), false);
            applyBtn.setEnabled (false);
        };
        closeBtn.onClick = [this] { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); };
    }
    void paint (juce::Graphics& g) override { g.fillAll (panel); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        auto row = [&r] (juce::Label& l, juce::TextEditor& t, juce::TextButton& b)
        {
            l.setBounds (r.removeFromTop (18));
            auto line = r.removeFromTop (28);
            b.setBounds (line.removeFromRight (100));
            line.removeFromRight (8);
            t.setBounds (line);
            r.removeFromTop (8);
        };
        row (oldLbl, oldPath, oldBtn);
        row (newLbl, newPath, newBtn);
        markers.setBounds (r.removeFromTop (24));
        saveVersion.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        auto bottom = r.removeFromBottom (34);
        r.removeFromBottom (8);
        report.setBounds (r);
        closeBtn.setBounds (bottom.removeFromRight (90));
        bottom.removeFromRight (8);
        applyBtn.setBounds (bottom.removeFromRight (100));
        bottom.removeFromRight (8);
        previewBtn.setBounds (bottom.removeFromRight (110));
    }

private:
    void choose (juce::File& target, juce::TextEditor& label)
    {
        chooser = std::make_shared<juce::FileChooser> (TRANS ("Scegli l'EDL (CMX3600)"), juce::File(), "*.edl;*.txt");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, &target, &label] (const juce::FileChooser& fc)
        {
            if (fc.getResult() == juce::File()) return;
            target = fc.getResult();
            label.setText (target.getFullPathName(), false);
            applyBtn.setEnabled (false);
        });
    }

    Runner run;
    juce::File oldFile, newFile;
    std::shared_ptr<juce::FileChooser> chooser;
    juce::Label oldLbl, newLbl;
    theme::TextBox oldPath, newPath, report;
    juce::TextButton oldBtn { TRANS ("Scegli...") }, newBtn { TRANS ("Scegli...") }, previewBtn { TRANS ("Anteprima") }, applyBtn { TRANS ("Applica") }, closeBtn { TRANS ("Chiudi") };
    juce::ToggleButton markers { TRANS ("Aggiungi un marker sul materiale nuovo (senza audio)") }, saveVersion { TRANS ("Salva prima una versione della sessione (consigliato)") };
};
} // namespace

void MainComponent::ensureSurface()
{
    if (surface != nullptr) return;
    surface = std::make_unique<surface::Surface> (*project, surface::Surface::Transport {
        [this] { if (! engine.isPlaying() && ! engine.isRecording()) toggleTransport(); },
        [this] { stopAll(); },
        [this] { if (engine.isRecording()) finishRecording(); else startRecording(); },
        // « » : con delle battute ADR nella sessione saltano alla battuta precedente/successiva, altrimenti al marker
        [this] { commandManager.invokeDirectly (project->getSession().cues.empty() ? cmdPrevMarker : cmdAdrPrevCue, false); refreshTransportFields (true); },
        [this] { commandManager.invokeDirectly (project->getSession().cues.empty() ? cmdNextMarker : cmdAdrNextCue, false); refreshTransportFields (true); },
        [this] (Track& t) { t.live->armed = ! t.live->armed.load(); if (t.live->armed.load()) engine.ensureInput(); project->liveChanged(); },
        [this] (int frames) { const auto step = (int64_t) (project->getSampleRate() / project->frameRate()) * frames; if (engine.isPlaying()) engine.setPosition (engine.getPosition() + step); else engine.scrubSnippet (engine.getPosition() + step); refreshTransportFields (true); },
        [this] { return engine.isPlaying(); },
        [this] { return engine.isRecording(); } });
}

void MainComponent::toggleSurfaceWindow()
{
    if (surfaceWindow != nullptr) { surfaceWindow.reset(); commandManager.commandStatusChanged(); return; }
    ensureSurface();
    juce::Component::SafePointer<MainComponent> safe (this);
    surfaceWindow = std::make_unique<BoothWindow> (TRANS ("Controller MIDI (mixer) - ADR Dub Studio"), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->surfaceWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    surfaceWindow->setContentOwned (new surface::Panel (*surface), false);
    surfaceWindow->setResizable (false, false);
    surfaceWindow->setSize (520, 300);
    surfaceWindow->centreAroundComponent (this, 520, 300);
    surfaceWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

void MainComponent::toggleMtcWindow()
{
    if (mtcWindow != nullptr) { mtcWindow.reset(); commandManager.commandStatusChanged(); return; }
    if (mtcSync == nullptr) mtcSync = std::make_unique<mtc::Sync> (engine, [this] { return project->tcStartSec; });
    juce::Component::SafePointer<MainComponent> safe (this);
    mtcWindow = std::make_unique<BoothWindow> (TRANS ("Sincronia esterna (MTC) - ADR Dub Studio"), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->mtcWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    mtcWindow->setContentOwned (new mtc::Panel (*mtcSync), false);
    mtcWindow->setResizable (false, false);
    mtcWindow->setSize (520, 330);
    mtcWindow->centreAroundComponent (this, 520, 330);
    mtcWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

namespace
{
/** Editor delle scorciatoie: salva le modifiche nelle preferenze quando si chiude. */
class KeyEditorPanel : public juce::Component
{
public:
    explicit KeyEditorPanel (juce::ApplicationCommandManager& cm) : manager (cm), editor (*cm.getKeyMappings(), true)
    {
        addAndMakeVisible (editor);
        addAndMakeVisible (resetBtn);
        resetBtn.onClick = [this]
        {
            manager.getKeyMappings()->resetToDefaultMappings();
            editor.parentHierarchyChanged();
            editor.resized();
            editor.repaint();
        };
        setSize (720, 560);
    }
    ~KeyEditorPanel() override
    {
        if (auto xml = manager.getKeyMappings()->createXml (true)) settings().setValue ("keymap", xml->toString());
        else settings().removeValue ("keymap");   // uguale alle predefinite
        settings().saveIfNeeded();
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto bottom = r.removeFromBottom (34);
        r.removeFromBottom (8);
        editor.setBounds (r);
        resetBtn.setBounds (bottom.removeFromRight (190));
    }

private:
    juce::ApplicationCommandManager& manager;
    juce::KeyMappingEditorComponent editor;
    juce::TextButton resetBtn { TRANS ("Ripristina le predefinite") };
};
} // namespace

void MainComponent::keyEditorDialog()
{
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (new KeyEditorPanel (commandManager));
    lo.dialogTitle = TRANS ("Scorciatoie da tastiera");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = true;
    lo.launchAsync();
}

/** Impostazioni: tutte le preferenze in un posto solo, divise per argomento. Ogni modifica vale subito e resta salvata. */
class SettingsPanel : public juce::Component
{
public:
    explicit SettingsPanel (MainComponent& m) : mc (m)
    {
        auto& p = *mc.project;
        auto save = [] (const char* key, const juce::var& v) { settings().setValue (key, v); settings().saveIfNeeded(); };

        // audio
        tabs.addTab (TRANS ("Audio"), theme::panel, new juce::AudioDeviceSelectorComponent (mc.engine.deviceManager, 0, 8, 0, 2, false, false, true, false), true);
        tabs.addTab (TRANS ("Scheda del direttore"), theme::panel, new SecondCardPanel (mc.engine.card2), true);

        // registrazione ed editing
        {
            auto* pp = new juce::PropertyPanel();
            auto* fi = new juce::SliderPropertyComponent (bind (p.takeFadeInMs, [this, save] (const juce::var& v) { mc.project->takeFadeInMs = (int) v; save ("takeFadeInMs", v); }), TRANS ("Fade-in (ms)"), 0.0, 2000.0, 5.0);
            auto* fo = new juce::SliderPropertyComponent (bind (p.takeFadeOutMs, [this, save] (const juce::var& v) { mc.project->takeFadeOutMs = (int) v; save ("takeFadeOutMs", v); }), TRANS ("Fade-out (ms)"), 0.0, 2000.0, 5.0);
            for (auto* c : { fi, fo }) c->setTooltip (TRANS ("Applicato a ogni take registrata o importata. 0 = come le dissolvenze automatiche."));
            {
                mc.engine.ensureInput();   // per elencare tutti gli ingressi della scheda
                const int n = juce::jmax (2, mc.engine.getNumInputChannels());
                juce::StringArray names; juce::Array<juce::var> modes;
                for (int k = 0; k < n; ++k) { names.add ("IN " + juce::String (k + 1)); modes.add (monoInput (k)); }
                for (int k = 0; k + 1 < n; k += 2) { names.add ("IN " + juce::String (k + 1) + "+" + juce::String (k + 2) + " " + TRANS ("(stereo)")); modes.add (stereoInput (k)); }
                const auto cur = decodeInput (mc.engine.defaultInput.load(), 0, 0);
                auto* in = new juce::ChoicePropertyComponent (bind (cur.b >= 0 ? stereoInput (cur.a) : monoInput (cur.a), [this, save] (const juce::var& v)
                {
                    mc.engine.defaultInput = (int) v;
                    save ("defaultInput", v);
                    mc.timeline->repaint();   // le tracce su "predefinito" mostrano il nuovo ingresso
                }), TRANS ("Ingresso predefinito"), names, modes);
                in->setTooltip (TRANS ("Le tracce impostate su \"Predefinito\" registrano da qui. Ogni traccia puo' scegliere il suo ingresso con il pulsante IN nell'intestazione."));
                auto* bitsC = new juce::ChoicePropertyComponent (bind (mc.engine.recBits.load(), [this, save] (const juce::var& v) { mc.engine.recBits = (int) v; save ("recBits", v); }),
                                                                 TRANS ("Profondita' dei file registrati"), juce::StringArray { "16 bit", "24 bit", "32 bit (float)" }, juce::Array<juce::var> { 16, 24, 32 });
                auto* rateC = new juce::ChoicePropertyComponent (bind (mc.engine.recRate.load(), [this, save] (const juce::var& v) { mc.engine.recRate = (int) v; save ("recRate", v); }),
                                                                 TRANS ("Frequenza dei file registrati"), juce::StringArray { TRANS ("Come la scheda audio"), "44,1 kHz", "48 kHz", "88,2 kHz", "96 kHz" }, juce::Array<juce::var> { 0, 44100, 48000, 88200, 96000 });
                rateC->setTooltip (TRANS ("Il microfono si registra sempre in mono. Se scegli una frequenza diversa da quella della scheda audio, il file viene convertito a fine registrazione."));
                pp->addSection (TRANS ("Ingresso di registrazione"), { in, bitsC, rateC });
            }
            pp->addSection (TRANS ("Dissolvenze delle take registrate o importate (0 = come le automatiche)"), { fi, fo });
            auto* af = new juce::SliderPropertyComponent (bind (p.autoFadeMs, [this, save] (const juce::var& v) { mc.project->autoFadeMs = (int) v; save ("autoFadeMs", v); }), TRANS ("Dissolvenze automatiche (ms, 0 = spente)"), 0.0, 100.0, 1.0);
            af->setTooltip (TRANS ("Ai bordi dei clip nuovi e dei tagli. 0 = spente."));
            pp->addSection (TRANS ("Editing"), {
                af,
                new juce::BooleanPropertyComponent (bind (p.snapZero, [this, save] (const juce::var& v) { mc.project->snapZero = (bool) v; save ("snapZero", v); }), TRANS ("Tagli sul passaggio per lo zero"), TRANS ("Attivo")) });
            pp->addSection (TRANS ("Trasporto"), {
                new juce::BooleanPropertyComponent (bind (mc.returnToStart, [this, save] (const juce::var& v) { mc.returnToStart = (bool) v; save ("returnToStart", v); }), TRANS ("Allo stop la testina torna al punto di partenza"), TRANS ("Attivo")),
                button (TRANS ("Sincronia esterna (MTC)"), TRANS ("Apri..."), [this] { mc.toggleMtcWindow(); }) });
            pp->addSection (TRANS ("Sessione aperta"), {
                button (TRANS ("Timecode, pre-roll e ADR"), TRANS ("Impostazioni sessione..."), [this] { mc.showSessionSettings(); }),
                button (TRANS ("Cuffie dell'attore e talkback"), TRANS ("Apri..."), [this] { mc.toggleCueWindow(); }) });
            tabs.addTab (TRANS ("Registrazione ed editing"), theme::panel, pp, true);
        }

        // aspetto
        {
            auto* pp = new juce::PropertyPanel();
            juce::StringArray names; juce::Array<juce::var> ids;
            for (auto& l : lang::languages()) { names.add (l.name); ids.add (juce::String (l.code)); }
            auto* langC = new juce::ChoicePropertyComponent (bind (lang::savedCode().isEmpty() ? juce::String ("it") : lang::savedCode(), [] (const juce::var& v)
            {
                lang::saveCode (v.toString());
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "ADR Dub Studio", lang::translateTo (v.toString(), TRANS ("Il cambio di lingua si applica al riavvio dell'app.")));
            }), TRANS ("Lingua"), names, ids);
            juce::StringArray tn; juce::Array<juce::var> tid;
            for (auto& t : ThemeManager::all()) { tn.add (t.name); tid.add (t.id); }
            auto* themeC = new juce::ChoicePropertyComponent (bind (ThemeManager::currentId(), [] (const juce::var& v) { ThemeManager::select (v.toString()); }), TRANS ("Tema"), tn, tid);
            juce::StringArray ln; juce::Array<juce::var> lid;
            for (int i = 0; i < (int) std::size (kLayouts); ++i) { ln.add (juce::translate (kLayouts[i].name)); lid.add (i); }
            auto* layoutC = new juce::ChoicePropertyComponent (bind (mc.layoutIndex, [this] (const juce::var& v) { mc.applyLayout ((int) v, true); }), TRANS ("Dimensioni (layout)"), ln, lid);
            pp->addSection (TRANS ("Interfaccia"), { langC, themeC, layoutC });

            struct Item { TimelineView::Control c; const char* label; };
            static const Item items[] = {
                { TimelineView::CtlLock, TRX ("Lock / Freeze (L)") }, { TimelineView::CtlRec, TRX ("Registra (R)") }, { TimelineView::CtlMute, TRX ("Mute (M)") }, { TimelineView::CtlSolo, TRX ("Solo (S)") },
                { TimelineView::CtlTrim, TRX ("Manopola del guadagno in ingresso") }, { TimelineView::CtlMeter, TRX ("Misuratore di livello") },
                { TimelineView::CtlAutomation, TRX ("Automazione (parametro e modo)") }, { TimelineView::CtlInput, TRX ("Ingresso di registrazione (IN)") } };
            juce::Array<juce::PropertyComponent*> ctl;
            for (auto& it : items)
                ctl.add (new juce::BooleanPropertyComponent (bind ((mc.timeline->getControlMask() & it.c) != 0, [this, c = it.c] (const juce::var& v)
                {
                    const int mask = mc.timeline->getControlMask();
                    mc.timeline->setControlMask ((bool) v ? (mask | c) : (mask & ~c));   // salva da solo (onControlsChanged)
                }), juce::translate (it.label), TRANS ("Visibile")));
            pp->addSection (TRANS ("Controlli nell'intestazione delle tracce"), ctl);
            tabs.addTab (TRANS ("Aspetto"), theme::panel, pp, true);
        }

        // tastiera
        {
            auto* pp = new juce::PropertyPanel();
            pp->addSection (TRANS ("Tastiera"), { button (TRANS ("Scorciatoie da tastiera"), TRANS ("Personalizza..."), [this] { mc.keyEditorDialog(); }) });
            tabs.addTab (TRANS ("Tastiera"), theme::panel, pp, true);
        }

        for (int i = 1; i < tabs.getNumTabs(); ++i) tabs.getTabContentComponent (i)->setLookAndFeel (&wideLabels);
        addAndMakeVisible (tabs);
        setSize (760, 560);
    }
    ~SettingsPanel() override
    {
        for (int i = 1; i < tabs.getNumTabs(); ++i) tabs.getTabContentComponent (i)->setLookAndFeel (nullptr);
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::panel); }
    void resized() override { tabs.setBounds (getLocalBounds().reduced (8)); }

    /** Per la verifica senza finestre: un'immagine per scheda (settings_0.png, ...). */
    void snapshotTabs (const juce::File& dir)
    {
        for (int i = 0; i < tabs.getNumTabs(); ++i)
        {
            tabs.setCurrentTabIndex (i);
            auto img = createComponentSnapshot (getLocalBounds(), true, 1.0f);
            const auto f = dir.getChildFile ("settings_" + juce::String (i) + ".png");
            f.deleteFile();
            if (auto os = f.createOutputStream()) juce::PNGImageFormat().writeImageToStream (img, *os);
        }
    }

private:
    struct Bound : juce::Value::Listener
    {
        juce::Value value;
        std::function<void (const juce::var&)> apply;
        void valueChanged (juce::Value& v) override { apply (v.getValue()); }
    };
    /** Un valore mostrato nella pagina: alla modifica chiama apply (che lo applica e lo salva). */
    juce::Value& bind (const juce::var& initial, std::function<void (const juce::var&)> apply)
    {
        auto b = std::make_unique<Bound>();
        b->value = initial;   // prima di ascoltare: il valore iniziale non e' una modifica
        b->apply = std::move (apply);
        b->value.addListener (b.get());
        bound.push_back (std::move (b));
        return bound.back()->value;
    }
    static juce::PropertyComponent* button (const juce::String& name, const juce::String& text, std::function<void()> fn)
    {
        struct B : juce::ButtonPropertyComponent
        {
            B (const juce::String& n, juce::String t, std::function<void()> f) : ButtonPropertyComponent (n, false), txt (std::move (t)), fn (std::move (f)) { refresh(); }
            void buttonClicked() override { fn(); }
            juce::String getButtonText() const override { return txt; }
            juce::String txt; std::function<void()> fn;
        };
        return new B (name, text, std::move (fn));
    }

    struct WideLabels : theme::StudioLookAndFeel   // etichette intere: la colonna dei nomi e' larga 330 px invece di 200
    {
        juce::Rectangle<int> getPropertyComponentContentPosition (juce::PropertyComponent& c) override
        {
            const int w = juce::jmin (330, c.getWidth() * 9 / 20);
            return { w, 1, c.getWidth() - w - 1, c.getHeight() - 3 };
        }
        juce::Font getTextButtonFont (juce::TextButton&, int) override { return theme::font (12.5f, true); }
    };

    MainComponent& mc;
    WideLabels wideLabels;
    std::vector<std::unique_ptr<Bound>> bound;   // prima delle schede: le schede (che usano i valori) si distruggono per prime
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
};

void MainComponent::snapshotSettings (const juce::File& dir)
{
    SettingsPanel p (*this);
    p.setVisible (true);
    p.snapshotTabs (dir);
}

void MainComponent::settingsDialog()
{
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (new SettingsPanel (*this));
    lo.dialogTitle = TRANS ("Impostazioni");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = true;
    lo.launchAsync();
}

void MainComponent::reconformDialog()
{
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* panel = new ReconformPanel ([safe] (const juce::File& a, const juce::File& b, bool m, bool v, bool apply) -> juce::String
    {
        return safe != nullptr ? safe->reconformRun (a, b, m, v, apply) : juce::String();
    }, project->getFile() != juce::File());
    panel->setSize (620, 520);
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (panel);
    lo.dialogTitle = TRANS ("ReConform: nuovo montaggio");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = true;
    lo.launchAsync();
}

void MainComponent::relinkMedia()
{
    if (! project->hasOfflineMedia()) { showError (TRANS ("Tutti i media della sessione sono presenti.")); return; }
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Scegli la cartella in cui cercare i file mancanti (si cerca anche nelle sottocartelle)"), juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& fc)
    {
        const auto folder = fc.getResult();
        if (safe == nullptr || folder == juce::File()) return;
        const juce::String videoName = safe->project->getSession().video == nullptr && safe->project->missingVideoPath.isNotEmpty() ? juce::File (safe->project->missingVideoPath).getFileName() : juce::String();
        safe->relinkJob = std::make_unique<RelinkJob> (safe->project->getFormats(), safe->project->getSession().cloneDetached(), folder, safe->project->getSampleRate(), videoName,
                                                       [safe] (relink::Result r)
        {
            juce::MessageManager::callAsync ([safe, r]
            {
                if (safe == nullptr) return;
                safe->relinkJob.reset();
                safe->project->replaceAssets (r.replacements);
                if (r.video != juce::File())
                {
                    safe->project->relinkVideo (r.video, [safe] (juce::String err) { if (safe != nullptr) { safe->timeline->repaint(); if (err.isNotEmpty()) safe->showError (err); } });
                }
                juce::String msg = juce::String (r.found) + (r.found == 1 ? TRANS (" file ricollegato") : TRANS (" file ricollegati")) + (r.video != juce::File() ? TRANS (" e il video") : juce::String()) + ".";
                if (! r.tooShort.isEmpty()) msg << TRANS ("\n\nTrovati ma troppo corti (non usati): ") << r.tooShort.joinIntoString (", ");
                if (! r.notFound.isEmpty()) msg << TRANS ("\n\nNon trovati: ") << r.notFound.joinIntoString (", ");
                safe->commandManager.commandStatusChanged();
                safe->timeline->repaint();
                juce::AlertWindow::showMessageBoxAsync (r.notFound.isEmpty() && r.tooShort.isEmpty() ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, TRANS ("Ricollega i media"), msg);
            });
        });
        safe->relinkJob->launchThread();
    });
}

void MainComponent::saveVersionDialog()
{
    if (project->getFile() == juce::File()) { showError (TRANS ("Salva prima la sessione: le versioni stanno in una cartella accanto al file.")); return; }
    auto* aw = new juce::AlertWindow (TRANS ("Salva una versione"), TRANS ("Copia numerata della sessione cosi' com'e' adesso, per poter tornare indietro (anche dopo aver chiuso il programma)."), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("note", "", TRANS ("Nota (facoltativa, per esempio \"prima del nuovo montaggio\")"));
    aw->addButton (TRANS ("Salva versione"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        juce::String err;
        const auto f = versions::save (*safe->project, aw->getTextEditorContents ("note"), err);
        if (f == juce::File()) safe->showError (err);
        else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Versione salvata"), f.getFileName() + TRANS ("\n\nSi ritrova in File > Versioni della sessione."));
    }), true);
}

namespace
{
/** Elenco delle versioni di una sessione con Apri ed Elimina. */
class VersionsPanel : public juce::Component, private juce::ListBoxModel
{
public:
    VersionsPanel (juce::File session, std::function<void (juce::File)> open) : sessionFile (std::move (session)), openFn (std::move (open))
    {
        list.setRowHeight (40);
        list.setColour (juce::ListBox::backgroundColourId, bg);
        list.setColour (juce::ListBox::outlineColourId, border);
        list.setOutlineThickness (1);
        addAndMakeVisible (list);
        addAndMakeVisible (openBtn);
        addAndMakeVisible (delBtn);
        openBtn.onClick = [this] { const int r = list.getSelectedRow(); if (r >= 0 && r < (int) items.size()) { auto f = items[(size_t) r].file; if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); openFn (f); } };
        delBtn.onClick = [this]
        {
            const int r = list.getSelectedRow();
            if (r < 0 || r >= (int) items.size()) return;
            versions::remove (items[(size_t) r]);
            refresh();
        };
        refresh();
    }
    void paint (juce::Graphics& g) override { g.fillAll (panel); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (14);
        auto bottom = r.removeFromBottom (32);
        r.removeFromBottom (8);
        list.setBounds (r);
        openBtn.setBounds (bottom.removeFromRight (110));
        bottom.removeFromRight (8);
        delBtn.setBounds (bottom.removeFromRight (100));
    }

private:
    void refresh() { items = versions::list (sessionFile); list.updateContent(); list.repaint(); if (! items.empty()) list.selectRow (0); }
    int getNumRows() override { return (int) items.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) items.size()) return;
        const auto& v = items[(size_t) row];
        if (selected) { g.setColour (blue.withAlpha (0.3f)); g.fillRect (0, 0, w, h); }
        g.setColour (text);
        g.setFont (font (13.0f, true));
        g.drawText (TRANS ("Versione ") + juce::String (v.number) + "   " + v.time.formatted ("%d/%m/%Y %H:%M"), 12, 3, w - 24, 18, juce::Justification::centredLeft);
        g.setColour (dim);
        g.setFont (font (12.0f));
        g.drawText (v.note.isEmpty() ? juce::String (TRANS ("(nessuna nota)")) : v.note, 12, 21, w - 24, 16, juce::Justification::centredLeft, true);
    }
    void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override { openBtn.triggerClick(); }

    juce::File sessionFile;
    std::function<void (juce::File)> openFn;
    std::vector<versions::Entry> items;
    juce::ListBox list { {}, this };
    juce::TextButton openBtn { TRANS ("Apri") }, delBtn { TRANS ("Elimina") };
};
} // namespace

void MainComponent::araEditDialog()
{
   #if ADR_ARA
    const Clip* clip = nullptr;
    for (auto id : project->selection)
        if (auto* c = project->findClip (id); c != nullptr && c->asset != nullptr && ! c->asset->offline && ! c->rejected && c->length > 0) { clip = c; break; }
    if (clip == nullptr) { showError (TRANS ("Seleziona prima un clip da modificare con il plug-in ARA.")); return; }

    juce::Array<juce::File> cands;
    for (auto& f : PluginHost::findInstalledVST3())
    {
        const auto n = f.getFileNameWithoutExtension();
        if (n.containsIgnoreCase ("ARA") || n.containsIgnoreCase ("melodyne") || n.containsIgnoreCase ("spectralayers") || n.containsIgnoreCase ("revoice")) cands.add (f);
    }
    juce::PopupMenu m;
    m.addSectionHeader (TRANS ("Plug-in ARA trovati"));
    for (int i = 0; i < cands.size(); ++i) m.addItem (i + 1, cands[i].getFileNameWithoutExtension());
    m.addSeparator();
    m.addItem (1000, TRANS ("Altro plug-in ARA..."));
    juce::Component::SafePointer<MainComponent> safe (this);
    const auto clipId = clip->id;
    auto start = [safe, clipId] (juce::File vst3)
    {
        if (safe == nullptr || vst3 == juce::File()) return;
        auto* c = safe->project->findClip (clipId);
        if (c == nullptr || c->asset == nullptr) return;
        const int64_t len = juce::jmin (c->length, c->asset->length() - c->offset);
        if (len <= 0) return;
        fc::ara::Source src;
        src.rate = safe->project->getSampleRate();
        src.name = c->name.isNotEmpty() ? c->name : c->asset->name;
        const int chans = juce::jmin (2, c->asset->numChannels());
        src.audio.setSize (chans, (int) len);
        for (int ch = 0; ch < chans; ++ch) src.audio.copyFrom (ch, 0, c->asset->audio, ch, (int) c->offset, (int) len);
        const int srcChans = chans;
        const auto base = src.name;
        fc::ara::openWindow (std::move (src), vst3, safe->engine.deviceManager, safe.getComponent(),
            [safe, clipId, srcChans, base] (juce::AudioBuffer<float> out)
            {
                if (safe == nullptr) return;
                const auto file = recordingsFolder (*safe->project).getChildFile ("ARA").getChildFile (juce::File::createLegalFileName (base + "_ARA_" + juce::String (juce::Time::getCurrentTime().toMilliseconds())) + ".wav");
                file.getParentDirectory().createDirectory();
                {
                    auto fs = file.createOutputStream();
                    juce::WavAudioFormat wav;
                    std::unique_ptr<juce::AudioFormatWriter> w;
                    if (fs != nullptr) w.reset (wav.createWriterFor (fs.get(), safe->project->getSampleRate(), (unsigned) srcChans, 32, {}, 0));
                    if (w == nullptr) { safe->showError (TRANS ("Non riesco a scrivere il file dell'audio modificato.")); return; }
                    fs.release();
                    w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
                }
                juce::String err;
                auto a = loadAsset (safe->project->getFormats(), file, safe->project->getSampleRate(), err);
                if (a == nullptr) { safe->showError (err); return; }
                safe->project->replaceClipAudio (clipId, a);
            },
            [safe] (juce::String e) { if (safe != nullptr) safe->showError (e); });
    };
    auto chooseOther = [start]
    {
        auto chooser = std::make_shared<juce::FileChooser> (TRANS ("Scegli un plug-in ARA (VST3)"), juce::File ("/Library/Audio/Plug-Ins/VST3"), "*.vst3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
                              [chooser, start] (const juce::FileChooser& fc) { start (fc.getResult()); });
    };
    m.showMenuAsync (juce::PopupMenu::Options(), [cands, start, chooseOther] (int r)
    {
        if (r == 1000) chooseOther();
        else if (r > 0 && r <= cands.size()) start (cands[r - 1]);
    });
   #else
    showError (TRANS ("Questa versione non include il supporto ai plug-in ARA."));
   #endif
}

void MainComponent::separateStemsDialog()
{
    if (stemJob != nullptr) return;
    stems::Request req;
    req.rate = project->getSampleRate();
    req.formats = &project->getFormats();
    double totalSec = 0.0;
    std::set<int64_t> seen;
    for (auto id : project->selection)
    {
        auto* c = project->findClip (id);
        if (c == nullptr || c->asset == nullptr || c->asset->offline || c->rejected || c->length <= 0 || ! seen.insert (id).second) continue;
        stems::Request::ClipSrc s;
        s.clipId = id;
        s.name = c->name.isNotEmpty() ? c->name : c->asset->name;
        s.asset = c->asset;
        s.offset = c->offset;
        s.length = juce::jmin (c->length, c->asset->length() - c->offset);
        if (s.length <= 0) continue;
        totalSec += (double) s.length / req.rate;
        req.clips.push_back (std::move (s));
    }
    if (req.clips.empty()) { showError (TRANS ("Seleziona prima uno o piu' clip con l'audio da separare (di solito la Guida).")); return; }
    req.folder = recordingsFolder (*project).getChildFile ("Separati");

    juce::Component::SafePointer<MainComponent> safe (this);
    auto dlg = std::make_shared<juce::Component::SafePointer<juce::DialogWindow>>();
    auto* panel = new stems::OptionsPanel ((int) req.clips.size(), totalSec, ! stems::packReady(), stems::packDownloadMB(),
        [safe, dlg, req] (stems::OptionsPanel::Choice ch) mutable
        {
            juce::MessageManager::callAsync ([safe, dlg, req, ch]() mutable
            {
                if (*dlg != nullptr) (*dlg)->exitModalState (0);
                if (safe == nullptr) return;
                req.mergeME = ch.mergeME;
                req.highQuality = ch.highQuality;
                req.muteSources = ch.muteSources;
                req.splitVoices = ch.splitVoices;
                const bool mute = ch.muteSources, merged = ch.mergeME;
                safe->stemJob = std::make_unique<stems::Job> (std::move (req), [safe, mute, merged] (stems::Outcome o)
                {
                    juce::MessageManager::callAsync ([safe, o, mute, merged]
                    {
                        if (safe == nullptr) return;
                        safe->stemJob.reset();
                        if (! o.ok)
                        {
                            if (! o.cancelled) safe->showError (o.message);
                            return;
                        }
                        const int made = safe->project->addStemTracks (o.sets, merged, mute);
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Separazione"),
                                                                juce::String (made) + " " + TRANS ("tracce create (Dialoghi, M&E, Effetti). ") + o.message);
                    });
                });
                safe->stemJob->launchThread();
            });
        },
        [dlg] { juce::MessageManager::callAsync ([dlg] { if (*dlg != nullptr) (*dlg)->exitModalState (0); }); });
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (panel);
    lo.dialogTitle = TRANS ("Separa dialoghi / musica / effetti");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    *dlg = lo.launchAsync();
}

void MainComponent::startupChecks()
{
    if (! license::eulaAccepted()) { showEulaDialog (true); return; }
    licenseStatus = license::current();
    commandManager.commandStatusChanged();
    if (! license::allowed (licenseStatus)) showLicenseDialog (true);
}

bool MainComponent::requireLicense()
{
    if (! license::kHardLock) return true;   // senza licenza il programma resta utilizzabile: c'e' solo la schermata di avvio
    licenseStatus = license::current();
    if (license::allowed (licenseStatus)) return true;
    showLicenseDialog (true);
    return false;
}

void MainComponent::showLicenseDialog (bool locked)
{
    if (licenseWin != nullptr) { licenseWin->toFront (true); return; }
    licenseStatus = license::current();
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* panel = new license::LicensePanel (locked,
        [safe]
        {
            if (safe == nullptr) return;
            safe->licenseStatus = license::current();
            safe->commandManager.commandStatusChanged();
            if (license::allowed (safe->licenseStatus) && safe->licenseWin != nullptr)
                juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->licenseWin != nullptr) safe->licenseWin->exitModalState (0); });
        },
        [safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->requestQuit(); }); },
        [safe] { if (safe != nullptr) safe->showEulaDialog (false); },
        [safe]
        {
            if (safe == nullptr) return;
            safe->nagDone = true;
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr && safe->licenseWin != nullptr) safe->licenseWin->exitModalState (0); });
        });
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (panel);
    lo.dialogTitle = TRANS ("Licenza");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = ! locked;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    licenseWin = lo.launchAsync();
}

void MainComponent::showEulaDialog (bool ask)
{
    if (eulaWin != nullptr) { eulaWin->toFront (true); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* panel = new license::EulaPanel (ask, [safe] (bool accepted)
    {
        juce::MessageManager::callAsync ([safe, accepted]
        {
            if (safe == nullptr) return;
            if (safe->eulaWin != nullptr) safe->eulaWin->exitModalState (0);
            if (! accepted) { juce::JUCEApplication::getInstance()->quit(); return; }
            if (! license::eulaAccepted()) { license::acceptEula(); safe->startupChecks(); }
        });
    });
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (panel);
    lo.dialogTitle = TRANS ("Condizioni d'uso");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = ! ask;
    lo.useNativeTitleBar = true;
    lo.resizable = true;
    eulaWin = lo.launchAsync();
}

void MainComponent::versionsDialog()
{
    if (project->getFile() == juce::File()) { showError (TRANS ("Salva prima la sessione.")); return; }
    if (versions::list (project->getFile()).empty()) { showError (TRANS ("Non ci sono ancora versioni: usa File > Salva una versione.")); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* panel = new VersionsPanel (project->getFile(), [safe] (juce::File f) { juce::MessageManager::callAsync ([safe, f] { if (safe != nullptr) safe->openFile (f); }); });
    panel->setSize (480, 360);
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (panel);
    lo.dialogTitle = TRANS ("Versioni della sessione");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    lo.launchAsync();
}

void MainComponent::checkSessionDialog()
{
    auto issues = check::checkSession (*project);
    lastCheckClean = true;
    for (auto& i : issues) lastCheckClean = lastCheckClean && i.level == check::Issue::Info;
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* panel = new check::Panel (std::move (issues),
        [safe] (const check::Issue& i)
        {
            if (safe == nullptr) return;
            if (i.cueId > 0) { safe->goToAdrCue (i.cueId); safe->showAdrWindow(); }
            else if (i.trackId > 0) { safe->project->selectedTrackId = i.trackId; safe->project->sendChangeMessage(); }
        },
        [safe] { if (safe != nullptr) safe->relinkMedia(); });
    panel->setSize (640, 420);
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (panel);
    lo.dialogTitle = TRANS ("Controllo della sessione");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = true;
    lo.launchAsync();
}

void MainComponent::workflowDialog()
{
    juce::Component::SafePointer<MainComponent> safe (this);
    auto* panel = new workflow::Panel (workflow::steps (*project, lastCheckClean, deliveredThisSession), [safe] (int a)
    {
        if (safe == nullptr) return;
        switch (a)
        {
            case workflow::ActImportVideo:   safe->importVideoDialog(); break;
            case workflow::ActImportScript:  safe->importAdrDialog(); break;
            case workflow::ActTracks:
            {
                const int n = dub::createCharacterTracks (*safe->project, safe->project->getSession().cues);
                safe->showError (n > 0 ? juce::String (n) + TRANS (" tracce Dialoghi create, una per personaggio.") : TRANS ("Non c'e' nulla da creare: servono dei cue con i personaggi, oppure le tracce esistono gia'."));
                break;
            }
            case workflow::ActRecord: case workflow::ActApprove: safe->showAdrWindow(); break;
            case workflow::ActCheck:         safe->checkSessionDialog(); break;
            case workflow::ActDeliver:       safe->exportDialog(); break;
            default: break;
        }
    });
    panel->setSize (560, 14 + 7 * 52 + 14);
    juce::DialogWindow::LaunchOptions lo;
    lo.content.setOwned (panel);
    lo.dialogTitle = TRANS ("Flusso di lavoro del doppiaggio");
    lo.dialogBackgroundColour = theme::panel;
    lo.componentToCentreAround = this;
    lo.escapeKeyTriggersCloseButton = true;
    lo.useNativeTitleBar = true;
    lo.resizable = false;
    lo.launchAsync();
}

void MainComponent::timeEditDialog (bool remove)
{
    const double rate = project->getSampleRate();
    double from = (double) engine.getPosition() / rate, len = remove ? 1.0 : 2.0;
    if (remove)
    {
        if (project->range.valid()) { from = (double) project->range.a / rate; len = (double) (project->range.b - project->range.a) / rate; }
        else if (engine.getLoopEnd() > engine.getLoopStart()) { from = (double) engine.getLoopStart() / rate; len = (double) (engine.getLoopEnd() - engine.getLoopStart()) / rate; }
        else if (project->exportOut > project->exportIn) { from = (double) project->exportIn / rate; len = (double) (project->exportOut - project->exportIn) / rate; }
    }
    auto* aw = new juce::AlertWindow (remove ? TRANS ("Rimuovi tempo") : TRANS ("Inserisci silenzio"),
                                      remove ? TRANS ("Toglie un tratto di tempo da TUTTE le tracce (anche bloccate) e chiude il vuoto: clip, cue, marker e automazione dopo il tratto si spostano indietro. Annullabile.")
                                             : TRANS ("Inserisce un vuoto su TUTTE le tracce (anche bloccate): clip, cue, marker e automazione dopo il punto si spostano in avanti; il clip che attraversa il punto viene diviso. Annullabile."),
                                      juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("from", juce::String (from, 3), remove ? TRANS ("Da (secondi)") : TRANS ("Posizione (secondi)"));
    aw->addTextEditor ("len", juce::String (len, 3), TRANS ("Durata (secondi)"));
    aw->addButton (remove ? TRANS ("Rimuovi") : TRANS ("Inserisci"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, remove, rate] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        auto num = [aw] (const char* n) { return aw->getTextEditorContents (n).replaceCharacter (',', '.').getDoubleValue(); };
        const int64_t a = (int64_t) std::llround (num ("from") * rate), d = (int64_t) std::llround (num ("len") * rate);
        const auto err = remove ? safe->project->removeTime (a, a + d) : safe->project->insertTime (a, d);
        if (err.isNotEmpty()) safe->showError (err);
        safe->timeline->repaint();
    }), true);
}

juce::PopupMenu MainComponent::buildViewMenu()
{
    juce::PopupMenu sub;
    auto addAction = [this] (juce::PopupMenu& menu, const juce::String& label, bool enabled, std::function<void()> f)
    {
        menu.addItem (100000 + (int) menuActions.size(), label, enabled, false);
        menuActions.push_back (std::move (f));
    };
    addAction (sub, TRANS ("Salva zoom e altezza delle tracce come preset..."), true, [this]
    {
        askName (TRANS ("Nuovo preset di vista"), TRANS ("Vista ") + juce::String ((int) project->viewPresets.size() + 1), [this] (juce::String n)
        {
            if (n.isEmpty()) return;
            project->viewPresets.push_back ({ n, timeline->getSpp(), timeline->getTrackHeight() });
            project->markDirty();
        });
    });
    for (size_t i = 0; i < project->viewPresets.size(); ++i)
        addAction (sub, project->viewPresets[i].name, true, [this, i]
        {
            if (i >= project->viewPresets.size()) return;
            timeline->setAllTrackHeights (project->viewPresets[i].trackH);
            timeline->setSpp (project->viewPresets[i].spp);
        });
    juce::PopupMenu delV;
    for (size_t i = 0; i < project->viewPresets.size(); ++i)
        addAction (delV, project->viewPresets[i].name, true, [this, i] { if (i < project->viewPresets.size()) { project->viewPresets.erase (project->viewPresets.begin() + (long) i); project->markDirty(); } });
    sub.addSubMenu (TRANS ("Elimina un preset di vista"), delV, ! project->viewPresets.empty());
    sub.addSeparator();
    addAction (sub, TRANS ("Salva le tracce visibili come configurazione..."), true, [this]
    {
        askName (TRANS ("Nuova configurazione di visibilita'"), TRANS ("Configurazione ") + juce::String ((int) project->visConfigs.size() + 1), [this] (juce::String n) { if (n.isNotEmpty()) project->storeVisConfig (n); });
    });
    for (size_t i = 0; i < project->visConfigs.size(); ++i)
        addAction (sub, project->visConfigs[i].name, true, [this, i] { project->recallVisConfig ((int) i); });
    juce::PopupMenu delC;
    for (size_t i = 0; i < project->visConfigs.size(); ++i)
        addAction (delC, project->visConfigs[i].name, true, [this, i] { if (i < project->visConfigs.size()) { project->visConfigs.erase (project->visConfigs.begin() + (long) i); project->markDirty(); } });
    sub.addSubMenu (TRANS ("Elimina una configurazione"), delC, ! project->visConfigs.empty());
    return sub;
}

void MainComponent::askName (const juce::String& title, const juce::String& initial, std::function<void (juce::String)> done)
{
    auto* aw = new juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("n", initial, TRANS ("Nome"));
    aw->addButton (TRANS ("OK"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([aw, done = std::move (done)] (int r)
    {
        if (r == 1 && done) done (aw->getTextEditorContents ("n").trim());
    }), true);
}

juce::PopupMenu MainComponent::buildSnapshotMenu()
{
    juce::PopupMenu sub;
    auto addAction = [this] (juce::PopupMenu& menu, const juce::String& label, bool enabled, std::function<void()> f)
    {
        menu.addItem (100000 + (int) menuActions.size(), label, enabled, false);
        menuActions.push_back (std::move (f));
    };
    addAction (sub, TRANS ("Salva lo stato attuale del mixer..."), true, [this]
    {
        askName (TRANS ("Nuovo snapshot del mixer"), "Snapshot " + juce::String ((int) project->snapshots.size() + 1), [this] (juce::String n) { project->storeSnapshot (n); });
    });
    if (! project->snapshots.empty()) sub.addSeparator();
    for (auto& s : project->snapshots)
        addAction (sub, s.name, true, [this, id = s.id] { project->recallSnapshot (id); mixer->repaint(); timeline->repaint(); });
    sub.addSeparator();
    addAction (sub, TRANS ("Annulla l'ultimo richiamo"), project->canUndoRecall(), [this] { project->undoRecall(); mixer->repaint(); timeline->repaint(); });
    juce::PopupMenu del;
    for (auto& s : project->snapshots) addAction (del, s.name, true, [this, id = s.id] { project->deleteSnapshot (id); });
    sub.addSubMenu (TRANS ("Elimina uno snapshot"), del, ! project->snapshots.empty());
    return sub;
}

static juce::File presetsFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("ArotronStudio").getChildFile ("TrackPresets");
}

juce::PopupMenu MainComponent::buildPresetMenu()
{
    juce::PopupMenu sub;
    auto addAction = [this] (juce::PopupMenu& menu, const juce::String& label, bool enabled, std::function<void()> f)
    {
        menu.addItem (100000 + (int) menuActions.size(), label, enabled, false);
        menuActions.push_back (std::move (f));
    };
    const int sel = project->selectedTrackId;
    addAction (sub, TRANS ("Salva la traccia selezionata come preset..."), project->findTrack (sel) != nullptr, [this, sel]
    {
        const auto* t = project->findTrack (sel);
        if (t == nullptr) return;
        askName (TRANS ("Nuovo preset di traccia"), t->name, [this, sel] (juce::String n)
        {
            if (n.isEmpty()) return;
            const auto f = presetsFolder().getChildFile (juce::File::createLegalFileName (n) + ".trkpreset");
            f.getParentDirectory().createDirectory();
            auto v = project->trackPresetVar (sel);
            if (auto* o = v.getDynamicObject()) o->setProperty ("name", n);
            f.replaceWithText (juce::JSON::toString (v));
        });
    });
    const auto files = presetsFolder().findChildFiles (juce::File::findFiles, false, "*.trkpreset");
    if (! files.isEmpty()) sub.addSeparator();
    for (auto& f : files)
        addAction (sub, f.getFileNameWithoutExtension(), true, [this, f]
        {
            auto targets = project->isTrackSelected (project->selectedTrackId) ? project->selectedTracks() : std::vector<int> { project->selectedTrackId };
            if (project->applyTrackPresetVar (targets, juce::JSON::parse (f)) == 0) showError (TRANS ("Seleziona una traccia a cui applicare il preset."));
            mixer->repaint(); timeline->repaint();
        });
    juce::PopupMenu del;
    for (auto& f : files) addAction (del, f.getFileNameWithoutExtension(), true, [f] { f.moveToTrash(); });
    sub.addSubMenu (TRANS ("Elimina un preset"), del, ! files.isEmpty());
    return sub;
}

void MainComponent::dumpUiTexts (const juce::File& out)
{
    for (auto id : { cmdAdrWindow, cmdInfoLine, cmdNotes, cmdMtc, cmdSurface, cmdScriptReader, cmdCueMix, cmdDirectorMix, cmdPool })
        commandManager.invokeDirectly (id, false);
    if (! project->getSession().tracks.empty() && ! project->getSession().tracks[0].clips.empty())
        openSampleEditor (project->getSession().tracks[0].clips[0].id);

    juce::StringArray texts;
    auto add = [&texts] (const juce::String& kind, const juce::String& t)
    {
        const auto s = t.trim();
        if (s.containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")) texts.add (kind + "\t" + s.replace ("\n", "\\n"));
    };
    std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
    {
        if (c == nullptr) return;
        if (auto* b = dynamic_cast<juce::Button*> (c)) add ("button", b->getButtonText());
        if (auto* l = dynamic_cast<juce::Label*> (c)) add ("label", l->getText());
        if (auto* e = dynamic_cast<juce::TextEditor*> (c)) add ("hint", e->getTextToShowWhenEmpty());
        if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        {
            for (int i = 0; i < cb->getNumItems(); ++i) add ("item", cb->getItemText (i));
            add ("hint", cb->getTextWhenNothingSelected());
        }
        if (auto* t = dynamic_cast<juce::TableListBox*> (c))
            for (int i = 0; i < t->getHeader().getNumColumns (false); ++i) add ("column", t->getHeader().getColumnName (t->getHeader().getColumnIdOfIndex (i, false)));
        if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (c)) add ("tooltip", tc->getTooltip());
        if (auto* tw = dynamic_cast<juce::TopLevelWindow*> (c)) add ("title", tw->getName());
        for (auto* ch : c->getChildren()) walk (ch);
    };
    for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i) walk (juce::Desktop::getInstance().getComponent (i));
    for (int m = 0; m <= 8; ++m)
    {
        std::function<void (const juce::PopupMenu&)> menuWalk = [&] (const juce::PopupMenu& pm)
        {
            juce::PopupMenu::MenuItemIterator it (pm);
            while (it.next())
            {
                auto& item = it.getItem();
                add ("menu", item.text);
                if (item.commandManager != nullptr && item.itemID != 0)
                {
                    juce::ApplicationCommandInfo info (item.itemID);
                    getCommandInfo (item.itemID, info);
                    add ("menu", info.shortName);
                    add ("category", info.categoryName);
                }
                if (item.subMenu != nullptr) menuWalk (*item.subMenu);
            }
        };
        menuWalk (getMenuForIndex (m, {}));
        add ("menubar", getMenuBarNames()[m]);
    }
    texts.removeDuplicates (false);
    out.replaceWithText (texts.joinIntoString ("\n"));
}

void MainComponent::batchRenameDialog()
{
    auto* aw = new juce::AlertWindow (TRANS ("Rinomina in blocco"), TRANS ("Rinomina insieme i clip o le tracce selezionati (o tutti i marker). Nello schema: {n} numero progressivo, {nome} nome attuale, {traccia}, {personaggio}, {cue}. Trova/sostituisci agisce sul nome attuale prima dello schema. Annullabile."),
                                      juce::MessageBoxIconType::NoIcon);
    aw->addComboBox ("what", { TRANS ("Clip selezionati"), TRANS ("Tracce selezionate"), TRANS ("Tutti i marker") }, TRANS ("Cosa rinominare"));
    aw->getComboBoxComponent ("what")->setSelectedItemIndex (project->selection.empty() && ! project->selectedTracks().empty() ? 1 : 0);
    aw->addTextEditor ("pattern", "{nome}", TRANS ("Schema"));
    aw->addTextEditor ("find", "", TRANS ("Trova (facoltativo)"));
    aw->addTextEditor ("repl", "", TRANS ("Sostituisci con"));
    aw->addTextEditor ("start", "1", TRANS ("Primo numero"));
    aw->addTextEditor ("digits", "2", TRANS ("Cifre del numero"));
    aw->addButton (TRANS ("Rinomina"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        auto& p = *safe->project;
        const int what = aw->getComboBoxComponent ("what")->getSelectedItemIndex();
        const auto pattern = aw->getTextEditorContents ("pattern"), find = aw->getTextEditorContents ("find"), repl = aw->getTextEditorContents ("repl");
        rename::Context ctx;
        ctx.index = aw->getTextEditorContents ("start").getIntValue();
        ctx.digits = juce::jlimit (1, 6, aw->getTextEditorContents ("digits").getIntValue());
        int n = 0;
        if (what == 0)
        {
            std::vector<std::pair<int64_t, juce::String>> items;
            for (auto& t : p.getSession().tracks)   // in ordine di traccia e di posizione
            {
                std::vector<const Clip*> cs;
                for (auto& c : t.clips) if (p.selection.count (c.id) > 0) cs.push_back (&c);
                std::sort (cs.begin(), cs.end(), [] (const Clip* a, const Clip* b) { return a->start < b->start; });
                for (auto* c : cs)
                {
                    ctx.original = c->name.isNotEmpty() ? c->name : (c->asset != nullptr ? c->asset->name : juce::String());
                    ctx.track = t.name;
                    const auto* cue = c->cueId != 0 ? p.findCue (c->cueId) : nullptr;
                    ctx.character = cue != nullptr ? cue->character : juce::String();
                    ctx.cue = cue != nullptr ? cue->number : 0;
                    items.emplace_back (c->id, rename::expand (pattern, ctx, find, repl));
                    ++ctx.index;
                }
            }
            n = p.renameClips (items);
        }
        else if (what == 1)
        {
            std::vector<std::pair<int, juce::String>> items;
            for (auto& t : p.getSession().tracks)
                if (p.isTrackSelected (t.id)) { ctx.original = t.name; ctx.track = t.name; items.emplace_back (t.id, rename::expand (pattern, ctx, find, repl)); ++ctx.index; }
            n = p.renameTracks (items);
        }
        else
        {
            std::vector<std::pair<int, juce::String>> items;
            for (auto& m : p.getSession().markers) { ctx.original = m.name; items.emplace_back (m.id, rename::expand (pattern, ctx, find, repl)); ++ctx.index; }
            n = p.renameMarkers (items);
        }
        safe->timeline->repaint();
        juce::AlertWindow::showMessageBoxAsync (n > 0 ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, TRANS ("Rinomina in blocco"),
                                                n > 0 ? juce::String (n) + TRANS (" nomi cambiati.") : TRANS ("Nessun nome cambiato: controlla la selezione e lo schema."));
    }), true);
}

void MainComponent::logicalEditorDialog()
{
    auto* aw = new juce::AlertWindow (TRANS ("Editor logico"), TRANS ("Trova i clip che soddisfano le condizioni (tutte insieme) e applica un'azione. Per esempio: i clip di una traccia piu' corti di 0,5 s, da eliminare; o tutti i clip di un personaggio, da abbassare di 3 dB. Annullabile."),
                                      juce::MessageBoxIconType::NoIcon);
    auto fields = logic::fieldNames(), none = fields;
    none.insert (0, TRANS ("(nessuna seconda condizione)"));
    aw->addComboBox ("f1", fields, TRANS ("Condizione 1"));
    aw->addComboBox ("o1", logic::opNames(), "");
    aw->addTextEditor ("v1", "", TRANS ("valore"));
    aw->addComboBox ("f2", none, TRANS ("Condizione 2"));
    aw->addComboBox ("o2", logic::opNames(), "");
    aw->addTextEditor ("v2", "", TRANS ("valore"));
    aw->addComboBox ("act", logic::actionNames(), TRANS ("Azione"));
    aw->addTextEditor ("par", "0", TRANS ("valore dell'azione (dB, ms o stelle)"));
    for (auto* n : { "f1", "o1", "f2", "o2", "act" }) aw->getComboBoxComponent (n)->setSelectedItemIndex (0);
    aw->addButton (TRANS ("Applica"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        std::vector<logic::Cond> conds;
        conds.push_back ({ (logic::Field) aw->getComboBoxComponent ("f1")->getSelectedItemIndex(), (logic::Op) aw->getComboBoxComponent ("o1")->getSelectedItemIndex(), aw->getTextEditorContents ("v1") });
        if (const int f2 = aw->getComboBoxComponent ("f2")->getSelectedItemIndex(); f2 > 0)
            conds.push_back ({ (logic::Field) (f2 - 1), (logic::Op) aw->getComboBoxComponent ("o2")->getSelectedItemIndex(), aw->getTextEditorContents ("v2") });
        auto& p = *safe->project;
        const auto ids = logic::matching (p, conds);
        const auto act = (logic::Action) aw->getComboBoxComponent ("act")->getSelectedItemIndex();
        const int n = logic::apply (p, ids, act, aw->getTextEditorContents ("par").replaceCharacter (',', '.').getDoubleValue());
        safe->timeline->repaint();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Editor logico"),
                                                juce::String ((int) ids.size()) + TRANS (" clip trovati, ") + juce::String (n) + TRANS (" modificati o selezionati."));
    }), true);
}

void MainComponent::toggleDirectorWindow()
{
    if (directorWindow != nullptr) { directorWindow.reset(); commandManager.commandStatusChanged(); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    directorWindow = std::make_unique<BoothWindow> (TRANS ("Mix del direttore - ADR Dub Studio"), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->directorWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    directorWindow->setContentOwned (new DirectorMixPanel (*project, engine), true);
    directorWindow->setResizeLimits (360, 240, 1200, 2000);
    directorWindow->addKeyListener (commandManager.getKeyMappings());
    directorWindow->centreAroundComponent (this, 520, 420);
    directorWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

void MainComponent::togglePoolWindow()
{
    if (poolWindow != nullptr) { poolWindow.reset(); commandManager.commandStatusChanged(); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    poolWindow = std::make_unique<BoothWindow> (TRANS ("Pool dei media - ADR Dub Studio"), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->poolWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    poolWindow->setContentOwned (new PoolComponent (*project, [safe] { return safe != nullptr ? recordingsFolder (*safe->project) : juce::File(); },
                                                    [safe] { if (safe != nullptr) safe->relinkMedia(); }, [safe] (juce::String m) { if (safe != nullptr) safe->showError (m); }), true);
    poolWindow->setResizeLimits (640, 240, 4000, 2000);
    poolWindow->addKeyListener (commandManager.getKeyMappings());
    poolWindow->centreAroundComponent (this, 980, 380);
    poolWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

void MainComponent::sliceHitsDialog()
{
    if (project->selection.empty()) { showError (TRANS ("Seleziona i clip da dividere.")); return; }
    auto* aw = new juce::AlertWindow (TRANS ("Dividi sui punti di attacco"), TRANS ("Ogni punto dove il suono parte all'improvviso (una sillaba, un colpo) diventa un taglio: i clip selezionati vengono divisi in pezzi (annullabile)."),
                                      juce::MessageBoxIconType::NoIcon);
    aw->addComboBox ("sens", { TRANS ("Bassa (solo attacchi forti)"), TRANS ("Media"), TRANS ("Alta (anche attacchi deboli)") }, TRANS ("Sensibilita'"));
    aw->getComboBoxComponent ("sens")->setSelectedItemIndex (1);
    aw->addTextEditor ("gap", "80", TRANS ("Distanza minima fra i tagli (millisecondi)"));
    aw->addButton (TRANS ("Dividi"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        const double sens = 0.2 + 0.3 * aw->getComboBoxComponent ("sens")->getSelectedItemIndex() + (aw->getComboBoxComponent ("sens")->getSelectedItemIndex() == 2 ? 0.2 : 0.0);
        const double gap = juce::jlimit (20.0, 2000.0, aw->getTextEditorContents ("gap").replaceCharacter (',', '.').getDoubleValue()) / 1000.0;
        auto& p = *safe->project;
        int clips = 0, cuts = 0;
        for (auto id : std::vector<int64_t> (p.selection.begin(), p.selection.end()))
        {
            const auto* c = p.findClip (id);
            if (c == nullptr || c->asset == nullptr || c->asset->offline) continue;
            std::vector<int64_t> pos;
            for (auto h : tools::findHitpoints (c->asset->audio, c->offset, c->length, p.getSampleRate(), sens, gap)) pos.push_back (c->start + h);
            if (const int n = p.sliceClip (id, pos); n > 0) { ++clips; cuts += n; }
        }
        safe->timeline->repaint();
        juce::AlertWindow::showMessageBoxAsync (clips > 0 ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, TRANS ("Dividi sui punti di attacco"),
                                                clips > 0 ? juce::String (clips) + TRANS (" clip divisi con ") + juce::String (cuts) + TRANS (" tagli.") : TRANS ("Nessun punto di attacco trovato: prova con una sensibilita' piu' alta."));
    }), true);
}

void MainComponent::openSampleEditor (int64_t clipId)
{
    const auto* c = project->findClip (clipId);
    if (c == nullptr || c->asset == nullptr || c->asset->offline) { showError (TRANS ("Il file di questo clip non e' stato trovato: ricollegalo con File > Ricollega i media.")); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    sampleWindow = std::make_unique<BoothWindow> (TRANS ("Sample Editor - ") + c->asset->name, [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->sampleWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    sampleWindow->setContentOwned (new SampleEditor (*project, engine, clipId, [safe] (juce::String err) { if (safe != nullptr) safe->showError (err); }), true);
    sampleWindow->setResizeLimits (720, 300, 4000, 2000);
    sampleWindow->addKeyListener (commandManager.getKeyMappings());
    sampleWindow->centreAroundComponent (this, 980, 420);
    sampleWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

void MainComponent::toggleScriptWindow()
{
    if (scriptWindow != nullptr) { scriptWindow.reset(); commandManager.commandStatusChanged(); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    scriptWindow = std::make_unique<BoothWindow> (TRANS ("Lettore copione - ADR Dub Studio"), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->scriptWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    scriptWindow->setContentOwned (new ScriptComponent (*project, engine), false);
    scriptWindow->setResizeLimits (480, 320, 4000, 3000);
    scriptWindow->addKeyListener (commandManager.getKeyMappings());
    scriptWindow->setSize (900, 520);
    scriptWindow->centreAroundComponent (this, 900, 520);
    scriptWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

void MainComponent::toggleCueWindow()
{
    if (cueWindow != nullptr) { cueWindow.reset(); commandManager.commandStatusChanged(); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    cueWindow = std::make_unique<BoothWindow> (TRANS ("Cuffie dell'attore - ADR Dub Studio"), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->cueWindow.reset(); safe->commandManager.commandStatusChanged(); } });
    });
    cueWindow->setContentOwned (new CueMixPanel (engine), false);
    cueWindow->setResizable (false, false);
    cueWindow->setSize (520, 560);
    cueWindow->centreAroundComponent (this, 520, 560);
    cueWindow->setVisible (true);
    commandManager.commandStatusChanged();
}

void MainComponent::alignSelectedToGuide()
{
    bool haveGuide = false;
    for (auto& t : project->getSession().tracks) haveGuide = haveGuide || (t.live->trackType.load() == TrackGuide && ! t.clips.empty());
    if (! haveGuide) { showError (TRANS ("Serve una traccia Guida con il dialogo originale.\n\nImposta il tipo della traccia su Guida (clic destro sulla traccia, Tipo di traccia) e mettici l'audio di riferimento.")); return; }

    std::vector<int64_t> ids (project->selection.begin(), project->selection.end());
    if (ids.empty())   // nessun clip selezionato: il take attivo del cue selezionato
        if (const auto* cue = project->findCue (project->selectedCueId))
            for (auto& t : project->getSession().tracks)
                for (auto& c : t.clips) if (c.cueId == cue->id && c.takeNo == cue->activeTake) ids.push_back (c.id);
    if (ids.empty()) { showError (TRANS ("Seleziona i clip da allineare (o un cue ADR con un take attivo).")); return; }

    auto* aw = new juce::AlertWindow (TRANS ("Allinea alla guida"), TRANS ("Sposta i clip selezionati finche' il parlato coincide con quello della traccia Guida (si confronta l'andamento del volume, non le parole)."),
                                      juce::MessageBoxIconType::NoIcon);
    aw->addComboBox ("mode", { TRANS ("Solo spostamento (consigliato)"), TRANS ("Spostamento e adatta la durata del parlato") }, TRANS ("Modo"));
    aw->addTextEditor ("range", "1500", TRANS ("Spostamento massimo (millisecondi)"));
    aw->addButton (TRANS ("Allinea"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, ids] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        const bool adapt = aw->getComboBoxComponent ("mode")->getSelectedItemIndex() == 1;
        const double range = juce::jlimit (50.0, 5000.0, aw->getTextEditorContents ("range").replaceCharacter (',', '.').getDoubleValue()) / 1000.0;
        auto& p = *safe->project;
        const auto items = align::alignToGuide (p, ids, range, 0.55, adapt);

        const auto folder = p.mediaFolder ("Elaborati");
        auto report = [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); };
        int done = 0;
        juce::String msg;
        for (auto& it : items)
        {
            const auto* c = p.findClip (it.clipId);
            const juce::String name = c != nullptr && c->asset != nullptr ? c->asset->name : juce::String ("clip");
            if (it.applied) ++done;
            msg << name << ": " << (it.applied ? (juce::String (it.shiftMs >= 0 ? "+" : "") + juce::String (it.shiftMs, 0) + " ms") : juce::String (TRANS ("non spostato")))
                << " (" << it.note << (it.applied ? TRANS (", somiglianza ") + juce::String (it.confidence, 2) : juce::String()) << ")\n";
            if (it.applied && it.stretchRatio != 1.0) p.stretchClip (it.clipId, it.stretchRatio, true, folder, report, it.stretchStart);
        }
        safe->timeline->repaint();
        juce::AlertWindow::showMessageBoxAsync (done > 0 ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, TRANS ("Allinea alla guida"),
                                                juce::String (done) + TRANS (" di ") + juce::String ((int) items.size()) + TRANS (" clip allineati.\n\n") + msg
                                                    + (done > 0 ? TRANS ("\nSe il risultato non ti convince, annulla con Modifica > Annulla.") : juce::String()));
    }), true);
}

void MainComponent::matchTrackLevel (int trackId)
{
    juce::PopupMenu m;
    m.addSectionHeader (TRANS ("Volume come l'originale"));
    m.addItem (1, TRANS ("Volume percepito (LUFS)"));
    m.addItem (2, TRANS ("Volume reale (picco)"));
    m.addSeparator();
    m.addItem (3, TRANS ("Ripristina il volume originale (0 dB)"));
    m.addSectionHeader (TRANS ("Timbro (stesso microfono)"));
    int guideId = -1;
    juce::PopupMenu others;
    for (auto& t : project->getSession().tracks)
    {
        if (t.id == trackId || t.clips.empty()) continue;
        if (guideId < 0 && t.live->trackType.load() == TrackGuide) guideId = t.id;
        others.addItem (1000 + t.id, t.name);
    }
    m.addItem (4, TRANS ("Equalizzazione come l'originale"), guideId >= 0);
    m.addSubMenu (TRANS ("Equalizzazione come la traccia"), others, others.getNumItems() > 0);
    m.addItem (5, TRANS ("Togli l'equalizzazione copiata"));
    juce::Component::SafePointer<MainComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, trackId, guideId] (int r)
    {
        if (safe == nullptr || r == 0) return;
        if (r == 4 || r >= 1000) { safe->matchTrackTone (trackId, r == 4 ? guideId : r - 1000); return; }
        if (r == 5) { if (auto* t = safe->project->findTrack (trackId)) safe->removeToneMatch (*t->live); return; }
        if (r == 3)
        {
            if (! safe->project->resetClipGains (trackId)) safe->showError (TRANS ("La traccia e' bloccata o congelata."));
            return;
        }
        bool haveGuide = false;
        for (auto& t : safe->project->getSession().tracks) haveGuide = haveGuide || (t.id != trackId && t.live->trackType.load() == TrackGuide && ! t.clips.empty());
        if (! haveGuide) { safe->showError (TRANS ("Serve una traccia Guida con il dialogo originale.\n\nImposta il tipo della traccia su Guida (clic destro sulla traccia, Tipo di traccia) e mettici l'audio di riferimento.")); return; }
        safe->project->matchLevelToGuide (trackId, r == 2, [safe] (juce::String note)
        {
            if (safe != nullptr && note.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Volume come l'originale"), note);
        });
    });
}

void MainComponent::removeToneMatch (TrackLive& live)
{
    if (const auto chain = live.getChain())
        for (int i = (int) chain->slots.size(); --i >= 0;)
            if (const auto* fx = dynamic_cast<const BuiltinFx*> (chain->slots[(size_t) i]->plugin.get()); fx != nullptr && fx->eqFrom.isNotEmpty())
                pluginHost->removeSlot (live, i);
}

void MainComponent::matchTrackTone (int targetId, int sourceId)
{
    if (engine.isRecording()) return;
    const auto* source = project->findTrack (sourceId);
    if (source == nullptr) return;
    engine.stop();   // il rendering usa gli stessi plug-in del motore: il trasporto deve essere fermo
    const auto from = source->name;
    juce::Component::SafePointer<MainComponent> safe (this);
    project->matchTone (targetId, sourceId, [safe, targetId, from] (std::vector<float> gains, juce::String err)
    {
        if (safe == nullptr) return;
        if (err.isNotEmpty()) { safe->showError (err); return; }
        auto* t = safe->project->findTrack (targetId);
        if (t == nullptr || (int) gains.size() != BuiltinFx::numBands) return;
        BuiltinFx eq (BuiltinFx::CurveEq);
        eq.eqFrom = from;
        for (int i = 0; i < BuiltinFx::numBands; ++i)
            if (auto* p = eq.param (BuiltinFx::bandId (i))) p->setValueNotifyingHost (p->convertTo0to1 (gains[(size_t) i]));
        juce::MemoryBlock state;
        eq.getStateInformation (state);
        safe->removeToneMatch (*t->live);
        safe->pluginHost->addBuiltin (t->live, BuiltinFx::CurveEq, [safe, from] (juce::String problem)
        {
            if (safe != nullptr && problem.isEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Equalizzazione copiata"),
                    TRANS ("Timbro copiato da: ") + from + "\n\n" + TRANS ("Nella catena della traccia c'e' l'Equalizzatore a curva: con Intensita' si attenua o si rinforza, e si puo' ritoccare, spegnere o togliere."));
        }, state.toBase64Encoding());
    });
}

int64_t MainComponent::singleSelectedClip() const
{
    return project->selection.size() == 1 ? *project->selection.begin() : 0;
}

void MainComponent::alignPhrasesSelected()
{
    bool haveGuide = false;
    for (auto& t : project->getSession().tracks) haveGuide = haveGuide || (t.live->trackType.load() == TrackGuide && ! t.clips.empty());
    if (! haveGuide) { showError (TRANS ("Serve una traccia Guida con il dialogo originale.\n\nImposta il tipo della traccia su Guida (clic destro sulla traccia, Tipo di traccia) e mettici l'audio di riferimento.")); return; }

    std::vector<int64_t> ids (project->selection.begin(), project->selection.end());
    if (ids.empty())
        if (const auto* cue = project->findCue (project->selectedCueId))
            for (auto& t : project->getSession().tracks)
                for (auto& c : t.clips) if (c.cueId == cue->id && c.takeNo == cue->activeTake) ids.push_back (c.id);
    if (ids.empty()) { showError (TRANS ("Seleziona i clip da allineare (o un cue ADR con un take attivo).")); return; }

    auto* aw = new juce::AlertWindow (TRANS ("Allinea frase per frase"), TRANS ("Ogni frase del take viene portata sulla frase corrispondente della guida: il clip si sposta e le pause fra le frasi si accorciano o si allungano (Time Warp, senza cambiare il tono). Annullabile."),
                                      juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("range", "1500", TRANS ("Spostamento massimo (millisecondi)"));
    aw->addButton (TRANS ("Allinea"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, ids] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        const double range = juce::jlimit (50.0, 5000.0, aw->getTextEditorContents ("range").replaceCharacter (',', '.').getDoubleValue()) / 1000.0;
        auto& p = *safe->project;
        const auto items = align::alignPhrases (p, ids, range, 0.55);
        const auto folder = p.mediaFolder ("Elaborati");
        auto report = [safe] (juce::String err) { if (safe != nullptr && err.isNotEmpty()) safe->showError (err); };
        int done = 0;
        juce::String msg;
        for (auto& it : items)
        {
            const auto* c = p.findClip (it.clipId);
            const juce::String name = c != nullptr && c->asset != nullptr ? c->asset->name : juce::String ("clip");
            msg << name << ": " << it.note << "\n";
            if (it.newStart < 0) continue;
            if (! it.anchors.empty()) { p.warpClip (it.clipId, it.anchors, folder, report, it.newStart); ++done; }
            else if (c != nullptr && it.newStart != c->start) { p.beginEdit(); p.findClip (it.clipId)->start = it.newStart; p.changed(); ++done; }
        }
        safe->timeline->repaint();
        juce::AlertWindow::showMessageBoxAsync (done > 0 ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, TRANS ("Allinea frase per frase"),
                                                juce::String (done) + TRANS (" di ") + juce::String ((int) items.size()) + TRANS (" clip allineati.\n\n") + msg
                                                    + (done > 0 ? TRANS ("\nSe il risultato non ti convince, annulla con Modifica > Annulla.") : juce::String()));
    }), true);
}

void MainComponent::autoDuckDialog()
{
    bool haveDialogue = false;
    for (auto& t : project->getSession().tracks) haveDialogue = haveDialogue || (t.live->trackType.load() == TrackDialogue && ! t.clips.empty());
    if (! haveDialogue) { showError (TRANS ("Serve almeno una traccia Dialoghi con dei clip.\n\nImposta il tipo delle tracce con i dialoghi su Dialoghi (clic destro sulla traccia, Tipo di traccia).")); return; }

    auto* aw = new juce::AlertWindow (TRANS ("Ducking automatico"), TRANS ("Abbassa M&E ed Effetti quando parlano i Dialoghi, scrivendo l'automazione del volume (annullabile)."), juce::MessageBoxIconType::NoIcon);
    duck::Settings d;
    aw->addTextEditor ("depth", juce::String (d.depthDb, 0), TRANS ("Quanto abbassare il fondo (dB)"));
    aw->addTextEditor ("thr", juce::String (d.thresholdDb, 0), TRANS ("Soglia del dialogo (dBFS: sotto e' silenzio)"));
    aw->addTextEditor ("atk", juce::String ((int) (d.attackSec * 1000.0)), TRANS ("Discesa (ms)"));
    aw->addTextEditor ("rel", juce::String ((int) (d.releaseSec * 1000.0)), TRANS ("Risalita (ms)"));
    aw->addButton (TRANS ("Applica"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        auto num = [aw] (const char* n) { return aw->getTextEditorContents (n).replaceCharacter (',', '.').getDoubleValue(); };
        duck::Settings st;
        st.depthDb = juce::jlimit (1.0, 40.0, std::abs (num ("depth")));
        st.thresholdDb = juce::jlimit (-80.0, -10.0, num ("thr"));
        st.attackSec = juce::jlimit (0.02, 3.0, num ("atk") / 1000.0);
        st.releaseSec = juce::jlimit (0.05, 5.0, num ("rel") / 1000.0);
        const int n = duck::apply (*safe->project, st, safe->project->selectedTrackId);
        safe->timeline->repaint();
        juce::AlertWindow::showMessageBoxAsync (n > 0 ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, TRANS ("Ducking automatico"),
            n > 0 ? TRANS ("Automazione del volume scritta su ") + juce::String (n) + (n == 1 ? TRANS (" traccia") : TRANS (" tracce")) + TRANS (".\nLe tracce sono in modalita' lettura: la curva si vede e si modifica nella corsia VOL.\n\nPer togliere tutto: Modifica > Annulla.")
                  : TRANS ("Non ho trovato parlato sopra la soglia, oppure non ci sono tracce M&E / Effetti (o una traccia selezionata) su cui scrivere."));
    }), true);
}

namespace
{
/** Riconoscimento delle voci (maschile / femminile) sui clip scelti, in un thread con barra di avanzamento. */
class VoiceJob : public juce::ThreadWithProgressWindow
{
public:
    struct Src { int64_t clipId; AssetPtr asset; int64_t offset, length; };
    VoiceJob (std::vector<Src> s, double r, std::function<void (std::vector<Project::VoiceSet>, bool)> d)
        : juce::ThreadWithProgressWindow (TRANS ("Riconoscimento delle voci..."), true, true), srcs (std::move (s)), rate (r), done (std::move (d)) {}
    void run() override
    {
        for (size_t i = 0; i < srcs.size(); ++i)
        {
            setProgress ((double) i / (double) srcs.size());
            if (threadShouldExit()) { cancelled = true; return; }
            Project::VoiceSet vs;
            vs.clipId = srcs[i].clipId;
            vs.voices = gender::analyse (srcs[i].asset->audio, srcs[i].offset, srcs[i].length, rate);
            sets.push_back (std::move (vs));
        }
    }
    void threadComplete (bool) override { if (done) done (std::move (sets), cancelled); }

private:
    std::vector<Src> srcs;
    double rate;
    std::function<void (std::vector<Project::VoiceSet>, bool)> done;
    std::vector<Project::VoiceSet> sets;
    bool cancelled = false;
};
} // namespace

void MainComponent::splitVoicesDialog()
{
    if (voiceJob != nullptr) return;
    std::vector<VoiceJob::Src> srcs;
    for (auto id : project->selection)
    {
        auto* c = project->findClip (id);
        if (c == nullptr || c->asset == nullptr || c->asset->offline || c->muted || c->rejected || c->length <= 0 || ! Project::isDialogueStem (*c)) continue;
        const int64_t len = juce::jmin (c->length, c->asset->length() - c->offset);
        if (len > 0) srcs.push_back ({ id, c->asset, c->offset, len });
    }
    if (srcs.empty()) { showError (TRANS ("Le voci si dividono solo sui Dialoghi gia' separati: prima usa Modifica > Separa dialoghi / musica / effetti, poi seleziona i clip della traccia Dialoghi.")); return; }

    auto* aw = new juce::AlertWindow (TRANS ("Dividi le voci in maschile e femminile"),
        TRANS ("Riconosce dal tono se parla una voce maschile o femminile, frase per frase, e crea due tracce: Voce maschile e Voce femminile. Lavora sui Dialoghi separati (parlato pulito). Non divide due persone che parlano insieme; le frasi incerte hanno un punto interrogativo nel nome del clip."),
        juce::MessageBoxIconType::NoIcon);
    aw->addComboBox ("mute", { TRANS ("Silenzia i clip originali"), TRANS ("Lascia i clip originali") }, TRANS ("Clip originali"));
    aw->addButton (TRANS ("Dividi"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, srcs] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        const bool mute = aw->getComboBoxComponent ("mute") == nullptr || aw->getComboBoxComponent ("mute")->getSelectedItemIndex() == 0;
        safe->voiceJob = std::make_unique<VoiceJob> (srcs, safe->project->getSampleRate(), [safe, mute] (std::vector<Project::VoiceSet> sets, bool cancelled)
        {
            juce::MessageManager::callAsync ([safe, sets = std::move (sets), cancelled, mute]
            {
                if (safe == nullptr) return;
                safe->voiceJob.reset();
                if (cancelled) return;
                int unsure = 0, segs = 0;
                for (auto& s : sets) for (auto& v : s.voices) { ++segs; unsure += v.uncertain ? 1 : 0; }
                const int made = safe->project->addVoiceTracks (sets, mute);
                if (made == 0) { safe->showError (TRANS ("Non ho trovato voci di genere diverso: i clip hanno una voce sola (o il tono non e' riconoscibile).")); return; }
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Voci"),
                    juce::String (made) + " " + TRANS ("tracce create (voce maschile e femminile).") + "\n"
                    + juce::String (segs) + " " + TRANS ("parti, di cui") + " " + juce::String (unsure) + " " + TRANS ("incerte (hanno un ? nel nome del clip): controllale e, se serve, trascinale sull'altra traccia."));
            });
        });
        safe->voiceJob->launchThread();
    }), true);
}

void MainComponent::levelTrackDialog (std::vector<int> wanted)
{
    if (levelJob != nullptr) return;
    if (wanted.empty()) wanted = project->selectedTracks();
    std::vector<int> ids;
    for (int id : wanted)
        if (auto* t = project->findTrack (id); t != nullptr && ! t->clips.empty()) ids.push_back (id);
    if (ids.empty()) { showError (TRANS ("Seleziona una o piu' tracce con dei clip da livellare.")); return; }

    auto* aw = new juce::AlertWindow (TRANS ("Livella il volume della traccia"),
        TRANS ("Analizza il loudness e scrive un'automazione del volume che rende uniforme il livello percepito (annullabile). Nelle pause il volume si abbassa per ridurre fruscio e rumori."), juce::MessageBoxIconType::NoIcon);
    aw->addComboBox ("target", { TRANS ("Automatico (livello mediano del parlato)"), "-16 LUFS", "-20 LUFS", "-23 LUFS (EBU R128)", "-24 LUFS", "-27 LUFS (dialoghi Netflix)" }, TRANS ("Obiettivo"));
    aw->addTextEditor ("boost", "9", TRANS ("Massimo aumento (dB)"));
    aw->addTextEditor ("cut", "9", TRANS ("Massima riduzione (dB)"));
    aw->addComboBox ("react", { TRANS ("Lenta"), TRANS ("Media"), TRANS ("Rapida") }, TRANS ("Velocita' di reazione"));
    if (auto* c = aw->getComboBoxComponent ("react")) c->setSelectedItemIndex (1, juce::dontSendNotification);
    aw->addComboBox ("pause", { TRANS ("Abbassa di 6 dB"), TRANS ("Abbassa di 12 dB"), TRANS ("Abbassa di 20 dB"), TRANS ("Lascia il livello della frase") }, TRANS ("Nelle pause"));
    if (auto* c = aw->getComboBoxComponent ("pause")) c->setSelectedItemIndex (1, juce::dontSendNotification);
    aw->addButton (TRANS ("Livella"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, ids] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        auto num = [aw] (const char* n) { return aw->getTextEditorContents (n).replaceCharacter (',', '.').getDoubleValue(); };
        level::Request rq;
        rq.snapshot = safe->project->getSession().cloneDetached();
        rq.trackIds = ids;
        rq.rate = safe->project->getSampleRate();
        rq.totalSamples = safe->project->getSession().endSample() + (int64_t) (0.5 * rq.rate);
        const int ti = aw->getComboBoxComponent ("target") != nullptr ? aw->getComboBoxComponent ("target")->getSelectedItemIndex() : 0;
        static const double targets[] = { 0.0, -16.0, -20.0, -23.0, -24.0, -27.0 };
        rq.settings.autoTarget = ti <= 0;
        rq.settings.targetLufs = targets[juce::jlimit (0, 5, ti)];
        rq.settings.maxBoostDb = juce::jlimit (0.0, 24.0, std::abs (num ("boost")));
        rq.settings.maxCutDb = juce::jlimit (0.0, 24.0, std::abs (num ("cut")));
        rq.settings.reaction = aw->getComboBoxComponent ("react") != nullptr ? aw->getComboBoxComponent ("react")->getSelectedItemIndex() : 1;
        const int pz = aw->getComboBoxComponent ("pause") != nullptr ? aw->getComboBoxComponent ("pause")->getSelectedItemIndex() : 1;
        static const double pauseLevels[] = { -6.0, -12.0, -20.0 };
        rq.settings.lowerPauses = pz >= 0 && pz <= 2;
        rq.settings.pauseDb = pauseLevels[juce::jlimit (0, 2, pz)];
        if (safe->project->exportOut > safe->project->exportIn && safe->project->exportIn >= 0) { rq.from = safe->project->exportIn; rq.to = safe->project->exportOut; }
        const int64_t from = rq.from, to = rq.to;
        safe->levelJob = std::make_unique<level::Job> (std::move (rq), [safe, from, to] (level::Outcome o)
        {
            juce::MessageManager::callAsync ([safe, o, from, to]
            {
                if (safe == nullptr) return;
                safe->levelJob.reset();
                if (! o.ok) { if (! o.cancelled) safe->showError (o.message); return; }
                if (o.curves.empty()) { safe->showError (o.message); return; }
                int clamped = 0;
                level::apply (*safe->project, o.curves, from, to, &clamped);
                safe->timeline->repaint();
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Livello del volume"), level::summary (o.curves, clamped));
            });
        });
        safe->levelJob->launchThread();
    }), true);
}

void MainComponent::detectVideoCuts()
{
    auto video = project->getSession().video;
    if (video == nullptr) { showError (TRANS ("Importa prima un video.")); return; }
    if (videoJob != nullptr || exportJob != nullptr) return;

    auto* aw = new juce::AlertWindow (TRANS ("Rileva i tagli del video"), TRANS ("Cerca i cambi di inquadratura e mette un marker su ciascuno. Con un film lungo puo' volerci qualche minuto."), juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("sens", "5", TRANS ("Sensibilita' (da 1 a 10: piu' alta = piu' tagli, anche dissolvenze veloci)"));
    aw->addButton (TRANS ("Analizza"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton (TRANS ("Annulla"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, video] (int r)
    {
        if (r != 1 || safe == nullptr) return;
        const double sens = (juce::jlimit (1.0, 10.0, aw->getTextEditorContents ("sens").replaceCharacter (',', '.').getDoubleValue()) - 1.0) / 9.0;
        safe->cutJob = std::make_unique<CutJob> (video->file, sens, [safe, video] (bool ok, std::vector<double> cuts, juce::String err)
        {
            juce::MessageManager::callAsync ([safe, video, ok, cuts, err]
            {
                if (safe == nullptr) return;
                safe->cutJob.reset();
                if (! ok) { if (err != TRANS ("Analisi annullata.")) safe->showError (err); return; }
                const double rate = safe->project->getSampleRate();
                std::vector<std::pair<int64_t, juce::String>> marks;
                int n = 0;
                for (auto t : cuts) marks.emplace_back ((int64_t) std::llround ((t + video->offsetSec) * rate), TRANS ("Taglio ") + juce::String (++n));
                safe->project->addMarkers (marks, juce::Colour (0xff7aa7c7));
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Tagli del video"),
                    cuts.empty() ? juce::String (TRANS ("Non ho trovato tagli. Prova ad aumentare la sensibilita'.")) : TRANS ("Ho aggiunto ") + juce::String ((int) cuts.size()) + TRANS (" marker sui cambi di inquadratura.\n\nSi vedono nel righello e nel menu Marker; se sono troppi o troppo pochi, annulla e cambia la sensibilita'."));
            });
        });
        safe->cutJob->launchThread();
    }), true);
}

void MainComponent::exportCueSheet()
{
    const auto base = (project->getFile() == juce::File() ? juce::String ("ADR") : project->getFile().getFileNameWithoutExtension()) + "_foglio_cue";
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Salva il foglio cue (si apre nel browser: stampa o salva come PDF)"),
                                                   juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (base).withFileExtension ("html"), "*.html");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe, base] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        f = f.withFileExtension ("html");
        if (! f.replaceWithText (cuesheet::buildHtml (*safe->project, TRANS ("Foglio cue - ") + base.replace ("_foglio_cue", "")))) { safe->showError (TRANS ("Impossibile scrivere il file.")); return; }
        juce::URL (f).launchInDefaultBrowser();
    });
}

void MainComponent::newFromTemplate (int index)
{
    const auto& list = dub::templates();
    if (index < 0 || index >= (int) list.size()) return;
    juce::Component::SafePointer<MainComponent> safe (this);
    confirmDiscard ([safe, index]
    {
        if (safe == nullptr) return;
        safe->engine.stop();
        safe->engine.setPosition (0);
        dub::applyTemplate (*safe->project, dub::templates()[(size_t) index]);
        safe->pendingFit = true;
        safe->layoutAll();
    });
}

namespace
{
int activeRating (const Project& p, const AdrCue& c)
{
    for (auto& i : p.takeInfos (c.id)) if (i.takeNo == c.activeTake) return i.rating;
    return 0;
}
int rejectedCount (const Project& p, int cueId)
{
    int n = 0;
    for (auto& i : p.takeInfos (cueId)) n += i.rejected ? 1 : 0;
    return n;
}
}

void MainComponent::exportAdrCsv()
{
    const auto base = (project->getFile() == juce::File() ? juce::String ("ADR") : project->getFile().getFileNameWithoutExtension()) + "_cue_sheet";
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Esporta cue sheet ADR"), juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (base).withFileExtension ("csv"), "*.csv");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        auto& p = *safe->project;
        const double rate = p.getSampleRate();
        juce::String csv = TRANS ("Cue;Stato;Personaggio;Scena;Rullo;TC In;TC Out;Durata (s);Take attivo;Valutazione;Take totali;Take scartati;Dialogo;Note\n");
        for (auto& c : p.getSession().cues)
            csv << c.number << ";" << adrStatusName (c.status) << ";" << csvField (c.character) << ";" << csvField (c.scene) << ";" << csvField (c.reel) << ";"
                << p.formatTc ((double) c.inPos / rate) << ";" << p.formatTc ((double) c.outPos / rate) << ";" << juce::String ((double) (c.outPos - c.inPos) / rate, 2) << ";"
                << c.activeTake << ";" << activeRating (p, c) << ";" << p.takeCount (c.id) << ";" << rejectedCount (p, c.id) << ";" << csvField (c.dialogue) << ";" << csvField (c.notes) << "\n";
        if (! f.withFileExtension ("csv").replaceWithText (csv)) safe->showError (TRANS ("Impossibile scrivere il file."));
    });
}

juce::String adrToProToolsText (const Project& p, const juce::String& sessionName)
{
    const double rate = p.getSampleRate();
    static const char* const tcNames[] = { "23.976 Frame", "24 Frame", "25 Frame", "29.97 Frame", "29.97 Drop Frame", "30 Frame", "50 Frame", "60 Frame" };
    juce::String t;
    t << TRANS ("SESSION NAME:\t") << sessionName << "\n";
    t << TRANS ("SAMPLE RATE:\t") << juce::String (rate, 6) << "\n";
    t << TRANS ("BIT DEPTH:\t24-bit\n");
    t << TRANS ("SESSION START TIMECODE:\t") << p.formatTc (0.0) << "\n";
    t << TRANS ("TIMECODE FORMAT:\t") << tcNames[juce::jlimit (0, 7, p.tcFormat)] << "\n\n\n";
    t << "M A R K E R S  L I S T I N G\n";
    t << TRANS ("#   \tLOCATION     \tTIME REFERENCE      \tUNITS    \tNAME                             \tCOMMENTS\n");
    for (auto& c : p.getSession().cues)
    {
        juce::String com = "CHARACTER: " + c.character + TRANS (" | SCENE: ") + c.scene + TRANS (" | OUT: ") + p.formatTc ((double) c.outPos / rate);
        if (c.reel.isNotEmpty()) com << TRANS (" | REEL: ") << c.reel;
        if (c.dialogue.isNotEmpty()) com << TRANS (" | DIALOGUE: ") << c.dialogue.replaceCharacters ("\r\n\t|", "    ");
        if (c.notes.isNotEmpty()) com << TRANS (" | NOTES: ") << c.notes.replaceCharacters ("\r\n\t|", "    ");
        t << c.number << "\t" << p.formatTc ((double) c.inPos / rate) << "\t" << juce::String ((int64_t) std::llround (p.tcStartSec * rate) + c.inPos)
          << "\tSamples\t" << c.character << "\t" << com << "\n";
    }
    return t;
}

void MainComponent::exportAdrProTools()
{
    const auto base = (project->getFile() == juce::File() ? juce::String ("ADR") : project->getFile().getFileNameWithoutExtension()) + "_ADR_markers";
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Esporta cue come testo Pro Tools"), juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile (base).withFileExtension ("txt"), "*.txt");
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [safe] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (safe == nullptr || f == juce::File()) return;
        const auto name = safe->project->getFile() == juce::File() ? juce::String (TRANS ("Sessione")) : safe->project->getFile().getFileNameWithoutExtension();
        if (! f.withFileExtension ("txt").replaceWithText (adrToProToolsText (*safe->project, name))) safe->showError (TRANS ("Impossibile scrivere il file."));
    });
}

int exportAdrTakes (const Project& p, const juce::File& folder, juce::StringArray& errors)
{
    const double rate = p.getSampleRate();
    juce::WavAudioFormat wav;
    int count = 0;
    folder.createDirectory();
    for (auto& cue : p.getSession().cues)
    {
        if (cue.activeTake <= 0) continue;
        for (auto& tr : p.getSession().tracks)
            for (auto& c : tr.clips)
            {
                if (c.cueId != cue.id || c.takeNo != cue.activeTake || c.asset == nullptr) continue;
                const auto name = juce::File::createLegalFileName (juce::String::formatted ("%02d_", cue.number) + (cue.character.isEmpty() ? juce::String ("ADR") : cue.character)
                                                                   + (cue.scene.isEmpty() ? juce::String() : "_sc" + cue.scene) + "_T" + juce::String (c.takeNo)) + ".wav";
                auto file = folder.getNonexistentChildFile (name.upToLastOccurrenceOf (".", false, false), ".wav", false);

                // BWF: la time reference e' la posizione in campioni dalla mezzanotte (inizio sessione + posizione sulla timeline)
                const int64_t ref = (int64_t) std::llround (p.tcStartSec * rate) + c.start;
                juce::StringPairArray meta;
                meta.set (juce::WavAudioFormat::bwavTimeReference, juce::String (ref));
                meta.set (juce::WavAudioFormat::bwavDescription, "ADR " + juce::String (cue.number) + " " + cue.character + " " + cue.scene);
                meta.set (juce::WavAudioFormat::bwavOriginator, "ADR Dub Studio");
                meta.set (juce::WavAudioFormat::bwavOriginatorRef, "ADR" + juce::String (cue.number));
                meta.set (juce::WavAudioFormat::bwavOriginationDate, juce::Time::getCurrentTime().formatted ("%Y-%m-%d"));
                meta.set (juce::WavAudioFormat::bwavOriginationTime, juce::Time::getCurrentTime().formatted ("%H:%M:%S"));

                std::unique_ptr<juce::FileOutputStream> os (file.createOutputStream());
                std::unique_ptr<juce::AudioFormatWriter> w;
                if (os != nullptr) w.reset (wav.createWriterFor (os.get(), rate, (unsigned) c.asset->numChannels(), 24, meta, 0));
                if (w == nullptr) { errors.add (TRANS ("Impossibile creare ") + file.getFileName()); continue; }
                os.release();

                if (c.asset->offline) { errors.add (TRANS ("Il file di ") + c.asset->name + TRANS (" non e' stato trovato: il take non si puo' esportare.")); continue; }
                juce::AudioBuffer<float> buf (c.asset->numChannels(), (int) c.length);
                for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                    buf.copyFrom (ch, 0, c.asset->audio, ch, (int) c.offset, (int) c.length);
                buf.applyGain (juce::Decibels::decibelsToGain (c.gainDb));
                w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
                w.reset();
                ++count;
            }
    }
    return count;
}

void MainComponent::exportAdrBwf()
{
    chooser = std::make_unique<juce::FileChooser> (TRANS ("Cartella di destinazione dei take ADR"), juce::File::getSpecialLocation (juce::File::userDesktopDirectory));
    juce::Component::SafePointer<MainComponent> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& fc)
    {
        auto dir = fc.getResult();
        if (safe == nullptr || dir == juce::File()) return;
        juce::StringArray errors;
        const int n = exportAdrTakes (*safe->project, dir, errors);
        juce::String msg = n == 0 ? juce::String (TRANS ("Nessun take attivo da esportare.")) : TRANS ("Esportati ") + juce::String (n) + TRANS (" file BWF (24 bit) in ") + dir.getFullPathName()
                                                                                       + TRANS (".\n\nOgni file porta il timecode della posizione sulla timeline: in Pro Tools si importano con Spot e \"Timecode\" oppure \"Original Time Stamp\".");
        if (errors.size() > 0) msg << "\n\n" << errors.joinIntoString ("\n");
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, TRANS ("Esporta take ADR"), msg);
    });
}

std::vector<int64_t> MainComponent::sortedMarkerPositions() const
{
    std::vector<int64_t> v;
    for (auto& m : project->getSession().markers) v.push_back (m.pos);
    std::sort (v.begin(), v.end());
    return v;
}

void MainComponent::refreshTransportFields (bool force)
{
    const int64_t pos = engine.getPosition();
    if (! tcEdit.hasKeyboardFocus (true))
        tcEdit.setText (project->formatTc ((double) pos / project->getSampleRate()), false);
    if (! markerEdit.hasKeyboardFocus (true))
    {
        // numero dell'ultimo marker raggiunto dalla testina (vuoto prima del primo)
        const auto v = sortedMarkerPositions();
        const auto n = (int) (std::upper_bound (v.begin(), v.end(), pos) - v.begin());
        markerEdit.setText (n > 0 ? juce::String (n) : juce::String(), false);
    }
    if (force) strip.repaint();
}

void MainComponent::goToMarkerNumber()
{
    const auto v = sortedMarkerPositions();
    const int n = markerEdit.getText().getIntValue();
    if (n < 1 || n > (int) v.size())
    {
        juce::LookAndFeel::getDefaultLookAndFeel().playAlertSound();
        markerEdit.selectAll();
        return;
    }
    engine.setPosition (v[(size_t) n - 1]);
    grabKeyboardFocus();
    refreshTransportFields (true);
}

void MainComponent::commitTcEdit()
{
    auto text = tcEdit.getText().trim();
    if (text.containsOnly ("0123456789") && text.length() <= 8)   // solo cifre: "1000000" -> 01:00:00:00, come nelle DAW
    {
        text = text.paddedLeft ('0', 8);
        text = text.substring (0, 2) + ":" + text.substring (2, 4) + ":" + text.substring (4, 6) + ":" + text.substring (6);
    }
    double sec = 0.0;
    if (! timecodeToSeconds (text, project->tcFmt(), sec))
    {
        juce::LookAndFeel::getDefaultLookAndFeel().playAlertSound();
        tcEdit.selectAll();
        return;
    }
    engine.setPosition ((int64_t) std::llround (juce::jmax (0.0, sec - project->tcStartSec) * project->getSampleRate()));
    grabKeyboardFocus();
    refreshTransportFields (true);
    repaint (timeBox);
}

void MainComponent::layoutStrip()
{
    auto b = strip.getLocalBounds().reduced (8, 4);
    stripPosBtn.setBounds (b.removeFromRight (26));
    b.removeFromRight (8);
    // controlli al centro della barra (senza finire sotto il pulsante a destra)
    const int x = juce::jlimit (b.getX(), juce::jmax (b.getX(), b.getRight() - stripControlsW), strip.getWidth() / 2 - stripControlsW / 2);
    b = juce::Rectangle<int> (x, b.getY(), stripControlsW, b.getHeight());
    auto put = [&b] (juce::Component& c, int w, int gap = 4) { c.setBounds (b.removeFromLeft (w)); b.removeFromLeft (gap); };
    put (rewindBtn, 32); put (playBtn, 38); put (pauseBtn, 32); put (stopBtn, 32); put (recBtn, 38, 16);
    for (auto* sb : { &prevMarkBtn, &nextMarkBtn, &stripPosBtn }) sb->getProperties().set ("square", true);   // come i tasti del trasporto
    tcCaption = b.removeFromLeft (66);
    put (tcEdit, 130, 16);
    markerCaption = b.removeFromLeft (56);
    put (prevMarkBtn, 26); put (markerEdit, 44); put (nextMarkBtn, 26, 8);
    countBox = b.removeFromLeft (50);
}

void MainComponent::paintStrip (juce::Graphics& g)
{
    g.fillAll (panelHi);
    g.setColour (border);
    if (stripPos != stripFloating)
    {
        g.drawHorizontalLine (0, 0.0f, (float) strip.getWidth());
        g.drawHorizontalLine (strip.getHeight() - 1, 0.0f, (float) strip.getWidth());
    }
    drawCaption (g, TRANS ("TIMECODE"), tcCaption, juce::Justification::centredLeft);
    drawCaption (g, TRANS ("MARKER"), markerCaption, juce::Justification::centredLeft);
    const int n = (int) project->getSession().markers.size();
    drawCaption (g, n == 0 ? TRANS ("nessuno") : TRANS ("di ") + juce::String (n), countBox, juce::Justification::centredLeft);
}

void MainComponent::stripMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader (TRANS ("Posizione della barra"));
    m.addItem (1 + stripBelowMixer, TRANS ("Sotto il mixer"), true, stripPos == stripBelowMixer);
    m.addItem (1 + stripAboveMixer, TRANS ("Sopra il mixer"), true, stripPos == stripAboveMixer);
    m.addItem (1 + stripTop, TRANS ("In alto"), true, stripPos == stripTop);
    m.addItem (1 + stripFloating, TRANS ("Staccata (finestra sempre in primo piano)"), true, stripPos == stripFloating);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&stripPosBtn),
                     [safe = juce::Component::SafePointer<MainComponent> (this)] (int r) { if (safe != nullptr && r > 0) safe->setStripPos (r - 1); });
}

void MainComponent::setStripPos (int pos)
{
    pos = juce::jlimit (0, (int) stripFloating, pos);
    if (pos == stripFloating && stripWindow == nullptr)
    {
        // chiudendo la finestra la barra torna sotto il mixer (asincrono: la finestra non si distrugge dentro il suo callback)
        stripWindow = std::make_unique<BoothWindow> (TRANS ("Trasporto - ADR Dub Studio"), [safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->setStripPos (stripBelowMixer); });
        }, 0, false);   // titolo disegnato dall'app e nessun pulsante (su macOS il verde resterebbe): si riaggancia dal menu "⋯"
        removeChildComponent (&strip);
        stripWindow->setContentNonOwned (&strip, false);
        stripWindow->setResizable (true, false);
        stripWindow->setAlwaysOnTop (true);
        stripWindow->addKeyListener (commandManager.getKeyMappings());
        const auto sb = getScreenBounds();
        stripWindow->setContentComponentSize (stripContentW, stripH);
        stripWindow->setTopLeftPosition (sb.getCentreX() - stripWindow->getWidth() / 2, sb.getBottom() - stripWindow->getHeight() - 80);
        stripWindow->setVisible (true);
        // i limiti si applicano alla finestra con titolo e bordi di sistema (le misure del componente sono solo il contenuto)
        const auto frame = stripWindow->getPeer() != nullptr ? stripWindow->getPeer()->getFrameSize() : juce::BorderSize<int>();
        const auto inner = stripWindow->getContentComponentBorder();   // titolo/bordi disegnati dall'app (zero con il titolo di sistema)
        const int fw = frame.getLeftAndRight() + inner.getLeftAndRight(), fh = frame.getTopAndBottom() + inner.getTopAndBottom();
        stripWindow->setResizeLimits (stripContentW + fw, stripH + fh, 4000, stripH + fh);   // si allarga, ma resta alta quanto la barra
        stripWindow->setContentComponentSize (stripContentW, stripH);
    }
    else if (pos != stripFloating && stripWindow != nullptr)
    {
        stripWindow->clearContentComponent();
        stripWindow.reset();
        addAndMakeVisible (strip);
    }
    stripPos = pos;
    settings().setValue ("transportPos", pos);
    settings().saveIfNeeded();
    layoutAll();
    strip.repaint();
}

void MainComponent::snapshotDemo (const juce::File& dir, const juce::File& takesFolder, const juce::File& cueFile)
{
    dir.createDirectory();
    project->tcFormat = tcFormatForFps (24.0);
    project->tcStartSec = 3600.0;
    if (! project->getSession().tracks.empty()) project->renameTrack (project->getSession().tracks.front().id, TRANS ("Guida"));
    {
        juce::StringArray w;
        project->addCues (adr::toCues (adr::parse (cueFile.loadFileAsString()), *project, project->getSampleRate(), 4.0, w), true);
    }
    juce::Component::SafePointer<MainComponent> safe (this);
    auto save = [safe, dir] (const juce::String& name)
    {
        if (safe == nullptr) return;
        juce::PNGImageFormat png;
        const auto f = dir.getChildFile (name + ".png");
        f.deleteFile();
        if (auto os = f.createOutputStream()) png.writeImageToStream (safe->createComponentSnapshot (safe->getLocalBounds(), true, 2.0f), *os);
    };
    project->addMarker ((int64_t) (project->getSampleRate() * 7.0), "Scena 2");
    project->addMarker ((int64_t) (project->getSampleRate() * 21.0), "Scena 3");
    int d = 0;
    auto found = takes::scan (project->getFormats(), takesFolder, d);
    auto plan = std::make_shared<takes::Plan> (takes::plan (*project, found));
    project->importTakes (plan->items, [safe, save, dir] (juce::StringArray, int)
    {
        if (safe == nullptr) return;
        auto& s = safe->project->getSession();
        if (s.cues.size() > 1) safe->project->approveCues ({ s.cues[1].id }, true);
        const auto oldTheme = ThemeManager::currentId();
        juce::Timer::callAfterDelay (1500, [safe, save, oldTheme, dir]
        {
            if (safe == nullptr) return;
            safe->project->selectedCueId = 0;
            safe->timeline->zoomToFit();
            safe->engine.setPosition ((int64_t) (safe->project->getSampleRate() * 28.0));
            safe->repaint();
            juce::Timer::callAfterDelay (1500, [safe, save, oldTheme, dir]
            {
                if (safe == nullptr) return;
                save ("main");
                for (int k = 1; k <= 3; ++k)
                {
                    safe->timeline->demoState (k);
                    safe->timeline->zoomToFit();
                    safe->repaint();
                    save ("tool" + juce::String (k));
                }
                safe->timeline->setTool (Tool::Select);
                safe->timeline->demoState (0);
                if (! safe->project->getSession().cues.empty()) safe->goToAdrCue (safe->project->getSession().cues[0].id);
                juce::Timer::callAfterDelay (1500, [safe, save, oldTheme, dir]
                {
                    if (safe == nullptr) return;
                    save ("main_cue");
                    juce::Timer::callAfterDelay (200, [safe, save, oldTheme, dir]
                    {
                        for (auto& t : ThemeManager::all())
                            if (t.id == "light" || t.name == "Default 5")
                            {
                                ThemeManager::select (t.id);
                                if (safe != nullptr) { safe->resized(); safe->repaint(); }
                                save (t.name == "Default 5" ? "theme_d5" : "theme_light");
                            }
                        ThemeManager::select (oldTheme);
                        if (safe != nullptr) safe->snapshotWindows (dir); else juce::JUCEApplicationBase::quit();
                    });
                });
            });
        });
    });
}

void MainComponent::snapshotWindows (const juce::File& dir)
{
    juce::Component::SafePointer<MainComponent> safe (this);
    // salva il contenuto della finestra il cui titolo contiene 'title'; i dialoghi modali si chiudono da soli
    auto snap = [dir] (const juce::String& title, const juce::String& name) -> juce::TopLevelWindow*
    {
        for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
            if (auto* w = juce::TopLevelWindow::getTopLevelWindow (i))
                if (w->getName().contains (title))
                    if (auto* dw = dynamic_cast<juce::DocumentWindow*> (w))
                        if (auto* c = dw->getContentComponent())
                        {
                            juce::PNGImageFormat png;
                            const auto f = dir.getChildFile (name + ".png");
                            f.deleteFile();
                            if (auto os = f.createOutputStream()) png.writeImageToStream (c->createComponentSnapshot (c->getLocalBounds(), true, 2.0f), *os);
                            if (auto* d = dynamic_cast<juce::DialogWindow*> (w)) d->exitModalState (0);
                            return w;
                        }
        return nullptr;
    };
    auto steps = std::make_shared<std::vector<std::function<void()>>>();
    auto& s = project->getSession();
    const int edTrack = s.tracks.size() > 1 ? s.tracks[1].id : s.tracks.front().id;
    const int64_t edClip = s.tracks.size() > 1 && ! s.tracks[1].clips.empty() ? s.tracks[1].clips.front().id : 0;
    steps->push_back ([safe] { if (safe != nullptr) { if (! safe->project->getSession().cues.empty()) safe->goToAdrCue (safe->project->getSession().cues[0].id); safe->showAdrWindow(); } });
    steps->push_back ([safe, snap] { snap (TRANS ("Cue ADR - ADR Dub Studio"), "adr_selected"); if (safe != nullptr) { safe->adrPanel = nullptr; safe->adrWindow.reset(); safe->toggleScriptWindow(); } });
    steps->push_back ([safe, snap] { snap (TRANS ("Lettore copione - ADR Dub Studio"), "script"); if (safe != nullptr) { safe->scriptWindow.reset(); safe->togglePoolWindow(); } });
    steps->push_back ([safe, snap] { snap (TRANS ("Pool dei media - ADR Dub Studio"), "pool"); if (safe != nullptr) { safe->poolWindow.reset(); safe->toggleDirectorWindow(); } });
    steps->push_back ([safe, snap, edTrack] { snap (TRANS ("Mix del direttore - ADR Dub Studio"), "director"); if (safe != nullptr) { safe->directorWindow.reset(); safe->mixer->openEq (edTrack); } });
    steps->push_back ([safe, snap, edClip] { snap (TRANS (" - EQ e compressore"), "eq_editor"); if (safe != nullptr) { safe->project->selection = { edClip }; safe->project->sendChangeMessage(); safe->openSampleEditor (edClip); } });
    steps->push_back ([safe, edClip] { if (safe == nullptr || safe->sampleWindow == nullptr) return;
        if (auto* ed = dynamic_cast<SampleEditor*> (safe->sampleWindow->getContentComponent()))
            if (auto* c = safe->project->findClip (edClip)) ed->setSelection (c->length * 30 / 100, c->length * 62 / 100); });
    steps->push_back ([safe, snap] { snap (TRANS ("Sample Editor - "), "editor_wave");
        if (safe != nullptr && safe->sampleWindow != nullptr)
            if (auto* ed = safe->sampleWindow->getContentComponent())
                for (auto* ch : ed->getChildren()) if (auto* b = dynamic_cast<juce::TextButton*> (ch)) { b->triggerClick(); break; } });
    steps->push_back ([safe, snap] { snap (TRANS ("Sample Editor - "), "editor_spectro"); if (safe != nullptr) { safe->sampleWindow.reset(); safe->perform (juce::ApplicationCommandTarget::InvocationInfo (cmdInfoLine)); } });
    steps->push_back ([safe, snap] { snap (TRANS ("Info clip (Info Line)"), "infoline"); if (safe != nullptr) { safe->infoWindow.reset(); safe->showSessionSettings(); } });
    steps->push_back ([safe, snap] { snap (TRANS ("Impostazioni sessione: timecode e ADR"), "dlg_session_settings"); if (safe != nullptr) safe->workflowDialog(); });
    steps->push_back ([safe, snap] { snap (TRANS ("Flusso di lavoro del doppiaggio"), "workflow"); if (safe != nullptr) safe->checkSessionDialog(); });
    steps->push_back ([safe, snap] { snap (TRANS ("Controllo della sessione"), "dlg_check"); });
    auto run = std::make_shared<std::function<void (size_t)>>();
    *run = [steps, run] (size_t i)
    {
        if (i >= steps->size()) { juce::JUCEApplicationBase::quit(); return; }
        (*steps)[i]();
        juce::Timer::callAfterDelay (1500, [run, i] { (*run) (i + 1); });
    };
    (*run) (0);
}

void MainComponent::snapshotLayouts (const juce::File& dir)
{
    dir.createDirectory();
    juce::PNGImageFormat png;
    auto save = [&png] (const juce::Image& img, const juce::File& f) { f.deleteFile(); if (auto os = f.createOutputStream()) png.writeImageToStream (img, *os); };
    const int saved = stripPos;
    for (int p : { (int) stripBelowMixer, (int) stripAboveMixer, (int) stripTop })
    {
        stripPos = p;
        layoutAll();
        save (createComponentSnapshot (getLocalBounds(), true, 1.0f), dir.getChildFile ("main_pos" + juce::String (p) + ".png"));
    }
    stripPos = stripFloating;
    strip.setBounds (0, 0, stripContentW, stripH);
    save (strip.createComponentSnapshot (strip.getLocalBounds(), true, 1.0f), dir.getChildFile ("strip_floating.png"));
    stripPos = saved;
    layoutAll();
    {   // i tre layout (Compatto, Standard, Ampio) con qualche traccia
        while (project->getSession().tracks.size() < 4) project->addTrack();
        const int savedLayout = layoutIndex;
        for (int i = 0; i < (int) std::size (kLayouts); ++i)
        {
            applyLayout (i, true);
            save (createComponentSnapshot (getLocalBounds(), true, 1.0f), dir.getChildFile ("main_layout" + juce::String (i) + ".png"));
        }
        applyLayout (savedLayout, true);
    }
    // finestra staccata reale: stampa le misure, il contenuto deve avere l'altezza della barra
    const int savedPersist = settings().getIntValue ("transportPos", 0);
    setStripPos (stripFloating);
    if (stripWindow != nullptr)
        std::cout << "strip-finestra: " << stripWindow->getWidth() << "x" << stripWindow->getHeight()
                  << " contenuto " << strip.getWidth() << "x" << strip.getHeight() << std::endl;
    if (stripWindow != nullptr)
        save (stripWindow->createComponentSnapshot (stripWindow->getLocalBounds(), true, 1.0f), dir.getChildFile ("strip_window.png"));
    setStripPos (stripBelowMixer);
    settings().setValue ("transportPos", savedPersist);
    settings().saveIfNeeded();
    stripPos = saved;
    layoutAll();
}

} // namespace fc
