#include "ResourceMonitor.h"
#include "Theme.h"
#include "Settings.h"

#if JUCE_MAC
 #include <mach/mach.h>
 #include <mach/mach_host.h>
 #include <libproc.h>
 #include <sys/resource.h>
 #include <unistd.h>
#elif JUCE_WINDOWS
 #include <windows.h>
 #include <psapi.h>
#endif

namespace fc
{
using namespace theme;

ResourceReader::Values ResourceReader::read()
{
    Values v;
    const double wall = juce::Time::getMillisecondCounterHiRes() * 0.001;
    uint64_t busy = 0, total = 0;
    double appCpuSec = 0.0, ioBytes = 0.0;
    v.ramTotalGB = juce::SystemStats::getMemorySizeInMegabytes() / 1024.0;

#if JUCE_MAC
    {
        host_cpu_load_info_data_t info {};
        mach_msg_type_number_t n = HOST_CPU_LOAD_INFO_COUNT;
        if (host_statistics (mach_host_self(), HOST_CPU_LOAD_INFO, (host_info_t) &info, &n) == KERN_SUCCESS)
        {
            busy = (uint64_t) info.cpu_ticks[CPU_STATE_USER] + info.cpu_ticks[CPU_STATE_SYSTEM] + info.cpu_ticks[CPU_STATE_NICE];
            total = busy + info.cpu_ticks[CPU_STATE_IDLE];
        }
    }
    {
        // memoria usata come in Monitoraggio Attivita': memoria delle app + wired + compressa
        vm_statistics64_data_t vm {};
        mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
        if (host_statistics64 (mach_host_self(), HOST_VM_INFO64, (host_info64_t) &vm, &n) == KERN_SUCCESS)
        {
            const double page = (double) vm_kernel_page_size;
            const double appPages = (double) vm.internal_page_count - (double) vm.purgeable_count;
            v.ramUsedGB = (appPages + (double) vm.wire_count + (double) vm.compressor_page_count) * page / (1024.0 * 1024.0 * 1024.0);
        }
        task_vm_info_data_t ti {};
        mach_msg_type_number_t tn = TASK_VM_INFO_COUNT;
        if (task_info (mach_task_self(), TASK_VM_INFO, (task_info_t) &ti, &tn) == KERN_SUCCESS)
            v.appRamGB = (double) ti.phys_footprint / (1024.0 * 1024.0 * 1024.0);
    }
    {
        rusage ru {};
        getrusage (RUSAGE_SELF, &ru);
        appCpuSec = (double) ru.ru_utime.tv_sec + ru.ru_utime.tv_usec * 1.0e-6 + (double) ru.ru_stime.tv_sec + ru.ru_stime.tv_usec * 1.0e-6;
        rusage_info_v2 ri {};
        if (proc_pid_rusage (getpid(), RUSAGE_INFO_V2, (rusage_info_t*) &ri) == 0)
            ioBytes = (double) ri.ri_diskio_bytesread + (double) ri.ri_diskio_byteswritten;
    }
#elif JUCE_WINDOWS
    {
        FILETIME idle, kernel, user;
        auto u64 = [] (const FILETIME& f) { return ((uint64_t) f.dwHighDateTime << 32) | f.dwLowDateTime; };
        if (GetSystemTimes (&idle, &kernel, &user))
        {
            total = u64 (kernel) + u64 (user);   // il tempo kernel comprende quello inattivo
            busy = total - u64 (idle);
        }
        MEMORYSTATUSEX ms { sizeof (MEMORYSTATUSEX) };
        if (GlobalMemoryStatusEx (&ms))
            v.ramUsedGB = (double) (ms.ullTotalPhys - ms.ullAvailPhys) / (1024.0 * 1024.0 * 1024.0);
        PROCESS_MEMORY_COUNTERS pmc {};
        if (K32GetProcessMemoryInfo (GetCurrentProcess(), &pmc, sizeof (pmc)))
            v.appRamGB = (double) pmc.WorkingSetSize / (1024.0 * 1024.0 * 1024.0);
        FILETIME c, e, k, us;
        if (GetProcessTimes (GetCurrentProcess(), &c, &e, &k, &us))
            appCpuSec = (double) (u64 (k) + u64 (us)) * 1.0e-7;
        IO_COUNTERS io {};
        if (GetProcessIoCounters (GetCurrentProcess(), &io))
            ioBytes = (double) io.ReadTransferCount + (double) io.WriteTransferCount;
    }
#endif

    if (lastTotal > 0 && total > lastTotal && lastAppCpuSec >= 0.0 && wall > lastWall)
    {
        const double dt = wall - lastWall;
        v.cpu = (float) juce::jlimit (0.0, 100.0, 100.0 * (double) (busy - lastBusy) / (double) (total - lastTotal));
        const int cores = juce::jmax (1, juce::SystemStats::getNumCpus());
        v.appCpu = (float) juce::jlimit (0.0, 100.0, 100.0 * (appCpuSec - lastAppCpuSec) / (dt * cores));
        v.diskMBs = juce::jmax (0.0, (ioBytes - lastIoBytes) / dt / (1024.0 * 1024.0));
        v.valid = true;
    }
    lastBusy = busy; lastTotal = total; lastAppCpuSec = appCpuSec; lastWall = wall; lastIoBytes = ioBytes;
    v.ramUsedGB = juce::jlimit (0.0, juce::jmax (0.0, v.ramTotalGB), v.ramUsedGB);
    return v;
}

//==============================================================================
ResourceMonitor::ResourceMonitor (std::function<juce::File()> sessionFolder) : folder (std::move (sessionFolder))
{
    setMode (settings().getIntValue ("resmon.mode", Cpu));
    reader.read();   // primo campione: le percentuali arrivano dalla lettura successiva
    startTimer (500);
}

namespace
{
const char* const modeNames[3] = { "CPU", "RAM", "DISCO" };
const char* const modeTips[3] = { "Carico del processore di tutto il computer (in piccolo: la parte di ADR Dub Studio)",
                                  "Memoria usata dal computer (in piccolo: quella di ADR Dub Studio)",
                                  "Velocita' di lettura e scrittura su disco di ADR Dub Studio (in piccolo: spazio libero sul disco della sessione)" };
}

void ResourceMonitor::mouseDown (const juce::MouseEvent& e)
{
    for (int k = 0; k < 3; ++k)
        if (btn[(size_t) k].contains (e.getPosition())) setMode (k);
}

void ResourceMonitor::mouseMove (const juce::MouseEvent& e)
{
    juce::String tip;
    for (int k = 0; k < 3; ++k)
        if (btn[(size_t) k].contains (e.getPosition())) tip = juce::translate (modeTips[k]);
    if (tip.isEmpty()) tip = juce::translate (modeTips[mode]);
    if (tip != getTooltip()) setTooltip (tip);
}

void ResourceMonitor::setMode (int m)
{
    mode = juce::jlimit (0, 2, m);
    settings().setValue ("resmon.mode", mode);
    repaint();
}

void ResourceMonitor::timerCallback()
{
    now = reader.read();
    if (! now.valid) return;
    const float vals[3] = { now.cpu, now.ramTotalGB > 0.0 ? (float) (100.0 * now.ramUsedGB / now.ramTotalGB) : 0.0f, (float) now.diskMBs };
    for (int k = 0; k < 3; ++k) hist[k][(size_t) histPos] = vals[k];
    histPos = (histPos + 1) % (int) hist[0].size();
    histCount = juce::jmin (histCount + 1, (int) hist[0].size());
    if (histCount % 10 == 1)   // lo spazio libero cambia piano: ogni 5 s
    {
        auto f = folder ? folder() : juce::File();
        if (! f.exists()) f = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        freeGB = (double) f.getBytesFreeOnVolume() / (1024.0 * 1024.0 * 1024.0);
    }
    repaint();
}

void ResourceMonitor::resized()
{
    auto col = getLocalBounds().reduced (6, 5).removeFromLeft (46);
    const int h = (col.getHeight() - 4) / 3;
    for (auto& b : btn)
    {
        b = col.removeFromTop (h);
        col.removeFromTop (2);
    }
}

void ResourceMonitor::paint (juce::Graphics& g)
{
    // display incassato, come quello del timecode
    const auto f = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (well.darker (0.5f), 0.0f, f.getY(), well, 0.0f, f.getBottom(), false));
    g.fillRoundedRectangle (f, 10.0f);
    g.setColour (border);
    g.drawRoundedRectangle (f.reduced (0.5f), 10.0f, 1.0f);

