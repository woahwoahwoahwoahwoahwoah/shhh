#pragma once
#include "Score.h"

namespace Transcribe {

struct ValidateOptions {
    double highAt = 0.62;
    double lowBelow = 0.55;
    static ValidateOptions strict() { return {0.72, 0.6}; }
    static ValidateOptions relaxed() { return {0.56, 0.5}; }
};

struct ValidationSummary {
    int high = 0, medium = 0, low = 0;
    int duplicatesRemoved = 0;
    int measuresShort = 0, measuresLong = 0;
};

ValidationSummary validate(Score* score, const ValidateOptions& options = {});

}
