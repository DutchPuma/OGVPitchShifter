// OGV Pitch Shifter — Music-engine (één kanaal): granular pitch shifter.
// Voor polyfoon materiaal (akkoorden, beats, hele mixen).
//
//   Duration = lengte van een grain (lang = beter voor lage tonen)
//   Density  = aantal overlappende grains (1 = geen overlap -> tremolo)
//   Jitter   = maakt de grain-timing willekeurig
//   Rand     = willekeurige startpositie per grain
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ogv
{
class GrainShifter
{
public:
    static constexpr int MAX_GRAINS = 8;

    void prepare (double sampleRate, uint32_t seed = 1)
    {
        fs = sampleRate;
        int sz = 1;
        while (sz < (int) (fs * 4.0)) sz <<= 1; // ruim genoeg voor 500 ms grains + rand
        buf.assign ((size_t) sz, 0.0f);
        mask = sz - 1;
        rng = seed ? seed : 1;
        reset();
    }

    void reset()
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        w = 0;
        initPhases();
    }

    void setParams (float pitchRatio, float durationMs, int density, float jitter01, float rand01) noexcept
    {
        r = pitchRatio;
        D = std::max (32.0f, durationMs * 0.001f * (float) fs);
        jit = jitter01;
        rnd = rand01;
        density = std::clamp (density, 1, MAX_GRAINS);
        if (density != n) { n = density; initPhases(); }

        // Uitgelijnde grains tellen precies op (2/N). Met Rand lopen ze uit fase
        // en tellen ze op als ruis (1/sqrt(3N/8)). Daartussen vloeiend overgaan.
        if (n == 1) gain = 1.0f;
        else
        {
            const float coherent = 2.0f / (float) n;
            const float incoherent = 1.0f / std::sqrt (0.375f * (float) n);
            gain = coherent + std::min (1.0f, rnd * 2.0f) * (incoherent - coherent);
        }
    }

    // active = false: alleen de buffer bijhouden (bijna gratis). Handig als
    // deze shifter als reserve meedraait en nu niet te horen is.
    float process (float x, bool active = true) noexcept
    {
        buf[(size_t) w] = x;
        if (! active) { w = (w + 1) & mask; return 0.0f; }
        float out = 0.0f;

        for (int g = 0; g < n; ++g)
        {
            Grain& gr = grains[g];
            // De vertraging loopt per sample op met (1 - r). Zo springt hij niet
            // als de pitch verandert (automatie, robot-stand): geen tikjes.
            const float d = std::max (1.0f, gr.delay);
            gr.delay += 1.0f - r;
            const float s = read ((float) w - d);
            const float sn = std::sin (3.14159265f * gr.phase);
            out += s * sn * sn;

            gr.phase += gr.inc;
            if (gr.phase >= 1.0f)
            {
                gr.phase -= 1.0f;
                startGrain (gr);
                alignGrain (g);
                gr.delay = std::max (0.0f, r - 1.0f) * gr.len + gr.offset;
            }
        }
        w = (w + 1) & mask;
        return out * gain;
    }

private:
    struct Grain { float phase = 0, inc = 0.001f, len = 1000, offset = 0, delay = 0; };

    float rand01() noexcept
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (float) (rng & 0xffffff) / 16777216.0f;
    }

    void startGrain (Grain& g) noexcept
    {
        g.len = D * (1.0f + jit * (rand01() - 0.5f));
        g.inc = 1.0f / g.len;
        g.offset = rnd * D * rand01();
    }

    float delayOf (const Grain& g) const noexcept { return g.delay; }

    // Laat een nieuwe grain zo beginnen dat de golfvorm aansluit op de grain
    // die nu het hardst klinkt (WSOLA). Zo blijft de toonhoogte zuiver en
    // klinkt het minder korrelig. Rand wordt daarna pas opgeteld.
    void alignGrain (int gi) noexcept
    {
        if (n < 2 || std::abs (r - 1.0f) < 1.0e-4f) return;
        Grain& ng = grains[gi];

        int ref = -1; float bestW = 0.0f;
        for (int g = 0; g < n; ++g)
        {
            if (g == gi) continue;
            const float s = std::sin (3.14159265f * grains[g].phase);
            if (s * s > bestW) { bestW = s * s; ref = g; }
        }
        if (ref < 0) return;

        const int M = std::max (16, (int) (0.006 * fs));                 // 6 ms vergelijken
        const int S = std::min ((int) (0.012 * fs), (int) (ng.len * 0.25f)); // max 12 ms zoeken
        const float randPart = ng.offset;
        const float base = std::max (0.0f, r - 1.0f) * ng.len;
        // nooit vóór de schrijfkop lezen tijdens het vergelijkvenster
        const int offMin = std::max (0, (int) std::ceil ((float) M * r - base) + 1);

        // Referentie (de grain die nu klinkt) maar één keer uitlezen.
        const float qStart = (float) w - delayOf (grains[ref]);
        float refBuf[512];
        const int step = std::max (2, M / 128);          // max ~128 vergelijkpunten
        int cnt = 0; float yy = 0.0f;
        for (int m = 0; m < M && cnt < 512; m += step, ++cnt)
        {
            refBuf[cnt] = readLin (qStart + m * r);
            yy += refBuf[cnt] * refBuf[cnt];
        }
        auto score = [&] (int off) {
            const float pStart = (float) w - (base + (float) off);
            float xy = 0.0f, xx = 0.0f; int k = 0;
            for (int m = 0; m < M && k < cnt; m += step, ++k)
            {
                const float a = readLin (pStart + m * r);
                xy += a * refBuf[k]; xx += a * a;
            }
            return xy / std::sqrt (xx * yy + 1.0e-20f);
        };
        // eerst grof zoeken, dan precies rond de beste plek
        float bestScore = -2.0f; int bestOff = offMin;
        for (int off = offMin; off <= offMin + S; off += 3)
        {
            const float sc = score (off);
            if (sc > bestScore) { bestScore = sc; bestOff = off; }
        }
        const int c0 = bestOff;
        for (int off = std::max (offMin, c0 - 2); off <= c0 + 2; ++off)
        {
            const float sc = score (off);
            if (sc > bestScore) { bestScore = sc; bestOff = off; }
        }
        ng.offset = (float) bestOff + randPart;
    }

    void initPhases() noexcept
    {
        for (int g = 0; g < n; ++g)
        {
            startGrain (grains[g]);
            grains[g].phase = (float) g / (float) n;
            grains[g].delay = std::max (0.0f, r - 1.0f) * grains[g].len + grains[g].offset
                              + (1.0f - r) * grains[g].phase * grains[g].len;
        }
    }

    float readLin (float pos) const noexcept
    {
        const float fl = std::floor (pos);
        const int i = (int) fl;
        const float f = pos - fl;
        const float a = buf[(size_t) (i & mask)];
        return a + f * (buf[(size_t) ((i + 1) & mask)] - a);
    }

    // Hermite-interpolatie
    float read (float pos) const noexcept
    {
        const float fl = std::floor (pos);
        const int i = (int) fl;
        const float f = pos - fl;
        const float xm1 = buf[(size_t) ((i - 1) & mask)];
        const float x0  = buf[(size_t) (i & mask)];
        const float x1  = buf[(size_t) ((i + 1) & mask)];
        const float x2  = buf[(size_t) ((i + 2) & mask)];
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }

    double fs = 44100.0;
    std::vector<float> buf;
    int mask = 0, w = 0, n = 4;
    float r = 1.0f, D = 3000.0f, jit = 0.0f, rnd = 0.0f, gain = 0.5f;
    uint32_t rng = 1;
    Grain grains[MAX_GRAINS];
};
} // namespace ogv
