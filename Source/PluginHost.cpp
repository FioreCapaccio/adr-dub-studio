#include "PluginHost.h"
#include "PluginUi.h"

namespace fc
{
using namespace theme;

namespace
{
/** I gesti dei comandi (e i cambi di preset dei VST3) sono modifiche dell'utente; i valori che un plug-in cambia da solo no.
    Puo' essere chiamato dal thread audio: alza solo una bandierina. */
struct EditWatch : juce::AudioProcessorListener
{
    explicit EditWatch (std::shared_ptr<std::atomic<bool>> f) : flag (std::move (f)) {}
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { *flag = true; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& d) override { if (d.nonParameterStateChanged || d.programChanged) *flag = true; }
    std::shared_ptr<std::atomic<bool>> flag;
};
}

//==============================================================================
PluginWindow::PluginWindow (std::shared_ptr<InsertSlot> s, const juce::String& title, std::function<void (PluginWindow*)> onClose, std::function<void()> onBypassChanged)
    : juce::DocumentWindow (title, bg, juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton),
      slot (std::move (s)), closeCallback (std::move (onClose))
{
    setUsingNativeTitleBar (true);
    setAlwaysOnTop (true);   // resta davanti anche quando si clicca sulla finestra principale

    auto& p = *slot->plugin;
    juce::AudioProcessorEditor* editor = nullptr;
    if (auto* fx = dynamic_cast<BuiltinFx*> (&p)) editor = new BuiltinEditor (*fx, slot->bypass, std::move (onBypassChanged));
    else if (p.hasEditor()) editor = p.createEditorIfNeeded();
    if (editor == nullptr) editor = new juce::GenericAudioProcessorEditor (p);

    setContentOwned (editor, true);
    const bool generic = dynamic_cast<juce::GenericAudioProcessorEditor*> (editor) != nullptr;
    setResizable (editor->isResizable() || generic, false);   // l'editor generico (plug-in senza interfaccia) e' scorrevole: si puo' allargare
    if (generic) setResizeLimits (360, 160, 700, 1000);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

//==============================================================================
PluginHost::PluginHost (AudioEngine& e) : engine (e)
{
    formats.addFormat (new juce::VST3PluginFormat());
    startTimerHz (4);
}

PluginHost::~PluginHost()
{
    *alive = false;
    closeAllWindows();
}

void PluginHost::closeAllWindows() { stopPreview(); windows.clear(); clipWindow.reset(); }

juce::Array<juce::File> PluginHost::findInstalledVST3()
{
    juce::Array<juce::File> result;
    std::function<void (const juce::File&, int)> scan = [&] (const juce::File& dir, int depth)
    {
        for (const auto& entry : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories))
        {
            const juce::File f = entry.getFile();
            if (f.getFileName().startsWithChar ('.')) continue;
            if (f.hasFileExtension ("vst3")) result.add (f);
            else if (f.isDirectory() && depth < 2) scan (f, depth + 1);
        }
    };
#if JUCE_WINDOWS
    scan (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files/VST3"), 0);
    scan (juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getParentDirectory().getChildFile ("Local/Programs/Common/VST3"), 0);
#else
    scan (juce::File ("/Library/Audio/Plug-Ins/VST3"), 0);
    scan (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Audio/Plug-Ins/VST3"), 0);
#endif

    struct ByName
    {
        static int compareElements (const juce::File& a, const juce::File& b)
        {
            return a.getFileNameWithoutExtension().compareIgnoreCase (b.getFileNameWithoutExtension());
        }
    } sorter;
    result.sort (sorter);
    return result;
}

//==============================================================================
juce::String PluginHost::prepareInstance (juce::AudioProcessor& p)
{
    // layout stereo sul bus principale, bus ausiliari (sidechain) disattivati
    auto layout = p.getBusesLayout();
    if (layout.inputBuses.size() > 0) layout.getChannelSet (true, 0) = juce::AudioChannelSet::stereo();
    if (layout.outputBuses.size() > 0) layout.getChannelSet (false, 0) = juce::AudioChannelSet::stereo();
    for (int i = 1; i < layout.inputBuses.size(); ++i) layout.getChannelSet (true, i) = juce::AudioChannelSet::disabled();
    for (int i = 1; i < layout.outputBuses.size(); ++i) layout.getChannelSet (false, i) = juce::AudioChannelSet::disabled();
    p.setBusesLayout (layout);

    if (p.getTotalNumInputChannels() != 2 || p.getTotalNumOutputChannels() != 2)
        return TRANS ("Il plug-in non supporta il layout stereo (e' uno strumento o un effetto mono?).");

    const double rate = engine.getSampleRate();
    p.setRateAndBufferSizeDetails (rate, kBlock);
    p.prepareToPlay (rate, kBlock);
    return {};
}

void PluginHost::instantiate (std::shared_ptr<InsertSlot> slot, std::function<void (juce::String)> done)
{
    auto finish = [this, slot, done] (std::unique_ptr<juce::AudioProcessor> inst, const juce::String& err)
    {
        juce::String problem;
        if (inst == nullptr) problem = err.isNotEmpty() ? err : juce::String (TRANS ("Impossibile caricare il plug-in."));
        else problem = prepareInstance (*inst);

        if (problem.isEmpty())
        {
            if (slot->initialState.isNotEmpty())
            {
                juce::MemoryBlock mb;
                if (mb.fromBase64Encoding (slot->initialState))
                    inst->setStateInformation (mb.getData(), (int) mb.getSize());
                slot->initialState.clear();
            }
            slot->watch = std::make_unique<EditWatch> (edited);   // dopo lo stato salvato: ricaricarlo non e' una modifica
            inst->addListener (slot->watch.get());
            slot->plugin = std::move (inst);
            slot->ready = true;
        }
        else
            slot->error = problem;

        if (onChanged) onChanged();
        if (done) done (problem);
    };

    if (slot->desc.pluginFormatName == BuiltinFx::formatName)   // effetto integrato: nessun caricamento da file
    {
        finish (BuiltinFx::create (slot->desc), TRANS ("Effetto integrato sconosciuto."));
        return;
    }

    auto flag = alive;
    formats.createPluginInstanceAsync (slot->desc, engine.getSampleRate(), kBlock,
        [flag, finish] (std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String& err)
        {
            if (! *flag) return;
            finish (std::move (inst), err);
        });
}

juce::Array<juce::PluginDescription> PluginHost::effectsInFile (const juce::File& file)
{
    juce::OwnedArray<juce::PluginDescription> found;
    for (int i = 0; i < formats.getNumFormats(); ++i)
        if (formats.getFormat (i)->fileMightContainThisPluginType (file.getFullPathName()))
            formats.getFormat (i)->findAllTypesForFile (found, file.getFullPathName());
    juce::Array<juce::PluginDescription> out;
    for (auto* d : found)
        if (! d->isInstrument) out.add (*d);
    return out;
}

static juce::String stateOf (juce::AudioProcessor& p)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    return mb.toBase64Encoding();
}

static ClipFx::Item itemFor (const juce::PluginDescription& d, const juce::String& state)
{
    const auto xml = d.createXml();
    return { d.name, xml != nullptr ? xml->toString() : juce::String(), state };
}

void PluginHost::chooseForClip (PreviewSource preview, const ClipFx::Item* editing, juce::Component* centreAround, std::function<void (ClipFx::Item)> done)
{
    auto alive_ = std::weak_ptr<bool> (alive);
    juce::PluginDescription desc;
    if (editing != nullptr)
    {
        const auto xml = juce::parseXML (editing->desc);
        if (xml == nullptr || ! desc.loadFromXml (*xml)) { if (onError) onError (TRANS ("Impossibile caricare il plug-in.")); return; }
        if (desc.pluginFormatName != BuiltinFx::formatName) { editClipPlugin (*editing, done); return; }
    }

    PluginBrowser::Callbacks cbs;
    cbs.builtin = [done, alive_] (BuiltinFx::Kind k, juce::String state)
    {
        juce::MessageManager::callAsync ([done, k, state, alive_] { if (auto a = alive_.lock()) if (*a) done (itemFor (BuiltinFx::describe (k), state)); });
    };
    cbs.beforeListen = [this, alive_]
    {
        auto a = alive_.lock();
        if (a == nullptr || ! *a || engine.isRecording()) return false;
        engine.stop();
        return true;
    };
    auto fromFile = [this, done, alive_] (juce::File f)
    {
        juce::MessageManager::callAsync ([this, f, done, alive_]
        {
            auto a = alive_.lock();
            if (a == nullptr || ! *a) return;
            const auto found = effectsInFile (f);   // shortcut: di un file con piu' effetti si prende il primo
            if (found.isEmpty()) { if (onError) onError (TRANS ("Impossibile usare ") + f.getFileNameWithoutExtension() + TRANS (": plug-in non valido, non compatibile o strumento.")); return; }
            editClipPlugin (itemFor (found[0], {}), done);
        });
    };
    cbs.vst3 = fromFile;
    cbs.browse = [fromFile, alive_]
    {
        auto chooser = std::make_shared<juce::FileChooser> (TRANS ("Scegli un plug-in VST3"), juce::File(), "*.vst3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
                              [fromFile, chooser] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) fromFile (fc.getResult()); });
    };

