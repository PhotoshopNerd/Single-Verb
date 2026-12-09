#pragma once
#include <JuceHeader.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>

struct ReverbParams {
    int engine      = 0;
    int subMode     = 1;
    int era         = 2;
    float preDelay  = 18.0f;
    float decay     = 2.2f;
    float size      = 1.0f;
    float diffusion = 0.78f;
    float damping   = 6000.0f;
    float bassDamp  = 0.15f;
    float modRate   = 0.65f;
    float modDepth  = 0.30f;
};

// =========================================================================
// Modulated Delay Line with 4-Point, 3rd-Order Hermite Interpolation
// =========================================================================
class ModDelayLine {
public:
    void prepare(int maxSamples) {
        int sz = 1;
        while (sz < maxSamples + 64) sz <<= 1;
        buffer.assign(static_cast<size_t>(sz), 0.0f);
        bufSizeF = static_cast<float>(sz);
        mask = sz - 1;
        maxDelayF = static_cast<float>(sz - 4);
        writePos = 0;
    }

    void reset() {
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        writePos = 0;
    }

    inline void push(float x) noexcept {
        buffer[static_cast<size_t>(writePos)] = x;
        writePos = (writePos + 1) & mask;
    }

    inline float read(float delaySamples) const noexcept {
        const float d = std::clamp(delaySamples, 2.0f, maxDelayF);
        float readPos = static_cast<float>(writePos) - d;
        if (readPos < 0.0f) readPos += bufSizeF;

        const int i1 = static_cast<int>(readPos) & mask;
        const float frac = readPos - static_cast<float>(static_cast<int>(readPos));

        const int i0 = (i1 - 1) & mask;
        const int i2 = (i1 + 1) & mask;
        const int i3 = (i1 + 2) & mask;

        const float y0 = buffer[static_cast<size_t>(i0)];
        const float y1 = buffer[static_cast<size_t>(i1)];
        const float y2 = buffer[static_cast<size_t>(i2)];
        const float y3 = buffer[static_cast<size_t>(i3)];

        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);

        return ((c3 * frac + c2) * frac + c1) * frac + c0;
    }

    inline float readInt(int delaySamples) const noexcept {
        const int d = std::clamp(delaySamples, 1, mask - 1);
        return buffer[static_cast<size_t>((writePos - d) & mask)];
    }

private:
    std::vector<float> buffer;
    float bufSizeF = 1.0f;
    float maxDelayF = 1.0f;
    int mask = 0;
    int writePos = 0;
};

// =========================================================================
// Pitch-Free Dual-Tap Crossfading Delay Reader
// Eliminates Doppler pitch-shifting when sweeping Size or Pre-Delay by
// keeping both read taps stationary during a raised-cosine crossfade.
// =========================================================================
class PitchFreeDelayTap {
public:
    void prepare(double sr, float fadeMs = 42.0f) noexcept {
        fadeInc = 1.0f / std::max(1.0f, fadeMs * 0.001f * static_cast<float>(sr));
        reset(2.0f);
    }

    void reset(float initialDelaySamp) noexcept {
        const float d = std::max(2.0f, initialDelaySamp);
        delayA = d;
        delayB = d;
        targetDelay = d;
        fadePos = 0.0f;
        fading = false;
    }

    inline void setTarget(float newTargetSamp) noexcept {
        targetDelay = std::max(2.0f, newTargetSamp);
    }

    inline float read(const ModDelayLine& line, float modOffset = 0.0f) noexcept {
        if (!fading) {
            if (std::abs(targetDelay - delayA) > 0.5f) {
                delayB = targetDelay;
                fadePos = 0.0f;
                fading = true;
            } else {
                return line.read(delayA + modOffset);
            }
        }

        const float a = line.read(delayA + modOffset);
        const float b = line.read(delayB + modOffset);

        // Raised-cosine (Hann) crossfade: smooth amplitude, zero Doppler pitch shift
        const float wB = 0.5f - 0.5f * std::cos(fadePos * juce::MathConstants<float>::pi);
        const float wA = 1.0f - wB;
        const float out = a * wA + b * wB;

        fadePos += fadeInc;
        if (fadePos >= 1.0f) {
            delayA = delayB;
            fadePos = 0.0f;
            fading = false;
        }
        return out;
    }

private:
    float delayA = 2.0f;
    float delayB = 2.0f;
    float targetDelay = 2.0f;
    float fadePos = 0.0f;
    float fadeInc = 0.0005f;
    bool fading = false;
};

