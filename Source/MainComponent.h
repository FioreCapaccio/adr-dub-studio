#pragma once

#include "License.h"
#include "StemSeparatorUi.h"
#include "LevelerUi.h"

#include "AdrPanel.h"
#include "InfoLine.h"
#include "AudioEngine.h"
#include "ExternalSync.h"
#include "ControlSurface.h"
#include "EditBar.h"
#include "ExportEngine.h"
#include "MixerView.h"
#include "ResourceMonitor.h"
#include "TimelineView.h"
#include "VideoViewer.h"

namespace fc
{
/** Maniglia orizzontale per ridimensionare un pannello trascinando. */
class PanelResizer : public juce::Component
{
public:
    std::function<void (int)> onDrag;      // spostamento verticale dall'inizio del trascinamento
    std::function<void()> onStart;
    PanelResizer() { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::bg);
        g.setColour (hover ? theme::blue : theme::border);
        g.fillRoundedRectangle (getLocalBounds().toFloat().withSizeKeepingCentre (48.0f, 3.0f), 1.5f);
    }
    void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
    void mouseDown (const juce::MouseEvent&) override { if (onStart) onStart(); }
    void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (e.getDistanceFromDragStartY()); }

private:
    bool hover = false;
};

/** Testo dei cue ADR nel formato dei marker di Pro Tools (rileggibile da adr::parse) e take attivi come BWF con timecode. */
juce::String adrToProToolsText (const Project&, const juce::String& sessionName);
int exportAdrTakes (const Project&, const juce::File& folder, juce::StringArray& errors);
bool convertRecordingRate (const juce::File&, double dstRate, int bits);   // converte un WAV registrato alla frequenza voluta

class ExportJob;
class VideoExportJob;

/** Contenitore della barra del trasporto: sta nella finestra principale (sotto o sopra il mixer, in alto) o in una finestra flottante. */
class TransportStrip : public juce::Component
{
public:
    std::function<void (juce::Graphics&)> onPaint;
    std::function<void()> onLayout, onMenu;
    void paint (juce::Graphics& g) override { if (onPaint) onPaint (g); }
    void resized() override { if (onLayout) onLayout(); }
    void mouseDown (const juce::MouseEvent& e) override { if (e.mods.isPopupMenu() && onMenu) onMenu(); }
};

class MainComponent : public juce::Component,
                      public juce::ApplicationCommandTarget,
                      public juce::MenuBarModel,
                      public juce::ChangeListener,
                      public juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    std::function<void (const juce::String&)> onTitleChanged;

    void requestQuit();
    void importFromCommandLine (const juce::StringArray& paths);

    // Component
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;   // barra di avanzamento dei caricamenti lunghi
    void resized() override;

    // ApplicationCommandTarget
    ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int, const juce::String&) override;
    void menuItemSelected (int id, int menuIndex) override;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    juce::ApplicationCommandManager commandManager;

