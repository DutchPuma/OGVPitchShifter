// OGV Pitch Shifter — offline test van de DSP-kern (geen JUCE nodig).
//
//   g++ -O2 -std=c++17 -I../Source tests/render_test.cpp -o render_test
//   ./render_test                 -> sinus-tests (pitch klopt?)
//   ./render_test vocal.wav out/  -> rendert een wav in alle modi
#include "DSP/ShifterEngine.h"
#include "DSP/FFT.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace ogv;

struct Audio { int sr = 44100; int ch = 1; std::vector<std::vector<float>> data; };

static bool readWav (const char* path, Audio& a)
{
    FILE* f = std::fopen (path, "rb");
    if (! f) return false;
    char id[4]; uint32_t sz;
    if (std::fread (id, 1, 4, f) != 4 || std::fread (&sz, 4, 1, f) != 1 || std::fread (id, 1, 4, f) != 4) { std::fclose (f); return false; }
    int fmt = 1, bits = 16;
    while (std::fread (id, 1, 4, f) == 4 && std::fread (&sz, 4, 1, f) == 1)
    {
        if (! std::memcmp (id, "fmt ", 4))
        {
            std::vector<uint8_t> b (sz); if (std::fread (b.data(), 1, sz, f) != sz) break;
            fmt = b[0] | (b[1] << 8); a.ch = b[2] | (b[3] << 8);
            a.sr = (int) (b[4] | (b[5] << 8) | (b[6] << 16) | ((uint32_t) b[7] << 24));
            bits = b[14] | (b[15] << 8);
            if (fmt == 0xFFFE) fmt = b[24] | (b[25] << 8);
        }
        else if (! std::memcmp (id, "data", 4))
        {
            const int bps = bits / 8;
            const size_t frames = sz / (size_t) (bps * a.ch);
            std::vector<uint8_t> b (sz); if (std::fread (b.data(), 1, sz, f) != sz) break;
            a.data.assign ((size_t) a.ch, std::vector<float> (frames));
            for (size_t i = 0; i < frames; ++i)
                for (int c = 0; c < a.ch; ++c)
                {
                    const uint8_t* p = &b[(i * (size_t) a.ch + (size_t) c) * (size_t) bps];
                    float v = 0;
                    if (fmt == 3 && bits == 32) std::memcpy (&v, p, 4);
                    else if (bits == 16) v = (int16_t) (p[0] | (p[1] << 8)) / 32768.0f;
                    else if (bits == 24) v = (float) ((int32_t) ((p[0] << 8) | (p[1] << 16) | ((uint32_t) p[2] << 24)) >> 8) / 8388608.0f;
                    else if (bits == 32) { int32_t x; std::memcpy (&x, p, 4); v = x / 2147483648.0f; }
                    a.data[(size_t) c][i] = v;
                }
            break;
        }
        else std::fseek (f, sz + (sz & 1), SEEK_CUR);
    }
    std::fclose (f);
    return ! a.data.empty();
}

static void writeWav (const std::string& path, const Audio& a)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    const uint32_t frames = (uint32_t) a.data[0].size(), ch = (uint32_t) a.ch;
    const uint32_t dataSz = frames * ch * 2, riff = 36 + dataSz, fmtSz = 16, sr = (uint32_t) a.sr;
    const uint16_t pcm = 1, chs = (uint16_t) ch, ba = (uint16_t) (ch * 2), bits = 16;
    const uint32_t br = sr * ba;
    std::fwrite ("RIFF", 1, 4, f); std::fwrite (&riff, 4, 1, f); std::fwrite ("WAVEfmt ", 1, 8, f);
    std::fwrite (&fmtSz, 4, 1, f); std::fwrite (&pcm, 2, 1, f); std::fwrite (&chs, 2, 1, f);
    std::fwrite (&sr, 4, 1, f); std::fwrite (&br, 4, 1, f); std::fwrite (&ba, 2, 1, f); std::fwrite (&bits, 2, 1, f);
    std::fwrite ("data", 1, 4, f); std::fwrite (&dataSz, 4, 1, f);
    for (uint32_t i = 0; i < frames; ++i)
        for (uint32_t c = 0; c < ch; ++c)
        {
            float v = std::clamp (a.data[c][i], -1.0f, 1.0f);
            int16_t s = (int16_t) std::lround (v * 32767.0f);
            std::fwrite (&s, 2, 1, f);
        }
    std::fclose (f);
}

