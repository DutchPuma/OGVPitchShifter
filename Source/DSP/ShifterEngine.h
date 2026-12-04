// OGV Pitch Shifter — de complete effect-kern (zonder JUCE):
// Voice/Music engine + pitch-detector + delay-sectie (Post / Pre / No shift) + Mix.
#pragma once

#include "GrainShifter.h"
#include "VoiceShifter.h"
#include "YinDetector.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

namespace ogv
{
enum class Engine     { Voice = 0, Music = 1 };
enum class PitchMode  { Relative = 0, Absolute = 1 };
enum class DelayMode  { Post = 0, Pre = 1, NoShift = 2 };
enum class Analysis   { Left = 0, Right = 1, Both = 2 };

struct ShifterParams
{
    Engine engine = Engine::Voice;
    float pitch = 0.0f;              // -12..+12 halve tonen
    // Voice
    float formant = 0.0f;            // -12..+12 halve tonen
    float formantCorrection = 0.0f;  // 0..1  (0 = formanten blijven staan)
    PitchMode pitchMode = PitchMode::Relative;
    int absoluteOctave = 5;          // C4 / C5 / C6 (FL-namen: C5 = midden-C)
    bool accurateDetector = true;
    Analysis analysis = Analysis::Both;
    // Music
    float durationMs = 80.0f;
    int density = 4;
    float jitter = 0.0f;             // 0..1
    float rand = 0.0f;               // 0..1
    // Delay
    float delayMs = 0.0f;            // 0 = uit
    DelayMode delayMode = DelayMode::Pre;
    float feedback = 0.0f;           // 0..1
    // Mix
    float mix = 1.0f;                // 0 = droog, 1 = alleen pitch-shifted
};

class ShifterEngine
{
public:
    static constexpr int MAX_CH = 2;

    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate;
        nch = std::clamp (numChannels, 1, MAX_CH);
        for (int c = 0; c < MAX_CH; ++c)
        {
            voice[c].prepare (fs);
            grain[c].prepare (fs, 0x9E3779B9u * (uint32_t) (c + 1));
        }
        detector.prepare (fs);

        int sz = 1;
        while (sz < (int) (fs * 2.5) + voice[0].getLatency() + 8) sz <<= 1;
        for (int c = 0; c < MAX_CH; ++c)
        {
            delayLine[c].assign ((size_t) sz, 0.0f);
            dry[c].assign ((size_t) sz, 0.0f);
        }
        dmask = sz - 1;

        // ~30 ms gladstrijken, per blokje van TICK samples
        smoothCoef = 1.0f - std::exp (-(float) TICK / (0.03f * (float) fs));
        delayCoef  = 1.0f - std::exp (-1.0f / (0.08f * (float) fs));
        reset();
    }

    void reset()
    {
        for (int c = 0; c < MAX_CH; ++c)
        {
            voice[c].reset();
            grain[c].reset();
            std::fill (delayLine[c].begin(), delayLine[c].end(), 0.0f);
            std::fill (dry[c].begin(), dry[c].end(), 0.0f);
        }
        detector.reset();
        dw = 0; tick = 0;
        sPitch = target.pitch; sFormant = target.formant; sCorr = target.formantCorrection;
        sDur = target.durationMs; sDelay = target.delayMs * 0.001f * (float) fs;
        firstTick = true; delayWasOn = false;
        detectedHz.store (0.0f);
    }

    void setParams (const ShifterParams& p) noexcept
    {
        if (p.engine != target.engine)
        {
            // Tabs wisselen = ander algoritme; begin met een schone lei.
            for (int c = 0; c < MAX_CH; ++c) { voice[c].reset(); grain[c].reset(); }
        }
        target = p;
        detector.setAccurate (p.accurateDetector);
    }

    int getLatency() const noexcept
    {
        return target.engine == Engine::Voice ? voice[0].getLatency() : 0;
    }

    float getDetectedHz() const noexcept { return detectedHz.load(); }