private:
    void confirmDiscard (std::function<void()> proceed);
    void importDialog();
    void importVideoDialog();
    void importProjectDialog();   // Reaper, Audition, AAF
    void loadVideo (const juce::File&);
    void exportDialog();
    void exportMarkersCsv();
    void showAdrWindow();
    void importAdrDialog();
    void joinSelected();
    void silenceDialog();
    void exportPackageDialog (bool tracksOnly);
    void importTrackArchiveDialog();
    void batchExportDialog();
    void crossfadeDialog();
    void processSelected (int op);
    void freezeTracks (const std::vector<int>&);
    void onInputStalled();
    void importAdrFile (const juce::File&);
    void importTakesDialog();
    void importTakesFrom (const juce::File& folder, bool askFirst, const juce::String& introMessage);
    void addAdrCue();
    void goToAdrCue (int cueId);
    void recordAdrCue (int cueId);
    void exportAdrCsv();
    void exportAdrProTools();
    void exportAdrBwf();
    void updateAdrViewer();
    int cueAtPlayhead() const;
    bool wasPlayingForAdr = false;   // in riproduzione: il cue sotto la testina, o il prossimo se sta per cominciare (0 = nessuno)
    void auditionTake (int cueId, int takeNo);
    void auditionOriginal (int cueId);
    void endAudition();
    void timeStretchSelected (bool toCue);
    void showShortcuts();
    void showSessionSettings();
    void collectMedia();
    void addRecent (const juce::File&);
    void openFile (const juce::File&);
    void autosaveTick();
    void checkRecovery();
    void runExport (const ExportOptions&);
    void exportSelectedClips();
    void exportOriginalFiles();
    void exportVideoDialog();
    void saveAs();
    void saveCurrent();
    void openDialog();
    void audioSettings();
    void toggleTransport();
    void stopAll();
    void toggleLoop();
    void setLoopFromSelection();
    void startRecording();
    void applyMonitorArmed (bool on);
    void finishRecording();
    void armSelectedTrack();
    void setViewerDetached (bool detach);
    void toggleVideoFullscreen();
    void toggleVideoMirror();   // duplicato del video a tutto schermo sul secondo monitor
    void closeVideoMirror();
    void updateTitle();
    void syncToggles();
    void layoutAll();
    void showError (const juce::String& msg);
    double fps() const { return project->frameRate(); }

    juce::AudioFormatManager formats;
    AudioEngine engine;
    std::unique_ptr<PluginHost> pluginHost;
    std::unique_ptr<Project> project;
    std::unique_ptr<TimelineView> timeline;
    std::unique_ptr<EditBar> editBar;
    PanelResizer mixerResizer;
    int mixerHeightAtDrag = 0;
    std::unique_ptr<MixerView> mixer;
    VideoViewer viewer;
    LevelMeter inMeter;
    // carico del computer (CPU / RAM / disco) accanto al timecode; il disco controllato e' quello della sessione
    ResourceMonitor resMon { [this] { return project != nullptr ? project->getFile().getParentDirectory() : juce::File(); } };

    theme::IconButton rewindBtn { theme::IconButton::Icon::Rewind, theme::blue },
                      playBtn   { theme::IconButton::Icon::Play, theme::green },
                      pauseBtn  { theme::IconButton::Icon::Pause, theme::yellow },
                      stopBtn   { theme::IconButton::Icon::Stop, theme::blue },
                      recBtn    { theme::IconButton::Icon::Record, theme::accent };
    juce::TextButton exitBtn { TRANS ("ESCI") };
    int64_t stallPos = -1;
    int stallTicks = 0;
    int64_t playStartPos = 0;          // dove e' partita l'ultima riproduzione
    bool returnToStart = true, startedFromPlay = false;   // allo stop la testina torna al punto di partenza
    bool paused = false;                                   // in pausa: la testina resta dov'e' e un altro comando riprende da li'
    void stopPlayback();
    void pauseOrResume();
    juce::TextButton loopBtn   { TRANS ("LOOP") }, snapBtn { "SNAP" }, followBtn { TRANS ("SEGUI") },
                     monBtn    { "MON" },
                     preBtn    { "PRE" },
                     zoomOutBtn { "-" }, zoomInBtn { "+" }, fitBtn { TRANS ("ADATTA") },
                     importBtn { TRANS ("IMPORTA") }, exportBtn { TRANS ("ESPORTA") }, addTrackBtn { TRANS ("+ TRACCIA") },
                     videoBtn { "VIDEO" }, mixerBtn { "MIXER" };

    static constexpr int toolbarH = 74;
    juce::Rectangle<int> timeBox, statusBox;
    // barra in basso: trasporto, vai al timecode, vai al marker numero N
    juce::Rectangle<int> tcCaption, markerCaption, countBox;   // coordinate dentro 'strip'
    theme::TextBox tcEdit, markerEdit;
    juce::TextButton prevMarkBtn { juce::String::fromUTF8 ("\xe2\x97\x80") }, nextMarkBtn { juce::String::fromUTF8 ("\xe2\x96\xb6") },
                     stripPosBtn { juce::String::fromUTF8 ("\xe2\x8b\xaf") };
    TransportStrip strip;                                // dichiarata dopo i suoi controlli: viene distrutta prima
    std::unique_ptr<class BoothWindow> stripWindow;      // barra staccata (dopo 'strip': distrutta prima)
    enum StripPos { stripBelowMixer = 0, stripAboveMixer, stripTop, stripFloating };
    int stripPos = stripBelowMixer;
    static constexpr int stripH = 32, stripControlsW = 634, stripContentW = 8 + stripControlsW + 8 + 26 + 8;
    void setStripPos (int pos);
    void layoutStrip();
    void paintStrip (juce::Graphics&);
    void stripMenu();
    void commitTcEdit();
    void goToMarkerNumber();
    std::vector<int64_t> sortedMarkerPositions() const;
    void refreshTransportFields (bool force);
    std::vector<juce::Rectangle<int>> capsules;
    bool mixerVisible = true, viewerVisible = true;
    int mixerHeight = 420;
    bool mixerUserSized = false;
    bool pendingFit = true;   // adatta l'altezza delle tracce alla finestra al prossimo layout
    int64_t lastShownPos = -1;
    int lastTaskPct = -1;
    int infoTick = 0, secondTick = 0, secondsSinceAutosave = 0;
    std::unique_ptr<juce::Component> helpWindow;
    std::shared_ptr<VideoAsset> shownVideo;
    juce::File loadingVideo;
    std::unique_ptr<juce::ThreadWithProgressWindow> batchJob;
    std::unique_ptr<juce::DocumentWindow> notesWindow;
    std::unique_ptr<AdrWindow> adrWindow;
    std::unique_ptr<InfoLineWindow> infoWindow;
    std::unique_ptr<class BoothWindow> scriptWindow, cueWindow;
    void toggleMtcWindow();
    void toggleSurfaceWindow();
    void toggleThemeEditor();
    void ensureSurface();
    void keyEditorDialog();
    void settingsDialog();
    void adviseBuffer (bool dropouts);   // propone un buffer audio piu' grande (plug-in esterni)
    void watchDropouts();
    bool smallBufferAdviceShown = false, dropoutAdviceShown = false;
    int dropoutTick = 0, lastXruns = -1, overloadSeconds = 0;