    stopPreview();
    auto* content = new PluginBrowser (findInstalledVST3(), cbs, std::move (preview), &engine.deviceManager);
    if (editing != nullptr)
    {
        if (const auto fx = BuiltinFx::create (desc)) { const auto kind = fx->getKind(); content->forClip (&kind, editing->state); }
    }
    else content->forClip();
    showBrowser (content, TRANS ("Effetto sullo spezzone"), centreAround);
}

void PluginHost::editClipPlugin (ClipFx::Item item, std::function<void (ClipFx::Item)> done)
{
    createChain ({ item }, [this, item, done] (std::vector<std::shared_ptr<InsertSlot>> chain)
    {
        if (chain.empty()) return;
        auto slot = chain.front();
        clipWindow = std::make_unique<PluginWindow> (slot, slot->name + "  -  " + TRANS ("chiudi la finestra per applicare"),
            [this, slot, item, done, flag = std::weak_ptr<bool> (alive)] (PluginWindow*)
            {
                juce::MessageManager::callAsync ([this, slot, item, done, flag]
                {
                    auto a = flag.lock();
                    if (a == nullptr || ! *a) return;
                    auto result = item;
                    result.state = stateOf (*slot->plugin);
                    clipWindow.reset();
                    retire (slot);
                    done (result);
                });
            });
    });
}

