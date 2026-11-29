#pragma once
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

enum Part { Sub = 0, Kick, Snare, Support, Prominence, Air, Splash, NumParts };

struct PartResult
{
    bool  valid = false;
    float absDb = -120.f;  // nível absoluto (dB, escala interna)
    float relDb = -120.f;  // nível vs. a parte mais alta (0 dB = a mais alta)
    float freq  = 0.f;     // frequência do pico (ou centro da banda)
};

/**  Analisador leve: 1 FFT de 8192 pontos a cada 2048 amostras (~23 FFT/s a 48 kHz).
     Corre na thread da interface, nunca na thread de áudio.                       */
class Analyzer
{
public:
    static constexpr int order   = 13;
    static constexpr int fftSize = 1 << order;
    static constexpr int numBins = fftSize / 2;
    static constexpr int hop     = 2048;

    Analyzer()
        : fft (order),
          window ((size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false)
    {
        setSampleRate (44100.0);
    }

    void setSampleRate (double sr)
    {
        if (sr <= 0.0) return;
        sampleRate = sr;
        binHz = (float) (sr / fftSize);
        reset();
    }

    void reset()
    {
        ring.assign ((size_t) fftSize, 0.f);
        fftData.assign ((size_t) fftSize * 2, 0.f);
        avg.assign ((size_t) numBins, 0.f);
        kickAvg.assign ((size_t) numBins, 0.f);
        snareAvg.assign ((size_t) numBins, 0.f);
        writePos = 0; sinceFrame = 0;
        haveAvg = haveKick = haveSnare = false;
        slowLow = slowHigh = 0.f;
        loudestDb = -120.f;
    }

    void push (const float* x, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) writePos] = x[i];
            writePos = (writePos + 1) & (fftSize - 1);
            if (++sinceFrame >= hop) { sinceFrame = 0; processFrame(); }
        }
    }

    void getResults (std::array<PartResult, NumParts>& r)
    {
        for (auto& x : r) x = {};
        if (! haveAvg) return;

        peakOf (avg, 20.f, 110.f, r[Sub]);
        if (haveKick)  peakOf (kickAvg,  35.f, 130.f, r[Kick]);
        if (haveSnare) peakOf (snareAvg, 150.f, 450.f, r[Snare]);
        meanOf (avg, 293.f, 6000.f, r[Support]);
        peakOf (avg, 400.f, 5000.f, r[Prominence]);

        const float hi = std::min (22000.f, 0.98f * (float) sampleRate * 0.5f);
        if (hi > 6500.f)
        {
            meanOf (avg, 6000.f, hi, r[Air]);
            peakOf (avg, 6000.f, hi, r[Splash]);
        }

        float loud = -120.f;
        for (auto& p : r) if (p.valid) loud = std::max (loud, p.absDb);
        for (auto& p : r) if (p.valid) p.relDb = p.absDb - loud;
        loudestDb = loud;
    }

    const std::vector<float>& spectrum() const noexcept { return avg; }
    float getBinHz() const noexcept { return binHz; }
    float getLoudestDb() const noexcept { return loudestDb; }
    bool  hasData() const noexcept { return haveAvg; }

private:
    int idx (float f) const { return juce::jlimit (1, numBins - 2, (int) std::lround (f / binHz)); }

    void processFrame()
    {
        for (int i = 0; i < fftSize; ++i)
            fftData[(size_t) i] = ring[(size_t) ((writePos + i) & (fftSize - 1))];
        std::fill (fftData.begin() + fftSize, fftData.end(), 0.f);

        window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (fftData.data());

        const float norm = 4.f / (float) fftSize;
        float tot = 0.f;
        for (int i = 0; i < numBins; ++i)
        {
            const float m = fftData[(size_t) i] * norm;
            fftData[(size_t) i] = m * m;   // potência
            tot += fftData[(size_t) i];
        }

        float lowE = 0.f, highE = 0.f;
        for (int i = idx (30.f);   i <= idx (130.f);  ++i) lowE  += fftData[(size_t) i];
        for (int i = idx (1500.f); i <= idx (8000.f); ++i) highE += fftData[(size_t) i];

        const bool silent = tot < 1e-9f;
        const bool lowOn  = ! silent && slowLow  > 0.f && lowE  > 1.8f * slowLow  && lowE  > 1e-7f;
        const bool highOn = ! silent && slowHigh > 0.f && highE > 2.2f * slowHigh && highE > 1e-8f;

        slowLow  = slowLow  == 0.f ? lowE  : slowLow  + 0.15f * (lowE  - slowLow);
        slowHigh = slowHigh == 0.f ? highE : slowHigh + 0.15f * (highE - slowHigh);

        if (silent) return;

        const float a = 1.f - std::exp (-(float) hop / ((float) sampleRate * 2.0f));
        for (int i = 0; i < numBins; ++i)
            avg[(size_t) i] = haveAvg ? avg[(size_t) i] + a * (fftData[(size_t) i] - avg[(size_t) i])
                                      : fftData[(size_t) i];
        haveAvg = true;

        if (lowOn)
        {
            for (int i = 0; i < numBins; ++i)
                kickAvg[(size_t) i] = haveKick ? kickAvg[(size_t) i] + 0.3f * (fftData[(size_t) i] - kickAvg[(size_t) i])
                                               : fftData[(size_t) i];
            haveKick = true;
        }
        else if (highOn)
        {
            for (int i = 0; i < numBins; ++i)
                snareAvg[(size_t) i] = haveSnare ? snareAvg[(size_t) i] + 0.3f * (fftData[(size_t) i] - snareAvg[(size_t) i])
                                                 : fftData[(size_t) i];
            haveSnare = true;
        }
    }

    void peakOf (const std::vector<float>& p, float f0, float f1, PartResult& out) const
    {
        const int i0 = idx (f0), i1 = idx (f1);
        float best = 0.f; int bi = i0;
        for (int i = i0; i <= i1; ++i)
        {
            const float s = (p[(size_t) i - 1] + p[(size_t) i] + p[(size_t) i + 1]) * (1.f / 3.f);
            if (s > best) { best = s; bi = i; }
        }
        out.valid = best > 0.f;
        out.absDb = 10.f * std::log10 (best + 1e-12f);
        out.freq  = (float) bi * binHz;
    }

    void meanOf (const std::vector<float>& p, float f0, float f1, PartResult& out) const
    {
        const int i0 = idx (f0), i1 = idx (f1);
        double s = 0.0;
        for (int i = i0; i <= i1; ++i) s += p[(size_t) i];
        const float m = (float) (s / (double) (i1 - i0 + 1));
        out.valid = m > 0.f;
        out.absDb = 10.f * std::log10 (m + 1e-12f);
        out.freq  = std::sqrt (f0 * f1);
    }

    juce::dsp::FFT fft;
    juce::dsp::WindowingFunction<float> window;
    std::vector<float> ring, fftData, avg, kickAvg, snareAvg;
    int writePos = 0, sinceFrame = 0;
    bool haveAvg = false, haveKick = false, haveSnare = false;
    float slowLow = 0.f, slowHigh = 0.f, loudestDb = -120.f;
    double sampleRate = 44100.0;
    float binHz = 44100.f / (float) fftSize;
};