// =========================================================================
// True Stereo 4-Stage Cascaded All-Pass Input Diffuser
// =========================================================================
class StereoInputDiffuser {
public:
    void prepare(double sr) {
        sampleRate = static_cast<float>(sr);
        static constexpr float baseMsL[4] = { 4.77f, 3.59f, 12.73f, 9.31f };
        static constexpr float baseMsR[4] = { 5.13f, 3.89f, 13.21f, 9.77f };

        for (int i = 0; i < 4; ++i) {
            const auto ui = static_cast<size_t>(i);
            diffL[ui].prepare(static_cast<int>(sr * 0.03));
            diffR[ui].prepare(static_cast<int>(sr * 0.03));
            sampL[ui] = baseMsL[i] * 0.001f * sampleRate;
            sampR[ui] = baseMsR[i] * 0.001f * sampleRate;
        }
        reset();
    }

    void reset() {
        for (int i = 0; i < 4; ++i) {
            diffL[static_cast<size_t>(i)].reset();
            diffR[static_cast<size_t>(i)].reset();
        }
    }

    void setDiffusion(float diffusionParam, float minG = 0.15f, float maxG1 = 0.75f, float maxG2 = 0.625f) noexcept {
        const float d = std::clamp(diffusionParam, 0.0f, 1.0f);
        g1 = minG + (maxG1 - minG) * d;
        g2 = (minG * 0.85f) + (maxG2 - minG * 0.85f) * d;
    }

    inline void process(float inL, float inR, float& outL, float& outR) noexcept {
        float xL = inL;
        float xR = inR;

        for (int i = 0; i < 4; ++i) {
            const auto ui = static_cast<size_t>(i);
            const float g = (i < 2) ? g1 : g2;

            const float dL = diffL[ui].read(sampL[ui]);
            const float vL = xL - g * dL;
            diffL[ui].push(vL);
            xL = dL + g * vL;

            const float dR = diffR[ui].read(sampR[ui]);
            const float vR = xR - g * dR;
            diffR[ui].push(vR);
            xR = dR + g * vR;
        }

        outL = xL;
        outR = xR;
    }

private:
    float sampleRate = 48000.0f;
    std::array<ModDelayLine, 4> diffL;
    std::array<ModDelayLine, 4> diffR;
    std::array<float, 4> sampL{};
    std::array<float, 4> sampR{};
    float g1 = 0.68f;
    float g2 = 0.56f;
};

// =========================================================================
// Modernized Colorless 8x8 Paraunitary FDN Engine
// =========================================================================
class FDN8Engine {
public:
    static constexpr int kVelvetTaps = 8;

    void prepare(double sr) {
        sampleRate = static_cast<float>(sr);
        inDiff.prepare(sr);
        vnDelayL.prepare(static_cast<int>(sr * 0.03));
        vnDelayR.prepare(static_cast<int>(sr * 0.03));

        static constexpr float vnMsL[kVelvetTaps] = { 0.83f, 2.71f, 4.63f, 6.89f, 8.93f, 11.17f, 13.29f, 15.11f };
        static constexpr float vnMsR[kVelvetTaps] = { 1.19f, 3.13f, 5.09f, 7.27f, 9.41f, 11.63f, 13.73f, 15.59f };
        static constexpr float vnSignL[kVelvetTaps] = {  1.0f, -1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f, -1.0f };
        static constexpr float vnSignR[kVelvetTaps] = {  1.0f,  1.0f, -1.0f, -1.0f, -1.0f, -1.0f,  1.0f,  1.0f };
        constexpr float invSqrt8 = 0.35355339f;

        for (int t = 0; t < kVelvetTaps; ++t) {
            const auto ut = static_cast<size_t>(t);
            vnSampL[ut]   = vnMsL[t] * 0.001f * sampleRate;
            vnSampR[ut]   = vnMsR[t] * 0.001f * sampleRate;
            vnWeightL[ut] = vnSignL[t] * invSqrt8;
            vnWeightR[ut] = vnSignR[t] * invSqrt8;
        }

        static constexpr float baseMs[8] = { 29.7f, 37.1f, 41.3f, 43.7f, 53.1f, 59.3f, 67.7f, 73.9f };
        static constexpr float scatMs[8] = { 0.53f, 0.89f, 1.27f, 1.63f, 2.11f, 2.57f, 3.07f, 3.53f };
        // Slightly staggered crossfade durations per line for seamless, pitch-free size morphing
        static constexpr float fadeMs[8] = { 36.0f, 41.0f, 45.0f, 38.0f, 49.0f, 43.0f, 53.0f, 47.0f };

        for (int i = 0; i < 8; ++i) {
            const auto ui = static_cast<size_t>(i);
            delays[ui].prepare(static_cast<int>(sr * 0.30));
            scatDelays[ui].prepare(static_cast<int>(sr * 0.01));
            baseDelaySamp[ui] = baseMs[i] * 0.001f * sampleRate;
            scatDelaySamp[ui] = scatMs[i] * 0.001f * sampleRate;
            delayTaps[ui].prepare(sr, fadeMs[i]);
            delayTaps[ui].reset(baseDelaySamp[ui] * targetScale);

            const float ph = static_cast<float>(i) * (juce::MathConstants<float>::twoPi / 8.0f);
            lfoSin[ui] = std::sin(ph);
            lfoCos[ui] = std::cos(ph);
        }

        for (int k = 0; k < 4; ++k) {
            const auto uk = static_cast<size_t>(k);
            const float ph = static_cast<float>(k) * (juce::MathConstants<float>::twoPi * 0.25f) + 0.37f;
            rotLfoSin[uk] = std::sin(ph);
            rotLfoCos[uk] = std::cos(ph);
        }

        bassLpCoeff = 1.0f - std::exp(-juce::MathConstants<float>::twoPi * 250.0f / sampleRate);
        reset();
    }

