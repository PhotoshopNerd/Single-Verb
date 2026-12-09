#include "PluginEditor.h"

SingleVerbAudioProcessorEditor::SingleVerbAudioProcessorEditor(SingleVerbAudioProcessor& p)
    : AudioProcessorEditor(&p),
      audioProcessor(p),
      visualizer(p)
{
    setLookAndFeel(&lookAndFeel);
    addAndMakeVisible(visualizer);

    // 1. Primary Macro Knob: Small & Bright -> Large & Dark
    spaceKnob.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    spaceKnob.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 20);
    spaceKnob.slider.textFromValueFunction = [](double v) {
        return juce::String(juce::roundToInt(v * 100.0)) + "%";
    };
    spaceKnob.slider.valueFromTextFunction = [](const juce::String& text) {
        return std::clamp(text.getDoubleValue() / 100.0, 0.0, 1.0);
    };
    spaceKnob.label.setText("SPACE", juce::dontSendNotification);
    spaceKnob.label.setJustificationType(juce::Justification::centred);
    spaceKnob.label.setFont(juce::FontOptions(12.5f, juce::Font::bold));
    addAndMakeVisible(spaceKnob.slider);
    addAndMakeVisible(spaceKnob.label);
    spaceKnob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.apvts, "spaceMacro", spaceKnob.slider);

    // 2. Wet / Dry Mix Knob
    mixKnob.slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    mixKnob.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 78, 20);
    mixKnob.slider.textFromValueFunction = [](double v) {
        return juce::String(juce::roundToInt(v * 100.0)) + "%";
    };
    mixKnob.slider.valueFromTextFunction = [](const juce::String& text) {
        return std::clamp(text.getDoubleValue() / 100.0, 0.0, 1.0);
    };
    mixKnob.label.setText("WET / DRY", juce::dontSendNotification);
    mixKnob.label.setJustificationType(juce::Justification::centred);
    mixKnob.label.setFont(juce::FontOptions(12.5f, juce::Font::bold));
    addAndMakeVisible(mixKnob.slider);
    addAndMakeVisible(mixKnob.label);
    mixKnob.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
        audioProcessor.apvts, "mix", mixKnob.slider);

    // 3. Expand Drawer Button on right edge
    expandBtn.setClickingTogglesState(true);
    expandBtn.getProperties().set("ledColour", "FF4FC3F7");
    expandBtn.onClick = [this] {
        if (auto* param = audioProcessor.apvts.getParameter("drawerOpen"))
            param->setValueNotifyingHost(expandBtn.getToggleState() ? 1.0f : 0.0f);
    };
    addAndMakeVisible(expandBtn);

    // 4. Drawer Reset/Sync Button & 10 Individual Parameter Knobs
    resetSyncBtn.onClick = [this] {
        audioProcessor.resetAllOverridesToMacro();
        syncDrawerKnobVisuals();
    };
    addChildComponent(resetSyncBtn);

    const auto& specs = SingleVerbAudioProcessor::getMacroTargetSpecs();
    for (int i = 0; i < SingleVerbAudioProcessor::kNumMacroTargets; ++i) {
        const auto& s = specs[static_cast<size_t>(i)];
        auto k = std::make_unique<HardwareKnob>();

        k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 64, 15);
        k->slider.setTextValueSuffix(s.suffix);
        k->slider.getProperties().set("compactKnob", true);

        k->label.setText(s.displayName, juce::dontSendNotification);
        k->label.setJustificationType(juce::Justification::centred);
        k->label.setFont(juce::FontOptions(10.0f, juce::Font::bold));

        addChildComponent(k->slider);
        addChildComponent(k->label);

        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
            audioProcessor.apvts, s.paramID, k->slider);

        drawerKnobs[static_cast<size_t>(i)] = std::move(k);
    }

    audioProcessor.apvts.addParameterListener("drawerOpen", this);
    audioProcessor.apvts.addParameterListener("spaceMacro", this);
    for (int i = 0; i < SingleVerbAudioProcessor::kNumMacroTargets; ++i)
        audioProcessor.apvts.addParameterListener(specs[static_cast<size_t>(i)].paramID, this);

    const bool open = audioProcessor.apvts.getRawParameterValue("drawerOpen")->load() > 0.5f;
    expandBtn.setToggleState(open, juce::dontSendNotification);
    expandBtn.setButtonText(open ? "HIDE" : "EDIT");
    currentDrawerFrac = open ? 1.0f : 0.0f;
    targetDrawerFrac  = currentDrawerFrac;

    syncDrawerKnobVisuals();
    updateDrawerVisibility();

    setSize(open ? kExpandedWidth : kCollapsedWidth, kWindowHeight);
    startTimerHz(60);
}

