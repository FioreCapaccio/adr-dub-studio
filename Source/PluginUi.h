#pragma once

#include "BuiltinFx.h"
#include "FxGraph.h"
#include "FxPreview.h"
#include "Theme.h"

namespace fc
{
/** Editor degli effetti integrati: intestazione con bypass, lo schermo grafico (FxGraph), gruppi di manopole con valore e nome
    e misuratori di riduzione. Le manopole sono collegate ai parametri (gesti e automazione compresi). */
class BuiltinEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    BuiltinEditor (BuiltinFx&, std::atomic<bool>& bypass, std::function<void()> onBypassChanged);
    ~BuiltinEditor() override;
    FxGraph& getGraph() noexcept { return *graph; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    struct Control
    {
        juce::Label name;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::TextButton> toggle;
        std::unique_ptr<juce::SliderParameterAttachment> sliderAttach;   // dopo gli slider: vengono distrutti per primi
        std::unique_ptr<juce::ButtonParameterAttachment> buttonAttach;
    };
    struct Panel
    {
        BuiltinFx::Group group;
        std::vector<std::unique_ptr<Control>> controls;
        juce::Rectangle<int> bounds, meterBounds;
    };

    void timerCallback() override;

    BuiltinFx& fx;
    std::atomic<bool>& bypass;
    std::function<void()> bypassChanged;
    juce::TextButton bypassButton { TRANS ("BYPASS") };
    std::vector<std::unique_ptr<Panel>> panels;
    juce::Rectangle<int> headerArea;
    std::unique_ptr<FxGraph> graph;
    juce::OwnedArray<juce::TextButton> presetButtons;
    std::unique_ptr<juce::TextButton> learnButton;   // solo per la riduzione del rumore
    juce::Label learnStatus;
    juce::TextButton copiedButton;
    void updateLearn();
    std::array<float, 3> shownMeter {};
    float shownMeterHold[3] = { 0, 0, 0 };
};

/** Finestra di scelta: effetti integrati e VST3 in un'unica lista con ricerca, categorie e descrizioni. */
class PluginBrowser : public juce::Component, private juce::ListBoxModel
{
public:
    struct Callbacks
    {
        std::function<void (BuiltinFx::Kind, juce::String stateB64)> builtin;   // con le regolazioni fatte nell'anteprima
        std::function<bool()> beforeListen;   // ferma il trasporto; false = ora non si puo' ascoltare
        std::function<void (juce::File)> vst3;
        std::function<void()> browse;   // "Sfoglia...": scegliere un .vst3 da una cartella qualsiasi
    };

    PluginBrowser (juce::Array<juce::File> vst3Files, Callbacks, PreviewSource = {}, juce::AudioDeviceManager* = nullptr);
    ~PluginBrowser() override;
    void stopListening();
    /** Effetti sul singolo spezzone: il tasto diventa Applica e, in modifica, si parte dall'effetto con le sue regolazioni. */
    void forClip (const BuiltinFx::Kind* editing = nullptr, const juce::String& stateB64 = {});
    /** Per la prova: seleziona un effetto integrato, quello in anteprima, e il tasto Aggiungi. */
    void select (BuiltinFx::Kind);
    BuiltinFx* previewed() const noexcept { return previewFx.get(); }
    void addSelected() { choose (list.getSelectedRow()); }
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    struct SearchBox : juce::TextEditor
    {
        std::function<bool (const juce::KeyPress&)> onKey;
        bool keyPressed (const juce::KeyPress& k) override { return (onKey && onKey (k)) || juce::TextEditor::keyPressed (k); }
    };
    struct Entry
    {
        bool header = false, builtin = false;
        juce::String title, desc, tag, badge;
        juce::Colour colour;
        BuiltinFx::Kind kind = BuiltinFx::Filter;
        juce::File file;
    };

    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { choose (row); }
    void returnKeyPressed (int row) override { choose (row); }
    void selectedRowsChanged (int row) override;
    void applyFilter();
    void choose (int row);
    void closeDialog();

    std::vector<Entry> all, shown;
    Callbacks cb;
    int tab = 0, lastRow = -1;   // 0 tutti, 1 integrati, 2 VST3
    SearchBox search;
    juce::ListBox list { {}, this };
    juce::TextButton tabs[3] { juce::TextButton (TRANS ("Tutti")), juce::TextButton (TRANS ("Integrati")), juce::TextButton (TRANS ("VST3")) };
    juce::TextButton addButton { TRANS ("Aggiungi") }, cancelButton { TRANS ("Annulla") }, browseButton { TRANS ("Sfoglia...") };

    // anteprima a destra: l'editor vero dell'effetto (grafico, preset, manopole, BYPASS per confrontare) e l'ascolto sul clip
    void showPreview (int row);
    void listen();
    void placePreview();
    PreviewSource source;
    juce::AudioDeviceManager* devices = nullptr;
    std::unique_ptr<BuiltinFx> previewFx;
    std::unique_ptr<BuiltinEditor> previewEditor;   // dopo previewFx: si distrugge prima
    std::atomic<bool> previewBypass { false };
    FxPreviewPlayer player;
    bool listening = false, clipMode = false;
    juce::TextButton listenButton { TRANS ("ASCOLTA") };
    juce::Label listenInfo;
    juce::Rectangle<int> previewArea;
};
} // namespace fc