void PluginHost::createChain (const std::vector<ClipFx::Item>& items, std::function<void (std::vector<std::shared_ptr<InsertSlot>>)> done)
{
    if (items.empty()) { done ({}); return; }
    auto chain = std::make_shared<std::vector<std::shared_ptr<InsertSlot>>>();
    for (auto& item : items)
    {
        auto slot = std::make_shared<InsertSlot>();
        const auto xml = juce::parseXML (item.desc);
        if (xml == nullptr || ! slot->desc.loadFromXml (*xml)) { if (onError) onError (TRANS ("Impossibile caricare il plug-in.")); done ({}); return; }
        slot->name = item.name;
        slot->initialState = item.state;
        chain->push_back (slot);
    }
    auto left = std::make_shared<int> ((int) chain->size());
    for (auto& slot : *chain)
        instantiate (slot, [this, chain, left, done, slot] (juce::String problem)
        {
            if (problem.isNotEmpty() && onError) onError (TRANS ("Errore su ") + slot->name + ": " + problem);
            if (--*left > 0) return;
            for (auto& s : *chain) if (! s->ready.load()) { done ({}); return; }
            done (*chain);
        });
}

void PluginHost::insertAt (TrackLive& live, std::shared_ptr<InsertSlot> slot, int at)
{
    auto old = live.getChain();
    auto next = std::make_shared<InsertChain>();
    if (old != nullptr) next->slots = old->slots;
    next->slots.insert (next->slots.begin() + juce::jlimit (0, (int) next->slots.size(), at), std::move (slot));
    live.setChain (next);
}

