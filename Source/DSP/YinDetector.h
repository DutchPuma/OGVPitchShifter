// OGV Pitch Shifter — pitch-detector (YIN) voor de Voice-engine.
// Fast   = 28 ms venster (sneller, minder goed in de lage tonen)
// Accurate = 56 ms venster (beter onder ~100 Hz)
// Het signaal wordt eerst gefilterd en omlaag gesampled (~11-12 kHz),
// zodat de detector bijna geen CPU kost.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace ogv
{
class Biquad
{
public:
    void setLowpass (double fs, double fc, double q)
    {
        const double w = 2.0 * 3.14159265358979323846 * fc / fs;
        const double c = std::cos (w), s = std::sin (w), a = s / (2.0 * q);
        const double a0 = 1.0 + a;
        b0 = (1.0 - c) * 0.5 / a0;
        b1 = (1.0 - c) / a0;
        b2 = b0;
        a1 = -2.0 * c / a0;
        a2 = (1.0 - a) / a0;
    }
    float process (float x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
    void reset() noexcept { z1 = z2 = 0.0; }

private:
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
};

class YinDetector
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        decim = std::max (1, (int) std::lround (fs / 11025.0));
        dfs = fs / decim;
        const double fc = std::min (2800.0, dfs * 0.4);
        lp1.setLowpass (fs, fc, 0.5412); // 4e-orde Butterworth
        lp2.setLowpass (fs, fc, 1.3066);
        ring.assign (RING, 0.0f);
        frame.assign (RING, 0.0f);
        diff.assign (RING, 0.0f);
        reset();
    }

    void setAccurate (bool a) noexcept { accurate = a; }
    // lagere drempel = strenger. 0.15 standaard; stemmen met wat ruis/doorspraak: hoger.
    void setThreshold (float th) noexcept { threshold = th; }
    bool isAccurate() const noexcept { return accurate; }

    void reset() noexcept
    {
        lp1.reset(); lp2.reset();
        std::fill (ring.begin(), ring.end(), 0.0f);
        w = 0; dcount = 0; sinceLast = 0; pitch = 0.0f;
    }

    // Vensterlengte in samples op de volle samplerate.
    int windowSamples() const noexcept { return (int) ((accurate ? 0.056 : 0.028) * fs); }

    void push (float x) noexcept
    {
        const float y = lp2.process (lp1.process (x));
        if (++dcount >= decim)
        {
            dcount = 0;
            ring[(size_t) w] = y;
            w = (w + 1) & (RING - 1);
            const int W = winD();
            if (++sinceLast >= std::max (8, W / 4))
            {
                sinceLast = 0;
                analyse (W);
            }
        }
    }

    // 0 = geen duidelijke toonhoogte (stilte / ruis)
    float getPitchHz() const noexcept { return pitch; }

private:
    int winD() const noexcept { return std::min (RING - 1, (int) ((accurate ? 0.056 : 0.028) * dfs)); }

    void analyse (int W) noexcept
    {
        const int tauMax = W / 2;
        const int Wi = W - tauMax;
        const int tauMin = std::max (2, (int) (dfs / 1500.0));

        const int start = (w - W) & (RING - 1);
        double energy = 0.0;
        for (int i = 0; i < W; ++i)
        {
            const float v = ring[(size_t) ((start + i) & (RING - 1))];
            frame[(size_t) i] = v;
            energy += (double) v * v;
        }
        if (energy / W < 1.0e-7) { pitch = 0.0f; return; } // ~ -70 dB: stilte

        diff[0] = 1.0f;
        double running = 0.0;
        for (int tau = 1; tau < tauMax; ++tau)
        {
            double s = 0.0;
            for (int j = 0; j < Wi; ++j)
            {
                const double d = (double) frame[(size_t) j] - frame[(size_t) (j + tau)];
                s += d * d;
            }
            running += s;
            diff[(size_t) tau] = running > 0.0 ? (float) (s * tau / running) : 1.0f;
        }

        int tau = -1;
        for (int t = tauMin; t < tauMax; ++t)
        {
            if (diff[(size_t) t] < threshold)
            {
                while (t + 1 < tauMax && diff[(size_t) (t + 1)] < diff[(size_t) t]) ++t;
                tau = t;
                break;
            }
        }
        if (tau < 0) { pitch = 0.0f; return; }

        double best = tau;
        if (tau > 0 && tau < tauMax - 1)
        {
            const double a = diff[(size_t) (tau - 1)], m = diff[(size_t) tau], c = diff[(size_t) (tau + 1)];
            const double den = a + c - 2.0 * m;
            if (std::abs (den) > 1.0e-12) best = tau + 0.5 * (a - c) / den;
        }
        pitch = (float) (dfs / best);
    }

    static constexpr int RING = 4096;
    float threshold = 0.15f;

    double fs = 44100.0, dfs = 11025.0;
    int decim = 4, dcount = 0, w = 0, sinceLast = 0;
    bool accurate = true;
    float pitch = 0.0f;
    Biquad lp1, lp2;
    std::vector<float> ring, frame, diff;
};
} // namespace ogv
