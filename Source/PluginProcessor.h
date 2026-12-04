// OGV Pitch Shifter — audio-processor (JUCE).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DSP/ShifterEngine.h"
#include "Parameters.h"

class OGVPitchShifterProcessor : public juce::AudioProcessor
{
public:
    OGVPitchShifterProcessor();
    ~OGVPitchShifterProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // voor de editor
    float getDetectedHz() const noexcept { return engine.getDetectedHz(); }
    bool isVoiceEngine() const noexcept { return *engineParam < 0.5f; }

    // spectrogram: audio-thread schrijft, editor leest (lock-free)
    int readSpectrum (float* dest, int maxSamples) noexcept;
    double getCurrentSampleRate() const noexcept { return currentRate.load(); }

private:
    ogv::ShifterEngine engine;
    int currentProgram = 0;
    int lastLatency = -1;
    std::atomic<double> currentRate { 44100.0 };

    juce::AbstractFifo specFifo { 1 << 15 };
    std::vector<float> specData;

    std::atomic<float>* engineParam;
    std::atomic<float> *pitch, *formant, *formantCorr, *pitchMode, *absOctave, *detector, *analysis,
                       *duration, *density, *jitter, *rand, *delay, *tempoSync, *delayBeats, *delayMode,
                       *feedback, *mix;

    ogv::ShifterParams readParams();
    void pushSpectrum (const juce::AudioBuffer<float>& buffer) noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OGVPitchShifterProcessor)
};
