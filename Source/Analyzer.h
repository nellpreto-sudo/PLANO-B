#pragma once
#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

enum Part { Sub = 0, Kick, Snare, Support, Prominence, Air, Splash, NumParts };

struct PartResult
{
    bool  valid = false;
    float absDb = -120.f;   // nível absoluto (dB, escala interna)
    float relDb = -120.f;   // nível vs. a parte mais alta (0 dB = a mais alta)
    float freq  = 0.f;      // frequência do pico
    float age   = 999.f;    // segundos desde a última deteção desta parte
};

/**  Analisador por EVENTOS (corre na thread da interface, nunca na de áudio).

     Em vez de medir "tudo o que toca", cada parte só é medida quando o seu
     elemento aparece:

       Kick    onset na banda grave (< 150 Hz) + curto (não é nota de 808).
               Mede-se o "espectro de novidade" = janela do hit - janela antes do hit,
               por isso o que já estava a tocar (808, voz) é descontado.
       Snare   onset simultâneo em 150-450 Hz e > 2 kHz.   (mesma técnica)
       Splash  onset > 6 kHz (hi-hats, shakers) sem snare ao mesmo tempo.
       Sub     só medido em frames SEM ataque de kick nos últimos 100 ms (a cauda do 808).
       Support / Prominence / Air
               mediana temporal do espectro (11 frames): batidas curtas desaparecem,
               fica só o que é sustentado (voz, leads, pads).                           */
class Analyzer
{
public:
    Analyzer() { setSampleRate (44100.0); }

    void setSampleRate (double sr)
    {
        if (sr <= 0.0) return;
        sampleRate = sr;
        const int scale = sr >= 88200.0 ? 2 : 1;
        fftOrder = 13 + (scale - 1);
        fftN = 1 << fftOrder;
        numBins = fftN / 2;
        winLong = 4096 * scale;
        winShort = 2048 * scale;
        hop = 1024 * scale;
        binHz = (float) (sr / fftN);

        fft = std::make_unique<juce::dsp::FFT> (fftOrder);
        wLong  = std::make_unique<juce::dsp::WindowingFunction<float>> ((size_t) winLong,  juce::dsp::WindowingFunction<float>::hann, false);
        wShort = std::make_unique<juce::dsp::WindowingFunction<float>> ((size_t) winShort, juce::dsp::WindowingFunction<float>::hann, false);

        std::vector<float> ones ((size_t) winLong, 1.f);
        wLong->multiplyWithWindowingTable (ones.data(), (size_t) winLong);
        sumLong = 0.f; for (float v : ones) sumLong += v;
        ones.assign ((size_t) winShort, 1.f);
        wShort->multiplyWithWindowingTable (ones.data(), (size_t) winShort);
        sumShort = 0.f; for (float v : ones) sumShort += v;

        // bandas logarítmicas (1/12 de oitava) a partir de 250 Hz
        fTop = (float) std::min (22000.0, 0.45 * sr);
        bandCenter.clear(); band0.clear(); band1.clear();
        for (int j = 0;; ++j)
        {
            const float f0 = firstBandHz * std::pow (2.f, (float) j / 12.f);
            const float f1 = firstBandHz * std::pow (2.f, (float) (j + 1) / 12.f);
            if (f1 > fTop) break;
            const int b0 = std::max (1, (int) std::lround (f0 / binHz));
            const int b1 = std::min (numBins - 2, std::max (b0, (int) std::lround (f1 / binHz) - 1));
            bandCenter.push_back (std::sqrt (f0 * f1));
            band0.push_back (b0);
            band1.push_back (b1);
        }
        nBands = (int) bandCenter.size();

        lpLow.set (130.0, sr); lp450.set (450.0, sr); lp150.set (150.0, sr);
        lp2k.set (2000.0, sr); lp6k.set (6000.0, sr);
        eLow.set (sr, 0.004, 0.040, 0.060, 0.200);
        eMid.set (sr, 0.002, 0.025, 0.040, 0.150);
        eHi2.set (sr, 0.001, 0.015, 0.030, 0.100);
        eHi6.set (sr, 0.001, 0.012, 0.025, 0.080);

        setSensitivity (sens);
        reset();
    }

    /** 0..1. Mais alto = deteta batidas mais fracas. */
    void setSensitivity (float s)
    {
        sens = juce::jlimit (0.f, 1.f, s);
        ratioLow  = 2.4f - 1.1f * sens;
        ratioMid  = 2.4f - 1.0f * sens;
        ratioHi   = 2.8f - 1.2f * sens;
        floorFrac = 0.25f - 0.20f * sens;
    }

