// Teste do Analyzer com áudio sintético: verifica que cada parte só é medida
// quando o seu elemento aparece (kick, 808, snare, hat, voz).
#include "../Source/Analyzer.h"
#include <cstdio>
#include <random>

namespace
{
    constexpr double sr = 48000.0;
    constexpr double pi = 3.14159265358979323846;
    std::mt19937 rng (1234);
    float noise() { return std::uniform_real_distribution<float> (-1.f, 1.f) (rng); }

    void addKick (std::vector<float>& x, double t, float gain = 0.9f)
    {
        const int n0 = (int) (t * sr), n = (int) (0.30 * sr);
        double ph = 0.0;
        for (int i = 0; i < n && n0 + i < (int) x.size(); ++i)
        {
            const double tt = i / sr;
            const double f = 50.0 + 90.0 * std::exp (-tt / 0.025);          // 140 -> 50 Hz
            ph += 2.0 * pi * f / sr;
            double s = std::sin (ph) * std::exp (-tt / 0.09);
            if (tt < 0.004) s += 0.5 * noise() * (1.0 - tt / 0.004);        // click
            x[(size_t) (n0 + i)] += gain * (float) s;
        }
    }
    void add808 (std::vector<float>& x, double t, double f, double dur, float gain = 0.7f)
    {
        const int n0 = (int) (t * sr), n = (int) (dur * sr);
        for (int i = 0; i < n && n0 + i < (int) x.size(); ++i)
        {
            const double tt = i / sr;
            const double env = std::min (1.0, tt / 0.004) * std::exp (-tt / (dur * 0.6));
            x[(size_t) (n0 + i)] += gain * (float) (std::sin (2.0 * pi * f * tt) * env);
        }
    }
    void addSnare (std::vector<float>& x, double t, float gain = 0.6f)
    {
        const int n0 = (int) (t * sr), n = (int) (0.18 * sr);
        float lp = 0.f;
        for (int i = 0; i < n && n0 + i < (int) x.size(); ++i)
        {
            const double tt = i / sr;
            lp += 0.5f * (noise() - lp);
            const double s = 0.6 * std::sin (2.0 * pi * 200.0 * tt) * std::exp (-tt / 0.05)
                           + (noise() - 0.6f * lp) * std::exp (-tt / 0.07);
            x[(size_t) (n0 + i)] += gain * (float) s;
        }
    }
    void addHat (std::vector<float>& x, double t, float gain = 0.25f)
    {
        const int n0 = (int) (t * sr), n = (int) (0.04 * sr);
        float lp = 0.f;
        for (int i = 0; i < n && n0 + i < (int) x.size(); ++i)
        {
            const double tt = i / sr;
            const float w = noise(); lp += 0.55f * (w - lp);
            x[(size_t) (n0 + i)] += gain * (w - lp) * (float) std::exp (-tt / 0.012);
        }
    }
    void addVoice (std::vector<float>& x, float gain = 0.25f)
    {
        double ph = 0.0;   // acumulador de fase: vibrato real (e não uma varredura)
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double tt = (double) i / sr, f = 800.0 * (1.0 + 0.004 * std::sin (2.0 * pi * 5.0 * tt));
            ph += 2.0 * pi * f / sr;
            double s = 0.0;
            for (int h = 1; h <= 5; ++h) s += std::sin (ph * h) / h;
            x[i] += gain * (float) s * 0.5f;
        }
    }

    void run (const char* name, const std::vector<float>& x, bool expKick, bool expSub, bool expSnare, bool expSplash, int& fails)
    {
        Analyzer a; a.setSampleRate (sr);
        for (size_t i = 0; i < x.size(); i += 512)
            a.push (x.data() + i, (int) std::min<size_t> (512, x.size() - i));
        std::array<PartResult, NumParts> r; a.getResults (r);
        static const char* nm[NumParts] = { "Sub", "Kick", "Snare", "Support", "Prominence", "Air", "Splash" };
        std::printf ("\n== %s ==\n", name);
        for (int p = 0; p < NumParts; ++p)
            std::printf ("  %-10s %s  rel %6.1f dB  freq %7.1f Hz\n", nm[p], r[(size_t) p].valid ? "SIM" : "---",
                         r[(size_t) p].relDb, r[(size_t) p].freq);

        auto expect = [&] (const char* what, bool cond) { if (! cond) { std::printf ("  FALHOU: %s\n", what); ++fails; } };
        expect ("Kick estado",   r[Kick].valid   == expKick);
        expect ("Sub estado",    r[Sub].valid    == expSub);
        expect ("Snare estado",  r[Snare].valid  == expSnare);
        expect ("Splash estado", r[Splash].valid == expSplash);
        if (expKick   && r[Kick].valid)   expect ("Kick freq 40-100 Hz", r[Kick].freq >= 40.f && r[Kick].freq <= 100.f);
        if (expSub    && r[Sub].valid)    expect ("Sub freq 36-47 Hz",    r[Sub].freq >= 36.f && r[Sub].freq <= 47.f);
        if (expSnare  && r[Snare].valid)  expect ("Snare freq 170-260 Hz", r[Snare].freq >= 170.f && r[Snare].freq <= 260.f);
        if (expSplash && r[Splash].valid) expect ("Splash freq > 6 kHz", r[Splash].freq >= 6000.f);
        if (r[Prominence].valid && std::string (name).find ("voz") != std::string::npos)
            expect ("Prominence perto de 800 Hz-2.4k", r[Prominence].freq >= 600.f && r[Prominence].freq <= 2600.f);
    }
}

int main()
{
    int fails = 0;
    const size_t N = (size_t) (12 * sr);
    const double beat = 0.5;   // 120 bpm

    { // A) só voz sustentada: NÃO pode detetar kick, snare, sub, hat
        std::vector<float> x (N, 0.f); addVoice (x);
        run ("A) so voz", x, false, false, false, false, fails);
    }
    { // B) kick sem 808: Kick sim, Sub não
        std::vector<float> x (N, 0.f);
        for (double t = 0.2; t < 11.5; t += beat) addKick (x, t);
        run ("B) so kicks", x, true, false, false, false, fails);
    }
    { // C) beat completo: kick + 808 + snare + hats + voz
        std::vector<float> x (N, 0.f);
        for (double t = 0.2; t < 11.0; t += 2.0 * beat) { addKick (x, t); add808 (x, t, 41.0, 0.9); }
        for (double t = 0.2 + beat; t < 11.0; t += 2.0 * beat) addSnare (x, t);
        for (double t = 0.2 + beat / 4; t < 11.0; t += beat / 2) addHat (x, t);
        addVoice (x, 0.15f);
        run ("C) beat completo com voz", x, true, true, true, true, fails);
    }
    { // D) 808 sozinho (sem kick): não conta como kick
        std::vector<float> x (N, 0.f);
        for (double t = 0.2; t < 11.0; t += 1.0) add808 (x, t, 45.0, 0.8);
        run ("D) so 808", x, false, true, false, false, fails);
    }

    std::printf ("\n%s (%d falhas)\n", fails == 0 ? "TUDO OK" : "HA FALHAS", fails);
    return fails == 0 ? 0 : 1;
}