public:
    void snapshotSettings (const juce::File& dir);   // verifica: immagini delle schede delle Impostazioni
    void snapshotDemo (const juce::File& dir, const juce::File& takesFolder, const juce::File& cueFile);
    void snapshotWindows (const juce::File& dir);   // dopo snapshotDemo: salva le finestre ADR, copione, pool, direttore, EQ, Sample Editor, Info Line, impostazioni e controllo   // verifica/manuale: importa i take di una cartella e salva le immagini della finestra
    void snapshotLayouts (const juce::File& dir);    // verifica: finestra con la barra del trasporto in ogni posizione (non salva le preferenze)
private:
    friend class SettingsPanel;
    std::unique_ptr<class BoothWindow> mtcWindow, surfaceWindow, themeWindow;
    std::unique_ptr<surface::Surface> surface;   // controller MIDI (Mackie Control)
    std::unique_ptr<mtc::Sync> mtcSync;   // ingresso MIDI e aggancio al timecode esterno
    void reconformDialog();
    juce::String reconformRun (const juce::File& oldEdl, const juce::File& newEdl, bool markers, bool saveVersion, bool apply);
    void relinkMedia();
    void saveVersionDialog();
    void versionsDialog();
    void checkSessionDialog();
    void workflowDialog();
    bool deliveredThisSession = false, lastCheckClean = false;
    std::unique_ptr<class RelinkJob> relinkJob;
    void toggleScriptWindow();
    void openSampleEditor (int64_t clipId);
    void sliceHitsDialog();
    void togglePoolWindow();
    void logicalEditorDialog();
    void batchRenameDialog();
    // licenza (stesso schema di ADR Studio Suite): prova di 30 giorni, poi serve un file .lic firmato
    void startupChecks();
    bool requireLicense();                  // false (e finestra di blocco) se prova scaduta o licenza non valida
    void showLicenseDialog (bool locked);
    void showEulaDialog (bool ask);
    juce::Component::SafePointer<juce::DialogWindow> licenseWin, eulaWin;
    fc::license::Status licenseStatus;
    int licenseTick = 0;
    bool nagDone = false;   // la schermata di avvio senza licenza si mostra una volta per avvio
    std::unique_ptr<juce::DocumentWindow> manualWindow;
    void separateStemsDialog();
    void araEditDialog();
    void levelTrackDialog (std::vector<int> ids = {});
    void splitVoicesDialog();
    std::unique_ptr<juce::ThreadWithProgressWindow> voiceJob;
    std::unique_ptr<level::Job> levelJob;
    std::unique_ptr<stems::Job> stemJob;
    juce::String manualLang;