    void reset()
    {
        ring.assign ((size_t) ringSize, 0.f);
        fftData.assign ((size_t) fftN * 2, 0.f);
        for (auto* v : { &full, &subSpec, &kickSpec, &snareSpec, &splashSpec })
            v->assign ((size_t) numBins, 0.f);
        harm.assign ((size_t) nBands, 0.f);
        hist.assign ((size_t) histN * (size_t) std::max (1, nBands), 0.f);
        histPos = histCount = 0;
        haveFull = haveSub = haveKick = haveSnare = haveSplash = haveHarm = false;
        for (auto& u : lastUpd) u = -1;
        total = 0;
        const int64_t never = -(int64_t (1) << 40);
        lastLowOn = lastSnareOn = lastHatOn = midHoldUntil = hiHoldUntil = never;
        lpLow.clear(); lp450.clear(); lp150.clear(); lp2k.clear(); lp6k.clear();
        for (auto* e : { &eLow, &eMid, &eHi2, &eHi6 }) e->clear();
        pending.clear();
        soundStart = -1; sustainOn = false;
        loudestDb = -120.f;
    }

    void push (const float* x, int n)
    {
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) (total & ringMask)] = x[i];
            ++total;
            if (soundStart < 0 && std::abs (x[i]) > 1e-4f) soundStart = total;
            detect (x[i]);
            checkPending();
            if ((total & (hop - 1)) == 0 && total >= winLong) processFrame();
        }
    }

    void getResults (std::array<PartResult, NumParts>& r)
    {
        for (auto& x : r) x = {};
        float db, f;

        auto setRes = [&] (Part p, float d, float fr)
        {
            auto& o = r[(size_t) p];
            o.valid = true; o.absDb = d; o.freq = fr; o.age = ageOf (p);
        };

        if (haveSub    && ageOf (Sub)    < staleSec && peakIn (subSpec,    20.f,  110.f, db, f, true)) setRes (Sub, db, f);
        if (haveKick   && ageOf (Kick)   < staleSec && peakIn (kickSpec,   30.f,  130.f, db, f, true)) setRes (Kick, db, f);
        if (haveSnare  && ageOf (Snare)  < staleSec && peakIn (snareSpec,  150.f, 450.f, db, f, true)) setRes (Snare, db, f);
        if (haveSplash && ageOf (Splash) < staleSec && fTop > 6500.f
            && peakIn (splashSpec, 6000.f, fTop, db, f)) setRes (Splash, db, f);

        if (haveHarm && ageOf (Support) < staleSec)
        {
            double s = 0.0; int c = 0, bp = -1; float best = 0.f;
            double sa = 0.0; int ca = 0;
            for (int b = 0; b < nBands; ++b)
            {
                const float fc = bandCenter[(size_t) b], p = harm[(size_t) b];
                if (fc >= 293.f && fc <= 6000.f) { s += p; ++c; }
                if (fc >= 400.f && fc <= 5000.f && p > best) { best = p; bp = b; }
                if (fc > 6000.f) { sa += p; ++ca; }
            }
            if (c > 0 && s > 0.0 && 10.f * std::log10 ((float) (s / c) + 1e-12f) > -65.f) setRes (Support, 10.f * std::log10 ((float) (s / c) + 1e-12f), std::sqrt (293.f * 6000.f));
            if (bp >= 0 && 10.f * std::log10 (best + 1e-12f) > -65.f) setRes (Prominence, 10.f * std::log10 (best + 1e-12f), bandCenter[(size_t) bp]);
            if (ca > 0 && sa > 0.0 && 10.f * std::log10 ((float) (sa / ca) + 1e-12f) > -75.f) setRes (Air, 10.f * std::log10 ((float) (sa / ca) + 1e-12f), std::sqrt (6000.f * fTop));
        }

        float loud = -120.f;
        for (auto& p : r) if (p.valid) loud = std::max (loud, p.absDb);
        for (auto& p : r) if (p.valid) p.relDb = p.absDb - loud;
        loudestDb = loud;
    }

    // --- para desenhar ---
    const std::vector<float>& curve (Part p) const
    {
        switch (p) { case Sub: return subSpec; case Kick: return kickSpec; case Snare: return snareSpec;
                     case Splash: return splashSpec; default: return full; }
    }
    const std::vector<float>& fullSpectrum() const noexcept { return full; }
    const std::vector<float>& bandPowers()   const noexcept { return harm; }
    const std::vector<float>& bandCenters()  const noexcept { return bandCenter; }
    int   getNumBins() const noexcept { return numBins; }
    float getBinHz() const noexcept { return binHz; }
    float getLoudestDb() const noexcept { return loudestDb; }
    bool  hasData() const noexcept { return haveFull; }
    float getTopHz() const noexcept { return fTop; }

