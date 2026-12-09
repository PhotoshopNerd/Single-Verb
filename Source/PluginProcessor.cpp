#include "PluginProcessor.h"
#include "PluginEditor.h"

SingleVerbAudioProcessor::SingleVerbAudioProcessor()
    : AudioProcessor(BusesProperties()
                     .withInput("Input", juce::AudioChannelSet::stereo(), true)
                     .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "PARAMETERS", createParameterLayout())
{
    for (auto& flag : paramOverridden)
        flag.store(false, std::memory_order_relaxed);

    lastMacroValue = apvts.getRawParameterValue("spaceMacro")->load();

    // Initialize all 10 individual parameters to match the initial Macro position
    internalMacroWrite.store(true, std::memory_order_relaxed);
    const auto& specs = getMacroTargetSpecs();
    for (int i = 0; i < kNumMacroTargets; ++i) {
        if (auto* param = apvts.getParameter(specs[static_cast<size_t>(i)].paramID)) {
            const float targetVal = computeMacroTargetValue(i, lastMacroValue);
            param->setValueNotifyingHost(param->convertTo0to1(targetVal));
        }
    }
    internalMacroWrite.store(false, std::memory_order_relaxed);

    apvts.addParameterListener("spaceMacro", this);
    for (int i = 0; i < kNumMacroTargets; ++i)
        apvts.addParameterListener(specs[static_cast<size_t>(i)].paramID, this);
}

SingleVerbAudioProcessor::~SingleVerbAudioProcessor() {
    apvts.removeParameterListener("spaceMacro", this);
    const auto& specs = getMacroTargetSpecs();
    for (int i = 0; i < kNumMacroTargets; ++i)
        apvts.removeParameterListener(specs[static_cast<size_t>(i)].paramID, this);
}

juce::AudioProcessorValueTreeState::ParameterLayout SingleVerbAudioProcessor::createParameterLayout() {
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    // Primary 2 macro knobs
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "spaceMacro", "Small & Bright -> Large & Dark",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.35f));

    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "mix", "Wet / Dry Mix",
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.35f));

    // Drawer UI state (persisted with DAW project state)
    params.push_back(std::make_unique<juce::AudioParameterBool>(
        "drawerOpen", "Expand Drawer", false));

    // 10 coupled FDN 8x8 & filter parameters driven by the macro knob (with pick-up override)
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "preDelay", "Pre-Delay", juce::NormalisableRange<float>(0.0f, 250.0f, 0.1f, 0.5f), 10.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "decay", "Decay", juce::NormalisableRange<float>(0.15f, 20.0f, 0.01f, 0.4f), 1.15f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "size", "Size", juce::NormalisableRange<float>(0.4f, 2.0f, 0.01f), 0.94f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "diffusion", "Diffusion", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.68f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "damping", "Damping", juce::NormalisableRange<float>(500.0f, 18000.0f, 1.0f, 0.35f), 6600.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "bassDamp", "Bass Damp", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.26f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "modRate", "Mod Rate", juce::NormalisableRange<float>(0.05f, 4.0f, 0.01f, 0.5f), 0.77f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "modDepth", "Mod Depth", juce::NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.25f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "lowCut", "Low Cut", juce::NormalisableRange<float>(20.0f, 1000.0f, 1.0f, 0.4f), 98.0f));
    params.push_back(std::make_unique<juce::AudioParameterFloat>(
        "highCut", "High Cut", juce::NormalisableRange<float>(1000.0f, 20000.0f, 1.0f, 0.4f), 9400.0f));

    return { params.begin(), params.end() };
}

bool SingleVerbAudioProcessor::isParamOverridden(int targetIdx) const noexcept {
    if (targetIdx < 0 || targetIdx >= kNumMacroTargets)
        return false;
    return paramOverridden[static_cast<size_t>(targetIdx)].load(std::memory_order_relaxed);
}

void SingleVerbAudioProcessor::resetAllOverridesToMacro() {
    const float macroVal = apvts.getRawParameterValue("spaceMacro")->load();
    const auto& specs = getMacroTargetSpecs();

    internalMacroWrite.store(true, std::memory_order_relaxed);
    for (int i = 0; i < kNumMacroTargets; ++i) {
        paramOverridden[static_cast<size_t>(i)].store(false, std::memory_order_relaxed);
        if (auto* param = apvts.getParameter(specs[static_cast<size_t>(i)].paramID)) {
            const float targetVal = computeMacroTargetValue(i, macroVal);
            param->setValueNotifyingHost(param->convertTo0to1(targetVal));
        }
    }
    internalMacroWrite.store(false, std::memory_order_relaxed);
}

