// OGV Pitch Shifter — Voice-engine (één kanaal): PSOLA.
//
// Werkt zoals een stem echt werkt: elke trilling van de stembanden is één
// "pitch-periode". We zoeken die periodes (pitch marks), knippen per periode
// een klein stukje uit (2 periodes lang, met een zacht venster) en leggen die
// stukjes dichter bij elkaar (hoger) of verder uit elkaar (lager).
// Omdat elk stukje zelf niet versneld wordt, blijven de formanten (de klank
// van de stem) gewoon staan: natuurlijk, niet blikkerig.
//
// Formant-shift: de stukjes zelf iets sneller/langzamer afspelen.
// Medeklinkers/adem (geen toonhoogte) gaan ongewijzigd door.
#pragma once

#include "GrainShifter.h"
#include "YinDetector.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ogv
{
class VoiceShifter
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        maxPeriod = (int) std::ceil (fs / 70.0);               // laagste stem ~70 Hz
        unvoicedPeriod = std::max (32, (int) std::lround (fs * 0.005));
        latency = (int) std::ceil (maxPeriod * 3.8) + 8;      // ruimte voor zoeken + grain

        int sz = 1;
        while (sz < latency * 4 + maxPeriod * 8) sz <<= 1;
        in.assign ((size_t) sz, 0.0f);
        acc.assign ((size_t) sz, 0.0f);
        uflag.assign ((size_t) sz, 0);
        mask = sz - 1;
        fallback.prepare (fs, 0x2545F491u);
        fbRamp = std::max (16, (int) (0.02 * fs));  // 20 ms overvloeien, op tijd klaar
        fbCoef = 1.0f / (float) fbRamp;

        envCoef  = 1.0f - std::exp (-1.0f / (0.05f * (float) fs));
        gainCoef = 1.0f - std::exp (-1.0f / (0.15f * (float) fs));
        cleanCoef = (float) (1.0 / (0.03 * fs)); // 30 ms overvloeien
        detector.prepare (fs);
        detector.setAccurate (true);
        detector.setThreshold (yinThreshold);
        holdSamples = (int) (0.04 * fs);
        reset();
    }

    void reset()
    {
        std::fill (in.begin(), in.end(), 0.0f);
        std::fill (acc.begin(), acc.end(), 0.0f);
        std::fill (uflag.begin(), uflag.end(), (uint8_t) 0);
        fallback.reset();
        fbMix = 1.0f; lastEffRatio = 1.0f;
        detector.reset();
        t = 0;
        markCount = 0; markRead = 0;
        lastMark = 0; lastMarkValid = false; lastVoiced = false;
        lastHz = 0.0f; holdLeft = 0;
        nextSynth = (double) latency;
        smoothedPeriod = 0.0f;
        inEnv = outEnv = 0.0f; gain = 1.0f; clean = 1.0f;
    }

    int getLatency() const noexcept { return latency; }

    // pitchRatio: 2 = octaaf omhoog.  absoluteHz > 0: elke periode op deze
    // toonhoogte zetten (robot).  formantCorrection 0..1, formantRatio 1 = neutraal.
    void setParams (float pitchRatio, float absoluteHz, float formantCorrection, float formantRatio) noexcept
    {
        ratio = std::clamp (pitchRatio, 0.25f, 4.0f);
        absHz = absoluteHz;
        corr = std::clamp (formantCorrection, 0.0f, 1.0f);
        fRatio = std::clamp (formantRatio, 0.5f, 2.0f);
        updateFallback();
    }

    void setAccurate (bool a) noexcept { detector.setAccurate (a); }

    float process (float x) noexcept
    {
        in[(size_t) (t & mask)] = x;
        detector.push (x);
        trackMarks();

        // grains plaatsen zodra ze binnen bereik van de uitvoer komen
        while (nextSynth - (double) (2 * maxPeriod) <= (double) t)
            placeGrain();

        const size_t oi = (size_t) (t & mask);
        float y = acc[oi];
        acc[oi] = 0.0f;

        // Waar de toonhoogte niet duidelijk is (medeklinkers, adem, doorspraak van
        // de beat in een extracted acapella) neemt de granular shifter het over.
        // Zo komt er nooit ongeshift geluid door.
        const float dIn = in[(size_t) ((t - latency) & mask)];
        // uflag = op deze plek in de uitvoer ligt een stuk zonder duidelijke toon.
        // We kijken 20 ms vooruit, zodat de overgang al klaar is als dat stuk begint.
        const bool unvoicedSoon = uflag[(size_t) ((t + fbRamp) & mask)] != 0;
        uflag[(size_t) (t & mask)] = 0;
        fbMix = std::clamp (fbMix + (unvoicedSoon ? fbCoef : -fbCoef), 0.0f, 1.0f);
        // reserve-shifter rekent alleen als hij (bijna) te horen is
        const bool fbNeeded = fbMix > 0.0f || unvoicedSoon;
        const float g = fallback.process (dIn, fbNeeded);
        if (fbMix > 0.0f) y += fbMix * (g - y);

        // Even hard als het origineel: hoger zetten haalt de grondtoon weg en
        // maakt het zachter. Rustige volume-volger (geen pompen).
        const float d = in[(size_t) ((t - latency) & mask)];
        inEnv  += envCoef * (d * d - inEnv);
        outEnv += envCoef * (y * y - outEnv);
        float want = 1.0f;
        if (outEnv > 1.0e-9f && inEnv > 1.0e-9f)
            want = std::clamp (std::sqrt (inEnv / outEnv), 0.5f, 2.5f);
        gain += gainCoef * (want - gain);
        y *= gain;

        // Pitch 0 zonder formant-shift: precies het origineel (met dezelfde latency),
        // zachtjes overvloeien zodat er niets klikt.
        const bool neutral = absHz <= 0.0f && std::abs (ratio - 1.0f) < 1.0e-3f && std::abs (fRatio - 1.0f) < 1.0e-3f;
        clean += (neutral ? cleanCoef : -cleanCoef);
        clean = std::clamp (clean, 0.0f, 1.0f);
        ++t;
        return clean > 0.0f ? y + clean * (d - y) : y;
    }

