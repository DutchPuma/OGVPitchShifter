#include "PluginProcessor.h"
#include "PluginEditor.h"

OGVPitchShifterProcessor::OGVPitchShifterProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "OGVPitchShifter", createParameterLayout())
{
    auto p = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };
    engineParam = p (pid::engine);
    pitch = p (pid::pitch);           formant = p (pid::formant);     formantCorr = p (pid::formantCorr);
    pitchMode = p (pid::pitchMode);   absOctave = p (pid::absOctave); detector = p (pid::detector);
    analysis = p (pid::analysis);     duration = p (pid::duration);   density = p (pid::density);
    jitter = p (pid::jitter);         rand = p (pid::rand);           delay = p (pid::delay);
    tempoSync = p (pid::tempoSync);   delayBeats = p (pid::delayBeats); delayMode = p (pid::delayMode);
    feedback = p (pid::feedback);     mix = p (pid::mix);

    specData.resize ((size_t) specFifo.getTotalSize());
}

bool OGVPitchShifterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void OGVPitchShifterProcessor::prepareToPlay (double sampleRate, int)
{
    currentRate.store (sampleRate);
    engine.prepare (sampleRate, juce::jmax (1, getTotalNumOutputChannels()));
    engine.setParams (readParams());
    engine.reset();
    lastLatency = engine.getLatency();
    setLatencySamples (lastLatency);
}

ogv::ShifterParams OGVPitchShifterProcessor::readParams()
{
    ogv::ShifterParams s;
    s.engine            = engineParam->load() < 0.5f ? ogv::Engine::Voice : ogv::Engine::Music;
    s.pitch             = pitch->load();
    s.formant           = formant->load();
    s.formantCorrection = formantCorr->load();
    s.pitchMode         = pitchMode->load() < 0.5f ? ogv::PitchMode::Relative : ogv::PitchMode::Absolute;
    s.absoluteOctave    = 4 + juce::roundToInt (absOctave->load());
    s.accurateDetector  = detector->load() > 0.5f;
    s.analysis          = (ogv::Analysis) juce::jlimit (0, 2, juce::roundToInt (analysis->load()));
    s.durationMs        = duration->load();
    s.density           = juce::roundToInt (density->load());
    s.jitter            = jitter->load();
    s.rand              = rand->load();
    s.delayMode         = (ogv::DelayMode) juce::jlimit (0, 2, juce::roundToInt (delayMode->load()));
    s.feedback          = feedback->load();
    s.mix               = mix->load();

    if (tempoSync->load() > 0.5f)
    {
        double bpm = 120.0;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto b = pos->getBpm())
                    bpm = juce::jlimit (20.0, 999.0, *b);
        const int idx = juce::jlimit (0, numBeatChoices - 1, juce::roundToInt (delayBeats->load()));
        s.delayMs = (float) (beatChoices[idx].beats * 60000.0 / bpm);
    }
    else
    {
        s.delayMs = delay->load();
    }
    s.delayMs = juce::jmin (s.delayMs, 2000.0f);
    return s;
}

void OGVPitchShifterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn = getTotalNumInputChannels();
    for (int c = numIn; c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    engine.setParams (readParams());

    const int lat = engine.getLatency();
    if (lat != lastLatency)
    {
        lastLatency = lat;
        setLatencySamples (lat); // Voice heeft latency, Music niet
    }

    const int chans = juce::jmin (2, buffer.getNumChannels());
    engine.process (buffer.getArrayOfWritePointers(), chans, buffer.getNumSamples());
    pushSpectrum (buffer);
}

void OGVPitchShifterProcessor::pushSpectrum (const juce::AudioBuffer<float>& buffer) noexcept
{
    const int n = buffer.getNumSamples();
    const int chans = juce::jmin (2, buffer.getNumChannels());
    if (chans == 0) return;

    int start1, size1, start2, size2;
    specFifo.prepareToWrite (n, start1, size1, start2, size2);
    auto fill = [&] (int dst, int size, int srcOffset) {
        for (int i = 0; i < size; ++i)
        {
            float v = buffer.getSample (0, srcOffset + i);
            if (chans > 1) v = 0.5f * (v + buffer.getSample (1, srcOffset + i));
            specData[(size_t) (dst + i)] = v;
        }
    };
    fill (start1, size1, 0);
    fill (start2, size2, size1);
    specFifo.finishedWrite (size1 + size2); // vol? dan vallen er samples weg, geen probleem
}

int OGVPitchShifterProcessor::readSpectrum (float* dest, int maxSamples) noexcept
{
    int start1, size1, start2, size2;
    specFifo.prepareToRead (maxSamples, start1, size1, start2, size2);
    std::copy (specData.begin() + start1, specData.begin() + start1 + size1, dest);
    std::copy (specData.begin() + start2, specData.begin() + start2 + size2, dest + size1);
    specFifo.finishedRead (size1 + size2);
    return size1 + size2;
}

// ---------------------------------------------------------------------------
// Presets
// ---------------------------------------------------------------------------
int OGVPitchShifterProcessor::getNumPrograms() { return (int) factoryPresets().size(); }

const juce::String OGVPitchShifterProcessor::getProgramName (int index)
{
    if (juce::isPositiveAndBelow (index, getNumPrograms()))
        return factoryPresets()[(size_t) index].name;
    return {};
}

void OGVPitchShifterProcessor::setCurrentProgram (int index)
{
    if (! juce::isPositiveAndBelow (index, getNumPrograms())) return;
    currentProgram = index;

    // eerst alles terug naar standaard (spectrogram-instellingen laten we staan)
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (! rp->paramID.startsWith ("spec"))
                rp->setValueNotifyingHost (rp->getDefaultValue());

    for (auto& [id, value] : factoryPresets()[(size_t) index].values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

// ---------------------------------------------------------------------------
// Opslaan / laden
// ---------------------------------------------------------------------------
void OGVPitchShifterProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("program", currentProgram, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void OGVPitchShifterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            currentProgram = tree.getProperty ("program", 0);
            apvts.replaceState (tree);
        }
}

juce::AudioProcessorEditor* OGVPitchShifterProcessor::createEditor()
{
    return new OGVPitchShifterEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new OGVPitchShifterProcessor();
}
