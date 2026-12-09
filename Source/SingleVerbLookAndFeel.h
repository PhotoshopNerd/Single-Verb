#pragma once
#include <JuceHeader.h>
#include <cmath>

class SingleVerbLookAndFeel : public juce::LookAndFeel_V4 {
public:
    SingleVerbLookAndFeel() {
        setColour(juce::Label::textColourId, juce::Colour(0xFFDCD8D0));
        setColour(juce::Slider::textBoxTextColourId,       juce::Colour(0xFFE5B869));
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colour(0xFF0C0D0F));
        setColour(juce::Slider::textBoxOutlineColourId,    juce::Colour(0xFF2D2E32));
    }

    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override {
        const bool isCompact  = static_cast<bool>(slider.getProperties().getWithDefault("compactKnob", false));
        const bool isOverride = static_cast<bool>(slider.getProperties().getWithDefault("overridden", false));

        const auto bounds = juce::Rectangle<float>(static_cast<float>(x), static_cast<float>(y),
                                                   static_cast<float>(width), static_cast<float>(height));
        const float cx = bounds.getCentreX();
        const float cy = bounds.getCentreY();
        const float radius = std::min(bounds.getWidth(), bounds.getHeight()) * (isCompact ? 0.42f : 0.40f);
        const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);

        // Optional macro ghost-target tick when user has manually overridden a parameter
        if (isCompact && isOverride && slider.getProperties().contains("macroTargetPos")) {
            const float ghostPos = static_cast<float>(slider.getProperties()["macroTargetPos"]);
            const float ghostAngle = rotaryStartAngle + ghostPos * (rotaryEndAngle - rotaryStartAngle);
            const float rG1 = radius + 1.5f;
            const float rG2 = radius + 6.5f;
            g.setColour(juce::Colour(0xFF4FC3F7));
            g.drawLine(cx + std::sin(ghostAngle) * rG1,
                       cy - std::cos(ghostAngle) * rG1,
                       cx + std::sin(ghostAngle) * rG2,
                       cy - std::cos(ghostAngle) * rG2,
                       2.2f);
        }

        // Radial dial ticks
        const int numTicks = isCompact ? 9 : 13;
        for (int i = 0; i < numTicks; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(numTicks - 1);
            const float tickAngle = rotaryStartAngle + t * (rotaryEndAngle - rotaryStartAngle);
            const bool isMajor = (i == 0 || i == (numTicks / 2) || i == numTicks - 1);
            const float rInner = radius + (isCompact ? 2.0f : 5.0f);
            const float rOuter = radius + (isCompact ? (isMajor ? 5.2f : 3.5f) : (isMajor ? 11.0f : 7.5f));

            g.setColour(isMajor ? juce::Colour(0xFFF0ECE4) : juce::Colour(0xFF8C9098));
            g.drawLine(cx + std::sin(tickAngle) * rInner,
                       cy - std::cos(tickAngle) * rInner,
                       cx + std::sin(tickAngle) * rOuter,
                       cy - std::cos(tickAngle) * rOuter,
                       isMajor ? (isCompact ? 1.25f : 1.75f) : 1.0f);
        }

        // Overhead studio drop shadow
        const float shOff = isCompact ? 2.0f : 4.0f;
        g.setColour(juce::Colours::black.withAlpha(0.34f));
        g.fillEllipse(cx - radius - 1.0f, cy - radius + shOff, (radius + 1.0f) * 2.0f, (radius + 1.0f) * 2.0f);
        g.setColour(juce::Colours::black.withAlpha(0.65f));
        g.fillEllipse(cx - radius + 1.2f, cy - radius + shOff + 1.5f, radius * 2.0f, radius * 2.0f);

        // Fluted Moog-style dark skirt
        juce::Path skirt;
        constexpr int flutes = 12;
        constexpr int steps = flutes * 8;
        const float fluteBase = isCompact ? 0.965f : 0.94f;
        const float fluteAmp  = isCompact ? 0.035f : 0.06f;
        for (int i = 0; i <= steps; ++i) {
            const float a = angle + (juce::MathConstants<float>::twoPi * static_cast<float>(i)) / static_cast<float>(steps);
            const float fluteR = radius * (fluteBase + fluteAmp * std::cos(static_cast<float>(flutes) * (a - angle)));
            const float px = cx + std::sin(a) * fluteR;
            const float py = cy - std::cos(a) * fluteR;
            if (i == 0) skirt.startNewSubPath(px, py);
            else        skirt.lineTo(px, py);
        }
        skirt.closeSubPath();

        juce::ColourGradient skirtGrad(juce::Colour(0xFF34373D), cx, cy - radius,
                                       juce::Colour(0xFF090A0C), cx, cy + radius, false);
        g.setGradientFill(skirtGrad);
        g.fillPath(skirt);

        juce::ColourGradient skirtRimGrad(isOverride ? juce::Colour(0xFF4FC3F7) : juce::Colour(0xFF666B75), cx, cy - radius,
                                          juce::Colour(0xFF1A1C20), cx, cy + radius, false);
        g.setGradientFill(skirtRimGrad);
        g.strokePath(skirt, juce::PathStrokeType(isCompact ? 0.85f : 1.05f));

        // Recessed dark collar groove
        const float capR = radius * (isCompact ? 0.84f : 0.70f);
        const float collarPad = isCompact ? 0.85f : 1.5f;
        g.setColour(juce::Colour(0xFF0B0C0E));
        g.fillEllipse(cx - capR - collarPad, cy - capR - collarPad, (capR + collarPad) * 2.0f, (capR + collarPad) * 2.0f);

        // Shiny spun-aluminum / silver metallic cap
        {
            juce::Graphics::ScopedSaveState saved(g);
            juce::Path capClip;
            capClip.addEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);
            g.reduceClipRegion(capClip);

            juce::ColourGradient silverBase(juce::Colour(0xFFFAFAFC), cx, cy - capR,
                                            juce::Colour(0xFFD2D6DD), cx, cy + capR, false);
            silverBase.addColour(0.32, juce::Colour(0xFFD6DBE2));
            silverBase.addColour(0.55, juce::Colour(0xFF9398A2));
            silverBase.addColour(0.78, juce::Colour(0xFFB5BAC3));
            g.setGradientFill(silverBase);
            g.fillEllipse(cx - capR, cy - capR, capR * 2.0f, capR * 2.0f);

            juce::Path topSpecular;
            topSpecular.startNewSubPath(cx, cy);
            topSpecular.lineTo(cx - capR * 0.72f, cy - capR * 1.15f);
            topSpecular.lineTo(cx + capR * 0.72f, cy - capR * 1.15f);
            topSpecular.closeSubPath();

            juce::ColourGradient topSpecGrad(juce::Colours::white.withAlpha(0.58f), cx, cy - capR,
                                             juce::Colours::white.withAlpha(0.0f),  cx, cy, false);
            g.setGradientFill(topSpecGrad);
            g.fillPath(topSpecular);

            juce::Path botSpecular;
            botSpecular.startNewSubPath(cx, cy);
            botSpecular.lineTo(cx - capR * 0.65f, cy + capR * 1.15f);
            botSpecular.lineTo(cx + capR * 0.65f, cy + capR * 1.15f);
            botSpecular.closeSubPath();

            juce::ColourGradient botSpecGrad(juce::Colours::white.withAlpha(0.30f), cx, cy + capR,
                                             juce::Colours::white.withAlpha(0.0f),  cx, cy, false);
            g.setGradientFill(botSpecGrad);
            g.fillPath(botSpecular);

            juce::Path leftShade;
            leftShade.startNewSubPath(cx, cy);
            leftShade.lineTo(cx - capR * 1.2f, cy - capR * 0.55f);
            leftShade.lineTo(cx - capR * 1.2f, cy + capR * 0.55f);
            leftShade.closeSubPath();
            g.setColour(juce::Colour(0xFF4B5058).withAlpha(0.24f));
            g.fillPath(leftShade);

            juce::Path rightShade;
            rightShade.startNewSubPath(cx, cy);
            rightShade.lineTo(cx + capR * 1.2f, cy - capR * 0.55f);
            rightShade.lineTo(cx + capR * 1.2f, cy + capR * 0.55f);
            rightShade.closeSubPath();
            g.setColour(juce::Colour(0xFF4B5058).withAlpha(0.24f));
            g.fillPath(rightShade);

            g.setColour(juce::Colours::black.withAlpha(0.07f));
            g.drawEllipse(cx - capR * 0.82f, cy - capR * 0.82f, capR * 1.64f, capR * 1.64f, 0.7f);
            g.drawEllipse(cx - capR * 0.58f, cy - capR * 0.58f, capR * 1.16f, capR * 1.16f, 0.7f);
            g.setColour(juce::Colours::white.withAlpha(0.14f));
            g.drawEllipse(cx - capR * 0.70f, cy - capR * 0.70f, capR * 1.40f, capR * 1.40f, 0.7f);
        }

        juce::ColourGradient capRimGrad(juce::Colours::white.withAlpha(0.88f), cx, cy - capR,
                                        juce::Colour(0xFF52565E).withAlpha(0.85f), cx, cy + capR, false);
        g.setGradientFill(capRimGrad);
        g.drawEllipse(cx - capR + 0.5f, cy - capR + 0.5f, (capR - 0.5f) * 2.0f, (capR - 0.5f) * 2.0f, isCompact ? 1.0f : 1.2f);

        const auto rotTransform = juce::AffineTransform::rotation(angle).translated(cx, cy);

        if (!isCompact) {
            juce::Path skirtPointer;
            skirtPointer.addRoundedRectangle(-1.6f, -radius * 0.96f, 3.2f, radius * 0.25f, 0.9f);
            skirtPointer.applyTransform(rotTransform);
            g.setColour(juce::Colour(0xFFFAF7F0));
            g.fillPath(skirtPointer);
        }

        const float ptrW = isCompact ? 2.2f : 3.0f;
        juce::Path capPointer;
        capPointer.addRoundedRectangle(-ptrW * 0.5f, -capR * 0.92f, ptrW, capR * 0.65f, 0.8f);
        capPointer.applyTransform(rotTransform);
        g.setColour(juce::Colour(0xFF141619));
        g.fillPath(capPointer);
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button,
                              const juce::Colour&, bool isHighlighted, bool isDown) override {
        auto r = button.getLocalBounds().toFloat().reduced(1.0f);
        const bool active = button.getToggleState();

        juce::Colour ledCol = button.getProperties().contains("ledColour")
            ? juce::Colour::fromString(button.getProperties()["ledColour"].toString())
            : juce::Colour(0xFFD4A44C);

        g.setColour(juce::Colour(0xFF0A0B0D));
        g.fillRoundedRectangle(r, 3.0f);

        auto face = r.reduced(1.5f);
        juce::Colour topCol = isDown ? juce::Colour(0xFF1A1C20)
                            : active ? juce::Colour(0xFF2D3137)
                                     : (isHighlighted ? juce::Colour(0xFF272A30) : juce::Colour(0xFF212429));
        juce::Colour botCol = juce::Colour(0xFF131518);

        g.setGradientFill(juce::ColourGradient(topCol, face.getX(), face.getY(),
                                               botCol, face.getX(), face.getBottom(), false));
        g.fillRoundedRectangle(face, 2.5f);

        g.setColour(active ? ledCol.withAlpha(0.70f) : juce::Colour(0xFF363A42));
        g.drawRoundedRectangle(face, 2.5f, 1.0f);

        g.setColour(juce::Colours::white.withAlpha(active ? 0.18f : 0.10f));
        g.drawHorizontalLine(static_cast<int>(face.getY()) + 1, face.getX() + 2.0f, face.getRight() - 2.0f);

        if (button.getClickingTogglesState() || active) {
            auto ledBar = juce::Rectangle<float>(face.getX() + 6.0f, face.getY() + 3.0f,
                                                 face.getWidth() - 12.0f, 3.0f);
            if (active) {
                g.setColour(ledCol.withAlpha(0.32f));
                g.fillRoundedRectangle(ledBar.expanded(2.5f, 2.0f), 2.5f);
                g.setColour(ledCol);
                g.fillRoundedRectangle(ledBar, 1.5f);
            } else {
                g.setColour(juce::Colour(0xFF2C2F34));
                g.fillRoundedRectangle(ledBar, 1.5f);
            }
        }
    }

    void drawButtonText(juce::Graphics& g, juce::TextButton& button, bool, bool) override {
        const bool hasLed = button.getClickingTogglesState() || button.getToggleState();
        auto r = hasLed ? button.getLocalBounds().withTrimmedTop(5) : button.getLocalBounds();
        const bool active = button.getToggleState();
        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.setColour(active ? juce::Colour(0xFFFAF6EE) : juce::Colour(0xFFB4B8C0));
        g.drawFittedText(button.getButtonText(), r, juce::Justification::centred, 1);
    }

    static void drawWalnutCheeks(juce::Graphics& g, int totalW, int totalH, int cheekW) {
        auto drawCheek = [&](int xStart, bool isLeft) {
            auto r = juce::Rectangle<float>(static_cast<float>(xStart), 0.0f,
                                            static_cast<float>(cheekW), static_cast<float>(totalH));

            juce::ColourGradient base(juce::Colour(0xFF5E361A), r.getX(), 0.0f,
                                      juce::Colour(0xFF2E1709), r.getRight(), 0.0f, false);
            if (!isLeft) {
                base = juce::ColourGradient(juce::Colour(0xFF2E1709), r.getX(), 0.0f,
                                            juce::Colour(0xFF5E361A), r.getRight(), 0.0f, false);
            }
            g.setGradientFill(base);
            g.fillRect(r);

            for (int i = 0; i < 14; ++i) {
                const float gx = r.getX() + (static_cast<float>(i) + 0.5f) * (r.getWidth() / 14.0f);
                g.setColour((i % 3 == 0 ? juce::Colour(0xFF1D0D04) : juce::Colour(0xFF7B4824)).withAlpha(0.22f));
                g.drawLine(gx, 0.0f, gx + ((i % 2 == 0) ? 1.5f : -1.5f), static_cast<float>(totalH), 1.4f);
            }

            juce::ColourGradient topLight(juce::Colours::white.withAlpha(0.10f), r.getX(), 0.0f,
                                          juce::Colours::black.withAlpha(0.28f), r.getX(), static_cast<float>(totalH), false);
            g.setGradientFill(topLight);
            g.fillRect(r);

            const float innerEdge = isLeft ? r.getRight() : r.getX();
            g.setColour(juce::Colour(0xFF9C6638).withAlpha(0.55f));
            g.drawLine(isLeft ? innerEdge - 1.0f : innerEdge + 1.0f, 0.0f,
                       isLeft ? innerEdge - 1.0f : innerEdge + 1.0f, static_cast<float>(totalH), 1.5f);

            g.setColour(juce::Colours::black.withAlpha(0.68f));
            g.fillRect(isLeft ? innerEdge : innerEdge - 6.0f, 0.0f, 6.0f, static_cast<float>(totalH));
        };

        drawCheek(0, true);
        drawCheek(totalW - cheekW, false);
    }
};