    void reset() {
        inDiff.reset();
        vnDelayL.reset();
        vnDelayR.reset();
        for (int i = 0; i < 8; ++i) {
            const auto ui = static_cast<size_t>(i);
            delays[ui].reset();
            scatDelays[ui].reset();
            delayTaps[ui].reset(baseDelaySamp[ui] * targetScale);
            lpState[ui] = 0.0f;
            bassState[ui] = 0.0f;
        }
    }

    void updateBlock(const ReverbParams& p) noexcept {
        static constexpr float baseMs[8]    = { 29.7f, 37.1f, 41.3f, 43.7f, 53.1f, 59.3f, 67.7f, 73.9f };
        static constexpr float scatMs[8]    = {  0.53f, 0.89f, 1.27f, 1.63f, 2.11f, 2.57f, 3.07f, 3.53f };
        static constexpr float modeScale[4] = { 0.62f, 0.85f, 1.15f, 1.55f };

        const float diff = std::clamp(p.diffusion, 0.0f, 1.0f);
        targetScale = modeScale[std::clamp(p.subMode, 0, 3)] * std::clamp(p.size, 0.4f, 2.0f);

        inDiff.setDiffusion(diff, 0.12f, 0.68f, 0.56f);

        const float vnAngle = diff * (juce::MathConstants<float>::halfPi * 0.65f);
        vnDryGain = std::cos(vnAngle);
        vnWetGain = std::sin(vnAngle);

        const float safeDecay = std::max(0.15f, p.decay);
        const float clampedDamp = std::clamp(p.damping, 500.0f, 18000.0f);
        const float normDamp = std::clamp((std::log(clampedDamp) - std::log(500.0f))
                                        / (std::log(18000.0f) - std::log(500.0f)), 0.0f, 1.0f);
        const float tHiRatio = 0.12f + 0.80f * std::pow(normDamp, 1.35f);
        const float tHi = std::max(0.08f, safeDecay * tHiRatio);
        const float tLo = std::max(0.08f, safeDecay / (1.0f + 4.5f * std::clamp(p.bassDamp, 0.0f, 1.0f)));

        dampCoeff = std::exp(-juce::MathConstants<float>::twoPi * clampedDamp / sampleRate);
        oneMinusDamp = 1.0f - dampCoeff;
        const float lNyq = (1.0f - dampCoeff) / (1.0f + dampCoeff);
        const float invOneMinusLnyq = 1.0f / std::max(1e-5f, 1.0f - lNyq);

        modSamp = p.modDepth * 0.0018f * sampleRate;
        rotModDepth = p.modDepth * 0.35f;
        rotDiffScale = 0.30f + 0.70f * diff;

        const float baseInc = juce::MathConstants<float>::twoPi * p.modRate / sampleRate;

        float avgFb = 0.0f;
        for (int i = 0; i < 8; ++i) {
            const auto ui = static_cast<size_t>(i);
            baseDelaySamp[ui] = baseMs[i] * 0.001f * sampleRate;
            delayTaps[ui].setTarget(baseDelaySamp[ui] * targetScale);

            const float totalSec = (baseMs[i] * targetScale + scatMs[i]) * 0.001f;
            const float gMid = std::clamp(std::pow(10.0f, -3.0f * totalSec / safeDecay), 0.1f, 0.992f);
            const float gHi  = std::clamp(std::pow(10.0f, -3.0f * totalSec / tHi), 0.02f, gMid);
            const float gLo  = std::clamp(std::pow(10.0f, -3.0f * totalSec / tLo), 0.02f, gMid);

            fbGain[ui]    = gMid;
            hiAlpha[ui]   = std::clamp((1.0f - (gHi / gMid)) * invOneMinusLnyq, 0.0f, 1.0f);
            bassBeta[ui]  = std::clamp(1.0f - (gLo / gMid), 0.0f, 0.92f);
            avgFb += gMid;

            const float inc = baseInc * (0.85f + 0.04f * static_cast<float>(i));
            lfoCosInc[ui] = std::cos(inc);
            lfoSinInc[ui] = std::sin(inc);

            const float magSq = lfoSin[ui] * lfoSin[ui] + lfoCos[ui] * lfoCos[ui];
            if (magSq > 0.0001f) {
                const float invMag = 1.0f / std::sqrt(magSq);
                lfoSin[ui] *= invMag;
                lfoCos[ui] *= invMag;
            }
        }

        static constexpr float rotRatios[4] = { 0.41f, 0.67f, 0.89f, 1.13f };
        for (int k = 0; k < 4; ++k) {
            const auto uk = static_cast<size_t>(k);
            const float rInc = baseInc * rotRatios[k];
            rotCosInc[uk] = std::cos(rInc);
            rotSinInc[uk] = std::sin(rInc);

            const float magSq = rotLfoSin[uk] * rotLfoSin[uk] + rotLfoCos[uk] * rotLfoCos[uk];
            if (magSq > 0.0001f) {
                const float invMag = 1.0f / std::sqrt(magSq);
                rotLfoSin[uk] *= invMag;
                rotLfoCos[uk] *= invMag;
            }
        }

        avgFb *= 0.125f;
        const float decayComp = std::clamp(std::sqrt(std::max(0.01f, 1.0f - avgFb * avgFb)), 0.15f, 1.0f);
        inGain = (0.35f + 0.25f * diff) * decayComp;
    }

