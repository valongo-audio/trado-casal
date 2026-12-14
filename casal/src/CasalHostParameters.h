#pragma once

// Host-automatable parameters for Casal (C112, mirrors Trado's E12 / Source/HostParameters.h):
// zero-copy wrappers directly over PatternBank / Pattern atomics.
// getValue() and setValue() are lock-free and allocation-free, safe to call from the audio thread during automation.

#include "AudioProcessors.h"

#include "CasalMusicData.h"
#include "CasalNames.h"
#include "CasalPattern.h"
#include "HostParamMath.h"

#include <algorithm>
#include <string_view>

namespace casal
{

/** Discrete integer host parameter backed directly by an atomic in PatternBank (or its active Pattern). */
class BankIntParameter : public juce::AudioProcessorParameterWithID
{
public:
    using Getter = int (*) (const PatternBank&) noexcept;
    using Setter = void (*) (PatternBank&, int) noexcept;

    BankIntParameter (PatternBank& b, const char* id, const char* paramName, int lo, int hi, int def, const char* unitSuffix,
                      Getter getFn, Setter setFn)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { id, 1 }, paramName),
          bank (b), minVal (lo), maxVal (hi), defaultVal (def), suffix (unitSuffix != nullptr ? unitSuffix : ""),
          getter (getFn), setter (setFn)
    {}

    float getValue() const override { return hostparam::intToNormalised (getter (bank), minVal, maxVal); }
    void setValue (float v) override { setter (bank, hostparam::normalisedToInt (v, minVal, maxVal)); }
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
    PatternBank& bank;
    int minVal, maxVal, defaultVal;
    const char* suffix;
    Getter getter;
    Setter setter;
};

/** Discrete choice host parameter for the active pattern's step Rate (1/4 .. 1/16T). */
class RateParameter : public juce::AudioProcessorParameterWithID
{
public:
    explicit RateParameter (PatternBank& b)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { "rate", 1 }, "Rate"),
          bank (b)
    {}

    float getValue() const override { return hostparam::intToNormalised (bank.current().getRate(), 0, kNumRates - 1); }
    void setValue (float v) override { bank.current().setRate (hostparam::normalisedToInt (v, 0, kNumRates - 1)); }
    float getDefaultValue() const override { return hostparam::intToNormalised (Rate16, 0, kNumRates - 1); }
    int getNumSteps() const override { return kNumRates; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return false; }

    juce::String getText (float v, int) const override
    {
        return preset::kRates[hostparam::normalisedToInt (v, 0, kNumRates - 1)];
    }

    juce::StringArray getAllValueStrings() const override
    {
        juce::StringArray out;
        for (int i = 0; i < kNumRates; ++i)
            out.add (preset::kRates[i]);
        return out;
    }

    float getValueForText (const juce::String& text) const override
    {
        const auto trimmed = text.trim();
        const std::string_view sv (trimmed.toRawUTF8());
        for (int i = 0; i < kNumRates; ++i)
            if (hostparam::equalsIgnoreCase (sv, preset::kRates[i]))
                return hostparam::intToNormalised (i, 0, kNumRates - 1);
        return hostparam::intToNormalised (hostparam::parseIntText (sv, 0, kNumRates - 1, Rate16), 0, kNumRates - 1);
    }

    void setRateNotifyingHost (int r)
    {
        beginChangeGesture();
        setValueNotifyingHost (hostparam::intToNormalised (r, 0, kNumRates - 1));
        endChangeGesture();
    }

private:
    PatternBank& bank;
};

