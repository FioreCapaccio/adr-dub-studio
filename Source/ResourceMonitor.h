#pragma once

#include <JuceHeader.h>

namespace fc
{
/** Lettura delle risorse del computer (thread messaggi). Le percentuali e le velocita' si calcolano tra due letture. */
struct ResourceReader
{
    struct Values
    {
        float cpu = 0.0f, appCpu = 0.0f;                         // % del computer intero (tutti i core) e della sola app
        double ramUsedGB = 0.0, ramTotalGB = 0.0, appRamGB = 0.0;
        double diskMBs = 0.0;                                    // lettura + scrittura dell'app (MB/s)
        bool valid = false;                                      // false alla prima lettura (servono due campioni)
    };
    Values read();

private:
    uint64_t lastBusy = 0, lastTotal = 0;   // tick di processore del sistema
    double lastAppCpuSec = -1.0, lastWall = 0.0, lastIoBytes = -1.0;
};

/** Monitor delle risorse nella barra in alto: CPU, RAM o disco, con valore grande e andamento degli ultimi 30 s. */
class ResourceMonitor : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    enum Mode { Cpu, Ram, Disk };
    explicit ResourceMonitor (std::function<juce::File()> sessionFolder);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void setMode (int m);
    int getMode() const noexcept { return mode; }

private:
    void timerCallback() override;
    std::function<juce::File()> folder;   // il disco controllato e' quello della sessione (spazio libero)
    ResourceReader reader;
    ResourceReader::Values now;
    std::array<float, 60> hist[3] {};      // ultimi 60 campioni (30 s) per modo
    int histPos = 0, histCount = 0;
    double freeGB = -1.0;
    int mode = Cpu;
    std::array<juce::Rectangle<int>, 3> btn;   // tasti CPU / RAM / DISCO (disegnati qui: con il testo leggibile anche se bassi)
};
} // namespace fc