    inline void processSample(float inL, float inR, float& outL, float& outR) noexcept {
        float diffL = 0.0f, diffR = 0.0f;
        inDiff.process(inL, inR, diffL, diffR);

        vnDelayL.push(diffL);
        vnDelayR.push(diffR);
        float vnL = 0.0f, vnR = 0.0f;
        for (int t = 0; t < kVelvetTaps; ++t) {
            const auto ut = static_cast<size_t>(t);
            vnL += vnDelayL.read(vnSampL[ut]) * vnWeightL[ut];
            vnR += vnDelayR.read(vnSampR[ut]) * vnWeightR[ut];
        }
        const float feedL = diffL * vnDryGain + vnL * vnWetGain;
        const float feedR = diffR * vnDryGain + vnR * vnWetGain;

        float x[8];
        for (int i = 0; i < 8; ++i) {
            const auto ui = static_cast<size_t>(i);
            const float newSin = lfoSin[ui] * lfoCosInc[ui] + lfoCos[ui] * lfoSinInc[ui];
            const float newCos = lfoCos[ui] * lfoCosInc[ui] - lfoSin[ui] * lfoSinInc[ui];
            lfoSin[ui] = newSin;
            lfoCos[ui] = newCos;

            // Pitch-free dual-tap crossfading read (zero Doppler shift on Size sweep)
            float tap = delayTaps[ui].read(delays[ui], newSin * modSamp);

            lpState[ui] = tap * oneMinusDamp + lpState[ui] * dampCoeff;
            tap -= hiAlpha[ui] * (tap - lpState[ui]);

            bassState[ui] += bassLpCoeff * (tap - bassState[ui]);
            tap -= bassBeta[ui] * bassState[ui];

            x[i] = tap * fbGain[ui];
        }

        // Colorless unit-norm orthogonal L/R output vectors
        constexpr float invSqrt8 = 0.35355339f;
        outL = invSqrt8 * (x[0] - x[1] + x[2] - x[3] + x[4] - x[5] + x[6] - x[7]);
        outR = invSqrt8 * (x[0] + x[1] - x[2] - x[3] + x[4] + x[5] - x[6] - x[7]);

        // Stage 1: Fast Walsh-Hadamard 8x8 Orthogonal Mixing
        constexpr float invSqrt2 = 0.70710678f;
        for (int i = 0; i < 8; i += 2) {
            const float a = x[i], b = x[i + 1];
            x[i]     = (a + b) * invSqrt2;
            x[i + 1] = (a - b) * invSqrt2;
        }
        for (int i = 0; i < 8; i += 4) {
            for (int j = 0; j < 2; ++j) {
                const float a = x[i + j], b = x[i + j + 2];
                x[i + j]     = (a + b) * invSqrt2;
                x[i + j + 2] = (a - b) * invSqrt2;
            }
        }
        for (int j = 0; j < 4; ++j) {
            const float a = x[j], b = x[j + 4];
            x[j]     = (a + b) * invSqrt2;
            x[j + 4] = (a - b) * invSqrt2;
        }

        // Stage 2: Paraunitary Prime Scattering Delays + Orthogonal Givens Rotations
        for (int i = 0; i < 8; ++i) {
            const auto ui = static_cast<size_t>(i);
            scatDelays[ui].push(x[i]);
            x[i] = scatDelays[ui].read(scatDelaySamp[ui]);
        }

        static constexpr int pairA[4] = { 0, 1, 2, 3 };
        static constexpr int pairB[4] = { 5, 6, 7, 4 };
        static constexpr float baseAngles[4] = { 0.42f, -0.57f, 0.31f, -0.49f };

        for (int k = 0; k < 4; ++k) {
            const auto uk = static_cast<size_t>(k);
            const float rSin = rotLfoSin[uk] * rotCosInc[uk] + rotLfoCos[uk] * rotSinInc[uk];
            const float rCos = rotLfoCos[uk] * rotCosInc[uk] - rotLfoSin[uk] * rotSinInc[uk];
            rotLfoSin[uk] = rSin;
            rotLfoCos[uk] = rCos;

            const float theta = baseAngles[k] * rotDiffScale + rSin * rotModDepth;
            const float c = std::cos(theta);
            const float s = std::sin(theta);

            const int ia = pairA[k];
            const int ib = pairB[k];
            const float va = x[ia];
            const float vb = x[ib];
            x[ia] = c * va - s * vb;
            x[ib] = s * va + c * vb;
        }

        // Colorless orthogonal stereo input injection
        const float inA = (feedL + feedR) * (0.5f * inGain);
        const float inB = (feedL - feedR) * (0.5f * inGain);
        constexpr float gIn = 0.5f;

        delays[0].push(x[0] + inA * gIn);
        delays[1].push(x[1] + inB * gIn);
        delays[2].push(x[2] - inA * gIn);
        delays[3].push(x[3] - inB * gIn);
        delays[4].push(x[4] + inA * gIn);
        delays[5].push(x[5] - inB * gIn);
        delays[6].push(x[6] - inA * gIn);
        delays[7].push(x[7] + inB * gIn);
    }

private:
    float sampleRate = 48000.0f;
    StereoInputDiffuser inDiff;