SingleVerbAudioProcessorEditor::~SingleVerbAudioProcessorEditor() {
    stopTimer();
    audioProcessor.apvts.removeParameterListener("drawerOpen", this);
    audioProcessor.apvts.removeParameterListener("spaceMacro", this);
    const auto& specs = SingleVerbAudioProcessor::getMacroTargetSpecs();
    for (int i = 0; i < SingleVerbAudioProcessor::kNumMacroTargets; ++i)
        audioProcessor.apvts.removeParameterListener(specs[static_cast<size_t>(i)].paramID, this);
    setLookAndFeel(nullptr);
}

void SingleVerbAudioProcessorEditor::parameterChanged(const juce::String& parameterID, float newValue) {
    juce::MessageManager::callAsync([safeThis = juce::Component::SafePointer<SingleVerbAudioProcessorEditor>(this),
                                     parameterID, newValue] {
        if (safeThis == nullptr)
            return;

        if (parameterID == "drawerOpen") {
            const bool open = newValue > 0.5f;
            safeThis->expandBtn.setToggleState(open, juce::dontSendNotification);
            safeThis->expandBtn.setButtonText(open ? "HIDE" : "EDIT");
            safeThis->targetDrawerFrac = open ? 1.0f : 0.0f;
            safeThis->updateDrawerVisibility();
        } else {
            safeThis->syncDrawerKnobVisuals();
        }
    });
}

void SingleVerbAudioProcessorEditor::timerCallback() {
    if (std::abs(currentDrawerFrac - targetDrawerFrac) > 0.002f) {
        currentDrawerFrac += (targetDrawerFrac - currentDrawerFrac) * 0.28f;
        if (std::abs(currentDrawerFrac - targetDrawerFrac) <= 0.005f)
            currentDrawerFrac = targetDrawerFrac;

        const int newW = juce::roundToInt(
            static_cast<float>(kCollapsedWidth) +
            currentDrawerFrac * static_cast<float>(kExpandedWidth - kCollapsedWidth));

        if (newW != getWidth())
            setSize(newW, kWindowHeight);
        else
            repaint();
    }
}

void SingleVerbAudioProcessorEditor::syncDrawerKnobVisuals() {
    const float macroVal = audioProcessor.apvts.getRawParameterValue("spaceMacro")->load();
    const auto& specs = SingleVerbAudioProcessor::getMacroTargetSpecs();

    for (int i = 0; i < SingleVerbAudioProcessor::kNumMacroTargets; ++i) {
        auto& k = drawerKnobs[static_cast<size_t>(i)];
        const bool ov = audioProcessor.isParamOverridden(i);
        k->slider.getProperties().set("overridden", ov);

        if (auto* param = audioProcessor.apvts.getParameter(specs[static_cast<size_t>(i)].paramID)) {
            const float macroTarget = SingleVerbAudioProcessor::computeMacroTargetValue(i, macroVal);
            k->slider.getProperties().set("macroTargetPos", param->convertTo0to1(macroTarget));
        }

        k->label.setColour(juce::Label::textColourId,
                           ov ? juce::Colour(0xFF4FC3F7) : juce::Colour(0xFFDCD8D0));
        k->slider.repaint();
    }
}