    void process (float* const* ch, int numChannels, int numSamples) noexcept
    {
        const int chans = std::min (numChannels, nch);
        const bool isVoice = target.engine == Engine::Voice;
        const int L = isVoice ? voice[0].getLatency() : 0;
        const float fb = std::clamp (target.feedback, 0.0f, 1.0f);
        const float mix = std::clamp (target.mix, 0.0f, 1.0f);
        const float delayTarget = std::max (0.0f, target.delayMs) * 0.001f * (float) fs;

        for (int i = 0; i < numSamples; ++i)
        {
            // pitch-detector voeden (alleen nodig voor de Voice-engine)
            if (isVoice)
            {
                float a;
                if (chans == 1 || target.analysis == Analysis::Left) a = ch[0][i];
                else if (target.analysis == Analysis::Right)         a = ch[1][i];
                else                                                a = 0.5f * (ch[0][i] + ch[1][i]);
                detector.push (a);
            }

            if (tick == 0) updateControl (isVoice);
            tick = (tick + 1) % TICK;

            sDelay += (delayTarget - sDelay) * delayCoef;
            const bool delayOn = sDelay >= 1.0f || delayTarget >= 1.0f;
            if (delayOn && ! delayWasOn)
            {
                // delay gaat weer aan: oude echo's weggooien
                for (int c = 0; c < MAX_CH; ++c) std::fill (delayLine[c].begin(), delayLine[c].end(), 0.0f);
                if (delayTarget >= 1.0f) sDelay = delayTarget;
            }
            delayWasOn = delayOn;

            for (int c = 0; c < chans; ++c)
            {
                const float in = ch[c][i];

                // droog signaal even lang vertragen als de Voice-engine (latency-compensatie)
                dry[c][(size_t) dw] = in;
                const float d = dry[c][(size_t) ((dw - L) & dmask)];

                float wet;
                if (! delayOn)
                {
                    wet = shift (c, isVoice, in);
                }
                else
                {
                    auto& dl = delayLine[c];
                    switch (target.delayMode)
                    {
                        case DelayMode::Pre:
                        {
                            // eerst shiften, dan vertragen; elke echo wordt opnieuw geshift
                            const float t = std::max (1.0f, sDelay - (float) L);
                            const float echo = readDelay (dl, t);
                            const float s = shift (c, isVoice, in + fb * std::tanh (echo));
                            dl[(size_t) dw] = s;
                            wet = s;
                            break;
                        }
                        case DelayMode::Post:
                        {
                            // eerst vertragen, dan shiften: eerste shift na één delay
                            const float echo = readDelay (dl, std::max (1.0f, sDelay));
                            const float s = shift (c, isVoice, echo);
                            dl[(size_t) dw] = in + fb * std::tanh (s);
                            wet = s;
                            break;
                        }
                        case DelayMode::NoShift:
                        default:
                        {
                            // gewone delay op het geshifte signaal, zonder pitch in de feedback
                            const float s = shift (c, isVoice, in);
                            const float echo = readDelay (dl, std::max (1.0f, sDelay));
                            dl[(size_t) dw] = s + fb * std::tanh (echo);
                            wet = s + echo;
                            break;
                        }
                    }
                }

                ch[c][i] = d * (1.0f - mix) + wet * mix;
            }
            dw = (dw + 1) & dmask;
        }
    }

private:
    static constexpr int TICK = 32;

    float shift (int c, bool isVoice, float x) noexcept
    {
        return isVoice ? voice[c].process (x) : grain[c].process (x);
    }

    float readDelay (const std::vector<float>& dl, float delaySamples) const noexcept
    {
        const float pos = (float) dw - delaySamples;
        const float fl = std::floor (pos);
        const int i0 = (int) fl;
        const float f = pos - fl;
        const float a = dl[(size_t) (i0 & dmask)];
        const float b = dl[(size_t) ((i0 + 1) & dmask)];
        return a + f * (b - a);
    }

    static float semisToRatio (float s) noexcept { return std::pow (2.0f, s / 12.0f); }

    void updateControl (bool isVoice) noexcept
    {
        const float k = firstTick ? 1.0f : smoothCoef;
        sPitch   += (target.pitch - sPitch) * k;
        sFormant += (target.formant - sFormant) * k;
        sCorr    += (target.formantCorrection - sCorr) * k;
        sDur     += (target.durationMs - sDur) * k;

        if (! isVoice)
        {
            const float r = semisToRatio (sPitch);
            for (int c = 0; c < MAX_CH; ++c)
                grain[c].setParams (r, sDur, target.density, target.jitter, target.rand);
            firstTick = false;
            return;
        }

        detectedHz.store (detector.getPitchHz()); // voor de toon-weergave

        // Relative: alle periodes x ratio.  Absolute: elke periode precies op de
        // gekozen C (+ Pitch), dus een strakke "robot"-stem.
        const float ratio = semisToRatio (sPitch);
        float absHz = 0.0f;
        if (target.pitchMode == PitchMode::Absolute)
        {
            // FL-namen: C5 = midden-C (261.63 Hz)
            const float cHz = 261.6256f * std::pow (2.0f, (float) (target.absoluteOctave - 5));
            absHz = cHz * ratio;
        }
        const float corr = std::clamp (sCorr, 0.0f, 1.0f);
        const float fRatio = semisToRatio (sFormant);
        for (int c = 0; c < MAX_CH; ++c)
        {
            voice[c].setAccurate (target.accurateDetector);
            voice[c].setParams (ratio, absHz, corr, fRatio);
        }
        firstTick = false;
    }

    double fs = 44100.0;
    int nch = 2;
    ShifterParams target;
    VoiceShifter voice[MAX_CH];
    GrainShifter grain[MAX_CH];
    YinDetector detector;
    std::vector<float> delayLine[MAX_CH], dry[MAX_CH];
    int dmask = 0, dw = 0, tick = 0;
    float smoothCoef = 0.1f, delayCoef = 0.001f;
    float sPitch = 0, sFormant = 0, sCorr = 0, sDur = 80, sDelay = 0;
    bool firstTick = true, delayWasOn = false;
    std::atomic<float> detectedHz { 0.0f };
};
} // namespace ogv
