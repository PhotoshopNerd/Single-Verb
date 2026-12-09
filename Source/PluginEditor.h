#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "SingleVerbLookAndFeel.h"
#include "TailVisualizer.h"
#include <array>
#include <memory>

class SingleVerbAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       private juce::AudioProcessorValueTreeState::Listener,
                                       private juce::Timer {
public:
    explicit SingleVerbAudioProcessorEditor(SingleVerbAudioProcessor&);
    ~SingleVerbAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    static constexpr int kCollapsedWidth = 468;
    static constexpr int kExpandedWidth  = 864;
    static constexpr int kWindowHeight   = 504;

    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void timerCallback() override;
    void syncDrawerKnobVisuals();
    void updateDrawerVisibility();

    struct HardwareKnob {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    SingleVerbAudioProcessor& audioProcessor;
    SingleVerbLookAndFeel lookAndFeel;
    TailVisualizer visualizer;

    // Main left-panel macro controls
    HardwareKnob spaceKnob;
    HardwareKnob mixKnob;

    // Right-edge vertical Expand / Collapse drawer toggle
    juce::TextButton expandBtn;

    // Drawer controls (revealed when expanded)
    juce::TextButton resetSyncBtn { "SYNC ALL" };
    std::array<std::unique_ptr<HardwareKnob>, SingleVerbAudioProcessor::kNumMacroTargets> drawerKnobs;

    // Smooth drawer width animation
    float currentDrawerFrac = 0.0f;
    float targetDrawerFrac  = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SingleVerbAudioProcessorEditor)
};
