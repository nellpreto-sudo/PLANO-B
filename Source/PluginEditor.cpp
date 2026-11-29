#include "PluginEditor.h"
#include "References.h"

namespace
{
    const juce::Colour bg       { 0xff0b0b0e };
    const juce::Colour panel    { 0xff111116 };
    const juce::Colour gridCol  { 0x14ffffff };
    const juce::Colour textDim  { 0xff8a8a96 };
    const juce::Colour accent   { 0xff2ee6a6 };

    const char* partNames[NumParts] = { "Sub", "Kick", "Snare", "Support", "Prominence", "Air", "Splash" };
    const juce::Colour partCols[NumParts] = {
        juce::Colour (0xfff5c542), juce::Colour (0xffff4d6d), juce::Colour (0xff4da3ff), juce::Colour (0xffb45cff),
        juce::Colour (0xffff9f43), juce::Colour (0xff22d3ee), juce::Colour (0xffff5fa2) };

    constexpr float tilt  = 4.5f;      // dB/oitava (só para desenhar, como no REFFREY)
    constexpr float yTop  = 6.f, yBot = -66.f;
    constexpr float fMin  = 20.f, fMax = 22000.f;

    juce::Font ui (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }
    juce::Font mono (float h) { return juce::Font (juce::FontOptions().withName (juce::Font::getDefaultMonospacedFontName()).withHeight (h)); }

    juce::String fmtHz (float f)
    {
        return f < 1000.f ? juce::String ((int) std::lround (f)) + " Hz" : juce::String (f / 1000.f, 1) + " kHz";
    }
    juce::String fmtDb (float d) { return (d > 0.5f ? "+" : "") + juce::String ((int) std::lround (d)) + " dB"; }
}

PlanoBEditor::PlanoBEditor (PlanoBProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    setSize (640, 700);
    pullBuf.resize (4096);

    for (auto* name : { "Sem referencia" }) refBox.addItem (name, 1);
    int id = 2;
    for (auto& r : refs::all()) refBox.addItem (r.name, id++);
    addAndMakeVisible (refBox);
    refAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "reference", refBox);

    holdButton.setClickingTogglesState (true);
    holdButton.setToggleState (proc.hold.load(), juce::dontSendNotification);
    holdButton.onClick = [this] { proc.hold = holdButton.getToggleState(); };
    resetButton.onClick = [this] { analyzer.reset(); results = {}; repaint(); };
    for (auto* b : { &holdButton, &resetButton })
    {
        b->setColour (juce::TextButton::buttonColourId, panel);
        b->setColour (juce::TextButton::buttonOnColourId, accent.withAlpha (0.25f));
        b->setColour (juce::TextButton::textColourOffId, textDim);
        b->setColour (juce::TextButton::textColourOnId, accent);
        addAndMakeVisible (b);
    }
    refBox.setColour (juce::ComboBox::backgroundColourId, panel);
    refBox.setColour (juce::ComboBox::outlineColourId, juce::Colour (0x22ffffff));
    refBox.setColour (juce::ComboBox::textColourId, juce::Colours::white);

    // descarta áudio antigo que ficou na FIFO enquanto a janela estava fechada
    proc.fifo.finishedRead (proc.fifo.getNumReady());
    startTimerHz (24);
}

PlanoBEditor::~PlanoBEditor() { stopTimer(); }

void PlanoBEditor::resized()
{
    auto r = getLocalBounds().reduced (20);
    auto head = r.removeFromTop (46);
    resetButton.setBounds (head.removeFromRight (70).withTrimmedTop (8).withTrimmedBottom (8));
    head.removeFromRight (8);
    holdButton.setBounds (head.removeFromRight (70).withTrimmedTop (8).withTrimmedBottom (8));
    r.removeFromTop (6);
    refBox.setBounds (r.removeFromTop (30));
    r.removeFromTop (12);
    graphArea = r.removeFromTop (300).toFloat();
    r.removeFromTop (12);
    tableArea = r;
}

void PlanoBEditor::timerCallback()
{
    const double sr = proc.sampleRateAtomic.load();
    if (sr != lastSr) { lastSr = sr; analyzer.setSampleRate (sr); }

    int avail = proc.fifo.getNumReady();
    while (avail > 0)
    {
        const int n = juce::jmin (avail, (int) pullBuf.size());
        int s1, z1, s2, z2;
        proc.fifo.prepareToRead (n, s1, z1, s2, z2);
        std::copy (proc.fifoBuf.begin() + s1, proc.fifoBuf.begin() + s1 + z1, pullBuf.begin());
        std::copy (proc.fifoBuf.begin() + s2, proc.fifoBuf.begin() + s2 + z2, pullBuf.begin() + z1);
        proc.fifo.finishedRead (z1 + z2);
        analyzer.push (pullBuf.data(), z1 + z2);
        avail -= z1 + z2;
    }
    analyzer.getResults (results);
    repaint();
}

void PlanoBEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    auto head = getLocalBounds().reduced (20).removeFromTop (46);
    g.setColour (juce::Colours::white);
    g.setFont (ui (28.f, true));
    g.drawText ("PLANO B", head.removeFromLeft (170), juce::Justification::centredLeft);
    g.setColour (textDim);
    g.setFont (ui (13.f));
    g.drawText ("mix reference analyzer", head.withTrimmedRight (160), juce::Justification::centredLeft);

    drawGraph (g, graphArea);
    drawTable (g, tableArea);
}

void PlanoBEditor::drawGraph (juce::Graphics& g, juce::Rectangle<float> area)
{
    g.setColour (panel);
    g.fillRoundedRectangle (area, 10.f);

    auto plot = area.reduced (10.f, 14.f);
    const float logSpan = std::log (fMax / fMin);
    auto xOf = [&] (float f) { return plot.getX() + std::log (juce::jlimit (fMin, fMax, f) / fMin) / logSpan * plot.getWidth(); };
    auto yOf = [&] (float db) { return plot.getY() + (yTop - juce::jlimit (yBot, yTop, db)) / (yTop - yBot) * plot.getHeight(); };

    // grelha
    g.setFont (mono (10.f));
    for (float f : { 20.f, 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f, 20000.f })
    {
        const float x = xOf (f);
        g.setColour (gridCol);
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (textDim.withAlpha (0.7f));
        g.drawText (f >= 1000.f ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (x - 16, area.getBottom() - 14, 32, 12), juce::Justification::centred);
    }

    g.setColour (textDim.withAlpha (0.6f));
    g.drawText ("+4.5 dB/oct tilt", area.reduced (12, 4).withHeight (12), juce::Justification::topRight);

    if (! analyzer.hasData())
    {
        g.setColour (textDim);
        g.setFont (ui (14.f));
        g.drawText ("Toca a mix para analisar...", area, juce::Justification::centred);
        return;
    }

    // espectro
    const auto& spec = analyzer.spectrum();
    const float binHz = analyzer.getBinHz();
    const float loud = analyzer.getLoudestDb();
    auto specDb = [&] (float f0, float f1)
    {
        const float b0 = f0 / binHz, b1 = f1 / binHz;
        int i0 = juce::jlimit (1, Analyzer::numBins - 2, (int) std::floor (b0));
        int i1 = juce::jlimit (i0, Analyzer::numBins - 2, (int) std::floor (b1));
        float p;
        if (i1 == i0)
        {
            const float fr = juce::jlimit (0.f, 1.f, b0 - (float) i0);
            p = spec[(size_t) i0] * (1.f - fr) + spec[(size_t) i0 + 1] * fr;
        }
        else
        {
            p = 0.f;
            for (int i = i0; i <= i1; ++i) p = std::max (p, spec[(size_t) i]);
        }
        const float fc = std::sqrt (f0 * f1);
        return 10.f * std::log10 (p + 1e-12f) - loud + tilt * std::log2 (fc / 1000.f);
    };

    const float nyq = 0.49f * (float) lastSr;
    juce::Path line;
    bool started = false;
    float lastX = plot.getX();
    for (float px = 0.f; px <= plot.getWidth(); px += 2.f)
    {
        const float f0 = fMin * std::exp (px / plot.getWidth() * logSpan);
        const float f1 = fMin * std::exp ((px + 2.f) / plot.getWidth() * logSpan);
        if (f0 > nyq) break;
        const float x = plot.getX() + px, y = yOf (specDb (f0, f1));
        if (! started) { line.startNewSubPath (x, y); started = true; } else line.lineTo (x, y);
        lastX = x;
    }
    if (started)
    {
        juce::Path fill (line);
        fill.lineTo (lastX, plot.getBottom());
        fill.lineTo (plot.getX(), plot.getBottom());
        fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.35f), 0.f, plot.getY(),
                                                 accent.withAlpha (0.02f), 0.f, plot.getBottom(), false));
        g.fillPath (fill);
        g.setColour (accent.withAlpha (0.85f));
        g.strokePath (line, juce::PathStrokeType (1.2f));
    }

    // referência (anéis) e as tuas partes (círculos)
    const int refIdx = proc.apvts.getRawParameterValue ("reference")->load() > 0.5f
                           ? (int) std::lround (proc.apvts.getRawParameterValue ("reference")->load()) - 1 : -1;
    const Reference* ref = (refIdx >= 0 && refIdx < (int) refs::all().size()) ? &refs::all()[(size_t) refIdx] : nullptr;

    for (int i = 0; i < NumParts; ++i)
    {
        juce::Point<float> a, b;
        bool hasA = false, hasB = false;
        if (results[(size_t) i].valid)
        {
            const auto& r = results[(size_t) i];
            a = { xOf (r.freq), yOf (r.relDb + tilt * std::log2 (r.freq / 1000.f)) };
            hasA = true;
        }
        if (ref != nullptr && ref->p[(size_t) i].has)
        {
            const auto& rp = ref->p[(size_t) i];
            const float fc = std::sqrt (rp.f0 * rp.f1);
            b = { xOf (fc), yOf (rp.level + tilt * std::log2 (fc / 1000.f)) };
            hasB = true;
        }
        if (hasA && hasB)
        {
            g.setColour (partCols[i].withAlpha (0.45f));
            g.drawLine (a.x, a.y, b.x, b.y, 1.f);
        }
        if (hasB)
        {
            g.setColour (partCols[i]);
            g.drawEllipse (b.x - 6.f, b.y - 6.f, 12.f, 12.f, 1.6f);
        }
        if (hasA)
        {
            g.setColour (partCols[i]);
            g.fillEllipse (a.x - 4.5f, a.y - 4.5f, 9.f, 9.f);
            g.setFont (ui (11.f, true));
            g.drawText (partNames[i], juce::Rectangle<float> (a.x - 40, a.y - 22, 80, 14), juce::Justification::centred);
        }
    }
}

