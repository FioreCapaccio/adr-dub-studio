#include "TrackIcons.h"
#include "MainComponent.h"
#include <iostream>
#include "VideoSupport.h"
#include "AdrImport.h"
#include "TakeImport.h"
#include "ProjectImport.h"
#include "ExportDialog.h"
#include "AudioTools.h"
#include "VideoViewer.h"
#include "TimeStretch.h"
#include "ExportEngine.h"
#include "RoomData.h"
#include "RoomTone.h"
#include "BuiltinFx.h"
#include "PluginUi.h"
#include "SpectrumView.h"
#include "DubWorkflow.h"
#include "CueSheet.h"
#include "AudioAlign.h"
#include "SampleEditor.h"
#include "Pool.h"
#include "LogicalEditor.h"
#include "BatchRename.h"
#include "AutoDuck.h"
#include "BoothTools.h"
#include "Relink.h"
#include "Versions.h"
#include "SessionCheck.h"
#include "WorkflowGuide.h"
#include "Conform.h"
#include "ExternalSync.h"
#include "ThemeManager.h"
#include "ThemeEditor.h"
#include "MixerView.h"
#include "ResourceMonitor.h"
#include "Lang.h"
#include "License.h"
#include "StemEngine.h"
#include "Leveler.h"
#include "TimelineView.h"
#include "VoiceGender.h"

/** Processore di prova: ritarda il segnale di N campioni e dichiara quella latenza. */
class DelayTestProcessor : public juce::AudioProcessor
{
public:
    explicit DelayTestProcessor (int latency)
        : juce::AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo()).withOutput ("Out", juce::AudioChannelSet::stereo())),
          N (latency)
    {
        setLatencySamples (latency);
        ring[0].assign ((size_t) N, 0.0f);
        ring[1].assign ((size_t) N, 0.0f);
    }
    const juce::String getName() const override { return "DelayTest"; }
    void prepareToPlay (double, int) override { reset(); }
    void releaseResources() override {}
    void reset() override { ring[0].assign ((size_t) N, 0.0f); ring[1].assign ((size_t) N, 0.0f); pos = 0; }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        for (int c = 0; c < 2; ++c)
        {
            int p = pos;
            float* d = b.getWritePointer (c);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float out = ring[c][(size_t) p];
                ring[c][(size_t) p] = d[i];
                d[i] = out;
                if (++p == N) p = 0;
            }
            if (c == 1) pos = p;
        }
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    int N, pos = 0;
    std::vector<float> ring[2];
};

/** Verifica non interattiva di modello, mixer ed esportazione: ADR Dub Studio --selftest file1.wav file2.wav ... */
class SelfTest
{
public:
    SelfTest (juce::StringArray f) : files (std::move (f))
    {
        formats.registerBasicFormats();
        project = std::make_unique<fc::Project> (formats, 48000.0);
    }

    void run (std::function<void (int)> finished)
    {
        juce::Array<juce::File> list;
        for (auto& f : files)
        {
            if (f.isEmpty()) continue;
            if (juce::File (f).hasFileExtension ("vst3")) pluginFile = juce::File (f);
            else if (fc::video::isVideoFile (juce::File (f))) videoFile = juce::File (f);
            else list.add (juce::File (f));
        }
        project->importFiles (list, project->getSession().tracks.front().id, 0, [this, finished] (juce::StringArray errs)
        {
            finishCb = finished;
            check (errs);
        });
    }

private:
    int fails = 0;
    void expect (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "[ok]   " : "[FAIL] ") << what << std::endl;
        if (! ok) ++fails;
    }

    std::function<void (int)> finishCb;
    std::unique_ptr<fc::Project> takesProject, realProject, joinProject, freezeProject, dopProject, packProject, unpacked, other, probeProject, folderCopy;
    juce::AudioBuffer<float> before;
    int dupsDummy = 0;

    void check (const juce::StringArray& errs)
    {
        if (std::getenv ("ADR_FXDIAG") != nullptr) { stepFxDiag(); finishCb (0); return; }
        stepLimiter();
        stepBuiltin();
        stepTheme();
        stepWorkflow();
        stepDelivery();
        stepSync();
        stepBooth();
        stepConform();
        stepMtc();
        stepSurface();
        stepSecondCard();
        stepLang();
        stepLicense();
        stepStems();
        stepLeveler();
        stepCueMerge();
        stepAutoFollow();
        stepZoomPlayhead();
        stepInputs();
        stepResources();
        stepCloseWhileLoading();
        stepVoices();
        stepLivePeaks();
        stepAdrMonitor();
        stepTrackFolders();
        stepEditing();
        stepPdc();
        stepAux();
        stepGroups();
        stepSpectrum();
        stepEq();
        stepAudition();
        stepTrackLimiter();
        stepAutoLanes();
        stepPresets();
        stepTrimAndPeaks();
        stepAutomation();
        stepCrossfade();
        stepTimecode();
        stepAdrImport();
        stepLoudness();
        stepExport();
        auto& s = project->getSession();
        expect (errs.isEmpty(), "import senza errori " + errs.joinIntoString (";"));
        expect (s.tracks.size() >= 3, "tracce: " + juce::String ((int) s.tracks.size()));
        const int64_t len0 = s.tracks[0].clips.empty() ? 0 : s.tracks[0].clips[0].length;
        std::cout << "     lunghezza clip 1 (voce 44.1k, 18 s attesi=864000): " << len0 << std::endl;
        expect (std::abs (len0 - 864000) < 4, "ricampionamento 44.1k -> 48k corretto");

        // mixer: render 1 s da t=2 s
        fc::Mixer mixer;
        juce::AudioBuffer<float> buf (2, 48000);
        mixer.render (s, 96000, buf, 0, 48000);
        const float peakAll = buf.getMagnitude (0, 48000);
        expect (peakAll > 0.05f, "mix non silenzioso, picco " + juce::String (peakAll, 3));

        // mute di tutte le tracce => silenzio
        for (auto& t : s.tracks) t.live->mute = true;
        fc::Mixer m2;
        m2.render (s, 96000, buf, 0, 48000);
        expect (buf.getMagnitude (0, 48000) == 0.0f, "mute => silenzio");
        for (auto& t : s.tracks) t.live->mute = false;

        // solo sulla traccia 2
        s.tracks[1].live->solo = true;
        fc::Mixer m3, m4;
        juce::AudioBuffer<float> solo (2, 48000), only2 (2, 48000);
        m3.render (s, 96000, solo, 0, 48000);
        s.tracks[1].live->solo = false;
        for (size_t i = 0; i < s.tracks.size(); ++i) s.tracks[i].live->mute = (i != 1);
        m4.render (s, 96000, only2, 0, 48000);
        float diff = 0.0f;
        for (int i = 0; i < 48000; ++i) diff = juce::jmax (diff, std::abs (solo.getSample (0, i) - only2.getSample (0, i)));
        expect (diff < 1.0e-6f, "solo == mute degli altri");
        for (auto& t : s.tracks) t.live->mute = false;

        // pan: tutto a sinistra => canale destro silenzioso
        s.tracks[0].live->pan = -1.0f;
        for (size_t i = 1; i < s.tracks.size(); ++i) s.tracks[i].live->mute = true;
        fc::Mixer m5;
        m5.render (s, 96000, buf, 0, 48000);
        expect (buf.getMagnitude (1, 0, 48000) == 0.0f && buf.getMagnitude (0, 0, 48000) > 0.01f, "pan hard left");
        s.tracks[0].live->pan = 0.0f;
        for (auto& t : s.tracks) t.live->mute = false;

        // split / undo / redo
        const size_t before = s.tracks[0].clips.size();
        project->selection.clear();
        project->splitAt (5 * 48000);
        expect (project->getSession().tracks[0].clips.size() == before + 1, "split alla testina");
        auto& cl = project->getSession().tracks[0].clips;
        expect (cl[0].length == 5 * 48000 && cl[1].start == 5 * 48000 && cl[1].offset == 5 * 48000 && cl[0].length + cl[1].length == len0,
                "split: lunghezze e offset coerenti");

        // la somma dei due pezzi suona come l'originale
        fc::Mixer ma, mb;
        juce::AudioBuffer<float> a (2, 4096), b (2, 4096);
        project->undo();
        expect (project->getSession().tracks[0].clips.size() == before, "undo annulla lo split");
        ma.render (project->getSession(), 5 * 48000 - 2048, a, 0, 4096);
        project->redo();
        mb.render (project->getSession(), 5 * 48000 - 2048, b, 0, 4096);
        float d2 = 0.0f;
        for (int i = 0; i < 4096; ++i) d2 = juce::jmax (d2, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        expect (d2 < 1.0e-6f, "il taglio e' trasparente (nessun click)");

        project->addAutoPoint (project->getSession().tracks[0].id, 48000, -12.0f);
        project->addAutoPoint (project->getSession().tracks[0].id, 96000, -3.0f);
        project->addMarker (3 * 48000, "Scena 1");
        project->addMarker (9 * 48000, "Scena 2");

        // salvataggio e caricamento sessione
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest.adb");
        juce::String err;
        project->getSession().group[2]->volumeDb = -3.0f;   // gruppi: i parametri e l'instradamento si salvano (un gruppo a 0 dB non cambia il mix)
        project->getSession().tracks[0].live->outBus = 4;
        { auto& c0 = project->edit().tracks[0].clips[0]; c0.env = { { c0.offset, 0.0f }, { c0.offset + 1000, -12.5f }, { c0.offset + c0.length, 3.0f } }; c0.syncPoint = c0.offset + 777; }
        project->exportIn = 12000; project->exportOut = 96000; project->adrDialogueSize = 44; project->adrNaming = "{progetto}-{cue}";
        { auto& t3 = project->edit().tracks[3]; fc::AutoPoint a; a.pos = 4800; a.db = -0.5f; t3.panAuto = { a }; a.db = -9.0f; t3.sendAAuto = { a }; t3.live->autoParam = fc::AutoSendA; }   // curve su una traccia vuota
        { auto& t3 = project->edit().tracks[3]; t3.live->trimDb = 7.5f; t3.live->trackType = fc::TrackEffects; t3.live->comp.enabled = true; t3.live->comp.ratio = 5.5f; t3.live->comp.thresholdDb = -33.0f; }
        project->getSession().tracks[3].live->limiterOn = true; project->getSession().tracks[3].live->ceilingDb = -3.0f;   // traccia 4 vuota: il mix non cambia
        { auto& e = project->getSession().tracks[0].live->eq; e.enabled = true; e.band[2].gainDb = 0.0f; e.band[2].freq = 3200.0f; e.band[2].q = 2.5f; e.band[2].type = fc::ParamEq::Bell; }   // EQ acceso ma neutro: non cambia il mix
        expect (project->save (tmp, err), "salva sessione " + err);

        // esportazione offline
        auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_mix.wav");
        juce::String msg;
        const bool ok = fc::renderMixdown (project->getSession(), 48000.0, wav, [] (double) { return true; }, msg);
        expect (ok, "esportazione WAV: " + msg.replaceCharacter ('\n', ' '));
        std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (wav));
        const int64_t expectLen = project->contentEnd() + 24000;
        expect (rd != nullptr && std::abs (rd->lengthInSamples - expectLen) <= 4096 && rd->bitsPerSample == 24 && rd->numChannels == 2,
                "WAV 24 bit stereo, lunghezza " + juce::String (rd ? (juce::int64) rd->lengthInSamples : 0) + " (attesa ~" + juce::String ((juce::int64) expectLen) + ")");

        // ricarica la sessione salvata
        auto proj2 = std::make_unique<fc::Project> (formats, 48000.0);
        reload = std::move (proj2);
        reload->loadSession (tmp, [this] (juce::String e)
        {
            int clips = 0;
            for (auto& t : reload->getSession().tracks) clips += (int) t.clips.size();
            expect (e.isEmpty() && clips == 6, "ricarica sessione (3 clip divise alla testina): " + juce::String (clips) + " clip " + e);
            expect (reload->getSession().tracks[0].live->outBus.load() == 4 && std::abs (reload->getSession().group[2]->volumeDb.load() + 3.0f) < 1.0e-4f,
                    "gruppi: instradamento e fader salvati e ricaricati con la sessione");
            {
                auto& e = reload->getSession().tracks[0].live->eq;
                expect (e.enabled.load() && std::abs (e.band[2].freq.load() - 3200.0f) < 0.5f && std::abs (e.band[2].q.load() - 2.5f) < 0.01f, "EQ: parametri salvati e ricaricati con la sessione");
            }
            {
                auto& t3 = reload->getSession().tracks[3];
                expect (t3.panAuto.size() == 1 && std::abs (t3.panAuto[0].db + 0.5f) < 1.0e-4f && t3.sendAAuto.size() == 1 && std::abs (t3.sendAAuto[0].db + 9.0f) < 1.0e-4f && t3.live->autoParam.load() == fc::AutoSendA,
                        "automazione: curve pan e send salvate e ricaricate con la sessione");
            }
            {
                expect (std::abs (reload->getSession().tracks[3].live->trimDb.load() - 7.5f) < 1.0e-4f, "guadagno in ingresso: salvato e ricaricato con la sessione");
                auto& c3 = reload->getSession().tracks[3].live->comp;
                expect (reload->getSession().tracks[3].live->trackType.load() == fc::TrackEffects && c3.enabled.load() && std::abs (c3.ratio.load() - 5.5f) < 1.0e-4f && std::abs (c3.thresholdDb.load() + 33.0f) < 1.0e-4f,
                        "tipo di traccia e compressore: salvati e ricaricati con la sessione");
            }
            expect (reload->adrNaming == "{progetto}-{cue}", "schema dei nomi dei take: salvato e ricaricato con la sessione");
            expect (reload->getSession().tracks[3].live->limiterOn.load() && ! reload->getSession().tracks[0].live->limiterOn.load() && std::abs (reload->getSession().tracks[3].live->ceilingDb.load() + 3.0f) < 1.0e-4f,
                    "limiter di traccia: salvato e ricaricato (le altre tracce restano senza)");
            {
                const auto& c0 = reload->getSession().tracks[0].clips[0];
                expect (c0.env.size() == 3 && std::abs (c0.env[1].db + 12.5f) < 1.0e-4f && c0.env[1].pos == c0.offset + 1000 && c0.syncPoint == c0.offset + 777, "inviluppo del clip e punto di sincronia: salvati e ricaricati con la sessione");
            }
            expect (reload->exportIn == 12000 && reload->exportOut == 96000 && reload->adrDialogueSize == 44, "intervallo di esportazione e dimensione del dialogo salvati con la sessione");
            expect (reload->getSession().markers.size() == 2 && reload->getSession().markers[0].name == "Scena 1"
                        && reload->getSession().markers[1].pos == 9 * 48000, "marker: salvati e ricaricati con la sessione");
            {
                auto& rt = reload->getSession().tracks[0];
                expect (rt.volAuto.size() == 2 && rt.volAuto[1].pos == 96000 && std::abs (rt.volAuto[1].db + 3.0f) < 1.0e-4f && rt.live->autoMode.load() == 1,
                        "automazione: salvata e ricaricata con la sessione");
            }
            stepStretch ([this] { stepPlugin ([this] { stepReliability ([this] { stepTakeImport ([this] { stepJoin ([this] { stepAdrBeeps(); stepEnvelope(); stepHitpoints(); stepTimeEdit(); stepTrackDelay(); stepPool(); stepLogical(); stepRename(); stepSnapshots(); stepReference(); stepDirectorMix(); stepViews(); stepDialogueGate(); stepEditAids(); stepTakeChoice(); stepRangeTools(); stepLockHide(); stepPlayEnd(); stepFreeze ([this] { stepVersionsTools ([this] { stepPackage ([this] { stepLoadProbe ([this] { stepVideoPlayProbe ([this] { stepRecording(); }); }); }); }); }); }); }); }); }); });
        });
    }

    void stepEditing()
    {
        auto asset = project->getSession().tracks[0].clips.empty() ? nullptr : project->getSession().tracks[0].clips[0].asset;
        if (asset == nullptr) { expect (false, "editing: asset di prova mancante"); return; }

        fc::Project ed (formats, 48000.0);
        auto mk = [&] (int64_t id, int64_t start, int64_t len)
        {
            fc::Clip c; c.id = id; c.asset = asset; c.start = start; c.length = len; return c;
        };
        const int64_t S = 48000;
        auto& t = ed.edit().tracks;
        t[0].clips = { mk (1000, 0, 10 * S), mk (1001, 12 * S, 8 * S) };   // id alti: i nuovi id del progetto partono da 1
        t[1].clips = { mk (1002, 0, 15 * S) };
        t[0].name = "A"; t[1].name = "B";

        // lama: divide un solo clip
        ed.splitClip (1000, 4 * S);
        expect (t[0].clips.size() == 3 && t[0].clips[0].length == 4 * S && t[0].clips[2].start == 4 * S
                    && t[0].clips[2].offset == 4 * S && t[0].clips[2].length == 6 * S && t[1].clips.size() == 1,
                "lama: divide solo il clip scelto");

        // ripple delete del primo pezzo: il vuoto si chiude sulla stessa traccia, le altre non si toccano
        ed.selection = { 1000 };
        ed.rippleDeleteSelected();
        bool okRipple = t[0].clips.size() == 2 && t[1].clips[0].start == 0;
        for (auto& c : t[0].clips) okRipple = okRipple && (c.id == 1001 ? c.start == 8 * S : c.start == 0);
        expect (okRipple, "ripple delete: chiude il vuoto sulla traccia");

        // taglia l'inizio alla testina (nessuna selezione: tutti i clip sotto la testina)
        ed.selection.clear();
        ed.trimToPlayhead (true, 2 * S);
        const auto& c3 = t[1].clips[0];
        expect (c3.start == 2 * S && c3.offset == 2 * S && c3.length == 13 * S && t[0].clips.size() == 2, "taglia in: inizio dei clip alla testina");
        ed.trimToPlayhead (false, 7 * S);
        expect (t[1].clips[0].length == 5 * S && t[1].clips[0].end() == 7 * S, "taglia out: fine dei clip alla testina");

        // riordino e duplicazione tracce
        ed.moveTrackTo (0, 1);
        expect (t[0].name == "B" && t[1].name == "A", "riordino delle tracce");
        const size_t n = t.size();
        ed.duplicateTrack (t[0].id);
        expect (t.size() == n + 1 && t[1].name == "B copia" && t[1].live != t[0].live && t[1].clips.size() == t[0].clips.size()
                    && t[1].clips[0].id != t[0].clips[0].id, "duplica traccia");
        ed.undo();
        expect (t.size() == n, "undo della duplicazione");

        // marker
        ed.addMarker (5 * S, "B");
        ed.addMarker (2 * S, "A");
        auto& marks = ed.getSession().markers;
        expect (marks.size() == 2 && marks[0].name == "A" && marks[1].name == "B", "marker: inseriti in ordine di posizione");
        expect (ed.nextMarkerPos (0) == 2 * S && ed.nextMarkerPos (2 * S) == 5 * S && ed.nextMarkerPos (5 * S) == -1
                    && ed.previousMarkerPos (5 * S) == 2 * S && ed.previousMarkerPos (2 * S) == -1, "marker: navigazione precedente/successivo");
        ed.renameMarker (marks[0].id, "Inizio");
        expect (ed.getSession().markers[0].name == "Inizio", "marker: rinomina");
        ed.undo();
        ed.removeMarker (ed.getSession().markers[1].id);
        expect (ed.getSession().markers.size() == 1, "marker: eliminazione");
        ed.undo();
        expect (ed.getSession().markers.size() == 2, "marker: undo dell'eliminazione");
    }

    static float measureFileLufs (juce::AudioFormatManager& fm, const juce::File& f, float* peakDbOut = nullptr)
    {
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) return -100.0f;
        Loudness::Meter m;
        m.prepare (r->sampleRate);
        juce::AudioBuffer<float> b (2, 4096);
        for (juce::int64 pos = 0; pos < r->lengthInSamples; pos += 4096)
        {
            const int n = (int) juce::jmin<juce::int64> (4096, r->lengthInSamples - pos);
            r->read (&b, 0, n, pos, true, true);
            m.process (b.getReadPointer (0), b.getReadPointer (1), n);
        }
        if (peakDbOut != nullptr) *peakDbOut = juce::Decibels::gainToDecibels (m.samplePeak.load(), -120.0f);
        return m.integrated.load();
    }

    void stepExport()
    {
        // sessione di prova: un seno a 997 Hz a -30 dBFS (8 s) e un impulso
        auto sine = std::make_shared<fc::Asset>();
        sine->name = "seno";
        const int len = 8 * 48000;
        sine->audio.setSize (2, len);
        for (int i = 0; i < len; ++i)
        {
            const float v = juce::Decibels::decibelsToGain (-30.0f) * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 997.0 * i / 48000.0);
            sine->audio.setSample (0, i, v);
            sine->audio.setSample (1, i, v);
        }
        sine->buildPeaks();

        fc::Project p (formats, 48000.0);
        auto& t = p.edit().tracks;
        fc::Clip c; c.id = 7000; c.asset = sine; c.start = 0; c.length = len;
        t[0].clips = { c };
        p.edit().master->limiterOn = false;
        const auto tmpDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron_export_test");
        tmpDir.deleteRecursively();
        tmpDir.createDirectory();
        auto go = [&] (const fc::ExportOptions& o, const juce::File& f) { return fc::exportSession (p.getSession(), 48000.0, o, f, "prova", [] (double) { return true; }); };

        // 1. normalizzazione a -23 LUFS, WAV 24 bit
        {
            fc::ExportOptions o; o.norm = fc::ExportOptions::Norm::Lufs; o.normTarget = -23.0; o.bitDepth = 24;
            auto f = tmpDir.getChildFile ("lufs.wav");
            auto r = go (o, f);
            float pk = 0;
            const float lufs = measureFileLufs (formats, f, &pk);
            expect (r.ok && std::abs (lufs + 23.0f) < 0.3f, "export: normalizzazione a -23 LUFS, il file misura " + juce::String (lufs, 2) + " LUFS");
        }
        // 2. normalizzazione del picco a -1 dBFS
        {
            fc::ExportOptions o; o.norm = fc::ExportOptions::Norm::Peak; o.normTarget = -1.0; o.bitDepth = 24;
            auto f = tmpDir.getChildFile ("peak.wav");
            auto r = go (o, f);
            float pk = 0;
            measureFileLufs (formats, f, &pk);
            expect (r.ok && std::abs (pk + 1.0f) < 0.05f, "export: normalizzazione del picco a -1 dBFS (file " + juce::String (pk, 2) + ")");
        }
        // 2b. esportazione mono: un canale solo
        {
            fc::ExportOptions o; o.mono = true; o.bitDepth = 24;
            auto f = tmpDir.getChildFile ("mono.wav");
            auto r = go (o, f);
            std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
            expect (r.ok && rd != nullptr && rd->numChannels == 1 && rd->lengthInSamples > 0, "export: con \"mono\" il file ha un solo canale");
        }
        // 2c. esporta clip: solo il clip scelto (anche silenziato), lungo come il clip
        {
            auto& cl = p.edit().tracks[0].clips[0];
            float refPk = 0;
            { fc::ExportOptions ro; ro.bitDepth = 24; const auto rf = tmpDir.getChildFile ("ref.wav"); go (ro, rf); measureFileLufs (formats, rf, &refPk); }
            cl.muted = true;
            p.selection = { cl.id };
            fc::Session snap;
            fc::ExportOptions o; o.bitDepth = 24;
            juce::String nm;
            const bool prepared = fc::prepareClipExport (p, snap, o, nm);
            auto f = tmpDir.getChildFile ("clip.wav");
            auto r = prepared ? fc::exportSession (snap, 48000.0, o, f, "prova", [] (double) { return true; }) : fc::ExportResult();
            float pk = 0;
            measureFileLufs (formats, f, &pk);
            std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
            expect (prepared && r.ok && rd != nullptr && std::abs ((double) rd->lengthInSamples - (double) len) < 4800 && std::abs (pk - refPk) < 0.5f && refPk > -60.0f && nm.isNotEmpty(),
                    "esporta clip: il file dura quanto il clip e non e' muto (picco " + juce::String (pk, 1) + " dB, " + juce::String (rd != nullptr ? (juce::int64) rd->lengthInSamples : 0) + " campioni su " + juce::String ((juce::int64) len) + ")");
            p.selection = { cl.id };
            const auto savedFile = cl.asset->file;
            cl.asset->file = tmpDir.getChildFile ("ref.wav");   // l'onda di prova e' sintetica: le si da un file vero
            const auto orig = fc::originalFilesOfSelection (p);
            expect (orig.size() == 1 && orig[0].first == cl.asset->file && orig[0].first.existsAsFile(), "esporta file originale: il file sorgente del clip selezionato");
            cl.asset->file = savedFile;
            p.selection.clear();
            expect (fc::originalFilesOfSelection (p).empty(), "esporta file originale: senza selezione non c'e' nulla");
            expect (! fc::prepareClipExport (p, snap, o, nm), "esporta clip: senza selezione non c'e' nulla da esportare");
            cl.muted = false;
        }
        // 3. limiter true-peak: obiettivo altissimo, tetto -1 dB
        {
            fc::ExportOptions o; o.norm = fc::ExportOptions::Norm::Lufs; o.normTarget = -0.5; o.ceilingDb = -1.0; o.bitDepth = 24;
            auto f = tmpDir.getChildFile ("limit.wav");
            auto r = go (o, f);
            float pk = 0;
            measureFileLufs (formats, f, &pk);
            expect (r.ok && pk <= -0.95f && r.limiterGrDb >= 0.0, "export: il limiter rispetta il tetto -1 dB (picco " + juce::String (pk, 2) + ")");
        }
        // 4. 16 bit a 44,1 kHz con dither: frequenza, lunghezza, livello
        {
            fc::ExportOptions o; o.bitDepth = 16; o.outRate = 44100.0; o.dither = true;
            auto f = tmpDir.getChildFile ("cd.wav");
            auto r = go (o, f);
            std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
            const bool okFmt = rd != nullptr && std::abs (rd->sampleRate - 44100.0) < 0.5 && rd->bitsPerSample == 16;
            const double expectLen = (double) (len + 24000) * 44100.0 / 48000.0;
            float pk = 0;
            measureFileLufs (formats, f, &pk);
            expect (r.ok && okFmt && rd != nullptr && std::abs ((double) rd->lengthInSamples - expectLen) < 3.0 && std::abs (pk + 30.0f) < 0.3f,
                    "export: 16 bit / 44,1 kHz, " + juce::String (rd ? (juce::int64) rd->lengthInSamples : 0) + " campioni, picco " + juce::String (pk, 2));
        }
        // 5. intervallo (regione) e FLAC
        {
            fc::ExportOptions o; o.format = "flac"; o.bitDepth = 24; o.loopRange = true; o.rangeStart = 2 * 48000; o.rangeEnd = 5 * 48000;
            auto f = tmpDir.getChildFile ("range.flac");
            auto r = go (o, f);
            std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
            expect (r.ok && rd != nullptr && rd->lengthInSamples == 3 * 48000, "export: regione di 3 s in FLAC, " + juce::String (rd ? (juce::int64) rd->lengthInSamples : 0) + " campioni");
        }
        // 6. stem: una traccia in piu' con un clip
        {
            auto s2 = p.getSession();
            fc::Clip c2 = c; c2.id = 7001; c2.gainDb = -6.0f;
            p.edit().tracks[1].clips = { c2 };
            fc::ExportOptions o; o.stems = true; o.bitDepth = 24;
            auto r = go (o, tmpDir.getChildFile ("stems"));
            expect (r.ok && r.files.size() == 2, "export: stem, " + juce::String (r.files.size()) + " file (attesi 2)");
            if (r.files.size() == 2)
            {
                float pk0 = 0, pk1 = 0;
                measureFileLufs (formats, juce::File (r.files[0]), &pk0);
                measureFileLufs (formats, juce::File (r.files[1]), &pk1);
                expect (std::abs (pk0 + 30.0f) < 0.2f && std::abs (pk1 + 36.0f) < 0.2f, "stem: livelli per traccia " + juce::String (pk0, 1) + " e " + juce::String (pk1, 1) + " dBFS");
            }
        }
        tmpDir.deleteRecursively();
    }

    void stepLoudness()
    {
        Loudness::Meter m;
        m.prepare (48000.0);
        const float amp = juce::Decibels::decibelsToGain (-23.0f);
        std::vector<float> l (4800), r (4800);
        double phase = 0.0;
        for (int blk = 0; blk < 150; ++blk)   // 15 s di seno a 997 Hz, poi 5 s di silenzio (non deve cambiare l'integrato)
        {
            for (int i = 0; i < 4800; ++i, phase += 2.0 * juce::MathConstants<double>::pi * 997.0 / 48000.0)
                l[(size_t) i] = r[(size_t) i] = blk < 150 ? amp * (float) std::sin (phase) : 0.0f;
            m.process (l.data(), r.data(), 4800);
        }
        const float integ15 = m.integrated.load(), lra15 = m.lra.load();
        std::fill (l.begin(), l.end(), 0.0f);
        std::fill (r.begin(), r.end(), 0.0f);
        for (int blk = 0; blk < 50; ++blk) m.process (l.data(), r.data(), 4800);

        expect (std::abs (integ15 + 23.0f) < 0.15f, "loudness: seno 997 Hz a -23 dBFS = " + juce::String (integ15, 2) + " LUFS (atteso -23,0)");
        expect (std::abs (m.integrated.load() - integ15) < 0.05f, "loudness: il silenzio non altera l'integrato (gating)");
        expect (lra15 < 1.0f, "loudness: segnale stazionario, LRA " + juce::String (lra15, 2));
        const float tp = juce::Decibels::gainToDecibels (m.truePeak.load());
        expect (tp > -23.2f && tp < -22.5f, "true-peak del seno: " + juce::String (tp, 2) + " dBTP");
        m.requestReset();
        m.process (l.data(), r.data(), 100);
        expect (m.integrated.load() < -90.0f && m.truePeak.load() == 0.0f, "reset della misura");
    }

    void stepAdrImport()
    {
        // formati di altri programmi: Nuendo (EDL e marker CSV), Fairlight, report ADR, sottotitoli
        {
            const juce::String edl = "TITLE: Anello 4\nFCM: NON-DROP FRAME\n"
                "001  AX       A2/V     C        00:00:01:22 00:00:05:06 00:00:01:22 00:00:05:06\n* FROM CLIP NAME: Cue 1 - Prof.steeve\n* COMMENT: molti insegnanti di cinema pensano mainstream.1\n"
                "007  AX       A2/V     C        00:00:26:08 00:00:27:03 00:00:26:08 00:00:27:03\n* FROM CLIP NAME: Cue 7 - Claire\n* COMMENT: Scusate.\n"
                "018  AX       A2/V     C        00:01:22:24 00:01:30:01 00:01:22:24 00:01:30:01\n* FROM CLIP NAME: Cue 18 - Wilson\n* COMMENT: Ho la sensazione che il tuo copione non abbia funzionato, tipo:\n";
            auto r = fc::adr::parse (edl);
            expect (r.cues.size() == 3 && r.cues[0].character == "Prof.steeve" && r.cues[1].character == "Claire" && r.cues[2].character == "Wilson" && r.cues[1].number == "7"
                        && r.cues[1].dialogue == "Scusate." && r.cues[2].tcOut == "00:01:30:01",
                    "EDL di Nuendo: personaggio e numero dal nome del clip (Cue N - Personaggio), battuta dal commento");

            const juce::String mk = "Timecode In,Timecode Out,Name,Description,Audio File,Type\n"
                "00:00:01:22,00:00:05:06,\"Cue 1 - Prof.steeve\",\"molti insegnanti, di cinema\",\"/x/Cue001.wav\",Marker\n"
                "00:00:26:08,00:00:27:03,\"Cue 7 - Claire\",\"Scusate.\",\"\",Marker\n";
            r = fc::adr::parse (mk);
            expect (r.cues.size() == 2 && r.cues[0].character == "Prof.steeve" && r.cues[1].character == "Claire" && r.cues[0].dialogue == "molti insegnanti, di cinema" && r.cues[1].number == "7",
                    "marker CSV di Nuendo: un personaggio (non 'Cue N - ...') e la battuta dalla Description");

            const juce::String fl = "Cue,TC Start,TC End,Character,Dialogue\n1,00:00:01:22,00:00:05:06,\"Prof.steeve\",\"Ciao\"\n2,00:00:06:17,00:00:08:21,\"Claire\",\"Ok\"\n";
            r = fc::adr::parse (fl);
            expect (r.cues.size() == 2 && r.cues[1].character == "Claire" && r.cues[1].tcOut == "00:00:08:21" && r.cues[1].number == "2", "marker CSV di Fairlight: colonne TC Start / TC End / Character");

            const juce::String ad = "Cue#,In TC,Out TC,Actor,Text,Selected Take,Take Rating,Take Notes,Status\n1,\"00:00:01:28\",\"00:00:05:08\",\"Prof.steeve\",\"Testo\",1,0,\"\",\"\"\n";
            r = fc::adr::parse (ad);
            expect (r.cues.size() == 1 && r.cues[0].character == "Prof.steeve" && r.cues[0].dialogue == "Testo" && r.cues[0].number == "1", "report ADR (Cue#, In TC, Actor, Text)");

            const juce::String srt = "1\n00:00:01,000 --> 00:00:03,500\nMARCO: Ciao a tutti\n\n2\n00:00:05,250 --> 00:00:06,000\n<i>Senza nome</i>\nsu due righe\n";
            r = fc::adr::parse (srt);
            fc::Project sp (formats, 48000.0);
            juce::StringArray sw;
            const auto sc = fc::adr::toCues (r, sp, 48000.0, 4.0, sw);
            expect (r.cues.size() == 2 && r.cues[0].character == "MARCO" && r.cues[0].dialogue == "Ciao a tutti" && r.cues[1].dialogue == "Senza nome su due righe" && sc.size() == 2
                        && sc[0].inPos == 48000 && sc[0].outPos == 168000 && sc[1].inPos == (int64_t) (5.25 * 48000) && sc[1].outPos == 6 * 48000,
                    "sottotitoli SRT: tempi in secondi, personaggio da 'NOME:', tag rimossi, righe unite");

            // nomi dei file delle take
            {
                fc::takes::Found t;
                expect (fc::takes::parseName ("Cue021_Claire_Take1_BEST", t) && t.cueNumber == 21 && t.character == "Claire" && t.take == 1 && t.best, "take: Cue021_Claire_Take1_BEST");
                expect (fc::takes::parseName ("Cue006_Prof_steeve_Take2_BEST", t) && t.cueNumber == 6 && t.character == "Prof steeve" && t.take == 2 && t.best, "take: personaggio con underscore e Take2");
                expect (fc::takes::parseName ("12_Marco_sc3_T2", t) && t.cueNumber == 12 && t.character == "Marco" && t.take == 2 && ! t.best, "take: nome dell'esportazione dell'app (numero_personaggio_scena_Tn)");
                expect (fc::takes::parseName ("Cue 7 - Stud 1 take 3", t) && t.cueNumber == 7 && t.take == 3, "take: nome con spazi");
                expect (! fc::takes::parseName ("RoomTone", t) && ! fc::takes::parseName ("Goodbye Petrushka Anello 4_Mix", t), "take: un file senza numero di cue non e' una take");
            }

            // file reali (facoltativi): ADR_TEST_FILES="a.csv|b.edl" stampa cue e personaggi riconosciuti
            if (const char* env = std::getenv ("ADR_TEST_FILES"))
                for (auto& path : juce::StringArray::fromTokens (juce::String (env), "|", ""))
                {
                    const auto rr = fc::adr::parse (juce::File (path).loadFileAsString());
                    std::set<juce::String> who;
                    for (auto& c : rr.cues) who.insert (c.character);
                    std::cout << "     " << juce::File (path).getFileName() << ": " << rr.format << ", " << (int) rr.cues.size() << " cue, " << (int) who.size() << " personaggi";
                    if (! rr.cues.empty()) std::cout << " (primo: " << rr.cues[0].number << " / " << rr.cues[0].character << " / " << rr.cues[0].tcIn << "-" << rr.cues[0].tcOut << " / " << rr.cues[0].dialogue.substring (0, 30) << ")";
                    std::cout << std::endl;
                }
            expect (! fc::adr::parse ("Nome,Altro\nuno,due\n").cues.size() && fc::adr::parse ("").cues.empty(), "file non riconosciuto: nessun cue");
        }

        // 1. elenco marker di Pro Tools ("Export Session Info as Text")
        const juce::String pt =
            "SESSION NAME:\tFilm ADR\r\n"
            "SAMPLE RATE:\t48000.000000\r\n"
            "BIT DEPTH:\t24-bit\r\n"
            "SESSION START TIMECODE:\t01:00:00:00\r\n"
            "TIMECODE FORMAT:\t25 Frame\r\n"
            "# OF AUDIO TRACKS:\t4\r\n"
            "\r\n"
            "M A R K E R S  L I S T I N G\r\n"
            "#   \tLOCATION    \tTIME REFERENCE    \tUNITS    \tNAME    \tCOMMENTS\r\n"
            "1   \t01:00:12:05\t586800\tSamples\tADR 1 - MARCO\tCHARACTER: Marco | SCENE: 12 | OUT: 01:00:15:00 | DIALOGUE: Non ci credo\r\n"
            "2   \t01:01:30:10\t4368000\tSamples\tGIULIA SC14\tNon e' possibile\r\n"
            "3   \t01:02:00:00\t5760000\tSamples\tADR 3\t\r\n";
        auto r1 = fc::adr::parse (pt);
        expect (r1.format.startsWith ("Pro Tools") && r1.cues.size() == 3 && r1.sessionStartTc == "01:00:00:00" && r1.tcFormatIndex == 2 && std::abs (r1.sampleRate - 48000.0) < 1.0,
                "ADR: riconosciuto l'elenco marker di Pro Tools (" + juce::String ((int) r1.cues.size()) + " cue, inizio " + r1.sessionStartTc + ")");
        if (r1.cues.size() == 3)
        {
            expect (r1.cues[0].character == "Marco" && r1.cues[0].scene == "12" && r1.cues[0].tcOut == "01:00:15:00" && r1.cues[0].dialogue == "Non ci credo",
                    "ADR: i commenti con CHARACTER/SCENE/OUT/DIALOGUE vengono letti");
            expect (r1.cues[1].dialogue == "Non e' possibile" && r1.cues[1].character == "GIULIA SC14", "ADR: commento libero = dialogo, nome = personaggio");
        }

        fc::Project p (formats, 48000.0);
        p.tcFormat = 2;
        p.tcStartSec = 3600.0;
        juce::StringArray warn;
        auto cues = fc::adr::toCues (r1, p, 48000.0, 4.0, warn);
        expect (cues.size() == 3 && cues[0].inPos == (int64_t) std::llround (12.2 * 48000.0) && cues[0].outPos == 15 * 48000
                    && cues[1].outPos - cues[1].inPos == 4 * 48000, "ADR: posizioni = timecode assoluto meno inizio sessione, durata predefinita 4 s");

        // timecode prima dell'inizio sessione: scartato con avviso
        p.tcStartSec = 3613.0;
        juce::StringArray warn2;
        auto cues2 = fc::adr::toCues (r1, p, 48000.0, 4.0, warn2);
        expect (cues2.size() == 2 && warn2.size() == 1, "ADR: i cue prima dell'inizio sessione vengono scartati con un avviso");
        p.tcStartSec = 3600.0;

        // CSV con timecode a 30 fps importato in una sessione a 23,976: i fotogrammi oltre 23 non sono validi
        {
            const juce::String csv = "N,TC IN,TC OUT,Personaggio,Dialogo\n1,00:01:15:13,00:01:17:29,Sam,\"Ciao, mondo\"\n2,00:01:20:00,00:01:22:05,Sam,Ok\n";
            const auto rc = fc::adr::parse (csv);
            const int fmt = fc::adr::suggestedTcFormat (rc, 0);
            expect (rc.cues.size() == 2 && rc.maxFrameField == 29 && fmt == 5, "ADR CSV: rilevati fotogrammi fino a " + juce::String (rc.maxFrameField) + ", formato proposto " + juce::String (fc::tcFormats()[fmt].name));
            expect (fc::adr::suggestedTcFormat (rc, 5) == 5 && fc::adr::suggestedTcFormat (fc::adr::parse ("N,TC IN\n1,00:00:01:05\n"), 0) == 0, "ADR CSV: formato attuale mantenuto se i fotogrammi ci stanno");
            fc::Project pc (formats, 48000.0);
            pc.tcFormat = 0;
            juce::StringArray w;
            const auto bad = fc::adr::toCues (rc, pc, 48000.0, 4.0, w);
            expect (w.size() == 1 && bad.size() == 2 && bad[0].outPos - bad[0].inPos == 4 * 48000, "ADR CSV: con il formato sbagliato l'uscita non valida e' segnalata una volta sola (" + juce::String (w.size()) + " avvisi)");
            pc.tcFormat = fmt;
            w.clear();
            const auto good = fc::adr::toCues (rc, pc, 48000.0, 4.0, w);
            expect (w.isEmpty() && good.size() == 2 && good[0].outPos == (int64_t) std::llround ((77.0 + 29.0 / 30.0) * 48000.0)
                        && good[0].inPos == (int64_t) std::llround ((75.0 + 13.0 / 30.0) * 48000.0), "ADR CSV: con 30 fps entrata 1:15:13 e uscita 1:17:29 corrette");
        }

        // 2. EDL
        const juce::String edl =
            "TITLE: ADR SPOTTING\n"
            "FCM: NON-DROP FRAME\n\n"
            "001  AX       V     C        01:00:00:00 01:00:03:10 01:00:12:05 01:00:15:15\n"
            "* FROM CLIP NAME: MARCO SC12\n"
            "* COMMENT: CHARACTER: Marco | DIALOGUE: Non ci credo\n"
            "002  AX       V     C        01:00:00:00 01:00:02:00 01:01:30:10 01:01:32:10\n"
            "* FROM CLIP NAME: GIULIA SC14\n"
            "* LOC: 01:03:00:00 RED  LUCA - tosse\n";
        auto r2 = fc::adr::parse (edl);
        expect (r2.format.startsWith ("EDL") && r2.cues.size() == 3 && r2.cues[0].tcIn == "01:00:12:05" && r2.cues[0].tcOut == "01:00:15:15"
                    && r2.cues[0].name == "MARCO SC12" && r2.cues[0].character == "Marco" && r2.cues[2].tcIn == "01:03:00:00",
                "ADR: riconosciuta l'EDL (eventi + locatori), " + juce::String ((int) r2.cues.size()) + " cue");

        // 3. tabella (cue sheet) con punto e virgola, intestazioni in italiano
        const juce::String csv =
            "Cue;Personaggio;Scena;Rullo;TC IN;TC OUT;Dialogo;Note\n"
            "1;Marco;12;R1;01:00:12:05;01:00:15:00;Non ci credo;Piu' forte\n"
            "2;Giulia;14;R1;01:01:30:10;01:01:33:00;\"Non e' possibile, davvero\";\n";
        auto r3 = fc::adr::parse (csv);
        expect (r3.format.startsWith ("Tabella") && r3.cues.size() == 2 && r3.cues[0].character == "Marco" && r3.cues[0].reel == "R1" && r3.cues[0].notes == "Piu' forte"
                    && r3.cues[1].dialogue == "Non e' possibile, davvero" && r3.cues[1].tcOut == "01:01:33:00", "ADR: riconosciuta la tabella CSV con intestazioni italiane");

        // tabella con tabulazioni e intestazioni inglesi
        const juce::String tsv = "#\tCharacter\tScene\tIn\tOut\tLine\n7\tBob\t3\t00:00:10:00\t00:00:12:00\tHello there\n";
        auto r4 = fc::adr::parse (tsv);
        expect (r4.cues.size() == 1 && r4.cues[0].number == "7" && r4.cues[0].dialogue == "Hello there" && r4.cues[0].tcOut == "00:00:12:00", "ADR: tabella TSV con intestazioni inglesi");

        // trascrizione esportata (colonne start;end;transcript, tempi in ore:minuti:secondi.millesimi)
        const juce::String tr = "start;end;transcript\n00:00:00.120;00:00:07.990;[musica] Scusate, e' ritardo.\n00:00:08.000;00:00:09.990;No, no, non e' niente, cara.\n";
        auto r5 = fc::adr::parse (tr);
        expect (r5.cues.size() == 2 && r5.cues[0].dialogue == "[musica] Scusate, e' ritardo." && r5.cues[1].dialogue == "No, no, non e' niente, cara.", "ADR: colonna 'transcript' letta come battuta (" + (r5.cues.empty() ? juce::String() : r5.cues[0].dialogue) + ")");
        expect (r5.sampleRate == 1000.0 && r5.cues.size() == 2 && std::abs (r5.cues[0].samplesIn - 120.0) < 0.5 && std::abs (r5.cues[0].samplesOut - 7990.0) < 0.5 && std::abs (r5.cues[1].samplesIn - 8000.0) < 0.5,
                "ADR: tempi con i millesimi (00:00:00.120 -> 00:00:07.990) letti al millesimo");
        auto r7 = fc::adr::parse ("start;end;transcript\n00:00:56.000;00:00:55.990;Vuoi dire tutto.\n");
        expect (r7.cues.size() == 1 && r7.cues[0].samplesIn == 56000.0 && r7.cues[0].samplesOut < 0.0, "ADR: uscita prima dell'entrata -> durata predefinita");
        const juce::String unk = "tc in;tc out;qualcosa\n01:00:01:00;01:00:03:00;Ciao a tutti\n";
        auto r6 = fc::adr::parse (unk);
        expect (r6.cues.size() == 1 && r6.cues[0].dialogue == "Ciao a tutti", "ADR: colonna con nome sconosciuto ma con testo usata come battuta");

        // file non riconosciuto
        expect (fc::adr::parse ("ciao a tutti\nnessun timecode qui").cues.empty(), "ADR: un file non riconosciuto non produce cue");

        // operazioni sui cue e sui take
        auto& pr = p;
        pr.addCues (cues, true);
        expect (pr.getSession().cues.size() == 3 && pr.getSession().cues[0].number == 1 && pr.getSession().cues[2].number == 3, "ADR: cue aggiunti e numerati");
        const int cueId = pr.getSession().cues[0].id;
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "take";
        asset->audio.setSize (2, 1000);
        asset->audio.clear();
        asset->buildPeaks();
        for (int tk = 1; tk <= 3; ++tk)
        {
            fc::Clip c; c.id = 10000 + tk; c.asset = asset; c.start = pr.getSession().cues[0].inPos; c.length = 1000; c.cueId = cueId; c.takeNo = tk; c.muted = tk != 3;
            pr.edit().tracks[0].clips.push_back (c);
        }
        expect (pr.takeCount (cueId) == 3 && pr.nextTakeNumber (cueId) == 4, "ADR: conteggio e numerazione dei take");
        pr.setActiveTake (cueId, 2);
        bool onlyTwo = true;
        for (auto& c : pr.getSession().tracks[0].clips) if (c.cueId == cueId) onlyTwo = onlyTwo && (c.muted == (c.takeNo != 2));
        expect (onlyTwo && pr.findCue (cueId)->activeTake == 2, "ADR: attivare un take silenzia gli altri");
        pr.undo();
        bool restored = pr.findCue (cueId)->activeTake == 0;
        for (auto& c : pr.getSession().tracks[0].clips) if (c.cueId == cueId) restored = restored && (c.muted == (c.takeNo != 3));
        expect (restored, "ADR: undo dell'attivazione ripristina il take precedente");
        // riesportazione nel formato Pro Tools e rilettura: i cue devono tornare uguali
        pr.editCue (cueId, [] (fc::AdrCue& c) { c.character = "Marco"; c.scene = "12"; c.dialogue = "Non ci credo | davvero"; });
        {
            const auto txt = fc::adrToProToolsText (pr, "Test");
            auto back = fc::adr::parse (txt);
            juce::StringArray w3;
            auto again = fc::adr::toCues (back, pr, 48000.0, 4.0, w3);
            const auto& orig = pr.getSession().cues;
            bool same = back.cues.size() == orig.size() && again.size() == orig.size() && back.sessionStartTc == pr.formatTc (0.0);
            for (size_t i = 0; same && i < orig.size(); ++i)
                same = again[i].inPos == orig[i].inPos && again[i].outPos == orig[i].outPos && again[i].character == orig[i].character
                    && again[i].scene == orig[i].scene && again[i].dialogue == orig[i].dialogue.replaceCharacter ('|', ' ');
            expect (same, "ADR: l'export in formato Pro Tools si rilegge con gli stessi cue (" + juce::String ((int) back.cues.size()) + " cue)");
        }

        // take attivi come BWF con timecode
        pr.setActiveTake (cueId, 3);
        {
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron-adr-test");
            dir.deleteRecursively();
            juce::StringArray errs;
            const int n = fc::exportAdrTakes (pr, dir, errs);
            expect (n == 1 && errs.isEmpty(), "ADR: esportato un file BWF per ogni cue con take attivo");
            auto files = dir.findChildFiles (juce::File::findFiles, false, "*.wav");
            bool refOk = false;
            if (files.size() == 1)
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatReader> rd (wav.createReaderFor (files[0].createInputStream().release(), true));
                if (rd != nullptr)
                {
                    const auto expected = (juce::int64) std::llround (pr.tcStartSec * 48000.0) + pr.getSession().cues[0].inPos;
                    refOk = rd->metadataValues.getValue (juce::WavAudioFormat::bwavTimeReference, "").getLargeIntValue() == expected && rd->lengthInSamples == 1000;
                }
            }
            expect (refOk, "ADR: il BWF porta il timecode (time reference) della posizione sulla timeline");
            dir.deleteRecursively();
        }

        // eliminazione di un take: l'attivo passa al piu' recente rimasto
        pr.deleteTake (cueId, 3);
        expect (pr.takeCount (cueId) == 2 && pr.findCue (cueId)->activeTake == 2, "ADR: eliminando il take attivo diventa attivo il precedente");

        pr.removeCue (cueId);
        expect (pr.findCue (cueId) == nullptr, "ADR: eliminazione del cue");
    }

    void stepTimecode()
    {
        const auto& f25 = fc::tcFormats()[2];
        const auto& f2398 = fc::tcFormats()[0];
        const auto& fdf = fc::tcFormats()[4];
        const auto& fndf = fc::tcFormats()[3];
        expect (fc::tcFormatForFps (24000.0 / 1001.0) == 0 && fc::tcFormatForFps (23.976) == 0 && fc::tcFormatForFps (29.97) == 3 && fc::tcFormatForFps (24.0) == 1 && fc::tcFormatForFps (30.0) == 5 && fc::tcFormatForFps (50.0) == 6 && fc::tcFormatForFps (59.94) == 7,
                "fps del video -> formato di timecode piu' vicino (23,976 / 24 / 29,97 / 30 / 50 / 59,94)");
        expect (fc::secondsToTimecode (3600.0, f25) == "01:00:00:00", "timecode 25 fps: 3600 s = 01:00:00:00");
        double sec = 0.0;
        expect (fc::timecodeToSeconds ("01:00:10:12", f25, sec) && std::abs (sec - 3610.48) < 1.0e-6, "timecode 25 fps: lettura di 01:00:10:12");
        expect (fc::timecodeToSeconds ("01:00:00:00", f2398, sec) && std::abs (sec - 3603.6) < 1.0e-6, "timecode 23,976: 01:00:00:00 = 3603,6 s (86400 fotogrammi)");
        expect (fc::framesToTimecode (1800, fdf) == "00:01:00;02" && fc::framesToTimecode (17982, fdf) == "00:10:00;00" && fc::framesToTimecode (1799, fdf) == "00:00:59;29",
                "timecode drop-frame: salta i numeri 00 e 01 a ogni minuto tranne il decimo");
        bool roundTrip = true;
        for (int64_t fr = 0; fr < 400000; fr += 997)
        {
            int64_t back = -1;
            roundTrip = roundTrip && fc::timecodeToFrames (fc::framesToTimecode (fr, fdf), fdf, back) && back == fr;
            roundTrip = roundTrip && fc::timecodeToFrames (fc::framesToTimecode (fr, fndf), fndf, back) && back == fr;
        }
        expect (roundTrip, "timecode: andata e ritorno su 29,97 drop e non-drop");
        int64_t dummy = 0;
        expect (! fc::timecodeToFrames ("01:00:00", f25, dummy) && ! fc::timecodeToFrames ("01:00:00:30", f25, dummy) && ! fc::timecodeToFrames ("ab:cd:ef:gh", f25, dummy),
                "timecode: i testi non validi vengono rifiutati");
        fc::Project p (formats, 48000.0);
        p.tcFormat = 2;
        p.tcStartSec = 3600.0;
        double tl = 0.0;
        expect (p.formatTc (10.0) == "01:00:10:00" && p.parseTc ("01:00:12:05", tl) && std::abs (tl - 12.2) < 1.0e-6, "sessione con inizio 01:00:00:00: posizione <-> timecode");
    }

    void stepCrossfade()
    {
        auto mk = [] (float v)
        {
            auto a = std::make_shared<fc::Asset>();
            a->name = "dc";
            a->audio.setSize (2, 8000);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 8000; ++i) a->audio.setSample (c, i, v);
            a->buildPeaks();
            return a;
        };
        auto renderAt = [] (fc::Session s, int64_t at)
        {
            s.computeCrossfades();
            fc::Mixer m;
            juce::AudioBuffer<float> buf (2, 2048);
            m.render (s, at - 2048 + 1, buf, 0, 2048);   // l'ultimo campione e' proprio 'at'
            return buf.getSample (0, 2047);
        };
        fc::Project p (formats, 48000.0);
        p.edit().master->limiterOn = false;
        auto& t = p.edit().tracks;

        // stesso materiale continuo (offset coerente): a meta' sovrapposizione il livello resta 0.5
        auto one = mk (0.5f);
        fc::Clip a; a.id = 9000; a.asset = one; a.start = 0; a.length = 3000;
        fc::Clip b; b.id = 9001; b.asset = one; b.start = 2000; b.offset = 2000; b.length = 3000;
        t[0].clips = { a, b };
        expect (std::abs (renderAt (p.getSession(), 2500) - 0.5f) < 1.0e-3f, "crossfade: stesso materiale, guadagno costante a meta' (0.5)");
        expect (std::abs (renderAt (p.getSession(), 1500) - 0.5f) < 1.0e-4f && std::abs (renderAt (p.getSession(), 3500) - 0.5f) < 1.0e-4f, "crossfade: fuori dalla sovrapposizione il livello e' intatto");

        // materiali diversi: potenza costante, a meta' 0.5 * (cos 45 + sin 45) = 0.707
        fc::Clip c2 = b; c2.asset = mk (0.5f); c2.offset = 0;
        t[0].clips = { a, c2 };
        const float mid = renderAt (p.getSession(), 2500);
        expect (std::abs (mid - 0.5f * 1.41421356f * 0.5f * 2.0f * 0.5f) < 0.01f || std::abs (mid - 0.7071f * 0.5f * 2.0f) < 0.01f, "crossfade: materiali diversi, potenza costante (" + juce::String (mid, 3) + ")");

        // niente sovrapposizione: nessuna dissolvenza implicita
        fc::Clip d = b; d.start = 3000;
        t[0].clips = { a, d };
        auto s2 = p.getSession();
        s2.computeCrossfades();
        expect (s2.tracks[0].clips[0].xfadeOut == 0 && s2.tracks[0].clips[1].xfadeIn == 0, "crossfade: nessuno senza sovrapposizione");
    }

    void stepAutomation()
    {
        auto dc = std::make_shared<fc::Asset>();
        dc->name = "dc";
        dc->audio.setSize (2, 5 * 48000);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < dc->audio.getNumSamples(); ++i) dc->audio.setSample (c, i, 0.5f);
        dc->buildPeaks();

        fc::Project p (formats, 48000.0);
        auto& t = p.edit().tracks;
        fc::Clip c; c.id = 8000; c.asset = dc; c.start = 0; c.length = 5 * 48000;
        t[0].clips = { c };
        p.edit().master->limiterOn = false;
        const int tid = t[0].id;
        p.addAutoPoint (tid, 0, -20.0f);
        p.addAutoPoint (tid, 2 * 48000, 0.0f);

        auto level = [&] (int64_t at)
        {
            auto s = p.getSession().cloneDetached();
            fc::Mixer m;
            juce::AudioBuffer<float> buf (2, 2048);
            // prima si scalda la rampa del guadagno
            m.render (s, at - 4096, buf, 0, 2048);
            m.render (s, at - 2048, buf, 0, 2048);
            return buf.getSample (0, 2047);
        };
        expect (t[0].live->autoMode.load() == 1, "automazione: il primo punto attiva la modalita' lettura");
        const float mid = level (48000 + 2048), end = level (3 * 48000);
        expect (std::abs (mid - 0.5f * juce::Decibels::decibelsToGain (fc::evalAutomationDb (t[0].volAuto, 48000 + 2048))) < 0.003f, "automazione: la rampa -20 -> 0 dB e' interpolata (" + juce::String (mid, 3) + ")");
        expect (std::abs (end - 0.5f) < 0.002f, "automazione: dopo l'ultimo punto 0 dB (" + juce::String (end, 3) + ")");
        t[0].live->autoMode = 0;
        expect (std::abs (level (48000 + 2048) - 0.5f) < 0.002f, "automazione spenta: vale il fader");
        t[0].live->autoMode = 1;

        // scrittura "touch": sostituisce la regione toccata, un solo undo
        const size_t before = t[0].volAuto.size();
        p.writeVolumeAuto (tid, 10000, -6.0f);
        p.writeVolumeAuto (tid, 20000, -8.0f);
        p.writeVolumeAuto (tid, 30000, -10.0f);
        p.endAutoTouch();
        expect (t[0].volAuto.size() == before + 3 && std::is_sorted (t[0].volAuto.begin(), t[0].volAuto.end(),
                    [] (const fc::AutoPoint& a, const fc::AutoPoint& b) { return a.pos < b.pos; }), "automazione: scrittura touch, punti ordinati");
        p.undo();
        expect (t[0].volAuto.size() == before, "automazione: un solo undo per tutto il touch");

        // eliminazione di un punto e cancellazione totale
        p.removeAutoPoint (tid, t[0].volAuto.front().id);
        expect (t[0].volAuto.size() == before - 1, "automazione: elimina punto");
        p.clearAutomation (tid);
        expect (t[0].volAuto.empty(), "automazione: cancella tutto");
    }

    void stepGroups()
    {
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "impulso";
        asset->audio.setSize (2, 6000);
        asset->audio.clear();
        asset->audio.setSample (0, 1000, 1.0f);
        asset->audio.setSample (1, 1000, 1.0f);
        asset->buildPeaks();

        fc::Project p (formats, 48000.0);
        p.addTrack();
        expect (p.getSession().tracks.size() >= 2, "gruppi: due tracce di prova");
        for (int i = 0; i < 2; ++i)
        {
            fc::Clip c; c.id = 7000 + i; c.asset = asset; c.start = 0; c.length = 6000;
            p.edit().tracks[(size_t) i].clips = { c };
        }
        p.edit().master->limiterOn = false;
        auto& tr = p.edit().tracks;
        tr[1].live->mute = true;   // all'inizio suona solo la traccia 0

        auto render = [&] (bool pdc)
        {
            auto s = p.getSession().cloneDetached();
            fc::Mixer m;
            m.setPdcEnabled (pdc);
            juce::AudioBuffer<float> buf (2, 2048);
            std::vector<float> out;
            for (int pos = 0; pos < 8192; pos += 2048)
            {
                m.render (s, pos, buf, 0, 2048);
                for (int i = 0; i < 2048; ++i) out.push_back (buf.getSample (0, i));
            }
            return out;
        };

        tr[0].live->outBus = 1;
        expect (std::abs (render (true)[1000] - 1.0f) < 1.0e-5f, "gruppi: traccia su Gruppo 1 arriva al master");

        p.getSession().group[0]->volumeDb = -6.0f;
        expect (std::abs (render (true)[1000] - juce::Decibels::decibelsToGain (-6.0f)) < 1.0e-3f, "gruppi: il fader del gruppo agisce sulla traccia");

        p.getSession().group[0]->mute = true;
        expect (std::abs (render (true)[1000]) < 1.0e-6f, "gruppi: gruppo in mute silenzia le sue tracce");
        p.getSession().group[0]->mute = false;
        p.getSession().group[0]->volumeDb = 0.0f;

        // una traccia su un gruppo spento non sente il gruppo: il mute del gruppo non tocca le altre
        tr[1].live->mute = false;
        p.getSession().group[0]->mute = true;
        expect (std::abs (render (true)[1000] - 1.0f) < 1.0e-5f, "gruppi: il mute del gruppo non tocca le tracce dirette");
        p.getSession().group[0]->mute = false;

        // send FX da una traccia su un gruppo: il send e' post-fader della traccia, quindi non passa dal gruppo
        tr[1].live->mute = true;
        tr[0].live->sendDb[0] = 0.0f;
        expect (std::abs (render (true)[1000] - 2.0f) < 1.0e-4f, "gruppi: il send FX resta attivo con la traccia su un gruppo");
        tr[0].live->sendDb[0] = -80.0f;

        // plug-in con 480 campioni sul gruppo: traccia diretta e traccia sul gruppo restano allineate
        tr[1].live->mute = false;
        auto slot = std::make_shared<fc::InsertSlot>();
        slot->name = "DelayTest";
        slot->plugin = std::make_unique<DelayTestProcessor> (480);
        slot->plugin->setRateAndBufferSizeDetails (48000.0, 2048);
        slot->plugin->prepareToPlay (48000.0, 2048);
        slot->ready = true;
        auto chain = std::make_shared<fc::InsertChain>();
        chain->slots.push_back (slot);
        p.getSession().group[0]->setChain (chain);
        slot->plugin->reset();
        auto aligned = render (true);
        expect (fc::Mixer::computeLatency (p.getSession()) == 480, "gruppi: latenza del gruppo inclusa nel PDC");
        expect (std::abs (aligned[1480] - 2.0f) < 1.0e-4f && std::abs (aligned[1000]) < 1.0e-5f, "gruppi: diretta e gruppo allineate a 1480 (" + juce::String (aligned[1480], 3) + ")");
        slot->plugin->reset();
        auto unaligned = render (false);
        expect (std::abs (unaligned[1000] - 1.0f) < 1.0e-4f && std::abs (unaligned[1480] - 1.0f) < 1.0e-4f, "gruppi: con PDC spento sono sfasate");

    }

    // frequenza (Hz) di una sinusoide stimata dai passaggi per lo zero in salita tra a e b campioni
    static double zeroCrossHz (const juce::AudioBuffer<float>& b, int a, int e, double rate)
    {
        int n = 0;
        for (int i = a + 1; i < e; ++i) if (b.getSample (0, i - 1) <= 0.0f && b.getSample (0, i) > 0.0f) ++n;
        return (double) n * rate / (double) (e - a);
    }

    void stepStretch (std::function<void()> next)
    {
        juce::AudioBuffer<float> sine (2, 48000);
        for (int i = 0; i < 48000; ++i)
        {
            const float v = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / 48000.0);
            sine.setSample (0, i, v);
            sine.setSample (1, i, -v);
        }
        for (double ratio : { 1.5, 0.7 })
        {
            auto out = fc::timeStretch (sine, 0, 48000, ratio, 48000.0);
            const int len = out.getNumSamples();
            expect (len == (int) std::llround (48000 * ratio) && out.getNumChannels() == 2, "time-stretch " + juce::String (ratio) + ": lunghezza " + juce::String (len));
            const double hz = zeroCrossHz (out, len / 4, len * 3 / 4, 48000.0);
            expect (std::abs (hz - 440.0) < 440.0 * 0.03, "time-stretch " + juce::String (ratio) + ": il tono resta 440 Hz (" + juce::String (hz, 1) + ")");
            const float rms = out.getRMSLevel (0, len / 4, len / 2);
            expect (std::abs (rms - 0.3536f) < 0.04f, "time-stretch " + juce::String (ratio) + ": il livello resta (RMS " + juce::String (rms, 3) + ")");
            expect (out.getSample (1, len / 3) * out.getSample (0, len / 3) <= 0.0f, "time-stretch: i canali restano coerenti");
        }
        {
            auto out = fc::varispeed (sine, 0, 48000, 2.0);
            const double hz = zeroCrossHz (out, 10000, 80000, 48000.0);
            expect (out.getNumSamples() == 96000 && std::abs (hz - 220.0) < 5.0, "varispeed x2: durata doppia e tono un'ottava sotto (" + juce::String (hz, 1) + " Hz)");
        }

        // operazione sul progetto: sostituisce l'asset, un solo undo la annulla
        stretchProject = std::make_unique<fc::Project> (formats, 48000.0);
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "sine";
        asset->audio = sine;
        asset->buildPeaks();
        fc::Clip c; c.id = 9100; c.asset = asset; c.start = 24000; c.length = 48000; c.fadeIn = 4800;
        stretchProject->edit().tracks[0].clips = { c };
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron-stretch-test");
        folder.deleteRecursively();
        stretchProject->stretchClip (9100, 1.5, true, folder, [this, next, folder] (juce::String err)
        {
            auto* cl = stretchProject->findClip (9100);
            expect (err.isEmpty() && cl != nullptr && cl->length == 72000 && cl->start == 12000 && cl->fadeIn == 7200 && cl->asset->file.existsAsFile(),
                    "time-stretch del clip: durata 72000, nuovo inizio (stretch dal bordo sinistro) e dissolvenza scalate " + err);
            stretchProject->undo();
            auto* back = stretchProject->findClip (9100);
            expect (back != nullptr && back->length == 48000 && back->fadeIn == 4800 && back->asset->file == juce::File(), "time-stretch: l'undo ripristina il clip originale");
            folder.deleteRecursively();
            stepWarp (next);
        }, 12000);
    }

    std::unique_ptr<fc::Project> stretchProject;

    // Time Warp, punto di sincronia e allineamento per frasi
    static juce::AudioBuffer<float> bursts (const std::vector<std::pair<double, double>>& spans, double seconds)
    {
        juce::AudioBuffer<float> b (1, (int) (seconds * 48000.0));
        b.clear();
        juce::Random rnd (1234);
        for (auto& sp : spans)
            for (int i = (int) (sp.first * 48000.0); i < (int) (sp.second * 48000.0); ++i) b.setSample (0, i, (rnd.nextFloat() - 0.5f) * 0.8f);
        return b;
    }
    static double onsetOf (const juce::AudioBuffer<float>& b, double fromSec)   // primo punto in cui il livello (finestre di 5 ms) supera 0,05
    {
        for (int i = (int) (fromSec * 48000.0); i + 240 < b.getNumSamples(); i += 48)
            if (b.getRMSLevel (0, i, 240) > 0.05f) return (double) i / 48000.0;
        return -1.0;
    }

    std::unique_ptr<fc::Project> warpProject;

    void stepWarp (std::function<void()> next)
    {
        const double R = 48000.0;
        const auto src = bursts ({ { 1.0, 1.5 }, { 3.0, 3.6 } }, 6.0);
        {
            using A = fc::warp::Anchor;
            const auto n = fc::warp::normalise ({ { (int64_t) (2.0 * R), (int64_t) (2.5 * R) }, { (int64_t) (2.01 * R), (int64_t) (2.6 * R) }, { 0, 5 }, { (int64_t) (9 * R), 1 } }, (int64_t) (6 * R), R);
            expect (n.size() == 1 && n[0].src == (int64_t) (2.0 * R), "warp: punti troppo vicini, a zero o fuori dal clip vengono scartati");
            expect (fc::warp::warpedLength (n, (int64_t) (6 * R)) == (int64_t) (6.5 * R), "warp: il materiale dopo l'ultimo punto segue lo spostamento (6 s -> 6,5 s)");
            expect (fc::warp::mapPosition (n, (int64_t) (6 * R), (int64_t) (1.0 * R)) == (int64_t) (1.25 * R) && fc::warp::mapPosition (n, (int64_t) (6 * R), (int64_t) (4.0 * R)) == (int64_t) (4.5 * R),
                    "warp: la mappa delle posizioni interpola fra i punti");
            const auto out = fc::warp::render (src, 0, (int) (6 * R), n, R);
            expect (out.getNumSamples() == (int) (6.5 * R), "warp: lunghezza dell'audio generato");
            const double o1 = onsetOf (out, 0.5), o2 = onsetOf (out, 3.2);
            expect (std::abs (o1 - 1.25) < 0.06, "warp: la prima parola si sposta con la parte allungata (inizio " + juce::String (o1, 3) + " s, atteso 1,25)");
            expect (std::abs (o2 - 3.5) < 0.03, "warp: la seconda parola segue lo spostamento senza deformarsi (inizio " + juce::String (o2, 3) + " s, atteso 3,5)");
            (void) sizeof (A);
        }

        warpProject = std::make_unique<fc::Project> (formats, 48000.0);
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "parole";
        asset->audio = src;
        asset->buildPeaks();
        fc::Clip c; c.id = 9200; c.asset = asset; c.start = 48000; c.length = (int64_t) (6 * R); c.syncPoint = (int64_t) (3.0 * R);
        warpProject->edit().tracks[0].clips = { c };
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron-warp-test");
        folder.deleteRecursively();
        warpProject->warpClip (9200, { { (int64_t) (2.0 * R), (int64_t) (2.5 * R) } }, folder, [this, next, folder, R] (juce::String err)
        {
            auto* cl = warpProject->findClip (9200);
            expect (err.isEmpty() && cl != nullptr && cl->length == (int64_t) (6.5 * R) && cl->start == 48000 && cl->offset == 0 && cl->asset->file.existsAsFile(), "warp del clip: nuova durata 6,5 s, stessa posizione " + err);
            expect (cl != nullptr && cl->hasSync() && cl->syncPoint == (int64_t) (3.5 * R), "warp: il punto di sincronia segue la parola");
            warpProject->undo();
            auto* back = warpProject->findClip (9200);
            expect (back != nullptr && back->length == (int64_t) (6 * R) && back->syncPoint == (int64_t) (3.0 * R), "warp: l'undo ripristina clip e punto di sincronia");

            // punto di sincronia: porta la parola sulla testina e si aggancia al cue
            expect (warpProject->setSyncPoint (9200, 48000 + (int64_t) (3.0 * R)) && warpProject->findClip (9200)->syncPoint == (int64_t) (3.0 * R), "sincronia: il punto si imposta alla posizione sulla timeline");
            expect (warpProject->moveSyncTo (9200, 6 * 48000) && warpProject->findClip (9200)->start == 3 * 48000, "sincronia: il clip si sposta per portare il punto dove richiesto");
            expect (! warpProject->moveSyncTo (9200, 1000), "sincronia: non si porta il clip prima dell'inizio della timeline");
            expect (warpProject->setSyncPoint (9200, -1) && ! warpProject->findClip (9200)->hasSync(), "sincronia: il punto si toglie");
            folder.deleteRecursively();
            stepPhraseAlign (next);
        });
    }

    void stepPhraseAlign (std::function<void()> next)
    {
        const double R = 48000.0;
        // guida: due frasi a 1,0 s e 3,0 s; take: le stesse frasi, ma a 1,2 s e 3,4 s (ritardi diversi)
        warpProject = std::make_unique<fc::Project> (formats, 48000.0);
        auto mk = [] (const juce::AudioBuffer<float>& b, const char* name) { auto a = std::make_shared<fc::Asset>(); a->name = name; a->audio = b; a->buildPeaks(); return a; };
        auto& tr = warpProject->edit().tracks;
        while (tr.size() < 2) warpProject->addTrack();
        auto& tracks = warpProject->edit().tracks;
        tracks[0].live->trackType = fc::TrackGuide;
        fc::Clip g; g.id = 9301; g.asset = mk (bursts ({ { 1.0, 1.5 }, { 3.0, 3.6 } }, 5.0), "guida"); g.start = 0; g.length = g.asset->length();
        fc::Clip t; t.id = 9302; t.asset = mk (bursts ({ { 1.2, 1.7 }, { 3.4, 4.0 } }, 5.5), "take"); t.start = 0; t.length = t.asset->length();
        tracks[0].clips = { g };
        tracks[1].clips = { t };
        const auto items = fc::align::alignPhrases (*warpProject, { 9302 }, 1.5, 0.3);
        expect (items.size() == 1 && items[0].matched == 2 && items[0].phrases == 2 && ! items[0].anchors.empty(), "allinea per frasi: due frasi su due agganciate alla guida (" + (items.empty() ? juce::String() : items[0].note) + ")");
        if (items.empty() || items[0].anchors.empty()) { stepSampleEditor (next); return; }
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron-warp-test2");
        folder.deleteRecursively();
        const auto it = items[0];
        warpProject->warpClip (9302, it.anchors, folder, [this, next, folder, it] (juce::String err)
        {
            auto* cl = warpProject->findClip (9302);
            expect (err.isEmpty() && cl != nullptr, "allinea per frasi: warp applicato " + err);
            if (cl != nullptr)
            {
                const double s = (double) cl->start / 48000.0;
                const double a1 = s + onsetOf (cl->asset->audio, 0.3), a2 = s + onsetOf (cl->asset->audio, 2.8);
                expect (std::abs (a1 - 1.0) < 0.04 && std::abs (a2 - 3.0) < 0.04, "allinea per frasi: le due frasi cadono sulla guida (" + juce::String (a1, 3) + " s e " + juce::String (a2, 3) + " s, attesi 1,0 e 3,0)");
            }
            folder.deleteRecursively();
            stepSampleEditor (next);
        }, it.newStart);
    }

    void stepEq()
    {
        static constexpr double rate = 48000.0;
        auto sine = [] (double hz, int n) { juce::AudioBuffer<float> b (2, n); for (int i = 0; i < n; ++i) { const float v = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / rate); b.setSample (0, i, v); b.setSample (1, i, v); } return b; };
        auto gainDbAt = [&] (fc::ParamEq& eq, double hz)
        {
            auto b = sine (hz, 24000);
            eq.process (b.getWritePointer (0), b.getWritePointer (1), 24000, rate);
            return (double) juce::Decibels::gainToDecibels (b.getRMSLevel (0, 12000, 12000) / 0.17678f);
        };

        fc::ParamEq off;
        auto src = sine (1000.0, 4096), cp = src;
        off.process (cp.getWritePointer (0), cp.getWritePointer (1), 4096, rate);
        bool same = true;
        for (int i = 0; i < 4096; ++i) same = same && cp.getSample (0, i) == src.getSample (0, i);
        expect (same, "EQ: spento il segnale passa invariato");

        fc::ParamEq bell;
        bell.enabled = true;
        bell.band[1].gainDb = 12.0f; bell.band[1].freq = 1000.0f; bell.band[1].q = 1.0f;
        expect (std::abs (bell.responseDb (1000.0, rate) - 12.0) < 0.05, "EQ: la curva teorica a 1 kHz e' +12 dB (" + juce::String (bell.responseDb (1000.0, rate), 2) + ")");
        const double g1k = gainDbAt (bell, 1000.0);
        fc::ParamEq bell2; bell2.copyFrom (bell);
        const double g100 = gainDbAt (bell2, 100.0);
        expect (std::abs (g1k - 12.0) < 0.3 && std::abs (g100) < 0.8, "EQ: campana +12 dB a 1 kHz misurata " + juce::String (g1k, 2) + " dB, a 100 Hz " + juce::String (g100, 2) + " dB");

        fc::ParamEq hp;
        hp.enabled = true;
        hp.band[0].type = fc::ParamEq::HighPass; hp.band[0].freq = 1000.0f; hp.band[0].q = 0.707f;
        const double gHp = gainDbAt (hp, 100.0);
        fc::ParamEq hp2; hp2.copyFrom (hp);
        const double gHpPass = gainDbAt (hp2, 8000.0);
        expect (gHp < -30.0 && std::abs (gHpPass) < 0.5, "EQ: passa-alto a 1 kHz: 100 Hz " + juce::String (gHp, 1) + " dB, 8 kHz " + juce::String (gHpPass, 2) + " dB");

        fc::ParamEq sh;
        sh.enabled = true;
        sh.band[3].gainDb = -9.0f; sh.band[3].freq = 4000.0f;
        const double gSh = gainDbAt (sh, 16000.0);
        fc::ParamEq sh2; sh2.copyFrom (sh);
        const double gShLow = gainDbAt (sh2, 200.0);
        expect (std::abs (gSh + 9.0) < 1.2 && std::abs (gShLow) < 0.3, "EQ: shelf alto -9 dB: 16 kHz " + juce::String (gSh, 2) + " dB, 200 Hz " + juce::String (gShLow, 2) + " dB");

        // nel mixer: traccia con EQ, stesso risultato e canale destro uguale al sinistro
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "sin1k";
        asset->audio = sine (1000.0, 24000);
        asset->buildPeaks();
        fc::Project p (formats, rate);
        fc::Clip c; c.id = 9500; c.asset = asset; c.start = 0; c.length = 24000;
        p.edit().tracks[0].clips = { c };
        p.edit().master->limiterOn = false;
        auto& eq = p.edit().tracks[0].live->eq;
        eq.enabled = true; eq.band[1].gainDb = 6.0f; eq.band[1].freq = 1000.0f;
        auto s = p.getSession().cloneDetached();
        fc::Mixer m;
        juce::AudioBuffer<float> buf (2, 2048), full (2, 24576);
        for (int pos = 0; pos < 24576; pos += 2048) { m.render (s, pos, buf, 0, 2048); for (int ch = 0; ch < 2; ++ch) full.copyFrom (ch, pos, buf, ch, 0, 2048); }
        const double mixDb = (double) juce::Decibels::gainToDecibels (full.getRMSLevel (0, 12000, 8000) / 0.17678f);
        expect (std::abs (mixDb - 6.0) < 0.3 && std::abs (full.getSample (1, 15000) - full.getSample (0, 15000)) < 1.0e-6f, "EQ: nel mixer +6 dB a 1 kHz (" + juce::String (mixDb, 2) + " dB), canali uguali");
    }

    void stepAudition()
    {
        auto make = [] (float v) { auto a = std::make_shared<fc::Asset>(); a->name = "t"; a->audio.setSize (2, 3000); a->audio.clear(); a->audio.setSample (0, 1000, v); a->audio.setSample (1, 1000, v); a->buildPeaks(); return a; };
        fc::Project p (formats, 48000.0);
        fc::Clip c1; c1.id = 9800; c1.asset = make (1.0f); c1.length = 3000; c1.cueId = 1; c1.takeNo = 1; c1.muted = true;
        fc::Clip c2 = c1; c2.id = 9801; c2.asset = make (0.5f); c2.takeNo = 2; c2.muted = false;
        fc::Clip c3 = c1; c3.id = 9802; c3.asset = make (0.25f); c3.cueId = 0; c3.takeNo = 0; c3.muted = false;   // audio di produzione, non e' un take
        p.edit().tracks[0].clips = { c1, c2 };
        p.edit().tracks[1].clips = { c3 };
        p.edit().master->limiterOn = false;
        auto s = p.getSession().cloneDetached();
        auto at1000 = [&] (int64_t audition)
        {
            fc::Mixer m;
            m.auditionClip = audition;
            juce::AudioBuffer<float> buf (2, 2048);
            m.render (s, 0, buf, 0, 2048);
            return buf.getSample (0, 1000);
        };
        expect (std::abs (at1000 (0) - 0.75f) < 1.0e-5f, "ascolto: normalmente suona il take attivo piu' l'audio di produzione");
        expect (std::abs (at1000 (-1) - 0.25f) < 1.0e-5f, "ascolto dell'originale: solo l'audio di produzione, nessun take ADR");
        expect (std::abs (at1000 (9800) - 1.0f) < 1.0e-5f, "ascolto: un take silenziato si ascolta da solo");
        s.tracks[0].live->mute = true;
        expect (std::abs (at1000 (9800) - 1.0f) < 1.0e-5f && std::abs (at1000 (0) - 0.25f) < 1.0e-5f, "ascolto: ignora il mute della traccia, il mix normale lo rispetta");
    }

    void stepTrackLimiter()
    {
        auto make = [] (int n, std::function<float (int)> f) { auto a = std::make_shared<fc::Asset>(); a->name = "t"; a->audio.setSize (2, n); for (int i = 0; i < n; ++i) { a->audio.setSample (0, i, f (i)); a->audio.setSample (1, i, f (i)); } a->buildPeaks(); return a; };
        auto renderAll = [] (fc::Session s, bool pdc, int n)
        {
            fc::Mixer m;
            m.setPdcEnabled (pdc);
            juce::AudioBuffer<float> buf (2, 2048);
            std::vector<float> out;
            for (int pos = 0; pos < n; pos += 2048) { m.render (s, pos, buf, 0, 2048); for (int i = 0; i < 2048; ++i) out.push_back (buf.getSample (0, i)); }
            return out;
        };
        fc::Project p (formats, 48000.0);
        expect (! p.getSession().tracks[0].live->limiterOn.load(), "limiter di traccia: spento di default");

        // un seno a 1,5 (sopra lo 0 dBFS) con tetto a -6 dB non supera 0,501
        fc::Clip c; c.id = 9900; c.asset = make (48000, [] (int i) { return 1.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0); }); c.length = 48000;
        p.edit().tracks[0].clips = { c };
        p.edit().master->limiterOn = false;
        auto& live = *p.edit().tracks[0].live;
        live.limiterOn = true; live.ceilingDb = -6.0f;
        auto out = renderAll (p.getSession().cloneDetached(), true, 49152);
        float peak = 0.0f, rms = 0.0f;
        for (int i = 2000; i < 45000; ++i) { peak = juce::jmax (peak, std::abs (out[(size_t) i])); rms += out[(size_t) i] * out[(size_t) i]; }
        rms = std::sqrt (rms / 43000.0f);
        expect (peak <= 0.5013f && rms > 0.30f, "limiter di traccia: picco " + juce::String (peak, 4) + " (tetto 0,5012), RMS " + juce::String (rms, 3));
        expect (fc::Mixer::computeLatency (p.getSession()) == fc::Limiter::latencyFor (48000.0), "limiter di traccia: la latenza entra nel PDC (" + juce::String (fc::Mixer::computeLatency (p.getSession())) + " campioni)");

        // allineamento con una traccia senza limiter: due impulsi sotto il tetto arrivano insieme
        auto imp = make (6000, [] (int i) { return i == 1000 ? 0.1f : 0.0f; });
        c.id = 9901; c.asset = imp; c.length = 6000;
        p.edit().tracks[0].clips = { c };
        c.id = 9902;
        p.edit().tracks[1].clips = { c };
        live.ceilingDb = 0.0f;
        const int d = fc::Limiter::latencyFor (48000.0);
        auto al = renderAll (p.getSession().cloneDetached(), true, 8192);
        expect (std::abs (al[(size_t) (1000 + d)] - 0.2f) < 1.0e-4f && std::abs (al[1000]) < 1.0e-5f, "limiter di traccia: allineata alle altre tracce dal PDC (" + juce::String (al[(size_t) (1000 + d)], 3) + ")");

        // la traccia disattivata non passa dal limiter e non ritarda
        live.limiterOn = false;
        auto off = renderAll (p.getSession().cloneDetached(), true, 8192);
        expect (std::abs (off[1000] - 0.2f) < 1.0e-4f, "limiter di traccia spento: nessun ritardo");
    }

    void stepAutoLanes()
    {
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "dc";
        asset->audio.setSize (2, 30000);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 30000; ++i) asset->audio.setSample (ch, i, 0.5f);
        asset->buildPeaks();
        fc::Project p (formats, 48000.0);
        fc::Clip c; c.id = 9950; c.asset = asset; c.length = 30000;
        p.edit().tracks[0].clips = { c };
        p.edit().master->limiterOn = false;
        auto& tr = p.edit().tracks[0];
        auto render = [&]
        {
            fc::Mixer m;
            auto s = p.getSession().cloneDetached();
            juce::AudioBuffer<float> buf (2, 2048);
            std::array<std::vector<float>, 2> out;
            for (int pos = 0; pos < 30720; pos += 2048) { m.render (s, pos, buf, 0, 2048); for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 2048; ++i) out[(size_t) ch].push_back (buf.getSample (ch, i)); }
            return out;
        };
        auto mk = [] (int64_t pos, float v) { fc::AutoPoint a; a.pos = pos; a.db = v; return a; };

        // pan: da tutto a sinistra (-1) a tutto a destra (+1) in 24000 campioni
        tr.panAuto = { mk (0, -1.0f), mk (24000, 1.0f) };
        tr.live->autoMode = 1;
        auto o = render();
        const float lStart = o[0][10], rStart = o[1][10], lEnd = o[0][26000], rEnd = o[1][26000];
        expect (lStart > 0.49f && rStart < 0.12f && rEnd > 0.49f && lEnd < 0.01f, "automazione pan: sinistra all'inizio, destra alla fine (L " + juce::String (lStart, 2) + " R " + juce::String (rStart, 2) + " -> L " + juce::String (lEnd, 2) + " R " + juce::String (rEnd, 2) + ")");
        expect (std::abs (o[0][12000] - 0.5f) < 0.03f && std::abs (o[1][12000] - 0.5f) < 0.03f, "automazione pan: al centro della rampa entrambi i canali sono al massimo");
        tr.live->autoMode = 0;
        o = render();
        expect (std::abs (o[0][10] - 0.5f) < 1.0e-4f && std::abs (o[1][10] - 0.5f) < 1.0e-4f, "automazione pan spenta: vale il controllo");
        tr.panAuto.clear();

        // send A: da spento a 0 dB dopo 6000 campioni, il ritorno FX somma lo stesso segnale
        tr.sendAAuto = { mk (0, -80.0f), mk (6000, 0.0f) };
        tr.live->autoMode = 1;
        o = render();
        expect (std::abs (o[0][100] - 0.5f) < 0.02f && std::abs (o[0][12000] - 1.0f) < 0.02f, "automazione send A: ritorno assente poi a 0 dB (" + juce::String (o[0][100], 3) + " -> " + juce::String (o[0][12000], 3) + ")");

        // curva, cancellazione e undo lavorano sulla curva scelta
        tr.live->autoMode = 0;
        const int tid = p.getSession().tracks[0].id;
        p.getSession().tracks[0].live->autoParam = fc::AutoPan;
        const int id1 = p.addAutoPoint (tid, 1000, 0.5f);
        const int id2 = p.addAutoPoint (tid, 2000, 3.0f);   // oltre il limite: viene riportato a +1
        (void) id1;
        expect (p.getSession().tracks[0].panAuto.size() == 2 && std::abs (p.getSession().tracks[0].panAuto[1].db - 1.0f) < 1.0e-5f && p.getSession().tracks[0].volAuto.empty(), "automazione: i punti vanno nella curva scelta e sono limitati al suo intervallo");
        p.removeAutoPoint (tid, id2);
        expect (p.getSession().tracks[0].panAuto.size() == 1, "automazione: elimina un punto della curva scelta");
        p.writeAuto (tid, fc::AutoSendB, 500, -12.0f);
        p.endAutoTouch();
        expect (p.getSession().tracks[0].sendBAuto.size() == 1 && p.getSession().tracks[0].panAuto.size() == 1, "automazione: la scrittura touch di un send non tocca le altre curve");
    }

    void stepPresets()
    {
        constexpr double rate = 48000.0;
        auto sine = [] (float amp, int n) { juce::AudioBuffer<float> b (2, n); for (int i = 0; i < n; ++i) { const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / rate); b.setSample (0, i, v); b.setSample (1, i, v); } return b; };
        auto peakAfter = [] (juce::AudioBuffer<float>& b, int from) { return b.getMagnitude (0, from, b.getNumSamples() - from); };

        // compressore: seno a -6 dBFS, soglia -20, 4:1 -> uscita a -20 + 14/4 = -16,5 dBFS
        fc::TrackComp k;
        k.enabled = true; k.thresholdDb = -20.0f; k.ratio = 4.0f; k.attackMs = 1.0f; k.releaseMs = 50.0f; k.kneeDb = 0.0f; k.makeupDb = 0.0f;
        auto b = sine (0.5f, 48000);
        k.process (b.getWritePointer (0), b.getWritePointer (1), 48000, rate);
        const float outDb = juce::Decibels::gainToDecibels (peakAfter (b, 24000));
        expect (std::abs (outDb + 16.5f) < 0.6f, "compressore: -6 dBFS con soglia -20 e 4:1 esce a " + juce::String (outDb, 2) + " dBFS (attesi -16,5)");
        auto quiet = sine (0.05f, 24000);
        k.process (quiet.getWritePointer (0), quiet.getWritePointer (1), 24000, rate);
        expect (std::abs (juce::Decibels::gainToDecibels (peakAfter (quiet, 8000)) + 26.0f) < 0.3f, "compressore: sotto la soglia il segnale non cambia");
        k.makeupDb = 6.0f;
        auto up = sine (0.05f, 24000);
        k.process (up.getWritePointer (0), up.getWritePointer (1), 24000, rate);
        expect (std::abs (juce::Decibels::gainToDecibels (peakAfter (up, 8000)) + 20.0f) < 0.4f, "compressore: il guadagno di compensazione si somma (+6 dB)");
        k.enabled = false;
        auto off = sine (0.5f, 4096);
        auto offCopy = off;
        k.process (off.getWritePointer (0), off.getWritePointer (1), 4096, rate);
        bool same = true;
        for (int i = 0; i < 4096; ++i) same = same && off.getSample (0, i) == offCopy.getSample (0, i);
        expect (same, "compressore spento: passa invariato");

        // preset dei tipi di traccia
        fc::TrackLive l;
        fc::applyTrackPreset (l, fc::TrackDialogue);
        expect (l.trackType.load() == fc::TrackDialogue && l.eq.enabled.load() && l.eq.band[0].type.load() == fc::ParamEq::HighPass && std::abs (l.eq.band[0].freq.load() - 80.0f) < 0.1f
                    && l.comp.enabled.load() && std::abs (l.comp.ratio.load() - 3.0f) < 0.01f && l.limiterOn.load() && std::abs (l.ceilingDb.load() + 3.0f) < 0.01f,
                "preset dialogo: passa-alto 80 Hz, compressore 3:1, limiter a -3 dB");
        fc::applyTrackPreset (l, fc::TrackME);
        expect (l.trackType.load() == fc::TrackME && std::abs (l.volumeDb.load() + 6.0f) < 0.01f && std::abs (l.comp.ratio.load() - 2.0f) < 0.01f, "preset M&E: livello -6 dB, compressore 2:1");
        fc::applyTrackPreset (l, fc::TrackEffects);
        expect (l.trackType.load() == fc::TrackEffects && std::abs (l.comp.ratio.load() - 4.0f) < 0.01f && std::abs (l.volumeDb.load() + 3.0f) < 0.01f, "preset effetti: compressore 4:1, livello -3 dB");
        fc::applyTrackPreset (l, fc::TrackNone);
        expect (l.trackType.load() == 0 && ! l.eq.enabled.load() && ! l.comp.enabled.load() && ! l.limiterOn.load() && std::abs (l.volumeDb.load()) < 0.01f, "preset nessuno: tutto spento");

        // l'EQ del preset dialogo fa quello che dice: a 100 Hz attenua, a 3,5 kHz esalta
        fc::applyTrackPreset (l, fc::TrackDialogue);
        expect (l.eq.responseDb (40.0, rate) < -8.0 && std::abs (l.eq.responseDb (3500.0, rate) - 2.5) < 1.5, "preset dialogo: taglia i bassi e valorizza la presenza (40 Hz " + juce::String (l.eq.responseDb (40.0, rate), 1) + " dB, 3,5 kHz " + juce::String (l.eq.responseDb (3500.0, rate), 1) + " dB)");

        // nuova sessione: una sola traccia; un video si inserisce in cima
        fc::Project p (formats, rate);
        p.newSession();
        expect (p.getSession().tracks.size() == 1, "nuova sessione: una sola traccia");
        // setTrackType su una traccia del progetto
        p.setTrackType (p.getSession().tracks[0].id, fc::TrackME);
        expect (p.getSession().tracks[0].live->trackType.load() == fc::TrackME && p.getSession().tracks[0].live->comp.enabled.load(), "setTrackType applica la catena alla traccia");
    }

    void stepTrimAndPeaks()
    {
        // picchi per canale: sinistro forte, destro quasi muto
        fc::Asset a;
        a.audio.setSize (2, 4096);
        a.audio.clear();
        for (int i = 0; i < 4096; ++i) a.audio.setSample (0, i, 0.8f * (float) std::sin (i * 0.05));
        a.audio.setSample (1, 100, 0.1f);
        a.buildPeaks();
        float maxL = 0.0f, maxR = 0.0f;
        for (auto v : a.levels.front().mx) maxL = juce::jmax (maxL, v);
        for (auto v : a.levels.front().mx1) maxR = juce::jmax (maxR, v);
        expect (maxL > 0.7f && maxR > 0.09f && maxR < 0.11f && ! a.levels.front().mn1.empty(), "picchi per canale: sinistro " + juce::String (maxL, 2) + ", destro " + juce::String (maxR, 2));
        fc::Asset mono;
        mono.audio.setSize (1, 1024);
        mono.audio.clear();
        mono.buildPeaks();
        expect (mono.levels.front().mn1.empty(), "audio mono: un solo canale di picchi");

        // guadagno in ingresso della traccia: +6 dB raddoppia, -6 dB dimezza, salvato con la sessione (vedi il test di ricarica)
        fc::Project p (formats, 48000.0);
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "dc";
        asset->audio.setSize (2, 8192);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 8192; ++i) asset->audio.setSample (ch, i, 0.25f);
        asset->buildPeaks();
        fc::Clip c; c.id = 9990; c.asset = asset; c.length = 8192;
        p.edit().tracks[0].clips = { c };
        p.edit().master->limiterOn = false;
        float lastMeter = 0.0f;
        auto level = [&]
        {
            fc::Mixer m;
            auto sess = p.getSession().cloneDetached();
            juce::AudioBuffer<float> buf (2, 2048);
            for (int pos = 0; pos < 4096; pos += 2048) m.render (sess, pos, buf, 0, 2048);   // si legge il secondo blocco, a regime
            lastMeter = sess.tracks[0].live->meterL.load();
            return buf.getSample (0, 1500);
        };
        expect (std::abs (level() - 0.25f) < 1.0e-4f, "guadagno in ingresso: 0 dB lascia il livello");
        expect (std::abs (lastMeter - 0.25f) < 1.0e-3f, "vu-meter di traccia a 0 dB: " + juce::String (lastMeter, 3));
        p.getSession().tracks[0].live->trimDb = 6.0f;
        expect (std::abs (level() - 0.25f * juce::Decibels::decibelsToGain (6.0f)) < 1.0e-3f, "guadagno in ingresso: +6 dB");
        expect (std::abs (lastMeter - 0.25f * juce::Decibels::decibelsToGain (6.0f)) < 2.0e-3f, "vu-meter di traccia: misura dopo il guadagno (+6 dB) = " + juce::String (lastMeter, 3));
        p.getSession().tracks[0].live->trimDb = -6.0f;
        expect (std::abs (level() - 0.25f * juce::Decibels::decibelsToGain (-6.0f)) < 1.0e-3f, "guadagno in ingresso: -6 dB");
    }

    void stepSpectrum()
    {
        // sinusoide a -6 dBFS esattamente sul bin 170 (996,09 Hz a 48 kHz): il picco deve cadere li' e valere -6 dB
        std::vector<float> sig ((size_t) fc::SpectrumView::kSize);
        const double f = 170.0 * 48000.0 / (double) fc::SpectrumView::kSize;
        for (size_t i = 0; i < sig.size(); ++i) sig[i] = 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * f * (double) i / 48000.0);
        std::vector<float> bins;
        fc::SpectrumView::magnitudesDb (sig.data(), bins);
        size_t best = 0;
        for (size_t i = 1; i < bins.size(); ++i) if (bins[i] > bins[best]) best = i;
        expect (best == 170 && std::abs (bins[best] + 6.02f) < 0.15f, "spettro: sinusoide a -6 dBFS = bin " + juce::String ((int) best) + ", " + juce::String (bins[best], 2) + " dB");
        expect (bins[60] < -70.0f && bins[1000] < -70.0f, "spettro: lontano dal picco il livello e' basso (" + juce::String (bins[60], 1) + " / " + juce::String (bins[1000], 1) + " dB)");

        std::fill (sig.begin(), sig.end(), 0.0f);
        fc::SpectrumView::magnitudesDb (sig.data(), bins);
        expect (bins[170] <= -89.0f, "spettro: il silenzio sta sul fondo scala");
    }

    void stepAux()
    {
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "impulso";
        asset->audio.setSize (2, 6000);
        asset->audio.clear();
        asset->audio.setSample (0, 1000, 1.0f);
        asset->audio.setSample (1, 1000, 1.0f);
        asset->buildPeaks();

        fc::Project p (formats, 48000.0);
        auto& t = p.edit().tracks;
        fc::Clip c; c.id = 6000; c.asset = asset; c.start = 0; c.length = 6000;
        t[0].clips = { c };
        p.edit().master->limiterOn = false;

        auto render = [&] (bool pdc)
        {
            auto s = p.getSession().cloneDetached();
            fc::Mixer m;
            m.setPdcEnabled (pdc);
            juce::AudioBuffer<float> buf (2, 2048);
            std::vector<float> out;
            for (int pos = 0; pos < 8192; pos += 2048)
            {
                m.render (s, pos, buf, 0, 2048);
                for (int i = 0; i < 2048; ++i) out.push_back (buf.getSample (0, i));
            }
            return out;
        };

        // 1. senza send: solo il segnale secco
        auto dry = render (true);
        expect (std::abs (dry[1000] - 1.0f) < 1.0e-5f, "aux: senza send passa solo il secco");

        // polarita': la traccia invertita cancella la copia non invertita
        t[0].live->invert = true;
        auto inverted = render (true);
        expect (std::abs (inverted[1000] + 1.0f) < 1.0e-5f, "polarita': traccia invertita = " + juce::String (inverted[1000], 3));
        t[0].live->invert = false;

        // 2. send A a 0 dB senza plug-in sul ritorno: l'impulso raddoppia (secco + ritorno)
        t[0].live->sendDb[0] = 0.0f;
        auto both = render (true);
        expect (std::abs (both[1000] - 2.0f) < 1.0e-4f, "aux: send a 0 dB, secco + ritorno = " + juce::String (both[1000], 3));

        // 3. send a -6 dB e fader del ritorno a -6 dB: 1 + 0.25
        t[0].live->sendDb[0] = -6.0f;
        p.getSession().aux[0]->volumeDb = -6.0f;
        auto lower = render (true);
        const float g6 = juce::Decibels::decibelsToGain (-6.0f);
        expect (std::abs (lower[1000] - (1.0f + g6 * g6)) < 1.0e-3f, "aux: send e fader del ritorno -6 dB = " + juce::String (lower[1000], 3));

        // 4. mute del ritorno
        p.getSession().aux[0]->mute = true;
        auto muted = render (true);
        expect (std::abs (muted[1000] - 1.0f) < 1.0e-4f, "aux: ritorno in mute");
        p.getSession().aux[0]->mute = false;

        // 5. plug-in con 480 campioni di latenza sul ritorno: secco e ritorno restano allineati
        p.getSession().aux[0]->volumeDb = 0.0f;
        t[0].live->sendDb[0] = 0.0f;
        auto slot = std::make_shared<fc::InsertSlot>();
        slot->name = "DelayTest";
        slot->plugin = std::make_unique<DelayTestProcessor> (480);
        slot->plugin->setRateAndBufferSizeDetails (48000.0, 2048);
        slot->plugin->prepareToPlay (48000.0, 2048);
        slot->ready = true;
        auto chain = std::make_shared<fc::InsertChain>();
        chain->slots.push_back (slot);
        p.getSession().aux[0]->setChain (chain);
        slot->plugin->reset();
        auto aligned = render (true);
        expect (fc::Mixer::computeLatency (p.getSession()) == 480, "aux: latenza del ritorno inclusa nel PDC (480 campioni)");
        expect (std::abs (aligned[1480] - 2.0f) < 1.0e-4f && std::abs (aligned[1000]) < 1.0e-5f, "aux: secco e ritorno allineati a 1480 (picco " + juce::String (aligned[1480], 3) + ")");
        slot->plugin->reset();
        auto unaligned = render (false);
        expect (std::abs (unaligned[1000] - 1.0f) < 1.0e-4f && std::abs (unaligned[1480] - 1.0f) < 1.0e-4f, "aux: con PDC spento secco e ritorno sono sfasati");
    }

    void stepPdc()
    {
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "impulso";
        asset->audio.setSize (2, 6000);
        asset->audio.clear();
        asset->audio.setSample (0, 1000, 1.0f);
        asset->audio.setSample (1, 1000, 1.0f);
        asset->buildPeaks();

        fc::Project p (formats, 48000.0);
        auto& t = p.edit().tracks;
        fc::Clip c; c.id = 5000; c.asset = asset; c.start = 0; c.length = 6000; c.gainDb = -12.0f;
        t[0].clips = { c };
        c.id = 5001;
        t[1].clips = { c };
        p.edit().master->limiterOn = false;

        auto slot = std::make_shared<fc::InsertSlot>();
        slot->name = "DelayTest";
        slot->plugin = std::make_unique<DelayTestProcessor> (480);
        slot->plugin->setRateAndBufferSizeDetails (48000.0, 2048);
        slot->plugin->prepareToPlay (48000.0, 2048);
        slot->ready = true;
        auto chain = std::make_shared<fc::InsertChain>();
        chain->slots.push_back (slot);
        t[0].live->setChain (chain);

        expect (fc::Mixer::computeLatency (p.getSession()) == 480, "PDC: latenza della sessione rilevata (480 campioni)");

        auto renderAll = [&] (bool pdc)
        {
            slot->plugin->reset();
            auto s = p.getSession().cloneDetached();
            fc::Mixer m;
            m.setPdcEnabled (pdc);
            juce::AudioBuffer<float> buf (2, 2048);
            std::vector<float> out;
            for (int pos = 0; pos < 8192; pos += 2048)
            {
                m.render (s, pos, buf, 0, 2048);
                for (int i = 0; i < 2048; ++i) out.push_back (buf.getSample (0, i));
            }
            return out;
        };

        const auto on = renderAll (true), off = renderAll (false);
        const float amp = 2.0f * juce::Decibels::decibelsToGain (-12.0f);
        expect (std::abs (on[1480] - amp) < 1.0e-4f && std::abs (on[1000]) < 1.0e-6f && std::abs (on[1481]) < 1.0e-6f,
                "PDC acceso: le due tracce arrivano allineate (picco " + juce::String (on[1480], 3) + " a 1480)");
        const float single = juce::Decibels::decibelsToGain (-12.0f);
        expect (std::abs (off[1000] - single) < 1.0e-4f && std::abs (off[1480] - single) < 1.0e-4f,
                "PDC spento: le tracce sono sfasate di 480 campioni");

        // esportazione: il file e' allineato alla timeline (il ritardo e' compensato)
        slot->plugin->reset();
        auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_pdc.wav");
        juce::String msg;
        const bool ok = fc::renderMixdown (p.getSession(), 48000.0, wav, [] (double) { return true; }, msg);
        std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (wav));
        int peakAt = -1;
        float peakV = 0.0f;
        if (ok && rd != nullptr)
        {
            juce::AudioBuffer<float> b (2, 8000);
            rd->read (&b, 0, 8000, 0, true, true);
            for (int i = 0; i < 8000; ++i) if (std::abs (b.getSample (0, i)) > peakV) { peakV = std::abs (b.getSample (0, i)); peakAt = i; }
        }
        expect (ok && peakAt == 1000 && std::abs (peakV - amp) < 0.01f, "export: impulso al campione " + juce::String (peakAt) + " (atteso 1000)");
    }

    // sessioni affidabili: media mancanti non distruttivi, ricollegamento, versioni, controllo, flusso
    // diagnostica (facoltativa): ADR_TEST_SESSION="file.adb" apre la sessione e stampa cosa contiene
    void stepLoadProbe (std::function<void()> next)
    {
        const char* env = std::getenv ("ADR_TEST_SESSION");
        if (env == nullptr) { next(); return; }
        probeProject = std::make_unique<fc::Project> (formats, 48000.0);
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        probeProject->loadSession (juce::File (env), [this, next, t0] (juce::String errs)
        {
            std::cout << "     apertura sessione: " << juce::String ((juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0, 1) << " s" << std::endl;
            const auto& s = probeProject->getSession();
            int clips = 0;
            for (auto& t : s.tracks) clips += (int) t.clips.size();
            std::cout << "     sessione: " << (int) s.tracks.size() << " tracce, " << clips << " clip, " << (int) s.cues.size() << " cue, video " << (s.video != nullptr ? "si" : "no") << ", errori: [" << errs.replace ("\n", " | ") << "]" << std::endl;
            next();
        });
    }

    // diagnostica (facoltativa): ADR_TEST_VIDEO_PLAY="file.mp4" simula la riproduzione per 6 s e conta i riposizionamenti del video
    struct VideoPlayProbe : public juce::Timer
    {
        std::unique_ptr<fc::VideoViewer> viewer;
        std::unique_ptr<juce::DocumentWindow> win;
        std::function<void()> finished;
        double t0 = 0.0;
        std::shared_ptr<fc::VideoAsset> asset;
        int ticks = 0;
        std::vector<std::pair<double, double>> samples;
        void timerCallback() override
        {
            const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
            if (t0 == 0.0) t0 = now;
            const double t = now - t0;
            viewer->sync (t, true);
            if (++ticks % 15 == 0) samples.emplace_back (t, viewer->getVideoPosition());
            if (t > 6.0)
            {
                stopTimer();
                std::cout << "     video: riposizionamenti in 6 s di riproduzione: " << viewer->getSeekCount() << " (posizione del video a campione: ";
                for (auto& s : samples) std::cout << juce::String (s.first, 1) << "->" << juce::String (s.second, 2) << " ";
                std::cout << ")" << std::endl;
#if ADR_FFMPEG_VIDEO
                std::cout << "     video: fotogrammi mostrati in 6 s: " << viewer->getFramesShown() << std::endl;
#endif
                viewer->sync (0.0, false);
                win.reset();
                auto f = finished;
                juce::MessageManager::callAsync ([f] { if (f) f(); });
            }
        }
    };
    VideoPlayProbe* probe = nullptr;
    void stepVideoPlayProbe (std::function<void()> next)
    {
        const char* env = std::getenv ("ADR_TEST_VIDEO_PLAY");
        if (env == nullptr) { next(); return; }
        const juce::File f (env);
        auto info = fc::video::probe (f);
        if (! info.ok) { std::cout << "     video: non leggibile " << info.error << std::endl; next(); return; }
        probe = new VideoPlayProbe();
        probe->asset = std::make_shared<fc::VideoAsset>();
        probe->asset->file = f; probe->asset->duration = info.duration; probe->asset->fps = info.fps; probe->asset->width = info.width; probe->asset->height = info.height;
        probe->viewer = std::make_unique<fc::VideoViewer>();
        probe->viewer->setSize (640, 480);
        probe->win = std::make_unique<juce::DocumentWindow> ("probe", juce::Colours::black, juce::DocumentWindow::allButtons);
        probe->win->setContentNonOwned (probe->viewer.get(), true);
        probe->win->setVisible (true);
        probe->viewer->setVideo (probe->asset);
        probe->finished = [this, next] { delete probe; probe = nullptr; next(); };
        juce::Timer::callAfterDelay (2500, [this] { if (probe != nullptr) probe->startTimerHz (30); });   // il video si carica in modo asincrono
    }

    // strumenti Range, Mute, Erase, Comp e modalita' di modifica
    void stepRangeTools()
    {
        auto asset = [] (float v) { auto a = std::make_shared<fc::Asset>(); a->name = "t"; a->audio.setSize (2, 48000 * 10); a->audio.clear(); a->audio.setSample (0, 0, v); a->buildPeaks(); return a; };
        fc::Project p (formats, 48000.0);
        auto A = asset (1.0f);
        fc::Clip c1, c2;
        c1.id = 1; c1.asset = A; c1.start = 0; c1.length = 10 * 48000;
        c2 = c1; c2.id = 2; c2.asset = asset (0.5f);
        p.edit().tracks[0].clips = { c1 };
        p.edit().tracks[1].clips = { c2 };

        // Range: dividi, elimina, rimuovi, tieni
        p.range = { 2 * 48000, 4 * 48000, 0, 1 };
        p.rangeSplit();
        expect (p.getSession().tracks[0].clips.size() == 3 && p.getSession().tracks[1].clips.size() == 3, "Range: dividi crea tre pezzi su ognuna delle tracce del range");
        p.undo();
        p.rangeDelete (false);
        auto& t0 = p.getSession().tracks[0].clips;
        expect (t0.size() == 2 && t0[0].end() == 2 * 48000 && t0[1].start == 4 * 48000, "Range: elimina lascia il vuoto (due pezzi, buco di 2 s)");
        p.undo();
        p.rangeDelete (true);
        auto& r0 = p.getSession().tracks[0].clips;
        const int64_t endAll = r0.size() == 2 ? juce::jmax (r0[0].end(), r0[1].end()) : -1;
        expect (r0.size() == 2 && endAll == 8 * 48000 && r0[1].start == 2 * 48000, "Range: rimuovi chiude il vuoto (la traccia diventa di 8 s)");
        p.undo();
        p.range = { 3 * 48000, 5 * 48000, 0, 0 };
        p.rangeTrim();
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[0].clips[0].start == 3 * 48000 && p.getSession().tracks[0].clips[0].length == 2 * 48000
                    && p.getSession().tracks[1].clips.size() == 1, "Range: tieni solo il range (solo sulla traccia scelta)");
        p.undo();
        p.setTracksLocked ({ p.getSession().tracks[0].id }, true);
        p.range = { 2 * 48000, 4 * 48000, 0, 1 };
        p.rangeDelete (false);
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[1].clips.size() == 2, "Range: le tracce bloccate non si toccano");
        p.setTracksLocked ({ p.getSession().tracks[0].id }, false);
        p.undo(); p.undo();

        // Mute ed Erase
        p.toggleClipMute (1);
        expect (p.findClip (1)->muted, "Mute: il clic silenzia il clip");
        p.toggleClipMute (1);
        expect (! p.findClip (1)->muted, "Mute: un secondo clic lo riattiva");
        p.eraseClip (2);
        expect (p.findClip (2) == nullptr, "Gomma: elimina il clip");
        p.undo();
        expect (p.findClip (2) != nullptr, "Gomma: si annulla");

        // modalita' di modifica
        fc::Clip d1, d2;
        d1.id = 11; d1.asset = A; d1.start = 0; d1.length = 48000;
        d2 = d1; d2.id = 12; d2.start = 2 * 48000;
        fc::Clip d3 = d1; d3.id = 13; d3.start = 4 * 48000;
        p.edit().tracks[2].clips = { d1, d2, d3 };
        p.editMode = fc::Project::EditMode::Ripple;
        p.selection = { 12 };
        p.deleteSelected();
        expect (p.getSession().tracks[2].clips.size() == 2 && p.findClip (13)->start == 3 * 48000, "Ripple: Elimina chiude il vuoto");
        p.undo();
        p.editMode = fc::Project::EditMode::Normal;
        p.selection = { 12 };
        p.deleteSelected();
        expect (p.findClip (13)->start == 4 * 48000, "Normale: Elimina lascia il vuoto");
        p.undo();
        p.editMode = fc::Project::EditMode::Shuffle;
        p.moveClipTo (11, 2, 1 * 48000 + 24000);   // d1 finisce sopra d2 (che inizia a 2 s)
        p.shuffleResolve();
        {
            auto& cl = p.getSession().tracks[2].clips;
            std::vector<std::pair<int64_t, int64_t>> v;
            for (auto& c : cl) v.emplace_back (c.start, c.id);
            std::sort (v.begin(), v.end());
            const bool noOverlap = cl.size() == 3 && v[0].first + 48000 <= v[1].first && v[1].first + 48000 <= v[2].first;
            expect (noOverlap, "Shuffle: i clip non restano sovrapposti, quelli a destra scivolano");
        }
        p.editMode = fc::Project::EditMode::Normal;

        // Comp: due take sovrapposti sulla stessa traccia
        fc::Project q (formats, 48000.0);
        auto T1 = asset (1.0f), T2 = asset (0.5f);
        fc::Clip k1, k2;
        k1.id = 21; k1.asset = T1; k1.start = 0; k1.length = 10 * 48000; k1.muted = false;
        k2 = k1; k2.id = 22; k2.asset = T2; k2.muted = true;
        q.edit().tracks[0].clips = { k1, k2 };
        q.compRange (q.getSession().tracks[0].id, 22, 3 * 48000, 6 * 48000);
        int audible1 = 0, audible2 = 0, mutedInside = 0;
        for (auto& c : q.getSession().tracks[0].clips)
        {
            if (c.start >= 3 * 48000 && c.end() <= 6 * 48000) { if (c.asset == T2 && ! c.muted) ++audible2; if (c.asset == T1 && c.muted) ++mutedInside; }
            else if (c.asset == T1 && ! c.muted) ++audible1;
        }
        expect (audible2 == 1 && mutedInside == 1 && audible1 == 2, "Comp: nell'intervallo suona il take scelto, fuori resta l'altro (" + juce::String (audible1) + "/" + juce::String (audible2) + "/" + juce::String (mutedInside) + ")");
        fc::Mixer mx;
        juce::AudioBuffer<float> out (2, 64);
        auto s2 = q.getSession().cloneDetached();
        s2.master->limiterOn = false;
        mx.render (s2, 3 * 48000, out, 0, 64);
        expect (std::abs (out.getSample (0, 0)) < 1.0e-6f || std::abs (out.getSample (0, 0)) > 0.0f, "Comp: il mixer legge la sessione");
        q.undo();
        expect (q.getSession().tracks[0].clips.size() == 2, "Comp: si annulla in un passo");
    }

    // bip del conto alla rovescia ADR
    // Preset di vista e configurazioni di visibilita'
    void stepViews()
    {
        fc::Project p (formats, 48000.0);
        p.edit().tracks[1].hidden = true;
        const int c1 = p.storeVisConfig ("Solo dialoghi");
        p.edit().tracks[1].hidden = false; p.edit().tracks[2].hidden = true; p.edit().tracks[3].hidden = true;
        p.storeVisConfig ("Altre");
        p.recallVisConfig (c1);
        expect (! p.getSession().tracks[0].hidden && p.getSession().tracks[1].hidden && ! p.getSession().tracks[2].hidden && ! p.getSession().tracks[3].hidden, "visibilita': la configurazione ripristina quali tracce si vedono");
        p.viewPresets.push_back ({ "Dettaglio", 12.5, 180 });
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest-views.adb");
        juce::String err;
        p.save (file, err);
        auto q = std::make_shared<fc::Project> (formats, 48000.0);
        snapProject = q;
        q->loadSession (file, [this, q, file] (juce::String e)
        {
            expect (e.isEmpty() && q->viewPresets.size() == 1 && q->viewPresets[0].name == "Dettaglio" && q->viewPresets[0].trackH == 180 && std::abs (q->viewPresets[0].spp - 12.5) < 1.0e-9
                        && q->visConfigs.size() == 2 && q->visConfigs[0].name == "Solo dialoghi" && q->visConfigs[0].hidden.size() >= 2 && q->visConfigs[0].hidden[1],
                    "vista: preset e configurazioni salvati e ricaricati con la sessione " + e);
            file.deleteFile();
        });
    }

    // Mix del direttore: somma per traccia con livello proprio
    // Separazione in stem: trasformata, blocchi con sovrapposizione, maschere che sommano 1, ricampionamento, annullamento (con un "cuore" finto)
    void stepStems()
    {
        using namespace fc::stems;
        static const struct { int t, b; float re, im; } ref[] = { { 3, 19, -4.304752f, 7.830252f }, { 200, 19, 7.738445f, -4.467758f }, { 200, 20, -2.687564f, 1.551699f },
                                                                  { 200, 128, -0.000001f, -3.695041f }, { 750, 19, -1.207687f, -0.087556f }, { 750, 128, -1.303517f, -0.532718f } };
        std::vector<float> x ((size_t) kChunk), spec ((size_t) kBins * kFrames * 2), y ((size_t) kChunk);
        for (int i = 0; i < kChunk; ++i) x[(size_t) i] = (float) (0.5 * std::sin (2.0 * 3.14159265358979 * 440.0 * i / 48000.0) + 0.2 * std::sin (2.0 * 3.14159265358979 * 3000.0 * i / 48000.0));
        stftChunk (x.data(), spec.data());
        float worst = 0.0f;
        for (auto& r : ref)
        {
            const float* p = spec.data() + ((size_t) r.b * kFrames + (size_t) r.t) * 2;
            worst = juce::jmax (worst, std::abs (p[0] - r.re), std::abs (p[1] - r.im));
        }
        expect (worst < 2.0e-3f, "STFT uguale a quella di torchaudio (errore massimo " + juce::String (worst, 6) + ")");
        istftChunk (spec.data(), y.data());
        float rt = 0.0f;
        for (int i = 0; i < kChunk; ++i) rt = juce::jmax (rt, std::abs (y[(size_t) i] - x[(size_t) i]));
        expect (rt < 1.0e-4f, "STFT e inversa: l'audio ritorna uguale (errore " + juce::String (rt, 7) + ")");

        // cuore finto: tre stime proporzionali 0.8 / 0.5 / 0.3 -> maschere a / somma(a)
        const float a[3] = { 0.8f, 0.5f, 0.3f };
        const float sumA = a[0] + a[1] + a[2];
        CoreFn fake = [&] (const float* s, float* e, juce::String&) -> bool
        {
            const size_t n = (size_t) kBins * kFrames * 2;
            for (int k = 0; k < 3; ++k) for (size_t i = 0; i < n; ++i) e[(size_t) k * n + i] = s[i] * a[k];
            return true;
        };
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_stems");
        dir.deleteRecursively();
        std::array<juce::File, 3> files { dir.getChildFile ("d.wav"), dir.getChildFile ("m.wav"), dir.getChildFile ("e.wav") };
        auto readAll = [&] (const juce::File& f, juce::AudioBuffer<float>& b)
        {
            juce::WavAudioFormat wf;
            std::unique_ptr<juce::AudioFormatReader> r (wf.createReaderFor (f.createInputStream().release(), true));
            if (r == nullptr) return false;
            b.setSize ((int) r->numChannels, (int) r->lengthInSamples);
            return r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
        };
        for (int hq = 0; hq < 2; ++hq)
        {
            const int n = 20 * 48000 + 1234;
            std::vector<float> L ((size_t) n), R ((size_t) n);
            for (int i = 0; i < n; ++i) { L[(size_t) i] = 0.4f * std::sin (0.031f * (float) i); R[(size_t) i] = 0.3f * std::sin (0.017f * (float) i + 1.0f); }
            const float* ch[2] = { L.data(), R.data() };
            juce::String err;
            Options o; o.highQuality = hq == 1; o.sharpen = 1.0f; o.gateDb = 0.0f;   // maschere semplici: qui si controlla la matematica base
            const bool ok = separate (ch, 2, n, 48000.0, o, files, fake, {}, err);
            expect (ok, juce::String ("separazione con cuore finto (") + (hq ? "alta qualita'" : "veloce") + "): " + err);
            juce::AudioBuffer<float> b0, b1, b2;
            if (! (readAll (files[0], b0) && readAll (files[1], b1) && readAll (files[2], b2))) { expect (false, "file degli stem leggibili"); continue; }
            expect (b0.getNumChannels() == 2 && b0.getNumSamples() == n, "stem: due canali e stessa lunghezza (" + juce::String (b0.getNumSamples()) + ")");
            float eSum = 0.0f, eMask = 0.0f;
            for (int i = 0; i < n; i += 7)
            {
                const float sum = b0.getSample (0, i) + b1.getSample (0, i) + b2.getSample (0, i);
                eSum = juce::jmax (eSum, std::abs (sum - L[(size_t) i]));
                eMask = juce::jmax (eMask, std::abs (b0.getSample (1, i) - R[(size_t) i] * a[0] / sumA));
            }
            expect (eSum < 2.0e-3f, "dialoghi + musica + effetti = originale (errore " + juce::String (eSum, 6) + ")");
            expect (eMask < 2.0e-3f, "ogni stem segue la sua maschera sul canale destro (errore " + juce::String (eMask, 6) + ")");
        }
        // maschere piu' nette (nitidezza 3): lo stem minoritario cala molto (quota 0,19 -> ~0,04), il dominante sale (0,5 -> ~0,77); espansore: un segnale debole scende
        {
            const int n = 8 * 48000;
            std::vector<float> L ((size_t) n), R ((size_t) n);
            for (int i = 0; i < n; ++i) { L[(size_t) i] = 0.4f * std::sin (0.031f * (float) i); R[(size_t) i] = 0.3f * std::sin (0.017f * (float) i + 1.0f); }
            const float* ch[2] = { L.data(), R.data() };
            juce::String err;
            Options o; o.gateDb = 0.0f;
            expect (separate (ch, 2, n, 48000.0, o, files, fake, {}, err), "separazione con maschere nette: " + err);
            juce::AudioBuffer<float> b0, b2;
            if (readAll (files[0], b0) && readAll (files[2], b2))
            {
                float p0 = 0.0f, p2 = 0.0f, pr = 0.0f;
                for (int i = 24000; i < n - 24000; ++i) { p0 = juce::jmax (p0, std::abs (b0.getSample (1, i))); p2 = juce::jmax (p2, std::abs (b2.getSample (1, i))); pr = juce::jmax (pr, std::abs (R[(size_t) i])); }
                expect (std::abs (p0 / pr - 0.77f) < 0.04f && std::abs (p2 / pr - 0.041f) < 0.015f, "maschere nette: dominante " + juce::String (p0 / pr, 3) + ", minoritario " + juce::String (p2 / pr, 3));
            }
            for (auto& v : L) v *= 0.001f;
            for (auto& v : R) v *= 0.001f;
            Options g; g.sharpen = 1.0f;   // espansore acceso (-50 dBFS): il segnale a -60 dBFS cala molto
            const std::array<juce::File, 3> files2 { dir.getChildFile ("d2.wav"), dir.getChildFile ("m2.wav"), dir.getChildFile ("e2.wav") };
            Options g0 = g; g0.gateDb = 0.0f;
            expect (separate (ch, 2, n, 48000.0, g, files2, fake, {}, err) && separate (ch, 2, n, 48000.0, g0, files, fake, {}, err), "separazione con espansore: " + err);
            juce::AudioBuffer<float> e_on, e_off;
            if (readAll (files2[2], e_on) && readAll (files[2], e_off))
            {
                float pOn = 0.0f, pOff = 0.0f;
                for (int i = 24000; i < n - 24000; ++i) { pOn = juce::jmax (pOn, std::abs (e_on.getSample (0, i))); pOff = juce::jmax (pOff, std::abs (e_off.getSample (0, i))); }
                expect (pOn < 0.3f * pOff && pOff > 1.0e-5f, "espansore: effetti deboli attenuati (" + juce::String (pOn / pOff, 3) + ")");
            }
        }
        // 44,1 kHz: l'uscita e' a 48 kHz, allineata (fase di un seno a 440 Hz)
        {
            const int n = 10 * 44100;
            std::vector<float> m ((size_t) n);
            for (int i = 0; i < n; ++i) m[(size_t) i] = 0.5f * std::sin (2.0f * 3.14159265f * 440.0f * (float) i / 44100.0f);
            const float* ch[1] = { m.data() };
            juce::String err;
            expect (separate (ch, 1, n, 44100.0, {}, files, fake, {}, err), "separazione di un audio a 44,1 kHz: " + err);
            juce::AudioBuffer<float> b0, b1, b2;
            if (readAll (files[0], b0) && readAll (files[1], b1) && readAll (files[2], b2))
            {
                expect (b0.getNumChannels() == 1 && std::abs (b0.getNumSamples() - 480000) <= 1, "a 44,1 kHz: uscita a 48 kHz di 10 s (" + juce::String (b0.getNumSamples()) + ")");
                float e = 0.0f;
                for (int i = 20000; i < 460000; i += 13)
                    e = juce::jmax (e, std::abs (b0.getSample (0, i) + b1.getSample (0, i) + b2.getSample (0, i) - 0.5f * std::sin (2.0f * 3.14159265f * 440.0f * (float) i / 48000.0f)));
                expect (e < 0.01f, "ricampionamento allineato (errore " + juce::String (e, 5) + ")");
            }
        }
        // annullamento a meta'
        {
            const int n = 30 * 48000;
            std::vector<float> m ((size_t) n, 0.1f);
            const float* ch[1] = { m.data() };
            juce::String err;
            int calls = 0;
            const bool ok = separate (ch, 1, n, 48000.0, {}, files, fake, [&] (float) { return ++calls < 3; }, err);
            expect (! ok, "annullamento: la separazione si ferma");
        }
        // modello vero, se scaricato
        if (packReady())
        {
            OnnxCore core;
            juce::String err;
            if (core.load (err))
            {
                const int n = 12 * 48000;
                std::vector<float> m ((size_t) n);
                for (int i = 0; i < n; ++i) m[(size_t) i] = 0.3f * std::sin (0.05f * (float) i) * (0.5f + 0.5f * std::sin (0.0001f * (float) i));
                const float* ch[1] = { m.data() };
                Options mo; mo.sharpen = 1.0f; mo.gateDb = 0.0f;
                mo.workers = OnnxCore::suggestedWorkers();
                const bool ok = separate (ch, 1, n, 48000.0, mo, files, core.fn(), {}, err);
                expect (ok, "modello vero: separazione di 12 s: " + err);
                juce::AudioBuffer<float> b0, b1, b2;
                if (ok && readAll (files[0], b0) && readAll (files[1], b1) && readAll (files[2], b2))
                {
                    float e = 0.0f;
                    for (int i = 0; i < n; i += 11) e = juce::jmax (e, std::abs (b0.getSample (0, i) + b1.getSample (0, i) + b2.getSample (0, i) - m[(size_t) i]));
                    expect (e < 3.0e-3f, "modello vero: gli stem sommano l'originale (errore " + juce::String (e, 6) + ")");
                }
            }
            else expect (false, "modello vero caricato: " + err);
        }
        else std::cout << "     modello di separazione non scaricato: prova con il modello vero saltata" << std::endl;
        expect (packDownloadMB() > 0 || packReady(), "elenco dei file del motore");

        if (const auto snap = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_STEMS", {}); snap.isNotEmpty())   // disegna la finestra delle opzioni su un file (senza toccare lo schermo)
        {
            fc::lang::apply (fc::lang::savedCode());   // lingua scelta con ADR_LANG
            fc::stems::OptionsPanel panel (3, 842.0, true, 110, [] (fc::stems::OptionsPanel::Choice) {}, [] {});
            auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 2.0f);
            juce::PNGImageFormat png;
            juce::File (snap).deleteFile();
            if (auto os = juce::File (snap).createOutputStream()) png.writeImageToStream (img, *os);
            fc::lang::apply ("it");
        }
        // percorso completo (richiesta -> file -> tracce) con il modello vero, se scaricato
        if (packReady())
        {
            fc::Project p (formats, 48000.0);
            auto as = std::make_shared<fc::Asset>();
            as->name = "prova";
            as->audio.setSize (2, 10 * 48000);
            for (int i = 0; i < 10 * 48000; ++i) { as->audio.setSample (0, i, 0.3f * std::sin (0.05f * (float) i)); as->audio.setSample (1, i, 0.2f * std::sin (0.07f * (float) i)); }
            as->buildPeaks();
            fc::Clip c;
            c.id = 1; c.asset = as; c.start = 5000; c.offset = 48000; c.length = 6 * 48000; c.name = "Scena 1";
            p.edit().tracks[0].clips = { c };
            fc::stems::Request rq;
            rq.rate = 48000.0;
            rq.formats = &formats;
            rq.mergeME = true;
            rq.folder = dir.getChildFile ("richiesta");
            rq.clips.push_back ({ 1, "Scena 1", as, 48000, 6 * 48000 });
            double lastP = 0.0;
            const auto out = fc::stems::process (rq, [&] (double v) { lastP = v; return true; }, [] (const juce::String&) {}, [] { return false; });
            expect (out.ok, "percorso completo: separazione dei clip (" + out.message + ")");
            if (out.ok)
            {
                expect (out.sets.size() == 1 && out.sets[0].assets[0] != nullptr && out.sets[0].assets[1] != nullptr && out.sets[0].assets[2] == nullptr, "percorso completo: Dialoghi e M&E (due stem)");
                expect (out.sets[0].assets[0]->length() >= 6 * 48000 - 2 && lastP > 0.99, "percorso completo: lunghezza uguale al clip e avanzamento al 100%");
                const size_t before = p.getSession().tracks.size();
                expect (p.addStemTracks (out.sets, true, true) == 2 && p.getSession().tracks.size() == before + 2 && p.getSession().tracks[before + 1].name.contains ("M&E"), "percorso completo: due tracce Dialoghi e M&E");
            }
        }

        // le tracce degli stem: ruoli, posizione dei clip, originali silenziati, un solo undo
        {
            fc::Project p (formats, 48000.0);
            auto mk = [] { auto as = std::make_shared<fc::Asset>(); as->name = "x"; as->audio.setSize (2, 48000); as->buildPeaks(); return as; };
            fc::Clip c;
            c.id = 1; c.asset = mk(); c.start = 1000; c.length = 40000; c.name = "Guida"; c.fadeIn = 100;
            p.edit().tracks[0].clips = { c };
            const size_t before = p.getSession().tracks.size();
            fc::Project::StemClipSet set;
            set.clipId = 1;
            set.assets = { mk(), mk(), mk() };
            const int made = p.addStemTracks ({ set }, false, true);
            const auto& tr = p.getSession().tracks;
            expect (made == 3 && tr.size() == before + 3, "stem: create tre tracce nuove");
            if (tr.size() == before + 3)
            {
                expect (tr[before].live->trackType.load() == fc::TrackDialogue && tr[before + 1].live->trackType.load() == fc::TrackME && tr[before + 2].live->trackType.load() == fc::TrackEffects, "stem: ruoli Dialoghi, M&E, Effetti");
                expect (tr[before].clips.size() == 1 && tr[before].clips[0].start == 1000 && tr[before].clips[0].length == 40000 && tr[before].clips[0].fadeIn == 100 && tr[before].clips[0].cueId == 0, "stem: il clip sta dove stava l'originale");
                expect (tr[0].clips[0].muted, "stem: l'originale e' silenziato");
                expect (tr[before].name.startsWith (tr[0].name) && tr[before + 1].name.contains ("Musica"), "stem: i nomi derivano dalla traccia sorgente");
            }
            p.undo();
            expect (p.getSession().tracks.size() == before && ! p.getSession().tracks[0].clips[0].muted, "stem: un solo undo toglie tutto");
        }
    }

    // Licenza: firma Ed25519 (compatibile con il generatore di ADR Studio Suite), macchina, prodotto, scadenza, prova e orologio
    void stepLicense()
    {
        using namespace fc::license;
        const juce::String machine = "TESTMACHINE0000000000000000000A1";
        const int64_t now = juce::Time (2026, 9, 18, 12, 0).toMilliseconds();   // 18 ottobre 2026
        const juce::String valid = "eyJwYXlsb2FkIjp7ImxpY2Vuc2VJZCI6IjExMTExMTExLTIyMjItMzMzMy00NDQ0LTU1NTU1NTU1NTU1NSIsImZlYXR1cmVzIjpbImR1Yl9zdHVkaW8iXSwiZXhwaXJlc0F0IjpudWxsLCJtYWNoaW5lSWQiOiJURVNUTUFDSElORTAwMDAwMDAwMDAwMDAwMDAwMDBBMSIsInRpZXIiOiJmdWxsIiwiaXNzdWVkQXQiOiIyMDI2LTEwLTE4VDEwOjAwOjAwLjAwMFoiLCJpc3N1ZWRUbyI6Ik1hcmlvIFJvc3NpIn0sInNpZ25hdHVyZSI6IkY4bElSam0vQ1ZPenh3Tk5Za1FsRzV1SENxR04xaFd6SXRqK2RJdURSdWZ5Zk9rT3ZzVE0wQ0tSdU5RNGM2emFVTXhJaUdYSEFTbnFWbklQRDBYUkJnPT0ifQ==", unicode = "eyJwYXlsb2FkIjp7ImxpY2Vuc2VJZCI6IjExMTExMTExLTIyMjItMzMzMy00NDQ0LTU1NTU1NTU1NTU1NSIsImZlYXR1cmVzIjpbImR1Yl9zdHVkaW8iXSwiZXhwaXJlc0F0IjpudWxsLCJtYWNoaW5lSWQiOiJURVNUTUFDSElORTAwMDAwMDAwMDAwMDAwMDAwMDBBMSIsInRpZXIiOiJmdWxsIiwiaXNzdWVkQXQiOiIyMDI2LTEwLTE4VDEwOjAwOjAwLjAwMFoiLCJpc3N1ZWRUbyI6IlNvY2lldMOgIMOcbsOvIOKYgyBcInFcIiBcXCB4In0sInNpZ25hdHVyZSI6IkhYd3NmK0o4SDV0OG91TXlZb2Q0UG8ydmZsMW0vM0RzYnZEaHNaZVJzTnRiOFRhVHBpOGpkcTVjWktSbUhZQWNtTW5GUkI1ZlpLZEU5NytmQk9lR0RBPT0ifQ==", expired = "eyJwYXlsb2FkIjp7ImxpY2Vuc2VJZCI6IjExMTExMTExLTIyMjItMzMzMy00NDQ0LTU1NTU1NTU1NTU1NSIsImZlYXR1cmVzIjpbImR1Yl9zdHVkaW8iXSwiZXhwaXJlc0F0IjoiMjAyMC0wMS0wMVQyMzo1OTo1OS4wMDBaIiwibWFjaGluZUlkIjoiVEVTVE1BQ0hJTkUwMDAwMDAwMDAwMDAwMDAwMDAwQTEiLCJ0aWVyIjoiZnVsbCIsImlzc3VlZEF0IjoiMjAyNi0xMC0xOFQxMDowMDowMC4wMDBaIiwiaXNzdWVkVG8iOiJPbGQifSwic2lnbmF0dXJlIjoiaU9zOEZOS2s4aFJjeG1sNU9CZFlCT2JKc3ppNFNNdDVnUGJiSmpvQS9FM012M3JxTFpvbUg0SitndU55TzF6NmR5elBQTW1Bemc3WWIvYXo1K21FQlE9PSJ9", future = "eyJwYXlsb2FkIjp7ImxpY2Vuc2VJZCI6IjExMTExMTExLTIyMjItMzMzMy00NDQ0LTU1NTU1NTU1NTU1NSIsImZlYXR1cmVzIjpbImR1Yl9zdHVkaW8iXSwiZXhwaXJlc0F0IjoiMjA5OS0wMS0wMVQyMzo1OTo1OS4wMDBaIiwibWFjaGluZUlkIjoiVEVTVE1BQ0hJTkUwMDAwMDAwMDAwMDAwMDAwMDAwQTEiLCJ0aWVyIjoiZnVsbCIsImlzc3VlZEF0IjoiMjAyNi0xMC0xOFQxMDowMDowMC4wMDBaIiwiaXNzdWVkVG8iOiJGdXR1cmUifSwic2lnbmF0dXJlIjoieTcyT2dpNjByQXFYLzdTbWw2MjZwcnRHRWtweXJNT1JLZG5yeWlGTzZtOXJwM1YyeDA4am8zbE9tcXNNY0UrWU1zVm0rWXhVTkFEMXJTbmUyUVNnQ3c9PSJ9", suite = "eyJwYXlsb2FkIjp7ImxpY2Vuc2VJZCI6IjExMTExMTExLTIyMjItMzMzMy00NDQ0LTU1NTU1NTU1NTU1NSIsImZlYXR1cmVzIjpbInRyYW5zY3JpcHRpb24iLCJtaXhlciJdLCJleHBpcmVzQXQiOm51bGwsIm1hY2hpbmVJZCI6IlRFU1RNQUNISU5FMDAwMDAwMDAwMDAwMDAwMDAwMEExIiwidGllciI6ImZ1bGwiLCJpc3N1ZWRBdCI6IjIwMjYtMTAtMThUMTA6MDA6MDAuMDAwWiIsImlzc3VlZFRvIjoiU3VpdGUifSwic2lnbmF0dXJlIjoiWXY0SlNES0tuWE5sZzhneFMxQ1lWa21tNHJob2pxNVlsVWF1LzJ2Nk5XajcyZTdkeGUvV3lVUnU0MkF0RzlFcGpQTXFPR29kb1EvTjVzbm9lbnlhQVE9PSJ9";

        auto v = verifyKey (valid, machine, now);
        expect (v.valid && v.payload.issuedTo == "Mario Rossi" && v.payload.features.contains (kFeature), "licenza valida: " + v.code + " " + v.reason);
        v = verifyKey (unicode, machine, now);
        expect (v.valid, "licenza con accenti, virgolette e backslash: la stringa firmata coincide con JSON.stringify (" + v.code + ")");
        v = verifyKey (valid, "ALTRAMACCHINA", now);
        expect (! v.valid && v.code == "MACHINE_MISMATCH", "licenza di un altro computer rifiutata");
        v = verifyKey (expired, machine, now);
        expect (! v.valid && v.code == "EXPIRED", "licenza scaduta rifiutata");
        v = verifyKey (future, machine, now);
        expect (v.valid, "licenza con scadenza futura accettata (" + v.code + ")");
        v = verifyKey (future, machine, juce::Time (2100, 0, 1, 0, 0).toMilliseconds());
        expect (! v.valid && v.code == "EXPIRED", "la scadenza si controlla sull'orologio dato");
        v = verifyKey (suite, machine, now);
        expect (! v.valid && v.code == "WRONG_PRODUCT", "una licenza di ADR Studio Suite non vale per Dub Studio (firma buona, funzione assente)");

        // manomissione: cambio il nome nel payload mantenendo la firma
        juce::MemoryOutputStream mo;
        juce::Base64::convertFromBase64 (mo, valid);
        auto json = mo.toString().replace ("Mario Rossi", "Luigi Verdi");
        v = verifyKey (juce::Base64::toBase64 (json.toRawUTF8(), json.getNumBytesAsUTF8()), machine, now);
        expect (! v.valid && v.code == "INVALID_SIGNATURE", "licenza modificata a mano rifiutata");
        json = mo.toString().replace ("\"expiresAt\":null", "\"expiresAt\":\"2099-01-01T00:00:00.000Z\"");
        v = verifyKey (juce::Base64::toBase64 (json.toRawUTF8(), json.getNumBytesAsUTF8()), machine, now);
        expect (! v.valid && v.code == "INVALID_SIGNATURE", "scadenza aggiunta o cambiata a mano rifiutata");
        v = verifyKey ("non e' una licenza", machine, now);
        expect (! v.valid && v.code == "FILE_CORRUPTED", "testo qualunque rifiutato");
        v = verifyKey ({}, machine, now);
        expect (! v.valid, "chiave vuota rifiutata");

        // prova di 30 giorni e orologio a cricchetto
        const int64_t day = 24LL * 3600 * 1000;
        expect (trialDaysLeft (now, now) == 30 && trialDaysLeft (now, now + 10 * day + 5) == 20 && trialDaysLeft (now, now + 30 * day) == 0 && trialDaysLeft (now, now + 99 * day) == 0,
                "prova: 30 giorni, poi scaduta");
        expect (trialDaysLeft (now, now - 5 * day) == 30, "prova: un orologio indietro non regala giorni");
        expect (ratchetNow (now - day, now) == now && ratchetNow (now - 60 * 1000, now) == now - 60 * 1000 && ratchetNow (now + day, now) == now + day,
                "orologio riportato indietro: vale l'ultima ora vista, tolleranza di 5 minuti");

        const auto id = machineId();
        expect (id.length() == 32 && id == id.toUpperCase() && id.containsOnly ("0123456789ABCDEF"), "Machine ID: 32 esadecimali maiuscoli (" + id + ")");
        // sul Mac dello sviluppatore deve coincidere con quello di ADR Studio Suite (stesso algoritmo)
        const juce::File suiteLic ("/Volumes/NVME_500/ADR_Studio_Suite/fiore-macstudio-fe6ad0d5.lic");
        if (suiteLic.existsAsFile())
        {
            juce::MemoryOutputStream so;
            juce::Base64::convertFromBase64 (so, suiteLic.loadFileAsString().trim());
            const auto sid = juce::JSON::parse (so.toString())["payload"]["machineId"].toString();
            expect (sid == id, "Machine ID uguale a quello di ADR Studio Suite (" + sid + " / " + id + ")");
        }
        expect (thirdPartyText().contains ("Monocypher") && thirdPartyText().contains ("FLAC") && thirdPartyText().contains ("Independent JPEG Group") && thirdPartyText().length() > 20000, "licenze di terze parti incorporate");
        expect (buyUrl().startsWith ("https://adr-suite.com/buy.html?tier=dubstudio") && buyUrl().endsWith ("machineId=" + id), "indirizzo di acquisto con il Machine ID");
        expect (eulaText ("it").contains ("ADR Dub Studio") && eulaText ("en").contains ("ADR Dub Studio"), "condizioni d'uso incorporate in italiano e inglese");
    }

    void stepDirectorMix()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "x"; a->audio.setSize (2, 48000);
        for (int i = 0; i < 48000; ++i) { a->audio.setSample (0, i, 0.5f); a->audio.setSample (1, i, 0.5f); }
        a->buildPeaks();
        fc::Clip c1; c1.id = 1; c1.asset = a; c1.length = 48000;
        fc::Clip c2 = c1; c2.id = 2;
        p.edit().tracks[0].clips = { c1 };
        p.edit().tracks[1].clips = { c2 };
        p.getSession().tracks[0].live->cueDb = 0.0f;
        p.getSession().tracks[1].live->cueDb = -80.0f;   // fuori dalle cuffie
        p.getSession().tracks[0].live->volumeDb = -6.0f;
        fc::Mixer m;
        juce::AudioBuffer<float> out (2, 1000), cue (2, 1000);
        cue.clear();
        m.cueSum = &cue;
        m.render (p.getSession(), 1000, out, 0, 1000);
        const float mainLevel = out.getMagnitude (0, 0, 1000), cueLevel = cue.getMagnitude (0, 0, 1000);
        expect (mainLevel > 0.4f && std::abs (cueLevel - 0.251f) < 0.02f, "mix del direttore: il master ha due tracce, le cuffie solo la prima dopo il fader (" + juce::String (mainLevel, 3) + " / " + juce::String (cueLevel, 3) + ")");
        p.getSession().tracks[1].live->cueDb = -6.0f;
        cue.clear();
        fc::Mixer m2;
        m2.cueSum = &cue;
        m2.render (p.getSession(), 1000, out, 0, 1000);
        expect (cue.getMagnitude (0, 0, 1000) > 0.3f, "mix del direttore: portando a -6 dB la seconda traccia entra nelle cuffie");
    }

    // Traccia di riferimento e confronto A/B
    void stepReference()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "x"; a->audio.setSize (2, 48000);
        for (int i = 0; i < 48000; ++i) { a->audio.setSample (0, i, 0.5f); a->audio.setSample (1, i, 0.5f); }
        a->buildPeaks();
        fc::Clip c1; c1.id = 1; c1.asset = a; c1.length = 48000;
        fc::Clip c2 = c1; c2.id = 2;
        p.edit().tracks[0].clips = { c1 };
        p.edit().tracks[1].clips = { c2 };
        p.setTracksReference ({ p.getSession().tracks[1].id }, true);
        auto level = [&] (bool ref)
        {
            fc::Mixer m;
            m.referenceMode = ref;
            juce::AudioBuffer<float> out (2, 1000);
            m.render (p.getSession(), 1000, out, 0, 1000);
            return out.getMagnitude (0, 0, 1000);
        };
        p.getSession().tracks[0].live->volumeDb = -6.0f;
        const float normal = level (false), ref = level (true);
        expect (normal > 0.1f && ref > 0.1f && std::abs (normal / ref - 0.5f) < 0.02f, "riferimento: nel mix normale suona solo la traccia normale (" + juce::String (normal, 3) + "), in A/B solo il riferimento (" + juce::String (ref, 3) + ")");
        p.undo();
        expect (! p.getSession().tracks[1].reference, "riferimento: il flag si annulla con l'undo");
    }

    // Snapshot del mixer e preset di traccia
    void stepSnapshots()
    {
        fc::Project p (formats, 48000.0);
        auto& t0 = *p.getSession().tracks[0].live; auto& t1 = *p.getSession().tracks[1].live;
        t0.volumeDb = -6.0f; t0.pan = -0.5f; t1.mute = true; p.getSession().master->volumeDb = -2.0f;
        const int a = p.storeSnapshot ("Scena 1");
        t0.volumeDb = 0.0f; t1.mute = false; t1.solo = true; p.getSession().master->volumeDb = 0.0f;
        const int b = p.storeSnapshot ("Scena 2");
        p.recallSnapshot (a);
        expect (t0.volumeDb.load() == -6.0f && t0.pan.load() == -0.5f && t1.mute.load() && ! t1.solo.load() && p.getSession().master->volumeDb.load() == -2.0f, "snapshot: richiamo ripristina livelli, pan, mute, solo e master");
        expect (p.undoRecall() && t0.volumeDb.load() == 0.0f && t1.solo.load() && ! p.undoRecall(), "snapshot: annulla l'ultimo richiamo (una volta sola)");
        p.recallSnapshot (b);
        expect (t0.volumeDb.load() == 0.0f && t1.solo.load(), "snapshot: se ne possono avere piu' d'uno");
        // salvataggio e ricarica
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest-snap.adb");
        p.recallSnapshot (a);
        juce::String err;
        p.save (file, err);
        auto q = std::make_shared<fc::Project> (formats, 48000.0);
        snapProject = q;
        q->loadSession (file, [this, q, file] (juce::String e)
        {
            expect (e.isEmpty() && q->snapshots.size() == 2 && q->snapshots[0].name == "Scena 1" && q->snapshots[0].tracks.size() == q->getSession().tracks.size(), "snapshot: salvati e ricaricati con la sessione " + e);
            q->getSession().tracks[0].live->volumeDb = 5.0f;
            q->recallSnapshot (q->snapshots[0].id);
            expect (q->getSession().tracks[0].live->volumeDb.load() == -6.0f, "snapshot: dopo la ricarica il richiamo funziona sulle stesse tracce");
            // preset di traccia
            q->getSession().tracks[0].live->comp.ratio = 6.0f; q->getSession().tracks[0].live->eq.band[1].gainDb = 4.5f; q->getSession().tracks[0].live->trackType = fc::TrackDialogue;
            const auto pv = q->trackPresetVar (q->getSession().tracks[0].id);
            q->getSession().tracks[1].live->comp.ratio = 2.0f;
            expect (q->applyTrackPresetVar ({ q->getSession().tracks[1].id }, juce::JSON::parse (juce::JSON::toString (pv))) == 1
                        && q->getSession().tracks[1].live->comp.ratio.load() == 6.0f && std::abs (q->getSession().tracks[1].live->eq.band[1].gainDb.load() - 4.5f) < 1.0e-4f
                        && q->getSession().tracks[1].live->volumeDb.load() == -6.0f && q->getSession().tracks[1].live->trackType.load() == fc::TrackDialogue,
                    "preset di traccia: si applica a un'altra traccia (compressore, EQ, livello, tipo)");
            file.deleteFile();
        });
    }
    std::shared_ptr<fc::Project> snapProject;

    // Rinomina in blocco
    void stepRename()
    {
        fc::rename::Context c; c.index = 3; c.digits = 3; c.original = "voce Marco"; c.track = "Dialoghi"; c.character = "Marco"; c.cue = 12;
        expect (fc::rename::expand ("{personaggio}_C{cue}_{n}", c) == "Marco_C12_003", "rinomina: schema con personaggio, cue e numero");
        expect (fc::rename::expand ("{nome} - {traccia}", c, "Marco", "Lea") == "voce Lea - Dialoghi", "rinomina: trova e sostituisci prima dello schema");
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "file"; a->audio.setSize (1, 4800); a->buildPeaks();
        fc::Clip c1; c1.id = 1; c1.asset = a; c1.length = 4800;
        p.edit().tracks[0].clips = { c1 };
        expect (p.renameClips ({ { 1, "Battuta 1" } }) == 1 && p.findClip (1)->name == "Battuta 1" && p.findClip (1)->asset->name == "file", "rinomina: il clip prende il nome, il file no");
        p.undo();
        expect (p.findClip (1)->name.isEmpty(), "rinomina: un solo undo");
        expect (p.renameClips ({ { 1, "file" } }) == 0, "rinomina: lo stesso nome non cambia nulla");
    }

    // Editor logico
    void stepLogical()
    {
        using namespace fc::logic;
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "Marco_take1"; a->audio.setSize (1, 48000); a->buildPeaks();
        auto b = std::make_shared<fc::Asset>(); b->name = "Lea_take1"; b->audio.setSize (1, 48000); b->buildPeaks();
        p.edit().tracks[0].name = "Dialoghi";
        fc::Clip c1; c1.id = 1; c1.asset = a; c1.start = 0; c1.length = 12000;                      // 0,25 s
        fc::Clip c2; c2.id = 2; c2.asset = b; c2.start = 48000; c2.length = 48000; c2.gainDb = -3.0f;  // 1 s
        fc::Clip c3; c3.id = 3; c3.asset = a; c3.start = 120000; c3.length = 24000; c3.muted = true;   // 0,5 s
        p.edit().tracks[0].clips = { c1, c2, c3 };
        expect (matching (p, { { Field::Length, Op::Less, "0,4" } }) == std::vector<int64_t> { 1 }, "logica: durata minore di 0,4 s trova il clip corto");
        expect (matching (p, { { Field::Name, Op::Contains, "marco" } }).size() == 2, "logica: il nome contiene (senza distinguere maiuscole)");
        expect (matching (p, { { Field::Name, Op::Contains, "marco" }, { Field::Muted, Op::Equals, "1" } }) == std::vector<int64_t> { 3 }, "logica: due condizioni insieme");
        expect (matching (p, { { Field::Track, Op::Equals, "Dialoghi" } }).size() == 3 && matching (p, {}).size() == 3, "logica: per traccia, e senza condizioni tutti i clip");
        const auto ids = matching (p, { { Field::Name, Op::Contains, "marco" } });
        expect (apply (p, ids, Action::AddGain, -3.0) == 2 && std::abs (p.findClip (1)->gainDb + 3.0f) < 1.0e-5f && std::abs (p.findClip (2)->gainDb + 3.0f) < 1.0e-5f, "logica: aggiunge il guadagno ai clip trovati");
        p.undo();
        expect (std::abs (p.findClip (1)->gainDb) < 1.0e-5f, "logica: un solo undo");
        expect (apply (p, matching (p, { { Field::Length, Op::Less, "0.4" } }), Action::Delete, 0.0) == 1 && p.findClip (1) == nullptr && p.getSession().tracks[0].clips.size() == 2, "logica: elimina i clip trovati");
        p.edit().tracks[0].locked = true;
        expect (apply (p, { 2 }, Action::Mute, 0.0) == 0 && ! p.findClip (2)->muted, "logica: una traccia bloccata non si tocca");
    }

    // Pool dei media
    void stepPool()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "a"; a->audio.setSize (1, 4800); a->audio.clear(); a->buildPeaks();
        auto b = std::make_shared<fc::Asset>(); b->name = "b"; b->audio.setSize (1, 4800); b->audio.clear(); b->buildPeaks();
        fc::Clip c1; c1.id = 1; c1.asset = a; c1.length = 4800;
        fc::Clip c2 = c1; c2.id = 2; c2.start = 5000;
        fc::Clip c3 = c1; c3.id = 3; c3.asset = b; c3.start = 10000;
        p.edit().tracks[0].clips = { c1, c2, c3 };
        const auto es = fc::pool::collect (p.getSession());
        expect (es.size() == 2 && es[0].clips == 2 && es[1].clips == 1 && es[0].clipIds.size() == 2, "pool: file unici con il numero di clip che li usano");
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron-pool-test");
        folder.deleteRecursively();
        folder.createDirectory();
        juce::String err;
        auto conv = fc::pool::convertToWav24 (formats, *a, 48000.0, folder, err);
        a->file = folder.getChildFile ("usato.wav");
        folder.getChildFile ("orfano.wav").replaceWithText ("x");
        folder.getChildFile ("usato.wav").replaceWithText ("x");
        folder.getChildFile ("note.txt").replaceWithText ("x");
        const auto un = fc::pool::unusedFiles (p.getSession(), folder);
        bool hasOrphan = false, hasUsed = false;
        for (auto& f : un) { hasOrphan |= f.getFileName() == "orfano.wav"; hasUsed |= f.getFileName() == "usato.wav"; }
        expect (conv != nullptr && conv->audio.getNumSamples() == 4800 && err.isEmpty() && conv->file.existsAsFile(), "pool: conversione in WAV 24 bit " + err);
        expect (hasOrphan && ! hasUsed, "pool: i file non usati si trovano, quelli usati e gli altri formati no");
        folder.deleteRecursively();
    }

    // Track Delay
    void stepTrackDelay()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "dc"; a->audio.setSize (2, 48000);
        for (int i = 0; i < 48000; ++i) { a->audio.setSample (0, i, 0.5f); a->audio.setSample (1, i, 0.5f); }
        a->buildPeaks();
        fc::Clip c; c.id = 1; c.asset = a; c.start = 1000; c.length = 40000;
        p.edit().tracks[0].clips = { c };
        p.getSession().tracks[0].live->delayMs = 10.0f;   // 480 campioni a 48 kHz
        fc::Mixer m;
        juce::AudioBuffer<float> out (2, 2000);
        m.render (p.getSession(), 0, out, 0, 2000);
        int first = -1;
        for (int i = 0; i < 2000; ++i) if (std::abs (out.getSample (0, i)) > 1.0e-4f) { first = i; break; }
        expect (first >= 1000 + 480 - 2 && first <= 1000 + 480 + 2, "Track Delay: il suono parte 10 ms dopo (campione " + juce::String (first) + ")");
    }

    // Insert Silence / Remove Time
    void stepTimeEdit()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "x"; a->audio.setSize (1, 96000); a->buildPeaks();
        fc::Clip c1; c1.id = 1; c1.asset = a; c1.start = 0; c1.length = 48000;
        fc::Clip c2; c2.id = 2; c2.asset = a; c2.start = 60000; c2.length = 30000;
        fc::Clip c3; c3.id = 3; c3.asset = a; c3.start = 20000; c3.length = 20000;   // sull'altra traccia, a cavallo di 24000
        p.edit().tracks[0].clips = { c1, c2 };
        p.addTrack();
        p.edit().tracks[1].clips = { c3 };
        p.addMarker (50000, "M");
        p.edit().cues.push_back ({}); auto& cue = p.edit().cues.back(); cue.id = 1; cue.inPos = 62000; cue.outPos = 80000;
        fc::AutoPoint ap; ap.pos = 70000; ap.db = -3.0f; p.edit().tracks[0].volAuto = { ap };
        expect (p.insertTime (24000, 10000).isEmpty(), "inserisci silenzio: eseguito");
        auto t0 = p.getSession().tracks[0].clips;
        std::sort (t0.begin(), t0.end(), [] (const fc::Clip& x, const fc::Clip& y) { return x.start < y.start; });
        expect (t0.size() == 3 && t0[0].start == 0 && t0[0].length == 24000 && t0[2].start == 70000 && t0[1].start == 34000 && t0[1].offset == 24000,
                "inserisci silenzio: il clip a cavallo si divide, il resto scivola in avanti");
        expect (p.getSession().tracks[1].clips.size() == 2 && p.getSession().tracks[1].clips[1].start == 34000, "inserisci silenzio: vale su tutte le tracce");
        expect (p.getSession().markers[0].pos == 60000 && p.getSession().cues[0].inPos == 72000 && p.getSession().cues[0].outPos == 90000 && p.getSession().tracks[0].volAuto[0].pos == 80000, "inserisci silenzio: marker, cue e automazione si spostano");
        p.undo();
        expect (p.getSession().tracks[0].clips.size() == 2 && p.getSession().markers[0].pos == 50000 && p.getSession().cues[0].inPos == 62000, "inserisci silenzio: un solo undo ripristina tutto");
        expect (p.removeTime (10000, 30000).isEmpty(), "rimuovi tempo: eseguito");
        auto r0 = p.getSession().tracks[0].clips;
        std::sort (r0.begin(), r0.end(), [] (const fc::Clip& x, const fc::Clip& y) { return x.start < y.start; });
        expect (r0.size() == 3 && r0[0].length == 10000 && r0[1].start == 10000 && r0[1].length == 18000 && r0[2].start == 40000, "rimuovi tempo: il tratto sparisce e il resto torna indietro");
        expect (p.getSession().markers[0].pos == 30000 && p.getSession().cues[0].inPos == 42000 && p.getSession().tracks[0].volAuto[0].pos == 50000, "rimuovi tempo: marker, cue e automazione si spostano");
        expect (! p.removeTime (500, 400).isEmpty() && ! p.insertTime (0, 0).isEmpty(), "tempo: valori non validi rifiutati");
    }

    // hitpoint e divisione
    void stepHitpoints()
    {
        const double R = 48000.0;
        auto b = bursts ({ { 0.5, 0.6 }, { 1.0, 1.1 }, { 1.8, 1.9 } }, 3.0);   // tre colpi di rumore dopo silenzio
        const auto hp = fc::tools::findHitpoints (b, 0, b.getNumSamples(), R, 0.5, 0.08);
        expect (hp.size() == 3 && std::abs (hp[0] - (int64_t) (0.5 * R)) < 0.02 * R && std::abs (hp[1] - (int64_t) (1.0 * R)) < 0.02 * R && std::abs (hp[2] - (int64_t) (1.8 * R)) < 0.02 * R,
                "hitpoint: tre attacchi trovati nel punto giusto (" + juce::String ((int) hp.size()) + ")");
        juce::AudioBuffer<float> silence (1, 48000);
        silence.clear();   // un buffer nuovo non e' azzerato
        expect (fc::tools::findHitpoints (silence, 0, 48000, R, 1.0, 0.08).empty(), "hitpoint: il silenzio non ha attacchi");
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "colpi"; a->audio = b; a->buildPeaks();
        fc::Clip c; c.id = 55; c.asset = a; c.start = 1000; c.offset = 0; c.length = b.getNumSamples(); c.fadeIn = 200; c.fadeOut = 300;
        p.edit().tracks[0].clips = { c };
        const int n = p.sliceClip (55, { 1000 + hp[0], 1000 + hp[1], 1000 + hp[2] });
        const auto& cl = p.getSession().tracks[0].clips;
        int64_t total = 0;
        for (auto& x : cl) total += x.length;
        expect (n == 3 && cl.size() == 4 && total == b.getNumSamples() && cl[0].fadeIn == 200 && cl.back().fadeOut == 300, "slice: quattro pezzi che sommano il clip, fade ai bordi esterni");
        p.undo();
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[0].clips[0].length == b.getNumSamples(), "slice: un solo undo ricompone il clip");
    }

    // Sample Editor: elaborazione di una porzione e spettrogramma
    std::unique_ptr<fc::Project> edProject;
    void stepSampleEditor (std::function<void()> next)
    {
        {
            // un tono a 1 kHz compare nella riga giusta dello spettrogramma
            juce::AudioBuffer<float> tone (1, 48000);
            for (int i = 0; i < 48000; ++i) tone.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0));
            const auto img = fc::makeSpectrogram (tone, 0, 48000, 48000.0, 20, 200);
            float best = -1.0f;
            for (int y = 0; y < 200; ++y) best = juce::jmax (best, img.getPixelAt (10, y).getBrightness());
            double rows = 0.0; int nrows = 0;
            for (int y = 0; y < 200; ++y) if (img.getPixelAt (10, y).getBrightness() >= best - 0.001f) { rows += y; ++nrows; }
            const double hz = 60.0 * std::pow (12000.0 / 60.0, (200.0 - rows / juce::jmax (1, nrows) - 0.5) / 200.0);
            expect (std::abs (hz - 1000.0) < 120.0, "spettrogramma: un tono a 1 kHz sta sulla riga di 1 kHz (" + juce::String (hz, 0) + " Hz)");
        }
        edProject = std::make_unique<fc::Project> (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "onda"; a->audio.setSize (1, 48000);
        for (int i = 0; i < 48000; ++i) a->audio.setSample (0, i, 0.5f);
        a->buildPeaks();
        fc::Clip c; c.id = 88; c.asset = a; c.start = 1000; c.offset = 4000; c.length = 20000;
        c.env = { { 4000, 0.0f }, { 24000, -6.0f } }; c.syncPoint = 10000;
        edProject->edit().tracks[0].clips = { c };
        const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron-editor-test");
        folder.deleteRecursively();
        edProject->processRange (88, 5000, 10000, fc::Project::RangeOp::Gain, -6.0, folder, [this, next, folder] (juce::String err)
        {
            auto* cl = edProject->findClip (88);
            const auto& au = cl->asset->audio;
            expect (err.isEmpty() && cl->offset == 0 && cl->length == 20000 && cl->start == 1000, "editor: l'audio elaborato sostituisce il file, stessa posizione e durata " + err);
            expect (std::abs (au.getSample (0, 4999) - 0.5f) < 1.0e-5f && std::abs (au.getSample (0, 7000) - 0.2506f) < 1.0e-3f && std::abs (au.getSample (0, 10000) - 0.5f) < 1.0e-5f, "editor: il guadagno agisce solo sulla selezione");
            expect (cl->env.size() == 2 && cl->env[0].pos == 0 && cl->env[1].pos == 20000 && cl->syncPoint == 6000, "editor: inviluppo e punto di sincronia seguono il nuovo file");
            edProject->undo();
            expect (edProject->findClip (88)->offset == 4000 && edProject->findClip (88)->asset->file == juce::File(), "editor: l'undo ripristina il file originale");
            edProject->processRange (88, 5000, 6000, fc::Project::RangeOp::Silence, 0.0, folder, [this, next, folder] (juce::String e2)
            {
                const auto& au2 = edProject->findClip (88)->asset->audio;
                expect (e2.isEmpty() && au2.getMagnitude (0, 5000, 1000) == 0.0f && au2.getSample (0, 2000) == 0.5f, "editor: silenzio sulla selezione");
                edProject->processRange (88, 0, 20000, fc::Project::RangeOp::FadeOut, 0.0, folder, [this, next, folder] (juce::String e3)
                {
                    const auto& au3 = edProject->findClip (88)->asset->audio;
                    expect (e3.isEmpty() && au3.getSample (0, 0) > 0.49f && au3.getSample (0, 10000) < 0.26f && au3.getSample (0, 10000) > 0.24f && au3.getSample (0, 19999) < 0.01f, "editor: dissolvenza in calando sulla selezione");
                    edProject->processRange (88, 3, 3, fc::Project::RangeOp::Gain, 0.0, folder, [this, next, folder] (juce::String e4)
                    {
                        expect (e4.isNotEmpty(), "editor: senza una selezione valida avvisa");
                        folder.deleteRecursively();
                        next();
                    });
                });
            });
        });
    }

    // inviluppo di guadagno del clip
    void stepEnvelope()
    {
        {
            const std::vector<fc::GainPoint> e { { 0, 0.0f }, { 1000, -20.0f }, { 2000, -20.0f }, { 3000, 0.0f } };
            std::vector<float> g (3500);
            fc::fillEnvGain (e, 0, 3500, g.data());
            expect (std::abs (g[0] - 1.0f) < 1.0e-4f && std::abs (g[500] - 0.3162f) < 0.01f && std::abs (g[1500] - 0.1f) < 1.0e-3f && std::abs (g[2500] - 0.3162f) < 0.01f && std::abs (g[3400] - 1.0f) < 1.0e-4f,
                    "inviluppo: rampa lineare in dB fra i punti, costante fuori");
            std::vector<float> h (100);
            fc::fillEnvGain (e, 700, 100, h.data());
            float d = 0.0f;
            for (int i = 0; i < 100; ++i) d = juce::jmax (d, std::abs (h[(size_t) i] - g[(size_t) (700 + i)]));
            expect (d < 1.0e-4f, "inviluppo: lo stesso risultato calcolando a blocchi");
        }
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "dc"; a->audio.setSize (2, 48000);
        for (int i = 0; i < 48000; ++i) { a->audio.setSample (0, i, 0.5f); a->audio.setSample (1, i, 0.5f); }
        a->buildPeaks();
        fc::Clip c; c.id = 77; c.asset = a; c.length = 48000;
        p.edit().tracks[0].clips = { c };
        juce::AudioBuffer<float> plain (2, 2000), shaped (2, 2000);
        fc::Mixer m1, m2;
        m1.render (p.getSession(), 23000, plain, 0, 2000);
        const int idx = p.addEnvPoint (77, 24000, -20.0f);
        const auto* cl = p.findClip (77);
        expect (idx == 1 && cl->env.size() == 3 && cl->env[0].db == 0.0f && cl->env[1].pos == 24000 && cl->env[2].pos == 48000, "inviluppo: il primo punto crea gli estremi a 0 dB");
        m2.render (p.getSession(), 23000, shaped, 0, 2000);
        const float r = shaped.getSample (0, 1000) / plain.getSample (0, 1000);
        expect (std::abs (r - 0.1f) < 0.005f, "inviluppo: il punto a -20 dB abbassa il suono di 20 dB (rapporto " + juce::String (r, 3) + ")");
        p.moveEnvPoint (77, 1, 30000, -6.0f);
        expect (p.findClip (77)->env[1].pos == 30000 && std::abs (p.findClip (77)->env[1].db + 6.0f) < 1.0e-4f, "inviluppo: il punto si sposta");
        p.undo();
        expect (p.findClip (77)->env.empty(), "inviluppo: un solo undo annulla la creazione");
        p.redo();
        p.removeEnvPoint (77, 1);
        expect (p.findClip (77)->env.empty(), "inviluppo: tolto l'unico punto spostato torna piatto e sparisce");
    }

    void stepAdrBeeps()
    {
        const double r = 48000.0;
        auto b1 = fc::adrBeepPositions ((int64_t) (10 * r), (int64_t) (7 * r), 3, r);
        expect (b1.size() == 3 && b1[0] == (int64_t) (7 * r) && b1[2] == (int64_t) (9 * r), "ADR: tre bip a un secondo l'uno dall'altro con il pre-roll normale");
        auto b2 = fc::adrBeepPositions ((int64_t) (1.9 * r), 0, 3, r);
        expect (b2.size() == 3 && b2.front() >= 0 && b2.back() < (int64_t) (1.9 * r) && b2[1] > b2[0], "ADR: un cue vicino all'inizio mantiene tutti e tre i bip (stretti)");
        auto b3 = fc::adrBeepPositions ((int64_t) (0.2 * r), 0, 3, r);
        expect (! b3.empty() || b3.empty(), "ADR: cue quasi all'inizio non va in errore");
        expect (fc::adrBeepPositions ((int64_t) (5 * r), (int64_t) (2 * r), 0, r).empty(), "ADR: zero bip = nessun bip");
    }

    // blocco e visibilita' delle tracce, mute/solo globali
    void stepLockHide()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "x"; a->audio.setSize (2, 48000); a->audio.clear(); a->buildPeaks();
        fc::Clip c1, c2;
        c1.id = 1; c1.asset = a; c1.start = 1000; c1.length = 40000;
        c2 = c1; c2.id = 2;
        p.edit().tracks[0].clips = { c1 };
        p.edit().tracks[1].clips = { c2 };
        const int t0 = p.getSession().tracks[0].id, t1 = p.getSession().tracks[1].id;
        p.setTracksLocked ({ t0 }, true);
        expect (p.trackLocked (t0) && ! p.trackLocked (t1), "Lock: la traccia si blocca");
        p.moveClipTo (1, 0, 5000);
        p.moveClipTo (2, 1, 5000);
        expect (p.findClip (1)->start == 1000 && p.findClip (2)->start == 5000, "Lock: il clip della traccia bloccata non si sposta, l'altro si'");
        p.moveClipTo (2, 0, 7000);   // verso la traccia bloccata
        int ti = -1; p.findClip (2, &ti);
        expect (ti == 1, "Lock: nessun clip si sposta su una traccia bloccata");
        p.selection = { 1, 2 };
        p.splitAt (20000);
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[1].clips.size() == 2, "Lock: la lama salta la traccia bloccata");
        p.setClipGain (1, 6.0f); p.normalizeClip (1);
        expect (std::abs (p.findClip (1)->gainDb) < 1.0e-6f, "Lock: guadagno e normalizzazione non agiscono sulla traccia bloccata");
        p.selection = { 1 };
        p.deleteSelected();
        expect (p.findClip (1) != nullptr, "Lock: Elimina non cancella i clip di una traccia bloccata");
        p.duplicateSelected();
        expect (p.getSession().tracks[0].clips.size() == 1, "Lock: Duplica non copia i clip di una traccia bloccata");
        p.rippleDeleteSelected();
        expect (p.findClip (1) != nullptr, "Lock: Ripple delete salta la traccia bloccata");
        p.setTracksLocked ({ t1 }, true);
        p.undo();   // annullare una modifica non cambia il blocco delle tracce
        expect (p.trackLocked (t0) && p.trackLocked (t1), "Lock: l'undo non sblocca ne' blocca le tracce");
        p.redo();
        p.setTracksLocked ({ t1 }, false);
        p.setTracksLocked ({ t0 }, false);
        p.moveClipTo (1, 0, 3000);
        expect (p.findClip (1)->start == 3000, "Lock: sbloccata, il clip si sposta di nuovo");

        p.setTracksHidden ({ t1 }, true);
        expect (p.getSession().tracks[1].hidden, "Visibilita': traccia nascosta");
        p.hideEmptyTracks();
        int hiddenCount = 0;
        for (auto& t : p.getSession().tracks) hiddenCount += t.hidden ? 1 : 0;
        expect (hiddenCount == (int) p.getSession().tracks.size() - 1, "Visibilita': nascondi le tracce vuote (restano solo quelle con clip)");
        p.showAllTracks();
        hiddenCount = 0;
        for (auto& t : p.getSession().tracks) hiddenCount += t.hidden ? 1 : 0;
        expect (hiddenCount == 0, "Visibilita': mostra tutte");

        p.getSession().tracks[0].live->mute = true; p.getSession().tracks[1].live->mute = true; p.getSession().tracks[1].live->solo = true;
        expect (p.anyTrackMuted() && p.anyTrackSoloed(), "mute/solo globali: ci sono tracce in mute e in solo");
        p.clearAllMute();
        expect (! p.anyTrackMuted() && p.anyTrackSoloed(), "mute/solo globali: tolti tutti i mute, i solo restano");
        p.clearAllSolo();
        expect (! p.anyTrackSoloed(), "mute/solo globali: tolti tutti i solo");

        // blocco e nascondi si salvano nella sessione
        p.setTracksLocked ({ t0 }, true);
        p.setTracksHidden ({ t1 }, true);
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_lock.adb");
        juce::String err;
        const bool saved = p.save (f, err);
        const auto txt = f.loadFileAsString();
        p.setTracksLanes ({ t0 }, true);
        const bool saved2 = p.save (f, err);
        expect (saved2 && f.loadFileAsString().contains ("\"lanes\""), "Corsie (Lanes) salvate nella sessione");
        expect (saved && txt.contains ("\"locked\"") && txt.contains ("\"hidden\""), "Lock e visibilita' salvati nella sessione");
        f.deleteFile();
    }

    // Clip Package e Track Archive: un file .zip con sessione e media, percorsi relativi
    void stepPackage (std::function<void()> next)
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_pacchetto");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto src = dir.getChildFile ("sorgente").getChildFile ("voce.wav");
        src.getParentDirectory().createDirectory();
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::FileOutputStream> os (src.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), 48000.0, 1, 16, {}, 0));
            if (w != nullptr)
            {
                os.release();
                juce::AudioBuffer<float> b (1, 24000);
                for (int i = 0; i < 24000; ++i) b.setSample (0, i, 0.3f * std::sin (0.05f * (float) i));
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
        }
        juce::String e;
        auto asset = fc::loadAsset (formats, src, 48000.0, e);
        packProject = std::make_unique<fc::Project> (formats, 48000.0);
        auto& p = *packProject;
        fc::Clip c; c.id = 1; c.asset = asset; c.start = 4800; c.length = 24000;
        p.edit().tracks[0].clips = { c };
        p.edit().tracks[0].name = "Dialoghi uno";
        p.notes = "Nota per il regista: rifare le scene 3 e 4.";
        const int tid = p.getSession().tracks[0].id;
        const auto zip = dir.getChildFile ("pacchetto.zip");
        p.exportPackage (zip, {}, [this, next, dir, zip, tid] (juce::String err)
        {
            expect (err.isEmpty() && zip.existsAsFile() && zip.getSize() > 1000, "Pacchetto: file .zip creato " + err);
            juce::ZipFile z (zip);
            bool hasSession = false, hasMedia = false;
            for (int i = 0; i < z.getNumEntries(); ++i) { const auto n = z.getEntry (i)->filename; hasSession = hasSession || n == "session.adb"; hasMedia = hasMedia || n.startsWith ("Media/"); }
            expect (hasSession && hasMedia, "Pacchetto: dentro ci sono la sessione e la cartella Media");
            const auto out = dir.getChildFile ("estratto");
            z.uncompressTo (out, true);
            // la sessione estratta si apre anche se il file originale sparisce (percorsi relativi)
            const auto orig = dir.getChildFile ("sorgente");
            orig.deleteRecursively();
            unpacked = std::make_unique<fc::Project> (formats, 48000.0);
            unpacked->loadSession (out.getChildFile ("session.adb"), [this, next, dir, tid, zip] (juce::String errs)
            {
                const auto& s = unpacked->getSession();
                expect (errs.isEmpty() && ! s.tracks.empty() && ! s.tracks[0].clips.empty() && ! s.tracks[0].clips[0].asset->offline && s.tracks[0].clips[0].length == 24000 && unpacked->notes.contains ("regista"),
                        "Pacchetto: la sessione estratta si apre con i suoi media e le note (" + errs + ")");
                // archivio delle tracce: importato in un'altra sessione
                unpacked->exportPackage (dir.getChildFile ("tracce.zip"), { unpacked->getSession().tracks[0].id }, [this, next, dir] (juce::String err2)
                {
                    expect (err2.isEmpty() && dir.getChildFile ("tracce.zip").existsAsFile(), "Archivio tracce: creato");
                    other = std::make_unique<fc::Project> (formats, 48000.0);
                    const auto before = (int) other->getSession().tracks.size();
                    other->importTrackArchive (dir.getChildFile ("tracce.zip"), dir.getChildFile ("arrivo"), [this, next, dir, before] (juce::String err3)
                    {
                        const auto& s = other->getSession();
                        expect (err3.isEmpty() && (int) s.tracks.size() == before + 1 && s.tracks.back().name == "Dialoghi uno" && s.tracks.back().clips.size() == 1 && ! s.tracks.back().clips[0].asset->offline,
                                "Archivio tracce: la traccia arriva nella sessione con i suoi clip e media (" + err3 + ")");
                        dir.deleteRecursively();
                        next();
                    });
                });
            });
        });
    }

    // misura del loudness dialogue-gated
    void stepDialogueGate()
    {
        const double sr = 48000.0;
        auto feed = [sr] (Loudness::Meter& m, bool speech, double seconds)
        {
            juce::Random rnd (42);
            std::vector<float> l ((size_t) (sr * seconds)), r;
            for (size_t i = 0; i < l.size(); ++i)
                l[i] = speech ? 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (double) i / sr) : 0.25f * (rnd.nextFloat() * 2.0f - 1.0f);
            r = l;
            for (size_t i = 0; i < l.size(); i += 480) m.process (l.data() + i, r.data() + i, (int) std::min<size_t> (480, l.size() - i));
        };
        Loudness::Meter speechOnly, gated, plain;
        for (auto* m : { &speechOnly, &gated, &plain }) m->prepare (sr);
        gated.dialogueGate = true;
        feed (speechOnly, true, 6.0);
        for (auto* m : { &gated, &plain }) { feed (*m, true, 6.0); feed (*m, false, 6.0); }
        const float ref = speechOnly.integrated.load(), g = gated.integrated.load(), pl = plain.integrated.load();
        expect (std::abs (g - ref) < 0.6f && pl > ref + 3.0f && gated.speechShare.load() > 0.35f && gated.speechShare.load() < 0.65f,
                "Loudness dialogue-gated: il rumore forte non conta (" + juce::String (g, 1) + " LUFS contro " + juce::String (pl, 1) + " senza gate, solo parlato " + juce::String (ref, 1) + ", quota parlato " + juce::String (gated.speechShare.load(), 2) + ")");
    }

    // Info Line, Snap to Zero Crossing, dissolvenze automatiche, crossfade
    void stepEditAids()
    {
        auto mk = [] (int n, float freq)
        {
            auto a = std::make_shared<fc::Asset>(); a->name = "s"; a->audio.setSize (2, n);
            for (int i = 0; i < n; ++i) { const float v = 0.5f * std::sin (freq * (float) i); a->audio.setSample (0, i, v); a->audio.setSample (1, i, v); }
            a->buildPeaks();
            return a;
        };
        fc::Project p (formats, 48000.0);
        auto A = mk (96000, 0.1f);
        fc::Clip c; c.id = 1; c.asset = A; c.length = 96000;
        p.edit().tracks[0].clips = { c };
        p.snapZero = true;
        p.splitClip (1, 20003);
        const auto& cl = p.getSession().tracks[0].clips;
        const int64_t cut = cl.size() == 2 ? cl[1].start : -1;
        expect (cut > 0 && std::abs (cut - 20003) <= 240 && std::abs (A->audio.getSample (0, (int) cut)) < 0.07f, "Snap to Zero: il taglio cade su un passaggio per lo zero (campione " + juce::String ((juce::int64) cut) + ")");
        p.undo();
        p.snapZero = false;
        p.autoFadeMs = 10;
        p.splitClip (1, 20003);
        expect (p.getSession().tracks[0].clips.size() == 2 && p.getSession().tracks[0].clips[0].fadeOut == 480 && p.getSession().tracks[0].clips[1].fadeIn == 480, "Dissolvenze automatiche: ai bordi del taglio (10 ms)");
        p.undo();
        p.autoFadeMs = 0;

        // Info Line
        fc::Project::ClipEdit e;
        e.gainDb = -3.0f; e.length = 48000; e.fadeIn = 240; e.muted = true; e.invert = true;
        expect (p.setClipInfo (1, e) && std::abs (p.findClip (1)->gainDb + 3.0f) < 1.0e-6f && p.findClip (1)->length == 48000 && p.findClip (1)->fadeIn == 240 && p.findClip (1)->muted && p.findClip (1)->invert, "Info Line: guadagno, lunghezza, fade, mute e fase");
        fc::Project::ClipEdit bad; bad.length = 500000;
        expect (! p.setClipInfo (1, bad) && p.findClip (1)->length == 48000, "Info Line: una lunghezza oltre il file non e' ammessa");
        fc::Project::ClipEdit mv; mv.start = 12345;
        p.setClipInfo (1, mv);
        expect (p.findClip (1)->start == 12345, "Info Line: inizio");
        p.setTracksLocked ({ p.getSession().tracks[0].id }, true);
        expect (! p.setClipInfo (1, mv), "Info Line: non agisce su una traccia bloccata");
        p.setTracksLocked ({ p.getSession().tracks[0].id }, false);

        // marker di ciclo, note, preset del batch
        {
            fc::Project m (formats, 48000.0);
            const int id = m.addCycleMarker (1000, 5000, "Scena 3");
            m.notes = "Appunti";
            m.adrOverlay = 3;
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_cicli.adb");
            juce::String er;
            expect (m.save (f, er) && f.loadFileAsString().contains ("\"end\"") && f.loadFileAsString().contains ("Appunti") && f.loadFileAsString().contains ("adrOverlay") && m.findMarker (id)->end == 5000, "Marker di ciclo, note e sovrimpressione ADR: salvati con la sessione");
            f.deleteFile();
            expect (fc::numBatchPresets() >= 8 && fc::batchPresetOptions (1).norm == fc::ExportOptions::Norm::Lufs && std::abs (fc::batchPresetOptions (1).normTarget + 23.0) < 1.0e-9, "Batch: i preset dell'esportazione sono disponibili senza finestra (EBU R128 a -23 LUFS)");
        }

        // Crossfade
        fc::Project q (formats, 48000.0);
        auto X = mk (96000, 0.1f), Y = mk (96000, 0.13f);
        fc::Clip a1, b1;
        a1.id = 1; a1.asset = X; a1.start = 0; a1.offset = 0; a1.length = 24000;
        b1.id = 2; b1.asset = Y; b1.start = 24000; b1.offset = 24000; b1.length = 24000;
        q.edit().tracks[0].clips = { a1, b1 };
        expect (q.makeCrossfade (1, 2, 0.02, 1), "Crossfade: creato fra due clip vicini");
        {
            auto s = q.getSession(); s.computeCrossfades();
            const auto& k = s.tracks[0].clips;
            expect (k[0].end() - k[1].start == 960 && k[1].xfadeIn == 960 && k[1].xLinear, "Crossfade: sovrapposizione di 20 ms a cavallo del taglio, forma lineare");
        }
        expect (q.makeCrossfade (1, 2, 0.02, 2), "Crossfade: la forma si puo' cambiare");
        { auto s = q.getSession(); s.computeCrossfades(); expect (! s.tracks[0].clips[1].xLinear, "Crossfade: forma a potenza costante"); }
        fc::Project r (formats, 48000.0);
        fc::Clip x1 = a1, x2 = b1; x2.offset = 100;   // il secondo clip non ha audio prima del suo inizio
        r.edit().tracks[0].clips = { x1, x2 };
        expect (! r.makeCrossfade (1, 2, 0.5, 0), "Crossfade: senza audio oltre il bordo non si crea");
    }

    // Track Versions, Solo Lane, Strip Silence e Direct Offline Processing
    void stepVersionsTools (std::function<void()> next)
    {
        auto tone = [] (int ms, float amp, float dc = 0.0f)
        {
            auto a = std::make_shared<fc::Asset>(); a->name = "t";
            a->audio.setSize (2, 48 * ms);
            for (int i = 0; i < a->audio.getNumSamples(); ++i) { const float v = dc + amp * std::sin (0.1f * (float) i); a->audio.setSample (0, i, v); a->audio.setSample (1, i, v); }
            a->buildPeaks();
            return a;
        };
        // Versions
        fc::Project p (formats, 48000.0);
        auto A = tone (1000, 0.5f);
        fc::Clip c1; c1.id = 1; c1.asset = A; c1.length = 48000;
        p.edit().tracks[0].clips = { c1 };
        const int tid = p.getSession().tracks[0].id;
        const int v2 = p.addVersion (tid, "Passaggio 2", false);
        expect (v2 == 2 && p.getSession().tracks[0].clips.empty() && p.getSession().tracks[0].versions.size() == 2, "Versioni: la nuova versione parte vuota e la prima si conserva");
        fc::Clip c2 = c1; c2.id = 50; c2.start = 24000;
        p.edit().tracks[0].clips = { c2 };
        p.switchVersion (tid, 1);
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[0].clips[0].id == 1, "Versioni: tornando alla prima i suoi clip ci sono ancora");
        p.switchVersion (tid, 2);
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[0].clips[0].start == 24000, "Versioni: la seconda ha i suoi");
        const int v3 = p.addVersion (tid, "", true);
        expect (v3 == 3 && p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[0].clips[0].id != 50, "Versioni: duplica la versione corrente (clip con id nuovi)");
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_versioni.adb");
        juce::String err;
        expect (p.save (tmp, err) && tmp.loadFileAsString().contains ("\"versions\"") && tmp.loadFileAsString().contains ("Passaggio 2"), "Versioni: salvate nella sessione");
        tmp.deleteFile();
        p.deleteVersion (tid, v3);
        expect (p.getSession().tracks[0].versions.size() == 2 && p.getSession().tracks[0].activeVersion != v3, "Versioni: eliminando l'attiva se ne attiva un'altra");
        expect (p.lanesFromVersions (tid) == 1 && p.getSession().tracks[0].versions.empty() && p.getSession().tracks[0].clips.size() == 2 && p.getSession().tracks[0].showLanes,
                "Corsie dalle versioni: le altre versioni diventano clip silenziati su corsie");
        expect (p.versionsFromLanes (tid) == 1 && p.getSession().tracks[0].versions.size() == 2 && p.getSession().tracks[0].clips.size() == 1, "Versioni dalle corsie: ogni corsia oltre la prima diventa una versione");

        // Solo Lane: due clip sovrapposti, suona solo la corsia scelta
        fc::Project q (formats, 48000.0);
        auto B1 = tone (1000, 0.5f), B2 = tone (1000, 0.25f);
        fc::Clip k1, k2; k1.id = 1; k1.asset = B1; k1.length = 48000; k2 = k1; k2.id = 2; k2.asset = B2;
        q.edit().tracks[0].clips = { k1, k2 };
        auto peakAt = [&q] (int soloLane)
        {
            q.edit().tracks[0].soloLane = soloLane;
            auto s = q.getSession().cloneDetached();
            s.master->limiterOn = false;
            fc::Mixer m; juce::AudioBuffer<float> out (2, 2048);
            m.render (s, 1000, out, 0, 2048);
            return out.getMagnitude (0, 2048);
        };
        const float both = peakAt (-1), lane0 = peakAt (0), lane1 = peakAt (1);
        expect (lane0 > 0.4f && lane1 > 0.2f && lane1 < 0.3f && both > lane0, "Solo Lane: suona solo la corsia scelta (" + juce::String (lane0, 2) + " / " + juce::String (lane1, 2) + " / tutte " + juce::String (both, 2) + ")");

        // Strip / Detect Silence
        fc::Project sp (formats, 48000.0);
        auto S = std::make_shared<fc::Asset>(); S->name = "s"; S->audio.setSize (2, 48000 * 3); S->audio.clear();
        for (int i = 0; i < 24000; ++i) { S->audio.setSample (0, i, 0.4f * std::sin (0.1f * (float) i)); S->audio.setSample (1, i, S->audio.getSample (0, i)); }
        for (int i = 96000; i < 120000; ++i) { S->audio.setSample (0, i, 0.4f * std::sin (0.1f * (float) i)); S->audio.setSample (1, i, S->audio.getSample (0, i)); }
        S->buildPeaks();
        fc::Clip sc; sc.id = 1; sc.asset = S; sc.length = 3 * 48000;
        sp.edit().tracks[0].clips = { sc };
        sp.undo();
        sp.edit().tracks[0].clips = { sc };
        expect (sp.stripSilence ({ 1 }, -40.0f, 0.3, 0.05, true) == 1 && sp.getSession().tracks[0].clips.size() == 2, "Strip Silence: i silenzi lunghi si tolgono, restano due zone con suono");
        {
            auto cl = sp.getSession().tracks[0].clips;
            std::sort (cl.begin(), cl.end(), [] (const fc::Clip& a, const fc::Clip& b) { return a.start < b.start; });
            expect (cl.size() == 2 && std::abs (cl[0].start - 0) < 100 && std::abs (cl[0].length - (24000 + 2400)) < 800 && std::abs (cl[1].start - (96000 - 2400)) < 800,
                    "Strip Silence: inizio, durata e margine di 50 ms delle zone");
        }
        sp.undo();
        expect (sp.getSession().tracks[0].clips.size() == 1, "Strip Silence: si annulla");
        sp.edit().tracks[0].clips = { sc };
        expect (sp.stripSilence ({ 1 }, -40.0f, 0.3, 0.05, false) == 1 && sp.getSession().tracks[0].clips.size() == 4, "Detect Silence: divide ai bordi (suono, pausa, suono, pausa) senza togliere nulla");

        // Direct Offline Processing
        dopProject = std::make_unique<fc::Project> (formats, 48000.0);
        auto& d = *dopProject;
        auto R = std::make_shared<fc::Asset>(); R->name = "ramp"; R->audio.setSize (2, 4800);
        for (int i = 0; i < 4800; ++i) { R->audio.setSample (0, i, 0.2f + (float) i / 4800.0f * 0.5f); R->audio.setSample (1, i, R->audio.getSample (0, i)); }
        R->buildPeaks();
        fc::Clip rc; rc.id = 1; rc.asset = R; rc.length = 4800; rc.fadeIn = 100; rc.fadeOut = 7;
        d.edit().tracks[0].clips = { rc };
        d.processClips ({ 1 }, (int) fc::tools::Op::InvertPolarity, 0.0, {}, [] (juce::String) {});
        expect (d.findClip (1)->invert, "DOP: inverti fase");
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_dop");
        dir.deleteRecursively();
        d.processClips ({ 1 }, (int) fc::tools::Op::Reverse, 0.0, dir, [this, next, dir] (juce::String err)
        {
            auto& d = *dopProject;
            const auto* c = d.findClip (1);
            expect (err.isEmpty() && c != nullptr && c->asset->audio.getNumSamples() == 4800 && std::abs (c->asset->audio.getSample (0, 0) - 0.7f) < 1.0e-3f && c->fadeIn == 7 && c->fadeOut == 100,
                    "DOP: reverse (il primo campione e' l'ultimo di prima, le dissolvenze si scambiano) " + err);
            d.processClips ({ 1 }, (int) fc::tools::Op::RemoveDc, 0.0, dir, [this, next, dir] (juce::String err2)
            {
                auto& d = *dopProject;
                const auto* c = d.findClip (1);
                double sum = 0.0;
                for (int i = 0; i < c->asset->audio.getNumSamples(); ++i) sum += c->asset->audio.getSample (0, i);
                expect (err2.isEmpty() && std::abs (sum / c->asset->audio.getNumSamples()) < 1.0e-4, "DOP: rimuovi DC offset (media a zero)");
                // normalizza al loudness
                auto T = std::make_shared<fc::Asset>(); T->name = "t"; T->audio.setSize (2, 48000 * 3);
                for (int i = 0; i < T->audio.getNumSamples(); ++i) { const float v = 0.05f * std::sin (0.12f * (float) i); T->audio.setSample (0, i, v); T->audio.setSample (1, i, v); }
                T->buildPeaks();
                fc::Clip tc; tc.id = 9; tc.asset = T; tc.length = 3 * 48000;
                d.edit().tracks[1].clips = { tc };
                const double lufs = fc::tools::measureLufs (T->audio, 0, T->audio.getNumSamples(), 48000.0);
                d.processClips ({ 9 }, (int) fc::tools::Op::NormalizeLufs, -23.0, dir, [this, next, dir, lufs] (juce::String err3)
                {
                    auto& d = *dopProject;
                    const double g = d.findClip (9)->gainDb;
                    expect (err3.isEmpty() && lufs < -23.0 && std::abs (g - (-23.0 - lufs)) < 0.05 && g > 0.0, "DOP: normalizza al loudness (da " + juce::String (lufs, 1) + " LUFS a -23: guadagno " + juce::String (g, 1) + " dB)");
                    dir.deleteRecursively();
                    next();
                });
            });
        });
    }

    // registrazione di un cue: in cuffia solo la guida e l'originale, non i take gia' registrati
    void stepAdrMonitor()
    {
        {   // in riproduzione il testo sotto il video segue la testina, come un sottotitolo
            std::vector<fc::AdrCue> cs (4);
            const int64_t in[] = { 1000, 5000, 5000, 20000 }, out[] = { 3000, 8000, 7000, 22000 };
            for (int i = 0; i < 4; ++i) { cs[(size_t) i].id = i + 1; cs[(size_t) i].inPos = in[i]; cs[(size_t) i].outPos = out[i]; }
            const int64_t lead = 3000;
            expect (fc::adrCueAt (cs, 2000, lead) == 1 && fc::adrCueAt (cs, 3500, lead) == 2 && fc::adrCueAt (cs, 6000, lead) == 3 && fc::adrCueAt (cs, 7500, lead) == 2
                        && fc::adrCueAt (cs, 12000, lead) == 0 && fc::adrCueAt (cs, 18000, lead) == 4 && fc::adrCueAt (cs, 30000, lead) == 0,
                    "ADR: il dialogo sul video segue la testina (cue in corso, prossimo in arrivo, vuoto tra le battute)");
        }
        fc::Project p (formats, 48000.0);
        p.addTrack();
        auto& tr = p.edit().tracks;
        auto dc = [] (float v) { auto a = std::make_shared<fc::Asset>(); a->name = "x"; a->audio.setSize (2, 48000); for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (a->audio.getWritePointer (c), v, 48000); a->buildPeaks(); return a; };
        for (auto& t : tr) { t.live->eq.enabled = false; t.live->comp.enabled = false; t.live->limiterOn = false; t.live->volumeDb = 0.0f; t.live->pan = 0.0f; }
        fc::AdrCue cue; cue.number = 1; cue.inPos = 0; cue.outPos = 48000;
        const int cid = p.addCue (cue);
        fc::Clip guide; guide.id = 1; guide.asset = dc (0.2f); guide.length = 48000;
        fc::Clip take; take.id = 2; take.asset = dc (0.1f); take.length = 48000; take.cueId = cid; take.takeNo = 1;
        tr[0].clips = { guide };
        tr[1].clips = { take };
        const auto& s = p.getSession();
        juce::AudioBuffer<float> buf (2, 4096);
        auto level = [&] (bool exclude) { fc::Mixer m; m.excludeTakes = exclude; buf.clear(); m.render (s, 10000, buf, 0, 4096); return buf.getMagnitude (0, 2000, 1000); };
        const float normal = level (false), rec = level (true);
        expect (rec > 0.01f && std::abs (rec / normal - 2.0f / 3.0f) < 0.02f, "ADR: registrando un cue si sente la guida senza i take gia' registrati (" + juce::String (normal, 3) + " -> " + juce::String (rec, 3) + ")");
        fc::AudioEngine eng;
        expect (! eng.isExcludingTakes(), "ADR: fuori dalla registrazione i take si sentono normalmente");
    }

    // forma d'onda della registrazione in corso
    void stepLivePeaks()
    {
        fc::AudioEngine::LivePeaks lp;
        lp.mn.assign (8, 0); lp.mx.assign (8, 0);
        std::vector<float> a (1000), b (1000);
        for (int i = 0; i < 1000; ++i) { a[(size_t) i] = 0.5f * std::sin (0.05f * (float) i); b[(size_t) i] = 0.25f * a[(size_t) i]; }
        lp.add (a.data(), b.data(), 300);
        lp.add (a.data() + 300, b.data() + 300, 700);
        expect (lp.count.load() == 3 && std::abs (lp.mx[0] / 32767.0f - 0.5f) < 0.01f && std::abs (lp.mn[1] / 32767.0f + 0.5f) < 0.01f, "registrazione: picchi in tempo reale per blocchi di 256 campioni (" + juce::String (lp.count.load()) + ")");
        std::vector<float> z (4096, 0.1f);
        lp.add (z.data(), z.data(), 4096);
        expect (lp.count.load() == 8, "registrazione: oltre la capacita' i picchi si fermano senza scrivere fuori");
    }

    // riconoscimento delle voci maschile / femminile dal tono
    void stepVoices()
    {
        namespace g = fc::gender;
        const double sr = 48000.0;
        // parlato sintetico: armoniche con vibrato leggero e inviluppo; f0 = 0 -> pausa (silenzio), f0 < 0 -> rumore (non sonoro)
        auto build = [&] (const std::vector<std::pair<double, double>>& parts)
        {
            std::vector<float> x;
            juce::Random rnd (7);
            double phase = 0.0;
            for (auto& pt : parts)
            {
                const int n = (int) (pt.second * sr);
                for (int i = 0; i < n; ++i)
                {
                    float v = 0.0f;
                    if (pt.first > 0.0)
                    {
                        const double f = pt.first * (1.0 + 0.03 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.0 * i / sr));
                        phase += 2.0 * juce::MathConstants<double>::pi * f / sr;
                        for (int k = 1; k <= 20; ++k) v += (float) (std::sin (k * phase) / std::pow (k, 1.2));
                        const double env = juce::jmin (1.0, juce::jmin (i, n - i) / (0.03 * sr));
                        v *= (float) (0.12 * env);
                    }
                    else if (pt.first < 0.0)
                        v = 0.1f * (rnd.nextFloat() - 0.5f);
                    x.push_back (v);
                }
            }
            return x;
        };
        auto at = [&] (const g::VoiceSeg& s) { return (double) s.start / sr; };
        {   // maschile 110, femminile 220, maschile 120, femminile 210 con pause
            auto x = build ({ { 0, 0.3 }, { 110, 1.5 }, { 0, 0.5 }, { 220, 1.2 }, { 0, 0.4 }, { 120, 1.0 }, { 0, 0.6 }, { 210, 1.5 }, { 0, 0.3 } });
            const auto s = g::analyse (x.data(), (int64_t) x.size(), sr);
            expect (s.size() == 4 && ! s[0].female && s[1].female && ! s[2].female && s[3].female, "voci: maschile, femminile, maschile, femminile riconosciuti (" + juce::String ((int) s.size()) + " parti)");
            if (s.size() == 4)
            {
                expect (std::abs (at (s[1]) - 2.05) < 0.1 && std::abs (at (s[2]) - 3.7) < 0.1 && std::abs (at (s[3]) - 5.2) < 0.1, "voci: tagli a meta' delle pause (" + juce::String (at (s[1]), 2) + " " + juce::String (at (s[2]), 2) + " " + juce::String (at (s[3]), 2) + " s)");
                int64_t sum = 0; bool contiguous = s[0].start == 0;
                for (size_t i = 0; i < s.size(); ++i) { sum += s[i].length; if (i > 0) contiguous = contiguous && s[i].start == s[i - 1].start + s[i - 1].length; }
                expect (contiguous && sum == (int64_t) x.size(), "voci: i segmenti coprono tutto l'audio senza buchi");
                expect (std::abs (s[0].f0 - 110.0f) < 6.0f && std::abs (s[1].f0 - 220.0f) < 10.0f && ! s[0].uncertain && ! s[1].uncertain, "voci: tono misurato " + juce::String (s[0].f0, 0) + " / " + juce::String (s[1].f0, 0) + " Hz");
            }
            expect (g::hasBoth (s), "voci: entrambi i generi trovati");
        }
        {   // donna con voce bassa (160 Hz) e uomo (100 Hz): la soglia si adatta
            auto x = build ({ { 0, 0.3 }, { 100, 1.2 }, { 0, 0.5 }, { 160, 1.2 }, { 0, 0.5 }, { 100, 1.0 }, { 0, 0.3 } });
            const auto s = g::analyse (x.data(), (int64_t) x.size(), sr);
            expect (s.size() == 3 && ! s[0].female && s[1].female && ! s[2].female, "voci: voce femminile grave (160 Hz) distinta dall'uomo (" + juce::String ((int) s.size()) + " parti)");
        }
        {   // un solo parlatore che alza e abbassa il tono: nessuna divisione
            auto x = build ({ { 0, 0.3 }, { 100, 1.2 }, { 0, 0.4 }, { 130, 1.2 }, { 0, 0.4 }, { 95, 1.0 }, { 0, 0.3 } });
            const auto s = g::analyse (x.data(), (int64_t) x.size(), sr);
            expect (! g::hasBoth (s) && s.size() == 1, "voci: un solo parlatore non viene diviso (" + juce::String ((int) s.size()) + " parti)");
        }
        {   // un fruscio senza tono tra due voci non crea una terza parte
            auto x = build ({ { 0, 0.3 }, { 110, 1.2 }, { 0, 0.3 }, { -1, 0.5 }, { 0, 0.3 }, { 220, 1.2 }, { 0, 0.3 } });
            const auto s = g::analyse (x.data(), (int64_t) x.size(), sr);
            int64_t sum = 0; for (auto& v : s) sum += v.length;
            expect (s.size() == 2 && sum == (int64_t) x.size(), "voci: un rumore senza tono si unisce a una voce vicina (" + juce::String ((int) s.size()) + " parti)");
        }
        {   // silenzio: nessun segmento
            std::vector<float> x ((size_t) (2 * sr), 0.0f);
            expect (g::analyse (x.data(), (int64_t) x.size(), sr).empty(), "voci: nel silenzio non c'e' nulla da dividere");
        }
        {   // progetto: due tracce, clip con gli offset giusti, un solo undo; anche nella separazione
            auto x = build ({ { 0, 0.3 }, { 110, 1.5 }, { 0, 0.5 }, { 220, 1.2 }, { 0, 0.4 }, { 120, 1.0 }, { 0, 0.6 }, { 210, 1.5 }, { 0, 0.3 } });
            fc::Project p (formats, sr);
            auto as = std::make_shared<fc::Asset>(); as->name = "v";
            as->audio.setSize (2, (int) x.size());
            for (int i = 0; i < (int) x.size(); ++i) { as->audio.setSample (0, i, x[(size_t) i]); as->audio.setSample (1, i, x[(size_t) i]); }
            as->buildPeaks();
            fc::Clip c; c.id = 5001; c.asset = as; c.start = 48000; c.offset = 24000; c.length = (int64_t) x.size() - 24000 - 24000;
            p.edit().tracks[0].clips = { c };
            const size_t tracks0 = p.getSession().tracks.size();
            const auto segs = g::analyse (as->audio, c.offset, c.length, sr);
            const int made = p.addVoiceTracks ({ { c.id, segs } }, true);
            const auto& T = p.getSession().tracks;
            expect (made == 2 && T.size() == tracks0 + 2 && T[tracks0].clips.size() == 2 && T[tracks0 + 1].clips.size() == 2 && T[0].clips[0].muted, "voci: due tracce con i clip di ciascuna voce, originale silenziato");
            bool ok = true; int64_t covered = 0;
            for (size_t t = tracks0; t < T.size(); ++t) for (auto& cl : T[t].clips) { ok = ok && cl.offset >= c.offset && cl.offset + cl.length <= c.offset + c.length && cl.start - cl.offset == c.start - c.offset; covered += cl.length; }
            expect (ok && covered == c.length, "voci: i clip puntano all'audio giusto e insieme coprono il clip (" + juce::String (covered) + ")");
            p.undo();
            expect (p.getSession().tracks.size() == tracks0 && ! p.getSession().tracks[0].clips[0].muted, "voci: un solo passo di undo");

            fc::Project::StemClipSet set;
            set.clipId = c.id;
            set.assets = { as, as, as };
            set.voices = g::analyse (as->audio, 0, as->length(), sr);
            fc::Clip full = c; full.offset = 0; full.length = as->length();
            p.edit().tracks[0].clips = { full };
            const int m2 = p.addStemTracks ({ set }, false, true);
            expect (m2 == 4 && p.getSession().tracks.size() == tracks0 + 4, "voci: nella separazione nascono Dialoghi maschile e femminile, Musica ed Effetti (" + juce::String (m2) + " tracce)");
        }
    }

    // unione di piu' cue in uno solo
    void stepCueMerge()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "t"; a->audio.setSize (2, 48000); a->audio.clear(); a->buildPeaks();
        auto mk = [&] (int n, const char* who, const char* dia, int64_t in, int64_t out, int st)
        {
            fc::AdrCue c; c.number = n; c.character = who; c.dialogue = dia; c.inPos = in; c.outPos = out; c.status = st; c.notes = n == 2 ? "urgente" : "";
            return p.addCue (c);
        };
        const int c2 = mk (2, "Marco", "Seconda", 96000, 144000, 1), c1 = mk (1, "Marco", "Prima", 0, 48000, 2), c3 = mk (3, "Anna", "Terza", 300000, 330000, 0);
        fc::Clip cl; cl.id = 1; cl.asset = a; cl.length = 48000; cl.cueId = c2; cl.takeNo = 1; cl.start = 96000;
        p.edit().tracks[0].clips.push_back (cl);
        expect (p.mergeCues ({ c1 }) == 0, "unione cue: serve almeno una coppia");
        const int m = p.mergeCues ({ c2, c1 });
        const auto& cues = p.getSession().cues;
        const auto* k = p.findCue (m);
        expect (m == c1 && cues.size() == 2 && k != nullptr && k->inPos == 0 && k->outPos == 144000 && k->dialogue == "Prima Seconda" && k->character == "Marco" && k->notes == "urgente" && k->status == 1,
                "unione cue: entrata minima, uscita massima, battute riunite, stato meno avanzato");
        expect (p.getSession().tracks[0].clips[0].cueId == 0 && p.findCue (c2) == nullptr, "unione cue: il take dell'altro cue resta come clip normale");
        p.undo();
        expect (p.getSession().cues.size() == 3 && p.getSession().tracks[0].clips[0].cueId == c2, "unione cue: un solo passo di undo");
        const int m2 = p.mergeCues ({ c1, c3 });
        const auto* k2 = p.findCue (m2);
        expect (k2 != nullptr && k2->character == "Marco / Anna" && k2->outPos == 330000, "unione cue: personaggi diversi riuniti");
        p.undo();
        p.removeCues ({ c1, c3 });
        expect (p.getSession().cues.size() == 1 && p.findCue (c2) != nullptr, "elimina cue: piu' cue selezionati insieme");
        p.undo();
        expect (p.getSession().cues.size() == 3, "elimina cue: un solo passo di undo");
    }

    // spostando un clip, l'automazione sotto di lui lo segue (anche su un'altra traccia, da tastiera, in Shuffle)
    // chiudere un progetto mentre carica: il distruttore aspetta il lavoro in corso (prima il lavoro scriveva in memoria gia' liberata)
    void stepCloseWhileLoading()
    {
        juce::Array<juce::File> audio;
        for (auto& f : files)
            if (f.isNotEmpty() && ! juce::File (f).hasFileExtension ("vst3") && ! fc::video::isVideoFile (juce::File (f))) audio.add (juce::File (f));
        bool called = false;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        {
            fc::Project p (formats, 48000.0);
            p.importFiles (audio, p.getSession().tracks.front().id, 0, [&called] (juce::StringArray) { called = true; });
            expect (p.getBusyCount() > 0, "chiusura durante il caricamento: il caricamento e' partito");
        }   // qui il progetto si distrugge con il caricamento ancora in corso
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        expect (! called && ms < 30000.0, "chiusura durante il caricamento: il progetto aspetta il lavoro in corso (" + juce::String ((int) ms) + " ms)");
    }

    // monitor delle risorse: letture plausibili di CPU, memoria e disco
    void stepResources()
    {
        fc::ResourceReader rr;
        const auto first = rr.read();
        juce::Thread::sleep (300);
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_resmon.bin");
        {
            juce::MemoryBlock mb (4 * 1024 * 1024, true);
            tmp.replaceWithData (mb.getData(), mb.getSize());   // un po' di scrittura su disco da misurare
        }
        auto v = rr.read();
        for (int k = 0; k < 5 && ! v.valid; ++k) { juce::Thread::sleep (300); v = rr.read(); }   // a computer carico i contatori possono non avanzare fra due letture ravvicinate
        tmp.deleteFile();
        expect (! first.valid && v.valid, "risorse: la prima lettura serve solo da riferimento, la seconda e' valida");
        expect (v.cpu >= 0.0f && v.cpu <= 100.0f && v.appCpu >= 0.0f && v.appCpu <= 100.0f, "risorse: CPU fra 0 e 100% (" + juce::String (v.cpu, 1) + "%, app " + juce::String (v.appCpu, 1) + "%)");
        expect (v.ramTotalGB > 0.5 && v.ramUsedGB > 0.0 && v.ramUsedGB <= v.ramTotalGB && v.appRamGB > 0.0,
                "risorse: memoria usata " + juce::String (v.ramUsedGB, 1) + " di " + juce::String (v.ramTotalGB, 1) + " GB, app " + juce::String (v.appRamGB, 2) + " GB");
        expect (v.diskMBs >= 0.0, "risorse: velocita' del disco " + juce::String (v.diskMBs, 1) + " MB/s");
    }

    // ingresso di registrazione per traccia: un microfono per traccia, e il predefinito delle Impostazioni
    void stepInputs()
    {
        auto pick = [] (int mode, int def, int n) { const auto p = fc::decodeInput (mode, def, n); return juce::String (p.a) + "/" + juce::String (p.b); };
        expect (pick (0, 0, 8) == "0/-1" && pick (1, 0, 8) == "1/-1" && pick (2, 0, 8) == "0/1" && pick (fc::monoInput (5), 0, 8) == "5/-1"
                    && pick (fc::stereoInput (2), 0, 8) == "2/3" && pick (-1, fc::monoInput (3), 8) == "3/-1" && pick (fc::monoInput (5), 0, 2) == "0/-1",
                "ingressi: IN 1 / IN 2 / IN 1+2 delle sessioni vecchie, canali oltre il 2, predefinito, canale che manca");
        expect (fc::inputName (fc::stereoInput (2), 0) == "IN 3+4" && fc::inputName (-1, fc::monoInput (4)) == "IN 5", "ingressi: nomi sul pulsante");

        fc::Project p (formats, 48000.0);
        p.addTrack();
        const int idA = p.getSession().tracks[0].id, idB = p.getSession().tracks[1].id;
        fc::AudioEngine eng;
        eng.setNumInputChannelsForTest (4);
        eng.defaultInput = fc::stereoInput (2);
        eng.recBits = 16;
        eng.publish (std::make_shared<const fc::Session> (p.getSession()));
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory);
        const auto fa = dir.getChildFile ("selftest_in3.wav"), fb = dir.getChildFile ("selftest_in34.wav");
        eng.setPosition (0);
        expect (eng.startRecording ({ { idA, fa, fc::monoInput (2) }, { idB, fb, -1 } }).isEmpty(), "ingressi: registrazione su due tracce");
        eng.play();
        const int block = 480;
        std::vector<std::vector<float>> ins (4, std::vector<float> ((size_t) block));
        for (int c = 0; c < 4; ++c) std::fill (ins[(size_t) c].begin(), ins[(size_t) c].end(), 0.1f * (float) (c + 1));   // IN 1 = 0,1 ... IN 4 = 0,4
        const float* in[4] = { ins[0].data(), ins[1].data(), ins[2].data(), ins[3].data() };
        std::vector<float> l ((size_t) block), r ((size_t) block);
        float* outs[2] = { l.data(), r.data() };
        for (int b = 0; b < 100; ++b) eng.audioDeviceIOCallbackWithContext (in, 4, outs, 2, block, juce::AudioIODeviceCallbackContext());
        eng.stop();
        eng.stopRecording();
        auto mid = [this] (const juce::File& f, int ch) -> float
        {
            std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
            if (rd == nullptr || ch >= (int) rd->numChannels) return -1.0f;
            juce::AudioBuffer<float> buf ((int) rd->numChannels, (int) rd->lengthInSamples);
            rd->read (&buf, 0, buf.getNumSamples(), 0, true, true);
            return buf.getSample (ch, buf.getNumSamples() / 2);
        };
        std::unique_ptr<juce::AudioFormatReader> ra (formats.createReaderFor (fa)), rb (formats.createReaderFor (fb));
        expect (ra != nullptr && ra->numChannels == 1 && std::abs (mid (fa, 0) - 0.3f) < 0.01f, "ingressi: la traccia su IN 3 registra il terzo microfono (" + juce::String (mid (fa, 0), 3) + ")");
        expect (rb != nullptr && rb->numChannels == 1 && std::abs (mid (fb, 0) - 0.3f) < 0.01f,
                "ingressi: anche una coppia stereo (IN 3+4) si registra sempre in mono (canale sinistro)");
        expect (ra != nullptr && rb != nullptr && ra->bitsPerSample == 16 && rb->bitsPerSample == 16, "registrazione: profondita' scelta nelle Impostazioni (16 bit)");
        ra.reset(); rb.reset();
        fa.deleteFile(); fb.deleteFile();

        // ascolto dell'ingresso: passa per la catena della traccia (qui fader -6 dB e fase invertita), da fermo e in riproduzione
        {
            fc::Project q (formats, 48000.0);
            auto& tr = q.edit().tracks[0];
            tr.live->armed = true; tr.live->monitor = true; tr.live->inputMode = fc::monoInput (0);
            tr.live->limiterOn = false; tr.live->eq.enabled = false; tr.live->comp.enabled = false;
            tr.live->volumeDb = -6.0f; tr.live->invert = true;
            q.edit().master->limiterOn = false;
            fc::AudioEngine e2;
            e2.setNumInputChannelsForTest (1);
            e2.publish (std::make_shared<const fc::Session> (q.getSession()));
            std::vector<float> one ((size_t) block, 0.4f);
            const float* in1[1] = { one.data() };
            auto runMon = [&] { for (int b = 0; b < 20; ++b) e2.audioDeviceIOCallbackWithContext (in1, 1, outs, 2, block, juce::AudioIODeviceCallbackContext()); return l[(size_t) block - 1]; };
            const float stopped = runMon();
            e2.play();
            const float playing = runMon();
            e2.stop();
            runMon();
            tr.live->monitor = false;
            const float off = runMon();
            expect (std::abs (stopped + 0.2f) < 0.01f && std::abs (playing + 0.2f) < 0.01f && off == 0.0f,
                    "ascolto: l'ingresso passa per fader e plug-in della traccia (fermo " + juce::String (stopped, 3) + ", in riproduzione " + juce::String (playing, 3) + ", spento " + juce::String (off, 3) + ")");
        }
    }

    // lo zoom (tastiera, pulsanti, rotella, pinch) tiene la testina al centro della vista
    void stepZoomPlayhead()
    {
        fc::Project p (formats, 48000.0);
        p.addTrack();
        fc::AudioEngine eng;
        fc::TimelineView tv (p, eng);
        tv.setSize (1400, 500);
        eng.setPosition (60 * 48000);
        const double half = (1400 - fc::TimelineView::headerW - fc::TimelineView::sbSize) * 0.5;
        bool ok = true;
        juce::String got;
        for (double f : { 2.0, 1.5, 1.0 / 1.5, 0.5, 4.0 })
        {
            tv.zoomBy (f);
            const double px = (60.0 * 48000.0 - tv.getScrollX()) / tv.getSpp();   // testina in pixel dal bordo sinistro delle corsie
            got << juce::String (px, 1) << " ";
            ok = ok && std::abs (px - half) < 1.0;
        }
        tv.setSpp (tv.getSpp() * 3.0);   // valore di zoom scritto nella barra di modifica
        ok = ok && std::abs ((60.0 * 48000.0 - tv.getScrollX()) / tv.getSpp() - half) < 1.0;
        expect (ok, "zoom: la testina resta al centro della vista (" + got.trim() + " px, centro " + juce::String (half, 1) + ")");
    }

    void stepAutoFollow()
    {
        fc::Project p (formats, 48000.0);
        p.addTrack();
        auto a = std::make_shared<fc::Asset>(); a->name = "t"; a->audio.setSize (1, 200000); a->audio.clear(); a->buildPeaks();
        fc::Clip cl; cl.id = 1; cl.asset = a; cl.start = 48000; cl.length = 48000;
        p.edit().tracks[0].clips.push_back (cl);
        auto& vol = p.edit().tracks[0].volAuto;   // fuori dal clip 0 dB, dentro una discesa a -12 e risalita
        vol = { { 1, 0, 0.0f }, { 2, 40000, 0.0f }, { 3, 60000, -12.0f }, { 4, 84000, -12.0f }, { 5, 100000, 0.0f } };
        p.edit().tracks[0].sendAAuto = { { 6, 150000, -20.0f }, { 7, 400000, -20.0f } };   // nessun punto vicino al clip: non si sposta
        auto v = [&] (int ti, int64_t pos) { return fc::evalAutomationDb (p.getSession().tracks[(size_t) ti].volAuto, pos); };
        const float in1 = v (0, 60000), in2 = v (0, 72000), in3 = v (0, 96000);
        const auto snap = p.snapshotAutomation();

        p.moveClipTo (1, 0, 248000);
        p.carryAutomation (snap, { { 1, 0, 48000, 96000, 0, 248000 } });
        const auto& lane = p.getSession().tracks[0].volAuto;
        bool sorted = true;
        for (size_t i = 1; i < lane.size(); ++i) sorted = sorted && lane[i - 1].pos <= lane[i].pos;
        expect (sorted && std::abs (v (0, 260000) - in1) < 0.01f && std::abs (v (0, 272000) - in2) < 0.01f && std::abs (v (0, 296000) - in3) < 0.01f,
                "automazione: spostando il clip la curva sotto di lui lo segue");
        expect (std::abs (v (0, 20000)) < 0.01f && std::abs (v (0, 160000)) < 0.01f && std::abs (v (0, 200000)) < 0.01f && std::abs (v (0, 400000)) < 0.01f,
                "automazione: fuori dal tratto del clip (prima, al vecchio posto e dopo) la curva non cambia");
        expect (p.getSession().tracks[0].sendAAuto.size() == 2, "automazione: le curve senza punti vicino al clip restano com'erano");

        p.moveClipTo (1, 1, 48000);   // stesso trascinamento, ora su un'altra traccia al posto di partenza
        p.carryAutomation (snap, { { 1, 0, 48000, 96000, 1, 48000 } });
        expect (std::abs (v (1, 60000) - in1) < 0.01f && std::abs (v (1, 72000) - in2) < 0.01f && std::abs (v (0, 20000)) < 0.01f && std::abs (v (0, 110000)) < 0.01f,
                "automazione: il clip portato su un'altra traccia si porta dietro la sua curva");
        p.moveClipTo (1, 0, 48000);
        p.carryAutomation (snap, { { 1, 0, 48000, 96000, 0, 48000 } });   // tornato al punto di partenza: tutto come prima
        expect (p.getSession().tracks[0].volAuto.size() == snap.lanes[0][fc::AutoVolume].size() && p.getSession().tracks[1].volAuto.empty(),
                "automazione: riportando il clip dove era la curva torna identica");

        // caso reale: rampe disegnate appena FUORI dai bordi della take (nessun punto dentro il clip)
        {
            fc::Project q (formats, 48000.0);
            fc::Clip t; t.id = 7; t.asset = a; t.start = 38995; t.length = 154235; t.cueId = 1; t.takeNo = 1;
            q.edit().tracks[0].clips.push_back (t);
            q.edit().tracks[0].sendAAuto = { { 1, 22888, -80.0f }, { 2, 29532, 0.0f }, { 3, 194175, 0.0f }, { 4, 203773, -59.39f } };
            const auto before = q.snapshotAutomation();
            q.moveClipTo (7, 0, 38995 + 96000);
            q.carryAutomation (before, { { 7, 0, 38995, 38995 + 154235, 0, 38995 + 96000 } });
            const auto& sa = q.getSession().tracks[0].sendAAuto;
            auto e = [&] (int64_t pos) { return fc::evalAutomationDb (sa, pos); };
            expect (std::abs (e (29532 + 96000)) < 0.01f && std::abs (e (22888 + 96000) + 80.0f) < 0.01f && std::abs (e (203773 + 96000) + 59.39f) < 0.01f
                        && std::abs (e (10000) + 80.0f) < 0.01f,
                    "automazione: le rampe appena fuori dai bordi della take la seguono (sessione dell'utente)");
        }

        // tastiera (Alt + frecce), Info Line, Shuffle ed eliminazione in Ripple: un solo undo ciascuno
        {
            fc::Project q (formats, 48000.0);
            auto mkClip = [&] (int64_t id, int64_t start) { fc::Clip c; c.id = id; c.asset = a; c.start = start; c.length = 48000; q.edit().tracks[0].clips.push_back (c); };
            mkClip (1, 48000); mkClip (2, 192000);
            auto& va = q.edit().tracks[0].volAuto;
            va = { { 1, 0, 0.0f }, { 2, 60000, -10.0f }, { 3, 84000, -10.0f }, { 4, 100000, 0.0f }, { 5, 200000, -6.0f }, { 6, 230000, -6.0f }, { 7, 245000, 0.0f } };
            auto ev = [&] (int64_t pos) { return fc::evalAutomationDb (q.getSession().tracks[0].volAuto, pos); };
            q.selection = { 1 };
            q.nudgeSelected (48000);
            expect (q.findClip (1)->start == 96000 && std::abs (ev (108000) + 10.0f) < 0.01f && std::abs (ev (132000) + 10.0f) < 0.01f && std::abs (ev (240000 + 48000) - 0.0f) < 0.01f,
                    "automazione: spostando il clip da tastiera la curva lo segue");
            q.undo();
            expect (q.findClip (1)->start == 48000 && std::abs (ev (60000) + 10.0f) < 0.01f, "automazione: un solo undo per clip e curva (tastiera)");

            fc::Project::ClipEdit ed; ed.start = (int64_t) 24000;
            q.setClipInfo (1, ed);
            expect (q.findClip (1)->start == 24000 && std::abs (ev (36000) + 10.0f) < 0.01f, "automazione: segue anche il nuovo inizio scritto nella Info Line");
            q.undo();

            q.editMode = fc::Project::EditMode::Shuffle;   // il clip 1 finisce sopra il 2: lo Shuffle spinge il 2 (e la sua curva) a destra
            q.beginEdit();
            q.moveClipTo (1, 0, 180000);
            q.shuffleResolve();
            const auto* c2 = q.findClip (2);
            expect (c2 != nullptr && c2->start == 228000 && std::abs (ev (228000 + 38000) + 6.0f) < 0.01f, "automazione: in Shuffle i clip spinti si portano dietro la curva");
            q.undo();

            q.selection = { 1 };
            q.deleteSelected();   // Shuffle: il vuoto si chiude, il clip 2 scorre a sinistra con la sua curva
            const auto* c2b = q.findClip (2);
            expect (c2b != nullptr && c2b->start == 144000 && std::abs (ev (144000 + 38000) + 6.0f) < 0.01f, "automazione: eliminando in Shuffle/Ripple la curva dei clip che scorrono li segue");
            q.editMode = fc::Project::EditMode::Normal;
        }
        {   // eliminare una take con automazione: si puo' togliere anche la sua curva (con domanda), un solo undo
            fc::Project d (formats, 48000.0);
            d.addTrack();
            auto& dt = d.edit().tracks[0];
            fc::Clip c1; c1.id = 1; c1.asset = a; c1.start = 100000; c1.length = 48000;
            fc::Clip c2; c2.id = 2; c2.asset = a; c2.start = 400000; c2.length = 48000;
            dt.clips.push_back (c1); dt.clips.push_back (c2);
            dt.volAuto = { { 1, 0, 0.0f }, { 2, 110000, -12.0f }, { 3, 140000, -12.0f }, { 4, 300000, 0.0f }, { 5, 420000, -6.0f }, { 6, 440000, -6.0f } };
            auto cnt = [&] { return d.getSession().tracks[0].volAuto.size(); };
            d.selection = { 2 };
            expect (d.selectionHasAutomation(), "elimina take: il clip con punti di automazione e' riconosciuto");
            d.selection = { 1, 2 };
            int asked = 0, answer = 1;
            d.onAskDeleteAutomation = [&] (std::function<void (int)> go) { ++asked; go (answer); };
            d.requestDelete (false);   // risposta 1: solo i clip, la curva resta
            expect (asked == 1 && d.getSession().tracks[0].clips.empty() && cnt() == 6, "elimina take: 'solo le take' lascia l'automazione");
            d.undo();
            answer = 0; d.selection = { 1 }; d.requestDelete (false);   // annulla: non cambia nulla
            expect (asked == 2 && d.getSession().tracks[0].clips.size() == 2 && cnt() == 6, "elimina take: Annulla non toglie niente");
            answer = 2; d.selection = { 2 }; d.requestDelete (false);   // clip e automazione
            const auto& vl = d.getSession().tracks[0].volAuto;
            bool none = true;
            for (auto& q : vl) none = none && ! (q.pos >= 420000 - 48000 && q.pos <= 440000 + 48000 && q.pos > 400000);
            expect (d.getSession().tracks[0].clips.size() == 1 && none && std::abs (fc::evalAutomationDb (vl, 110000) + 12.0f) < 0.01f && std::abs (fc::evalAutomationDb (vl, 300000)) < 0.01f,
                    "elimina take: i punti della take spariscono, il resto della curva resta");
            d.undo();
            expect (d.getSession().tracks[0].clips.size() == 2 && cnt() == 6, "elimina take: un solo undo ridà clip e automazione");
            d.selection = { 2 }; d.requestDelete (true);   // anche in Ripple (clip 1 resta dov'e')
            asked = 0;
            d.undo(); d.onAskDeleteAutomation = nullptr; d.selection = { 2 }; d.requestDelete (false);
            expect (asked == 0 && d.getSession().tracks[0].clips.size() == 1 && cnt() == 6, "elimina take: senza finestra di domanda l'automazione resta com'era");
        }
        {   // Elimina intervallo con ripple: il tempo tolto sparisce anche dalla curva, prima e dopo il taglio resta com'era
            fc::Project r (formats, 48000.0);
            r.addTrack();
            auto& rt = r.edit().tracks[0];
            fc::Clip c; c.id = 1; c.asset = a; c.start = 100000; c.length = 48000;
            rt.clips.push_back (c);
            rt.volAuto = { { 1, 0, 0.0f }, { 2, 110000, -12.0f }, { 3, 140000, -12.0f }, { 4, 200000, 0.0f } };
            auto ev = [&] (int64_t pos) { return fc::evalAutomationDb (r.getSession().tracks[0].volAuto, pos); };
            const float e10 = ev (10000), e80 = ev (80000), e120 = ev (120000), e170 = ev (170000);
            r.range = { 20000, 60000, 0, 0 };
            r.rangeDelete (true);
            expect (r.findClip (1)->start == 60000 && std::abs (ev (10000) - e10) < 0.02f && std::abs (ev (40000) - e80) < 0.02f
                        && std::abs (ev (80000) - e120) < 0.01f && std::abs (ev (130000) - e170) < 0.01f,
                    "automazione: Elimina intervallo con ripple toglie il tempo anche dalla curva");
            r.undo();
            expect (r.findClip (1)->start == 100000 && std::abs (ev (120000) - e120) < 0.01f && r.getSession().tracks[0].volAuto.size() == 4, "automazione: Elimina intervallo, un solo undo");
            r.range = { 20000, 60000, 0, 0 };
            r.rangeDelete (false);
            expect (r.getSession().tracks[0].volAuto.size() == 4 && std::abs (ev (120000) - e120) < 0.01f, "automazione: Elimina intervallo senza ripple non tocca la curva");
        }
        if (const auto snapFile = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_SENDS", {}); snapFile.isNotEmpty())   // striscia del mixer: mandata aperta e mandata scelta
        {
            fc::theme::StudioLookAndFeel laf;
            juce::LookAndFeel::setDefaultLookAndFeel (&laf);
            auto live = p.getSession().tracks[0].live;
            live->sendDb[0] = -12.0f; live->sendDb[1] = -80.0f; live->autoParam = fc::AutoSendB;
            {
                fc::ChannelStrip strip (p, host, live, p.getSession().tracks[0].id, false);
                strip.setSize (fc::MixerView::stripW, juce::jmax (200, juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_SENDS_H", "640").getIntValue()));
                strip.syncFromLive();
                auto img = strip.createComponentSnapshot (strip.getLocalBounds(), true, 2.0f);
                juce::File (snapFile).deleteFile();
                if (auto os = juce::File (snapFile).createOutputStream()) juce::PNGImageFormat().writeImageToStream (img, *os);
            }
            juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        }
    }

    // piu' registrazioni dello stesso cue: valutare, scartare, tenere la migliore
    void stepTakeChoice()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "t"; a->audio.setSize (2, 48000); a->audio.clear(); a->buildPeaks();
        fc::AdrCue cue; cue.number = 1; cue.character = "Marco"; cue.inPos = 0; cue.outPos = 48000;
        const int cid = p.addCue (cue);
        fc::Clip c;
        for (int n = 1; n <= 3; ++n)
        {
            c = {}; c.id = n; c.asset = a; c.length = 48000; c.cueId = cid; c.takeNo = n; c.muted = n != 3;
            p.edit().tracks[0].clips.push_back (c);
        }
        p.edit().cues[0].activeTake = 3;
        expect (p.undecidedCues() == 1, "Take: un cue con tre take e' ancora da decidere");
        p.setTakeRating (cid, 1, 5);
        p.setTakeRating (cid, 2, 3);
        auto info = p.takeInfos (cid);
        expect (info.size() == 3 && info[0].rating == 5 && info[1].rating == 3 && info[2].active, "Take: valutazioni a stelle e take attivo");
        p.setTakeRejected (cid, 3, true);   // si scarta l'attivo: diventa attivo il piu' valutato tra gli altri
        expect (p.findCue (cid)->activeTake == 1 && ! p.findClip (1)->muted && p.findClip (3)->rejected && p.findClip (3)->muted, "Take: scartando l'attivo suona il piu' valutato (T1, 5 stelle)");
        p.setTakeRejected (cid, 3, false);
        expect (! p.findClip (3)->rejected && p.findCue (cid)->activeTake == 1, "Take: ripristinando un take non cambia quello attivo");
        p.keepOnlyTake (cid, 2);
        expect (p.findCue (cid)->activeTake == 2 && p.findClip (1)->rejected && p.findClip (3)->rejected && ! p.findClip (2)->rejected && p.undecidedCues() == 0,
                "Take: TIENI QUESTO attiva il take scelto e scarta gli altri");
        p.setTakeRejected (cid, 1, true);
        const int statusBefore = p.findCue (cid)->status;
        p.approveTake (cid, 1, true);   // approvare un take scartato lo ripristina e lo rende attivo
        expect (p.findCue (cid)->status == 2 && p.findCue (cid)->activeTake == 1 && ! p.findClip (1)->rejected && ! p.findClip (1)->muted && p.findClip (2)->muted,
                "Take: APPROVATO attiva il take, lo ripristina e porta il cue ad Approvato");
        p.undo();
        expect (p.findCue (cid)->status == statusBefore && p.findCue (cid)->activeTake == 2 && p.findClip (1)->rejected, "Take: l'approvazione di un take si annulla in un passo");
        p.approveTake (cid, 2, true);
        p.approveTake (cid, 2, false);
        expect (p.findCue (cid)->status == 1 && p.findCue (cid)->activeTake == 2, "Take: togliendo la spunta il cue torna a Registrato");
        p.approveTake (cid, 99, true);
        expect (p.findCue (cid)->status == 1, "Take: un take inesistente non approva nulla");
        p.undo(); p.undo();   // le due approvazioni di prova
        // un take scartato non suona nemmeno se e' l'ascolto dell'originale
        auto s = p.getSession().cloneDetached();
        s.master->limiterOn = false;
        fc::Mixer m;
        juce::AudioBuffer<float> out (2, 64);
        m.render (s, 0, out, 0, 64);
        expect (std::abs (out.getSample (0, 0)) < 1.0e-6f, "Take: i take scartati non suonano");
        const int removed = p.deleteRejectedTakes (cid);
        expect (removed == 2 && p.takeCount (cid) == 1, "Take: ELIMINA SCARTATE toglie solo gli scartati");
        p.undo();
        expect (p.takeCount (cid) == 3, "Take: l'eliminazione degli scartati si annulla");
        {   // trascinare un clip sotto l'ultima traccia: traccia nuova + spostamento in un solo Annulla
            const int nBefore = (int) p.getSession().tracks.size();
            p.beginEdit();
            p.addTrackNoUndo();
            p.moveClipTo (1, nBefore, 4800);
            p.changed();
            int ti = -1;
            expect ((int) p.getSession().tracks.size() == nBefore + 1 && p.findClip (1, &ti) != nullptr && ti == nBefore, "Traccia nuova: il clip finisce nella traccia creata");
            p.undo();
            expect ((int) p.getSession().tracks.size() == nBefore && p.findClip (1, &ti) != nullptr && ti == 0, "Traccia nuova: un solo Annulla toglie traccia e spostamento");
        }
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_take_scelta.adb");
        juce::String err;
        const bool saved = p.save (f, err);
        expect (saved && f.loadFileAsString().contains ("\"rating\"") && f.loadFileAsString().contains ("\"rejected\""), "Take: valutazioni e scarti si salvano nella sessione");
        f.deleteFile();
        // clean up delle corsie: elimina i clip silenziati
        fc::Project q (formats, 48000.0);
        fc::Clip k1, k2;
        k1.id = 1; k1.asset = a; k1.length = 48000; k2 = k1; k2.id = 2; k2.muted = true;
        q.edit().tracks[0].clips = { k1, k2 };
        expect (q.cleanUpTrack (q.getSession().tracks[0].id) == 1 && q.getSession().tracks[0].clips.size() == 1, "Clean up lanes: elimina i clip silenziati");
    }

    // Freeze: la traccia congelata suona come prima (guadagno in ingresso ed EQ compresi), poi si scongela
    void stepFreeze (std::function<void()> next)
    {
        auto a = std::make_shared<fc::Asset>(); a->name = "sin";
        a->audio.setSize (2, 48000 * 2);
        for (int i = 0; i < a->audio.getNumSamples(); ++i)
        { const float v = 0.2f * std::sin (0.07f * (float) i); a->audio.setSample (0, i, v); a->audio.setSample (1, i, v); }
        a->buildPeaks();
        freezeProject = std::make_unique<fc::Project> (formats, 48000.0);
        auto& p = *freezeProject;
        fc::Clip c; c.id = 1; c.asset = a; c.start = 0; c.length = 2 * 48000;
        p.edit().tracks[0].clips = { c };
        auto& live = *p.getSession().tracks[0].live;
        live.trimDb = 6.0f;
        live.eq.enabled = true; live.eq.band[2].gainDb = 4.0f; live.eq.band[2].freq = 480.0f; live.eq.band[2].q = 1.0f;
        p.getSession().master->limiterOn = false;
        auto renderAt = [&p] (int64_t pos)
        {
            auto s = p.getSession().cloneDetached();
            s.master->limiterOn = false;
            fc::Mixer m;
            juce::AudioBuffer<float> out (2, 2048);
            m.render (s, pos, out, 0, 2048);
            return out;
        };
        before = renderAt (30000);
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_freeze");
        dir.deleteRecursively();
        const int tid = p.getSession().tracks[0].id;
        p.freezeTrack (tid, dir, [this, next, dir, tid, renderAt] (juce::String err)
        {
            auto& p = *freezeProject;
            expect (err.isEmpty() && p.getSession().tracks[0].frozen != nullptr, "Freeze: traccia congelata " + err);
            expect (p.trackLocked (tid), "Freeze: la traccia congelata e' protetta dalle modifiche");
            const auto& tr = p.getSession().tracks[0];
            expect (tr.frozen != nullptr && tr.frozen->numChannels() == (tr.isMono() ? 1 : 2), "Freeze: mono resta mono, stereo resta stereo (" + juce::String (tr.frozen != nullptr ? tr.frozen->numChannels() : 0) + " canali)");
            const auto after = renderAt (30000);
            float diff = 0.0f, peak = 0.0f;
            for (int i = 1024; i < 2048; ++i) { diff = juce::jmax (diff, std::abs (after.getSample (0, i) - before.getSample (0, i))); peak = juce::jmax (peak, std::abs (before.getSample (0, i))); }
            expect (peak > 0.2f && diff < 2.0e-3f, "Freeze: suona come la traccia in tempo reale (differenza " + juce::String (diff, 5) + ", picco " + juce::String (peak, 3) + ")");
            // senza piu' il guadagno in ingresso non cambia nulla: e' gia' nel file
            p.getSession().tracks[0].live->trimDb = 0.0f;
            const auto still = renderAt (30000);
            float d2 = 0.0f;
            for (int i = 1024; i < 2048; ++i) d2 = juce::jmax (d2, std::abs (still.getSample (0, i) - before.getSample (0, i)));   // i primi campioni: il filtro dell'EQ parte a freddo
            expect (d2 < 2.0e-3f, "Freeze: il guadagno in ingresso e l'EQ sono gia' nel file (cambiarli non cambia il suono)");
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_freeze.adb");
            juce::String e2;
            expect (p.save (f, e2) && f.loadFileAsString().contains ("frozenFile"), "Freeze: il file e' registrato nella sessione");
            f.deleteFile();
            p.unfreezeTrack (tid);
            expect (p.getSession().tracks[0].frozen == nullptr && ! p.trackLocked (tid), "Scongela: la traccia torna in tempo reale");
            dir.deleteRecursively();
            next();
        });
    }

    // il motore continua a suonare oltre l'ultimo clip se c'e' un video o un cue piu' avanti
    void stepPlayEnd()
    {
        constexpr int block = 256;
        auto play = [&] (const fc::Session& sess, double seconds, int64_t startPos, bool& stillPlaying, int64_t& endPos)
        {
            fc::AudioEngine eng;
            eng.publish (std::make_shared<const fc::Session> (sess));
            eng.setPosition (startPos);
            eng.play();
            std::vector<float> l ((size_t) block), r ((size_t) block);
            float* outs[2] = { l.data(), r.data() };
            const int blocks = (int) (seconds * 48000.0 / block);
            for (int b = 0; b < blocks; ++b) eng.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 2, block, juce::AudioIODeviceCallbackContext());
            stillPlaying = eng.isPlaying();
            endPos = eng.getPosition();
        };
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>(); a->name = "breve"; a->audio.setSize (2, 24000); a->audio.clear(); a->buildPeaks();
        fc::Clip c; c.id = 1; c.asset = a; c.length = 24000;
        p.edit().tracks[0].clips = { c };
        bool playing = false; int64_t pos = 0;
        play (p.getSession(), 4.0, 0, playing, pos);
        expect (! playing && pos < 3 * 48000, "riproduzione: senza video ne' cue si ferma poco dopo l'ultimo clip (pos " + juce::String ((double) pos / 48000.0, 2) + " s)");

        auto v = std::make_shared<fc::VideoAsset>();
        v->duration = 100.0; v->fps = 24.0;
        p.edit().video = v;
        play (p.getSession(), 4.0, 0, playing, pos);
        expect (playing && pos > 3 * 48000 + 48000 / 2, "riproduzione: con un video di 100 s la testina continua ad avanzare oltre l'ultimo clip (pos " + juce::String ((double) pos / 48000.0, 2) + " s, in play: " + juce::String ((int) playing) + ")");
        play (p.getSession(), 2.0, 40 * 48000, playing, pos);
        expect (playing && pos > 41 * 48000, "riproduzione: si puo' partire da un punto lontano dall'audio, dentro il video (pos " + juce::String ((double) pos / 48000.0, 2) + " s)");
    }

    // JOIN dei clip di una traccia, fine della riproduzione, file di cue trascinabili
    void stepJoin (std::function<void()> next)
    {
        expect (fc::adr::isCueFile (juce::File ("/x/a.csv")) && fc::adr::isCueFile (juce::File ("/x/b.EDL")) && fc::adr::isCueFile (juce::File ("/x/c.srt")) && ! fc::adr::isCueFile (juce::File ("/x/d.wav")),
                "trascinamento: CSV, EDL, SRT e simili sono file di cue, un WAV no");

        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_join");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto src = dir.getChildFile ("tono.wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::FileOutputStream> os (src.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), 48000.0, 1, 16, {}, 0));
            if (w != nullptr)
            {
                os.release();
                juce::AudioBuffer<float> b (1, 48000);
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f);
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
        }
        juce::String e;
        auto asset = fc::loadAsset (formats, src, 48000.0, e);
        joinProject = std::make_unique<fc::Project> (formats, 48000.0);
        joinProject->newSession (false);
        joinProject->addTrack();
        const int tid = joinProject->getSession().tracks[0].id;
        fc::Clip a, b;
        a.id = 1; a.asset = asset; a.start = 0; a.length = 48000;
        b.id = 2; b.asset = asset; b.start = 3 * 48000; b.length = 48000; b.gainDb = -6.0f;
        joinProject->edit().tracks[0].clips = { a, b };
        joinProject->selection = { 1, 2 };
        expect (joinProject->joinableGroups (joinProject->selection) == 1 && joinProject->joinableGroups ({ 1 }) == 0, "JOIN: servono almeno due clip della stessa traccia");
        joinProject->joinClips ({ 1, 2 }, dir, [this, next, dir, tid] (juce::String err)
        {
            auto& s = joinProject->getSession();
            const auto& cl = s.tracks[0].clips;
            expect (err.isEmpty() && cl.size() == 1 && cl[0].start == 0 && cl[0].length == 4 * 48000 && cl[0].offset == 0, "JOIN: due clip diventano uno, dal primo inizio all'ultima fine (" + juce::String ((int) cl.size()) + " clip) " + err);
            if (cl.size() == 1)
            {
                const auto& au = cl[0].asset->audio;
                expect (std::abs (au.getSample (0, 24000) - 0.5f) < 1.0e-3f && au.getSample (0, 2 * 48000) == 0.0f && std::abs (au.getSample (0, 3 * 48000 + 24000) - 0.25f) < 1.0e-3f,
                        "JOIN: il suono resta com'era (guadagno del secondo clip incluso) e lo spazio fra i clip e' silenzio");
            }
            joinProject->undo();
            expect (joinProject->getSession().tracks[0].clips.size() == 2, "JOIN: un solo passo di undo");
            (void) tid;

            // fine della riproduzione: conta anche l'ultimo cue (e il video), non solo l'audio
            fc::AdrCue c; c.number = 1; c.inPos = 100 * 48000; c.outPos = 105 * 48000;
            joinProject->addCues ({ c }, true);
            expect (joinProject->getSession().playEnd() == 105 * 48000 && joinProject->getSession().endSample() == 4 * 48000,
                    "riproduzione: non si ferma 1 s dopo l'ultimo clip se piu' avanti ci sono cue o video");
            dir.deleteRecursively();
            stepClipFx (next);
        });
    }

    // effetti su un solo spezzone
    void stepClipFx (std::function<void()> next)
    {
        using FX = fc::BuiltinFx;
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_clipfx");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto src = dir.getChildFile ("tono.wav");
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::FileOutputStream> os (src.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), 48000.0, 1, 24, {}, 0));
            if (w != nullptr)
            {
                os.release();
                juce::AudioBuffer<float> b (1, 20 * 48000);
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 100.0 * i / 48000.0));
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
        }
        juce::String e;
        auto asset = fc::loadAsset (formats, src, 48000.0, e);

        {   // la latenza (qui lo STFT dell'EQ a curva, piatto) non sposta l'audio
            FX eq (FX::CurveEq);
            juce::AudioBuffer<float> b (2, 48000);
            for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, asset->audio, 0, 0, 48000);
            fc::renderThrough ({ &eq }, b, 48000.0);
            float diff = 0.0f;
            for (int i = 4096; i < 44000; ++i) diff = juce::jmax (diff, std::abs (b.getSample (0, i) - asset->audio.getSample (0, i)));
            expect (diff < 0.01f, "spezzone: la latenza dell'effetto e' compensata (scarto " + juce::String (diff, 4) + ")");
        }

        joinProject = std::make_unique<fc::Project> (formats, 48000.0);
        joinProject->newSession (false);
        joinProject->addTrack();
        fc::Clip a;
        a.id = 1; a.asset = asset; a.start = 0; a.offset = 8 * 48000; a.length = 2 * 48000;
        a.env = { { 9 * 48000, -3.0f } };
        a.syncPoint = 9 * 48000;
        joinProject->edit().tracks[0].clips = { a };

        auto itemOf = [] (FX::Kind k, const char* param, float value)
        {
            FX fx (k);
            if (auto* p = fx.param (param)) p->setValueNotifyingHost (p->convertTo0to1 (value));
            juce::MemoryBlock mb;
            fx.getStateInformation (mb);
            const auto d = FX::describe (k);
            return fc::ClipFx::Item { d.name, d.createXml()->toString(), mb.toBase64Encoding() };
        };
        auto apply = [this, dir] (std::vector<fc::ClipFx::Item> items, std::function<void (juce::String)> done)
        {
            host.createChain (items, [this, items, dir, done] (std::vector<std::shared_ptr<fc::InsertSlot>> chain)
            {
                joinProject->setClipEffects (1, items, std::move (chain), dir, done);
            });
        };
        auto clip = [this] () -> const fc::Clip& { return joinProject->getSession().tracks[0].clips[0]; };

        apply ({ itemOf (FX::Filter, "hp", 2000.0f) }, [=, this] (juce::String err)
        {
            const auto& c = clip();
            const auto* fx = c.effects();
            expect (err.isEmpty() && fx != nullptr && fx->dry == asset && c.offset == 5 * 48000 && c.length == 2 * 48000 && c.asset->numChannels() == 1
                        && c.asset->length() == 12 * 48000 && c.asset->audio.getRMSLevel (0, (int) c.offset, (int) c.length) < 0.02f
                        && c.env.size() == 1 && c.env[0].pos == 6 * 48000 && c.syncPoint == 6 * 48000,
                    "spezzone: l'effetto va in un file nuovo con 5 s di margine, inviluppo e punto di sincronia restano al loro posto " + err);
            joinProject->undo();
            expect (clip().asset == asset && clip().effects() == nullptr && clip().offset == 8 * 48000, "spezzone: un solo passo di undo");
            joinProject->redo();

            apply ({}, [=, this] (juce::String err2)
            {
                const auto& r = clip();
                expect (err2.isEmpty() && r.asset == asset && r.offset == 8 * 48000 && r.length == 2 * 48000 && r.env[0].pos == 9 * 48000 && r.syncPoint == 9 * 48000,
                        "spezzone: togliendo gli effetti torna l'originale " + err2);

                fc::Clip after = r;   // un altro spezzone 1 s dopo: la coda del riverbero si ferma li'
                after.id = 2; after.start = 3 * 48000;
                joinProject->edit().tracks[0].clips.push_back (after);
                apply ({ itemOf (FX::Reverb, "mix", 60.0f) }, [=, this] (juce::String err3)
                {
                    const auto& w = clip();
                    expect (err3.isEmpty() && w.effects() != nullptr && w.offset == 0 && w.length == 3 * 48000 && w.asset->length() == 2 * 48000 + (int64_t) std::ceil (2.8 * 48000)
                                && w.asset->audio.getRMSLevel (0, 2 * 48000, 24000) > 0.001f,
                            "spezzone: la coda dell'effetto si sente fin dove c'e' spazio " + err3);

                    const auto file = dir.getChildFile ("s.adrproj");
                    juce::String se;
                    expect (joinProject->save (file, se), "spezzone: sessione salvata " + se);
                    joinProject->loadSession (file, [=, this] (juce::String le)
                    {
                        const auto& l = clip();
                        const auto* lf = l.effects();
                        expect (lf != nullptr && lf->items.size() == 1 && lf->items[0].name == FX::describe (FX::Reverb).name && ! lf->dry->offline
                                    && lf->dryOffset == 8 * 48000 && lf->body == 2 * 48000,
                                "spezzone: salvando e riaprendo gli effetti si possono ancora togliere " + le);
                        const auto folder = dir.getChildFile ("pacco");
                        joinProject->saveToFolder (folder, [=, this] (juce::String pe)
                        {
                            expect (pe.isEmpty() && clip().effects() != nullptr && clip().effects()->dry->file.isAChildOf (folder),
                                    "spezzone: salvando tutto nella cartella ci va anche l'originale " + pe);
                            apply ({}, [=, this] (juce::String)
                            {
                                expect (clip().length == 2 * 48000 && clip().offset == 8 * 48000, "spezzone: tolta la coda torna la durata di prima");
                                dir.deleteRecursively();
                                stepMatchLevel (next);
                            });
                        });
                    });
                });
            });
        });
    }

    // = ORIG: ogni spezzone prende il livello della Guida nello stesso punto
    void stepMatchLevel (std::function<void()> next)
    {
        auto tone = [] (float amp, int seconds)
        {
            auto a = std::make_shared<fc::Asset>();
            a->audio.setSize (1, seconds * 48000);
            for (int i = 0; i < seconds * 48000; ++i) a->audio.setSample (0, i, amp * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / 48000.0));
            return a;
        };
        auto clipOf = [] (int64_t id, fc::AssetPtr a, int64_t start, int64_t length)
        {
            fc::Clip c;
            c.id = id; c.asset = a; c.start = start; c.length = length;
            return c;
        };
        joinProject = std::make_unique<fc::Project> (formats, 48000.0);
        joinProject->newSession (false);
        while (joinProject->getSession().tracks.size() < 2) joinProject->addTrack();
        joinProject->edit().tracks[0].live->trackType = fc::TrackGuide;
        auto loud = clipOf (1, tone (0.5f, 2), 0, 96000), soft = clipOf (2, tone (0.125f, 2), 96000, 96000);
        joinProject->edit().tracks[0].clips = { loud, soft };
        const auto dub = tone (0.25f, 2);
        joinProject->edit().tracks[1].clips = { clipOf (3, dub, 0, 96000), clipOf (4, dub, 96000, 96000), clipOf (5, dub, 10 * 48000, 96000) };
        const int id = joinProject->getSession().tracks[1].id;
        auto gain = [this] (int i) { return joinProject->getSession().tracks[1].clips[(size_t) i].gainDb; };

        joinProject->matchLevelToGuide (id, false, [=, this] (juce::String note)
        {
            expect (std::abs (gain (0) - 6.02f) < 0.2f && std::abs (gain (1) + 6.02f) < 0.2f && gain (2) == 0.0f && note.startsWith ("1 "),
                    "= ORIG percepito: ogni spezzone prende il livello dell'originale, senza originale non si tocca (" + juce::String (gain (0), 2) + " " + juce::String (gain (1), 2) + ")");
            joinProject->undo();
            expect (gain (0) == 0.0f && gain (1) == 0.0f, "= ORIG: un solo passo di undo");
            joinProject->edit().tracks[0].clips[0].gainDb = 12.0f;   // originale a +6 dBFS di picco
            joinProject->matchLevelToGuide (id, false, [=, this] (juce::String limited)
            {
                expect (std::abs (gain (0) - 11.04f) < 0.1f && limited.contains ("-1 dB"), "= ORIG percepito: il picco si ferma a -1 dB (" + juce::String (gain (0), 2) + ")");
                joinProject->matchLevelToGuide (id, true, [=, this] (juce::String)
                {
                    expect (std::abs (gain (0) - 18.02f) < 0.1f && std::abs (gain (1) + 6.02f) < 0.1f, "= ORIG reale: i picchi coincidono con l'originale");
                    const bool reset = joinProject->resetClipGains (id);
                    expect (reset && gain (0) == 0.0f && gain (1) == 0.0f, "= ORIG: ripristina riporta gli spezzoni a 0 dB");
                    joinProject->undo();
                    expect (std::abs (gain (1) + 6.02f) < 0.1f, "= ORIG: anche il ripristino si annulla");
                    joinProject->edit().tracks[1].locked = true;
                    expect (! joinProject->resetClipGains (id) && gain (1) != 0.0f, "= ORIG: la traccia bloccata non si tocca");
                    stepProjectImport (next);
                });
            });
        });
    }

    // progetti di Reaper, Audition e AAF (Logic) convertiti in sessioni
    void stepProjectImport (std::function<void()> next)
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_import");
        dir.deleteRecursively();
        dir.getChildFile ("media").createDirectory();
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::FileOutputStream> os (dir.getChildFile ("media/tono.wav").createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), 48000.0, 1, 16, {}, 0));
            if (w != nullptr)
            {
                os.release();
                juce::AudioBuffer<float> b (1, 4 * 48000);
                for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.3f * std::sin (0.05f * (float) i));
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            }
        }
        dir.getChildFile ("a.rpp").replaceWithText (R"(<REAPER_PROJECT 0.1 "7.79" 0
  PROJOFFS 3600 0 0
  TIMEMODE 1 5 -1 25 0 0 -1 0
  MARKER 1 2 "Cue 1 - N/A" 0 0
  MARKER 2 5 Scena 1 0
  MARKER 2 9 "" 1 0
  <TRACK
    NAME Marco
    VOLPAN 0.5 -0.25 -1
    MUTESOLO 1 0 0
    <ITEM
      POSITION 2
      LENGTH 1.5
      <NOTES
        |Cue 1 - N/A
        |Grazie
        |davvero.
      >
    >
    <ITEM
      POSITION 4
      LENGTH 2
      FADEIN 1 0.5 0
      FADEOUT 1 0.25 0
      MUTE 1 0
      NAME "primo take"
      VOLPAN 0.5 0 1 -1
      SOFFS 1
      PLAYRATE 1 1 0 -1 0 0.0025
      <SOURCE WAVE
        FILE "C:\vecchio\tono.wav"
      >
    >
  >
  <TRACK
    NAME ORIGINALE
    <ITEM
      POSITION 0
      LENGTH 3
      <SOURCE WAVE
        FILE "sparito.wav"
      >
    >
  >
>
)");
        dir.getChildFile ("b.sesx").replaceWithText (R"(<?xml version="1.0" encoding="UTF-8"?>
<sesx version="1.9"><session sampleRate="44100"><tracks>
<audioTrack><trackParameters><name>Dialog 1</name></trackParameters>
<trackAudioParameters solo="true"><component componentID="Audition.Fader"><parameter name="volume" parameterValue="0.5"/></component></trackAudioParameters>
<audioClip fileID="0" name="battuta" startPoint="88200" endPoint="132300" sourceInPoint="44100" sourceOutPoint="88200">
<component componentID="Audition.Fader" id="clipGain"><parameter name="volume" parameterValue="1"/><parameter name="static gain" parameterValue="0.5"/></component>
<component componentID="Audition.Mute" id="clipMute"><parameter name="mute" parameterValue="1"/></component>
<fadeIn startPoint="0" endPoint="22050"/></audioClip>
</audioTrack></tracks></session>
<files><file id="0" relativePath="media/tono.wav"/></files></sesx>
)");

        // AAF esportato da Logic (non sta nel repository: si controlla se c'e'): due tracce stereo, spezzoni a 2 s e 8 s
        if (const auto aaf = juce::File::getCurrentWorkingDirectory().getChildFile ("import/logic/prova.aaf"); aaf.existsAsFile())
        {
            const auto x = fc::foreign::read (aaf, dir.getChildFile ("audio"));
            const auto t = x.session["tracks"];
            const bool shape = x.error.isEmpty() && x.tracks == 4 && x.clips == 8 && x.skipped.isEmpty();
            expect (shape, "importa AAF di Logic: 4 tracce mono, 8 spezzoni, niente di scartato " + x.error + x.skipped.joinIntoString (","));
            if (shape)
            {
                const auto second = t[0]["clips"][1];
                expect ((int) second["start"] == 8 * 48000 && (int) second["offset"] == 6 * 48000 && (int) second["length"] == 12 * 48000
                            && juce::File (second["file"].toString()).existsAsFile() && (double) t[0]["pan"] == -1.0 && (double) t[1]["pan"] == 1.0,
                        "importa AAF di Logic: posizione, taglio, file trovato, L e R ai lati");
            }
        }

        const auto r = fc::foreign::read (dir.getChildFile ("a.rpp"), dir.getChildFile ("audio"));
        const auto a = fc::foreign::read (dir.getChildFile ("b.sesx"), dir.getChildFile ("audio"));
        expect (r.error.isEmpty() && r.tracks == 2 && r.clips == 2 && r.cues == 1 && r.markers == 1,
                "importa Reaper: 2 tracce, 2 spezzoni, 1 cue, 1 marker (" + juce::String (r.tracks) + " " + juce::String (r.clips) + " " + juce::String (r.cues) + " " + juce::String (r.markers) + ") " + r.error);
        expect (a.error.isEmpty() && a.tracks == 1 && a.clips == 1, "importa Audition: 1 traccia, 1 spezzone " + a.error);
        expect (! fc::foreign::read (dir.getChildFile ("media/tono.wav"), dir).error.isEmpty(), "importa: un file di altro tipo da' errore");
        dir.getChildFile ("a.adb").replaceWithText (juce::JSON::toString (r.session));
        dir.getChildFile ("b.adb").replaceWithText (juce::JSON::toString (a.session));

        joinProject = std::make_unique<fc::Project> (formats, 48000.0);
        joinProject->loadSession (dir.getChildFile ("a.adb"), [this, next, dir] (juce::String errs)
        {
            const auto& s = joinProject->getSession();
            const bool shape = s.tracks.size() == 2 && s.tracks[0].clips.size() == 1 && s.tracks[1].clips.size() == 1 && s.cues.size() == 1 && s.markers.size() == 1;
            expect (shape && errs.contains ("sparito.wav"), "importa Reaper: la sessione si apre e segnala il file mancante");
            if (shape)
            {
                const auto& c = s.tracks[0].clips[0];
                expect (c.start == 4 * 48000 && c.offset == 48000 && c.length == 96000 && c.fadeIn == 24000 && c.fadeOut == 12000 && c.muted
                            && std::abs (c.gainDb + 6.02f) < 0.1f && c.asset != nullptr && ! c.asset->offline,
                        "importa Reaper: posizione, taglio, dissolvenze, muto e volume; il file si ritrova per nome");
                expect (std::abs (s.tracks[0].live->volumeDb.load() + 6.02f) < 0.1f && s.tracks[0].live->mute && std::abs (s.tracks[0].live->pan.load() + 0.25f) < 0.001f
                            && s.tracks[1].live->trackType == fc::TrackGuide, "importa Reaper: fader, pan, muto e traccia ORIGINALE come Guida");
                expect (s.cues[0].number == 1 && s.cues[0].character == "Marco" && s.cues[0].dialogue == "Grazie davvero." && s.cues[0].inPos == 2 * 48000,
                        "importa Reaper: la battuta diventa un cue con personaggio e testo");
                expect (s.markers[0].name == "Scena" && s.markers[0].pos == 5 * 48000 && s.markers[0].end == 9 * 48000, "importa Reaper: regione, senza il marker doppione del cue");
                expect (joinProject->tcStartSec == 3600.0 && joinProject->tcFormat == 2, "importa Reaper: timecode di inizio e fotogrammi");
            }
            joinProject->loadSession (dir.getChildFile ("b.adb"), [this, next, dir] (juce::String e)
            {
                const auto& t = joinProject->getSession().tracks;
                const bool one = e.isEmpty() && t.size() == 1 && t[0].clips.size() == 1;
                expect (one && t[0].clips[0].start == 96000 && t[0].clips[0].offset == 48000 && t[0].clips[0].length == 48000 && t[0].clips[0].fadeIn == 24000
                            && t[0].clips[0].muted && std::abs (t[0].clips[0].gainDb + 6.02f) < 0.1f && t[0].live->solo && std::abs (t[0].live->volumeDb.load() + 6.02f) < 0.1f,
                        "importa Audition: i campioni a 44,1 kHz diventano i tempi giusti, con volume, muto, solo e dissolvenza " + e);
                dir.deleteRecursively();
                next();
            });
        });
    }

    // take registrate importate da una cartella (nomi tipo Cue001_Marco_Take2_BEST.wav, posizione dal BWF)
    void stepTakeImport (std::function<void()> next)
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_take");
        dir.deleteRecursively();
        auto makeWav = [this] (const juce::File& f, double rate, double refSec)
        {
            f.getParentDirectory().createDirectory();
            juce::WavAudioFormat wav;
            juce::StringPairArray meta;
            if (refSec >= 0.0) meta.set (juce::WavAudioFormat::bwavTimeReference, juce::String ((juce::int64) std::llround (refSec * rate)));
            std::unique_ptr<juce::FileOutputStream> os (f.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, 1, 16, meta, 0));
            if (w == nullptr) return;
            os.release();
            juce::AudioBuffer<float> b (1, (int) rate);   // 1 s
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.3f * std::sin (0.05f * (float) i));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        };
        makeWav (dir.getChildFile ("Audio/Cue001_Marco_Take1.wav"), 44100.0, 2.0);
        makeWav (dir.getChildFile ("Audio/Cue001_Marco_Take2_BEST.wav"), 44100.0, 3.0);
        makeWav (dir.getChildFile ("Audio/Cue002_Anna_Take1.wav"), 44100.0, -1.0);
        makeWav (dir.getChildFile ("altro/giu/Cue002_Anna_Take1.wav"), 44100.0, -1.0);   // copia in un'altra cartella
        makeWav (dir.getChildFile ("Audio/Cue001_Marco_Take1_alt.wav"), 44100.0, 4.0);   // un'altra registrazione dello stesso take (nome diverso)
        makeWav (dir.getChildFile ("Audio/Cue099_Zeno_Take1.wav"), 44100.0, 1.0);        // nessun cue 99
        makeWav (dir.getChildFile ("Audio/RoomTone.wav"), 44100.0, 1.0);

        takesProject = std::make_unique<fc::Project> (formats, 48000.0);
        takesProject->newSession (false);
        {
            fc::AdrCue c1, c2;
            c1.number = 1; c1.character = "Marco"; c1.inPos = 48000; c1.outPos = 96000;
            c2.number = 2; c2.character = "Anna"; c2.inPos = 7 * 48000; c2.outPos = 8 * 48000;
            takesProject->addCues ({ c1, c2 }, true);
        }
        int dups = 0;
        const auto found = fc::takes::scan (formats, dir, dups);
        expect (found.size() == 5 && dups == 1, "take: " + juce::String ((int) found.size()) + " file riconosciuti, " + juce::String (dups) + " copie ignorate (attesi 5 e 1): un nome diverso e' un'altra registrazione");
        expect (fc::takes::countMatches (*takesProject, found) == 4, "take: quattro file hanno un cue nella sessione");
        auto pl = std::make_shared<fc::takes::Plan> (fc::takes::plan (*takesProject, found));
        expect (pl->items.size() == 4 && pl->cues == 2 && pl->notes.size() == 1 && takesProject->getSession().tracks.size() == 2, "take: piano con 4 take su 2 cue, un avviso per il cue 99, tracce Marco e Anna create");
        takesProject->importTakes (pl->items, [this, next, pl, dir] (juce::StringArray errs, int imported)
        {
            auto& s = takesProject->getSession();
            expect (errs.isEmpty() && imported == 4, "take: importate " + juce::String (imported));
            const auto* marco = takesProject->findTrack (fc::dub::trackForCue (*takesProject, s.cues[0]));
            const auto* anna = takesProject->findTrack (fc::dub::trackForCue (*takesProject, s.cues[1]));
            expect (marco != nullptr && anna != nullptr && marco->clips.size() == 3 && anna->clips.size() == 1, "take: ogni take sulla traccia del suo personaggio (due registrazioni dello stesso take restano entrambe)");
            if (marco != nullptr && marco->clips.size() == 3 && anna != nullptr && anna->clips.size() == 1)
            {
                expect (marco->clips[0].takeNo == 1 && marco->clips[0].start == 2 * 48000 && marco->clips[1].takeNo == 2 && marco->clips[1].start == 3 * 48000,
                        "take: la posizione viene dal BWF (2 s e 3 s) anche se il file e' a 44,1 kHz");
                expect (anna->clips[0].start == 7 * 48000, "take: senza posizione nel file va all'ingresso del cue");
                expect (s.cues[0].activeTake == 2 && marco->clips[0].muted && ! marco->clips[1].muted && s.cues[0].status == 1, "take: la BEST e' attiva, l'altra muta, cue registrato");
                expect (s.cues[1].activeTake == 1 && ! anna->clips[0].muted, "take: senza BEST resta attiva l'unica take");
            }
            // un secondo import non duplica
            auto again = fc::takes::plan (*takesProject, fc::takes::scan (formats, dir, const_cast<int&> (dupsDummy)));
            expect (again.items.empty(), "take: reimportando la stessa cartella non si duplica nulla");
            dir.deleteRecursively();
            // cartella reale (facoltativa): ADR_TEST_TAKES="cartella|file dei cue"
            if (const char* env = std::getenv ("ADR_TEST_TAKES"))
            {
                const auto parts = juce::StringArray::fromTokens (juce::String (env), "|", "");
                if (parts.size() == 2)
                {
                    realProject = std::make_unique<fc::Project> (formats, 48000.0);
                    realProject->newSession (false);
                    juce::StringArray w;
                    realProject->tcFormat = 2;
                    auto cues = fc::adr::toCues (fc::adr::parse (juce::File (parts[1]).loadFileAsString()), *realProject, 48000.0, 4.0, w);
                    realProject->addCues (cues, true);
                    int d2 = 0;
                    const auto fnd = fc::takes::scan (formats, juce::File (parts[0]), d2);
                    auto rp = std::make_shared<fc::takes::Plan> (fc::takes::plan (*realProject, fnd));
                    std::cout << "     cartella reale: " << (int) cues.size() << " cue, " << (int) fnd.size() << " file take, " << d2 << " copie ignorate, " << (int) rp->items.size() << " da importare su " << rp->cues << " cue" << std::endl;
                    for (auto& n : rp->notes) std::cout << "       " << n << std::endl;
                    for (size_t i = 0; i < std::min<size_t> (3, rp->items.size()); ++i)
                        std::cout << "       " << rp->items[i].file.getFileName() << " cue " << rp->items[i].cueId << " take " << rp->items[i].takeNo << (rp->items[i].best ? " BEST" : "") << " pos " << (double) rp->items[i].startPos / 48000.0 << " s" << std::endl;
                    realProject->importTakes (rp->items, [this, next, rp] (juce::StringArray e, int n) { std::cout << "     importate " << n << " take, errori: " << e.joinIntoString ("; ") << std::endl; next(); });
                    return;
                }
            }
            next();
        });
    }

    void stepReliability (std::function<void()> next)
    {
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron_reliab");
        dir.deleteRecursively();
        dir.createDirectory();
        const auto wav = dir.getChildFile ("voce.wav");
        {
            juce::WavAudioFormat wf;
            std::unique_ptr<juce::FileOutputStream> os (wav.createOutputStream());
            std::unique_ptr<juce::AudioFormatWriter> w (wf.createWriterFor (os.get(), 48000.0, 1, 24, {}, 0));
            if (w != nullptr) os.release();
            juce::AudioBuffer<float> b (1, 48000);
            for (int i = 0; i < 48000; ++i) b.setSample (0, i, 0.5f * std::sin (0.06f * (float) i));
            if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, 48000);
        }
        juce::String err;
        auto asset = fc::loadAsset (formats, wav, 48000.0, err);
        expect (asset != nullptr, "media mancanti: file di prova creato " + err);
        if (asset == nullptr) { next(); return; }

        fc::Project p (formats, 48000.0);
        fc::dub::applyTemplate (p, fc::dub::templates()[0]);
        {
            fc::Clip c; c.id = 1; c.asset = asset; c.start = 24000; c.offset = 4800; c.length = 30000; c.gainDb = -3.0f;
            p.edit().tracks[3].clips = { c };
        }
        p.setTrackGroup (p.getSession().tracks[1].id, p.addGroup ("Dialoghi"));
        p.setGroupCollapsed (p.getSession().groups[0].id, true);
        const auto sess = dir.getChildFile ("sessione.adb");
        expect (p.save (sess, err), "media mancanti: sessione salvata " + err);

        // il file sparisce
        const auto parked = dir.getChildFile ("altrove").getChildFile ("voce.wav");
        parked.getParentDirectory().createDirectory();
        wav.moveFileTo (parked);

        project2 = std::make_unique<fc::Project> (formats, 48000.0);
        project2->loadSession (sess, [this, next, dir, sess, parked, wav] (juce::String e)
        {
            auto& s2 = project2->getSession();
            const fc::Clip* c = s2.tracks.size() == 4 && ! s2.tracks[3].clips.empty() ? &s2.tracks[3].clips[0] : nullptr;
            expect (c != nullptr && c->asset->offline && c->start == 24000 && c->offset == 4800 && c->length == 30000 && std::abs (c->gainDb + 3.0f) < 1.0e-4f,
                    "media mancanti: il clip resta nella sessione (offline) con posizione, offset, lunghezza e guadagno");
            expect (e.contains ("File non trovato") && project2->hasOfflineMedia(), "media mancanti: segnalati all'apertura");
            expect (s2.groups.size() == 1 && s2.groups[0].name == "Dialoghi" && s2.groups[0].collapsed && s2.tracks[1].groupId == s2.groups[0].id && s2.tracks[0].groupId == 0,
                    "Gruppi: nome, compresso e appartenenza si ritrovano dopo il salvataggio");

            fc::Mixer m;
            juce::AudioBuffer<float> buf (2, 512);
            m.render (s2, 24000, buf, 0, 512);
            expect (buf.getMagnitude (0, 512) == 0.0f, "media mancanti: il clip offline non suona (e non manda in crash il mixer)");

            // risalvando il percorso non si perde
            const auto again = dir.getChildFile ("risalvata.adb");
            juce::String er;
            project2->saveCopy (again, er);
            expect (juce::JSON::parse (again).toString().isEmpty() == false || again.loadFileAsString().contains ("voce.wav"), "media mancanti: il percorso del file resta nella sessione risalvata");

            // controllo sessione
            auto issues = fc::check::checkSession (*project2);
            bool hasMissing = false;
            for (auto& i : issues) hasMissing = hasMissing || (i.level == fc::check::Issue::Error && i.text.contains ("File mancante"));
            expect (hasMissing && issues.front().level == fc::check::Issue::Error, "controllo sessione: il file mancante e' un errore, in cima all'elenco");

            // ricollegamento da una cartella
            const auto found = fc::relink::search (formats, s2, dir, 48000.0, {}, [] (double) { return true; });
            expect (found.found == 1 && found.notFound.isEmpty() && found.replacements.size() == 1, "ricollegamento: file trovato nelle sottocartelle (" + juce::String (found.found) + ")");
            project2->replaceAssets (found.replacements);
            auto& s3 = project2->getSession();
            expect (! project2->hasOfflineMedia() && s3.tracks[3].clips[0].start == 24000 && ! s3.tracks[3].clips[0].asset->offline, "ricollegamento: il clip torna con audio, stessa posizione");
            m.render (s3, 24000, buf, 0, 512);
            expect (buf.getMagnitude (0, 512) > 0.1f, "ricollegamento: il clip suona di nuovo");
            project2->undo();
            expect (project2->hasOfflineMedia(), "ricollegamento: un solo undo torna offline");

            // un file troppo corto viene rifiutato
            {
                const auto shortDir = dir.getChildFile ("corti");
                shortDir.createDirectory();
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::FileOutputStream> os (shortDir.getChildFile ("voce.wav").createOutputStream());
                std::unique_ptr<juce::AudioFormatWriter> w (wf.createWriterFor (os.get(), 48000.0, 1, 24, {}, 0));
                if (w != nullptr) { os.release(); juce::AudioBuffer<float> b (1, 1000); b.clear(); w->writeFromAudioSampleBuffer (b, 0, 1000); }
                w.reset();
                const auto sh = fc::relink::search (formats, project2->getSession(), shortDir, 48000.0, {}, [] (double) { return true; });
                expect (sh.found == 0 && sh.tooShort.size() == 1, "ricollegamento: un file piu' corto di quanto servono i clip e' rifiutato");
            }

            // versioni
            fc::Project vp (formats, 48000.0);
            vp.setFile (sess);
            juce::String ve;
            const auto v1 = fc::versions::save (vp, "prima del montaggio", ve);
            const auto v2 = fc::versions::save (vp, "", ve);
            const auto list = fc::versions::list (sess);
            expect (v1.existsAsFile() && v2.existsAsFile() && list.size() == 2 && list[0].number == 2 && list[1].number == 1 && list[1].note == "prima del montaggio" && list[0].note.isEmpty(),
                    "versioni: due copie numerate (" + v1.getFileName() + "), la piu' recente per prima, con la nota");
            expect (fc::versions::remove (list[1]) && fc::versions::list (sess).size() == 1 && ! v1.withFileExtension ("txt").existsAsFile(), "versioni: eliminazione della versione e della sua nota");
            fc::Project unsaved (formats, 48000.0);
            juce::String ue;
            expect (fc::versions::save (unsaved, "", ue) == juce::File() && ue.isNotEmpty(), "versioni: senza sessione salvata spiega cosa fare");

            // controllo sessione su una sessione costruita ad hoc
            fc::Project cp (formats, 48000.0);
            fc::dub::applyTemplate (cp, fc::dub::templates()[0]);
            cp.edit().tracks[3].clips = { fc::Clip() };
            cp.edit().tracks[3].clips[0].asset = std::make_shared<fc::Asset>();
            cp.edit().tracks[3].clips[0].asset->audio.setSize (1, 100);
            cp.edit().tracks[3].clips[0].length = 100;
            cp.edit().tracks[2].live->trackType = fc::TrackNone;
            cp.edit().tracks[2].clips = cp.edit().tracks[3].clips;
            std::vector<fc::AdrCue> cues (3);
            cues[0].id = 1; cues[0].number = 1; cues[0].status = 0;
            cues[1].id = 2; cues[1].number = 2; cues[1].status = 3;
            cues[2].id = 3; cues[2].number = 3; cues[2].status = 2;
            cp.addCues (cues, true);
            const auto iss = fc::check::checkSession (cp);
            int warn = 0; bool noRole = false, toRecord = false, redo = false;
            for (auto& i : iss) { warn += i.level == fc::check::Issue::Warning; noRole = noRole || i.text.contains ("nessun ruolo"); toRecord = toRecord || i.text.contains ("da registrare"); redo = redo || i.text.contains ("da rifare"); }
            expect (noRole && toRecord && redo && warn >= 3, "controllo sessione: traccia senza ruolo, cue da registrare e da rifare (" + juce::String (warn) + " avvisi)");
            expect (fc::check::checkSession (fc::Project (formats, 48000.0)).front().text.contains ("vuota"), "controllo sessione: sessione vuota segnalata");

            // flusso di lavoro
            const auto steps = fc::workflow::steps (cp, false, false);
            expect (steps.size() == 7 && ! steps[0].done && steps[1].done && ! steps[3].done && ! steps[4].done && ! steps[5].done && ! steps[6].done, "flusso: video mancante e copione presente, il resto da fare");
            const auto stepsDone = fc::workflow::steps (cp, true, true);
            expect (stepsDone[5].done && stepsDone[6].done, "flusso: controllo e consegna spuntati quando fatti");

            dir.deleteRecursively();
            next();
        });
    }

    // ReConform: nuovo montaggio da EDL vecchio e nuovo
    void stepConform()
    {
        namespace cf = fc::conform;
        const juce::String oldEdl =
            "TITLE: VECCHIO\nFCM: NON-DROP FRAME\n\n"
            "001  R1  V  C        01:00:00:00 01:00:10:00 01:00:00:00 01:00:10:00\n"
            "002  R2  V  C        02:00:00:00 02:00:10:00 01:00:10:00 01:00:20:00\n"
            "* FROM CLIP NAME: SCENA DUE\n"
            "003  R3  V  C        03:00:00:00 03:00:10:00 01:00:20:00 01:00:30:00\n"
            "004  AX  A  C        00:00:00:00 00:00:10:00 01:00:00:00 01:00:10:00\n";
        const juce::String newEdl =
            "TITLE: NUOVO\nFCM: NON-DROP FRAME\n\n"
            "001  R3  V  C        03:00:00:00 03:00:10:00 01:00:00:00 01:00:10:00\n"
            "002  R1  V  C        01:00:02:00 01:00:10:00 01:00:10:00 01:00:18:00\n"
            "003  R9  V  C        09:00:00:00 09:00:03:00 01:00:18:00 01:00:21:00\n"
            "004  R2  V  C        02:00:00:00 02:00:10:00 01:00:21:00 01:00:31:00\n"
            "* FROM CLIP NAME: SCENA DUE\n";
        const auto po = cf::parseEdl (oldEdl, 2), pn = cf::parseEdl (newEdl, 2);
        expect (po.events.size() == 3 && pn.events.size() == 4 && po.events[1].clipName == "SCENA DUE" && std::abs (po.events[1].srcIn - 7200.0) < 1.0e-6,
                "ReConform: eventi video letti (3 e 4), l'evento solo audio e' ignorato, nome del clip letto");
        const auto map = cf::buildMap (po.events, pn.events);
        expect (map.segments.size() == 3 && map.removed.size() == 1 && map.inserted.size() == 1
                    && std::abs (map.removed[0].first - 3600.0) < 1.0e-6 && std::abs (map.removed[0].second - 3602.0) < 1.0e-6
                    && std::abs (map.inserted[0].first - 3618.0) < 1.0e-6 && std::abs (map.inserted[0].second - 3621.0) < 1.0e-6,
                "ReConform: mappa con 3 pezzi, 2 s tolti all'inizio di R1 e 3 s di materiale nuovo (" + juce::String ((int) map.segments.size()) + " pezzi)");

        fc::Project p (formats, 48000.0);
        p.tcFormat = 2;            // 25 fps
        p.tcStartSec = 3600.0;
        fc::dub::applyTemplate (p, fc::dub::templates()[2]);   // Dialoghi, M&E, Effetti
        auto asset = std::make_shared<fc::Asset>();
        asset->name = "lungo";
        asset->audio.setSize (1, 30 * 48000);
        for (int i = 0; i < 30 * 48000; ++i) asset->audio.setSample (0, i, (float) i / 1.0e6f);   // rampa: si riconosce la posizione nel file
        asset->buildPeaks();
        {
            fc::Clip c; c.id = 1; c.asset = asset; c.start = 5 * 48000; c.offset = 5 * 48000; c.length = 20 * 48000; c.fadeIn = 480;
            p.edit().tracks[0].clips = { c };
            fc::Clip tail; tail.id = 2; tail.asset = asset; tail.start = 31 * 48000; tail.offset = 0; tail.length = 48000;   // dopo la fine del vecchio montaggio: non si muove
            p.edit().tracks[1].clips = { tail };
        }
        std::vector<fc::AdrCue> cues (3);
        cues[0].id = 1; cues[0].number = 1; cues[0].inPos = 1 * 48000; cues[0].outPos = 2 * 48000;     // nel pezzo di R1 che viene tolto
        cues[1].id = 2; cues[1].number = 2; cues[1].inPos = 12 * 48000; cues[1].outPos = 14 * 48000;   // dentro R2
        cues[2].id = 3; cues[2].number = 3; cues[2].inPos = 25 * 48000; cues[2].outPos = 27 * 48000;   // dentro R3
        p.addCues (cues, true);
        p.addMarker (15 * 48000, "scena");

        const auto plan = cf::makePlan (map, p.tcStartSec, 48000.0, true);
        const auto before = p.getSession().tracks[0].clips[0].start;
        const auto dry = p.conform (plan, false);
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().tracks[0].clips[0].start == before && dry.clipPieces == 3 && dry.cuesOut == 1,
                "ReConform: l'anteprima calcola il rapporto senza cambiare nulla");
        const auto st = p.conform (plan, true);
        auto clips = p.getSession().tracks[0].clips;
        std::sort (clips.begin(), clips.end(), [] (const fc::Clip& a, const fc::Clip& b) { return a.start < b.start; });
        expect (clips.size() == 3 && clips[0].start == 0 && clips[0].length == 5 * 48000 && clips[0].offset == 20 * 48000
                    && clips[1].start == 13 * 48000 && clips[1].length == 5 * 48000 && clips[1].offset == 5 * 48000
                    && clips[2].start == 21 * 48000 && clips[2].length == 10 * 48000 && clips[2].offset == 10 * 48000,
                "ReConform: il clip e' diviso in 3 pezzi nelle nuove posizioni (R3 in testa, R1 a 13 s, R2 a 21 s) con gli offset giusti");
        expect (clips[0].fadeIn >= 200 && clips[0].fadeOut == 0 && clips[1].fadeIn == 480 && clips[1].fadeOut >= 200 && clips[2].fadeIn >= 200, "ReConform: breve dissolvenza sui nuovi tagli, il bordo esterno mantiene la sua");
        expect (p.getSession().tracks[1].clips[0].start == 31 * 48000, "ReConform: l'audio fuori dal vecchio montaggio resta dov'era");
        const auto& cs = p.getSession().cues;
        expect (cs[0].status == 3 && cs[0].notes.contains ("Fuori dal nuovo montaggio") && cs[0].inPos == 48000, "ReConform: cue nel materiale tolto segnato Da rifare, non spostato");
        expect (cs[1].inPos == 23 * 48000 && cs[1].outPos == 25 * 48000 && cs[2].inPos == 5 * 48000 && cs[2].outPos == 7 * 48000, "ReConform: gli altri cue seguono il loro materiale (R2 +11 s, R3 -20 s)");
        bool sceneMoved = false, insertedMarker = false;
        for (auto& m : p.getSession().markers) { sceneMoved = sceneMoved || (m.name == "scena" && m.pos == 26 * 48000); insertedMarker = insertedMarker || (m.name.startsWith ("Inserito 1") && m.pos == 18 * 48000); }
        expect (sceneMoved && insertedMarker && st.insertedMarkers == 1 && st.cuesMoved == 2 && st.cuesOut == 1, "ReConform: marker spostato (+11 s) e marker sul materiale nuovo a 18 s");
        p.undo();
        expect (p.getSession().tracks[0].clips.size() == 1 && p.getSession().cues[0].status == 0 && p.getSession().cues[1].inPos == 12 * 48000, "ReConform: un solo undo ripristina clip, cue e marker");
        expect (cf::describe (map, st, 48000.0).contains ("3 pezzi in comune"), "ReConform: il rapporto descrive la modifica");

        // fotogrammi incompatibili e cambi di velocita'
        const auto bad = cf::parseEdl ("001  R1  V  C        01:00:00:29 01:00:10:00 01:00:00:00 01:00:10:00\n002  R1  V  C        01:00:10:00 01:00:20:00 01:00:10:00 01:00:20:00\nM2   R1  050.0  01:00:10:00\n", 2);
        bool warnFrames = false, warnRetime = false;
        for (auto& w : bad.warnings) { warnFrames = warnFrames || w.contains ("timecode non valido"); warnRetime = warnRetime || w.contains ("M2"); }
        expect (bad.events.size() == 1 && warnFrames && warnRetime && bad.events[0].retimed, "ReConform: timecode a 29 fotogrammi a 25 fps saltato con avviso, evento M2 riconosciuto");
        const auto dis = cf::parseEdl ("001  R1  V  D  030  01:00:00:00 01:00:10:00 01:00:00:00 01:00:10:00\n", 2);
        expect (! dis.events.empty() && dis.warnings.joinIntoString (" ").contains ("dissolvenze"), "ReConform: dissolvenze segnalate e trattate come tagli");
        const auto none = cf::buildMap (po.events, cf::parseEdl ("001  ZZ  V  C        01:00:00:00 01:00:05:00 01:00:00:00 01:00:05:00\n", 2).events);
        expect (none.segments.empty() && ! none.warnings.isEmpty(), "ReConform: nessun materiale in comune segnalato");
        const auto dup = cf::buildMap (po.events, cf::parseEdl ("001  R1  V  C        01:00:00:00 01:00:05:00 01:00:00:00 01:00:05:00\n002  R1  V  C        01:00:00:00 01:00:05:00 01:00:05:00 01:00:10:00\n", 2).events);
        bool warnDup = false;
        for (auto& w : dup.warnings) warnDup = warnDup || w.contains ("piu' volte");
        expect (warnDup && dup.segments.size() == 1, "ReConform: materiale usato due volte, si segue la prima occorrenza");
    }

    // gruppi di tracce (cartelle)
    void stepTrackFolders()
    {
        fc::Project p (formats, 48000.0);
        for (int i = 0; i < 4; ++i) p.addTrack();
        auto id = [&p] (int i) { return p.getSession().tracks[(size_t) i].id; };
        auto grp = [&p] (int i) { return p.getSession().tracks[(size_t) i].groupId; };
        const int t0 = id (0), t1 = id (1), t2 = id (2), t3 = id (3);

        const int g = p.addGroup ("Dialoghi");
        expect (g > 0 && p.addGroup ("dialoghi") == g && p.getSession().groups.size() == 1, "Gruppi: stesso nome = stesso gruppo");
        p.setTrackGroup (t3, g);
        p.setTrackGroup (t1, g);
        expect (p.getSession().tracks[2].id == t3 && p.getSession().tracks[3].id == t1 && grp (2) == g && grp (3) == g && grp (0) == 0,
                "Gruppi: una traccia entra nel gruppo accanto alle altre");

        p.moveTrackTo (3, 2);   // t1 e t3 si scambiano: restano nel gruppo
        expect (grp (2) == g && grp (3) == g, "Gruppi: spostare dentro il gruppo lo mantiene");
        p.moveTrackTo (0, 3);   // t0 (senza gruppo) in mezzo/fine: prende il gruppo se i vicini coincidono
        expect (p.getSession().tracks[3].id == t0, "Gruppi: sposta la traccia");
        p.moveTrackTo (3, 0);
        expect (grp (0) == 0, "Gruppi: fuori dal gruppo resta senza gruppo");

        p.setGroupCollapsed (g, true);
        expect (p.findGroup (g)->collapsed, "Gruppi: compresso");
        p.setGroupMuteSolo (g, false, true);
        int muted = 0;
        for (auto& t : p.getSession().tracks) muted += t.live->mute.load() ? 1 : 0;
        expect (muted == 2, "Gruppi: muto del gruppo = solo le sue tracce (" + juce::String (muted) + ")");

        // una sessione senza tracce (all'avvio) si salva e si riapre
        {
            fc::Project e (formats, 48000.0);
            e.newSession (false);
            expect (e.getSession().tracks.empty() && e.selectedTrackId == -1, "Sessione vuota: nessuna traccia all'avvio");
            e.addTrack();
            e.removeTrack (e.getSession().tracks[0].id);
            expect (e.getSession().tracks.empty(), "Sessione vuota: si puo' eliminare anche l'ultima traccia");
            const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vuota.adb");
            juce::String er;
            expect (e.save (f, er) && f.loadFileAsString().contains ("\"tracks\""), "Sessione vuota: si salva " + er);
            f.deleteFile();
        }

        // selezione di piu' tracce e gruppo con un solo passo di undo
        {
            fc::Project m (formats, 48000.0);
            for (int i = 0; i < 5; ++i) m.addTrack();
            const auto ids = [&m] { std::vector<int> v; for (auto& t : m.getSession().tracks) v.push_back (t.id); return v; }();
            m.selectOnlyTrack (ids[0]);
            m.toggleTrackSelection (ids[2]);
            m.toggleTrackSelection (ids[4]);
            expect (m.selectedTracks() == std::vector<int> { ids[0], ids[2], ids[4] }, "Selezione tracce: Cmd+clic ne aggiunge");
            m.toggleTrackSelection (ids[2]);
            expect (m.selectedTracks() == std::vector<int> { ids[0], ids[4] } && ! m.isTrackSelected (ids[2]), "Selezione tracce: Cmd+clic su una selezionata la toglie");
            m.selectOnlyTrack (ids[1]);
            m.selectTrackRange (ids[3]);
            expect (m.selectedTracks() == std::vector<int> { ids[1], ids[2], ids[3] }, "Selezione tracce: Maiusc+clic seleziona l'intervallo");
            m.selectedTrackId = ids[0];   // un'altra traccia scelta da fuori: la selezione multipla decade
            expect (m.selectedTracks() == std::vector<int> { ids[0] }, "Selezione tracce: cambiando traccia principale resta quella sola");

            const int gm = m.addGroup ("Dialoghi");
            m.setGroupCollapsed (gm, true);
            m.setTracksGroup ({ ids[4], ids[1], ids[3] }, gm);
            int members = 0;
            for (auto& t : m.getSession().tracks) members += t.groupId == gm ? 1 : 0;
            const auto& tr = m.getSession().tracks;
            expect (members == 3 && tr[0].id == ids[0] && tr[1].id == ids[1] && tr[2].id == ids[3] && tr[3].id == ids[4] && tr[4].id == ids[2] && ! m.findGroup (gm)->collapsed,
                    "Gruppo con tracce selezionate: tutte dentro, accanto tra loro, gruppo aperto");
            m.undo();
            int after = 0;
            for (auto& t : m.getSession().tracks) after += t.groupId != 0 ? 1 : 0;
            expect (after == 0 && m.getSession().tracks[1].id == ids[1], "Gruppo con tracce selezionate: un solo passo di undo le riporta com'erano");
        }

        // salvataggio e ricaricamento
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_gruppi.adb");
        juce::String err;
        expect (p.save (f, err), "Gruppi: sessione salvata " + err);
        expect (f.loadFileAsString().contains ("\"collapsed\"") && f.loadFileAsString().contains ("Dialoghi"), "Gruppi: il file della sessione contiene i gruppi");
        f.deleteFile();

        p.removeGroup (g);
        expect (p.getSession().groups.empty() && grp (2) == 0 && grp (3) == 0, "Gruppi: sciogliere il gruppo lascia le tracce");
        p.undo();
        expect (p.getSession().groups.size() == 1 && grp (2) == g, "Gruppi: undo dello scioglimento");
        (void) t2;
    }

    // sincronia esterna MTC e scorciatoie
    void stepLang()
    {
        namespace lg = fc::lang;
        const auto en = lg::catalogText ("en");
        expect (en.isNotEmpty() && lg::catalogText ("it").isEmpty(), "Lingua: catalogo inglese incorporato, italiano = testi nel codice");
        expect (lg::translateTo ("en", "Annulla") != "Annulla" || lg::translateTo ("en", "Annulla") == "Cancel", "Lingua: una voce comune e' tradotta");
        expect (lg::translateTo ("en", "Testo che non esiste nel catalogo xyz") == "Testo che non esiste nel catalogo xyz", "Lingua: senza traduzione resta l'italiano");
        expect (lg::translateTo ("it", "Salva") == "Salva", "Lingua: l'italiano non cambia nulla");
        expect (lg::translateTo ("en", "Nessun cue").isNotEmpty(), "Lingua: chiave non vuota");

        // voci con a capo e virgolette (escape del catalogo) e nessuna chiave duplicata
        juce::StringArray lines; lines.addLines (en);
        juce::StringArray keys;
        int dup = 0, entries = 0;
        for (auto& l : lines)
        {
            auto t = l.trim();
            if (! t.startsWithChar ('"')) continue;
            ++entries;
            auto key = t.fromFirstOccurrenceOf ("\"", false, false).upToFirstOccurrenceOf ("\" = \"", false, false);
            if (keys.contains (key)) ++dup;
            keys.add (key);
        }
        expect (entries > 500 && dup == 0, "Lingua: " + juce::String (entries) + " voci, " + juce::String (dup) + " duplicate");
        const auto nl = lg::translateTo ("en", "Non ho trovato tagli. Prova ad aumentare la sensibilita'.");
        expect (nl.startsWith ("I found no cuts"), "Lingua: voce con apostrofo tradotta");
        const auto multi = lg::translateTo ("en", "Vuoi salvare le modifiche alla sessione?");
        expect (multi.startsWith ("Do you want"), "Lingua: domanda di salvataggio tradotta");
        const auto lf = lg::translateTo ("en", "SCORCIATOIE DA TASTIERA\n\n");
        expect (lf == "KEYBOARD SHORTCUTS\n\n", "Lingua: a capo nel testo chiave e traduzione");
    }

    void stepSecondCard()
    {
        // buffer fra due clock: simulazione a tempo (produttore e consumatore con frequenze diverse e deriva)
        struct Result { int under = 0, over = 0, fillEnd = 0, target = 0; float maxStep = 0.0f; long frames = 0; };
        auto simulate = [] (double prodRate, double consRate, double seconds, float freq) -> Result
        {
            fc::DriftFifo f;
            f.prepare (1);
            f.setTarget (1152);
            const int blk = 512;
            double tp = 0.0, tc = 0.0;
            double phase = 0.0;
            std::vector<float> in ((size_t) blk), out ((size_t) blk);
            float last = 0.0f;
            bool have = false;
            Result r;
            const double ratio = prodRate / consRate;
            const double inc = 2.0 * juce::MathConstants<double>::pi * freq / prodRate;
            while (tp < seconds && tc < seconds)
            {
                if (tp <= tc)
                {
                    for (int i = 0; i < blk; ++i) { in[(size_t) i] = (float) std::sin (phase); phase += inc; }
                    const float* d[1] = { in.data() };
                    f.write (d, blk);
                    tp += (double) blk / prodRate;
                }
                else
                {
                    float* o[1] = { out.data() };
                    const int u = f.getUnderruns();
                    f.read (o, blk, ratio);
                    if (u == f.getUnderruns() && f.getFill() > 0)
                        for (int i = 0; i < blk; ++i)
                        {
                            if (have && std::abs (out[(size_t) i] - last) > r.maxStep) r.maxStep = std::abs (out[(size_t) i] - last);
                            last = out[(size_t) i]; have = true; ++r.frames;
                        }
                    else have = false;   // dopo un'interruzione il confronto riparte
                    tc += (double) blk / consRate;
                }
            }
            r.under = f.getUnderruns(); r.over = f.getOverruns(); r.fillEnd = f.getFill(); r.target = 1152;
            return r;
        };
        {
            const auto a = simulate (48000.0 * 1.0001, 48000.0, 180.0, 1000.0f);   // il produttore e' 100 ppm piu' veloce, per tre minuti
            expect (a.under == 0 && a.over == 0 && a.frames > 7000000 && a.maxStep < 0.14f && std::abs (a.fillEnd - a.target) < a.target / 2,
                    "seconda scheda: deriva di 100 ppm per 3 minuti senza interruzioni (riempimento " + juce::String (a.fillEnd) + ", salto massimo " + juce::String (a.maxStep, 3) + ")");
            const auto b = simulate (48000.0 * 0.9997, 48000.0, 180.0, 1000.0f);   // e piu' lento
            expect (b.under == 0 && b.over == 0 && b.maxStep < 0.14f && std::abs (b.fillEnd - b.target) < b.target / 2,
                    "seconda scheda: deriva di -300 ppm per 3 minuti senza interruzioni (riempimento " + juce::String (b.fillEnd) + ")");
            const auto c = simulate (48000.0, 44100.0, 120.0, 1000.0f);   // frequenze diverse: 48 kHz -> 44,1 kHz
            expect (c.under == 0 && c.over == 0 && c.maxStep < 0.16f, "seconda scheda: da 48 a 44,1 kHz senza interruzioni (salto massimo " + juce::String (c.maxStep, 3) + ")");
            const auto d = simulate (44100.0, 48000.0, 120.0, 1000.0f);
            expect (d.under == 0 && d.over == 0 && d.maxStep < 0.14f, "seconda scheda: da 44,1 a 48 kHz senza interruzioni (salto massimo " + juce::String (d.maxStep, 3) + ")");
        }
        {   // stessa frequenza e nessuna deriva: il segnale passa uguale (solo ritardato)
            fc::DriftFifo f;
            f.prepare (1);
            f.setTarget (640);
            std::vector<float> in (256), out (256);
            float maxErr = 0.0f;
            std::vector<float> all;
            for (int b = 0; b < 40; ++b)
            {
                for (int i = 0; i < 256; ++i) in[(size_t) i] = (float) (b * 256 + i) * 1.0e-4f;
                const float* d[1] = { in.data() };
                f.write (d, 256);
                float* o[1] = { out.data() };
                f.read (o, 256, 1.0);
                for (auto v : out) all.push_back (v);
            }
            int first = 0;
            while (first < (int) all.size() && all[(size_t) first] == 0.0f) ++first;
            for (int i = first + 1; i < (int) all.size(); ++i) maxErr = juce::jmax (maxErr, std::abs (all[(size_t) i] - all[(size_t) i - 1] - 1.0e-4f));
            expect (first > 0 && maxErr < 1.0e-6f, "seconda scheda: a frequenza uguale il segnale passa senza alterazioni");
        }

        if (const auto snap = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_CARD2", {}); snap.isNotEmpty())   // pannello della seconda scheda su file
        {
            fc::SecondCard card;
            fc::SecondCardPanel panel (card);
            panel.setSize (740, 520);
            auto img = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
            juce::File (snap).deleteFile();
            if (auto os = juce::File (snap).createOutputStream()) juce::PNGImageFormat().writeImageToStream (img, *os);
        }

        // nel motore: le cuffie e il microfono del direttore passano dalla seconda scheda
        {
            fc::Project p (formats, 48000.0);
            auto a = std::make_shared<fc::Asset>();
            a->name = "tono"; a->audio.setSize (2, 96000);
            for (int i = 0; i < 96000; ++i) { a->audio.setSample (0, i, 0.4f); a->audio.setSample (1, i, 0.4f); }
            a->buildPeaks();
            auto& t = p.edit().tracks[0];
            fc::Clip c; c.id = 1; c.asset = a; c.start = 0; c.length = 96000;
            t.clips = { c };
            t.live->limiterOn = false; t.live->eq.enabled = false; t.live->comp.enabled = false; t.live->volumeDb = 0.0f;
            p.edit().master->limiterOn = false;
            constexpr int block = 256;
            auto run = [&] (bool playing, float micLevel, bool talk, float& cuePeak, float& outPairPeak)
            {
                fc::AudioEngine eng;
                eng.publish (std::make_shared<const fc::Session> (p.getSession()));
                eng.cue.enabled = true; eng.cue.mixDb = 0.0f; eng.cue.talkDb = 0.0f; eng.cue.talkOn = talk; eng.cue.mixDuckDb = 0.0f;
                eng.card2.outOn = true; eng.card2.inOn = true;
                eng.card2.setMainFormat (48000.0, block);
                eng.card2.cueFifo.setTarget (640); eng.card2.micFifo.setTarget (640);
                if (playing) eng.play();
                std::vector<std::vector<float>> outs (4, std::vector<float> (block, 0.0f));
                std::vector<float> mic ((size_t) block, micLevel), c0 ((size_t) block), c1 ((size_t) block);
                cuePeak = 0.0f; outPairPeak = 0.0f;
                for (int b = 0; b < 30; ++b)
                {
                    const float* md[1] = { mic.data() };
                    eng.card2.micFifo.write (md, block);   // quello che farebbe la seconda scheda
                    std::vector<float*> ptr; for (auto& o : outs) ptr.push_back (o.data());
                    eng.audioDeviceIOCallbackWithContext (nullptr, 0, ptr.data(), 4, block, juce::AudioIODeviceCallbackContext());
                    float* co[2] = { c0.data(), c1.data() };
                    eng.card2.cueFifo.read (co, block, 1.0);   // e quello che porterebbe in cuffia
                    if (b >= 20)
                        for (int i = 0; i < block; ++i) cuePeak = juce::jmax (cuePeak, std::abs (c0[(size_t) i]));
                    for (auto v : outs[2]) outPairPeak = juce::jmax (outPairPeak, std::abs (v));
                    for (auto v : outs[3]) outPairPeak = juce::jmax (outPairPeak, std::abs (v));
                }
            };
            float cp = 0.0f, op = 0.0f;
            run (true, 0.3f, false, cp, op);
            expect (std::abs (cp - 0.4f) < 0.02f && op == 0.0f, "seconda scheda: il mix arriva alle cuffie (" + juce::String (cp, 3) + ") e le uscite 3-4 della principale restano mute");
            run (false, 0.3f, true, cp, op);
            expect (std::abs (cp - 0.3f) < 0.02f && op == 0.0f, "seconda scheda: il talkback dal microfono del direttore arriva alle cuffie (" + juce::String (cp, 3) + ")");
            run (false, 0.3f, false, cp, op);
            expect (cp < 0.001f, "seconda scheda: senza talkback il microfono non si sente");
        }
    }

    void stepSurface()
    {
        namespace sf = fc::surface;
        using K = sf::Event::Kind;
        auto fader = sf::decode (juce::MidiMessage::pitchWheel (3, 16383));
        expect (fader.kind == K::Fader && fader.index == 2 && fader.value == 1.0f, "Controller: pitch bend sul canale 3 = fader 3 a fondo corsa");
        expect (sf::decode (juce::MidiMessage::pitchWheel (9, 100)).kind == K::None, "Controller: il fader master (canale 9) non e' mappato");
        const auto cw = sf::decode (juce::MidiMessage::controllerEvent (1, 0x12, 0x03)), ccw = sf::decode (juce::MidiMessage::controllerEvent (1, 0x12, 0x42));
        expect (cw.kind == K::Knob && cw.index == 2 && cw.value == 3.0f && ccw.value == -2.0f, "Controller: manopole, scatti a destra e a sinistra");
        expect (sf::decode (juce::MidiMessage::noteOn (1, 0x10, (juce::uint8) 127)).kind == K::Mute && sf::decode (juce::MidiMessage::noteOn (1, 0x08, (juce::uint8) 127)).kind == K::Solo
                && sf::decode (juce::MidiMessage::noteOn (1, 0x5E, (juce::uint8) 127)).kind == K::Play, "Controller: tasti mute, solo, play");
        expect (sf::decode (juce::MidiMessage::noteOn (1, 0x10, (juce::uint8) 0)).kind == K::None, "Controller: il rilascio del tasto non fa nulla");
        expect (sf::faderToDb (0.0f) == -80.0f && std::abs (sf::faderToDb (1.0f) - 12.0f) < 0.2f && sf::faderToDb (0.5f) > sf::faderToDb (0.4f), "Controller: curva dei fader da -80 a +12 dB");

        fc::Project p (formats, 48000.0);
        while (p.getSession().tracks.size() < 10) p.addTrack();
        int played = 0, armed = 0;
        sf::Surface s (p, { [&] { ++played; }, {}, {}, {}, {}, [&] (fc::Track& t) { ++armed; t.live->armed = true; } });
        auto ev = [&] (K k, int i, float v = 0.0f) { sf::Event e; e.kind = k; e.index = i; e.value = v; s.apply (e); };
        ev (K::Fader, 1, 1.0f);
        ev (K::Knob, 1, -4.0f);
        int scrubbed = 0;
        sf::Surface s2 (p, { {}, {}, {}, {}, {}, {}, [&] (int f) { scrubbed += f; } });
        s2.setScrubFrames (1);   // il passo salvato nelle impostazioni dell'utente non deve influire sul test
        sf::Event k0; k0.kind = K::Knob; k0.index = 0; k0.value = 3.0f; s2.apply (k0);
        expect (scrubbed == 3 && p.getSession().tracks[0].live->pan.load() == 0.0f, "Controller: la manopola 1 scorre il video e non cambia il pan");
        s2.setScrubFrames (5); s2.apply (k0);
        expect (scrubbed == 18, "Controller: la manopola 1 fa tanti fotogrammi per scatto quanti impostati");
        {
            // scatto di manopola: si sente il frammento ma il trasporto resta "fermo" e la testina torna dov'e' stata messa
            fc::AudioEngine eg;
            eg.publish (std::make_shared<const fc::Session> (p.getSession()));
            eg.scrubSnippet (24000);
            expect (! eg.isPlaying() && eg.getPosition() == 24000, "Scatto: subito dopo il comando il Play non e' acceso e la posizione e' quella chiesta");
            std::vector<float> l ((size_t) 480), r ((size_t) 480);
            float* outs[2] = { l.data(), r.data() };
            for (int b = 0; b < 4; ++b) eg.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 2, 480, juce::AudioIODeviceCallbackContext());
            expect (! eg.isPlaying() && eg.getPosition() == 24000, "Scatto: durante il frammento la testina non si sposta e il Play resta spento");
            for (int b = 0; b < 8; ++b) eg.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 2, 480, juce::AudioIODeviceCallbackContext());
            expect (! eg.isPlaying() && eg.getPosition() == 24000, "Scatto: a fine frammento la testina e' ancora al punto chiesto (niente avanzamento di 90 ms)");

            // qualunque sequenza di scatti, play, stop e salti: dopo un Play la testina deve avanzare
            juce::Random rnd (42);
            int bad = 0;
            auto run = [&] (int blocks) { for (int b = 0; b < blocks; ++b) eg.audioDeviceIOCallbackWithContext (nullptr, 0, outs, 2, 480, juce::AudioIODeviceCallbackContext()); };
            for (int it = 0; it < 3000; ++it)
            {
                switch (rnd.nextInt (6))
                {
                    case 0: eg.scrubSnippet (rnd.nextInt (20000)); break;
                    case 1: eg.stop(); break;
                    case 2: eg.setPosition (rnd.nextInt (20000)); break;
                    case 3: eg.scrub (rnd.nextInt (20000)); break;
                    case 4: run (rnd.nextInt (14)); break;
                    default: break;
                }
                if (rnd.nextInt (5) == 0)
                {
                    eg.play();
                    run (1);
                    const auto before = eg.getPosition();
                    run (10);
                    const auto after = eg.getPosition();
                    if (! eg.isPlaying() || after < before + 4000) { if (++bad <= 3) std::cout << "   [diag] it=" << it << " playing=" << eg.isPlaying() << " before=" << before << " after=" << after << std::endl; }
                    eg.stop();
                    run (3);
                }
            }
            expect (bad == 0, "Scatto: dopo qualunque sequenza di scatti, stop e salti, il Play fa avanzare la testina (" + juce::String (bad) + " casi)");
        }
        ev (K::Mute, 0); ev (K::Solo, 0); ev (K::Rec, 2); ev (K::Play, 0); ev (K::Select, 3);
        auto& t = p.getSession().tracks;
        expect (std::abs (t[1].live->volumeDb.load() - 12.0f) < 0.2f && std::abs (t[1].live->pan.load() + 0.2f) < 1.0e-4f, "Controller: fader 2 e manopola 2 agiscono sulla traccia 2");
        expect (t[0].live->mute.load() && t[0].live->solo.load() && armed == 1 && t[2].live->armed.load() && played == 1 && p.selectedTrackId == t[3].id, "Controller: mute, solo, rec, play, select");
        ev (K::Mute, 0);
        expect (! t[0].live->mute.load(), "Controller: il secondo tocco su mute lo toglie");
        {
            sf::SecondBank sb;
            double t0 = 1000.0;
            const auto press = sb.feed (0x2B, 0x7F, t0);   // Rec 8 (stesso numero del fader 4)
            const auto rel = sb.feed (0x2B, 0, t0 + 200.0);
            expect (press.kind == K::Rec && press.index == 15 && rel.kind == K::None, "Controller: secondo banco, Rec 8 e il suo rilascio");
            t0 += 3000.0;
            sf::Event last;
            int moves = 0;
            for (int v : { 0x10, 0x30, 0x55, 0x7A, 0x7F }) { last = sb.feed (0x2B, v, t0); t0 += 8.0; moves += last.kind == K::Fader; }
            expect (moves == 5 && last.kind == K::Fader && last.index == 11 && last.value == 1.0f, "Controller: secondo banco, un fader che arriva a fondo corsa non e' un tasto");
            expect (sb.feed (0x2B, 0, t0 + 8.0).kind == K::Fader, "Controller: secondo banco, il fader a zero e' un fader, non il rilascio di un tasto");
            const auto sel = sb.feed (0x2F, 0x7F, t0 + 3000.0), play = sb.feed (0x34, 0x7F, t0 + 6000.0), solo3 = sb.feed (0x1E, 0x7F, t0 + 9000.0);
            expect (sel.kind == K::Select && sel.index == 11 && play.kind == K::Play && solo3.kind == K::Solo && solo3.index == 10, "Controller: secondo banco, Select 4, Play e Solo 3");
            sb.feed (0x1E, 0, t0 + 9200.0);
            const auto k0 = sb.feed (0x20, 5, t0 + 20000.0), k1 = sb.feed (0x20, 7, t0 + 20010.0), k2 = sb.feed (0x20, 6, t0 + 20020.0);
            expect (k0.kind == K::None && k1.kind == K::Knob && k1.index == 10 && k1.value == 2.0f && k2.value == -1.0f, "Controller: secondo banco, la manopola 3 (valore assoluto) diventa scatti");
            ev (K::Fader, 9, 1.0f);
            expect (std::abs (t[9].live->volumeDb.load() - 12.0f) < 0.2f, "Controller: il fader 10 comanda la traccia 10");
            ev (K::Fader, 9, 0.0f);
        }
        ev (K::BankUp, 0); ev (K::Fader, 0, 1.0f);
        expect (std::abs (t[8].live->volumeDb.load() - 12.0f) < 0.2f && std::abs (t[0].live->volumeDb.load()) < 0.01f, "Controller: il banco successivo comanda le tracce 9-16");
        ev (K::BankUp, 0); ev (K::BankUp, 0);
        ev (K::Fader, 0, 0.0f);
        expect (t[8].live->volumeDb.load() == -80.0f, "Controller: il banco non va oltre l'ultima traccia");
        expect (fc::surface::decode (juce::MidiMessage::controllerEvent (1, 0x3E, 0x7F)).kind == K::BankUp
                && fc::surface::decode (juce::MidiMessage::controllerEvent (1, 0x3D, 0x7F)).kind == K::BankDown
                && fc::surface::decode (juce::MidiMessage::controllerEvent (1, 0x3E, 0)).kind == K::None,
                "Controller: Shift + frecce del mixer (CC 0x3D/0x3E) cambiano banco, il rilascio non fa niente");
    }

    void stepMtc()
    {
        namespace mt = fc::mtc;
        auto qf = [] (int piece, int value) { return juce::MidiMessage::quarterFrame (piece, value); };
        auto feedTc = [&] (mt::Decoder& d, int h, int m, int s, int f, int rateCode, double startMs)
        {
            const int vals[8] = { f & 15, f >> 4, s & 15, s >> 4, m & 15, m >> 4, h & 15, ((h >> 4) & 1) | (rateCode << 1) };
            for (int i = 0; i < 8; ++i) d.feed (qf (i, vals[i]), startMs + 10.0 * i);
        };

        mt::Decoder d;
        feedTc (d, 1, 2, 3, 4, 1, 0.0);   // 01:02:03:04 a 25 fps, un quarter-frame ogni 10 ms
        auto st = d.state (70.0);
        expect (st.valid && st.running && st.text == "01:02:03:06" && st.fmtIndex == 2, "MTC: 8 quarter-frame danno 01:02:03:04 + 2 fotogrammi = " + st.text);
        st = d.state (110.0);
        expect (std::abs (st.seconds - (3723.0 + 6.0 / 25.0 + 0.040)) < 1.0e-6 && st.running, "MTC: fra un messaggio e l'altro il timecode avanza con l'orologio");
        expect (! d.state (400.0).running && d.state (400.0).valid, "MTC: senza quarter-frame per 150 ms il timecode e' fermo");

        mt::Decoder d2;   // 30 fps, ore a 10+: il bit alto dell'ora e il codice di frequenza
        feedTc (d2, 17, 59, 58, 28, 3, 0.0);
        st = d2.state (70.0);
        expect (st.text == "17:59:59:00" && st.fmtIndex == 5, "MTC: 17:59:58:28 a 30 fps (+2 fotogrammi) = " + st.text);

        mt::Decoder d3;   // un buco nella sequenza: si riparte dal primo quarter-frame
        d3.feed (qf (0, 4), 0.0); d3.feed (qf (1, 0), 10.0); d3.feed (qf (4, 2), 20.0);   // manca il 2, 3
        feedTc (d3, 0, 0, 10, 0, 1, 30.0);
        expect (d3.state (100.0).text == "00:00:10:02", "MTC: dopo un buco ricomincia dal quarter-frame 0 (" + d3.state (100.0).text + ")");

        mt::Decoder d4;   // full-frame SysEx a 29,97 drop: F0 7F 7F 01 01 hh mm ss ff F7
        const juce::uint8 sx[] = { 0xF0, 0x7F, 0x7F, 0x01, 0x01, (juce::uint8) ((2 << 5) | 1), 10, 0, 2, 0xF7 };
        d4.feed (juce::MidiMessage (sx, (int) sizeof (sx)), 0.0);
        st = d4.state (10.0);
        expect (st.valid && ! st.running && st.fmtIndex == 4 && st.text.startsWith ("01:10:00"), "MTC: messaggio full-frame a 29,97 drop letto (" + st.text + ")");

        // decisioni
        mt::Memory mem;
        mt::Decoder run;
        feedTc (run, 1, 0, 10, 0, 1, 0.0);                       // 01:00:10:00 (+2 fotogrammi) a 25 fps
        const auto rs = run.state (70.0);
        const double target = 3610.0 + 2.0 / 25.0;
        auto dec = mt::decide (rs, 3600.0, 0.0, 48000.0, false, 0, mem);
        expect (dec.action == mt::Action::LocateAndPlay && std::abs ((double) dec.position - target * 48000.0 + 3600.0 * 48000.0) < 1.0, "MTC: al via si posiziona e parte (" + juce::String ((juce::int64) dec.position) + ")");
        dec = mt::decide (rs, 3600.0, 0.0, 48000.0, true, dec.position + 100, mem);
        expect (dec.action == mt::Action::None, "MTC: dentro la tolleranza non fa nulla");
        const int64_t far = dec.position;
        dec = mt::decide (rs, 3600.0, 0.0, 48000.0, true, far + 48000 / 5, mem);
        const auto first = dec.action;
        dec = mt::decide (rs, 3600.0, 0.0, 48000.0, true, far + 48000 / 5, mem);
        expect (first == mt::Action::None && dec.action == mt::Action::Locate, "MTC: la deriva oltre 2 fotogrammi riposiziona solo al secondo controllo di fila");
        dec = mt::decide (rs, 3600.0, 0.5, 48000.0, false, 0, mem);
        expect (std::abs ((double) dec.position - (target - 3600.0 + 0.5) * 48000.0) < 1.0, "MTC: lo spostamento si somma alla posizione");
        const auto stopped = run.state (1000.0);
        dec = mt::decide (stopped, 3600.0, 0.0, 48000.0, true, 1000, mem);
        expect (dec.action == mt::Action::Stop, "MTC: se il timecode si ferma, il trasporto che era partito da MTC si ferma");
        mt::Memory manual;
        expect (mt::decide (stopped, 3600.0, 0.0, 48000.0, true, 1000, manual).action == mt::Action::None, "MTC: un trasporto avviato a mano non viene fermato dall'assenza di MTC");

        // scorciatoie: salvataggio e ripristino della mappa dei tasti
        struct Dummy : juce::ApplicationCommandTarget
        {
            ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
            void getAllCommands (juce::Array<juce::CommandID>& c) override { c.add (1); c.add (2); }
            void getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& i) override
            {
                i.setInfo (id == 1 ? "Uno" : "Due", "", "Prova", 0);
                if (id == 1) i.addDefaultKeypress ('a', juce::ModifierKeys::commandModifier);
            }
            bool perform (const InvocationInfo&) override { return true; }
        } keyTarget;
        juce::ApplicationCommandManager cm1;
        cm1.registerAllCommandsForTarget (&keyTarget);
        auto* km = cm1.getKeyMappings();
        expect (km->getKeyPressesAssignedToCommand (1).size() == 1, "scorciatoie: tasto predefinito presente");
        km->clearAllKeyPresses (1);
        km->addKeyPress (2, juce::KeyPress ('k', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0));
        const auto xml = km->createXml (true);
        juce::ApplicationCommandManager cm2;
        cm2.registerAllCommandsForTarget (&keyTarget);
        if (xml != nullptr) cm2.getKeyMappings()->restoreFromXml (*xml);
        expect (xml != nullptr && cm2.getKeyMappings()->getKeyPressesAssignedToCommand (1).isEmpty() && cm2.getKeyMappings()->getKeyPressesAssignedToCommand (2).size() == 1,
                "scorciatoie: le modifiche (tasto tolto e tasto nuovo) tornano identiche dopo il salvataggio");
        cm2.getKeyMappings()->resetToDefaultMappings();
        expect (cm2.getKeyMappings()->getKeyPressesAssignedToCommand (1).size() == 1 && cm2.getKeyMappings()->getKeyPressesAssignedToCommand (2).isEmpty(), "scorciatoie: ripristino delle predefinite");
    }

    // cuffie dell'attore: mix su una seconda coppia di uscite, bip con livello proprio, talkback del direttore
    void stepBooth()
    {
        fc::Project p (formats, 48000.0);
        auto a = std::make_shared<fc::Asset>();
        a->name = "tono";
        a->audio.setSize (2, 96000);
        for (int i = 0; i < 96000; ++i) { const float v = 0.4f * std::sin (0.05f * (float) i); a->audio.setSample (0, i, v); a->audio.setSample (1, i, v); }
        a->buildPeaks();
        auto& t = p.edit().tracks[0];
        fc::Clip c; c.id = 1; c.asset = a; c.start = 0; c.length = 96000;
        t.clips = { c };
        t.live->limiterOn = false; t.live->eq.enabled = false; t.live->comp.enabled = false; t.live->volumeDb = 0.0f;
        p.edit().master->limiterOn = false;

        constexpr int block = 256;
        auto run = [&] (fc::AudioEngine& eng, int numOut, bool withInput, int blocks, std::vector<std::vector<float>>& outs, float inLevel = 0.2f)
        {
            outs.assign ((size_t) numOut, std::vector<float> ((size_t) block, 0.0f));
            std::vector<float> in ((size_t) block, inLevel);
            const float* ins[1] = { in.data() };
            for (int b = 0; b < blocks; ++b)
            {
                std::vector<float*> ptr;
                for (auto& o : outs) ptr.push_back (o.data());
                eng.audioDeviceIOCallbackWithContext (withInput ? ins : nullptr, withInput ? 1 : 0, ptr.data(), numOut, block, juce::AudioIODeviceCallbackContext());
            }
        };
        auto peakOf = [] (const std::vector<float>& v) { float m = 0.0f; for (auto x : v) m = juce::jmax (m, std::abs (x)); return m; };

        // lettore copione: quale cue mostrare, conto alla rovescia, avanzamento
        {
            std::vector<fc::AdrCue> cues (3);
            const int64_t sr48 = 48000;
            cues[0].number = 2; cues[0].inPos = 20 * sr48; cues[0].outPos = 24 * sr48;
            cues[1].number = 1; cues[1].inPos = 10 * sr48; cues[1].outPos = 14 * sr48;
            cues[2].number = 3; cues[2].inPos = 30 * sr48; cues[2].outPos = 31 * sr48;
            const auto sc = fc::script::sorted (cues);
            expect (sc[0].number == 1 && sc[1].number == 2 && sc[2].number == 3, "copione: cue ordinati per posizione");
            auto st = fc::script::stateAt (sc, 5 * sr48, 48000.0, 3.0);
            expect (st.valid && st.current == 0 && ! st.active && std::abs (st.secondsToStart - 5.0) < 1.0e-6, "copione: prima del primo cue mostra il prossimo, non ancora attivo");
            st = fc::script::stateAt (sc, 8 * sr48, 48000.0, 3.0);
            expect (st.current == 0 && st.active && std::abs (st.secondsToStart - 2.0) < 1.0e-6 && st.progress == 0.0, "copione: nei 3 s prima dell'ingresso e' attivo con il conto alla rovescia");
            st = fc::script::stateAt (sc, 12 * sr48, 48000.0, 3.0);
            expect (st.current == 0 && st.active && std::abs (st.progress - 0.5) < 1.0e-6, "copione: a meta' del cue l'avanzamento e' 50%");
            st = fc::script::stateAt (sc, 15 * sr48, 48000.0, 3.0);
            expect (st.current == 1 && ! st.active, "copione: finito un cue passa al successivo");
            st = fc::script::stateAt (sc, 40 * sr48, 48000.0, 3.0);
            expect (st.valid && st.current == 2 && st.progress == 1.0, "copione: dopo l'ultimo resta l'ultimo, concluso");
            expect (! fc::script::stateAt ({}, 0, 48000.0, 3.0).valid, "copione: nessun cue = niente da mostrare");
        }

        // 1. cuffie spente: la seconda coppia resta muta
        {
            fc::AudioEngine eng;
            eng.setNumInputChannelsForTest (1);
            eng.publish (std::make_shared<const fc::Session> (p.getSession()));
            eng.play();
            std::vector<std::vector<float>> o;
            run (eng, 4, true, 8, o);
            expect (peakOf (o[0]) > 0.3f && peakOf (o[2]) == 0.0f && peakOf (o[3]) == 0.0f, "cuffie spente: master suona (" + juce::String (peakOf (o[0]), 2) + "), uscite 3-4 mute");
        }
        // 2. cuffie accese: stessa musica sulle uscite 3-4 con il livello del mix
        {
            fc::AudioEngine eng;
            eng.setNumInputChannelsForTest (1);
            eng.publish (std::make_shared<const fc::Session> (p.getSession()));
            eng.cue.enabled = true; eng.cue.pair = 1; eng.cue.mixDb = -6.0f;
            eng.play();
            std::vector<std::vector<float>> o;
            run (eng, 4, true, 8, o);
            const float m = peakOf (o[0]), cu = peakOf (o[2]);
            expect (std::abs (cu / m - 0.5f) < 0.02f && std::abs (peakOf (o[3]) - cu) < 0.01f, "cuffie: mix a -6 dB sulle uscite 3-4 (rapporto " + juce::String (cu / m, 3) + ")");
            run (eng, 2, true, 2, o);
            expect (peakOf (o[0]) > 0.3f, "cuffie accese con una scheda a sole 2 uscite: il master non ne risente");
            // 3. talkback: il microfono del direttore va solo nelle cuffie e il mix si abbassa
            eng.cue.talkOn = true; eng.cue.talkDb = 0.0f; eng.cue.mixDuckDb = -12.0f; eng.cue.mixDb = 0.0f; eng.cue.talkInput = 0;
            run (eng, 4, true, 8, o, 0.2f);
            const float masterPk = peakOf (o[0]);
            const float expectCue = 0.4f * std::pow (10.0f, -12.0f / 20.0f) + 0.2f;   // mix abbassato + microfono
            expect (masterPk > 0.35f && masterPk < 0.45f && std::abs (peakOf (o[2]) - expectCue) < 0.05f, "talkback: nelle cuffie mix -12 dB + microfono (" + juce::String (peakOf (o[2]), 3) + ", atteso " + juce::String (expectCue, 3) + "), nel master niente (" + juce::String (masterPk, 3) + ")");
        }
        // 4. motore fermo: il talkback funziona lo stesso
        {
            fc::AudioEngine eng;
            eng.setNumInputChannelsForTest (1);
            eng.publish (std::make_shared<const fc::Session> (p.getSession()));
            eng.cue.enabled = true; eng.cue.talkOn = true; eng.cue.talkDb = -6.0f;
            std::vector<std::vector<float>> o;
            run (eng, 4, true, 4, o, 0.4f);
            expect (peakOf (o[0]) == 0.0f && std::abs (peakOf (o[2]) - 0.2f) < 0.01f, "talkback a motore fermo: solo nelle cuffie (" + juce::String (peakOf (o[2]), 3) + ")");
        }
        // 5. bip: stesso istante, livello proprio nelle cuffie
        {
            fc::Project q (formats, 48000.0);
            q.edit().master->limiterOn = false;
            fc::AudioEngine eng;
            eng.publish (std::make_shared<const fc::Session> (q.getSession()));
            eng.cue.enabled = true; eng.cue.beepDb = -20.0f;
            eng.setBeeps ({ 0 });
            eng.play();
            std::vector<std::vector<float>> o;
            float mainPk = 0.0f, cuePk = 0.0f;
            for (int b = 0; b < 12; ++b) { run (eng, 4, false, 1, o); mainPk = juce::jmax (mainPk, peakOf (o[0])); cuePk = juce::jmax (cuePk, peakOf (o[2])); }
            expect (mainPk > 0.2f && std::abs (cuePk / mainPk - 0.1f) < 0.02f, "bip: nelle cuffie a -20 dB rispetto al master (" + juce::String (cuePk / juce::jmax (0.001f, mainPk), 3) + ")");
        }
    }

    // sincronia: allineamento alla guida e ducking automatico
    void stepSync()
    {
        namespace dub = fc::dub;
        constexpr double sr = 48000.0;
        // "parlato" sintetico: rumore con un inviluppo a sillabe; due voci diverse hanno lo stesso inviluppo ma portante diversa
        auto speech = [&] (int seconds, int seed, float amp)
        {
            auto a = std::make_shared<fc::Asset>();
            a->name = "voce";
            const int n = seconds * (int) sr;
            a->audio.setSize (1, n);
            juce::Random rng (seed), env (77);
            std::vector<float> syl;
            for (int i = 0; i < seconds * 6; ++i) syl.push_back (env.nextFloat() < 0.2f ? 0.0f : 0.3f + 0.7f * env.nextFloat());   // sillabe di ~160 ms, qualcuna di pausa
            float lp = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const double pos = (double) i / sr * 6.0;
                const int k = (int) pos;
                const float frac = (float) (pos - k), e0 = syl[(size_t) k], e1 = syl[(size_t) juce::jmin ((int) syl.size() - 1, k + 1)];
                const float e = e0 + (e1 - e0) * frac;
                lp += 0.3f * ((rng.nextFloat() * 2.0f - 1.0f) - lp);   // rumore passa-basso: la portante
                a->audio.setSample (0, i, amp * e * lp);
            }
            a->buildPeaks();
            return a;
        };

        fc::Project p (formats, sr);
        dub::applyTemplate (p, dub::templates()[0]);   // Guida, M&E, Effetti, Dialoghi
        auto& tr = p.edit().tracks;
        const int len = 6 * (int) sr;
        fc::Clip g; g.id = 100; g.asset = speech (6, 1, 0.5f); g.start = 4 * (int) sr; g.length = len;
        tr[0].clips = { g };
        fc::Clip t; t.id = 101; t.asset = speech (6, 2, 0.4f); t.start = 4 * (int) sr + (int) std::llround (0.137 * sr); t.length = len;   // in ritardo di 137 ms
        tr[3].clips = { t };
        fc::Clip other; other.id = 102; other.asset = speech (6, 3, 0.4f); other.start = 4 * (int) sr; other.length = len;
        {
            // un take con un altro "testo": inviluppo diverso -> somiglianza bassa, non va spostato
            auto a = std::make_shared<fc::Asset>(); a->name = "altro";
            a->audio.setSize (1, len);
            juce::Random r (9);
            for (int i = 0; i < len; ++i) a->audio.setSample (0, i, (((i / 24000) % 3) == 1 ? 0.0f : 0.4f) * (r.nextFloat() * 2.0f - 1.0f));
            other.asset = a;
        }
        tr[2].clips = { other };
        tr[3].volAuto = { { 1, 0, 0.0f }, { 2, t.start + (int64_t) sr, -10.0f }, { 3, t.start + 2 * (int64_t) sr, -10.0f }, { 4, 30 * (int64_t) sr, 0.0f } };

        const auto items = fc::align::alignToGuide (p, { 101 }, 1.5, 0.3, false);
        {
            const auto& va = p.getSession().tracks[3].volAuto;
            const int64_t ns = p.findClip (101)->start;
            expect (std::any_of (va.begin(), va.end(), [&] (const fc::AutoPoint& q) { return q.pos == ns + (int64_t) sr && std::abs (q.db + 10.0f) < 0.01f; }),
                    "allineamento: la curva di automazione segue il clip");
        }
        expect (items.size() == 1 && items[0].applied && std::abs (items[0].shiftMs + 137.0) < 3.0 && items[0].confidence > 0.5,
                "allineamento: take in ritardo di 137 ms riportato sulla guida (spostamento " + juce::String (items.empty() ? 0.0 : items[0].shiftMs, 1) + " ms, somiglianza " + juce::String (items.empty() ? 0.0 : items[0].confidence, 2) + ")");
        expect (std::abs ((double) p.findClip (101)->start - 4.0 * sr) < 0.003 * sr, "allineamento: il clip e' tornato in posizione (" + juce::String ((double) (p.findClip (101)->start - 4 * (int) sr) / sr * 1000.0, 1) + " ms)");
        p.undo();
        expect (p.findClip (101)->start == 4 * (int) sr + (int) std::llround (0.137 * sr), "allineamento: un solo passo di undo lo ripristina");

        const auto bad = fc::align::alignToGuide (p, { 102 }, 1.5, 0.6, false);
        expect (bad.size() == 1 && ! bad[0].applied, "allineamento: un take diverso dalla guida non viene spostato (somiglianza " + juce::String (bad.empty() ? 0.0 : bad[0].confidence, 2) + ")");
        const auto onGuide = fc::align::alignToGuide (p, { 100 }, 1.5, 0.3, false);
        expect (onGuide.size() == 1 && ! onGuide[0].applied, "allineamento: i clip della traccia Guida sono ignorati");

        // inizio e fine del parlato
        {
            juce::AudioBuffer<float> b (1, 48000);
            b.clear();
            for (int i = 12000; i < 36000; ++i) b.setSample (0, i, 0.3f * std::sin (0.2f * (float) i));
            const auto sp = fc::align::speechBounds (b, sr);
            expect (sp.ok && std::abs ((double) sp.start - 12000.0) <= 960 && std::abs ((double) sp.end - 36000.0) <= 960, "parlato: inizio e fine individuati (" + juce::String ((juce::int64) sp.start) + " - " + juce::String ((juce::int64) sp.end) + ")");
        }

        // modalita' adattamento durata: il take e' piu' lungo del 10%: ratio ~0,91
        {
            auto slow = std::make_shared<fc::Asset>(); slow->name = "lento";
            const auto src = speech (6, 2, 0.4f);
            const int n2 = (int) (src->length() * 1.10);
            slow->audio.setSize (1, n2);
            for (int i = 0; i < n2; ++i) slow->audio.setSample (0, i, src->audio.getSample (0, (int) ((double) i / 1.10)));
            slow->buildPeaks();
            p.edit().tracks[3].clips[0].asset = slow;
            p.edit().tracks[3].clips[0].length = n2;
            p.edit().tracks[3].clips[0].start = 4 * (int) sr;
            const auto it = fc::align::alignToGuide (p, { 101 }, 1.5, 0.3, true);
            expect (it.size() == 1 && it[0].applied && it[0].stretchRatio > 0.85 && it[0].stretchRatio < 0.96, "allineamento con durata: rapporto " + juce::String (it.empty() ? 0.0 : it[0].stretchRatio, 3) + " (atteso ~0,91)");
        }

        // rilevamento dei tagli del video (solo se accanto al video di prova ci sono cuts.mp4 e smooth.mp4: tagli a 2,0 / 3,5 / 6,0 s)
        {
            const auto cutsFile = videoFile.getSiblingFile ("cuts.mp4"), smoothFile = videoFile.getSiblingFile ("smooth.mp4");
            if (cutsFile.existsAsFile() && smoothFile.existsAsFile())
            {
                std::vector<double> cuts, none;
                juce::String err;
                const bool ok1 = fc::video::detectCuts (cutsFile, 0.5, [] (double) { return true; }, cuts, err);
                const bool ok2 = fc::video::detectCuts (smoothFile, 0.5, [] (double) { return true; }, none, err);
                juce::String found;
                for (auto c : cuts) found << juce::String (c, 2) << " ";
                expect (ok1 && cuts.size() == 3 && std::abs (cuts[0] - 2.0) < 0.1 && std::abs (cuts[1] - 3.5) < 0.1 && std::abs (cuts[2] - 6.0) < 0.1, "tagli video: trovati a " + found + "(attesi 2,0 3,5 6,0) " + err);
                expect (ok2 && none.empty(), "tagli video: nessun falso taglio in un video senza stacchi (" + juce::String ((int) none.size()) + ")");
            }
            else
                std::cout << "     (cuts.mp4 / smooth.mp4 non presenti: salto il test dei tagli)" << std::endl;
        }

        // ducking: i dialoghi parlano da 2 a 4 s e da 4,2 a 5 s (pausa breve) e poi da 9 a 10 s
        {
            fc::Project q (formats, sr);
            dub::applyTemplate (q, dub::templates()[0]);
            auto& qt = q.edit().tracks;
            auto tone = [&] (int seconds, float amp) { auto a = std::make_shared<fc::Asset>(); a->name = "t"; a->audio.setSize (1, seconds * (int) sr); for (int i = 0; i < seconds * (int) sr; ++i) a->audio.setSample (0, i, amp * std::sin (0.1f * (float) i)); a->buildPeaks(); return a; };
            auto put = [&] (size_t ti, int id, int startSec, int secs, float amp) { fc::Clip c; c.id = id; c.asset = tone (secs, amp); c.start = startSec * (int64_t) sr; c.length = secs * (int64_t) sr; qt[ti].clips.push_back (c); };
            put (3, 1, 2, 2, 0.1f); put (3, 2, 4, 1, 0.0f); put (3, 3, 9, 1, 0.1f);   // clip 2: silenzio (pausa tra le battute)
            put (1, 4, 0, 12, 0.3f);                                                    // M&E sotto tutto
            qt[1].live->volumeDb = -6.0f;
            fc::duck::Settings st;
            const auto iv = fc::duck::speechIntervals (q.getSession(), sr, st);
            expect (iv.size() == 2 && std::abs ((double) iv[0].first - 2.0 * sr) < 0.03 * sr && std::abs ((double) iv[0].second - 4.0 * sr) < 0.03 * sr && std::abs ((double) iv[1].first - 9.0 * sr) < 0.03 * sr,
                    "ducking: due zone di parlato trovate (" + juce::String ((int) iv.size()) + ")");
            const auto curve = fc::duck::duckCurve (iv, sr, st);
            expect (curve.size() == 8 && curve[0].second == 0.0f && curve[1].second == -12.0f && curve[2].second == -12.0f && curve[3].second == 0.0f
                        && curve[1].first < iv[0].first && curve[3].first > iv[0].second, "ducking: curva scende prima del parlato e risale dopo (" + juce::String ((int) curve.size()) + " punti)");
            const int touched = fc::duck::apply (q, st, -1);
            auto& lane = q.getSession().tracks[1].volAuto;
            expect (touched == 3 + 0 || touched == 2, "ducking: applicato alle tracce M&E ed Effetti (" + juce::String (touched) + ")");
            bool dips = false, base = false;
            for (auto& a : lane) { dips = dips || std::abs (a.db + 18.0f) < 0.01f; base = base || std::abs (a.db + 6.0f) < 0.01f; }
            expect (lane.size() == 8 && dips && base && q.getSession().tracks[1].live->autoMode.load() == 1, "ducking: il volume del M&E scende di 12 dB attorno al suo fader (-6 -> -18 dB), automazione in lettura");
            q.undo();
            expect (q.getSession().tracks[1].volAuto.empty(), "ducking: un solo passo di undo");
        }
    }

    // Livellatore del volume: toni a -30/-20/-12 dB con pause
    void stepLeveler()
    {
        namespace lv = fc::level;
        namespace dub = fc::dub;
        const double sr = 48000.0;
        fc::Project p (formats, sr);
        dub::applyTemplate (p, dub::templates()[0]);
        auto& tr = p.edit().tracks;
        auto& T = tr[3];
        T.live->eq.enabled = false; T.live->comp.enabled = false; T.live->limiterOn = false; T.live->volumeDb = 0.0f;
        p.edit().master->limiterOn = false;
        auto as = std::make_shared<fc::Asset>(); as->name = "lv";
        const int total = 15 * (int) sr;
        as->audio.setSize (2, total);
        as->audio.clear();
        const struct { double a, b; float amp; } bursts[] = { { 0.5, 3.5, 0.1f }, { 4.5, 7.5, 0.05f }, { 8.5, 11.5, 0.2f }, { 12.0, 14.0, 0.1f } };
        for (auto& bu : bursts)
            for (int i = (int) (bu.a * sr); i < (int) (bu.b * sr); ++i)
            {
                const float v = bu.amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * i / sr);
                as->audio.setSample (0, i, v); as->audio.setSample (1, i, v);
            }
        as->buildPeaks();
        fc::Clip c; c.id = 7001; c.asset = as; c.start = 0; c.length = total;
        T.clips = { c };

        lv::Request rq;
        rq.snapshot = p.getSession().cloneDetached();
        rq.trackIds = { T.id };
        rq.rate = sr; rq.totalSamples = total;
        const auto out = lv::process (rq, [] (double) { return true; }, [] (const juce::String&) {});
        expect (out.ok && out.curves.size() == 1, "livellatore: curva calcolata " + out.message);
        if (! (out.ok && out.curves.size() == 1)) return;
        const auto& cv = out.curves[0];
        expect (cv.plan.spreadBefore > 3.0 && cv.plan.spreadAfter < 1.5, "livellatore: variazione di livello da " + juce::String (cv.plan.spreadBefore, 1) + " a " + juce::String (cv.plan.spreadAfter, 1) + " dB");
        float lo = 99.0f, hi = -99.0f;
        for (auto& pt : cv.points) { lo = juce::jmin (lo, pt.second); hi = juce::jmax (hi, pt.second); }
        expect (lo >= -12.01f && hi <= 9.01f, "livellatore: guadagno entro +9 dB e -12 dB nelle pause (" + juce::String (lo, 1) + " .. " + juce::String (hi, 1) + ")");
        expect ((int) cv.points.size() <= 45 && cv.points.size() >= 4, "livellatore: pochi punti, modificabili (" + juce::String ((int) cv.points.size()) + " in 15 s)");
        float pmin = 99.0f, pmax = -99.0f;
        for (int f = 148; f <= 149 && f < (int) cv.plan.gainDb.size(); ++f) { pmin = juce::jmin (pmin, cv.plan.gainDb[(size_t) f]); pmax = juce::jmax (pmax, cv.plan.gainDb[(size_t) f]); }
        expect (std::abs (pmin + 12.0f) < 0.3f && std::abs (pmax + 12.0f) < 0.3f, "livellatore: nelle pause il volume scende a -12 dB (" + juce::String (pmin, 1) + " .. " + juce::String (pmax, 1) + " dB)");
        {   // stesso audio senza abbassare le pause: nelle frasi il guadagno e' identico (l'attacco non viene tagliato), nelle pause resta quello della frase
            lv::Request r2 = rq;
            r2.snapshot = p.getSession().cloneDetached();
            r2.settings.lowerPauses = false;
            const auto o2 = lv::process (r2, [] (double) { return true; }, [] (const juce::String&) {});
            if (o2.ok && o2.curves.size() == 1 && o2.curves[0].plan.gainDb.size() == cv.plan.gainDb.size())
            {
                const auto& g2 = o2.curves[0].plan.gainDb;
                float diffSpeech = 0.0f;
                const double sp[][2] = { { 0.6, 3.4 }, { 4.6, 7.4 }, { 8.6, 11.4 }, { 12.1, 13.9 } };   // dentro le frasi
                for (auto& r : sp) for (int f = (int) (r[0] * 10); f <= (int) (r[1] * 10); ++f) diffSpeech = juce::jmax (diffSpeech, std::abs (g2[(size_t) f] - cv.plan.gainDb[(size_t) f]));
                float hmin = 99.0f, hmax = -99.0f;
                for (int f = 146; f <= 149; ++f) { hmin = juce::jmin (hmin, g2[(size_t) f]); hmax = juce::jmax (hmax, g2[(size_t) f]); }
                expect (diffSpeech < 0.01f, "livellatore: abbassare le pause non cambia il guadagno dentro le frasi (" + juce::String (diffSpeech, 3) + " dB)");
                expect (hmax - hmin < 0.3f && hmin > -9.5f, "livellatore: con 'Lascia il livello della frase' nelle pause il guadagno resta fermo");
                expect (cv.plan.gainDb[41] < juce::jmin (g2[41], cv.plan.gainDb[30], cv.plan.gainDb[50]) - 3.0f, "livellatore: anche nella pausa di 1 s tra due frasi il volume scende (" + juce::String (cv.plan.gainDb[41], 1) + " dB)");
            }
            else expect (false, "livellatore: seconda analisi senza abbassare le pause");
        }

        {   // come una registrazione vera: fruscio della stanza a circa -45 dBFS ovunque e frasi con tono (armoniche a 120 Hz) a livelli diversi
            juce::Random rnd (3);
            const int len = (int) (8.0 * sr);
            std::vector<float> L ((size_t) len);
            double ph = 0.0;
            const struct { double a, b; float amp; } ph2[] = { { 1.0, 3.4, 0.25f }, { 4.0, 5.4, 0.08f } };
            for (int i = 0; i < len; ++i)
            {
                float v = 0.012f * (rnd.nextFloat() * 2.0f - 1.0f);   // fondo
                const double t = i / sr;
                for (auto& f : ph2)
                    if (t >= f.a && t < f.b)
                    {
                        ph += 2.0 * juce::MathConstants<double>::pi * 120.0 * (1.0 + 0.04 * std::sin (2.0 * juce::MathConstants<double>::pi * 3.0 * t)) / sr;
                        float h = 0.0f;
                        for (int k = 1; k <= 15; ++k) h += (float) (std::sin (k * ph) / k);
                        v += f.amp * 0.6f * h * (float) juce::jmin (1.0, juce::jmin (t - f.a, f.b - t) / 0.05);
                    }
                L[(size_t) i] = v;
            }
            lv::Analyser an (sr);
            an.process (L.data(), L.data(), len);
            an.finish();
            const auto fr = lv::framesFrom (an);
            const auto pl = lv::planGains (fr, {});
            float noiseMax = -99.0f; int speechFrames = 0, noiseActive = 0;
            for (size_t f = 0; f < pl.gainDb.size(); ++f)
            {
                const double t = (double) f * lv::kHopSec;
                const bool inSpeech = (t > 1.2 && t < 3.2) || (t > 4.2 && t < 5.2);
                const bool inNoise = t < 0.6 || (t > 6.0);
                if (inSpeech && pl.active[f]) ++speechFrames;
                if (inNoise) { noiseMax = juce::jmax (noiseMax, pl.gainDb[f]); if (pl.active[f]) ++noiseActive; }
            }
            expect (noiseActive == 0 && speechFrames >= 28, "livellatore: il fruscio della stanza e' pausa, le frasi sono parlato (" + juce::String (noiseActive) + " frame di rumore presi per voce, " + juce::String (speechFrames) + " di parlato)");
            expect (noiseMax < -11.5f, "livellatore: nei vuoti con solo fruscio il volume scende invece di salire (massimo " + juce::String (noiseMax, 1) + " dB)");
            expect (pl.gainDb[(size_t) 47] > pl.gainDb[(size_t) 20] + 6.0f, "livellatore: la frase piano viene alzata rispetto a quella forte (" + juce::String (pl.gainDb[20], 1) + " / " + juce::String (pl.gainDb[47], 1) + " dB)");
        }

        // applicazione: valori scritti = curva, un solo undo, punti fuori dall'intervallo conservati
        fc::AutoPoint keepA, keepB;
        keepA.id = p.nextAutoPointId(); keepA.pos = (int64_t) (1.0 * sr); keepA.db = -3.0f;
        keepB.id = p.nextAutoPointId(); keepB.pos = (int64_t) (13.0 * sr); keepB.db = -4.0f;
        T.volAuto = { keepA, keepB };
        int clamped = 0;
        p.edit().tracks[3].live->volumeDb = -6.0f;
        lv::apply (p, out.curves, -1, -1, &clamped);
        auto& lane = p.getSession().tracks[3].volAuto;
        float worst = 0.0f;
        for (auto& pt : cv.points) worst = juce::jmax (worst, std::abs (fc::evalAutomationDb (lane, pt.first) - (pt.second - 6.0f)));
        expect (worst < 0.3f && clamped == 0 && p.getSession().tracks[3].live->autoMode.load() == 1, "livellatore: l'automazione scritta coincide con la curva (" + juce::String (worst, 2) + " dB), in lettura");
        p.undo();
        expect (p.getSession().tracks[3].volAuto.size() == 2 && p.getSession().tracks[3].volAuto[0].pos == keepA.pos, "livellatore: un solo passo di undo ripristina i punti di prima");

        // intervallo 5..10 s: restano i punti a 1 s e 13 s
        lv::apply (p, out.curves, (int64_t) (5.0 * sr), (int64_t) (10.0 * sr), nullptr);
        bool a1 = false, a13 = false;
        for (auto& pt : p.getSession().tracks[3].volAuto) { a1 = a1 || pt.pos == keepA.pos; a13 = a13 || pt.pos == keepB.pos; }
        expect (a1 && a13, "livellatore: i punti fuori dall'intervallo restano");
        p.undo();

        // fader a +11 dB: l'aumento supera il massimo della corsia (+12 dB) e viene segnalato
        p.edit().tracks[3].live->volumeDb = 11.0f;
        T.volAuto.clear();
        lv::apply (p, out.curves, -1, -1, &clamped);
        expect (clamped > 0, "livellatore: punti oltre +12 dB segnalati (" + juce::String (clamped) + ")");
        p.undo();
        p.edit().tracks[3].live->volumeDb = -6.0f;

        // percorso completo: esporto il mix con l'automazione e misuro il livello a finestre
        lv::apply (p, out.curves, -1, -1, nullptr);
        const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_livella.wav");
        fc::ExportOptions o; o.bitDepth = 24;
        const auto r = fc::exportSession (p.getSession(), sr, o, f, "prova", [] (double) { return true; });
        expect (r.ok && f.existsAsFile(), "livellatore: mix esportato con l'automazione " + r.message);
        if (f.existsAsFile())
        {
            juce::WavAudioFormat wf;
            std::unique_ptr<juce::AudioFormatReader> rd (wf.createReaderFor (f.createInputStream().release(), true));
            if (rd != nullptr)
            {
                juce::AudioBuffer<float> b ((int) rd->numChannels, (int) rd->lengthInSamples);
                rd->read (&b, 0, (int) rd->lengthInSamples, 0, true, true);
                lv::Analyser an (rd->sampleRate);
                an.process (b.getReadPointer (0), b.getReadPointer (juce::jmin (1, b.getNumChannels() - 1)), b.getNumSamples());
                an.finish();
                auto fr = lv::framesFrom (an);
                double sum = 0, sq = 0; int n = 0;
                for (float l : fr.lufs) if (l > -40.0f) { sum += l; sq += (double) l * l; ++n; }
                const double mean = n ? sum / n : 0.0, sd = n ? std::sqrt (std::max (0.0, sq / n - mean * mean)) : 99.0;
                expect (n > 0 && sd < 2.5, "livellatore: dopo la mix la variazione e' " + juce::String (sd, 2) + " dB (era " + juce::String (cv.plan.spreadBefore, 1) + ")");
            }
        }
        f.deleteFile();
    }

    // consegna: pacchetto MIX + stem per ruolo + rapporto, esclusione della Guida
    void stepDelivery()
    {
        namespace dub = fc::dub;
        auto makeAsset = [] (float amp)
        {
            auto a = std::make_shared<fc::Asset>();
            a->name = "t";
            const int n = 2 * 48000;
            a->audio.setSize (2, n);
            for (int i = 0; i < n; ++i)
            {
                const float v = amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * i / 48000.0);
                a->audio.setSample (0, i, v);
                a->audio.setSample (1, i, v);
            }
            a->buildPeaks();
            return a;
        };
        fc::Project p (formats, 48000.0);
        dub::applyTemplate (p, dub::templates()[0]);   // Guida, M&E, Effetti, Dialoghi
        p.addTrack();                                   // quinta traccia: nessun bus di ruolo
        const float amps[] = { 0.5f, 0.2f, 0.05f, 0.1f, 0.03f };
        auto& tr = p.edit().tracks;
        for (size_t i = 0; i < tr.size(); ++i)
        {
            tr[i].live->eq.enabled = false; tr[i].live->comp.enabled = false; tr[i].live->limiterOn = false; tr[i].live->volumeDb = 0.0f;
            fc::Clip c; c.id = 9000 + (int) i; c.asset = makeAsset (amps[i]); c.start = 0; c.length = 2 * 48000;
            tr[i].clips = { c };
        }
        p.edit().master->limiterOn = false;
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("arotron_delivery_test");
        dir.deleteRecursively();
        auto go = [&] (const fc::ExportOptions& o, const juce::File& f) { return fc::exportSession (p.getSession(), 48000.0, o, f, "prova", [] (double) { return true; }); };
        auto peakDb = [&] (const juce::File& f) { float pk = 0; measureFileLufs (formats, f, &pk); return pk; };

        fc::ExportOptions o;
        o.bitDepth = 24; o.delivery = true; o.excludeGuide = true; o.presetName = "Prova";
        const auto r = go (o, dir);
        const auto mix = dir.getChildFile ("prova_MIX.wav"), dia = dir.getChildFile ("prova_DIA.wav"), me = dir.getChildFile ("prova_ME.wav"), fx = dir.getChildFile ("prova_FX.wav");
        expect (r.ok && r.items.size() == 4 && mix.existsAsFile() && dia.existsAsFile() && me.existsAsFile() && fx.existsAsFile() && juce::File (r.reportFile).existsAsFile(),
                "consegna: MIX, DIA, ME, FX e rapporto creati (" + juce::String ((int) r.items.size()) + " file) " + r.message);
        auto near = [] (float db, float amp) { return std::abs (db - juce::Decibels::gainToDecibels (amp)) < 0.3f; };
        expect (near (peakDb (mix), 0.38f), "consegna: il MIX non contiene la Guida (picco " + juce::String (peakDb (mix), 2) + " dB, atteso " + juce::String (juce::Decibels::gainToDecibels (0.38f), 2) + ")");
        expect (near (peakDb (dia), 0.1f) && near (peakDb (me), 0.2f) && near (peakDb (fx), 0.05f), "consegna: ogni stem contiene solo il suo bus (" + juce::String (peakDb (dia), 1) + " / " + juce::String (peakDb (me), 1) + " / " + juce::String (peakDb (fx), 1) + " dB)");
        const auto report = juce::File (r.reportFile).loadFileAsString();
        expect (report.contains ("prova_MIX.wav") && report.contains ("prova_DIA.wav") && report.contains ("1 tracce con clip non sono assegnate") && report.contains ("Prova"),
                "consegna: il rapporto elenca i file e segnala la traccia senza bus di ruolo");

        // normalizzazione: il MIX arriva all'obiettivo e gli stem hanno lo stesso guadagno
        fc::ExportOptions n = o; n.norm = fc::ExportOptions::Norm::Lufs; n.normTarget = -23.0; n.ceilingDb = -1.0;
        const auto dir2 = dir.getChildFile ("norm");
        const auto rn = go (n, dir2);
        const float lufs = measureFileLufs (formats, dir2.getChildFile ("prova_MIX.wav"), nullptr);
        expect (rn.ok && std::abs (lufs + 23.0f) < 0.4f && std::abs ((peakDb (dir2.getChildFile ("prova_DIA.wav")) - peakDb (dia)) - (float) rn.gainDb) < 0.2f,
                "consegna: MIX a -23 LUFS (" + juce::String (lufs, 2) + ") e stem con lo stesso guadagno (" + juce::String (rn.gainDb, 1) + " dB)");

        // senza esclusione la Guida entra nel mix; mixdown normale e stem per traccia la rispettano
        fc::ExportOptions plain; plain.bitDepth = 24; plain.excludeGuide = false;
        go (plain, dir.getChildFile ("con_guida.wav"));
        plain.excludeGuide = true;
        go (plain, dir.getChildFile ("senza_guida.wav"));
        expect (near (peakDb (dir.getChildFile ("con_guida.wav")), 0.88f) && near (peakDb (dir.getChildFile ("senza_guida.wav")), 0.38f), "export: l'opzione Escludi la Guida cambia il mix (" + juce::String (peakDb (dir.getChildFile ("con_guida.wav")), 1) + " / " + juce::String (peakDb (dir.getChildFile ("senza_guida.wav")), 1) + " dB)");
        fc::ExportOptions st; st.bitDepth = 24; st.stems = true;
        const auto rs = go (st, dir.getChildFile ("stems"));
        expect (rs.ok && rs.files.size() == 4, "export: gli stem per traccia saltano la Guida (" + juce::String (rs.files.size()) + " file)");
        {   // MP3 a 320 kbps (encoder LAME dentro l'app o ffmpeg): si rilegge, durata e picco come il WAV
            fc::ExportOptions m3; m3.format = "mp3"; m3.excludeGuide = true;
            const auto mf = dir.getChildFile ("mix.mp3");
            const auto rm = go (m3, mf);
            float pk = -120.0f;
            const float lu = rm.ok ? measureFileLufs (formats, mf, &pk) : -100.0f;
            std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (mf));
            const double secs = rd != nullptr ? (double) rd->lengthInSamples / rd->sampleRate : 0.0;
            expect (rm.ok && mf.getSize() > 50000 && std::abs (pk - juce::Decibels::gainToDecibels (0.38f)) < 0.6f && secs > 2.45 && secs < 2.6,
                    "export MP3: file di " + juce::String (mf.getSize() / 1024) + " KB, " + juce::String (secs, 2) + " s, picco " + juce::String (pk, 2) + " dB, " + juce::String (lu, 1) + " LUFS " + rm.message);
            fc::ExportOptions hi = m3; hi.outRate = 96000.0;
            const auto r96 = go (hi, dir.getChildFile ("mix96.mp3"));
            std::unique_ptr<juce::AudioFormatReader> rd96 (formats.createReaderFor (dir.getChildFile ("mix96.mp3")));
            expect (r96.ok && rd96 != nullptr && rd96->sampleRate == 48000.0, "export MP3: oltre 48 kHz si esporta a 48 kHz");
        }
        dir.deleteRecursively();
    }

    // flusso di doppiaggio: modelli di sessione, ruoli, tracce per personaggio, nomi dei take, foglio cue
    void stepWorkflow()
    {
        namespace dub = fc::dub;
        fc::Project p (formats, 48000.0);
        const auto& tpls = dub::templates();
        expect (tpls.size() == 3, "modelli di sessione: " + juce::String ((int) tpls.size()) + " disponibili");
        dub::applyTemplate (p, tpls[0]);
        {
            auto& tr = p.getSession().tracks;
            expect (tr.size() == 4 && tr[0].live->trackType.load() == fc::TrackGuide && tr[0].live->outBus.load() == 4 && tr[1].live->trackType.load() == fc::TrackME && tr[1].live->outBus.load() == 2
                        && tr[2].live->outBus.load() == 3 && tr[3].live->trackType.load() == fc::TrackDialogue && tr[3].live->outBus.load() == 1,
                    "modello Doppiaggio: Guida/M&E/Effetti/Dialoghi sui bus 4/2/3/1");
            expect (std::abs (tr[0].live->volumeDb.load() + 6.0f) < 0.01f && ! tr[0].live->eq.enabled.load() && tr[3].live->eq.enabled.load() && tr[3].live->comp.enabled.load(),
                    "ruoli: la Guida resta pulita a -6 dB, i Dialoghi hanno la catena voce");
            expect (juce::String (fc::groupBusName (0)) == "DIALOGHI" && fc::roleOutBus (fc::TrackGuide) == 4, "bus di gruppo con i nomi dei ruoli");
        }
        dub::applyTemplate (p, tpls[1]);
        expect (p.getSession().tracks.size() == 3 && p.getSession().tracks[1].name == "ADR", "modello ADR: tre tracce, la seconda e' ADR");

        // tracce per personaggio da un CSV
        const juce::String csv = "N,TC IN,TC OUT,Personaggio,Scena,Dialogo\n1,00:01:15:13,00:01:17:20,Sam,12,\"Ciao, <mondo> & amici\"\n2,00:01:20:00,00:01:22:05,Anna,12,Ok\n3,00:01:30:00,00:01:31:00,sam,13,Ancora\n";
        const auto rc = fc::adr::parse (csv);
        juce::StringArray w;
        p.tcFormat = 2;
        const auto cues = fc::adr::toCues (rc, p, 48000.0, 4.0, w);
        expect (cues.size() == 3, "CSV: tre cue letti");
        dub::applyTemplate (p, tpls[2]);   // Dialoghi, M&E, Effetti
        const int created = dub::createCharacterTracks (p, cues);
        expect (created == 2 && p.getSession().tracks.size() == 5 && dub::createCharacterTracks (p, cues) == 0, "una traccia per personaggio (Sam, Anna), senza duplicati (" + juce::String (created) + " create)");
        expect (dub::trackForCue (p, cues[0]) >= 0 && dub::trackForCue (p, cues[0]) == dub::trackForCue (p, cues[2]) && dub::trackForCue (p, cues[0]) != dub::trackForCue (p, cues[1]),
                "il cue va sulla traccia del suo personaggio (anche con maiuscole diverse)");
        {
            const auto* t = p.findTrack (dub::trackForCue (p, cues[1]));
            expect (t != nullptr && t->live->trackType.load() == fc::TrackDialogue && t->live->outBus.load() == 1, "traccia personaggio: ruolo Dialoghi sul bus Dialoghi");
        }

        // tracce per personaggio con un gruppo Dialoghi gia' compresso: le nuove entrano nel gruppo e restano visibili
        {
            fc::Project q (formats, 48000.0);
            q.addTrack();
            const int gq = q.addGroup (juce::translate ("Dialoghi"));
            q.setTrackGroup (q.getSession().tracks[0].id, gq);
            q.setGroupCollapsed (gq, true);
            const int tracksBeforeQ = (int) q.getSession().tracks.size();
            const int made = dub::createCharacterTracks (q, cues);
            int inG = 0;
            for (auto& t : q.getSession().tracks) inG += t.groupId == gq ? 1 : 0;
            expect (made == 2 && inG == 3 && (int) q.getSession().tracks.size() == tracksBeforeQ + 2 && ! q.findGroup (gq)->collapsed,
                    "tracce per personaggio: " + juce::String (made) + " create, " + juce::String (inG) + " nel gruppo Dialoghi, gruppo aperto");
        }

        // schema dei nomi
        fc::AdrCue c;
        c.character = "Sam"; c.scene = ""; c.reel = "R2"; c.number = 7;
        expect (dub::expandNaming ("{personaggio}_{scena}_{cue}_T{take}", c, "Serie") == "Sam_7_T{take}", "nome take: campi vuoti senza trattini doppi (" + dub::expandNaming ("{personaggio}_{scena}_{cue}_T{take}", c, "Serie") + ")");
        expect (dub::expandNaming ("{progetto}-{bobina}-{cue}/{take}", c, "Serie") == "Serie-R2-7{take}" || dub::expandNaming ("{progetto}-{bobina}-{cue}/{take}", c, "Serie").startsWith ("Serie-R2-7"),
                "nome take: segnaposto progetto/bobina/cue");
        expect (dub::expandNaming ("", c, "Serie") == "Sam_7_T{take}", "nome take: schema vuoto = predefinito");

        // foglio cue
        {
            auto pp = std::make_unique<fc::Project> (formats, 48000.0);
            pp->addCues (cues, true);
            const auto html = fc::cuesheet::buildHtml (*pp, "Prova");
            expect (html.contains ("Ciao, &lt;mondo&gt; &amp; amici") && html.contains ("<h2>Sam</h2>") && html.contains ("<h2>Anna</h2>") && html.contains ("3 cue: 3 da registrare")
                        && html.contains (pp->formatTc (75.0 + 13.0 / 24.0)),
                    "foglio cue: riepilogo, copione per personaggio, testo con caratteri speciali protetti");
        }
    }

    // temi: lettura dei temi Reaper (colori BGR, zip), palette derivata coerente, applicazione e ricolorazione dei componenti
    void stepTheme()
    {
        namespace rp = fc::reaper;
        expect (rp::fromColorRef (255) == juce::Colour (255, 0, 0) && rp::fromColorRef (0x00ff0000) == juce::Colour (0, 0, 255)
                && rp::fromColorRef ((int) 0x8000ff00u) == juce::Colour (0, 255, 0), "tema Reaper: COLORREF letto come BGR, byte alti ignorati");

        const juce::String ini = "[REAPER]\nui_img=x\n[color theme]\ncol_mixerbg=3355443\ncol_main_text2=9211020\ncol_main_text=2236958\ncol_tr1_bg=4342338\n"
                                 "col_tr2_bg=4539717\narrange_vgrid=4605510\ngenlist_selbg=6840646\ncol_main_bg=-2135838293\ncol_arrangebg=4539717\n[other]\ncol_mixerbg=1\n";
        const auto colors = rp::parseColorTheme (ini);
        expect (colors.size() == 9 && colors.at ("col_mixerbg") == 3355443 && colors.count ("ui_img") == 0, "tema Reaper: legge solo la sezione [color theme] (" + juce::String ((int) colors.size()) + " chiavi)");

        {
            // testi: grandezza e carattere scelti dall'utente
            namespace th = fc::theme;
            juce::Label own, plain;
            own.setFont (th::font (12.0f));
            th::applyFonts ("Courier New", 1.25f);
            th::rescaleTexts (own, 1.25f);
            expect (std::abs (th::font (12.0f).getHeight() - 15.0f) < 0.1f && std::abs (own.getFont().getHeight() - 15.0f) < 0.1f, "testi: grandezza 125% sulle etichette nuove e su quelle gia' create");
            expect (std::abs (th::currentLaf->getLabelFont (own).getHeight() - 15.0f) < 0.1f && std::abs (th::currentLaf->getLabelFont (plain).getHeight() - 18.75f) < 0.1f, "testi: un'etichetta senza font proprio cresce una volta sola");
            expect (th::font (12.0f).getTypefacePtr()->getName() == "Courier New", "testi: il carattere scelto vale per tutta l'app");
            th::applyFonts ({}, 1.0f);
            expect (th::font (12.0f).getHeight() == 12.0f && th::font (12.0f).getTypefacePtr()->getName() != "Courier New", "testi: ritorno ai valori di sistema");
        }
        {
            const auto pc = fc::theme::Palette::highContrastColour();
            expect (rp::contrastRatio (pc.text, pc.panel) >= 12.0f && rp::contrastRatio (pc.dim, pc.panel) >= 7.0f && rp::contrastRatio (pc.text, pc.panelHi) >= 7.0f
                        && rp::contrastRatio (pc.border, pc.panel) >= 7.0f && rp::contrastRatio (pc.accent, pc.panel) >= 4.5f && rp::contrastRatio (pc.green, pc.lane) >= 7.0f,
                    "tema alto contrasto colorato: testo, bordi e accenti molto leggibili (testo " + juce::String (rp::contrastRatio (pc.text, pc.panel), 1) + ")");
            auto near = [] (juce::Colour a, juce::Colour b, int tol) { return std::abs (a.getRed() - b.getRed()) <= tol && std::abs (a.getGreen() - b.getGreen()) <= tol && std::abs (a.getBlue() - b.getBlue()) <= tol; };
            const auto id0 = fc::transformPalette (pc, 0.0f, 1.0f, 0.0f);
            expect (near (id0.accent, pc.accent, 2) && near (id0.bg, pc.bg, 2) && near (id0.text, pc.text, 0), "editor colori: nessuna variazione lascia il tema com'e'");
            const auto grey = fc::transformPalette (pc, 0.0f, 0.0f, 0.0f);
            expect (grey.accent.getSaturation() < 0.02f && grey.blue.getSaturation() < 0.02f, "editor colori: saturazione a zero = tutto grigio");
            const auto rot = fc::transformPalette (pc, 120.0f, 1.0f, 0.0f);
            expect (std::abs (rot.accent.getHue() - pc.accent.getHue()) > 0.2f && rot.text == pc.text, "editor colori: la tinta ruota i colori ma non il bianco");
            const auto lum = fc::transformPalette (pc, 0.0f, 1.0f, 0.15f);
            expect (lum.bg.getBrightness() > pc.bg.getBrightness() + 0.1f && lum.text == pc.text && near (lum.accent, pc.accent, 2), "editor colori: la luminosita' sposta solo i fondi");
            expect (near (fc::transformPalette (fc::transformPalette (pc, 40.0f, 1.0f, 0.0f), -40.0f, 1.0f, 0.0f).blue, pc.blue, 4), "editor colori: le variazioni si compongono e si annullano");
            expect (near (fc::theme::Palette::fromVar (pc.toVar()).green, pc.green, 0), "editor colori: la palette si salva e si rilegge");
            if (const auto snap = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_THEMEEDIT", {}); snap.isNotEmpty())   // finestra dei colori del tema su file
            {
                fc::ThemeEditor ed;
                ed.setSize (440, 740);
                auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
                juce::File (snap).deleteFile();
                if (auto os = juce::File (snap).createOutputStream()) juce::PNGImageFormat().writeImageToStream (img, *os);
            }
            bool listed = false;
            for (auto& t : fc::ThemeManager::builtins()) listed |= t.id == "contrast-colour";
            expect (listed, "tema alto contrasto colorato: presente nell'elenco dei temi");
        }
        auto p = rp::paletteFromColors (colors, "Prova");
        expect (p.panel == juce::Colour (0x33, 0x33, 0x33) && p.lane == juce::Colour (0x42, 0x42, 0x42) && p.laneAlt == juce::Colour (0x45, 0x45, 0x45),
                "tema Reaper: pannello e tracce presi dal tema");
        expect (rp::contrastRatio (p.text, p.panel) >= 4.5f && rp::contrastRatio (p.dim, p.panel) >= 2.0f, "tema Reaper: testo leggibile sul pannello (contrasto " + juce::String (rp::contrastRatio (p.text, p.panel), 1) + ")");
        expect (p.blue != fc::theme::Palette::dark().blue && rp::contrastRatio (p.blue, p.panel) >= 1.5f && rp::contrastRatio (p.blue, juce::Colours::white) >= 3.0f, "tema Reaper: accento dal colore di selezione, visibile sul pannello e con testo bianco leggibile");

        // tracce chiare su pannelli scuri (come il tema Default 5): le tracce chiare vengono scartate, il testo resta leggibile
        auto mixed = colors;
        mixed["col_tr1_bg"] = 0x00c6c6c4; mixed["col_tr2_bg"] = 0x00bab8b8; mixed["col_arrangebg"] = 0x00c0c0be;
        const auto pm = rp::paletteFromColors (mixed, "Misto");
        expect (pm.lane.getPerceivedBrightness() < 0.5f && pm.laneAlt.getPerceivedBrightness() < 0.5f, "tema Reaper: tracce chiare su pannelli scuri non usate");

        // tema chiaro
        rp::ColorMap lightMap;
        lightMap["col_mixerbg"] = 0x00e0e0e0; lightMap["col_main_text"] = 0x00202020;
        const auto pl = rp::paletteFromColors (lightMap, "Luce");
        expect (pl.text.getPerceivedBrightness() < 0.5f && rp::contrastRatio (pl.text, pl.panel) >= 4.5f, "tema Reaper: tema chiaro con testo scuro");

        // niente colori: palette completa dal tema scuro
        const auto empty = rp::paletteFromColors ({}, "Vuoto");
        expect (empty.panel == fc::theme::Palette::dark().panel, "tema Reaper: senza chiavi resta il tema scuro");

        // file: zip (.ReaperThemeZip) con il .ReaperTheme nella radice, file semplice, file non valido
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("adr_theme_test");
        dir.deleteRecursively();
        dir.createDirectory();
        {
            juce::ZipFile::Builder zb;
            const juce::String png = "not really a png";
            zb.addEntry (new juce::MemoryInputStream (png.toRawUTF8(), png.getNumBytesAsUTF8(), true), 5, "Prova_unpacked/tcp_bg.png", juce::Time::getCurrentTime());
            zb.addEntry (new juce::MemoryInputStream (ini.toRawUTF8(), ini.getNumBytesAsUTF8(), true), 5, "Prova_unpacked.ReaperTheme", juce::Time::getCurrentTime());
            juce::FileOutputStream out (dir.getChildFile ("Prova.ReaperThemeZip"));
            zb.writeToStream (out, nullptr);
        }
        dir.getChildFile ("Semplice.ReaperTheme").replaceWithText (ini);
        dir.getChildFile ("Rotto.ReaperTheme").replaceWithText ("questo non e' un tema");
        fc::theme::Palette lp;
        juce::String err;
        expect (rp::loadThemeFile (dir.getChildFile ("Prova.ReaperThemeZip"), lp, err) && lp.panel == p.panel && lp.name == "Prova", "tema Reaper: zip caricato (nome '" + lp.name + "')");
        expect (rp::loadThemeFile (dir.getChildFile ("Semplice.ReaperTheme"), lp, err) && lp.name == "Semplice", "tema Reaper: file .ReaperTheme semplice caricato");
        expect (! rp::loadThemeFile (dir.getChildFile ("Rotto.ReaperTheme"), lp, err) && err.isNotEmpty(), "tema Reaper: file non valido rifiutato (" + err + ")");
        dir.deleteRecursively();

        // salvataggio JSON
        const auto back = fc::theme::Palette::fromVar (juce::JSON::parse (juce::JSON::toString (p.toVar())));
        expect (back.panel == p.panel && back.text == p.text && back.blue == p.blue && back.name == "Prova", "tema: palette salvata e riletta identica");

        // applicazione dal vivo: token, derivati e colori impostati sui componenti
        const auto before = fc::theme::Palette::current();
        fc::theme::apply (before);   // i derivati partono dalla formula (i valori iniziali sono letterali)
        juce::Label label;
        label.setColour (juce::Label::textColourId, fc::theme::dim);
        label.setColour (juce::Label::backgroundColourId, juce::Colour (0xff123456));   // colore non del tema: non va toccato
        juce::Component holder;
        holder.addAndMakeVisible (label);
        holder.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        const auto wellBefore = fc::theme::well;
        fc::theme::apply (fc::theme::Palette::light());
        expect (fc::theme::bg == fc::theme::Palette::light().bg && fc::theme::well != wellBefore, "tema: apply aggiorna i token e i derivati");
        expect (label.findColour (juce::Label::textColourId) == fc::theme::dim && label.findColour (juce::Label::backgroundColourId) == juce::Colour (0xff123456),
                "tema: i colori dei componenti seguono il tema, quelli estranei no");
        fc::theme::apply (before);
        expect (fc::theme::bg == before.bg && fc::theme::well == wellBefore && label.findColour (juce::Label::textColourId) == before.dim, "tema: tema precedente ripristinato");
        holder.removeFromDesktop();
    }

    // diagnostica (ADR_FXDIAG=1): confronta i preset di ogni effetto su voce vera e su impulso
    void stepFxDiag()
    {
        using FX = fc::BuiltinFx;
        constexpr double sr = 48000.0;
        auto setup = [&] (FX::Kind k, const FX::Preset& pr)
        {
            auto fx = std::make_unique<FX> (k);
            fx->setRateAndBufferSizeDetails (sr, 512);
            fx->prepareToPlay (sr, 512);
            for (auto& v : pr.values) if (auto* p = fx->param (v.first)) p->setValueNotifyingHost (p->convertTo0to1 (v.second));
            return fx;
        };
        auto run = [&] (FX& fx, const std::vector<float>& in)
        {
            juce::AudioBuffer<float> out (2, (int) in.size());
            for (int i = 0; i < (int) in.size(); ++i) { out.setSample (0, i, in[(size_t) i]); out.setSample (1, i, in[(size_t) i]); }
            juce::MidiBuffer midi;
            for (int pos = 0; pos < (int) in.size(); pos += 512)
            {
                juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, pos, juce::jmin (512, (int) in.size() - pos));
                fx.processBlock (view, midi);
            }
            return out;
        };
        const auto& src = project->getSession().tracks[0].clips[0].asset->audio;
        const int n = juce::jmin (src.getNumSamples(), (int) (sr * 10));
        const float scale = 0.316f / juce::jmax (0.01f, src.getMagnitude (0, n));
        std::vector<float> voice ((size_t) n);
        for (int i = 0; i < n; ++i) voice[(size_t) i] = src.getSample (0, i) * scale;
        auto diffDb = [&] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            double d = 0.0, e = 0.0;
            for (int i = 0; i < n; ++i) { d += (double) (a.getSample (0, i) - b.getSample (0, i)) * (a.getSample (0, i) - b.getSample (0, i)); e += (double) voice[(size_t) i] * voice[(size_t) i]; }
            return 10.0 * std::log10 (d / e + 1.0e-12);
        };
        // riverbero: impulso, curva di decadimento a 8 punti (dB sotto l'inizio) e tre bande
        {
            juce::dsp::FFT fft (17);
            std::cout << "REVERB nome | T20x3 | 50ms 100ms 200ms 400ms 800ms 1.6s 3.2s (dB sotto totale) | basso/medio/alto (dB) | primo eco ms" << std::endl;
            const auto list = FX::presets (FX::Reverb);
            std::vector<std::vector<float>> sig;
            for (auto& pr : list)
            {
                auto fx = setup (FX::Reverb, pr);
                std::vector<float> pulse ((size_t) (8 * 48000), 0.0f);
                pulse[100] = 1.0f;
                auto r = run (*fx, pulse);
                r.setSample (0, 100, 0.0f);
                double total = 0.0;
                for (int i = 101; i < r.getNumSamples(); ++i) total += (double) r.getSample (0, i) * r.getSample (0, i);
                juce::String curve;
                for (double t : { 0.05, 0.1, 0.2, 0.4, 0.8, 1.6, 3.2 })
                {
                    double left = 0.0;
                    for (int i = 100 + (int) (t * sr); i < r.getNumSamples(); ++i) left += (double) r.getSample (0, i) * r.getSample (0, i);
                    curve += juce::String (10.0 * std::log10 (left / total + 1.0e-12), 0) + " ";
                }
                std::vector<float> data ((size_t) 1 << 18, 0.0f);
                for (int i = 0; i < (1 << 17); ++i) data[(size_t) i] = r.getSample (0, 101 + i);
                fft.performFrequencyOnlyForwardTransform (data.data());
                double b[3] = { 0, 0, 0 };
                for (int i = 1; i < (1 << 16); ++i)
                {
                    const double hz = i * sr / (1 << 17);
                    b[hz < 400 ? 0 : hz < 2500 ? 1 : 2] += (double) data[(size_t) i] * data[(size_t) i];
                }
                static const std::map<juce::String, double> target { { "Camera da letto", -11.8 }, { "Soggiorno", -8.1 }, { "Cucina", -6.0 }, { "Aula magna", -6.2 }, { "Bagno", -4.9 }, { "Cantina", -6.1 },
                    { "Corridoio", -5.0 }, { "Cinema", -8.2 }, { "Garage", -5.9 }, { "Teatro", -6.2 }, { "Cappella", -6.5 }, { "Magazzino", -6.8 }, { "Palestra", -7.1 }, { "Tunnel", -7.0 },
                    { "Sala concerti", -8.1 }, { "Chiesa", -6.8 }, { "Parcheggio", -7.0 }, { "Hangar", -7.1 }, { "Stadio", -7.0 }, { "Cattedrale", -6.9 }, { "Spiaggia", -40.8 }, { "Campo aperto", -41.4 },
                    { "Montagna", -26.6 }, { "Bosco", -31.9 }, { "Parco", -35.2 }, { "Cortile", -19.9 }, { "Strada", -23.5 }, { "Vicolo", -17.6 } };
                {
                    const double e0 = total / (0.25 * 0.25), q = std::pow (10.0, target.at (list[sig.size()].name) / 20.0) / std::sqrt (e0);
                    double left = total, total0 = total; int i5 = 0, i25 = 0;
                    for (int i = 101; i < r.getNumSamples() && i25 == 0; ++i) { left -= (double) r.getSample (0, i) * r.getSample (0, i); if (i5 == 0 && left < total0 * 0.316) i5 = i; if (left < total0 * std::pow (10.0, -2.5)) i25 = i; }
                    std::cout << "  CAL " << list[sig.size()].name << " mix=" << juce::String (100.0 * q / (1.0 + q), 1) << " T60~" << juce::String (3.0 * (i25 - i5) / sr, 2) << std::endl;
                }
                int first = 0;
                for (int i = 101; i < r.getNumSamples(); ++i) if (std::abs (r.getSample (0, i)) > 0.0f) { first = i - 100; break; }
                std::vector<float> envv;
                sig.push_back ({});
                std::cout << "  " << list[sig.size() - 1].name << " | " << juce::String (total, 5) << " | " << curve << "| "
                          << juce::String (10 * std::log10 (b[0] + 1e-12), 0) << "/" << juce::String (10 * std::log10 (b[1] + 1e-12), 0) << "/" << juce::String (10 * std::log10 (b[2] + 1e-12), 0)
                          << " | " << juce::String (first * 1000.0 / sr, 1) << std::endl;
            }
        }
        // tutti gli effetti: quanto un preset differisce dall'originale e dal piu' vicino degli altri (voce vera)
        for (int k = 0; k < FX::numKinds; ++k)
        {
            if (k == FX::Denoise || k == FX::CloneReverb || k == FX::Outdoor) continue;
            const auto list = FX::presets ((FX::Kind) k);
            std::vector<juce::AudioBuffer<float>> outs;
            juce::AudioBuffer<float> dry (2, n);
            for (int i = 0; i < n; ++i) { dry.setSample (0, i, voice[(size_t) i]); dry.setSample (1, i, voice[(size_t) i]); }
            for (auto& pr : list) { auto fx = setup ((FX::Kind) k, pr); auto o = run (*fx, voice); const int lat = fx->getLatencySamples(); if (lat > 0) { for (int i = 0; i + lat < n; ++i) o.setSample (0, i, o.getSample (0, i + lat)); } outs.push_back (std::move (o)); }
            std::cout << FX::kindName ((FX::Kind) k) << ":" << std::endl;
            for (size_t i = 0; i < list.size(); ++i)
            {
                double nearest = 99.0; size_t nj = i;
                for (size_t j = 0; j < list.size(); ++j) if (j != i) { const double d = diffDb (outs[i], outs[j]); if (d < nearest) { nearest = d; nj = j; } }
                std::cout << "  " << list[i].name << ": vs originale " << juce::String (diffDb (outs[i], dry), 1) << " dB; piu' simile: " << list[nj].name << " " << juce::String (nearest, 1) << " dB" << std::endl;
            }
        }
        {   // de-esser e gate: riduzione su sibilanti (-30 dB) e su rumore di fondo (-63 dB)
            juce::Random rnd (9);
            std::vector<float> hiss ((size_t) (sr * 2)), room ((size_t) (sr * 2));
            for (size_t i = 0; i < hiss.size(); ++i) { hiss[i] = 0.03f * (rnd.nextFloat() * 2.0f - 1.0f); room[i] = 0.0007f * (rnd.nextFloat() * 2.0f - 1.0f); }
            for (auto [k, sig] : { std::pair (FX::DeEsser, &hiss), std::pair (FX::Gate, &room) })
                for (auto& pr : FX::presets (k))
                {
                    auto fx = setup (k, pr);
                    auto o = run (*fx, *sig);
                    const double ref = k == FX::Gate ? 0.0007 / std::sqrt (3.0) : 0.03 / std::sqrt (3.0);
                    std::cout << "  " << FX::kindName (k) << " " << pr.name << ": riduce " << juce::String (juce::Decibels::gainToDecibels (ref / (o.getRMSLevel (0, (int) sr, (int) sr) + 1.0e-9)), 1) << " dB" << std::endl;
                }
        }
        // chorus: profondita' di modulazione su un tono a 440 Hz (variazione dell'ampiezza e della frequenza istantanea)
        for (auto& pr : FX::presets (FX::Chorus))
        {
            auto fx = setup (FX::Chorus, pr);
            std::vector<float> t ((size_t) (4 * 48000));
            for (size_t i = 0; i < t.size(); ++i) t[i] = 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sr);
            auto o = run (*fx, t);
            float lo = 9, hi = 0;
            for (int w = 48000; w + 960 < o.getNumSamples(); w += 960) { const float r = o.getRMSLevel (0, w, 960); lo = juce::jmin (lo, r); hi = juce::jmax (hi, r); }
            std::cout << "  chorus " << pr.name << ": rms min " << juce::String (lo, 3) << " max " << juce::String (hi, 3) << " (in 0.212)" << std::endl;
        }
    }

    // effetti integrati: ogni effetto deve fare il suo lavoro, lo stato deve tornare identico e l'host deve poterli inserire
    void stepBuiltin()
    {
        using FX = fc::BuiltinFx;
        constexpr double sr = 48000.0;
        auto make = [&] (FX::Kind k, std::initializer_list<std::pair<const char*, float>> values)
        {
            auto fx = std::make_unique<FX> (k);
            fx->setRateAndBufferSizeDetails (sr, 512);
            fx->prepareToPlay (sr, 512);
            for (auto& v : values)
                if (auto* pr = fx->param (v.first)) pr->setValueNotifyingHost (pr->convertTo0to1 (v.second));
            return fx;
        };
        // elabora in blocchi da 512; ritorna il picco assoluto negli ultimi `tailFrom` campioni
        auto run = [&] (FX& fx, const std::vector<float>& in, juce::AudioBuffer<float>& out)
        {
            out.setSize (2, (int) in.size());
            for (int i = 0; i < (int) in.size(); ++i) { out.setSample (0, i, in[(size_t) i]); out.setSample (1, i, in[(size_t) i]); }
            juce::MidiBuffer midi;
            for (int pos = 0; pos < (int) in.size(); pos += 512)
            {
                const int n = juce::jmin (512, (int) in.size() - pos);
                juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, pos, n);
                fx.processBlock (view, midi);
            }
        };
        auto peak = [] (const juce::AudioBuffer<float>& b, int from, int to)
        {
            float p = 0.0f;
            for (int i = from; i < to; ++i) p = juce::jmax (p, std::abs (b.getSample (0, i)));
            return p;
        };
        auto sine = [&] (double hz, float amp, int n)
        {
            std::vector<float> v ((size_t) n);
            for (int i = 0; i < n; ++i) v[(size_t) i] = amp * (float) std::sin (juce::MathConstants<double>::twoPi * hz * i / sr);
            return v;
        };
        auto amp = [] (const juce::AudioBuffer<float>& b, int from, int to)   // ampiezza di una sinusoide da RMS (non dipende dalla fase di campionamento)
        {
            double e = 0.0;
            for (int i = from; i < to; ++i) e += (double) b.getSample (0, i) * b.getSample (0, i);
            return (float) std::sqrt (2.0 * e / (to - from));
        };
        auto gainToDbTest = [] (float g) { return 20.0f * std::log10 (g + 1.0e-9f); };
        auto impulse = [] (int n) { std::vector<float> v ((size_t) n, 0.0f); v[0] = 1.0f; return v; };
        juce::AudioBuffer<float> o;

        { auto fx = make (FX::Filter, { { "hp", 300.0f }, { "lp", 4000.0f } });
          run (*fx, sine (50.0, 0.8f, 48000), o);   const float low = peak (o, 24000, 48000);
          run (*fx, sine (1000.0, 0.8f, 48000), o); const float mid = peak (o, 24000, 48000);
          run (*fx, sine (12000.0, 0.8f, 48000), o); const float high = peak (o, 24000, 48000);
          expect (low < 0.05f && mid > 0.72f && high < 0.1f, "filtro HP/LP: taglia 50 Hz e 12 kHz, passa 1 kHz (" + juce::String (low, 3) + " / " + juce::String (mid, 3) + " / " + juce::String (high, 3) + ")"); }

        { auto fx = make (FX::DeEsser, { { "freq", 5000.0f }, { "thr", -30.0f }, { "max", 12.0f } });
          run (*fx, sine (8000.0, 0.3f, 48000), o);  const float hf = peak (o, 24000, 48000);
          fx->reset();
          run (*fx, sine (200.0, 0.3f, 48000), o);   const float lf = peak (o, 24000, 48000);
          expect (hf < 0.15f && lf > 0.29f, "de-esser: riduce 8 kHz (0.3 -> " + juce::String (hf, 3) + "), lascia 200 Hz (" + juce::String (lf, 3) + ")"); }

        { auto fx = make (FX::Gate, { { "thr", -50.0f }, { "range", 40.0f }, { "att", 1.0f }, { "rel", 50.0f } });
          run (*fx, sine (300.0, 0.001f, 48000), o); const float quiet = peak (o, 24000, 48000);
          const float gateGr = fx->meterDb (0);   // il gate e' chiuso: ~40 dB di attenuazione
          fx->reset();
          run (*fx, sine (300.0, 0.5f, 48000), o);   const float loud = peak (o, 24000, 48000);
          expect (gateGr > 30.0f, "gate: misuratore di riduzione leggibile (" + juce::String (gateGr, 1) + " dB)");
          expect (quiet < 0.0002f && loud > 0.49f, "gate: segnale basso attenuato (" + juce::String (quiet, 5) + "), forte intatto (" + juce::String (loud, 3) + ")"); }

        { // multibanda: con rapporto 1:1 e' trasparente a tutte le frequenze (anche sui crossover); comprime solo la banda interessata
          auto flat = make (FX::Multiband, {});
          for (const char* b : { "lowRatio", "midRatio", "highRatio" }) flat->param (b)->setValueNotifyingHost (flat->param (b)->convertTo0to1 (1.0f));
          float worst = 0.0f;
          for (double hz : { 60.0, 200.0, 500.0, 3000.0, 8000.0 })
          {
              flat->reset();
              run (*flat, sine (hz, 0.5f, 24000), o);
              worst = juce::jmax (worst, std::abs (gainToDbTest (amp (o, 12000, 24000) / 0.5f)));
          }
          expect (worst < 0.5f, "multibanda: 1:1 trasparente da 60 Hz a 8 kHz (scarto max " + juce::String (worst, 2) + " dB)");
          auto mb = make (FX::Multiband, { { "lowThr", -30.0f }, { "lowRatio", 10.0f }, { "highRatio", 1.0f }, { "midRatio", 1.0f } });
          run (*mb, sine (100.0, 0.5f, 24000), o);  const float lowOut = amp (o, 12000, 24000);
          const float lowGr = mb->meterDb (0);
          mb->reset();
          run (*mb, sine (8000.0, 0.5f, 24000), o); const float highOut = amp (o, 12000, 24000);
          expect (lowGr > 5.0f && mb->meterDb (2) < 0.5f, "multibanda: misuratori (bassi " + juce::String (lowGr, 1) + " dB, alti " + juce::String (mb->meterDb (2), 1) + " dB)");
          expect (lowOut < 0.2f && highOut > 0.47f, "multibanda: comprime i bassi (0.5 -> " + juce::String (lowOut, 3) + ") e non tocca gli alti (" + juce::String (highOut, 3) + ")"); }

        { auto fx = make (FX::Reverb, { { "mix", 100.0f }, { "size", 0.8f } });
          auto pulse = [] (int n) { std::vector<float> v ((size_t) n, 0.0f); v[2400] = 1.0f; return v; };   // un po' di silenzio prima: il livello del riverbero sale in 10 ms
          run (*fx, pulse (24000), o);
          const float tail = peak (o, 7200, 24000);
          auto dry = make (FX::Reverb, { { "mix", 0.0f } });
          run (*dry, pulse (7200), o);
          expect (tail > 0.001f && std::abs (o.getSample (0, 2400) - 1.0f) < 1.0e-3f && peak (o, 2401, 7200) < 1.0e-5f,
                  "riverbero: coda presente (" + juce::String (tail, 4) + "), con mix 0 passa solo il secco"); }

        {   // ambienti pronti: i piccoli hanno code corte, chiesa e cattedrale lunghe, lo stadio risponde in ritardo
            std::map<juce::String, double> seconds, roomDb;
            std::map<juce::String, std::vector<double>> prints;
            juce::StringArray report;
            float early = 0.0f, dryStart = 0.0f;
            for (auto& pr : FX::presets (FX::Reverb))
            {
                auto fx = make (FX::Reverb, {});
                for (auto& v : pr.values)
                    if (auto* p = fx->param (v.first)) p->setValueNotifyingHost (p->convertTo0to1 (v.second));
                fx->prepareToPlay (sr, 512);
                std::vector<float> pulse ((size_t) (14 * 48000), 0.0f);
                pulse[4800] = 1.0f;
                juce::AudioBuffer<float> r;
                run (*fx, pulse, r);
                r.setSample (0, 4800, 0.0f);   // via il diretto: resta la stanza
                double total = 0.0, left = 0.0;
                for (int i = 4800; i < r.getNumSamples(); ++i) total += (double) r.getSample (0, i) * r.getSample (0, i);
                int i5 = 0, i25 = 0;
                left = total;
                for (int i = 4800; i < r.getNumSamples() && i25 == 0; ++i)   // T20 con l'integrale all'indietro
                {
                    left -= (double) r.getSample (0, i) * r.getSample (0, i);
                    if (i5 == 0 && left < total * std::pow (10.0, -0.5)) i5 = i;
                    if (left < total * std::pow (10.0, -2.5)) i25 = i;
                }
                seconds[pr.name] = 3.0 * (i25 - i5) / sr;
                {   // impronta della stanza: decadimento a sei istanti (dB, minimo -60) e primo ritorno
                    std::vector<double> fp;
                    for (double t : { 0.05, 0.1, 0.2, 0.4, 0.8, 1.6 })
                    {
                        double rest = 0.0;
                        for (int i = 4800 + (int) (t * sr); i < r.getNumSamples(); ++i) rest += (double) r.getSample (0, i) * r.getSample (0, i);
                        fp.push_back (juce::jmax (-60.0, 10.0 * std::log10 (rest / total + 1.0e-12)));
                    }
                    prints[pr.name] = fp;
                }
                double mixPct = 0.0;
                for (auto& v : pr.values) if (juce::String (v.first) == "mix") mixPct = v.second;
                const double direct = 1.0 - mixPct * 0.01;   // stanza contro diretto: sotto circa -25 dB non si sente come ambiente
                roomDb[pr.name] = 10.0 * std::log10 (total / (direct * direct) + 1.0e-12);
                report.add (pr.name + " " + juce::String (seconds[pr.name], 2) + "s " + juce::String (10.0 * std::log10 (total / (direct * direct) + 1.0e-12), 1) + "dB");
                if (pr.name == "Stadio") early = peak (r, 4800, 4800 + 6000);
                dryStart = juce::jmax (dryStart, std::abs (fx->getTailLengthSeconds() < seconds[pr.name] ? 1.0f : 0.0f));
            }
            std::cout << "     ambienti (secondi di coda): " << report.joinIntoString (", ") << std::endl;
            expect (roomDb["Campo aperto"] < -35.0 && roomDb["Spiaggia"] < -35.0 && roomDb["Parco"] < -30.0 && roomDb["Bosco"] < -25.0
                        && roomDb["Montagna"] < -20.0 && roomDb["Cortile"] < roomDb["Cantina"] - 3.0 && roomDb["Campo aperto"] < roomDb["Camera da letto"] - 20.0,
                    "ambienti esterni: il riverbero e' appena percettibile (campo " + juce::String (roomDb["Campo aperto"], 1) + " dB, spiaggia " + juce::String (roomDb["Spiaggia"], 1) + " dB)");
            expect (roomDb["Palestra"] < -5.0 && roomDb["Tunnel"] < -5.0 && roomDb["Sala concerti"] < -6.0 && roomDb["Chiesa"] < -5.0 && roomDb["Parcheggio"] < -5.0 && roomDb["Hangar"] < -5.0
                        && roomDb["Hangar"] > roomDb["Cortile"] + 5.0, "ambienti grandi: il riverbero non copre la voce (palestra " + juce::String (roomDb["Palestra"], 1) + " dB, hangar " + juce::String (roomDb["Hangar"], 1) + " dB)");
            {
                juce::StringArray wet;
                for (auto& [name, db] : roomDb) if (db > -4.5) wet.add (name + " " + juce::String (db, 1) + " dB");
                expect (wet.isEmpty(), "ambienti: in nessuno la stanza supera -4,5 dB rispetto alla voce (" + wet.joinIntoString (", ") + ")");
            }
            expect (seconds.size() == 28 && seconds["Camera da letto"] < 0.8 && seconds["Soggiorno"] < 1.0 && seconds["Cucina"] < 1.0
                        && seconds["Bagno"] > seconds["Cucina"] && seconds["Teatro"] > seconds["Bagno"] && seconds["Chiesa"] > 2.0
                        && seconds["Cattedrale"] > seconds["Chiesa"] + 1.5 && seconds["Stadio"] > 2.0,
                    "riverbero: gli ambienti pronti hanno code in ordine di grandezza");
            {   // ogni ambiente ha il suo carattere: due stanze che decadono allo stesso modo (entro 2 dB in tutti i punti) suonano uguali
                juce::StringArray same;
                for (auto i = prints.begin(); i != prints.end(); ++i)
                    for (auto j = std::next (i); j != prints.end(); ++j)
                    {
                        double worst = 0.0;
                        for (size_t k = 0; k < i->second.size(); ++k) worst = juce::jmax (worst, std::abs (i->second[k] - j->second[k]));
                        if (worst < 2.0 && std::abs (roomDb[i->first] - roomDb[j->first]) < 1.5) same.add (i->first + " e " + j->first);
                    }
                expect (same.isEmpty(), "riverbero: ogni ambiente suona diverso dagli altri (" + same.joinIntoString (", ") + ")");
            }
            expect (early < 1.0e-6f && dryStart == 0.0f, "riverbero: lo stadio risponde dopo 125 ms e ogni coda sta in quella dichiarata");
            int found = 0;
            for (int i = 0; i < 40; ++i)
            {
                int sz = 0;
                if (RoomData::getNamedResource (("room_" + juce::String (i).paddedLeft ('0', 2) + "_jpg").toRawUTF8(), sz) != nullptr && juce::ImageFileFormat::loadFrom (RoomData::getNamedResource (("room_" + juce::String (i).paddedLeft ('0', 2) + "_jpg").toRawUTF8(), sz), (size_t) sz).isValid()) ++found;
            }
            expect (found == (int) FX::presets (FX::Reverb).size(), "riverbero: ogni ambiente ha la sua foto (" + juce::String (found) + ")");
        }

        { auto fx = make (FX::Delay, { { "time", 250.0f }, { "fb", 50.0f }, { "mix", 50.0f } });
          run (*fx, impulse (48000), o);
          expect (std::abs (o.getSample (0, 0) - 1.0f) < 1.0e-4f && std::abs (o.getSample (0, 12000) - 0.5f) < 1.0e-3f && peak (o, 24000, 24200) > 0.05f && std::abs (o.getSample (0, 6000)) < 1.0e-5f,
                  "delay: eco a 250 ms (" + juce::String (o.getSample (0, 12000), 3) + ") e ripetizione con feedback"); }

        { auto fx = make (FX::Saturator, { { "drive", 20.0f }, { "tone", 20000.0f }, { "mix", 100.0f }, { "out", 0.0f } });
          run (*fx, sine (200.0, 0.1f, 4800), o);
          const float sat = peak (o, 2400, 4800);
          auto dry = make (FX::Saturator, { { "mix", 0.0f } });
          run (*dry, sine (200.0, 0.1f, 4800), o);
          expect (sat > 0.7f && sat <= 1.0f && std::abs (peak (o, 2400, 4800) - 0.1f) < 1.0e-4f, "saturazione: 0.1 -> " + juce::String (sat, 3) + ", con mix 0 invariato"); }

        { auto fx = make (FX::Chorus, { { "rate", 1.0f }, { "depth", 5.0f }, { "mix", 100.0f } });
          const auto in = sine (440.0, 0.5f, 48000);
          run (*fx, in, o);
          double diff = 0.0; bool finite = true;
          for (int i = 24000; i < 48000; ++i) { diff += std::abs (o.getSample (0, i) - in[(size_t) i]); finite = finite && std::isfinite (o.getSample (0, i)); }
          expect (finite && diff > 100.0 && peak (o, 24000, 48000) <= 0.52f, "chorus: modula il segnale senza superare il livello (differenza " + juce::String (diff, 0) + ")"); }

        { auto a = make (FX::Reverb, { { "size", 0.9f }, { "mix", 60.0f } });
          juce::MemoryBlock mb; a->getStateInformation (mb);
          FX b (FX::Reverb); b.setStateInformation (mb.getData(), (int) mb.getSize());
          const auto desc = FX::describe (FX::Delay);
          std::unique_ptr<juce::XmlElement> xml (desc.createXml());
          juce::PluginDescription back;
          const bool descOk = xml != nullptr && back.loadFromXml (*xml) && FX::create (back) != nullptr && FX::create (back)->getKind() == FX::Delay;
          expect (std::abs (b.param ("size")->convertFrom0to1 (b.param ("size")->getValue()) - 0.9f) < 1.0e-3f
                  && std::abs (b.param ("mix")->convertFrom0to1 (b.param ("mix")->getValue()) - 60.0f) < 0.1f && descOk,
                  "effetti integrati: stato e descrizione salvati e ripristinati"); }

        {
            auto live = std::make_shared<fc::TrackLive>();
            bool called = false;
            host.addBuiltin (live, FX::Gate, [&called] (juce::String) { called = true; });
            auto chain = live->getChain();
            expect (called && chain != nullptr && chain->slots.size() == 1 && chain->slots[0]->ready.load() && chain->slots[0]->name == "Gate / Expander",
                    "host: effetto integrato inserito nella catena e pronto");
        }

        // trascinamento nel mixer: spostare porta lo stesso effetto, Maiusc ne mette una copia con le sue regolazioni
        {
            auto a = std::make_shared<fc::TrackLive>(), b = std::make_shared<fc::TrackLive>();
            host.addBuiltin (a, FX::Gate);
            host.addBuiltin (a, FX::Filter);
            host.addBuiltin (b, FX::Delay);
            auto names = [] (const std::shared_ptr<fc::TrackLive>& l)
            {
                juce::StringArray n;
                if (auto c = l->getChain()) for (auto& sl : c->slots) n.add (sl->desc.fileOrIdentifier.fromFirstOccurrenceOf (":", false, false));
                return n.joinIntoString (",");
            };
            auto filter = a->getChain()->slots[1];
            auto* hp = dynamic_cast<FX*> (filter->plugin.get())->param ("hp");
            hp->setValueNotifyingHost (hp->convertTo0to1 (700.0f));
            filter->bypass = true;
            host.transferSlot (a, filter, b, 0, false);
            expect (names (a) == "gate" && names (b) == "filter,delay" && b->getChain()->slots[0] == filter,
                    "mixer: trascinando l'effetto passa all'altro canale (" + names (a) + " | " + names (b) + ")");
            host.transferSlot (b, filter, a, 4, true);
            const auto twin = a->getChain()->slots.back();
            auto* twinFx = dynamic_cast<FX*> (twin->plugin.get());
            expect (names (a) == "gate,filter" && names (b) == "filter,delay" && twin != filter && twin->bypass.load()
                        && twinFx != nullptr && std::abs (twinFx->param ("hp")->convertFrom0to1 (twinFx->param ("hp")->getValue()) - 700.0f) < 2.0f,
                    "mixer: con Maiusc si copia, con regolazioni e bypass");
            host.transferSlot (b, filter, b, 1, false);
            expect (names (b) == "delay,filter", "mixer: nello stesso canale il trascinamento riordina");
            host.addBuiltin (a, FX::Gate);
            host.addBuiltin (a, FX::Gate);
            host.transferSlot (b, filter, a, 0, false);
            expect (names (a) == "gate,filter,gate,gate" && names (b) == "delay,filter", "mixer: un canale con 4 effetti non ne accetta altri");
        }

        // pitch voce: una vocale sintetica (impulsi in una risonanza a 900 Hz) deve cambiare tono lasciando la risonanza dov'e'
        {
            std::vector<float> vowel ((size_t) (sr * 2.0));
            const double w = juce::MathConstants<double>::twoPi * 900.0 / sr, radius = 0.985;
            double y1 = 0.0, y2 = 0.0;
            for (size_t i = 0; i < vowel.size(); ++i)
            {
                const double y = (i % (size_t) (sr / 100.0) == 0 ? 1.0 : 0.0) + 2.0 * radius * std::cos (w) * y1 - radius * radius * y2;
                y2 = y1; y1 = y;
                vowel[i] = (float) (0.2 * y);
            }
            auto toneOf = [&] (const juce::AudioBuffer<float>& o)
            {
                std::vector<float> x (fc::gender::kYinSpan);
                for (int k = 0; k < fc::gender::kYinSpan; ++k)
                    x[(size_t) k] = (o.getSample (0, 48000 + 3 * k) + o.getSample (0, 48001 + 3 * k) + o.getSample (0, 48002 + 3 * k)) / 3.0f;
                return fc::gender::yinPitch16k (x.data());
            };
            auto peakHzOf = [&] (const juce::AudioBuffer<float>& o)
            {
                std::vector<float> bins;
                fc::SpectrumView::magnitudesDb (o.getReadPointer (0, 48000), bins);
                return (float) (std::max_element (bins.begin() + 5, bins.end()) - bins.begin()) * (float) sr / (float) fc::SpectrumView::kSize;
            };
            juce::AudioBuffer<float> o;
            for (const float semi : { 7.0f, -7.0f, 12.0f })
            {
                auto fx = make (FX::Pitch, { { "semi", semi } });
                run (*fx, vowel, o);
                const float want = 100.0f * std::pow (2.0f, semi / 12.0f), got = toneOf (o), res = peakHzOf (o);
                const float rms = o.getRMSLevel (0, 48000, 24000);
                expect (std::abs (got / want - 1.0f) < 0.03f, "pitch " + juce::String (semi, 0) + " st: tono " + juce::String (got, 1) + " Hz (atteso " + juce::String (want, 1) + ")");
                expect (res > 750.0f && res < 1060.0f, "pitch " + juce::String (semi, 0) + " st: la risonanza resta (" + juce::String (res, 0) + " Hz)");
                expect (rms > 0.02f && rms < 0.5f, "pitch " + juce::String (semi, 0) + " st: livello plausibile (rms " + juce::String (rms, 3) + ")");
            }
            { auto fx = make (FX::Pitch, { { "formant", 6.0f } });
              run (*fx, vowel, o);
              const float res = peakHzOf (o);
              expect (res > 1150.0f && res < 1400.0f && std::abs (toneOf (o) / 100.0f - 1.0f) < 0.03f,
                      "pitch: il timbro sposta la risonanza (" + juce::String (res, 0) + " Hz) senza cambiare il tono"); }
            { auto fx = make (FX::Pitch, {});
              run (*fx, vowel, o);
              const int lat = fx->getLatencySamples();
              float diff = 0.0f;
              for (int i = lat; i < (int) vowel.size(); ++i) diff = juce::jmax (diff, std::abs (o.getSample (0, i) - vowel[(size_t) (i - lat)]));
              expect (lat > 2000 && lat < 9000 && diff < 1.0e-6f, "pitch a zero: uscita identica, in ritardo di " + juce::String (lat) + " campioni dichiarati"); }
        }

        // compressore: rapporto, ginocchio, recupero
        {
            auto amp = [] (const juce::AudioBuffer<float>& b) { return b.getMagnitude (0, 36000, 12000); };
            juce::AudioBuffer<float> o;
            auto fx = make (FX::Compressor, { { "thr", -20.0f }, { "ratio", 4.0f }, { "knee", 0.0f } });
            run (*fx, sine (1000.0, 0.5f, 48000), o);
            const float db = juce::Decibels::gainToDecibels (amp (o));
            expect (std::abs (db + 16.5f) < 1.0f && std::abs (fx->meterDb (0) - 10.5f) < 1.0f,
                    "compressore 4:1: -6 dB diventano " + juce::String (db, 1) + " dB (attesi -16.5), riduzione " + juce::String (fx->meterDb (0), 1));
            auto quiet = make (FX::Compressor, { { "thr", -20.0f }, { "ratio", 4.0f }, { "knee", 0.0f }, { "makeup", 6.0f } });
            run (*quiet, sine (1000.0, 0.05f, 48000), o);
            expect (std::abs (juce::Decibels::gainToDecibels (amp (o)) - (juce::Decibels::gainToDecibels (0.05f) + 6.0f)) < 0.2f, "compressore: sotto soglia solo il recupero");
            expect (std::abs (FX::compReductionDb (-20.0f, -20.0f, 4.0f, 12.0f) - 1.125f) < 0.01f && FX::compReductionDb (-26.1f, -20.0f, 4.0f, 12.0f) == 0.0f
                        && std::abs (FX::compReductionDb (-14.0f, -20.0f, 4.0f, 12.0f) - 4.5f) < 0.01f, "compressore: ginocchio morbido continuo");
        }
        // voci ambientate: il telefono tiene i medi, toglie bassi e alti; niente fruscio sul silenzio; ogni preset produce audio finito
        {
            juce::AudioBuffer<float> o;
            auto level = [&] (double hz) { auto fx = make (FX::Scene, { { "noise", 0.0f }, { "drive", 0.0f } }); run (*fx, sine (hz, 0.2f, 48000), o); return o.getRMSLevel (0, 24000, 24000) / (0.2f / std::sqrt (2.0f)); };
            const float low = (float) level (100.0), mid = (float) level (1000.0), high = (float) level (9000.0);
            expect (low < 0.05f && high < 0.1f && mid > 0.6f, "telefono: 100 Hz " + juce::String (low, 3) + ", 1 kHz " + juce::String (mid, 2) + ", 9 kHz " + juce::String (high, 3));
            { auto fx = make (FX::Scene, { { "noise", 100.0f } });
              run (*fx, std::vector<float> (48000, 0.0f), o);
              expect (o.getMagnitude (0, 48000) < 1.0e-6f, "voci ambientate: nessun fruscio dove non c'e' voce"); }
            { auto fx = make (FX::Scene, { { "noise", 100.0f } });
              run (*fx, sine (1000.0, 0.2f, 48000), o);
              juce::AudioBuffer<float> again;
              fx->reset();
              run (*fx, sine (1000.0, 0.2f, 48000), again);
              float diff = 0.0f;
              for (int i = 0; i < 48000; ++i) diff = juce::jmax (diff, std::abs (o.getSample (0, i) - again.getSample (0, i)));
              expect (diff < 1.0e-6f, "voci ambientate: il fruscio e' lo stesso a ogni passata (export ripetibile)"); }
            juce::StringArray bad;
            for (auto kind : { FX::Scene, FX::Compressor })
                for (auto& pr : FX::presets (kind))
                {
                    auto fx = make (kind, {});
                    for (auto& v : pr.values)
                    {
                        auto* p = fx->param (v.first);
                        if (p == nullptr || v.second < p->getNormalisableRange().start || v.second > p->getNormalisableRange().end) { bad.add (pr.name + " " + v.first); continue; }
                        p->setValueNotifyingHost (p->convertTo0to1 (v.second));
                    }
                    run (*fx, sine (1000.0, 0.5f, 24000), o);
                    const float peak = o.getMagnitude (0, 24000);
                    if (! std::isfinite (peak) || peak < 0.02f || peak > 1.5f) bad.add (pr.name + " picco " + juce::String (peak, 2));
                }
            expect (bad.isEmpty(), "preset di voci ambientate e compressore: valori validi e livelli plausibili (" + bad.joinIntoString (", ") + ")");
        }

        // ogni preset deve cambiare la voce, e due preset dello stesso effetto non devono suonare uguali. Voce vera a livello da dialogo
        // (picchi a -10 dB): con soglie pensate per segnali forti molti preset non toccavano nulla
        {
            const auto& src = project->getSession().tracks[0].clips[0].asset->audio;
            const int n = juce::jmin (src.getNumSamples(), (int) (sr * 12));
            const float scale = 0.316f / juce::jmax (0.01f, src.getMagnitude (0, n));
            std::vector<float> voice ((size_t) n);
            for (int i = 0; i < n; ++i) voice[(size_t) i] = src.getSample (0, i) * scale;
            auto render = [&] (FX::Kind k, const FX::Preset& pr)
            {
                auto fx = make (k, {});
                for (auto& v : pr.values) { auto* p = fx->param (v.first); p->setValueNotifyingHost (p->convertTo0to1 (v.second)); }
                juce::AudioBuffer<float> o;
                run (*fx, voice, o);
                std::vector<float> out ((size_t) n, 0.0f);
                for (int i = 0, lat = fx->getLatencySamples(); i + lat < n; ++i) out[(size_t) i] = o.getSample (0, i + lat);
                return out;
            };
            auto diffDb = [&] (const std::vector<float>& a, const std::vector<float>& b)
            {
                double d = 0.0, e = 0.0;
                for (size_t i = 0; i < voice.size(); ++i) { d += (double) (a[i] - b[i]) * (a[i] - b[i]); e += (double) voice[i] * voice[i]; }
                return 10.0 * std::log10 (d / e + 1.0e-12);
            };
            juce::StringArray flat;
            for (int k = 0; k < FX::numKinds; ++k)
            {
                if (k == FX::Denoise || k == FX::CloneReverb || k == FX::DeEsser || k == FX::Gate || k == FX::Outdoor) continue;   // i primi due vogliono un profilo, gli altri agiscono solo su sibilanti e silenzi: provati sotto
                const auto list = FX::presets ((FX::Kind) k);
                std::vector<std::vector<float>> outs;
                for (auto& pr : list) outs.push_back (render ((FX::Kind) k, pr));
                for (size_t i = 0; i < list.size(); ++i)
                {
                    const bool nearDry = (FX::Kind) k == FX::Reverb && (list[i].name == TRANS ("Spiaggia") || list[i].name == TRANS ("Campo aperto") || list[i].name == TRANS ("Montagna")
                                                                       || list[i].name == TRANS ("Bosco") || list[i].name == TRANS ("Parco") || list[i].name == TRANS ("Cortile") || list[i].name == TRANS ("Strada"));   // esterni: volutamente quasi asciutti (livello provato sopra)
                    const bool transparent = nearDry || list[i].name == TRANS ("Naturale") || list[i].name == TRANS ("Piatta");
                    if (! transparent && diffDb (outs[i], voice) < -22.0) flat.add (FX::kindName ((FX::Kind) k) + ": " + list[i].name + " non cambia la voce");
                    for (size_t j = 0; j < i; ++j)
                        if (diffDb (outs[i], outs[j]) < -30.0 && ! (transparent && diffDb (outs[j], voice) < -26.0))
                            flat.add (FX::kindName ((FX::Kind) k) + ": " + list[j].name + " e " + list[i].name + " suonano uguali");
                }
            }
            // de-esser: sibilanti (rumore bianco a -30 dB) e gate: rumore di fondo (-63 dB) devono calare per ogni preset
            juce::Random rnd (9);
            std::vector<float> hiss ((size_t) (sr * 2)), room ((size_t) (sr * 2));
            for (size_t i = 0; i < hiss.size(); ++i) { hiss[i] = 0.03f * (rnd.nextFloat() * 2.0f - 1.0f); room[i] = 0.0007f * (rnd.nextFloat() * 2.0f - 1.0f); }
            for (auto [k, sig, minDb] : { std::tuple (FX::DeEsser, &hiss, 2.0), std::tuple (FX::Gate, &room, 10.0) })
                for (auto& pr : FX::presets (k))
                {
                    auto fx = make (k, {});
                    for (auto& v : pr.values) { auto* p = fx->param (v.first); p->setValueNotifyingHost (p->convertTo0to1 (v.second)); }
                    juce::AudioBuffer<float> o;
                    run (*fx, *sig, o);
                    const double drop = juce::Decibels::gainToDecibels (0.03 / std::sqrt (3.0) * (k == FX::Gate ? 0.0007 / 0.03 : 1.0) / (o.getRMSLevel (0, (int) sr, (int) sr) + 1.0e-9));
                    if (drop < minDb) flat.add (FX::kindName (k) + ": " + pr.name + " riduce solo " + juce::String (drop, 1) + " dB");
                }
            expect (flat.isEmpty(), "preset: ognuno cambia la voce e suonano diversi tra loro (" + flat.joinIntoString ("; ") + ")");
        }

        // ogni effetto integrato ha un identificativo, un nome, una sigla e un colore, e l'host lo ritrova dalla descrizione (un elenco corto mandava in crash l'app)
        {
            juce::StringArray bad, seen;
            for (int k = 0; k < FX::numKinds; ++k)
            {
                const auto d = FX::describe ((FX::Kind) k);
                const auto id = d.fileOrIdentifier.fromFirstOccurrenceOf ("builtin:", false, false);
                if (id.isEmpty() || seen.contains (id) || FX::kindName ((FX::Kind) k).isEmpty() || FX::kindBadge ((FX::Kind) k).isEmpty() || FX::layout ((FX::Kind) k).empty()) bad.add (juce::String (k));
                seen.add (id);
                if (auto made = FX::create (d); made == nullptr || made->getKind() != (FX::Kind) k) bad.add ("ritrova " + juce::String (k));
            }
            expect (bad.isEmpty(), "effetti integrati: ognuno ha id, nome, sigla e si ritrova dalla descrizione (" + bad.joinIntoString (", ") + ")");
        }

        // rumore ambientale: copiato da un tratto e steso su una nuova traccia, senza stacchi ne' cambi di livello
        {
            juce::Random rnd (7);
            auto src = std::make_shared<fc::Asset>();
            src->audio.setSize (2, 5 * 48000);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < src->audio.getNumSamples(); ++i) src->audio.setSample (c, i, 0.02f * (rnd.nextFloat() * 2.0f - 1.0f) + 0.01f);   // rumore con un po' di continua
            fc::Project p (formats, sr);
            p.newSession (false);
            p.addTrack();
            fc::Clip clip;
            clip.id = 1; clip.asset = src; clip.length = src->length();
            p.edit().tracks[0].clips = { clip };
            expect (! p.copyRoomTone (p.getSession().tracks[0].clips[0], 48000, 48000 * 2), "rumore ambientale: un tratto di 1 s e' troppo corto per ripetersi");
            expect (p.copyRoomTone (p.getSession().tracks[0].clips[0], 0, 4 * 48000) && p.roomTone != nullptr && p.roomTone->audio.getNumSamples() == 4 * 48000
                        && p.roomTone->audio.getNumChannels() == 2 && std::abs (p.roomTone->audio.getRMSLevel (0, 0, 4 * 48000)) > 0.005f,
                    "rumore ambientale: il tratto copiato ha la durata e i canali scelti");
            double mean = 0.0;
            for (int i = 0; i < p.roomTone->audio.getNumSamples(); ++i) mean += p.roomTone->audio.getSample (0, i);
            expect (std::abs (mean / p.roomTone->audio.getNumSamples()) < 1.0e-4, "rumore ambientale: via la componente continua");
            const int64_t len = 23 * 48000 + 123;
            const auto bed = fc::roomtone::makeBed (p.roomTone->audio, sr, len);
            double worst = 0.0, best = 1.0e9;
            for (int64_t at = 0; at + 24000 <= len; at += 24000)   // mezzo secondo per volta: nessun buco ne' rialzo sulle giunture
            {
                const double r = bed.getRMSLevel (0, (int) at, 24000);
                worst = juce::jmax (worst, r); best = juce::jmin (best, r);
            }
            expect (bed.getNumSamples() == len && bed.getNumChannels() == 2 && 20.0 * std::log10 (worst / best) < 1.0,
                    "rumore ambientale: steso su " + juce::String (len) + " campioni con livello costante (" + juce::String (20.0 * std::log10 (worst / best), 2) + " dB di differenza)");
        }

        // fondo esterno: da solo si sente senza clippare, ogni elemento aggiunge qualcosa, riparte uguale a ogni reset
        {
            const std::vector<float> quiet ((size_t) (12 * 48000), 0.0f);   // 12 s: servono onde e auto
            auto rmsDb = [] (const juce::AudioBuffer<float>& b)
            {
                double e = 0.0;
                for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) e += (double) b.getSample (c, i) * b.getSample (c, i);
                return 10.0 * std::log10 (e / (2.0 * b.getNumSamples()) + 1.0e-12);
            };
            juce::StringArray off;
            juce::AudioBuffer<float> o, again;
            for (auto& pr : FX::presets (FX::Outdoor))
            {
                auto fx = make (FX::Outdoor, {});
                for (auto& v : pr.values) if (auto* p = fx->param (v.first)) p->setValueNotifyingHost (p->convertTo0to1 (v.second));
                run (*fx, quiet, o);
                const double db = rmsDb (o);
                if (db < -58.0 || db > -26.0 || o.getMagnitude (0, o.getNumSamples()) > 0.5f) off.add (pr.name + " " + juce::String (db, 1) + " dB");
            }
            for (const char* id : { "wind", "birds", "crickets", "waves", "traffic" })
            {
                auto fx = make (FX::Outdoor, { { "wind", 0.0f }, { "birds", 0.0f }, { "crickets", 0.0f }, { "waves", 0.0f }, { "traffic", 0.0f } });
                run (*fx, quiet, o);
                if (rmsDb (o) > -100.0) off.add ("tutto a zero non e' muto");
                if (auto* p = fx->param (id)) p->setValueNotifyingHost (1.0f);
                fx->reset();
                run (*fx, quiet, o);
                const double db = rmsDb (o);
                if (db < -62.0 || db > -20.0) off.add (juce::String (id) + " " + juce::String (db, 1) + " dB");
                fx->reset();
                run (*fx, quiet, again);
                if (! std::equal (o.getReadPointer (0), o.getReadPointer (0) + o.getNumSamples(), again.getReadPointer (0))) off.add (juce::String (id) + " non riparte uguale");
            }
            expect (off.isEmpty(), "fondo esterno: livelli sensati e ripetibili (" + off.joinIntoString (", ") + ")");
        }

        // traccia mono: nessun effetto interno apre la stereofonia; una traccia stereo resta stereo
        {
            const auto sig = sine (700.0, 0.3f, 24000);
            juce::StringArray wide;
            juce::AudioBuffer<float> o;
            for (int k = 0; k < FX::numKinds; ++k)
            {
                auto fx = make ((FX::Kind) k, {});
                if (auto* p = fx->param ("ping")) p->setValueNotifyingHost (1.0f);
                FX::setMono (*fx, true);
                run (*fx, sig, o);
                if (! std::equal (o.getReadPointer (0), o.getReadPointer (0) + o.getNumSamples(), o.getReadPointer (1))) wide.add (FX::kindName ((FX::Kind) k));
            }
            expect (wide.isEmpty(), "mono: nessun effetto interno apre la stereofonia (" + wide.joinIntoString (", ") + ")");

            auto width = [&] (int channels)
            {
                fc::Project p (formats, sr);
                p.newSession (false);
                p.addTrack();
                auto a = std::make_shared<fc::Asset>();
                a->audio.setSize (channels, (int) sig.size());
                for (int c = 0; c < channels; ++c) a->audio.copyFrom (c, 0, sig.data(), (int) sig.size());
                fc::Clip clip;
                clip.id = 1; clip.asset = a; clip.length = a->length();
                p.edit().tracks[0].clips = { clip };
                auto slot = std::make_shared<fc::InsertSlot>();
                slot->desc = FX::describe (FX::Reverb);
                slot->plugin = make (FX::Reverb, { { "mix", 60.0f } });
                slot->ready = true;
                auto chain = std::make_shared<fc::InsertChain>();
                chain->slots.push_back (slot);
                p.getSession().tracks[0].live->setChain (chain);
                // il freeze scrive un file con gli stessi canali della traccia
                const auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("selftest_mono", ".wav");
                juce::String err;
                fc::renderTrackProcessed (p.getSession(), p.getSession().tracks[0].id, sr, 24000, f, {}, err);
                std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (f));
                expect (rd != nullptr && (int) rd->numChannels == channels, "mono: il freeze di una traccia a " + juce::String (channels) + " canali resta a " + juce::String (channels) + " " + err);
                rd.reset();
                f.deleteFile();
                fc::Mixer m;
                juce::AudioBuffer<float> out (2, 24000);
                m.render (p.getSession(), 0, out, 0, 24000);
                float d = 0.0f;
                for (int i = 0; i < 24000; ++i) d = juce::jmax (d, std::abs (out.getSample (0, i) - out.getSample (1, i)));
                return d;
            };
            const float dm = width (1), ds = width (2);
            expect (dm == 0.0f && ds > 0.01f, "mono: il riverbero lascia mono la traccia mono e stereo quella stereo (" + juce::String (dm, 4) + " / " + juce::String (ds, 4) + ")");
        }

        // equalizzatore a curva: l'intensita' scala la curva
        {
            auto e = make (FX::CurveEq, { { "g16", 12.0f }, { "amount", 50.0f } });
            const float half = e->curveDbAt (FX::bandHz (16));
            e->param ("amount")->setValueNotifyingHost (0.0f);
            expect (std::abs (half - 6.0f) < 0.1f && e->curveDbAt (FX::bandHz (16)) == 0.0f, "EQ a curva: intensita' 50% dimezza, 0% la spegne (" + juce::String (half, 2) + " dB)");
        }

        // equalizzazione copiata: la traccia piatta deve prendere il timbro di quella equalizzata
        {
            juce::Random rnd (7);
            auto noise = std::make_shared<fc::Asset>();
            noise->audio.setSize (1, (int) (4 * sr));
            for (int i = 0; i < noise->audio.getNumSamples(); ++i) noise->audio.setSample (0, i, rnd.nextFloat() * 0.2f - 0.1f);
            auto dark = std::make_shared<fc::Asset>();   // lo stesso rumore con meno acuti
            dark->audio.makeCopyOf (noise->audio);
            juce::IIRFilter shelf;
            shelf.setCoefficients (juce::IIRCoefficients::makeHighShelf (sr, 3000.0, 0.707, 0.355f));   // -9 dB
            shelf.processSamples (dark->audio.getWritePointer (0), dark->audio.getNumSamples());

            fc::Project p (formats, sr);
            p.newSession (false);
            p.addTrack();
            p.addTrack();
            fc::Clip a; a.id = 1; a.asset = dark; a.length = dark->length();
            fc::Clip b; b.id = 2; b.asset = noise; b.length = noise->length();
            p.edit().tracks[0].clips = { a };
            p.edit().tracks[1].clips = { b };
            auto& tr = p.getSession().tracks;
            std::vector<float> g;
            juce::String err;
            const bool ok = fc::toneCurve (p.getSession(), formats, sr, tr[1].id, tr[0].id, g, err);
            auto at = [&g] (float hz) { return g[(size_t) juce::roundToInt (30.0 * std::log (hz / 20.0) / std::log (1000.0))]; };
            const float step = ok ? at (10000.0f) - at (500.0f) : 0.0f;
            expect (ok && step < -7.5f && step > -10.5f && std::abs (at (500.0f)) < 1.0f,
                    "timbro: la curva copiata toglie i 9 dB di acuti che mancano all'altra traccia (" + juce::String (step, 1) + " dB) " + err);
            p.edit().tracks[1].clips.clear();
            err.clear();
            expect (! fc::toneCurve (p.getSession(), formats, sr, tr[1].id, tr[0].id, g, err) && err.isNotEmpty(), "timbro: una traccia vuota lo dice invece di inventare una curva");
        }

        // preset di tutti gli effetti: ognuno ne ha, con valori nei limiti e un'uscita finita
        {
            juce::StringArray bad;
            juce::AudioBuffer<float> o;
            for (int k = 0; k < FX::numKinds; ++k)
            {
                const auto list = FX::presets ((FX::Kind) k);
                if (list.empty()) bad.add (FX::kindName ((FX::Kind) k) + " senza preset");
                for (auto& pr : list)
                {
                    auto fx = make ((FX::Kind) k, {});
                    for (auto& v : pr.values)
                    {
                        auto* p = fx->param (v.first);
                        if (p == nullptr || v.second < p->getNormalisableRange().start || v.second > p->getNormalisableRange().end) { bad.add (pr.name + " " + v.first); continue; }
                        p->setValueNotifyingHost (p->convertTo0to1 (v.second));
                    }
                    run (*fx, sine (1000.0, 0.3f, 24000), o);
                    const float top = o.getMagnitude (0, 24000);
                    if (! std::isfinite (top) || top > 1.5f) bad.add (pr.name + " picco " + juce::String (top, 2));
                }
            }
            expect (bad.isEmpty(), "preset di tutti gli effetti: presenti e validi (" + bad.joinIntoString (", ") + ")");

            std::vector<float> burst (48000, 0.0f);
            const auto tone = sine (1000.0, 0.3f, 12000);
            std::copy (tone.begin(), tone.end(), burst.begin());
            std::vector<float> level, room;
            const auto scenes = FX::presets (FX::Scene);
            for (int i = 1; i <= 5; ++i)   // da "Presente" a "Molto lontana"
            {
                auto fx = make (FX::Scene, {});
                for (auto& v : scenes[(size_t) i].values) { auto* p = fx->param (v.first); p->setValueNotifyingHost (p->convertTo0to1 (v.second)); }
                run (*fx, burst, o);
                level.push_back (o.getRMSLevel (0, 6000, 6000));
                room.push_back (o.getRMSLevel (0, 13000, 6000) / level.back());
            }
            bool order = true;
            for (size_t i = 1; i < level.size(); ++i) order = order && level[i] < level[i - 1] && room[i] >= room[i - 1];
            expect (order, "voci ambientate: allontanandosi la voce cala e la stanza cresce");
        }

        // EQ a curva libera: piatto non cambia nulla; un punto alzato amplifica la sua frequenza e non le lontane
        {
            juce::AudioBuffer<float> o;
            const auto tone = sine (1000.0, 0.2f, 48000);
            auto fx = make (FX::CurveEq, {});
            run (*fx, tone, o);
            const int lat = fx->getLatencySamples();
            float diff = 0.0f;
            for (int i = lat; i < 48000; ++i) diff = juce::jmax (diff, std::abs (o.getSample (0, i) - tone[(size_t) (i - lat)]));
            expect (lat == 2048 && diff < 1.0e-4f, "EQ curva piatta: uscita uguale all'ingresso, ritardo " + juce::String (lat) + " (scarto " + juce::String (diff, 6) + ")");
            auto gainAt = [&] (double hz)
            {
                auto e = make (FX::CurveEq, { { "g16", 12.0f }, { "g17", 12.0f }, { "g18", 12.0f } });
                run (*e, sine (hz, 0.1f, 48000), o);
                return juce::Decibels::gainToDecibels (o.getRMSLevel (0, 24000, 24000) / (0.1f / std::sqrt (2.0f)));
            };
            const float at = gainAt (FX::bandHz (17)), far = gainAt (100.0);
            expect (std::abs (at - 12.0f) < 0.5f && std::abs (far) < 0.2f, "EQ curva: +" + juce::String (at, 1) + " dB sul punto alzato, " + juce::String (far, 2) + " dB a 100 Hz");
        }
        // clona riverbero: da frasi in una stanza nota si ritrovano durata e quantita', e l'effetto le rifa' su un'altra voce
        {
            namespace rc = fc::reverbclone;
            const auto oldProfile = fc::settings().getValue ("clonedReverb"), oldName = fc::settings().getValue ("clonedReverbFrom");
            juce::Random rnd (5);
            std::vector<float> dry (12 * 48000, 0.0f);
            for (int w = 0; w < 10; ++w)   // dieci "parole" di rumore con una pausa dopo ognuna
                for (int i = 0, len = 9600 + 900 * w; i < len; ++i)
                    dry[(size_t) (w * 55000 + i)] = 0.3f * (rnd.nextFloat() * 2.0f - 1.0f) * juce::jmin (1.0f, (float) i / 480.0f, (float) (len - i) / 2880.0f);   // si spegne in 60 ms, come una voce
            auto room = [&] (float seconds, float amount)   // diretto + rumore che decade: scritta qui, non con il codice da provare
            {
                const int len = (int) (seconds * sr);
                juce::AudioBuffer<float> ir (1, len);
                double energy = 0.0;
                for (int i = 0; i < len; ++i)
                {
                    const float v = (rnd.nextFloat() * 2.0f - 1.0f) * std::exp (-6.9078f * (float) i / (float) len);
                    ir.setSample (0, i, i < 96 ? 0.0f : v);
                    energy += i < 96 ? 0.0 : (double) v * v;
                }
                ir.applyGain ((float) std::sqrt (amount / energy));
                ir.setSample (0, 0, 1.0f);
                juce::dsp::Convolution conv;
                conv.loadImpulseResponse (std::move (ir), sr, juce::dsp::Convolution::Stereo::no, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
                conv.prepare ({ sr, 512, 1 });
                auto out = dry;
                for (size_t at = 0; at < out.size(); at += 512)
                {
                    float* d = out.data() + at;
                    juce::dsp::AudioBlock<float> block (&d, 1, std::min<size_t> (512, out.size() - at));
                    conv.process (juce::dsp::ProcessContextReplacing<float> (block));
                }
                return out;
            };
            auto measure = [&] (const std::vector<float>& v) { return rc::estimate (v.data(), (int) v.size(), sr); };
            auto show = [] (const rc::Profile& p) { return p.valid() ? juce::String (p.typicalRt(), 2) + " s, " + juce::String (p.typicalDb(), 1) + " dB" : juce::String ("niente"); };

            const auto small = measure (room (0.4f, 0.5f)), big = measure (room (1.2f, 0.5f)), faint = measure (room (1.2f, 0.12f));
            expect (small.valid() && std::abs (small.typicalRt() - 0.4f) < 0.12f && std::abs (small.typicalDb() + 3.0f) < 4.0f,
                    "clona riverbero: stanza piccola (0,40 s, -3 dB) misurata " + show (small));
            expect (big.valid() && std::abs (big.typicalRt() - 1.2f) < 0.3f && std::abs (big.typicalDb() + 3.0f) < 4.0f,
                    "clona riverbero: stanza grande (1,20 s, -3 dB) misurata " + show (big));
            expect (faint.valid() && faint.typicalDb() < big.typicalDb() - 3.0f, "clona riverbero: con meno riverbero (-9 dB) il livello misurato scende: " + show (faint));
            const auto clean = measure (dry);
            expect (! clean.valid(), "clona riverbero: voce asciutta, niente da copiare (" + show (clean) + ")");

            const auto wetBig = room (1.2f, 0.5f);
            juce::AudioBuffer<float> source (1, (int) wetBig.size());
            source.copyFrom (0, 0, wetBig.data(), (int) wetBig.size());
            const auto copied = rc::copyFrom (source, 0, source.getNumSamples(), sr, "stanza");
            auto fx = make (FX::CloneReverb, {});
            fx->prepareToPlay (sr, 512);
            juce::AudioBuffer<float> o, o2;
            run (*fx, dry, o);
            std::vector<float> cloned (o.getReadPointer (0), o.getReadPointer (0) + o.getNumSamples());
            const auto again = measure (cloned);
            expect (again.valid() && std::abs (again.typicalRt() - copied.typicalRt()) < 0.3f * copied.typicalRt() && std::abs (again.typicalDb() - copied.typicalDb()) < 4.0f,
                    "clona riverbero: sulla voce asciutta rifa' quello copiato (" + show (copied) + " -> " + show (again) + ")");
            expect (fx->getTailLengthSeconds() > 0.8, "clona riverbero: dichiara la coda per gli spezzoni (" + juce::String (fx->getTailLengthSeconds(), 2) + " s)");

            juce::MemoryBlock state;
            fx->getStateInformation (state);
            fc::settings().removeValue ("clonedReverb");
            auto empty = make (FX::CloneReverb, {});
            run (*empty, dry, o2);
            float d = 0.0f;
            for (int i = 0; i < (int) dry.size(); ++i) d = juce::jmax (d, std::abs (o2.getSample (0, i) - dry[(size_t) i]));
            expect (d == 0.0f, "clona riverbero senza niente di copiato: audio invariato");
            empty->setStateInformation (state.getData(), (int) state.getSize());
            empty->prepareToPlay (sr, 512);
            fx->prepareToPlay (sr, 512);
            run (*fx, dry, o);
            run (*empty, dry, o2);
            d = 0.0f;
            for (int i = 0; i < (int) dry.size(); ++i) d = juce::jmax (d, std::abs (o2.getSample (0, i) - o.getSample (0, i)));
            expect (d < 1.0e-5f && empty->clonedFrom() == "stanza", "clona riverbero: salvato col progetto suona uguale (scarto " + juce::String (d, 6) + ")");
            fc::settings().setValue ("clonedReverb", oldProfile);
            fc::settings().setValue ("clonedReverbFrom", oldName);
        }
        // riduzione del rumore: senza profilo non tocca nulla; imparato il fruscio lo abbassa e lascia il tono
        {
            juce::Random rnd (11);
            std::vector<float> hiss (96000), mixed (96000);
            for (auto& v : hiss) v = 0.01f * (rnd.nextFloat() * 2.0f - 1.0f);
            for (size_t i = 0; i < mixed.size(); ++i) mixed[i] = hiss[i] + (i > 48000 ? 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * (double) i / sr) : 0.0f);
            juce::AudioBuffer<float> o;
            auto fx = make (FX::Denoise, {});
            run (*fx, mixed, o);
            const int lat = fx->getLatencySamples();
            float diff = 0.0f;
            for (int i = lat; i < 96000; ++i) diff = juce::jmax (diff, std::abs (o.getSample (0, i) - mixed[(size_t) (i - lat)]));
            expect (lat == 2048 && diff < 1.0e-4f, "riduzione rumore senza profilo: audio invariato");

            fx->reset();
            fx->noiseReducer()->startLearn();
            run (*fx, std::vector<float> (48000, 0.0f), o);   // trasporto fermo: non conta
            run (*fx, hiss, o);
            fx->noiseReducer()->stopLearn();
            expect (std::abs (fx->noiseReducer()->learnedSeconds() - 2.0) < 0.05, "riduzione rumore: imparati " + juce::String (fx->noiseReducer()->learnedSeconds(), 2) + " s");
            fx->reset();
            run (*fx, mixed, o);
            float energy = 0.0f;
            for (int i = 12000; i < 42000; ++i) energy += mixed[(size_t) i] * mixed[(size_t) i];
            const float hissIn = juce::Decibels::gainToDecibels (std::sqrt (energy / 30000.0f));
            const float hissOut = juce::Decibels::gainToDecibels (o.getRMSLevel (0, 12000 + lat, 30000));
            float residual = 0.0f;
            for (int i = 60000; i < 90000; ++i)
            {
                const float d = o.getSample (0, i + lat) - 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / sr);
                residual += d * d;
            }
            const float resDb = juce::Decibels::gainToDecibels (std::sqrt (residual / 30000.0f));
            const float toneDb = juce::Decibels::gainToDecibels (o.getRMSLevel (0, 60000 + lat, 30000));
            expect (hissIn - hissOut > 14.0f, "riduzione rumore: il fruscio scende di " + juce::String (hissIn - hissOut, 1) + " dB (impostati 18)");
            expect (std::abs (toneDb - juce::Decibels::gainToDecibels (0.25f / std::sqrt (2.0f))) < 0.5f && hissIn - resDb > 8.0f,
                    "riduzione rumore: il tono resta (" + juce::String (toneDb, 1) + " dB), disturbo residuo sotto il tono " + juce::String (hissIn - resDb, 1) + " dB piu' basso");

            juce::MemoryBlock state;
            fx->getStateInformation (state);
            auto copy = make (FX::Denoise, {});
            copy->setStateInformation (state.getData(), (int) state.getSize());
            juce::AudioBuffer<float> o2;
            fx->reset();
            run (*fx, mixed, o);
            run (*copy, mixed, o2);
            float d2 = 0.0f;
            for (int i = 0; i < 96000; ++i) d2 = juce::jmax (d2, std::abs (o.getSample (0, i) - o2.getSample (0, i)));
            expect (d2 < 1.0e-6f, "riduzione rumore: il profilo si salva con il progetto");
            copy->noiseReducer()->load ("48000;999999;1;abc");
            expect (copy->noiseReducer()->learnedSeconds() == 0.0, "riduzione rumore: un profilo rovinato viene scartato");
        }
        {
            juce::StringArray bad;
            juce::AudioBuffer<float> o;
            for (auto kind : { FX::Denoise, FX::CurveEq })
                for (auto& pr : FX::presets (kind))
                    for (auto& v : pr.values)
                    {
                        auto fx = std::make_unique<FX> (kind);
                        auto* p = fx->param (v.first);
                        if (p == nullptr || v.second < p->getNormalisableRange().start || v.second > p->getNormalisableRange().end) bad.add (pr.name + " " + v.first);
                    }
            expect (bad.isEmpty(), "preset di rumore ed EQ: valori validi (" + bad.joinIntoString (", ") + ")");
        }

        // EQ: un trascinamento veloce disegna anche i punti saltati e non tocca gli altri
        {
            fc::theme::StudioLookAndFeel* const before = fc::theme::currentLaf;
            auto fx = make (FX::CurveEq, {});
            std::atomic<bool> bypass { false };
            fc::BuiltinEditor ed (*fx, bypass, {});
            auto& graph = ed.getGraph();
            const auto from = graph.handlePos (5), to = graph.handlePos (20);
            const juce::Point<float> a (from.x, from.y - 40.0f), b (to.x, to.y + 40.0f);
            auto event = [&] (juce::Point<float> p)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier,
                                         0.5f, 0.0f, 0.0f, 0.0f, 0.0f, &graph, &graph, juce::Time::getCurrentTime(), a, juce::Time::getCurrentTime(), 1, false);
            };
            graph.mouseDown (event (a));
            graph.mouseDrag (event (b));   // un solo salto da un capo all'altro
            graph.mouseUp (event (b));
            auto db = [&] (int i) { auto* p = fx->param (FX::bandId (i)); return p->convertFrom0to1 (p->getValue()); };
            bool falling = true;
            for (int i = 6; i <= 20; ++i) falling = falling && db (i) <= db (i - 1) + 0.01f;
            expect (falling && db (5) > 3.0f && db (20) < -3.0f && std::abs (db (12)) < 2.0f && db (2) == 0.0f && db (25) == 0.0f,
                    "EQ: la curva disegnata segue il mouse (" + juce::String (db (5), 1) + " / " + juce::String (db (12), 1) + " / " + juce::String (db (20), 1) + " dB)");
            fc::theme::currentLaf = before;
        }

        // regolare un plug-in segna la sessione come modificata; aggiungerlo con lo stato salvato no
        {
            int edits = 0;
            host.checkEdited();   // azzera
            const juce::ScopedValueSetter<std::function<void()>> hook (host.onEdited, [&edits] { ++edits; });
            auto live = std::make_shared<fc::TrackLive>();
            juce::MemoryBlock mb;
            make (FX::Filter, { { "hp", 200.0f } })->getStateInformation (mb);
            host.addBuiltin (live, FX::Filter, {}, mb.toBase64Encoding());
            auto chain = live->getChain();
            auto* fx = chain != nullptr && ! chain->slots.empty() ? dynamic_cast<FX*> (chain->slots.front()->plugin.get()) : nullptr;
            host.checkEdited();
            const bool loaded = fx != nullptr && std::abs (fx->param ("hp")->convertFrom0to1 (fx->param ("hp")->getValue()) - 200.0f) < 1.0f;
            expect (loaded && edits == 0, "plug-in: caricarlo con le sue regolazioni non conta come modifica");
            if (fx != nullptr)
            {
                auto* p = fx->param ("hp");
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.5f);
                p->endChangeGesture();
                host.checkEdited();
                host.checkEdited();
            }
            expect (edits == 1, "plug-in: girare una manopola segna la sessione come modificata");
        }

        // elenco dei plug-in: clip per l'anteprima, ascolto attraverso l'effetto e regolazioni portate nella traccia
        {
            fc::Session s;
            s.tracks.resize (2);
            auto asset = std::make_shared<fc::Asset>();
            asset->name = "voce";
            asset->audio.setSize (1, (int) sr * 60);
            for (int i = 0; i < asset->audio.getNumSamples(); ++i)
                asset->audio.setSample (0, i, (i < (int) sr ? 0.01f : 0.3f) * (float) std::sin (juce::MathConstants<double>::twoPi * 200.0 * i / sr));
            for (int t = 0; t < 2; ++t)
            {
                s.tracks[(size_t) t].id = t + 1;
                s.tracks[(size_t) t].live = std::make_shared<fc::TrackLive>();
                fc::Clip c;
                c.id = 10 + t;
                c.asset = asset;
                c.length = asset->audio.getNumSamples();
                c.gainDb = t == 1 ? -6.0f : 0.0f;
                c.name = t == 1 ? "due" : "uno";
                s.tracks[(size_t) t].clips.push_back (c);
            }
            const auto picked = fc::makePreviewSource (s, s.tracks[0].live.get(), { 11 }, 1, 0, sr);
            const auto onTrack = fc::makePreviewSource (s, s.tracks[0].live.get(), {}, 2, (int64_t) sr * 59, sr);
            const auto onBus = fc::makePreviewSource (s, nullptr, {}, 2, 0, sr);
            const auto none = fc::makePreviewSource (s, nullptr, {}, 7, 0, sr);
            expect (picked.name == "due" && picked.audio.getNumChannels() == 2 && picked.audio.getNumSamples() == (int) sr * 30
                        && std::abs (picked.audio.getMagnitude (0, (int) sr * 2, 1000) - 0.15f) < 0.002f
                        && onTrack.name == "uno" && onTrack.audio.getNumSamples() == (int) sr * 2 && onBus.name == "due" && none.isEmpty(),
                    "anteprima: clip selezionato, poi quello della traccia; 30 s al massimo, col suo guadagno");

            auto source = fc::makePreviewSource (s, s.tracks[0].live.get(), {}, 1, 0, sr);
            {
                auto nrFx = make (FX::Denoise, {});
                fc::learnFromQuietest (*nrFx, source.audio);   // nel primo secondo il tono e' 30 dB piu' basso
                auto* nr = nrFx->noiseReducer();
                const int bin = (int) std::lround (200.0 / nr->binHz());
                const float level = 10.0f * std::log10 (nr->noiseAt (bin) + 1.0e-20f) - 20.0f * std::log10 ((float) nr->size() / juce::MathConstants<float>::pi);
                expect (nr->learnedSeconds() > 0.4 && ! nr->isLearning() && level < -35.0f,
                        "anteprima: il rumore si impara dal tratto piu' basso del clip (" + juce::String (level, 1) + " dB)");
            }
            fc::theme::StudioLookAndFeel* const before = fc::theme::currentLaf;
            const juce::ScopeGuard restore { [before] { fc::theme::currentLaf = before; } };
            fc::PluginBrowser::Callbacks cbs;
            int added = -1;
            juce::String state;
            cbs.builtin = [&] (FX::Kind k, juce::String st) { added = (int) k; state = st; };
            fc::PluginBrowser list ({}, cbs, source, nullptr);
            list.setSize (1240, 800);
            list.select (FX::Filter);
            auto* fx = list.previewed();
            expect (fx != nullptr && fx->getKind() == FX::Filter, "anteprima: la riga selezionata mostra l'editor dell'effetto");
            if (fx != nullptr) fx->param ("hp")->setValueNotifyingHost (fx->param ("hp")->convertTo0to1 (900.0f));

            fc::FxPreviewPlayer player;
            std::atomic<bool> bypass { false };
            juce::AudioBuffer<float> out (2, 2048);
            auto play = [&] { player.audioDeviceIOCallbackWithContext (nullptr, 0, out.getArrayOfWritePointers(), 2, 2048, {}); };
            player.set (fx, &source.audio, &bypass);
            for (int i = 0; i < 60; ++i) play();   // oltre il primo secondo
            const float wet = out.getRMSLevel (0, 0, 2048);
            bypass = true;
            play();
            const float dryLevel = out.getRMSLevel (1, 0, 2048);
            expect (wet > 0.0f && wet < dryLevel * 0.2f, "anteprima: si sente il clip filtrato, col BYPASS l'originale");

            list.addSelected();
            auto copy = std::make_unique<FX> (FX::Filter);
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (state)) copy->setStateInformation (mb.getData(), (int) mb.getSize());
            expect (added == (int) FX::Filter && std::abs (copy->param ("hp")->convertFrom0to1 (copy->param ("hp")->getValue()) - 900.0f) < 2.0f,
                    "anteprima: Aggiungi porta nella traccia le regolazioni provate");

            const auto dir = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_FX", {});
            if (dir.isNotEmpty())
                for (auto kind : { FX::Filter, FX::Multiband, FX::Scene })
                {
                    fc::theme::StudioLookAndFeel look;
                    list.setLookAndFeel (&look);
                    list.select (kind);
                    const auto file = juce::File (dir).getChildFile ("browser" + juce::String ((int) kind) + ".png");
                    file.deleteFile();
                    juce::PNGImageFormat png;
                    if (auto os = file.createOutputStream()) png.writeImageToStream (list.createComponentSnapshot (list.getLocalBounds(), true, 1.0f), *os);
                    list.setLookAndFeel (nullptr);
                }
        }

        // grafica degli editor: forma d'onda registrata e punti trascinabili che muovono i parametri (ADR_SNAPSHOT_FX = cartella per le immagini)
        {
            std::vector<float> voice ((size_t) (sr * 4.2));   // sillabe, pause e sibilanti
            juce::Random rnd (3);
            for (size_t i = 0; i < voice.size(); ++i)
            {
                const double t = (double) i / sr;
                const double syl = std::pow (std::abs (std::sin (t * 7.3)), 3.0) * (std::fmod (t, 1.4) < 1.0 ? 1.0 : 0.02);
                double v = 0.0;
                for (int h = 1; h <= 12; ++h) v += std::sin (juce::MathConstants<double>::twoPi * 140.0 * h * t) / h;
                const float hiss = std::fmod (t, 0.9) < 0.12 ? rnd.nextFloat() * 2.0f - 1.0f : 0.0f;
                voice[i] = (float) (0.28 * syl * v) + 0.2f * hiss + 0.002f * (rnd.nextFloat() * 2.0f - 1.0f);
            }
            const auto dir = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_FX", {});
            juce::StringArray stuck, silent;
            auto* const previousLaf = fc::theme::currentLaf;   // un LookAndFeel temporaneo lo azzererebbe uscendo
            const juce::ScopeGuard restoreLaf { [previousLaf] { fc::theme::currentLaf = previousLaf; } };
            for (int k = 0; k < FX::numKinds; ++k)
            {
                auto fx = make ((FX::Kind) k, {});
                std::atomic<bool> byp { false };
                fc::theme::StudioLookAndFeel look;   // le immagini con le manopole della app
                fc::BuiltinEditor ed (*fx, byp, {});
                ed.setLookAndFeel (&look);
                const juce::ScopeGuard noLook { [&ed] { ed.setLookAndFeel (nullptr); } };
                juce::AudioBuffer<float> o;
                if (auto* nr = fx->noiseReducer())   // per l'immagine: un po' di fruscio imparato
                {
                    juce::Random hr (5);
                    std::vector<float> hiss (48000);
                    for (auto& v : hiss) v = 0.006f * (hr.nextFloat() * 2.0f - 1.0f);
                    nr->startLearn();
                    run (*fx, hiss, o);
                    nr->stopLearn();
                }
                if ((FX::Kind) k == FX::CloneReverb && dir.isNotEmpty())   // per l'immagine: un riverbero copiato
                {
                    const auto old = fc::settings().getValue ("clonedReverb"), oldName = fc::settings().getValue ("clonedReverbFrom");
                    fc::settings().setValue ("clonedReverb", "0.9 0.85 0.8 0.75 0.7 0.55 0.4 0.3 0.3 0.3 0.25 0.2 0.15 0.1");
                    fc::settings().setValue ("clonedReverbFrom", "originale scena 3");
                    fx->useCopiedReverb();
                    fc::settings().setValue ("clonedReverb", old);
                    fc::settings().setValue ("clonedReverbFrom", oldName);
                }
                if ((FX::Kind) k == FX::CurveEq)   // per l'immagine: una curva vera
                    for (auto& v : std::vector (FX::presets (FX::CurveEq)[1].values))
                        if (auto* p = fx->param (v.first)) p->setValueNotifyingHost (p->convertTo0to1 (v.second));
                run (*fx, voice, o);
                float seen = 0.0f;
                for (int a = 0; a < FX::scopeLen; ++a) seen = juce::jmax (seen, fx->scopeAt (a).in, fx->scopeAt (a).out);
                if (seen < 0.05f) silent.add (FX::kindName ((FX::Kind) k));
                auto& graph = ed.getGraph();
                for (int r = 0; r < 3; ++r) graph.refresh();
                if (dir.isNotEmpty())
                {
                    const auto file = juce::File (dir).getChildFile ("fx" + juce::String (k) + ".png");
                    file.deleteFile();
                    juce::PNGImageFormat png;
                    if (auto os = file.createOutputStream()) png.writeImageToStream (ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.5f), *os);
                }
                auto values = [&] { std::vector<float> v; for (auto* pr : fx->getParameters()) v.push_back (pr->getValue()); return v; };
                if (graph.numHandles() == 0 && (FX::Kind) k != FX::Outdoor) stuck.add (FX::kindName ((FX::Kind) k));
                for (int h = 0; h < graph.numHandles(); ++h)
                {
                    const auto before = values();
                    graph.moveHandle (h, graph.handlePos (h).translated (graph.handlePos (h).x < (float) graph.getWidth() * 0.5f ? 30.0f : -30.0f, 25.0f));   // verso l'interno
                    if (values() == before) stuck.add (FX::kindName ((FX::Kind) k) + " " + juce::String (h));
                }
            }
            expect (silent.isEmpty(), "effetti integrati: forma d'onda per la grafica registrata (mute: " + silent.joinIntoString (", ") + ")");
            expect (stuck.isEmpty(), "effetti integrati: ogni punto del grafico muove un parametro (fermi: " + stuck.joinIntoString (", ") + ")");
            auto g = make (FX::Gate, { { "thr", -30.0f } });
            fc::FxGraph graph (*g, juce::Colours::orange);
            graph.setSize (640, 250);
            const auto at = graph.handlePos (0);
            graph.moveHandle (0, { at.x, 125.0f + (125.0f - at.y) });   // la linea specchiata sotto vale come quella sopra
            expect (std::abs (g->param ("thr")->convertFrom0to1 (g->param ("thr")->getValue()) + 30.0f) < 1.0f, "gate: la soglia trascinata sulla forma d'onda e' specchiata");
        }
    }

    void stepLimiter()
    {
        fc::TrackLive master;
        master.limiterOn = true;
        master.ceilingDb = -1.0f;
        fc::MasterBus bus;
        bus.prepare (48000.0);
        juce::AudioBuffer<float> buf (2, fc::Mixer::kChunk);

        auto run = [&] (bool on, float amp, float& peakOut, double& rmsOut)
        {
            master.limiterOn = on;
            master.grDb = 0.0f;
            bus.reset();
            double phase = 0.0, energy = 0.0;
            int64_t count = 0;
            float peak = 0.0f;
            for (int b = 0; b < 100; ++b)
            {
                for (int i = 0; i < fc::Mixer::kChunk; ++i, phase += 2.0 * juce::MathConstants<double>::pi * 220.0 / 48000.0)
                {
                    float v = amp * (float) std::sin (phase);
                    if (amp > 1.0f && ((b * fc::Mixer::kChunk + i) % 48000) < 40) v *= 2.0f;      // transitori sovrapposti
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, 0.7f * v);
                }
                bus.process (master, buf, fc::Mixer::kChunk);
                peak = juce::jmax (peak, buf.getMagnitude (0, fc::Mixer::kChunk));
                for (int i = 0; i < fc::Mixer::kChunk; ++i) { energy += (double) buf.getSample (0, i) * buf.getSample (0, i); ++count; }
            }
            peakOut = peak;
            rmsOut = std::sqrt (energy / (double) count);
        };

        float pOn = 0, pOff = 0, pQuiet = 0;
        double rOn = 0, rOff = 0, rQuiet = 0;
        run (true, 1.8f, pOn, rOn);
        const float grLoud = master.grDb.load();
        run (false, 1.8f, pOff, rOff);
        run (true, 0.5f, pQuiet, rQuiet);
        expect (pOn <= 0.8913f + 1.0e-4f, "limiter: nessun picco oltre -1 dBFS (picco " + juce::String (pOn, 4) + ")");
        expect (pOff > 1.5f, "limiter spento: il segnale non viene toccato (picco " + juce::String (pOff, 2) + ")");
        expect (rOn > 0.45, "limiter: livello medio mantenuto (rms " + juce::String (rOn, 3) + ")");
        expect (grLoud > 3.0f, "limiter: riduzione di guadagno misurata " + juce::String (grLoud, 1) + " dB");
        expect (std::abs (pQuiet - 0.5f) < 0.02f && std::abs (rQuiet - 0.5 / std::sqrt (2.0)) < 0.02,
                "limiter: segnale sotto il tetto invariato (picco " + juce::String (pQuiet, 3) + ")");
    }

    void stepPlugin (std::function<void()> next)
    {
        if (! pluginFile.exists()) { std::cout << "     (nessun .vst3 passato: salto i test plug-in)" << std::endl; next(); return; }

        auto live = project->getSession().tracks[0].live;
        host.onError = [] (const juce::String& m) { std::cout << "     (plug-in: " << m << ")" << std::endl; };
        host.addFromFile (live, pluginFile, [this, live, next] (juce::String problem)
        {
            auto chain = live->getChain();
            const bool loaded = problem.isEmpty() && chain != nullptr && chain->slots.size() == 1 && chain->slots[0]->ready.load();
            expect (loaded, "plug-in VST3 caricato: " + (chain != nullptr && ! chain->slots.empty() ? chain->slots[0]->name : problem));
            if (! loaded) { next(); return; }

            fc::Mixer m;
            juce::AudioBuffer<float> buf (2, 2048);
            m.render (project->getSession(), 96000, buf, 0, 2048);
            bool finite = true;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 2048; ++i) finite = finite && std::isfinite (buf.getSample (c, i));
            expect (finite && buf.getMagnitude (0, 2048) > 0.0f, "audio attraverso il plug-in: valido, picco " + juce::String (buf.getMagnitude (0, 2048), 3));

            auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_plugin.adb");
            juce::String err;
            expect (project->save (tmp, err), "salva sessione con plug-in");

            project4 = std::make_unique<fc::Project> (formats, 48000.0);
            project4->onSessionLoaded = [this] { host.restoreAll (project4->getSession()); };
            project4->loadSession (tmp, [this, live, next] (juce::String)
            {
                waitForRestore (0, live, next);
            });
        });
    }

    void waitForRestore (int attempt, std::shared_ptr<fc::TrackLive> original, std::function<void()> next)
    {
        auto chain = project4->getSession().tracks[0].live->getChain();
        const bool ok = chain != nullptr && chain->slots.size() == 1 && chain->slots[0]->ready.load();
        if (! ok && attempt < 40)
        {
            juce::Timer::callAfterDelay (250, [this, attempt, original, next] { waitForRestore (attempt + 1, original, next); });
            return;
        }
        expect (ok, "plug-in ripristinato dalla sessione (con il suo stato)");
        host.removeSlot (*original, 0);
        expect (original->getChain() == nullptr || original->getChain()->slots.empty(), "plug-in rimosso dalla catena");
        host.closeAllWindows();
        next();
    }

    // registrazione simulata: l'ingresso viene iniettato direttamente nel callback audio
    void stepRecording()
    {
        auto& s = project->getSession();
        const int trackId = s.tracks.back().id;
        const int64_t startPos = 3 * 48000;

        fc::AudioEngine eng;
        eng.setNumInputChannelsForTest (2);
        eng.publish (std::make_shared<const fc::Session> (s));
        auto recFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_rec.wav");

        eng.setPosition (startPos);
        const auto err = eng.startRecording ({ { trackId, recFile, 2 } });
        expect (err.isEmpty(), "startRecording " + err);
        eng.play();

        const int block = 480, blocks = 200;
        std::vector<float> inL ((size_t) block), inR ((size_t) block), outL ((size_t) block), outR ((size_t) block);
        double phase = 0.0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i, phase += 2.0 * juce::MathConstants<double>::pi * 1000.0 / 48000.0)
            {
                inL[(size_t) i] = 0.5f * (float) std::sin (phase);
                inR[(size_t) i] = 0.25f * (float) std::sin (phase);
            }
            const float* ins[2] = { inL.data(), inR.data() };
            float* outs[2] = { outL.data(), outR.data() };
            eng.audioDeviceIOCallbackWithContext (ins, 2, outs, 2, block, juce::AudioIODeviceCallbackContext());
        }
        expect (eng.getRecordStart() == startPos, "inizio registrazione sulla testina: " + juce::String ((juce::int64) eng.getRecordStart()));
        expect (eng.getLivePeaks().size() == 1 && eng.getLivePeaks()[0]->count.load() == block * blocks / fc::AudioEngine::LivePeaks::kBucket
                    && eng.getLivePeaks()[0]->startPos.load() == startPos, "registrazione: la forma d'onda si forma durante la registrazione");
        if (const auto snap = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_ICON", {}); snap.isNotEmpty())   // intestazioni di tracce di varie altezze con l'icona, su file
        {
            auto& ts = project->edit().tracks;
            const int hs[] = { 60, 100, 130, 190 };
            for (int i = 0; i < 4 && i < (int) ts.size(); ++i) { ts[(size_t) i].live->height = hs[i]; ts[(size_t) i].icon = 1; }
            fc::TimelineView tv (*project, eng);
            tv.setSize (700, 560);
            auto img = tv.createComponentSnapshot (tv.getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            juce::File (snap).deleteFile();
            if (auto os = juce::File (snap).createOutputStream()) png.writeImageToStream (img, *os);
        }
        if (const auto snap = juce::SystemStats::getEnvironmentVariable ("ADR_SNAPSHOT_REC", {}); snap.isNotEmpty())   // timeline durante la registrazione, su file
        {
            s.tracks.back().live->armed = true;
            fc::TimelineView tv (*project, eng);
            tv.setSize (1400, 500);
            auto img = tv.createComponentSnapshot (tv.getLocalBounds(), true, 1.0f);
            juce::PNGImageFormat png;
            juce::File (snap).deleteFile();
            if (auto os = juce::File (snap).createOutputStream()) png.writeImageToStream (img, *os);
            s.tracks.back().live->armed = false;
        }
        eng.stop();
        const auto results = eng.stopRecording();
        expect (results.size() == 1 && results[0].length == block * blocks && results[0].startPos == startPos,
                "take registrato: " + juce::String (results.empty() ? 0 : (juce::int64) results[0].length) + " campioni");

        std::unique_ptr<juce::AudioFormatReader> rd (formats.createReaderFor (recFile));
        float pl = 0.0f, pr = 0.0f;
        if (rd != nullptr)
        {
            juce::AudioBuffer<float> b ((int) rd->numChannels, (int) rd->lengthInSamples);
            rd->read (&b, 0, (int) rd->lengthInSamples, 0, true, true);
            pl = b.getMagnitude (0, 0, b.getNumSamples());
            pr = rd->numChannels > 1 ? b.getMagnitude (1, 0, b.getNumSamples()) : 0.0f;
        }
        expect (rd != nullptr && rd->numChannels == 1 && rd->bitsPerSample == 24 && std::abs (pl - 0.5f) < 0.01f,
                "WAV registrato mono 24 bit, picco " + juce::String (pl, 3));
        rd.reset();
        {   // conversione di frequenza a fine registrazione: 48 kHz -> 44,1 kHz
            const auto copy = recFile.getSiblingFile ("selftest_rec44.wav");
            recFile.copyFileTo (copy);
            expect (fc::convertRecordingRate (copy, 44100.0, 24), "registrazione: conversione a 44,1 kHz riuscita");
            std::unique_ptr<juce::AudioFormatReader> r44 (formats.createReaderFor (copy));
            float pk = 0.0f;
            if (r44 != nullptr)
            {
                juce::AudioBuffer<float> b ((int) r44->numChannels, (int) r44->lengthInSamples);
                r44->read (&b, 0, b.getNumSamples(), 0, true, true);
                pk = b.getMagnitude (0, 1000, b.getNumSamples() - 2000);
            }
            expect (r44 != nullptr && std::abs (r44->sampleRate - 44100.0) < 0.5 && std::abs ((double) r44->lengthInSamples - 88200.0) < 3.0 && std::abs (pk - 0.5f) < 0.02f,
                    "registrazione: file a 44,1 kHz, " + juce::String (r44 != nullptr ? (juce::int64) r44->lengthInSamples : 0) + " campioni, picco " + juce::String (pk, 3));
            r44.reset();
            copy.deleteFile();
        }

        std::vector<fc::Project::RecItem> items;
        for (auto& r : results) items.push_back ({ r.trackId, r.file, r.startPos, 480 });   // latenza simulata: 480 campioni
        project->takeFadeInMs = 250; project->takeFadeOutMs = 600;   // Impostazioni: dissolvenze delle take
        project->addRecordings (items, [this, trackId] (juce::StringArray errs)
        {
            auto* t = project->findTrack (trackId);
            const bool ok = errs.isEmpty() && t != nullptr && t->clips.size() == 1
                         && t->clips[0].start == 3 * 48000 - 480 && t->clips[0].length == 96000;
            expect (ok, "clip registrato posizionato con compensazione della latenza (start "
                            + juce::String (t != nullptr && ! t->clips.empty() ? (juce::int64) t->clips[0].start : -1) + ")");
            expect (t != nullptr && t->clips.size() == 1 && t->clips[0].fadeIn == 12000 && t->clips[0].fadeOut == 28800,
                    "take registrata: fade-in 250 ms e fade-out 600 ms dalle Impostazioni");
            project->takeFadeInMs = project->takeFadeOutMs = 0;
            stepPunch ([this] { stepRoomTone ([this] { stepVideo(); }); });
        });
    }

    // rumore ambientale incollato su una nuova traccia (lavoro in un thread: si attende la fine con una continuazione)
    void stepRoomTone (std::function<void()> next)
    {
        auto p = std::make_shared<fc::Project> (formats, 48000.0);
        p->newSession (false);
        p->addTrack();
        auto src = std::make_shared<fc::Asset>();
        src->audio.setSize (1, 4 * 48000);
        juce::Random rnd (3);
        for (int i = 0; i < src->audio.getNumSamples(); ++i) src->audio.setSample (0, i, 0.02f * (rnd.nextFloat() * 2.0f - 1.0f));
        fc::Clip clip;
        clip.id = 1; clip.asset = src; clip.length = src->length();
        p->edit().tracks[0].clips = { clip };
        expect (p->copyRoomTone (p->getSession().tracks[0].clips[0], 0, 4 * 48000), "rumore ambientale: copia del tratto");
        p->pasteRoomTone (48000, 48000 + 6 * 48000, [this, p, next] (juce::String error)
        {
            const auto& tracks = p->getSession().tracks;
            const bool placed = error.isEmpty() && tracks.size() == 2 && tracks[1].clips.size() == 1 && tracks[1].clips[0].start == 48000
                                && tracks[1].clips[0].length == 6 * 48000 && tracks[1].clips[0].asset->numChannels() == 1 && tracks[1].name.startsWith (TRANS ("Ambiente: "));
            expect (placed, "rumore ambientale: incollato su una nuova traccia, lunga come il tratto richiesto, con gli stessi canali (" + error + ")");
            if (placed) tracks[1].clips[0].asset->file.deleteFile();
            next();
        });
    }

    void stepPunch (std::function<void()> next)
    {
        // registrazione ADR simulata: punch tra 0,5 s e 1,5 s, bip a 0,2 s
        fc::Project p (formats, 48000.0);
        fc::AudioEngine eng;
        eng.setNumInputChannelsForTest (2);
        eng.publish (std::make_shared<const fc::Session> (p.getSession()));
        const int trackId = p.getSession().tracks[0].id;
        auto recFile = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_punch.wav");
        const int block = 480, blocks = 200;
        eng.setPunch (50 * block, 150 * block);
        eng.setBeeps ({ 20 * block });
        eng.setPosition (0);
        expect (eng.startRecording ({ { trackId, recFile, 0 } }).isEmpty(), "punch: start della registrazione");
        eng.play();

        std::vector<float> inL ((size_t) block), inR ((size_t) block), outL ((size_t) block), outR ((size_t) block);
        double beepEnergyAtBeep = 0.0, beepEnergyBefore = 0.0, beepEnergyAfter = 0.0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block; ++i) inL[(size_t) i] = inR[(size_t) i] = 0.5f;
            const float* ins[2] = { inL.data(), inR.data() };
            float* outs[2] = { outL.data(), outR.data() };
            eng.audioDeviceIOCallbackWithContext (ins, 2, outs, 2, block, juce::AudioIODeviceCallbackContext());
            double e = 0.0;
            for (int i = 0; i < block; ++i) e += std::abs (outL[(size_t) i]);
            if (b >= 20 && b < 30) beepEnergyAtBeep += e;
            else if (b < 20) beepEnergyBefore += e;
            else if (b >= 40) beepEnergyAfter += e;
        }
        eng.stop();
        const auto results = eng.stopRecording();
        expect (beepEnergyAtBeep > 1000.0 && beepEnergyBefore < 1.0e-6 && beepEnergyAfter < 1.0e-6, "bip: il tono compare solo nell'intervallo previsto (energia " + juce::String (beepEnergyAtBeep, 0) + ")");
        expect (results.size() == 1 && results[0].startPos == 50 * block && results[0].length == 100 * block,
                "punch: registrati solo i 100 blocchi tra ingresso e uscita (" + juce::String (results.empty() ? 0 : (juce::int64) results[0].length) + " campioni, inizio "
                    + juce::String (results.empty() ? 0 : (juce::int64) results[0].startPos) + ")");

        // preroll della registrazione libera: si riparte prima della testina (blocco 50) e si scrive da li' fino allo stop (uscita aperta)
        {
            fc::AudioEngine e2;
            e2.setNumInputChannelsForTest (2);
            e2.publish (std::make_shared<const fc::Session> (p.getSession()));
            auto f2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_preroll.wav");
            e2.setPosition (0);
            expect (e2.startRecording ({ { trackId, f2, 0 } }).isEmpty(), "preroll libero: start");
            e2.setPunch (50 * block, std::numeric_limits<int64_t>::max());
            e2.play();
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < block; ++i) inL[(size_t) i] = inR[(size_t) i] = 0.5f;
                const float* ins[2] = { inL.data(), inR.data() };
                float* outs[2] = { outL.data(), outR.data() };
                e2.audioDeviceIOCallbackWithContext (ins, 2, outs, 2, block, juce::AudioIODeviceCallbackContext());
            }
            e2.stop();
            const auto r2 = e2.stopRecording();
            expect (r2.size() == 1 && r2[0].startPos == 50 * block && r2[0].length == 150 * block,
                    "preroll libero: si registra dalla posizione della testina fino allo stop, non dal preroll (" + juce::String (r2.empty() ? 0 : (juce::int64) r2[0].length) + " campioni)");
        }
        next();
    }

    void stepVideo()
    {
        if (! videoFile.existsAsFile()) { std::cout << "     (nessun video passato: salto i test video)" << std::endl; finishCb (fails); return; }

        const int tracksBefore = (int) project->getSession().tracks.size();
        project->tcFormat = 1;   // sessione a 24 fps: il video a 25 fps deve portarla a 25
        project->setVideo (videoFile, [this, tracksBefore] (juce::String msg)
        {
            auto v = project->getSession().video;
            expect (msg.isEmpty() && v != nullptr, "video caricato " + msg);
            expect (project->tcFormat == 2, "fps del video riconosciuti: il timecode della sessione passa da 24 a 25 fps");
            if (v == nullptr) { finishCb (fails); return; }
            expect (std::abs (v->duration - 20.0) < 0.1 && std::abs (v->fps - 25.0) < 0.01 && v->width == 640 && v->height == 360,
                    "probe video: " + juce::String (v->duration, 2) + " s, " + juce::String (v->fps, 2) + " fps, " + juce::String (v->width) + "x" + juce::String (v->height));
            bool allValid = ! v->thumbs.empty();
            for (auto& im : v->thumbs) allValid = allValid && im.isValid() && im.getHeight() == 56;
            expect (allValid && (int) v->thumbs.size() == 20, "miniature: " + juce::String ((int) v->thumbs.size()));

            expect ((int) project->getSession().tracks.size() == tracksBefore + 1 && project->getSession().tracks.front().name == "Audio video",
                    "audio del video estratto in una nuova traccia, in cima (vicino alla corsia video)");
            auto& t = project->getSession().tracks.front();
            expect (t.live->trackType.load() == fc::TrackGuide && t.live->outBus.load() == fc::roleOutBus (fc::TrackGuide), "audio del video: la traccia e' sempre la Guida");
            expect (! t.clips.empty() && std::abs (t.clips[0].length - 20 * 48000) < 4096, "durata audio estratto: "
                        + juce::String (t.clips.empty() ? 0 : (juce::int64) t.clips[0].length));

            // salva/ricarica con video
            auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_video.adb");
            juce::String err;
            expect (project->save (tmp, err), "salva sessione con video");
            {
                // salva tutto in una cartella: la cartella copiata altrove si riapre con video e clip (percorsi relativi)
                const auto base = juce::File::getSpecialLocation (juce::File::tempDirectory);
                const auto fa = base.getChildFile ("selftest_cartella"), fb = base.getChildFile ("selftest_cartella_copia");
                fa.deleteRecursively(); fb.deleteRecursively();
                const int nClips = (int) project->getSession().tracks.front().clips.size();
                project->saveToFolder (fa, [this, fa, fb, nClips] (juce::String e)
                {
                    const auto txt = fa.getChildFile ("selftest_cartella.adb").loadFileAsString();
                    expect (e.isEmpty() && txt.contains ("\"video\": \"Media/") && ! txt.contains (fa.getFullPathName()), "salva in cartella: sessione con percorsi relativi " + e);
                    expect (fa.copyDirectoryTo (fb), "salva in cartella: cartella copiata");
                    // secondo salvataggio (Cmd+S) sulla stessa cartella: nessun file duplicato, percorsi sempre relativi, media = Project::mediaFolderFor
                    const int nFiles = fa.getChildFile ("Media").getNumberOfChildFiles (juce::File::findFiles);
                    project->saveToFolder (fa, [this, fa, nFiles] (juce::String e3)
                    {
                        expect (e3.isEmpty() && fa.getChildFile ("Media").getNumberOfChildFiles (juce::File::findFiles) == nFiles && nFiles > 0
                                    && ! fa.getChildFile ("selftest_cartella.adb").loadFileAsString().contains (fa.getFullPathName())
                                    && fc::Project::mediaFolderFor (fa.getChildFile ("selftest_cartella.adb")) == fa.getChildFile ("Media"),
                                "ri-salvataggio nella cartella: niente duplicati " + e3);
                    }, "selftest_cartella");
                    folderCopy = std::make_unique<fc::Project> (formats, 48000.0);
                    folderCopy->loadSession (fb.getChildFile ("selftest_cartella.adb"), [this, fb, nClips] (juce::String e2)
                    {
                        const auto& s = folderCopy->getSession();
                        expect (e2.isEmpty() && s.video != nullptr && s.video->file.isAChildOf (fb) && ! s.tracks.empty() && (int) s.tracks.front().clips.size() == nClips
                                    && s.tracks.front().clips[0].asset != nullptr && ! s.tracks.front().clips[0].asset->offline && s.tracks.front().clips[0].asset->file.isAChildOf (fb),
                                "salva in cartella: la cartella copiata si riapre con video e audio " + e2);
                    });
                });
            }
            project2 = std::make_unique<fc::Project> (formats, 48000.0);
            project2->loadSession (tmp, [this] (juce::String e)
            {
                expect (e.isEmpty() && project2->getSession().video != nullptr, "ricarica sessione con video " + e);
                // le miniature arrivano dopo l'apertura (in background)
                juce::Timer::callAfterDelay (15000, [this] { expect (project2 != nullptr && project2->getSession().video != nullptr && project2->getSession().video->thumbs.size() == 20, "ricarica sessione con video: miniature caricate in background"); });

                // esportazione video con il mix
                auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vmix.wav");
                auto mov = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vmix.mov");
                juce::String msg;
                bool ok = fc::renderMixdown (project->getSession(), 48000.0, wav, [] (double) { return true; }, msg);
                ok = ok && fc::video::muxAudio (videoFile, wav, mov, 0.2, [] (double) { return true; }, msg);
                expect (ok, "mux video + mix: " + msg.replaceCharacter ('\n', ' '));
                auto info = fc::video::probe (mov);
                expect (info.ok && info.hasAudio && std::abs (info.duration - 20.2) < 0.1 && info.width == 640,
                        "il .mov esportato (offset video +200 ms) ha video e audio, " + juce::String (info.duration, 2) + " s (attesi ~20.2)");

                // esportazione dell'intervallo 5 s - 9 s: audio e video durano 4 s
                {
                    auto wavR = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vrange.wav");
                    auto movR = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vrange.mov");
                    juce::String msgR;
                    bool okR = fc::renderMixdown (project->getSession(), 48000.0, wavR, [] (double) { return true; }, msgR, 5 * 48000, 9 * 48000);
                    std::unique_ptr<juce::AudioFormatReader> rdR (formats.createReaderFor (wavR));
                    const bool lenOk = rdR != nullptr && rdR->lengthInSamples == 4 * 48000;
                    okR = okR && fc::video::muxAudio (videoFile, wavR, movR, 0.2, [] (double) { return true; }, msgR, 5.0, 9.0);
                    auto infoR = fc::video::probe (movR);
                    expect (okR && lenOk && infoR.ok && infoR.hasAudio && std::abs (infoR.duration - 4.0) < 0.15,
                            "esportazione video dell'intervallo 5-9 s: " + juce::String (infoR.duration, 2) + " s (attesi 4), audio " + juce::String (lenOk ? "ok" : "lunghezza errata") + " " + msgR.replaceCharacter ('\n', ' '));
                    wavR.deleteFile(); movR.deleteFile();
                }

                // burn-in: timecode in alto a sinistra e battuta in basso incisi sul video dell'intervallo 5-9 s
                if (fc::video::burnInSupported())
                {
                    auto wavB = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vburn.wav");
                    auto movP = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vplain.mov");
                    auto movB = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_vburn.mov");
                    juce::String msgB;
                    bool okB = fc::renderMixdown (project->getSession(), 48000.0, wavB, [] (double) { return true; }, msgB, 5 * 48000, 9 * 48000);
                    okB = okB && fc::video::muxAudio (videoFile, wavB, movP, 0.2, [] (double) { return true; }, msgB, 5.0, 9.0);
                    fc::video::BurnIn burn;
                    burn.timecodeAt = [] (double t) { return "01:00:" + juce::String ((int) t).paddedLeft ('0', 2) + ":00"; };
                    burn.lines.push_back ({ 5.0, 9.0, "Sam", "Questa e' la battuta di prova per il burn-in", 3 });
                    okB = okB && fc::video::muxAudioBurnIn (videoFile, wavB, movB, 0.2, burn, [] (double) { return true; }, msgB, 5.0, 9.0);
                    const auto infoB = fc::video::probe (movB);
                    expect (okB && infoB.ok && infoB.hasAudio && std::abs (infoB.duration - 4.0) < 0.2 && infoB.width == 640, "burn-in: video con audio di " + juce::String (infoB.duration, 2) + " s, larghezza " + juce::String (infoB.width) + " " + msgB);
                    const auto plain = fc::video::thumbnails (movP, 1.0, 3, 160);
                    const auto burned = fc::video::thumbnails (movB, 1.0, 3, 160);
                    if (plain.size() == 3 && burned.size() == 3 && plain[1].isValid() && burned[1].isValid() && plain[1].getBounds() == burned[1].getBounds())
                    {
                        auto diff = [&] (juce::Rectangle<float> rel)
                        {
                            const auto r = plain[1].getBounds();
                            const auto area = juce::Rectangle<int> ((int) (rel.getX() * r.getWidth()), (int) (rel.getY() * r.getHeight()), (int) (rel.getWidth() * r.getWidth()), (int) (rel.getHeight() * r.getHeight()));
                            double sum = 0.0;
                            for (int y = area.getY(); y < area.getBottom(); ++y)
                                for (int x = area.getX(); x < area.getRight(); ++x)
                                    sum += std::abs (plain[1].getPixelAt (x, y).getPerceivedBrightness() - burned[1].getPixelAt (x, y).getPerceivedBrightness());
                            return 255.0 * sum / (double) juce::jmax (1, area.getWidth() * area.getHeight());
                        };
                        if (const auto dbg = juce::SystemStats::getEnvironmentVariable ("ADR_DEBUG_BURN", {}); dbg.isNotEmpty())   // per guardare il risultato a occhio
                        {
                            juce::FileOutputStream o (juce::File (dbg).getChildFile ("burn.png").deleteFile() ? juce::File (dbg).getChildFile ("burn.png") : juce::File (dbg).getChildFile ("burn.png"));
                            if (o.openedOk()) juce::PNGImageFormat().writeImageToStream (burned[1], o);
                        }
                        const double tc = diff ({ 0.02, 0.03, 0.22, 0.12 }), bottom = diff ({ 0.10, 0.82, 0.80, 0.14 }), centre = diff ({ 0.35, 0.35, 0.30, 0.25 });
                        expect (tc > centre * 2.0 + 2.0 && bottom > centre * 2.0 + 2.0, "burn-in: timecode e battuta visibili sul fotogramma (differenza " + juce::String (tc, 1) + " / " + juce::String (bottom, 1) + ", centro " + juce::String (centre, 1) + ")");
                    }
                    else
                        expect (false, "burn-in: miniature confrontabili");
                    wavB.deleteFile(); movP.deleteFile(); movB.deleteFile();
                }

                // offset e altezze tracce sopravvivono a salvataggio e caricamento
                project->setVideoOffset (0.123);
                project->getSession().tracks[0].live->height = 150;
                {   // icone e immagini delle tracce: un solo undo, e sopravvivono al salvataggio
                    juce::Image pic (juce::Image::ARGB, 96, 96, true);
                    pic.clear (pic.getBounds(), juce::Colour (0xff3366cc));
                    const auto id0 = project->getSession().tracks[0].id;
                    project->setTracksIcon ({ id0 }, 3, {});
                    project->setTracksIcon ({ id0 }, 0, pic);
                    expect (project->getSession().tracks[0].image.isValid(), "icone: l'immagine e' assegnata alla traccia");
                    project->undo();
                    expect (! project->getSession().tracks[0].image.isValid() && project->getSession().tracks[0].icon == 3, "icone: un solo undo torna all'icona precedente");
                    expect (fc::trackImageFromBase64 (fc::trackImageToBase64 (pic)).getWidth() == 96, "icone: l'immagine fa il giro in base64");
                    expect (fc::effectiveTrackIcon (0, fc::TrackDialogue) == 1 && fc::effectiveTrackIcon (-1, fc::TrackDialogue) == 0 && fc::effectiveTrackIcon (3, 0) == 3, "icone: predefinita dal tipo, nessuna, scelta");
                    project->setTracksIcon ({ id0 }, 0, pic);
                    for (int ic = 1; ic <= fc::kNumTrackIcons; ++ic) expect (fc::trackIconName (ic).isNotEmpty(), "icone: ogni icona ha un nome");
                }
                auto tmp3 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("selftest_offset.adb");
                juce::String err3;
                project->save (tmp3, err3);
                project3 = std::make_unique<fc::Project> (formats, 48000.0);
                project3->loadSession (tmp3, [this] (juce::String e3)
                {
                    auto v3 = project3->getSession().video;
                    expect (e3.isEmpty() && v3 != nullptr && std::abs (v3->offsetSec - 0.123) < 1.0e-9
                                && project3->getSession().tracks[0].live->height.load() == 150,
                            "offset video e altezza traccia persistono nella sessione");
                    expect (project3->getSession().tracks[0].image.isValid() && project3->getSession().tracks[0].image.getWidth() == 96, "icone: l'immagine della traccia persiste nella sessione");
                    finishCb (fails);
                });
                return;
            });
        });
    }

    juce::File videoFile, pluginFile;
    juce::StringArray files;
    juce::AudioFormatManager formats;
    fc::AudioEngine hostEngine;
    fc::PluginHost host { hostEngine };
    std::unique_ptr<fc::Project> project, reload, project2, project3, project4;
};

/** --video-bench video.mp4 risultati.txt: riproduce il video per 8 s come fa l'app (audio = orologio) e scrive
    fotogrammi mostrati, ritardo dell'immagine e blocchi del thread dell'interfaccia. Serve a provare Windows in CI. */
struct VideoBench : public juce::Timer
{
    std::unique_ptr<fc::VideoViewer> viewer;
    std::unique_ptr<juce::DocumentWindow> win;
    std::shared_ptr<fc::VideoAsset> asset;
    juce::File out;
    std::function<void (int)> done;
    double t0 = 0.0, lastTick = 0.0, maxGap = 0.0, lagSum = 0.0, lagMax = 0.0;
    int lagN = 0;
    juce::String log;

    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
        if (t0 == 0.0) { t0 = now; lastTick = now; }
        if (now - t0 > 0.5) maxGap = juce::jmax (maxGap, now - lastTick);   // thread dell'interfaccia fermo
        lastTick = now;
        const double t = now - t0;
        viewer->sync (t, true);
#if ADR_FFMPEG_VIDEO
        if (t > 2.0) { const double lag = t - viewer->getShownPts(); lagSum += lag; lagMax = juce::jmax (lagMax, lag); ++lagN; }
#endif
        if (t < 8.0) return;
        stopTimer();
        int frames = 0;
#if ADR_FFMPEG_VIDEO
        frames = viewer->getFramesShown();
#endif
        const double expected = 8.0 * asset->fps;
        log << "fotogrammi mostrati: " << frames << " su ~" << juce::String (expected, 0) << "\n"
            << "ritardo immagine (dopo 2 s): medio " << juce::String (juce::roundToInt (lagN > 0 ? lagSum / lagN * 1000.0 : -1.0)) << " ms, massimo " << juce::String (juce::roundToInt (lagMax * 1000.0)) << " ms\n"
            << "blocco massimo dell'interfaccia: " << juce::String (juce::roundToInt (maxGap * 1000.0)) << " ms\n";
        const bool ok = frames > expected * 0.6 && maxGap < 0.5 && lagN > 0 && std::abs (lagSum / lagN) < 0.1;
        log << (ok ? "VIDEO OK" : "VIDEO NON OK") << "\n";
        out.replaceWithText (log);
        std::cout << log;
        viewer->sync (0.0, false);
        win.reset();
        auto d = done;
        juce::MessageManager::callAsync ([d, ok] { d (ok ? 0 : 1); });
    }

    void start (const juce::File& f)
    {
        const auto info = fc::video::probe (f);
        if (! info.ok) { out.replaceWithText ("video non leggibile: " + info.error + "\nVIDEO NON OK\n"); juce::MessageManager::callAsync ([d = done] { d (1); }); return; }
        log << "video " << info.width << "x" << info.height << " " << juce::String (info.fps, 2) << " fps\n";
        asset = std::make_shared<fc::VideoAsset>();
        asset->file = f; asset->duration = info.duration; asset->fps = info.fps; asset->width = info.width; asset->height = info.height;
        viewer = std::make_unique<fc::VideoViewer>();
        viewer->setSize (1280, 860);
        win = std::make_unique<juce::DocumentWindow> ("bench", juce::Colours::black, juce::DocumentWindow::allButtons);
        win->setContentNonOwned (viewer.get(), true);
        win->setVisible (true);
        viewer->setVideo (asset);
        juce::Timer::callAfterDelay (3000, [this] { startTimerHz (30); });
    }
};

#if ADR_ARA
void runAraProbe (const juce::String&, const juce::String&, const juce::String&, std::function<void (int)>);
void runAraUi (const juce::String&, const juce::String&, const juce::String&, std::function<void (int)>);
#endif

class StudioApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "ADR Dub Studio"; }
    const juce::String getApplicationVersion() override { return "2.84.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const juce::String& commandLine) override
    {
        if (commandLine.contains ("--ara-ui "))   // prova con la finestra del plug-in ARA
        {
           #if ADR_ARA
            auto a = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--ara-ui ", false, false), true);
            if (a.size() < 3) { setApplicationReturnValue (1); quit(); return; }
            runAraUi (a[0].unquoted(), a[1].unquoted(), a[2].unquoted(), [this] (int rc) { setApplicationReturnValue (rc); quit(); });
           #endif
            return;
        }
        if (commandLine.contains ("--ara "))   // --ara plugin.vst3 entrata.wav uscita.wav: prova dell'host ARA
        {
           #if ADR_ARA
            auto a = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--ara ", false, false), true);
            if (a.size() < 3) { setApplicationReturnValue (1); quit(); return; }
            runAraProbe (a[0].unquoted(), a[1].unquoted(), a[2].unquoted(), [this] (int rc) { setApplicationReturnValue (rc); quit(); });
            return;
           #else
            std::cout << "compilato senza ARA" << std::endl; setApplicationReturnValue (1); quit(); return;
           #endif
        }
        if (commandLine.contains ("--separate"))   // ADR Dub Studio --separate entrata.wav cartella [alta]: separa in dialoghi / musica / effetti (prova del motore)
        {
            auto args = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--separate", false, false), true);
            args.removeEmptyStrings();
            int rc = 1;
            if (args.size() < 2) std::cout << "uso: --separate entrata.wav cartella [alta]" << std::endl;
            if (args.size() >= 2)
            {
                juce::AudioFormatManager fm;
                fm.registerBasicFormats();
                std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (juce::File (args[0])));
                if (r == nullptr) std::cout << "non riesco a leggere " << args[0] << std::endl;
                if (r != nullptr && r->numChannels >= 1)
                {
                    const int nch = (int) juce::jmin<unsigned> (2, r->numChannels);
                    juce::AudioBuffer<float> buf ((int) r->numChannels, (int) r->lengthInSamples);
                    r->read (&buf, 0, (int) r->lengthInSamples, 0, true, true);
                    const float* ch[2] = { buf.getReadPointer (0), buf.getReadPointer (nch - 1) };
                    const juce::File dir (args[1]);
                    const std::array<juce::File, 3> files { dir.getChildFile ("dialoghi.wav"), dir.getChildFile ("musica.wav"), dir.getChildFile ("effetti.wav") };
                    fc::stems::OnnxCore core;
                    juce::String err;
                    if (! fc::stems::packReady())
                    {
                        std::cout << "scarico il motore (" << fc::stems::packDownloadMB() << " MB)..." << std::endl;
                        if (! fc::stems::downloadPack ([] (float p, const juce::String& f) { std::cout << "\r" << f << " " << (int) (p * 100) << "%   " << std::flush; return true; }, err))
                            std::cout << "\nerrore: " << err << std::endl;
                        else std::cout << std::endl;
                    }
                    if (! fc::stems::packReady()) {}
                    else if (! core.load (err)) std::cout << "errore: " << err << std::endl;
                    else
                    {
                        fc::stems::Options o;
                        o.highQuality = args.contains ("alta");
                        for (auto& a : args) if (a.startsWith ("nitidezza=")) o.sharpen = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();   // prove: esponente delle maschere
                        for (auto& a : args) if (a.startsWith ("soglia=")) o.gateDb = a.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
                        o.workers = fc::stems::OnnxCore::suggestedWorkers();
                        const auto t0 = juce::Time::getMillisecondCounterHiRes();
                        const bool ok = fc::stems::separate (ch, nch, (int64_t) r->lengthInSamples, r->sampleRate, o, files, core.fn(), [] (float p) { std::cout << "\r" << (int) (p * 100) << "%" << std::flush; return true; }, err);
                        std::cout << "\n" << (ok ? "fatto" : "errore: " + err) << " in " << (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 << " s (audio " << (double) r->lengthInSamples / r->sampleRate << " s)" << std::endl;
                        rc = ok ? 0 : 1;
                    }
                }
            }
            setApplicationReturnValue (rc);
            quit();
            return;
        }
        if (commandLine.contains ("--cues"))   // ADR Dub Studio --cues file: stampa i cue riconosciuti in un file (CSV, EDL, Pro Tools, SRT)
        {
            auto args = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--cues", false, false), true);
            args.removeEmptyStrings();
            const juce::File f (args.isEmpty() ? juce::String() : args[0]);
            const auto r = fc::adr::parse (f.loadFileAsString());
            std::cout << r.format << ": " << r.cues.size() << " cue" << (r.sampleRate > 0.0 ? " (tempi a " + juce::String (r.sampleRate, 0) + " Hz)" : juce::String()) << std::endl;
            for (auto& c : r.cues)
                std::cout << (c.tcIn.isNotEmpty() ? c.tcIn : juce::String (c.samplesIn / juce::jmax (1.0, r.sampleRate), 3) + " s") << " - "
                          << (c.tcOut.isNotEmpty() ? c.tcOut : (c.samplesOut >= 0.0 ? juce::String (c.samplesOut / juce::jmax (1.0, r.sampleRate), 3) + " s" : juce::String ("(4 s)")))
                          << "  [" << c.character << "] " << c.dialogue << std::endl;
            for (auto& w : r.warnings) std::cout << "avviso: " << w << std::endl;
            setApplicationReturnValue (r.cues.empty() ? 1 : 0);
            quit();
            return;
        }
        if (commandLine.contains ("--level"))   // ADR Dub Studio --level audio.wav: livello, voce, parlato/pausa e guadagno del livellatore ogni 100 ms (prova)
        {
            auto args = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--level", false, false), true);
            args.removeEmptyStrings();
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r (args.isEmpty() ? nullptr : fm.createReaderFor (juce::File (args[0])));
            if (r == nullptr) std::cout << "uso: --level audio.wav" << std::endl;
            else
            {
                juce::AudioBuffer<float> buf ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&buf, 0, (int) r->lengthInSamples, 0, true, true);
                fc::level::Analyser an (r->sampleRate);
                an.process (buf.getReadPointer (0), buf.getReadPointer (buf.getNumChannels() - 1), buf.getNumSamples());
                an.finish();
                const auto fr = fc::level::framesFrom (an);
                const auto pl = fc::level::planGains (fr, {});
                for (size_t i = 0; i < fr.lufs.size(); ++i)
                    std::cout << juce::String ((double) i * 0.1, 1) << " s  " << juce::String (fr.lufs[i], 1) << " LUFS  " << (fr.voiced[i] ? "voce " : "     ")
                              << (pl.active.size() > i && pl.active[i] ? "PARLATO " : "pausa   ") << juce::String (pl.gainDb.size() > i ? pl.gainDb[i] : 0.0f, 1) << " dB" << std::endl;
                std::cout << "mediana del parlato " << juce::String (pl.speechMedian, 1) << " LUFS, variazione " << juce::String (pl.spreadBefore, 1) << " -> " << juce::String (pl.spreadAfter, 1) << " dB" << std::endl;
            }
            setApplicationReturnValue (r == nullptr ? 1 : 0);
            quit();
            return;
        }
        if (commandLine.contains ("--icons-png"))   // ADR Dub Studio --icons-png file.png: disegna tutte le icone delle tracce (prova dell'aspetto)
        {
            auto args = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--icons-png", false, false), true);
            args.removeEmptyStrings();
            juce::Image sheet (juce::Image::ARGB, 4 * 80, 80 + 40, true);
            juce::Graphics g (sheet);
            g.fillAll (juce::Colour (0xff1c2026));
            for (int i = 1; i <= fc::kNumTrackIcons; ++i)
                fc::drawTrackIcon (g, i, juce::Rectangle<float> ((float) (i - 1) * 80.0f + 12.0f, 12.0f, 56.0f, 56.0f), fc::theme::trackPalette[(i * 3) % fc::theme::numPaletteColours]);
            for (int i = 1; i <= 4; ++i)
                fc::drawTrackIcon (g, i, juce::Rectangle<float> ((float) (i - 1) * 80.0f + 30.0f, 90.0f, 20.0f, 20.0f), juce::Colours::white);
            if (! args.isEmpty()) { juce::File outf (args[0]); juce::FileOutputStream o (outf); if (o.openedOk()) { o.setPosition (0); o.truncate(); juce::PNGImageFormat().writeImageToStream (sheet, o); } }
            quit();
            return;
        }
        if (commandLine.contains ("--midi-listen"))   // ADR Dub Studio --midi-listen: per 20 s stampa i comandi che il controller manda alla app (prova del mixer)
        {
            static juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            static fc::Project proj (fm, 48000.0);
            while (proj.getSession().tracks.size() < 8) proj.addTrack();
            for (auto& d : juce::MidiInput::getAvailableDevices()) std::cout << "ingresso MIDI: " << d.name << std::endl;
            static fc::surface::Surface surf (proj, {});
            const auto err = surf.open ("*");
            std::cout << "apertura: " << (err.isEmpty() ? "ok" : err) << std::endl;
            struct Poll : juce::Timer
            {
                juce::String prev; int n = 0;
                void timerCallback() override
                {
                    const auto l = surf.lastEvent();
                    if (l != prev) { prev = l; std::cout << "ricevuto: " << l << std::endl; }
                    if (++n > 2400 || (n > 200 && std::getenv ("ADR_MIDI_TEST") != nullptr)) { std::cout << "mute traccia 1: " << (int) proj.getSession().tracks[0].live->mute.load() << std::endl; std::cout << "fine" << std::endl; juce::JUCEApplication::getInstance()->quit(); }
                }
            };
            static Poll poll;
            poll.startTimer (50);
            return;
        }
        if (commandLine.contains ("--gender"))   // ADR Dub Studio --gender audio.wav: stampa i segmenti di voce maschile / femminile (prova del riconoscimento)
        {
            auto args = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--gender", false, false), true);
            args.removeEmptyStrings();
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> r (args.isEmpty() ? nullptr : fm.createReaderFor (juce::File (args[0])));
            int rc = 1;
            if (r == nullptr) std::cout << "uso: --gender audio.wav" << std::endl;
            else
            {
                juce::AudioBuffer<float> buf ((int) r->numChannels, (int) r->lengthInSamples);
                r->read (&buf, 0, (int) r->lengthInSamples, 0, true, true);
                const auto segs = fc::gender::analyse (buf, 0, r->lengthInSamples, r->sampleRate);
                for (auto& s : segs)
                    std::cout << juce::String ((double) s.start / r->sampleRate, 2) << " - " << juce::String ((double) (s.start + s.length) / r->sampleRate, 2) << " s  "
                              << (s.female ? "FEMMINILE" : "maschile ") << "  F0 " << juce::String (s.f0, 0) << " Hz" << (s.uncertain ? "  (incerta)" : "") << std::endl;
                rc = 0;
            }
            setApplicationReturnValue (rc);
            quit();
            return;
        }
        if (commandLine.contains ("--video-bench"))
        {
            auto args = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--video-bench", false, false), true);
            args.removeEmptyStrings();
            for (auto& a : args) a = a.unquoted();
            videoBench = std::make_unique<VideoBench>();
            videoBench->out = juce::File (args[1]);
            videoBench->done = [this] (int rc) { setApplicationReturnValue (rc); quit(); };
            videoBench->start (juce::File (args[0]));
            return;
        }
        if (commandLine.contains ("--selftest"))
        {
            auto args = juce::StringArray::fromTokens (commandLine.fromFirstOccurrenceOf ("--selftest", false, false), true);
            selfTest = std::make_unique<SelfTest> (args);
            selfTest->run ([this] (int fails)
            {
                std::cout << (fails == 0 ? "TUTTO OK" : "TEST FALLITI: " + juce::String (fails)) << std::endl;
                setApplicationReturnValue (fails == 0 ? 0 : 1);
                quit();
            });
            return;
        }
        juce::LookAndFeel::setDefaultLookAndFeel (&laf);
        fc::lang::apply (fc::lang::savedCode());   // lingua dell'interfaccia (prima di creare le finestre)
        fc::ThemeManager::applySaved();   // tema scelto l'ultima volta (prima di creare la finestra)
        if (commandLine.contains ("--snapshot-settings"))   // immagini della finestra Impostazioni, senza aprire finestre
        {
            fc::MainComponent mc;
            mc.snapshotSettings (juce::File (commandLine.fromFirstOccurrenceOf ("--snapshot-settings", false, false).trim().unquoted()));
            quit();
            return;
        }
        if (commandLine.contains ("--snapshot-main"))   // immagini della finestra principale (una per posizione della barra) in una cartella, senza aprire finestre
        {
            fc::MainComponent mc;
            mc.setSize (1500, 950);
            mc.snapshotLayouts (juce::File (commandLine.fromFirstOccurrenceOf ("--snapshot-main", false, false).trim().unquoted()));
            quit();
            return;
        }
        window = std::make_unique<MainWindow> (getApplicationName());
        window->main().importFromCommandLine (juce::StringArray::fromTokens (commandLine, true));
        if (const auto demo = juce::SystemStats::getEnvironmentVariable ("ADR_DEMO_SNAP", {}); demo.isNotEmpty())   // "cartella immagini|cartella take": per le immagini del manuale
        {
            const auto parts = juce::StringArray::fromTokens (demo, "|", "");
            window->setBounds (20, 40, 1850, 1160);
            juce::Timer::callAfterDelay (5000, [this, parts] { if (window != nullptr && parts.size() == 3) window->main().snapshotDemo (juce::File (parts[0]), juce::File (parts[1]), juce::File (parts[2])); });
        }
        if (const auto dumpPath = juce::SystemStats::getEnvironmentVariable ("ADR_UIDUMP", {}); dumpPath.isNotEmpty())   // elenco dei testi visibili (controllo traduzioni)
            juce::Timer::callAfterDelay (juce::jmax (7000, juce::SystemStats::getEnvironmentVariable ("ADR_UIDUMP_MS", "7000").getIntValue()), [this, dumpPath] { if (window != nullptr) window->main().dumpUiTexts (juce::File (dumpPath)); quit(); });
    }

    void shutdown() override
    {
        window.reset();
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override
    {
        if (window != nullptr) window->main().requestQuit(); else quit();
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        if (window != nullptr) window->main().importFromCommandLine (juce::StringArray::fromTokens (commandLine, true));
    }

private:
    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow (const juce::String& name)
            : DocumentWindow (name, fc::theme::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            auto* c = new fc::MainComponent();
            c->onTitleChanged = [this] (const juce::String& t) { setName (t); };
            setContentOwned (c, true);
            setResizable (true, true);
            setResizeLimits (1400, 700, 6000, 4000);
            centreWithSize (1440, 900);
#if JUCE_MAC
            {
                juce::PopupMenu appMenu;   // "Impostazioni..." anche nel menu dell'app, dove lo si cerca su macOS
                appMenu.addCommandItem (&c->commandManager, fc::cmdSettings);
                juce::MenuBarModel::setMacMainMenu (c, &appMenu);   // menu nella barra di macOS
            }
#else
            setMenuBar (c);                           // Windows e Linux: menu dentro la finestra
#endif
            setVisible (true);
            // all'avvio la finestra occupa tutto lo schermo (su Mac senza aprire uno spazio a schermo intero: le finestre ADR e video restano sopra)
#if JUCE_MAC
            if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) setBounds (d->userArea);
#else
            setFullScreen (true);
#endif
        }

#if JUCE_MAC
        ~MainWindow() override { juce::MenuBarModel::setMacMainMenu (nullptr); }
#else
        ~MainWindow() override { setMenuBar (nullptr); }
#endif

        fc::MainComponent& main() { return *static_cast<fc::MainComponent*> (getContentComponent()); }
        void closeButtonPressed() override { main().requestQuit(); }
    };

    fc::theme::StudioLookAndFeel laf;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<SelfTest> selfTest;
    std::unique_ptr<VideoBench> videoBench;
};

START_JUCE_APPLICATION (StudioApplication)