void SingleVerbAudioProcessor::parameterChanged(const juce::String& parameterID, float newValue) {
    if (parameterID == "spaceMacro") {
        const float prev = lastMacroValue;
        lastMacroValue = newValue;
        handleMacroSweep(prev, newValue);
        return;
    }

    // Ignore parameter callbacks triggered by the macro knob itself
    if (internalMacroWrite.load(std::memory_order_relaxed))
        return;

    // User manually adjusted an individual parameter in the drawer -> latch override until picked up
    const auto& specs = getMacroTargetSpecs();
    for (int i = 0; i < kNumMacroTargets; ++i) {
        if (parameterID == specs[static_cast<size_t>(i)].paramID) {
            paramOverridden[static_cast<size_t>(i)].store(true, std::memory_order_relaxed);
            break;
        }
    }
}

void SingleVerbAudioProcessor::handleMacroSweep(float prevMacro, float newMacro) {
    const auto& specs = getMacroTargetSpecs();
    internalMacroWrite.store(true, std::memory_order_relaxed);

    for (int i = 0; i < kNumMacroTargets; ++i) {
        auto* param = apvts.getParameter(specs[static_cast<size_t>(i)].paramID);
        if (param == nullptr)
            continue;

        const float prevCurveVal = computeMacroTargetValue(i, prevMacro);
        const float newCurveVal  = computeMacroTargetValue(i, newMacro);

        if (paramOverridden[static_cast<size_t>(i)].load(std::memory_order_relaxed)) {
            const float curActual = apvts.getRawParameterValue(specs[static_cast<size_t>(i)].paramID)->load();

            // Check if the macro curve crossed or entered the capture tolerance window of the user's manual value
            const float normPrev = param->convertTo0to1(prevCurveVal);
            const float normNew  = param->convertTo0to1(newCurveVal);
            const float normCur  = param->convertTo0to1(curActual);

            constexpr float kPickupTol = 0.018f;
            const bool crossed = ((normPrev <= normCur && normNew >= normCur) ||
                                  (normPrev >= normCur && normNew <= normCur));
            const bool withinTol = std::abs(normNew - normCur) <= kPickupTol;

            if (crossed || withinTol) {
                paramOverridden[static_cast<size_t>(i)].store(false, std::memory_order_relaxed);
                param->setValueNotifyingHost(normNew);
            }
        } else {
            param->setValueNotifyingHost(param->convertTo0to1(newCurveVal));
        }
    }

    internalMacroWrite.store(false, std::memory_order_relaxed);
}

bool SingleVerbAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo())
        return false;
    const auto& in = layouts.getMainInputChannelSet();
    return in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void SingleVerbAudioProcessor::prepareToPlay(double sampleRate, int) {
    currentSampleRate = sampleRate;
    preDelayL.prepare(static_cast<int>(sampleRate * 0.30));
    preDelayR.prepare(static_cast<int>(sampleRate * 0.30));

    const float initPreSamp = apvts.getRawParameterValue("preDelay")->load() * 0.001f * static_cast<float>(sampleRate);
    preDelayTapL.prepare(sampleRate, 35.0f);
    preDelayTapR.prepare(sampleRate, 35.0f);
    preDelayTapL.reset(initPreSamp);
    preDelayTapR.reset(initPreSamp);

    fdnEngine.prepare(sampleRate);

    smoothMix.reset(sampleRate, 0.020);
    smoothMix.setCurrentAndTargetValue(apvts.getRawParameterValue("mix")->load());

    hpL = hpR = lpL = lpR = 0.0f;
}

void SingleVerbAudioProcessor::handleMidiMessages(const juce::MidiBuffer& midiMessages) {
    auto setNormalizedParam = [this](const juce::String& paramID, int ccValue) {
        if (auto* param = apvts.getParameter(paramID)) {
            const float normVal = juce::jlimit(0.0f, 1.0f, static_cast<float>(ccValue) / 127.0f);
            param->setValueNotifyingHost(normVal);
        }
    };

    for (const auto metadata : midiMessages) {
        const auto msg = metadata.getMessage();
        if (msg.isController()) {
            const int cc  = msg.getControllerNumber();
            const int val = msg.getControllerValue();
            switch (cc) {
                case 1:  setNormalizedParam("spaceMacro", val); break;
                case 64: midiFreezeActive.store(val >= 64, std::memory_order_relaxed); break;
                case 91: setNormalizedParam("mix",        val); break;
                default: break;
            }
        }
    }
}

void SingleVerbAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;

    if (!midiMessages.isEmpty()) {
        handleMidiMessages(midiMessages);
        midiMessages.clear();
    }

    const int numSamples = buffer.getNumSamples();
    const int numIn  = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();

    for (int ch = 2; ch < numOut; ++ch)
        buffer.clear(ch, 0, numSamples);

    if (buffer.getNumChannels() < 2 || numSamples == 0)
        return;

    const bool freeze = midiFreezeActive.load(std::memory_order_relaxed);

    ReverbParams p;
    p.engine    = 0;
    p.subMode   = 1; // Chamber base scale (0.85x) so Size 0.45x..1.85x covers tight room to huge hall
    p.era       = 2; // Clean Modern 24-bit colorless path
    p.preDelay  = apvts.getRawParameterValue("preDelay")->load();
    p.decay     = freeze ? 20.0f : apvts.getRawParameterValue("decay")->load();
    p.size      = apvts.getRawParameterValue("size")->load();
    p.diffusion = apvts.getRawParameterValue("diffusion")->load();
    p.damping   = apvts.getRawParameterValue("damping")->load();
    p.bassDamp  = apvts.getRawParameterValue("bassDamp")->load();
    p.modRate   = apvts.getRawParameterValue("modRate")->load();
    p.modDepth  = apvts.getRawParameterValue("modDepth")->load();

    fdnEngine.updateBlock(p);

    const float lowCut  = apvts.getRawParameterValue("lowCut")->load();
    const float highCut = apvts.getRawParameterValue("highCut")->load();
    const float srF     = static_cast<float>(currentSampleRate);

    const float targetPreSamp = p.preDelay * 0.001f * srF;
    preDelayTapL.setTarget(targetPreSamp);
    preDelayTapR.setTarget(targetPreSamp);

    smoothMix.setTargetValue(apvts.getRawParameterValue("mix")->load());

    const float hpCoeff    = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * lowCut / srF);
    const float lpCoeff    = std::exp(-juce::MathConstants<float>::twoPi * highCut / srF);
    const float oneMinusLp = 1.0f - lpCoeff;

    float* chL = buffer.getWritePointer(0);
    float* chR = buffer.getWritePointer(1);
    float wetPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i) {
        const float dryL = chL[i];
        const float dryR = (numIn > 1) ? chR[i] : dryL;

        preDelayL.push(dryL);
        preDelayR.push(dryR);
        const float inL = preDelayTapL.read(preDelayL);
        const float inR = preDelayTapR.read(preDelayR);

        float wetL = 0.0f, wetR = 0.0f;
        fdnEngine.processSample(inL, inR, wetL, wetR);

        // Wet Low-Cut & High-Cut
        hpL += hpCoeff * (wetL - hpL);
        hpR += hpCoeff * (wetR - hpR);
        wetL -= hpL;
        wetR -= hpR;

        lpL = wetL * oneMinusLp + lpL * lpCoeff;
        lpR = wetR * oneMinusLp + lpR * lpCoeff;
        wetL = lpL;
        wetR = lpR;

        wetPeak = std::max(wetPeak, std::max(std::abs(wetL), std::abs(wetR)));

        const float m = smoothMix.getNextValue();
        const float dryGain = std::cos(m * juce::MathConstants<float>::halfPi);
        const float wetGain = std::sin(m * juce::MathConstants<float>::halfPi);

        chL[i] = dryL * dryGain + wetL * wetGain;
        chR[i] = dryR * dryGain + wetR * wetGain;
    }

    visualizerFIFO.push(wetPeak);
}

void SingleVerbAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());

    juce::String mask;
    for (int i = 0; i < kNumMacroTargets; ++i)
        mask += paramOverridden[static_cast<size_t>(i)].load(std::memory_order_relaxed) ? "1" : "0";
    xml->setAttribute("overrideMask", mask);

    copyXmlToBinary(*xml, destData);
}

void SingleVerbAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    std::unique_ptr<juce::XmlElement> xml(getXmlFromBinary(data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName(apvts.state.getType())) {
        internalMacroWrite.store(true, std::memory_order_relaxed);
        apvts.replaceState(juce::ValueTree::fromXml(*xml));
        lastMacroValue = apvts.getRawParameterValue("spaceMacro")->load();

        const auto mask = xml->getStringAttribute("overrideMask", {});
        for (int i = 0; i < kNumMacroTargets; ++i) {
            const bool ov = (i < mask.length() && mask[i] == '1');
            paramOverridden[static_cast<size_t>(i)].store(ov, std::memory_order_relaxed);
        }
        internalMacroWrite.store(false, std::memory_order_relaxed);
    }
}

juce::AudioProcessorEditor* SingleVerbAudioProcessor::createEditor() {
    return new SingleVerbAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new SingleVerbAudioProcessor();
}