    for (int k = 0; k < 3; ++k)   // tasti di scelta: quello acceso in giallo-arancio, come le schede del mixer
    {
        const bool on = k == mode;
        const auto body = draw3dButton (g, btn[(size_t) k].toFloat(), on ? yellow : raisedHi, 1.5f, on, false, yellow.brighter (0.4f));
        g.setColour (on ? juce::Colours::black : text.withAlpha (0.8f));
        g.setFont (font (9.5f, true));
        g.drawText (juce::translate (modeNames[k]), body.toNearestInt(), juce::Justification::centred, false);
    }

    auto lcd = getLocalBounds().reduced (6, 5).withTrimmedLeft (54);
    const float pct = mode == Cpu ? now.cpu : (mode == Ram && now.ramTotalGB > 0.0 ? (float) (100.0 * now.ramUsedGB / now.ramTotalGB) : 0.0f);
    const juce::Colour level = mode == Disk ? blue.brighter (0.3f) : (pct < 60.0f ? green : (pct < 85.0f ? yellow : accent));

    // valore principale e dettaglio
    juce::String big, small;
    auto gb = [] (double v) { return juce::String (v, v < 10.0 ? 1 : 0) + " GB"; };
    if (! now.valid) big = "--";
    else if (mode == Cpu) { big = juce::String ((int) std::lround (now.cpu)) + "%"; small = TRANS ("app ") + juce::String ((int) std::lround (now.appCpu)) + "%"; }
    else if (mode == Ram) { big = juce::String ((int) std::lround (pct)) + "%"; small = gb (now.ramUsedGB) + " / " + gb (now.ramTotalGB) + TRANS (" - app ") + gb (now.appRamGB); }
    else { big = juce::String (now.diskMBs, now.diskMBs < 10.0 ? 1 : 0) + " MB/s"; small = freeGB >= 0.0 ? TRANS ("liberi ") + gb (freeGB) : juce::String(); }

