#include "ParameterLayout.h"

namespace zemlja
{
    juce::StringArray choicesFor (P p)
    {
        return juce::StringArray::fromTokens (spec (p).choices, "|", "");
    }

    juce::String displayValue (P p, float v)
    {
        const auto& s = spec (p);
        const juce::String unit (s.unit);
        switch (s.type)
        {
            case ParamType::Bool:   return v >= 0.5f ? "On" : "Off";
            case ParamType::Choice: return choicesFor (p)[juce::roundToInt (v)];
            case ParamType::Int:
            {
                const int i = juce::roundToInt (v);
                if (p >= P::Chord1 && p <= P::Chord5 && i <= -25) return "Off";
                return (i > 0 && (unit == "st") ? "+" : "") + juce::String (i) + (unit.isEmpty() ? "" : " " + unit);
            }
            case ParamType::Float:
                break;
        }

        if (unit == "s")
            return v < 1.0f ? juce::String (juce::roundToInt (v * 1000.0f)) + " ms" : juce::String (v, 2) + " s";
        if (unit == "Hz")  return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (v, v < 10.0f ? 2 : 1) + " Hz";
        if (unit == "BPM") return juce::String (v, 1) + " BPM";
        if (unit == "dB")  return juce::String (v, 1) + " dB";
        if (unit == "ct")  return juce::String (v, 1) + " ct";
        if (s.min < 0.0f)  return juce::String (v * 100.0f, 0) + " %";       // bipolar amounts
        return juce::String (v * (s.max > 1.5f ? 1.0f : 10.0f), 1);           // 0..10 like the panel
    }

    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        std::map<juce::String, std::unique_ptr<juce::AudioProcessorParameterGroup>> groups;
        juce::StringArray groupOrder;

        for (int i = 0; i < NumParams; ++i)
        {
            const auto p = (P) i;
            const auto& s = paramSpecs[i];
            const juce::ParameterID id { s.id, 1 };
            std::unique_ptr<juce::RangedAudioParameter> param;

            switch (s.type)
            {
                case ParamType::Float:
                {
                    juce::NormalisableRange<float> range (s.min, s.max);
                    if (s.centre > s.min && s.centre < s.max)
                        range.setSkewForCentre (s.centre);
                    param = std::make_unique<juce::AudioParameterFloat> (id, s.name, range, s.def,
                        juce::AudioParameterFloatAttributes()
                            .withLabel (s.unit)
                            .withStringFromValueFunction ([p] (float v, int) { return displayValue (p, v); }));
                    break;
                }
                case ParamType::Int:
                    param = std::make_unique<juce::AudioParameterInt> (id, s.name, (int) s.min, (int) s.max, (int) s.def,
                        juce::AudioParameterIntAttributes()
                            .withLabel (s.unit)
                            .withStringFromValueFunction ([p] (int v, int) { return displayValue (p, (float) v); }));
                    break;
                case ParamType::Bool:
                    param = std::make_unique<juce::AudioParameterBool> (id, s.name, s.def >= 0.5f);
                    break;
                case ParamType::Choice:
                    param = std::make_unique<juce::AudioParameterChoice> (id, s.name, choicesFor (p), (int) s.def);
                    break;
            }

            const juce::String g (s.group);
            if (groups.find (g) == groups.end())
            {
                groups[g] = std::make_unique<juce::AudioProcessorParameterGroup> (g.toLowerCase(), g, "|");
                groupOrder.add (g);
            }
            groups[g]->addChild (std::move (param));
        }

        for (auto& g : groupOrder)
            layout.add (std::move (groups[g]));

        return layout;
    }
}