static void run (Audio& a, const ShifterParams& p)
{
    ShifterEngine e;
    e.prepare (a.sr, a.ch);
    e.setParams (p);
    e.reset();
    const int block = 512;
    std::vector<float*> ptr ((size_t) a.ch);
    const size_t n = a.data[0].size();
    for (size_t pos = 0; pos < n; pos += (size_t) block)
    {
        const int len = (int) std::min ((size_t) block, n - pos);
        for (int c = 0; c < a.ch; ++c) ptr[(size_t) c] = a.data[(size_t) c].data() + pos;
        e.process (ptr.data(), a.ch, len);
    }
}

// meet de toonhoogte: sterkste FFT-piek rond de verwachte frequentie (zeer nauwkeurig)
static float measure (const std::vector<float>& x, int sr, float expectHz)
{
    const int order = 16, N = 1 << order;
    FFT fft; fft.prepare (order);
    std::vector<FFT::cpx> d ((size_t) N);
    const size_t start = x.size() - (size_t) N;
    for (int i = 0; i < N; ++i)
    {
        const float w = 0.5f - 0.5f * std::cos (2.0f * 3.14159265f * i / N);
        d[(size_t) i] = FFT::cpx (x[start + (size_t) i] * w, 0.0f);
    }
    fft.forward (d.data());
    const int lo = (int) (expectHz * 0.8f * N / sr), hi = (int) (expectHz * 1.25f * N / sr);
    int best = lo;
    for (int k = lo; k <= hi; ++k) if (std::abs (d[(size_t) k]) > std::abs (d[(size_t) best])) best = k;
    const float a = std::log (std::abs (d[(size_t) best - 1]) + 1e-12f), b = std::log (std::abs (d[(size_t) best]) + 1e-12f),
                c = std::log (std::abs (d[(size_t) best + 1]) + 1e-12f);
    const float off = 0.5f * (a - c) / (a - 2 * b + c);
    return (best + off) * (float) sr / N;
}

static float rms (const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0; for (size_t i = from; i < to; ++i) s += (double) x[i] * x[i];
    return (float) std::sqrt (s / (double) (to - from));
}

static int sineTests()
{
    int fails = 0;
    const int sr = 48000;
    auto make = [&] (float hz) {
        Audio a; a.sr = sr; a.ch = 2; a.data.assign (2, std::vector<float> ((size_t) sr * 3));
        for (size_t i = 0; i < a.data[0].size(); ++i)
        {
            // zaagtand-achtig (harmonischen) zodat het op een stem lijkt
            float v = 0; for (int h = 1; h <= 8; ++h) v += std::sin (2.0f * 3.14159265f * hz * h * (float) i / sr) / (float) h;
            a.data[0][i] = a.data[1][i] = 0.3f * v;
        }
        return a;
    };
    struct Case { const char* name; Engine e; float pitch; PitchMode pm; float inHz; float expectHz; };
    Case cases[] = {
        { "Voice +12",           Engine::Voice, 12,  PitchMode::Relative, 220, 440 },
        { "Voice -12",           Engine::Voice, -12, PitchMode::Relative, 220, 110 },
        { "Voice +7",            Engine::Voice, 7,   PitchMode::Relative, 220, 220 * std::pow (2.0f, 7 / 12.0f) },
        { "Voice 0 (bypass)",    Engine::Voice, 0,   PitchMode::Relative, 220, 220 },
        { "Voice Absolute C5",   Engine::Voice, 0,   PitchMode::Absolute, 200, 261.63f },
        { "Voice Absolute C5+3", Engine::Voice, 3,   PitchMode::Absolute, 230, 261.63f * std::pow (2.0f, 3 / 12.0f) },
        { "Music +12",           Engine::Music, 12,  PitchMode::Relative, 220, 440 },
        { "Music -5",            Engine::Music, -5,  PitchMode::Relative, 220, 220 * std::pow (2.0f, -5 / 12.0f) },
    };
    for (auto& c : cases)
    {
        Audio a = make (c.inHz);
        const float inRms = rms (a.data[0], (size_t) sr, (size_t) sr * 3);
        ShifterParams p; p.engine = c.e; p.pitch = c.pitch; p.pitchMode = c.pm; p.mix = 1.0f;
        run (a, p);
        const float hz = measure (a.data[0], sr, c.expectHz);
        const float outRms = rms (a.data[0], (size_t) sr, (size_t) sr * 3);
        const float cents = 1200.0f * std::log2 (hz / c.expectHz);
        const bool ok = hz > 0 && std::abs (cents) < 10.0f && outRms > inRms * 0.5f && outRms < inRms * 2.0f;
        std::printf ("%-22s verwacht %7.2f Hz, gemeten %7.2f Hz (%+5.1f cent), niveau %.2fx  %s\n",
                     c.name, c.expectHz, hz, cents, outRms / inRms, ok ? "OK" : "FOUT");
        fails += ok ? 0 : 1;
    }

    // Delay Pre met feedback mag niet ontploffen
    {
        Audio a = make (220);
        ShifterParams p; p.engine = Engine::Voice; p.pitch = 5; p.delayMs = 150; p.feedback = 1.0f; p.delayMode = DelayMode::Pre;
        run (a, p);
        float peak = 0; for (float v : a.data[0]) peak = std::max (peak, std::abs (v));
        const bool ok = std::isfinite (peak) && peak < 4.0f;
        std::printf ("%-22s piek %.2f  %s\n", "Delay Pre fb=100%", peak, ok ? "OK" : "FOUT");
        fails += ok ? 0 : 1;
    }
    return fails;
}