    auto top = lcd.removeFromTop (14);
    drawCaption (g, juce::translate (modeNames[mode]), top, juce::Justification::centredLeft, dim);
    g.setColour (dim);
    g.setFont (mono (9.5f));
    g.drawText (small, top, juce::Justification::centredRight, true);

    auto valueArea = lcd.removeFromTop (20);
    g.setColour (now.valid ? level : dim);
    g.setFont (mono (17.0f));
    g.drawText (big, valueArea, juce::Justification::centredLeft, false);

    // andamento degli ultimi 30 s (percentuali su 0-100, il disco sulla sua scala)
    auto graph = lcd.toFloat().reduced (0.0f, 1.0f);
    if (histCount > 1 && graph.getHeight() > 4.0f)
    {
        const auto& hv = hist[mode];
        float top100 = 100.0f;
        if (mode == Disk) { top100 = 1.0f; for (int i = 0; i < histCount; ++i) top100 = juce::jmax (top100, hv[(size_t) i]); }
        juce::Path p;
        const int n = (int) hv.size();
        for (int i = 0; i < histCount; ++i)
        {
            const float v = hv[(size_t) ((histPos - histCount + i + n) % n)];
            const float x = graph.getRight() - (float) (histCount - 1 - i) * graph.getWidth() / (float) (n - 1);
            const float y = graph.getBottom() - juce::jlimit (0.0f, 1.0f, v / top100) * graph.getHeight();
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        g.setColour (level.withAlpha (0.85f));
        g.strokePath (p, juce::PathStrokeType (1.3f));
    }
}
} // namespace fc
