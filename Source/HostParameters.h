#pragma once

// Host-automatable parameters for Trado: zero-copy wrappers directly over Pattern's atomics.
// getValue() and setValue() are lock-free and allocation-free, safe to call from the audio thread during automation.

#include "AudioProcessors.h"

#include "HostParamMath.h"
#include "Pattern.h"

namespace trado
{

/** Discrete integer host parameter backed directly by an atomic in Pattern (single source of truth, D68/D129). */
class PatternIntParameter : public juce::AudioProcessorParameterWithID
{
public:
    using Getter = int (*) (const Pattern&) noexcept;
    using Setter = bool (*) (Pattern&, int) noexcept;

    PatternIntParameter (Pattern& p, const char* id, const char* paramName, int lo, int hi, int def, const char* unitSuffix,
                         Getter getFn, Setter setFn)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { id, 1 }, paramName),
          pattern (p), minVal (lo), maxVal (hi), defaultVal (def), suffix (unitSuffix != nullptr ? unitSuffix : ""),
          getter (getFn), setter (setFn)
    {}

    float getValue() const override { return hostparam::intToNormalised (getter (pattern), minVal, maxVal); }
    void setValue (float v) override { setter (pattern, hostparam::normalisedToInt (v, minVal, maxVal)); }
    float getDefaultValue() const override { return hostparam::intToNormalised (defaultVal, minVal, maxVal); }
    int getNumSteps() const override { return maxVal - minVal + 1; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return false; }

    juce::String getText (float v, int) const override
    {
        return juce::String (hostparam::normalisedToInt (v, minVal, maxVal)) + suffix;
    }

    float getValueForText (const juce::String& text) const override
    {
        return hostparam::intToNormalised (hostparam::parseIntText (text.toRawUTF8(), minVal, maxVal, defaultVal), minVal, maxVal);
    }

    void setIntNotifyingHost (int v)
    {
        beginChangeGesture();
        setValueNotifyingHost (hostparam::intToNormalised (v, minVal, maxVal));
        endChangeGesture();
    }

private:
    Pattern& pattern;
    int minVal, maxVal, defaultVal;
    const char* suffix;
    Getter getter;
    Setter setter;
};

/** Boolean host parameter for a track's mute or solo (rows 1..14, D129), backed directly by Pattern's mutes/solos atomics. */
class TrackBoolParameter : public juce::AudioProcessorParameterWithID
{
public:
    TrackBoolParameter (Pattern& p, int rowIndex, bool soloParam)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { (soloParam ? "solo" : "mute") + juce::String (rowIndex + 1), 1 },
                                               (soloParam ? "Solo " : "Mute ") + juce::String (rowIndex + 1)),
          pattern (p), row (rowIndex), isSolo (soloParam)
    {}

    float getValue() const override { return (isSolo ? pattern.getSolo (row) : pattern.getMute (row)) ? 1.0f : 0.0f; }

    void setValue (float v) override
    {
        const bool on = v >= 0.5f;

        if (isSolo)
            pattern.setSolo (row, on);
        else
            pattern.setMute (row, on);
    }

    float getDefaultValue() const override { return 0.0f; }
    int getNumSteps() const override { return 2; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return true; }
    juce::String getText (float v, int) const override { return v >= 0.5f ? "On" : "Off"; }
    juce::StringArray getAllValueStrings() const override { return { "Off", "On" }; }

    float getValueForText (const juce::String& text) const override
    {
        return hostparam::parseBoolText (text.toRawUTF8()) ? 1.0f : 0.0f;
    }

    void setBoolNotifyingHost (bool on)
    {
        beginChangeGesture();
        setValueNotifyingHost (on ? 1.0f : 0.0f);
        endChangeGesture();
    }

private:
    Pattern& pattern;
    int row;
    bool isSolo;
};

/** Continuous 0..1 host parameter for Drummer Pad X (Complexity) or Pad Y (Intensity).
    setValue() is a single relaxed atomic store (+ generation bump) safe on the audio thread;
    TradoProcessor's message-thread timer regenerates the sounding part at <= 30 Hz. */
class PadAxisParameter : public juce::AudioProcessorParameterWithID
{
public:
    PadAxisParameter (Pattern& p, const char* id, const char* paramName, bool isYAxis)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { id, 1 }, paramName),
          pattern (p), yAxis (isYAxis)
    {}

    float getValue() const override { return yAxis ? pattern.getPadY() : pattern.getPadX(); }

    void setValue (float v) override
    {
        if (yAxis)
            pattern.setPadY (v);
        else
            pattern.setPadX (v);
    }

    float getDefaultValue() const override { return 0.5f; }
    bool isDiscrete() const override { return false; }
    bool isBoolean() const override { return false; }

    juce::String getText (float v, int) const override
    {
        const float clamped = (v != v) ? 0.5f : std::clamp (v, 0.0f, 1.0f);
        return juce::String (juce::roundToInt (clamped * 100.0f)) + " %";
    }

    float getValueForText (const juce::String& text) const override
    {
        return hostparam::parseUnitText (text.toRawUTF8(), 0.5f);
    }

private:
    Pattern& pattern;
    bool yAxis;
};

} // namespace trado
