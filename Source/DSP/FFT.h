// OGV Pitch Shifter — kleine, snelle radix-2 FFT zonder JUCE.
// Zo kan de hele DSP-kern ook los (zonder JUCE) getest worden.
#pragma once

#include <cmath>
#include <complex>
#include <vector>
#include <utility>

namespace ogv
{
class FFT
{
public:
    using cpx = std::complex<float>;

    void prepare (int order)
    {
        n = 1 << order;
        rev.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < order; ++b)
                if (i & (1 << b)) r |= 1 << (order - 1 - b);
            rev[(size_t) i] = r;
        }
        tw.resize ((size_t) (n / 2));
        for (int k = 0; k < n / 2; ++k)
        {
            const double a = -2.0 * 3.14159265358979323846 * k / n;
            tw[(size_t) k] = cpx ((float) std::cos (a), (float) std::sin (a));
        }
    }

    int size() const noexcept { return n; }

    void forward (cpx* d) const noexcept { transform (d, false); }
    // Niet geschaald: deel zelf door N.
    void inverse (cpx* d) const noexcept { transform (d, true); }

private:
    void transform (cpx* d, bool inv) const noexcept
    {
        for (int i = 0; i < n; ++i)
            if (i < rev[(size_t) i]) std::swap (d[i], d[rev[(size_t) i]]);

        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1;
            const int step = n / len;
            for (int i = 0; i < n; i += len)
            {
                for (int j = 0; j < half; ++j)
                {
                    cpx w = tw[(size_t) (j * step)];
                    if (inv) w = std::conj (w);
                    const cpx u = d[i + j];
                    const cpx v = d[i + j + half] * w;
                    d[i + j] = u + v;
                    d[i + j + half] = u - v;
                }
            }
        }
    }

    int n = 0;
    std::vector<int> rev;
    std::vector<cpx> tw;
};
} // namespace ogv
