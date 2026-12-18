#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "References.h"

PlanoBProcessor::PlanoBProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout PlanoBProcessor::createLayout()
{
    juce::StringArray names { "Sem referencia" };
    for (auto& r : refs::all()) names.add (r.name);

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "reference", 1 }, "Reference", names, 1));
    layout.add (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "sens", 1 }, "Sensitivity",
        juce::NormalisableRange<float> (0.f, 1.f, 0.01f), 0.5f));
    return layout;
}

void PlanoBProcessor::prepareToPlay (double sr, int)
{
    sampleRateAtomic = sr;
    fifo.reset();
}

bool PlanoBProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && out == l.getMainInputChannelSet();
}

void PlanoBProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;   // o áudio passa intacto (plugin só analisa)

    if (hold.load (std::memory_order_relaxed)) return;

    const int n  = buffer.getNumSamples();
    const int ch = juce::jmin (2, buffer.getNumChannels());
    if (ch == 0 || fifo.getFreeSpace() < n) return;

    int s1, z1, s2, z2;
    fifo.prepareToWrite (n, s1, z1, s2, z2);

    const float g = 1.f / (float) ch;
    auto mono = [&] (int i)
    {
        float s = 0.f;
        for (int c = 0; c < ch; ++c) s += buffer.getReadPointer (c)[i];
        return s * g;
    };

    for (int i = 0; i < z1; ++i) fifoBuf[(size_t) (s1 + i)] = mono (i);
    for (int i = 0; i < z2; ++i) fifoBuf[(size_t) (s2 + i)] = mono (z1 + i);

    fifo.finishedWrite (z1 + z2);
}

juce::AudioProcessorEditor* PlanoBProcessor::createEditor() { return new PlanoBEditor (*this); }

void PlanoBProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}

void PlanoBProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PlanoBProcessor(); }