void SingleVerbAudioProcessorEditor::updateDrawerVisibility() {
    const bool show = (targetDrawerFrac > 0.01f) || (currentDrawerFrac > 0.01f);
    resetSyncBtn.setVisible(show);
    for (auto& k : drawerKnobs) {
        k->slider.setVisible(show);
        k->label.setVisible(show);
    }
}

void SingleVerbAudioProcessorEditor::paint(juce::Graphics& g) {
    const int w = getWidth();
    const int h = getHeight();
    constexpr int cheekW = 24;
    const float plateX = static_cast<float>(cheekW);
    const float plateW = static_cast<float>(w - cheekW * 2);
    const float plateH = static_cast<float>(h);

    // Anodized charcoal-obsidian faceplate base
    juce::ColourGradient plateGrad(juce::Colour(0xFF23262B), 0.0f, 0.0f,
                                   juce::Colour(0xFF101114), 0.0f, plateH, false);
    g.setGradientFill(plateGrad);
    g.fillRect(cheekW, 0, w - cheekW * 2, h);

    // Overhead studio spotlight wash
    {
        const float lightCx = static_cast<float>(kCollapsedWidth) * 0.50f;
        const float lightCy = 26.0f;
        const float lightRadius = static_cast<float>(w) * 0.72f;

        juce::ColourGradient overheadSpot(juce::Colour(0xFFF3F5F8).withAlpha(0.11f),
                                          lightCx, lightCy,
                                          juce::Colour(0xFF101114).withAlpha(0.0f),
                                          lightCx + lightRadius, lightCy + lightRadius * 0.85f,
                                          true);
        overheadSpot.addColour(0.35, juce::Colour(0xFFE6EAF0).withAlpha(0.06f));
        g.setGradientFill(overheadSpot);
        g.fillRect(cheekW, 0, w - cheekW * 2, h);
    }

    g.setColour(juce::Colours::white.withAlpha(0.10f));
    g.drawHorizontalLine(0, plateX, plateX + plateW);

    SingleVerbLookAndFeel::drawWalnutCheeks(g, w, h, cheekW);

    // Vintage brass top trim rule across main unit
    g.setColour(juce::Colour(0xFFD4A44C).withAlpha(0.32f));
    g.drawHorizontalLine(74, 40.0f, static_cast<float>(kCollapsedWidth - 36));
    g.setColour(juce::Colours::white.withAlpha(0.05f));
    g.drawHorizontalLine(75, 40.0f, static_cast<float>(kCollapsedWidth - 36));

    // Upscale Vintage Nameplate
    {
        juce::Font devFont(juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), 10.0f, juce::Font::bold));
        devFont.setExtraKerningFactor(0.26f);
        g.setFont(devFont);
        g.setColour(juce::Colour(0xFFD4A44C));
        g.drawText("REDTAILS AUDIO LAB", 42, 13, 250, 14, juce::Justification::left);
    }
    {
        juce::Font titleFont(juce::FontOptions(juce::Font::getDefaultSerifFontName(), 30.0f, juce::Font::bold));
        titleFont.setExtraKerningFactor(0.10f);
        g.setFont(titleFont);
        g.setColour(juce::Colours::black.withAlpha(0.78f));
        g.drawText("SINGLE-VERB", 43, 30, 290, 36, juce::Justification::left);
        g.setColour(juce::Colour(0xFFF7F2E8));
        g.drawText("SINGLE-VERB", 42, 28, 290, 36, juce::Justification::left);
    }

    // Bezel around Tail Visualizer
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.drawRoundedRectangle(40.0f, 85.0f, 388.0f, 104.0f, 4.0f, 1.5f);
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.drawHorizontalLine(189, 42.0f, 426.0f);

    // Main Control Section Frame
    auto drawSectionBox = [&](int x, int y, int bw, int bh, const juce::String& title, int titleW) {
        g.setColour(juce::Colours::black.withAlpha(0.40f));
        g.drawRoundedRectangle(static_cast<float>(x), static_cast<float>(y) + 1.0f,
                               static_cast<float>(bw), static_cast<float>(bh), 4.0f, 1.0f);

        g.setColour(juce::Colour(0xFF343840));
        g.drawRoundedRectangle(static_cast<float>(x), static_cast<float>(y),
                               static_cast<float>(bw), static_cast<float>(bh), 4.0f, 1.0f);

        g.setColour(juce::Colours::white.withAlpha(0.08f));
        g.drawHorizontalLine(y, static_cast<float>(x + 4), static_cast<float>(x + bw - 4));

        g.setColour(juce::Colour(0xFF191C20));
        g.fillRect(x + 10, y - 7, titleW + 8, 14);
        g.setColour(juce::Colour(0xFFD4A44C).withAlpha(0.88f));
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(title, x + 12, y - 8, titleW + 4, 16, juce::Justification::centred);
    };

    drawSectionBox(40, 212, 388, 266, "MACRO CONTROL", 124);

    // Sub-labels under the Small & Bright -> Large & Dark knob
    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
    g.setColour(juce::Colour(0xFFE5B869).withAlpha(0.82f));
    g.drawText("SMALL & BRIGHT",  46, 438, 102, 14, juce::Justification::left);
    g.setColour(juce::Colour(0xFF8E939D));
    g.drawText("LARGE & DARK",   152, 438, 102, 14, juce::Justification::right);

    // Vertical seam divider between main chassis and expandable parameter drawer
    if (w > kCollapsedWidth + 8) {
        const float seamX = static_cast<float>(kCollapsedWidth - cheekW);
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.fillRect(seamX, 0.0f, 3.0f, plateH);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.drawVerticalLine(static_cast<int>(seamX + 3.0f), 0.0f, plateH);

        // Drawer Section Box
        const int drawerX = kCollapsedWidth - cheekW + 16;
        const int drawerW = (w - cheekW) - drawerX - 14;
        if (drawerW > 60) {
            drawSectionBox(drawerX, 24, drawerW, h - 50, "MACRO ENGINE PARAMETERS", 184);

            // Legend for cyan pick-up indicator
            g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
            g.setColour(juce::Colour(0xFF4FC3F7).withAlpha(0.88f));
            g.drawText("CYAN = MANUAL OVERRIDE (SWEEP SPACE TO PICK UP)",
                       drawerX + 12, h - 46, drawerW - 110, 14, juce::Justification::left);
        }
    }
}

