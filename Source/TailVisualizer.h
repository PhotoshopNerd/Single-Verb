#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <array>
#include <cmath>

class TailVisualizer : public juce::Component, private juce::Timer {
public:
    explicit TailVisualizer(SingleVerbAudioProcessor& procRef)
        : processor(procRef)
    {
        history.fill(0.0f);
        startTimerHz(60);
    }

    ~TailVisualizer() override { stopTimer(); }

    void paint(juce::Graphics& g) override {
        auto bounds = getLocalBounds().toFloat();

        g.setColour(juce::Colour(0xFF07080A));
        g.fillRoundedRectangle(bounds, 5.0f);

        auto screen = bounds.reduced(3.0f);
        juce::ColourGradient bgGrad(juce::Colour(0xFF101316), screen.getX(), screen.getY(),
                                    juce::Colour(0xFF080A0C), screen.getX(), screen.getBottom(), false);
        g.setGradientFill(bgGrad);
        g.fillRoundedRectangle(screen, 3.5f);

        g.setColour(juce::Colour(0xFFD4A44C).withAlpha(0.08f));
        for (int i = 1; i < 4; ++i) {
            const float gy = screen.getY() + screen.getHeight() * (static_cast<float>(i) / 4.0f);
            g.drawHorizontalLine(static_cast<int>(gy), screen.getX() + 4.0f, screen.getRight() - 4.0f);
        }
        for (int i = 1; i < 6; ++i) {
            const float gx = screen.getX() + screen.getWidth() * (static_cast<float>(i) / 6.0f);
            g.drawVerticalLine(static_cast<int>(gx), screen.getY() + 4.0f, screen.getBottom() - 4.0f);
        }

        auto plot = screen.reduced(8.0f, 10.0f);
        drawTheoreticalEnvelope(g, plot);
        drawLiveTrace(g, plot);
        drawStatusOverlay(g, screen);

        g.setColour(juce::Colour(0xFF33353A));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 5.0f, 1.2f);
    }

private:
    void timerCallback() override {
        float incoming[64];
        const int count = processor.getVisualizerFIFO().popAll(incoming, 64);

        constexpr float kMinDb = -54.0f;
        constexpr float kMaxDb = -3.0f;

        if (count > 0) {
            for (int i = 0; i < count; ++i) {
                const float db = juce::Decibels::gainToDecibels(incoming[i], kMinDb);
                const float v  = std::clamp((db - kMinDb) / (kMaxDb - kMinDb), 0.0f, 1.0f);

                smoothedLevel = (v > smoothedLevel) ? (0.65f * v + 0.35f * smoothedLevel)
                                                    : (0.12f * v + 0.88f * smoothedLevel);
                history[static_cast<size_t>(writePos)] = smoothedLevel;
                writePos = (writePos + 1) % kHistorySize;
            }
        } else {
            smoothedLevel *= 0.88f;
            history[static_cast<size_t>(writePos)] = smoothedLevel;
            writePos = (writePos + 1) % kHistorySize;
        }
        repaint();
    }

    void drawTheoreticalEnvelope(juce::Graphics& g, juce::Rectangle<float> plot) {
        const float preMs = processor.apvts.getRawParameterValue("preDelay")->load();
        const float decay = processor.apvts.getRawParameterValue("decay")->load();
        const float size  = processor.apvts.getRawParameterValue("size")->load();

        const float preFrac = std::clamp(preMs / 250.0f, 0.0f, 1.0f) * 0.16f;
        const float startX  = plot.getX() + plot.getWidth() * preFrac;
        const float tailW   = plot.getRight() - startX;

        juce::Path curve;
        curve.startNewSubPath(startX, plot.getBottom());

        constexpr int kPoints = 96;
        const float effDecay = std::max(0.15f, decay * (0.75f + 0.25f * size));

        for (int i = 0; i <= kPoints; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPoints);
            const float tSec = u * 6.0f;
            const float amp = 0.92f * std::pow(10.0f, -1.8f * tSec / effDecay);

            const float px = startX + u * tailW;
            const float py = plot.getBottom() - amp * plot.getHeight() * 0.84f;
            curve.lineTo(px, py);
        }

        juce::Path fillPath(curve);
        fillPath.lineTo(plot.getRight(), plot.getBottom());
        fillPath.closeSubPath();

        g.setColour(juce::Colour(0xFFD4A44C).withAlpha(0.10f));
        g.fillPath(fillPath);

        g.setColour(juce::Colour(0xFFD4A44C).withAlpha(0.45f));
        g.strokePath(curve, juce::PathStrokeType(1.4f));
    }

    void drawLiveTrace(juce::Graphics& g, juce::Rectangle<float> plot) {
        juce::Path trace;
        for (int i = 0; i < kHistorySize; ++i) {
            const int idx = (writePos + i) % kHistorySize;
            const float normX = static_cast<float>(i) / static_cast<float>(kHistorySize - 1);
            const float val = history[static_cast<size_t>(idx)];
            const float px = plot.getX() + normX * plot.getWidth();
            const float py = plot.getBottom() - val * plot.getHeight() * 0.92f;

            if (i == 0) trace.startNewSubPath(px, py);
            else        trace.lineTo(px, py);
        }

        juce::Path fill(trace);
        fill.lineTo(plot.getRight(), plot.getBottom());
        fill.lineTo(plot.getX(), plot.getBottom());
        fill.closeSubPath();

        juce::ColourGradient glowGrad(juce::Colour(0xFFFFB732).withAlpha(0.38f), plot.getX(), plot.getY(),
                                      juce::Colour(0xFFFF8C00).withAlpha(0.02f), plot.getX(), plot.getBottom(), false);
        g.setGradientFill(glowGrad);
        g.fillPath(fill);

        g.setColour(juce::Colour(0xFFFFA500).withAlpha(0.35f));
        g.strokePath(trace, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(juce::Colour(0xFFFFD67A));
        g.strokePath(trace, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawStatusOverlay(juce::Graphics& g, juce::Rectangle<float> screen) {
        const float macro = processor.apvts.getRawParameterValue("spaceMacro")->load();
        const float decay = processor.apvts.getRawParameterValue("decay")->load();

        juce::String character;
        if (macro < 0.25f)      character = "SMALL & BRIGHT";
        else if (macro < 0.55f) character = "MEDIUM STUDIO";
        else if (macro < 0.80f) character = "LARGE HALL";
        else                    character = "CAVERN & DARK";

        g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
        g.setColour(juce::Colour(0xFFE5B869).withAlpha(0.88f));
        g.drawText(character + "  |  " + juce::String(decay, 2) + "s",
                   screen.reduced(10.0f, 5.0f), juce::Justification::topRight);

        g.setColour(juce::Colour(0xFFE5B869).withAlpha(0.45f));
        g.drawText("FDN 8x8", screen.reduced(10.0f, 5.0f), juce::Justification::topLeft);
    }

    static constexpr int kHistorySize = 140;
    SingleVerbAudioProcessor& processor;
    std::array<float, kHistorySize> history{};
    int writePos = 0;
    float smoothedLevel = 0.0f;
};