    ModDelayLine vnDelayL, vnDelayR;
    std::array<float, kVelvetTaps> vnSampL{};
    std::array<float, kVelvetTaps> vnSampR{};
    std::array<float, kVelvetTaps> vnWeightL{};
    std::array<float, kVelvetTaps> vnWeightR{};
    float vnDryGain = 0.7f, vnWetGain = 0.7f;

    std::array<ModDelayLine, 8> delays;
    std::array<PitchFreeDelayTap, 8> delayTaps;
    std::array<ModDelayLine, 8> scatDelays;
    std::array<float, 8> scatDelaySamp{};
    std::array<float, 8> baseDelaySamp{};
    std::array<float, 8> fbGain{};
    std::array<float, 8> hiAlpha{};
    std::array<float, 8> bassBeta{};
    std::array<float, 8> lpState{};
    std::array<float, 8> bassState{};
    std::array<float, 8> lfoSin{};
    std::array<float, 8> lfoCos{};
    std::array<float, 8> lfoSinInc{};
    std::array<float, 8> lfoCosInc{};

    std::array<float, 4> rotLfoSin{};
    std::array<float, 4> rotLfoCos{};
    std::array<float, 4> rotSinInc{};
    std::array<float, 4> rotCosInc{};

    float targetScale = 0.85f;
    float dampCoeff = 0.5f, oneMinusDamp = 0.5f;
    float bassLpCoeff = 0.03f;
    float modSamp = 0.0f;
    float rotModDepth = 0.0f;
    float rotDiffScale = 1.0f;
    float inGain = 0.4f;
};