public:
    /** Apre le finestre principali e scrive in un file tutti i testi visibili (pulsanti, etichette, menu, suggerimenti): serve a controllare le traduzioni. */
    void dumpUiTexts (const juce::File& out);
private:
    void toggleDirectorWindow();
    std::unique_ptr<class BoothWindow> directorWindow;
    juce::PopupMenu buildSnapshotMenu();
    juce::PopupMenu buildPresetMenu();
    juce::PopupMenu buildViewMenu();
    void askName (const juce::String& title, const juce::String& initial, std::function<void (juce::String)> done);
    std::unique_ptr<class BoothWindow> poolWindow;
    void timeEditDialog (bool remove);
    std::unique_ptr<class BoothWindow> sampleWindow;
    void toggleCueWindow();
    AdrPanel* adrPanel = nullptr;
    int adrRecCue = 0;                // cue in registrazione (0 = nessuno)
    int64_t adrRecStop = 0;
    int64_t auditionStop = 0;         // posizione a cui l'ascolto di un take si ferma da solo           // posizione a cui la registrazione si ferma da sola
    juce::String adrViewerKey;
    std::unique_ptr<VideoWindow> videoWindow;   // dichiarata dopo 'viewer': viene distrutta prima
    std::unique_ptr<VideoViewer> mirrorViewer;  // secondo visualizzatore (senza barre) per il monitor esterno; prima della sua finestra
    std::unique_ptr<VideoWindow> mirrorWindow;
    juce::TooltipWindow tooltipWindow { this, 450 };

    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<juce::String> langActions;   // codici delle lingue del sottomenu Aiuto > Lingua (id 32000 + indice)
    std::vector<std::function<void()>> menuActions;   // azioni delle voci dinamiche (temi, layout) del menu Vista: id 30000 + indice
    int layoutIndex = 1;
    void applyLayout (int index, bool resizeTracks);
    void exportCueSheet();
    void alignSelectedToGuide();
    void matchTrackTone (int targetId, int sourceId);
    void removeToneMatch (TrackLive&);
    void matchTrackLevel (int trackId);   // tasto = ORIG di mixer e timeline
    void alignPhrasesSelected();
    int64_t singleSelectedClip() const;   // il solo clip selezionato, 0 se non e' uno solo
    void autoDuckDialog();
    void detectVideoCuts();
    void newFromTemplate (int index);
    void importThemeFile (const juce::File&);
    void chooseThemeFile();
    void clipEffect (int64_t clipId, int index, bool remove);
    juce::PopupMenu buildThemeMenu();
    juce::PopupMenu buildLayoutMenu();
    std::unique_ptr<ExportJob> exportJob;
    std::unique_ptr<VideoExportJob> videoJob;
    std::unique_ptr<class CutJob> cutJob;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace fc
