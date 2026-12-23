#include "StepWatch.h"

namespace mb {

SteadyCheck checkSteady(const Recorder &, TagId, TagId, double) { return {}; }

std::optional<OutputStep> findOutputStep(const Recorder &, TagId, double, double, bool)
{
    return std::nullopt;
}

StepProgress watchStep(const Recorder &, TagId, TagId, const OutputStep &, ProcessType, double)
{
    return {};
}

} // namespace mb