int main (int argc, char** argv)
{
    if (argc < 3) { const int f = sineTests(); std::printf (f ? "\n%d test(s) mislukt\n" : "\nAlles OK\n", f); return f; }

    Audio src;
    if (! readWav (argv[1], src)) { std::printf ("kan %s niet lezen\n", argv[1]); return 1; }
    std::printf ("%s: %d Hz, %d kanalen, %.1f s\n", argv[1], src.sr, src.ch, src.data[0].size() / (double) src.sr);
    const std::string out = argv[2];

    struct R { const char* file; ShifterParams p; };
    std::vector<R> renders;
    auto P = [] { return ShifterParams{}; };
    { auto p = P(); p.pitch = 5;                                   renders.push_back ({ "voice_+5.wav", p }); }
    { auto p = P(); p.pitch = -7;                                  renders.push_back ({ "voice_-7.wav", p }); }
    { auto p = P(); p.pitch = 12; p.formantCorrection = 1;         renders.push_back ({ "voice_+12_chipmunk.wav", p }); }
    { auto p = P(); p.pitch = -12; p.formant = -4;                 renders.push_back ({ "voice_-12_monster.wav", p }); }
    { auto p = P(); p.formant = 5;                                 renders.push_back ({ "voice_formant_+5.wav", p }); }
    { auto p = P(); p.pitchMode = PitchMode::Absolute;             renders.push_back ({ "voice_absolute_C5_robot.wav", p }); }
    { auto p = P(); p.pitch = 7; p.mix = 0.5f;                     renders.push_back ({ "voice_harmony_5th.wav", p }); }
    { auto p = P(); p.pitch = 2; p.delayMs = 250; p.feedback = 0.6f; renders.push_back ({ "voice_rising_echo_pre.wav", p }); }
    { auto p = P(); p.engine = Engine::Music; p.pitch = 5;         renders.push_back ({ "music_+5.wav", p }); }
    { auto p = P(); p.engine = Engine::Music; p.pitch = 12; p.density = 6; p.jitter = 0.5f; p.rand = 0.3f; p.mix = 0.5f;
      renders.push_back ({ "music_shimmer.wav", p }); }

    for (auto& r : renders)
    {
        Audio a = src;
        run (a, r.p);
        writeWav (out + "/" + r.file, a);
        float peak = 0; for (auto& c : a.data) for (float v : c) peak = std::max (peak, std::abs (v));
        std::printf ("  %-30s piek %.2f\n", r.file, peak);
    }
    return 0;
}
