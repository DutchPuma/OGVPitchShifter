// OGV Pitch Shifter — alle parameters (IDs, bereiken, standaardwaarden) en presets.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace pid
{
    inline const juce::String engine      { "engine" };
    inline const juce::String pitch       { "pitch" };
    inline const juce::String formant     { "formant" };
    inline const juce::String formantCorr { "formantCorr" };
    inline const juce::String pitchMode   { "pitchMode" };
    inline const juce::String absOctave   { "absOctave" };
    inline const juce::String detector    { "detector" };
    inline const juce::String analysis    { "analysis" };
    inline const juce::String duration    { "duration" };
    inline const juce::String density     { "density" };
    inline const juce::String jitter      { "jitter" };
    inline const juce::String rand        { "rand" };
    inline const juce::String delay       { "delay" };
    inline const juce::String tempoSync   { "tempoSync" };
    inline const juce::String delayBeats  { "delayBeats" };
    inline const juce::String delayMode   { "delayMode" };
    inline const juce::String feedback    { "feedback" };
    inline const juce::String mix         { "mix" };
    // weergave van het spectrogram (wordt met het project opgeslagen)
    inline const juce::String specOn      { "specOn" };
    inline const juce::String specSpeed   { "specSpeed" };
    inline const juce::String specMono    { "specMono" };
}

// Delay in tellen (1 = één beat / kwartnoot) als Tempo sync aan staat.
struct BeatChoice { const char* name; double beats; };
inline const BeatChoice beatChoices[] = {
    { "1/16 beat", 1.0 / 16 }, { "1/12 beat", 1.0 / 12 }, { "1/8 beat", 1.0 / 8 }, { "1/6 beat", 1.0 / 6 },
    { "3/16 beat", 3.0 / 16 }, { "1/4 beat", 0.25 },      { "1/3 beat", 1.0 / 3 }, { "3/8 beat", 0.375 },
    { "1/2 beat", 0.5 },       { "2/3 beat", 2.0 / 3 },   { "3/4 beat", 0.75 },    { "1 beat", 1.0 },
    { "1.5 beats", 1.5 },      { "2 beats", 2.0 },        { "3 beats", 3.0 },      { "4 beats", 4.0 },
};
constexpr int numBeatChoices = (int) (sizeof (beatChoices) / sizeof (beatChoices[0]));

inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto semis = [] (float v, int) {
        if (std::abs (v - std::round (v)) < 0.005f) return (v > 0.0f ? "+" : "") + String ((int) std::round (v)) + " st";
        return (v > 0.0f ? "+" : "") + String (v, 2) + " st";
    };
    auto pct = [] (float v, int) { return String (juce::roundToInt (v * 100.0f)) + "%"; };
    auto ms  = [] (float v, int) { return v < 0.5f ? String ("Off") : String (juce::roundToInt (v)) + " ms"; };

    auto fp = [] (const String& id, const String& name, NormalisableRange<float> r, float def,
                  std::function<String (float, int)> toText, const String& label = {}) {
        return std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
            AudioParameterFloatAttributes().withLabel (label).withStringFromValueFunction (std::move (toText)));
    };

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::engine, 1 }, "Engine", StringArray { "Voice", "Music" }, 0));
    layout.add (fp (pid::pitch, "Pitch", { -12.0f, 12.0f, 0.0f }, 0.0f, semis));

    layout.add (fp (pid::formant, "Formant", { -12.0f, 12.0f, 0.0f }, 0.0f, semis));
    layout.add (fp (pid::formantCorr, "Formant Correction", { 0.0f, 1.0f, 0.0f }, 0.0f, pct));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::pitchMode, 1 }, "Pitch Mode", StringArray { "Relative", "Absolute" }, 0));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::absOctave, 1 }, "Absolute Note", StringArray { "C4", "C5", "C6" }, 1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::detector, 1 }, "Pitch Detector", StringArray { "Fast", "Accurate" }, 1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::analysis, 1 }, "Analysis Channel", StringArray { "Left", "Right", "Left+Right" }, 2));

    NormalisableRange<float> durRange { 10.0f, 500.0f, 0.0f };
    durRange.setSkewForCentre (80.0f);
    layout.add (fp (pid::duration, "Duration", durRange, 80.0f, [] (float v, int) { return String (juce::roundToInt (v)) + " ms"; }));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { pid::density, 1 }, "Density", 1, 8, 4));
    layout.add (fp (pid::jitter, "Jitter", { 0.0f, 1.0f, 0.0f }, 0.0f, pct));
    layout.add (fp (pid::rand, "Rand", { 0.0f, 1.0f, 0.0f }, 0.0f, pct));

    NormalisableRange<float> delayRange { 0.0f, 2000.0f, 0.0f };
    delayRange.setSkewForCentre (300.0f);
    layout.add (fp (pid::delay, "Delay", delayRange, 0.0f, ms));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid::tempoSync, 1 }, "Tempo Sync", false));
    StringArray beatNames;
    for (auto& b : beatChoices) beatNames.add (b.name);
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::delayBeats, 1 }, "Delay (beats)", beatNames, 8));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::delayMode, 1 }, "Delay Mode", StringArray { "Post", "Pre", "No shift" }, 1));
    layout.add (fp (pid::feedback, "Feedback", { 0.0f, 1.0f, 0.0f }, 0.0f, pct));
    layout.add (fp (pid::mix, "Mix", { 0.0f, 1.0f, 0.0f }, 1.0f, pct));

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid::specOn, 1 }, "Spectrum", true,
                AudioParameterBoolAttributes().withAutomatable (false)));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { pid::specSpeed, 1 }, "Spectrum Speed", StringArray { "Slow", "Medium", "Fast" }, 1,
                AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { pid::specMono, 1 }, "Monochrome", false,
                AudioParameterBoolAttributes().withAutomatable (false)));
    return layout;
}