void PluginHost::transferSlot (std::shared_ptr<TrackLive> from, std::shared_ptr<InsertSlot> slot, std::shared_ptr<TrackLive> to, int at, bool copy)
{
    if (from == nullptr || to == nullptr || slot == nullptr) return;
    const auto source = from->getChain();
    if (source == nullptr) return;
    const auto found = std::find (source->slots.begin(), source->slots.end(), slot);
    if (found == source->slots.end()) return;
    const bool moveInside = ! copy && from == to;
    const auto target = to->getChain();
    if (! moveInside && target != nullptr && (int) target->slots.size() >= kMaxSlots)
    {
        if (onError) onError (TRANS ("Quel canale ha 4 effetti: non ne stanno altri."));
        return;
    }

    if (copy)
    {
        auto twin = std::make_shared<InsertSlot>();
        twin->desc = slot->desc;
        twin->name = slot->name;
        twin->bypass = slot->bypass.load();
        twin->initialState = slot->ready.load() && slot->plugin != nullptr ? stateOf (*slot->plugin) : slot->initialState;
        instantiate (twin, [this, to, twin, at] (juce::String problem)
        {
            if (problem.isNotEmpty()) { if (onError) onError (TRANS ("Errore su ") + twin->name + ": " + problem); return; }
            insertAt (*to, twin, at);
            if (onChanged) onChanged();
        });
        return;
    }

    for (int i = windows.size(); --i >= 0;)   // il titolo porta il nome del canale di prima
        if (windows[i]->slot == slot && from != to) windows.remove (i);
    auto rest = std::make_shared<InsertChain>();
    rest->slots = source->slots;
    rest->slots.erase (rest->slots.begin() + (found - source->slots.begin()));
    from->setChain (rest);
    insertAt (*to, slot, at);
    if (onChanged) onChanged();
}

void PluginHost::append (TrackLive& live, std::shared_ptr<InsertSlot> slot)
{
    auto old = live.getChain();
    auto next = std::make_shared<InsertChain>();
    if (old != nullptr) next->slots = old->slots;
    next->slots.push_back (std::move (slot));
    live.setChain (next);
}

void PluginHost::addFromFile (std::shared_ptr<TrackLive> live, const juce::File& file, std::function<void (juce::String)> done)
{
    const auto found = effectsInFile (file);

    if (found.isEmpty())
    {
        const juce::String msg = TRANS ("Impossibile usare ") + file.getFileNameWithoutExtension() + TRANS (": plug-in non valido, non compatibile o strumento.");
        if (onError) onError (msg);
        if (done) done (msg);
        return;
    }

    auto add = [this, live, done] (juce::PluginDescription desc)
    {
        auto slot = std::make_shared<InsertSlot>();
        slot->desc = desc;
        slot->name = desc.name;
        instantiate (slot, [this, live, slot, done] (juce::String problem)
        {
            if (problem.isEmpty())
            {
                append (*live, slot);
                if (onChanged) onChanged();
            }
            else if (onError) onError (TRANS ("Errore su ") + slot->name + ": " + problem);
            if (done) done (problem);
        });
    };

    if (found.size() == 1) { add (found[0]); return; }

    juce::PopupMenu menu;
    for (int i = 0; i < found.size(); ++i) menu.addItem (i + 1, found[i].name);
    menu.showMenuAsync (juce::PopupMenu::Options(), [found, add] (int r)
    {
        if (r > 0 && r <= found.size()) add (found[r - 1]);
    });
}