void PlanoBEditor::drawTable (juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour (panel);
    g.fillRoundedRectangle (area.toFloat(), 10.f);
    auto r = area.reduced (16, 10);

    const int cPart = 0, cYou = 150, cRef = 235, cDelta = 320, cFreq = 400, cRefFreq = 500;
    auto row = r.removeFromTop (22);
    g.setColour (textDim);
    g.setFont (mono (10.f));
    auto head = [&] (int x, const juce::String& t, int w = 90)
    { g.drawText (t, row.getX() + x, row.getY(), w, row.getHeight(), juce::Justification::centredLeft); };
    head (cPart, "PART"); head (cYou, "YOU"); head (cRef, "REF"); head (cDelta, "DIFF");
    head (cFreq, "PEAK FREQ"); head (cRefFreq, "REF FREQ");

    const int refIdx = (int) std::lround (proc.apvts.getRawParameterValue ("reference")->load()) - 1;
    const Reference* ref = (refIdx >= 0 && refIdx < (int) refs::all().size()) ? &refs::all()[(size_t) refIdx] : nullptr;

    float worstAbs = 0.f; int worst = -1; float worstVal = 0.f;

    for (int i = 0; i < NumParts; ++i)
    {
        auto rr = r.removeFromTop (30);
        const auto& res = results[(size_t) i];
        const bool hasRef = ref != nullptr && ref->p[(size_t) i].has;

        g.setColour (partCols[i]);
        g.fillEllipse ((float) rr.getX(), (float) rr.getCentreY() - 4.f, 8.f, 8.f);
        g.setColour (juce::Colours::white);
        g.setFont (ui (14.f));
        g.drawText (partNames[i], rr.getX() + 16, rr.getY(), 110, rr.getHeight(), juce::Justification::centredLeft);

        g.setFont (mono (13.f));
        auto cell = [&] (int x, const juce::String& t, juce::Colour c, int w = 90)
        { g.setColour (c); g.drawText (t, rr.getX() + x, rr.getY(), w, rr.getHeight(), juce::Justification::centredLeft); };

        cell (cYou, res.valid ? fmtDb (res.relDb) : "-", juce::Colours::white);
        cell (cRef, hasRef ? fmtDb (ref->p[(size_t) i].level) : "-", textDim);

        if (res.valid && hasRef)
        {
            const float d = res.relDb - ref->p[(size_t) i].level;
            const auto c = std::abs (d) <= 2.f ? accent : (std::abs (d) <= 5.f ? juce::Colour (0xffffc857) : juce::Colour (0xffff5c6c));
            cell (cDelta, (d > 0.5f ? "+" : "") + juce::String (d, 1), c);
            if (std::abs (d) > worstAbs) { worstAbs = std::abs (d); worst = i; worstVal = d; }
        }
        else cell (cDelta, "-", textDim);

        cell (cFreq, res.valid ? fmtHz (res.freq) : "-", juce::Colours::white);
        cell (cRefFreq, hasRef ? fmtHz (std::sqrt (ref->p[(size_t) i].f0 * ref->p[(size_t) i].f1)) : "-", textDim, 110);

        g.setColour (gridCol);
        g.drawHorizontalLine (rr.getBottom() - 1, (float) rr.getX(), (float) rr.getRight());
    }

    g.setFont (ui (12.f));
    g.setColour (textDim);
    juce::String hint = ref == nullptr ? "Escolhe uma referencia para comparar."
                      : ! analyzer.hasData() ? "Toca a mix (o mais alto do refrao) para medir."
                      : worst < 0 ? "Sem partes comparaveis ainda."
                      : juce::String ("Maior diferenca: ") + partNames[worst] + " "
                            + (worstVal > 0 ? "esta " : "esta ") + juce::String (std::abs (worstVal), 1) + " dB "
                            + (worstVal > 0 ? "acima" : "abaixo") + " da referencia.";
    g.drawText (hint, r.removeFromBottom (18).withTrimmedTop (2), juce::Justification::centredLeft);
}