/** Discrete host parameter for Strum (0 = None, 1..N = factory strum presets), lock-free over Pattern::getStrum/setPlayedStrum. */
class StrumParameter : public juce::AudioProcessorParameterWithID
{
public:
    explicit StrumParameter (PatternBank& b)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { "strum", 1 }, "Strum"),
          bank (b), maxStrum (std::max (0, factoryMusic().strums.size))
    {}

    int getMaxAutomatableStrum() const noexcept { return maxStrum; }

    float getValue() const override { return hostparam::intToNormalised (bank.current().getStrum(), 0, maxStrum); }
    void setValue (float v) override { bank.current().setPlayedStrum (hostparam::normalisedToInt (v, 0, maxStrum)); }
    float getDefaultValue() const override { return 0.0f; }
    int getNumSteps() const override { return maxStrum + 1; }
    bool isDiscrete() const override { return true; }
    bool isBoolean() const override { return false; }

    juce::String getText (float v, int) const override
    {
        const int idx = hostparam::normalisedToInt (v, 0, maxStrum);
        if (idx <= 0)
            return "None";
        const auto& names = factoryMusic().strums;
        if (idx - 1 < names.size && ! names.name[(size_t) (idx - 1)].empty())
            return juce::String::fromUTF8 (names.name[(size_t) (idx - 1)].c_str());
        return juce::String (idx);
    }

    juce::StringArray getAllValueStrings() const override
    {
        juce::StringArray out;
        out.add ("None");
        const auto& names = factoryMusic().strums;
        for (int i = 0; i < maxStrum; ++i)
            out.add (i < names.size && ! names.name[(size_t) i].empty()
                         ? juce::String::fromUTF8 (names.name[(size_t) i].c_str())
                         : juce::String (i + 1));
        return out;
    }

    float getValueForText (const juce::String& text) const override
    {
        const auto trimmed = text.trim();
        const std::string_view sv (trimmed.toRawUTF8());
        if (hostparam::equalsIgnoreCase (sv, "none") || hostparam::equalsIgnoreCase (sv, "off"))
            return 0.0f;
        const auto& names = factoryMusic().strums;
        for (int i = 0; i < maxStrum && i < names.size; ++i)
            if (hostparam::equalsIgnoreCase (sv, names.name[(size_t) i]) || hostparam::equalsIgnoreCase (sv, names.id[(size_t) i]))
                return hostparam::intToNormalised (i + 1, 0, maxStrum);
        return hostparam::intToNormalised (hostparam::parseIntText (sv, 0, maxStrum, 0), 0, maxStrum);
    }

    void setStrumNotifyingHost (int s)
    {
        beginChangeGesture();
        setValueNotifyingHost (hostparam::intToNormalised (s, 0, maxStrum));
        endChangeGesture();
    }

private:
    PatternBank& bank;
    int maxStrum = 0;
};

/** Boolean host parameter backed directly by an atomic in PatternBank (Mute or an optional lane toggle). */
class BankBoolParameter : public juce::AudioProcessorParameterWithID
{
public:
    using Getter = bool (*) (const PatternBank&) noexcept;
    using Setter = void (*) (PatternBank&, bool) noexcept;

    BankBoolParameter (PatternBank& b, const char* id, const char* paramName, bool def, Getter getFn, Setter setFn)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { id, 1 }, paramName),
          bank (b), defaultVal (def), getter (getFn), setter (setFn)
    {}

    float getValue() const override { return getter (bank) ? 1.0f : 0.0f; }
    void setValue (float v) override { setter (bank, v >= 0.5f); }
    float getDefaultValue() const override { return defaultVal ? 1.0f : 0.0f; }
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
    PatternBank& bank;
    bool defaultVal;
    Getter getter;
    Setter setter;
};

/** Boolean host parameter for an optional lane toggle (Hold..Cc3) of the active pattern. */
class LaneToggleParameter : public juce::AudioProcessorParameterWithID
{
public:
    LaneToggleParameter (PatternBank& b, int laneIndex, const char* id, const char* paramName)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { id, 1 }, paramName),
          bank (b), lane (laneIndex)
    {}

    float getValue() const override { return bank.current().laneOn (lane) ? 1.0f : 0.0f; }
    void setValue (float v) override { bank.current().setLaneOn (lane, v >= 0.5f); }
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
    PatternBank& bank;
    int lane;
};

/** Continuous 0..1 host parameter for Generate Pad X (Complexity) or Pad Y (Intensity) (C112, mirrors Trado D129).
    setValue() is a single relaxed atomic store (+ generation bump) safe on the audio thread;
    CasalProcessor's message-thread timer regenerates the sounding part at <= 30 Hz. */
class PadAxisParameter : public juce::AudioProcessorParameterWithID
{
public:
    PadAxisParameter (PatternBank& b, const char* id, const char* paramName, bool isYAxis)
        : juce::AudioProcessorParameterWithID (juce::ParameterID { id, 1 }, paramName),
          bank (b), yAxis (isYAxis)
    {}

    float getValue() const override { return yAxis ? bank.getPadY() : bank.getPadX(); }

    void setValue (float v) override
    {
        if (yAxis)
            bank.setPadY (v);
        else
            bank.setPadX (v);
    }

    float getDefaultValue() const override { return 0.5f; }
    bool isDiscrete() const override { return false; }
    bool isBoolean() const override { return false; }
    bool isMetaParameter() const override { return true; } // message-thread regeneration may toggle optional lanes (auval)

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
    PatternBank& bank;
    bool yAxis;
};

} // namespace casal