void PluginHost::addBuiltin (std::shared_ptr<TrackLive> live, BuiltinFx::Kind kind, std::function<void (juce::String)> done, const juce::String& stateB64)
{
    auto slot = std::make_shared<InsertSlot>();
    slot->desc = BuiltinFx::describe (kind);
    slot->name = slot->desc.name;
    slot->initialState = stateB64;
    instantiate (slot, [this, live, slot, done] (juce::String problem)
    {
        if (problem.isEmpty())
        {
            append (*live, slot);
            if (onChanged) onChanged();
        }
        else if (onError) onError (TRANS ("Errore su ") + slot->name + ": " + problem);
        if (done) done (problem);
    });
}

/** Apre il browser: effetti integrati e VST3 in un'unica lista con ricerca. */
void PluginHost::pickAndAdd (std::shared_ptr<TrackLive> live, juce::Component* centreAround)
{
    auto alive_ = std::weak_ptr<bool> (alive);
    PluginBrowser::Callbacks cbs;
    cbs.builtin = [this, live, alive_] (BuiltinFx::Kind k, juce::String state)
    {
        juce::MessageManager::callAsync ([this, live, k, state, alive_] { if (auto a = alive_.lock()) if (*a) addBuiltin (live, k, {}, state); });
    };
    cbs.beforeListen = [this, alive_]
    {
        auto a = alive_.lock();
        if (a == nullptr || ! *a || engine.isRecording()) return false;
        engine.stop();
        return true;
    };
    cbs.vst3 = [this, live, alive_] (juce::File f)
    {
        juce::MessageManager::callAsync ([this, live, f, alive_] { if (auto a = alive_.lock()) if (*a) addFromFile (live, f); });
    };
    cbs.browse = [this, live, alive_]
    {
        auto chooser = std::make_shared<juce::FileChooser> (TRANS ("Scegli un plug-in VST3"), juce::File(), "*.vst3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
                              [this, live, alive_, chooser] (const juce::FileChooser& fc)
        {
            if (auto a = alive_.lock())
                if (*a && fc.getResult() != juce::File()) addFromFile (live, fc.getResult());
        });
    };

    stopPreview();
    showBrowser (new PluginBrowser (findInstalledVST3(), cbs, previewSource ? previewSource (*live) : PreviewSource(), &engine.deviceManager),
                 TRANS ("Aggiungi effetto o plug-in"), centreAround);
}

