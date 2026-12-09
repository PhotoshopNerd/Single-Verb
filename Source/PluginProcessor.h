#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <array>
#include <cmath>
#include "ReverbEngines.h"
#include "VisualizerFIFO.h"

class SingleVerbAudioProcessor : public juce::AudioProcessor,
                                  private juce::AudioProcessorValueTreeState::Listener {
public:
    static constexpr int kNumMacroTargets = 10;

    struct MacroTargetSpec {
        const char* paramID;
        const char* displayName;
        const char* suffix;
        float smallVal;
        float largeVal;
        float curveExponent; // t^exponent interpolation curve
    };

    static const std::array<MacroTargetSpec, kNumMacroTargets>& getMacroTargetSpecs() noexcept {
        static const std::array<MacroTargetSpec, kNumMacroTargets> specs {{
            { "preDelay",  "PRE-DELAY", " ms",     4.0f,    45.0f,  1.85f },
            { "decay",     "DECAY",     " s",      0.35f,    9.50f, 2.35f },
            { "size",      "SIZE",      "x",       0.45f,    1.85f, 1.00f },
            { "diffusion", "DIFFUSION", "",        0.45f,    0.95f, 0.72f },
            { "damping",   "DAMPING",   " Hz", 16000.0f,  1400.0f, 0.42f },
            { "bassDamp",  "BASS DAMP", "",        0.40f,    0.00f, 1.00f },
            { "modRate",   "MOD RATE",  " Hz",     0.95f,    0.45f, 1.00f },
            { "modDepth",  "MOD DEPTH", "",        0.08f,    0.65f, 1.15f },
            { "lowCut",    "LOW CUT",   " Hz",   180.0f,    35.0f, 0.55f },
            { "highCut",   "HIGH CUT",  " Hz", 18000.0f,  3200.0f, 0.52f }
        }};
        return specs;
    }

    static float computeMacroTargetValue(int targetIdx, float macroT) noexcept {
        const auto& specs = getMacroTargetSpecs();
        const auto& s = specs[static_cast<size_t>(std::clamp(targetIdx, 0, kNumMacroTargets - 1))];
        const float t = std::clamp(macroT, 0.0f, 1.0f);
        const float shaped = std::pow(t, s.curveExponent);
        return s.smallVal + (s.largeVal - s.smallVal) * shaped;
    }

    SingleVerbAudioProcessor();
    ~SingleVerbAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    VisualizerFIFO& getVisualizerFIFO() { return visualizerFIFO; }
    bool isParamOverridden(int targetIdx) const noexcept;
    void resetAllOverridesToMacro();

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void parameterChanged(const juce::String& parameterID, float newValue) override;
    void handleMacroSweep(float prevMacro, float newMacro);
    void handleMidiMessages(const juce::MidiBuffer& midiMessages);

    VisualizerFIFO visualizerFIFO;
    ModDelayLine preDelayL, preDelayR;
    PitchFreeDelayTap preDelayTapL, preDelayTapR;
    FDN8Engine fdnEngine;

    juce::SmoothedValue<float> smoothMix;

    // Pick-up / Catch state for the 10 individual parameters inside the drawer
    std::array<std::atomic<bool>, kNumMacroTargets> paramOverridden;
    std::atomic<bool> internalMacroWrite { false };
    float lastMacroValue = 0.35f;

    std::atomic<bool> midiFreezeActive { false };
    double currentSampleRate = 48000.0;
    float hpL = 0.0f, hpR = 0.0f;
    float lpL = 0.0f, lpR = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SingleVerbAudioProcessor)
};