private:
    // ---------- utilitários DSP ----------
    struct OnePole
    {
        float a = 0.f, z = 0.f;
        void set (double fc, double sr) { a = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * fc / sr)); }
        float run (float x) { z += a * (x - z); return z; }
    };
    struct Lp2
    {
        OnePole p, q;
        void set (double fc, double sr) { p.set (fc, sr); q.set (fc, sr); }
        float run (float x) { return q.run (p.run (x)); }
        void clear() { p.z = q.z = 0.f; }
    };
    struct Lp3
    {
        OnePole p, q, r;
        void set (double fc, double sr) { p.set (fc, sr); q.set (fc, sr); r.set (fc, sr); }
        float run (float x) { return r.run (q.run (p.run (x))); }
        void clear() { p.z = q.z = r.z = 0.f; }
    };
    struct Env
    {
        float fast = 0.f, slow = 0.f, peak = 0.f, aF = 0.f, rF = 0.f, aS = 0.f, rS = 0.f, pk = 0.f;
        void set (double sr, double fa, double fr, double sa, double sr_)
        {
            auto c = [&] (double t) { return (float) (1.0 - std::exp (-1.0 / (t * sr))); };
            aF = c (fa); rF = c (fr); aS = c (sa); rS = c (sr_);
            pk = (float) std::exp (-1.0 / (4.0 * sr));
        }
        void run (float v)
        {
            v = std::abs (v);
            fast += (v > fast ? aF : rF) * (v - fast);
            slow += (v > slow ? aS : rS) * (v - slow);
            peak = std::max (fast, peak * pk);
        }
        void clear() { fast = slow = peak = 0.f; }
    };

    struct Pending { Part kind; int64_t t0, startAbs, readyAt; float peakEnv, minEnv; bool click; };

    bool triggered (const Env& e, float ratio) const
    {
        return e.fast > ratio * e.slow + 1e-5f && e.fast > floorFrac * e.peak && e.fast > 1e-4f;
    }

    int64_t ms (double s) const { return (int64_t) (s * sampleRate); }
    float ageOf (Part p) const { return lastUpd[(size_t) p] < 0 ? 999.f : (float) ((double) (total - lastUpd[(size_t) p]) / sampleRate); }
    int idx (float f) const { return juce::jlimit (1, numBins - 2, (int) std::lround (f / binHz)); }

    // ---------- detecção de onsets (por amostra) ----------
    void detect (float x)
    {
        const float low = lpLow.run (x);
        const float mid = lp450.run (x) - lp150.run (x);
        const float hi2 = x - lp2k.run (x);
        const float hi6 = x - lp6k.run (x);
        eLow.run (low); eMid.run (mid); eHi2.run (hi2); eHi6.run (hi6);

        // só arma 250 ms depois do primeiro som (o arranque brusco não é uma batida)
        if (soundStart < 0 || total < soundStart + ms (0.25)) return;

        if (triggered (eMid, ratioMid)) midHoldUntil = total + ms (0.012);
        if (triggered (eHi2, 1.5f))     hiHoldUntil  = total + ms (0.012);

        if (triggered (eLow, ratioLow) && total - lastLowOn > ms (0.100))
        {
            lastLowOn = total;
            spawn (Kick, total);
        }
        if (total <= midHoldUntil && total <= hiHoldUntil && eMid.fast > 0.6f * eLow.fast
            && total - lastSnareOn > ms (0.070))
        {
            lastSnareOn = total;
            spawn (Snare, total);
        }
        if (fTop > 6500.f && triggered (eHi6, ratioHi) && total - lastHatOn > ms (0.040))
        {
            lastHatOn = total;
            spawn (Splash, total);
        }
    }

    void spawn (Part kind, int64_t t0)
    {
        if (pending.size() >= 16) return;
        Pending p;
        p.kind = kind; p.t0 = t0; p.startAbs = t0 - ms (0.008);
        p.readyAt = kind == Kick ? t0 + ms (0.25) : p.startAbs + winShort + 16;
        p.peakEnv = eLow.fast; p.minEnv = 1e9f; p.click = false;
        pending.push_back (p);
    }

    void checkPending()
    {
        for (size_t i = 0; i < pending.size();)
        {
            auto& p = pending[i];
            if (p.kind == Kick)
            {
                p.peakEnv = std::max (p.peakEnv, eLow.fast);
                if (total >= p.t0 + ms (0.100)) p.minEnv = std::min (p.minEnv, eLow.fast);
                if (total <= p.t0 + ms (0.015) && triggered (eHi2, 1.5f) && eHi2.fast > 0.04f * eLow.peak) p.click = true;
            }
            if (total >= p.readyAt)
            {
                finish (p);
                pending.erase (pending.begin() + (std::ptrdiff_t) i);
            }
            else ++i;
        }
    }

    void finish (const Pending& p)
    {
        if (p.kind == Kick)
        {
            // nota de 808 (sustentada, sem "click") não conta como kick
            const bool sustained = p.minEnv < 1e8f && p.minEnv > 0.30f * p.peakEnv;
            sustainOn = sustained;
            if (sustained && ! p.click) return;
        }
        else if (p.kind == Splash)
        {
            // ignora o ruído de um snare que bateu na mesma altura
            if (lastSnareOn >= p.t0 - ms (0.020) && lastSnareOn <= p.t0 + ms (0.030)) return;
        }
        captureEvent (p);
    }

    // espectro de novidade: o que o hit acrescentou em relação ao que já tocava
    void captureEvent (const Pending& p)
    {
        const bool shortWin = p.kind != Kick;
        const int L = shortWin ? winShort : winLong;
        spectrum (p.startAbs, shortWin, evt);
        spectrum (p.startAbs - L, shortWin, pre);
        nov.resize ((size_t) numBins);
        if (p.kind == Kick)
        {
            // desconta também o que continua a soar 150 ms depois (808 por baixo do kick)
            spectrum (p.t0 + ms (0.150), false, tail);
            for (int k = 0; k < numBins; ++k)
                nov[(size_t) k] = std::max (0.f, evt[(size_t) k] - 2.f * std::max (pre[(size_t) k], tail[(size_t) k]));
        }
        else
            for (int k = 0; k < numBins; ++k) nov[(size_t) k] = std::max (0.f, evt[(size_t) k] - pre[(size_t) k]);

        std::vector<float>* target = p.kind == Kick ? &kickSpec : p.kind == Snare ? &snareSpec : &splashSpec;
        bool* have = p.kind == Kick ? &haveKick : p.kind == Snare ? &haveSnare : &haveSplash;
        const float f0 = p.kind == Kick ? 30.f : p.kind == Snare ? 150.f : 6000.f;
        const float f1 = p.kind == Kick ? 130.f : p.kind == Snare ? 450.f : fTop;

        float db, fr;
        if (! peakIn (nov, f0, f1, db, fr, p.kind != Splash) || db < -70.f) return;

        for (int k = 0; k < numBins; ++k)
            (*target)[(size_t) k] = *have ? (*target)[(size_t) k] + 0.4f * (nov[(size_t) k] - (*target)[(size_t) k])
                                          : nov[(size_t) k];
        *have = true;
        lastUpd[(size_t) p.kind] = total;
    }

    // ---------- frames contínuos (a cada `hop` amostras) ----------
    void processFrame()
    {
        const int64_t start = total - winLong;
        spectrum (start, false, frame);

        double tot = 0.0;
        for (int k = 0; k < numBins; ++k) tot += frame[(size_t) k];
        if (tot < 1e-9) return;   // silêncio: não atualiza nada

        const float aFull = 1.f - std::exp (-(float) hop / ((float) sampleRate * 0.6f));
        for (int k = 0; k < numBins; ++k)
            full[(size_t) k] = haveFull ? full[(size_t) k] + aFull * (frame[(size_t) k] - full[(size_t) k]) : frame[(size_t) k];
        haveFull = true;

        // Sub: só em frames sem ataque de kick/808 nos últimos 100 ms (cauda sustentada)
        if ((sustainOn && lastLowOn + ms (0.100) < start) || lastLowOn + ms (1.0) < start)
        {
            float db, f;
            if (peakIn (frame, 20.f, 110.f, db, f, true) && db > -60.f)
            {
                const int kmax = idx (400.f);
                for (int k = 0; k <= kmax; ++k)
                    subSpec[(size_t) k] = haveSub ? subSpec[(size_t) k] + 0.4f * (frame[(size_t) k] - subSpec[(size_t) k])
                                                  : frame[(size_t) k];
                haveSub = true;
                lastUpd[Sub] = total;
            }
        }

        // bandas -> histórico -> mediana temporal (remove batidas curtas)
        if (nBands == 0) return;
        float* h = hist.data() + (size_t) histPos * (size_t) nBands;
        for (int b = 0; b < nBands; ++b)
        {
            double s = 0.0;
            for (int k = band0[(size_t) b]; k <= band1[(size_t) b]; ++k) s += frame[(size_t) k];
            h[b] = (float) (s / (band1[(size_t) b] - band0[(size_t) b] + 1));
        }
        histPos = (histPos + 1) % histN;
        histCount = std::min (histCount + 1, histN);
        if (histCount < histN) return;

        const float aH = 1.f - std::exp (-(float) hop / ((float) sampleRate * 0.8f));
        float tmp[histN];
        for (int b = 0; b < nBands; ++b)
        {
            for (int i = 0; i < histN; ++i) tmp[i] = hist[(size_t) i * (size_t) nBands + (size_t) b];
            std::nth_element (tmp, tmp + histN / 2, tmp + histN);
            const float med = tmp[histN / 2];
            harm[(size_t) b] = haveHarm ? harm[(size_t) b] + aH * (med - harm[(size_t) b]) : med;
        }
        haveHarm = true;
        lastUpd[Support] = lastUpd[Prominence] = lastUpd[Air] = total;
    }

    // ---------- FFT ----------
    void spectrum (int64_t start, bool shortWin, std::vector<float>& out)
    {
        const int L = shortWin ? winShort : winLong;
        float* d = fftData.data();
        for (int i = 0; i < L; ++i) d[i] = ring[(size_t) ((start + i) & ringMask)];
        std::fill (d + L, d + 2 * fftN, 0.f);
        (shortWin ? *wShort : *wLong).multiplyWithWindowingTable (d, (size_t) L);
        fft->performFrequencyOnlyForwardTransform (d);
        const float n = 2.f / (shortWin ? sumShort : sumLong);
        out.resize ((size_t) numBins);
        for (int k = 0; k < numBins; ++k) { const float m = d[k] * n; out[(size_t) k] = m * m; }
    }

    bool peakIn (const std::vector<float>& s, float f0, float f1, float& db, float& freq, bool interior = false) const
    {
        const int i0 = idx (f0), i1 = idx (f1);
        float best = 0.f; int bi = i0;
        for (int i = i0; i <= i1; ++i)
        {
            const float v = (s[(size_t) i - 1] + s[(size_t) i] + s[(size_t) i + 1]) * (1.f / 3.f);
            if (v > best) { best = v; bi = i; }
        }
        if (best <= 1e-12f) return false;
        if (interior && (bi <= i0 + 1 || bi >= i1 - 1)) return false;   // pico colado ao limite = é só a "saia" de outro som
        const float a = std::log (s[(size_t) bi - 1] + 1e-15f), b = std::log (s[(size_t) bi] + 1e-15f),
                    c = std::log (s[(size_t) bi + 1] + 1e-15f);
        const float den = a - 2.f * b + c;
        const float d = den < -1e-9f ? juce::jlimit (-1.f, 1.f, 0.5f * (a - c) / den) : 0.f;
        db = 10.f * std::log10 (best);
        freq = ((float) bi + d) * binHz;
        return true;
    }

    // ---------- estado ----------
    static constexpr int ringSize = 1 << 16, ringMask = ringSize - 1, histN = 11;
    static constexpr float firstBandHz = 250.f, staleSec = 6.f;

    double sampleRate = 44100.0;
    int fftOrder = 13, fftN = 8192, numBins = 4096, winLong = 4096, winShort = 2048, hop = 1024;
    float binHz = 5.f, sumLong = 1.f, sumShort = 1.f, fTop = 20000.f;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::unique_ptr<juce::dsp::WindowingFunction<float>> wLong, wShort;

    std::vector<float> ring, fftData, frame, evt, pre, nov, tail;
    std::vector<float> full, subSpec, kickSpec, snareSpec, splashSpec, harm, hist;
    std::vector<float> bandCenter; std::vector<int> band0, band1;
    int nBands = 0, histPos = 0, histCount = 0;
    bool haveFull = false, haveSub = false, haveKick = false, haveSnare = false, haveSplash = false, haveHarm = false;

    int64_t total = 0;
    std::array<int64_t, NumParts> lastUpd {};
    int64_t lastLowOn = 0, lastSnareOn = 0, lastHatOn = 0, midHoldUntil = 0, hiHoldUntil = 0;

    Lp3 lpLow; Lp2 lp450, lp150, lp2k, lp6k;
    Env eLow, eMid, eHi2, eHi6;
    float sens = 0.5f, ratioLow = 1.85f, ratioMid = 1.9f, ratioHi = 2.2f, floorFrac = 0.15f;
    std::vector<Pending> pending;
    int64_t soundStart = -1;
    bool sustainOn = false;   // última nota grave era sustentada (808) -> Sub pode ser medido
    float loudestDb = -120.f;
};
