#pragma once

// Internal helpers of the level loop physics shared by LevelProcess and LoopModel (static
// helpers). Not part of the public contracts.

#include "LoopModel.h"

#include <algorithm>
#include <cmath>

namespace mbloop::level_detail {

inline double clampd(double v, double lo, double hi)
{
    if (std::isnan(v))
        return lo;
    return std::clamp(v, lo, hi);
}

inline LoopParams clampedParams(const LoopParams &p)
{
    LoopParams c;
    c.pumpSpeedPct = clampd(p.pumpSpeedPct, 0.0, 100.0);
    c.hvOpeningPct = clampd(p.hvOpeningPct, 0.0, 100.0);
    c.deadTimeS = clampd(p.deadTimeS, 0.0, 30.0);
    c.ltNoisePct = clampd(p.ltNoisePct, 0.0, 5.0);
    c.ltDampingS = clampd(p.ltDampingS, 0.0, 60.0);
    c.fcvStrokeS = clampd(p.fcvStrokeS, 0.0, 120.0);
    c.outletMode = p.outletMode == OutletMode::Pump ? OutletMode::Pump : OutletMode::Valve;
    c.outletPumpLpm = clampd(p.outletPumpLpm, 0.0, 300.0);
    return c;
}

inline std::size_t pipeSteps(double deadTimeS)
{
    return static_cast<std::size_t>(std::llround(deadTimeS / loop101::kStepS));
}

inline double fcvFlow(double stemPct, double pumpPct)
{
    using namespace loop101;
    const double s = pumpPct / 100.0;
    const double p = kPumpMaxPressureBar * s * s;
    return kFcvMaxFlowM3s * (stemPct / 100.0) * std::sqrt(p / kPumpMaxPressureBar);
}

inline double pumpFlowM3s(const LoopParams &p)
{
    return p.outletPumpLpm / 60000.0;
}

} // namespace mbloop::level_detail
