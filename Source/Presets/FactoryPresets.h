#pragma once

#include "../Engine/Params.h"
#include <vector>
#include <utility>

namespace zemlja
{
    struct FactoryPreset
    {
        const char* name;
        const char* category;
        std::vector<std::pair<P, float>> values;   // overrides of the defaults
        const char* number = "--";                  // patch number 11..88

        ParamSnapshot toSnapshot() const
        {
            ParamSnapshot s;
            for (auto& [p, v] : values) s[p] = v;
            return s;
        }
    };

    const std::vector<FactoryPreset>& getFactoryPresets();
}