void PluginHost::showBrowser (PluginBrowser* content, const juce::String& title, juce::Component* centreAround)
{
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto area = display != nullptr ? display->userArea : juce::Rectangle<int> (1440, 900);
    content->setSize (juce::jmin (1240, area.getWidth() - 40), juce::jmin (800, area.getHeight() - 80));
    browser = content;

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (content);
    o.dialogTitle = title;
    o.dialogBackgroundColour = panel;
    o.componentToCentreAround = centreAround;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

void PluginHost::stopPreview()
{
    if (auto* b = dynamic_cast<PluginBrowser*> (browser.getComponent())) b->stopListening();
}

void PluginHost::removeSlot (TrackLive& live, int index)
{
    auto old = live.getChain();
    if (old == nullptr || ! juce::isPositiveAndBelow (index, (int) old->slots.size())) return;
    auto victim = old->slots[(size_t) index];
    for (int i = windows.size(); --i >= 0;)
        if (windows[i]->slot == victim) windows.remove (i);

    auto next = std::make_shared<InsertChain>();
    next->slots = old->slots;
    next->slots.erase (next->slots.begin() + index);
    live.setChain (next);
    retire (victim);
    if (onChanged) onChanged();
}

void PluginHost::moveSlot (TrackLive& live, int index, int delta)
{
    auto old = live.getChain();
    const int target = index + delta;
    if (old == nullptr || ! juce::isPositiveAndBelow (index, (int) old->slots.size())
        || ! juce::isPositiveAndBelow (target, (int) old->slots.size())) return;
    auto next = std::make_shared<InsertChain>();
    next->slots = old->slots;
    std::swap (next->slots[(size_t) index], next->slots[(size_t) target]);
    live.setChain (next);
    if (onChanged) onChanged();
}

void PluginHost::setBypass (TrackLive& live, int index, bool bypass)
{
    if (auto c = live.getChain())
        if (juce::isPositiveAndBelow (index, (int) c->slots.size()))
        {
            c->slots[(size_t) index]->bypass = bypass;
            if (onChanged) onChanged();
        }
}

void PluginHost::openEditor (std::shared_ptr<InsertSlot> slot, const juce::String& ownerName)
{
    if (slot == nullptr || ! slot->ready.load() || slot->plugin == nullptr) return;
    for (auto* w : windows)
        if (w->slot == slot) { w->toFront (true); return; }

    auto* w = new PluginWindow (slot, slot->name + (ownerName.isNotEmpty() ? "  -  " + ownerName : juce::String()),
                                [this, flag = std::weak_ptr<bool> (alive)] (PluginWindow* closing)
    {
        juce::MessageManager::callAsync ([this, closing, flag]
        {
            if (auto a = flag.lock()) if (*a) windows.removeObject (closing);
        });
    },
                                [this] { if (onChanged) onChanged(); });   // il bypass dell'editor aggiorna anche il LED nel mixer
    windows.add (w);
}

void PluginHost::pruneWindows (const Session& s)
{
    std::set<const InsertSlot*> existing;
    auto collect = [&existing] (const TrackLive& l)
    {
        if (auto c = l.getChain()) for (auto& sl : c->slots) existing.insert (sl.get());
    };
    for (auto& t : s.tracks) collect (*t.live);
    collect (*s.master);
    for (auto& x : s.aux) collect (*x);
    for (auto& x : s.group) collect (*x);
    for (int i = windows.size(); --i >= 0;)
        if (existing.count (windows[i]->slot.get()) == 0) windows.remove (i);
}

void PluginHost::restoreAll (const Session& s)
{
    auto handle = [this] (std::shared_ptr<TrackLive> live)
    {
        if (live->pending.empty()) return;
        auto pend = std::move (live->pending);
        live->pending.clear();

        auto chain = std::make_shared<InsertChain>();
        for (auto& p : pend)
        {
            auto slot = std::make_shared<InsertSlot>();
            slot->initialState = p.stateB64;
            slot->bypass = p.bypass;
            std::unique_ptr<juce::XmlElement> xml (juce::XmlDocument::parse (p.descXml));
            if (xml == nullptr || ! slot->desc.loadFromXml (*xml))
            {
                slot->name = "?";
                slot->error = TRANS ("Descrizione del plug-in non valida.");
            }
            else
                slot->name = slot->desc.name;
            chain->slots.push_back (slot);
        }
        live->setChain (chain);
        for (auto& slot : chain->slots)
            if (slot->error.isEmpty())
                instantiate (slot, [this, slot] (juce::String problem)
                {
                    if (problem.isNotEmpty() && onError) onError ("Plug-in " + slot->name + TRANS (" non caricato: ") + problem);
                });
        if (onChanged) onChanged();
    };
    for (auto& t : s.tracks) handle (t.live);
    handle (s.master);
    for (auto& x : s.aux) handle (x);
    for (auto& x : s.group) handle (x);
}

void PluginHost::reprepareAll (const Session& s)
{
    const double rate = engine.getSampleRate();
    auto handle = [rate] (const TrackLive& l)
    {
        if (auto c = l.getChain())
            for (auto& sl : c->slots)
                if (sl->ready.load() && sl->plugin != nullptr)
                {
                    sl->plugin->setRateAndBufferSizeDetails (rate, kBlock);
                    sl->plugin->prepareToPlay (rate, kBlock);
                }
    };
    for (auto& t : s.tracks) handle (*t.live);
    handle (*s.master);
    for (auto& x : s.aux) handle (*x);
    for (auto& x : s.group) handle (*x);
}

} // namespace fc