private:
    struct Mark { int64_t pos; float period; bool voiced; };
    static constexpr int MAX_MARKS = 1024;

    // ---- pitch marks zoeken (op het ingangssignaal) ----
    void trackMarks() noexcept
    {
        float hz = detector.getPitchHz();
        bool voiced = hz > 60.0f && hz < 1500.0f;
        // Heel korte gaten in de detectie (doorspraak, ruis) overbruggen met de
        // laatste toonhoogte; anders gaat er steeds een stukje ongeshift doorheen.
        if (voiced) { lastHz = hz; holdLeft = holdSamples; }
        else if (holdLeft > 0 && lastHz > 0.0f) { --holdLeft; hz = lastHz; voiced = true; }
        float period = voiced ? (float) (fs / hz) : (float) unvoicedPeriod;
        period = std::min (period, (float) maxPeriod);

        // periode een beetje gladstrijken, sprongen (octaaf-fouten) direct volgen
        if (voiced)
        {
            if (smoothedPeriod <= 0.0f || std::abs (period / smoothedPeriod - 1.0f) > 0.15f)
                smoothedPeriod = period;
            else
                smoothedPeriod += 0.3f * (period - smoothedPeriod);
            period = smoothedPeriod;
        }
        else smoothedPeriod = 0.0f;

        if (! lastMarkValid)
        {
            if (t >= maxPeriod) addMark (t - maxPeriod, period, voiced);
            return;
        }

        const int P = std::max (16, (int) std::lround (period));
        const int search = voiced ? P / 4 : 0;
        const int64_t expected = lastMark + P;
        // voor de vergelijking hebben we een hele periode na de kandidaat nodig
        if (expected + search + (voiced ? P : 0) >= t) return;

        int64_t best = expected;
        if (voiced && lastVoiced)
        {
            // Zoek de plek waar de golfvorm het best lijkt op de vorige trilling.
            // Zo liggen alle knippunten op precies dezelfde plek in de trilling
            // (geen "rammel"), ook als de hoogste piek steeds verspringt.
            // grof (elke 2e plek, elk 2e sample), dan precies rond de beste plek
            double eRef = 0.0;
            for (int j = 0; j < P; j += 2) { const double r = in[(size_t) ((lastMark + j) & mask)]; eRef += r * r; }
            auto score = [&] (int64_t c, int stride) {
                double xy = 0.0, ee = 0.0;
                for (int j = 0; j < P; j += stride)
                {
                    const double a = in[(size_t) ((c + j) & mask)];
                    xy += a * in[(size_t) ((lastMark + j) & mask)];
                    ee += a * a;
                }
                return xy / std::sqrt (ee * eRef + 1.0e-20); // vaste factor maakt voor de keuze niet uit
            };
            double bestScore = -2.0;
            for (int64_t c = expected - search; c <= expected + search; c += 2)
            {
                const double sc = score (c, 2);
                if (sc > bestScore) { bestScore = sc; best = c; }
            }
            const int64_t c0 = best;
            bestScore = -2.0;
            for (int64_t c = c0 - 2; c <= c0 + 2; ++c)
            {
                if (c < expected - search || c > expected + search) continue;
                const double sc = score (c, 1);
                if (sc > bestScore) { bestScore = sc; best = c; }
            }
        }
        else if (voiced)
        {
            // begin van een stemhebbend stuk: hoogste piek als startpunt
            float bestV = -1.0e30f;
            for (int64_t i = expected - search; i <= expected + search; ++i)
            {
                const float v = in[(size_t) (i & mask)];
                if (v > bestV) { bestV = v; best = i; }
            }
        }
        if (voiced) best = std::max (best, lastMark + P / 2);
        lastVoiced = voiced;
        addMark (best, voiced ? (float) std::min<int64_t> (best - lastMark, maxPeriod) : (float) P, voiced);
    }

    void addMark (int64_t pos, float period, bool voiced) noexcept
    {
        marks[markCount % MAX_MARKS] = { pos, period, voiced };
        ++markCount;
        lastMark = pos;
        lastMarkValid = true;
        if (markCount - markRead > MAX_MARKS - 4) markRead = markCount - (MAX_MARKS - 4);
    }

    // ---- één grain in de uitvoer leggen ----
    void placeGrain() noexcept
    {
        if (markCount == 0) { markUnvoiced (nextSynth, unvoicedPeriod); nextSynth += unvoicedPeriod; return; }

        const double inputTime = nextSynth - (double) latency; // bijbehorende plek in de ingang
        while (markRead + 1 < markCount
               && std::abs ((double) marks[(markRead + 1) % MAX_MARKS].pos - inputTime)
                  <= std::abs ((double) marks[markRead % MAX_MARKS].pos - inputTime))
            ++markRead;
        const Mark m = marks[markRead % MAX_MARKS];

        const float Ta = std::max (16.0f, m.period);
        float Ts, fr, half;
        if (m.voiced)
        {
            Ts = absHz > 0.0f ? (float) (fs / absHz) : Ta / ratio;
            Ts = std::clamp (Ts, Ta * 0.25f, Ta * 4.0f);
            // formantcorrectie 100% = formanten schuiven mee met de pitch
            fr = std::clamp (std::pow (Ta / Ts, corr) * fRatio, 0.5f, 2.0f);
            half = Ta / fr;
        }
        else
        {
            // Geen duidelijke toon (medeklinker, adem, doorspraak): dit stuk laten
            // we over aan de granular shifter. Nooit ongeshift doorlaten.
            markUnvoiced (nextSynth, Ta);
            nextSynth += Ta;
            return;
        }
        half = std::min (half, (float) (2 * maxPeriod) - 1.0f);

        // gemiddelde overlap van Hann-vensters = half / Ts -> compenseren
        const float g = std::clamp (Ts / half, 0.25f, 2.5f);

        const int64_t centre = (int64_t) std::llround (nextSynth);
        const int H = (int) half;
        const float inv = 1.0f / half;
        for (int k = -H; k <= H; ++k)
        {
            const float w = 0.5f + 0.5f * std::cos (3.14159265f * (float) k * inv);
            const double pos = (double) m.pos + (double) k * fr;
            acc[(size_t) ((centre + k) & mask)] += g * w * read (pos);
        }
        if (m.voiced && absHz > 0.0f)
        {
            const float eff = std::clamp (Ta / Ts, 0.25f, 4.0f);
            // rustig meebewegen (robot): geen sprongen in de reserve-shifter
            const float next = lastEffRatio + 0.25f * (eff - lastEffRatio);
            if (std::abs (next - lastEffRatio) > 0.002f) { lastEffRatio = next; updateFallback(); }
        }
        nextSynth += Ts;
    }

    void markUnvoiced (double centre, float halfLen) noexcept
    {
        const int64_t c = (int64_t) std::llround (centre);
        const int H = (int) halfLen;
        for (int k = -H; k <= H; ++k) uflag[(size_t) ((c + k) & mask)] = 1;
    }

    void updateFallback() noexcept
    {
        const float r = absHz > 0.0f ? lastEffRatio : ratio;
        fallback.setParams (r, 45.0f, 4, 0.0f, 0.0f);
    }

    float read (double pos) const noexcept
    {
        const double fl = std::floor (pos);
        const int64_t i = (int64_t) fl;
        const float f = (float) (pos - fl);
        const float a = in[(size_t) (i & mask)];
        const float b = in[(size_t) ((i + 1) & mask)];
        return a + f * (b - a);
    }

    double fs = 44100.0;
    int maxPeriod = 630, unvoicedPeriod = 220, latency = 2400, mask = 0;
    std::vector<float> in, acc;
    YinDetector detector;
    GrainShifter fallback;
    std::vector<uint8_t> uflag;
    int fbRamp = 882;
    float fbMix = 1.0f, fbCoef = 0.001f, lastEffRatio = 1.0f;
    int64_t t = 0, lastMark = 0;
    bool lastMarkValid = false, lastVoiced = false;
    float lastHz = 0.0f, yinThreshold = 0.15f;
    int holdLeft = 0, holdSamples = 1764;
    Mark marks[MAX_MARKS] {};
    int64_t markCount = 0, markRead = 0;
    double nextSynth = 0.0;
    float smoothedPeriod = 0.0f;
    float ratio = 1.0f, absHz = 0.0f, corr = 0.0f, fRatio = 1.0f;
    float inEnv = 0.0f, outEnv = 0.0f, gain = 1.0f, envCoef = 0.001f, gainCoef = 0.0001f;
    float clean = 1.0f, cleanCoef = 0.001f;
};
} // namespace ogv
