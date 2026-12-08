#pragma once

#include <JuceHeader.h>

namespace fc::foreign
{
/** Un progetto di un altro programma convertito nel formato delle nostre sessioni (lo apre Project::loadSession). */
struct Result
{
    juce::String error;          // non vuoto: non si e' letto niente
    juce::var session;           // il contenuto del .adb
    int tracks = 0, clips = 0, cues = 0, markers = 0;
    juce::StringArray skipped;   // cose trovate nel progetto che non si importano
};

inline bool isProjectFile (const juce::File& f) { return f.hasFileExtension ("rpp;sesx;aaf"); }

/** Reaper (.rpp), Adobe Audition (.sesx) o AAF (Logic Pro). 'mediaDir' riceve l'audio incorporato in un AAF. */
Result read (const juce::File& project, const juce::File& mediaDir);

} // namespace fc::foreign
