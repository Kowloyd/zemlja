#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Engine/Params.h"

namespace zemlja
{
    // Builds the APVTS layout from the shared parameter table (Params.h)
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::StringArray choicesFor (P p);
    juce::String displayValue (P p, float value);   // formatted text for UI / host
}