// ---------------------------------------------------------------------------
// Fabriekspresets. Alleen de genoemde waarden wijken af van "Default".
// ---------------------------------------------------------------------------
struct Preset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values; // id -> echte waarde (choice = index)
};

inline const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> p = {
        { "Default", {} },
        { "Octave Up",            { { "pitch", 12 } } },
        { "Octave Down",          { { "pitch", -12 } } },
        { "Chipmunk",             { { "pitch", 9 }, { "formantCorr", 1.0f } } },
        { "Monster",              { { "pitch", -7 }, { "formant", -5 } } },
        { "Small Voice",          { { "formant", 4 } } },
        { "Big Voice",            { { "formant", -4 } } },
        { "Harmony 3rd",          { { "pitch", 4 }, { "mix", 0.5f }, { "detector", 0 } } },
        { "Harmony 5th",          { { "pitch", 7 }, { "mix", 0.5f }, { "detector", 0 } } },
        { "Robot C5",             { { "pitchMode", 1 }, { "absOctave", 1 } } },
        { "Robot Low C4",         { { "pitchMode", 1 }, { "absOctave", 0 }, { "formant", -2 } } },
        { "Rising Echo",          { { "pitch", 2 }, { "delayMode", 1 }, { "tempoSync", 1 }, { "delayBeats", 8 }, { "feedback", 0.6f }, { "mix", 0.5f } } },
        { "Falling Echo",         { { "pitch", -2 }, { "delayMode", 1 }, { "tempoSync", 1 }, { "delayBeats", 8 }, { "feedback", 0.6f }, { "mix", 0.5f } } },
        { "Octave Echo (Post)",   { { "pitch", 12 }, { "delayMode", 0 }, { "tempoSync", 1 }, { "delayBeats", 11 }, { "feedback", 0.45f }, { "mix", 0.4f } } },
        { "Music Octave Up",      { { "engine", 1 }, { "pitch", 12 } } },
        { "Music Octave Down",    { { "engine", 1 }, { "pitch", -12 }, { "duration", 140 } } },
        { "Music Shimmer",        { { "engine", 1 }, { "pitch", 12 }, { "density", 6 }, { "jitter", 0.4f }, { "rand", 0.2f },
                                    { "delayMode", 2 }, { "delay", 320 }, { "feedback", 0.5f }, { "mix", 0.35f } } },
        { "Granular Glitch",      { { "engine", 1 }, { "pitch", -5 }, { "duration", 30 }, { "density", 2 }, { "jitter", 0.8f }, { "rand", 0.7f } } },
        { "Tremolo Grains",       { { "engine", 1 }, { "pitch", 0 }, { "duration", 120 }, { "density", 1 } } },
    };
    return p;
}
