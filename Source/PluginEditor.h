#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Analyzer.h"

class PlanoBEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PlanoBEditor (PlanoBProcessor&);
    ~PlanoBEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void drawGraph (juce::Graphics&, juce::Rectangle<float>);
    void drawTable (juce::Graphics&, juce::Rectangle<int>);

    PlanoBProcessor& proc;
    Analyzer analyzer;
    std::array<PartResult, NumParts> results {};
    std::vector<float> pullBuf;
    double lastSr = 0.0;

    juce::ComboBox refBox;
    juce::Slider sensSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label sensLabel { {}, "SENS" };
    juce::TextButton holdButton { "HOLD" }, resetButton { "RESET" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> refAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sensAttach;

    juce::Rectangle<float> graphArea;
    juce::Rectangle<int> tableArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlanoBEditor)
};