void SingleVerbAudioProcessorEditor::resized() {
    // Left Main Unit Layout
    visualizer.setBounds(41, 86, 386, 102);

    // Expand / Collapse Button on the right side of the main header
    expandBtn.setBounds(368, 26, 60, 34);

    // Two Large Hardware Knobs inside MACRO CONTROL box
    spaceKnob.label.setBounds(58, 232, 184, 18);
    spaceKnob.slider.setBounds(66, 252, 168, 168);

    mixKnob.label.setBounds(258, 248, 152, 18);
    mixKnob.slider.setBounds(268, 270, 132, 132);

    // Right Drawer: 5 columns x 2 rows of compact silver-top knobs
    constexpr int drawerStartX = 468;
    constexpr int drawerStartY = 56;
    constexpr int colW = 72;
    constexpr int rowH = 186;

    for (int i = 0; i < SingleVerbAudioProcessor::kNumMacroTargets; ++i) {
        const int col = i % 5;
        const int row = i / 5;
        const int kx = drawerStartX + col * colW;
        const int ky = drawerStartY + row * rowH;

        drawerKnobs[static_cast<size_t>(i)]->label.setBounds(kx, ky, colW - 4, 15);
        drawerKnobs[static_cast<size_t>(i)]->slider.setBounds(kx + 2, ky + 18, colW - 8, 92);
    }

    resetSyncBtn.setBounds(748, kWindowHeight - 52, 76, 22);
}
