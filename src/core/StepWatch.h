#pragma once

#include "Recorder.h"
#include "StepAnalysis.h"

#include <limits>
#include <optional>

namespace mb {

/// Follows a step test while it runs (v1.4.3, used by StepAssistant). Pure functions over the
/// recording: call them about once a second with the newest row time as `now`. NaN samples are
/// skipped everywhere. They only say where the test is; they never choose a method or judge the
/// model (StepAnalysis.h does the analysis afterwards).

/// Is the PV steady enough to start?
enum class SteadyState : quint8 {
    NotEnoughData, ///< fewer than 10 PV samples, or less than 10 s, before `now` (or before the
                   ///< last CO change)
    Moving,        ///< the PV drifts by more than its noise explains
    Steady,
};

struct SteadyCheck {
    SteadyState state = SteadyState::NotEnoughData;
    double level = std::numeric_limits<double>::quiet_NaN(); ///< mean PV of the window
    double noise = std::numeric_limits<double>::quiet_NaN(); ///< standard deviation around the line
    double drift = std::numeric_limits<double>::quiet_NaN(); ///< least-squares slope * window length
    double seconds = 0.0;                                    ///< window length used
};

/// Looks at the last 30 s before `now` (less when the recording or the time since the last CO
/// change is shorter). A constant PV is Steady with noise 0. White noise alone must read Steady
/// (at most 1 % of checks wrong at 10 samples/s), a drift of 5 times the noise in the window must
/// read Moving. For SteadyState::Moving on an integrating process the caller shows the drift but
/// lets the test start: the analysis subtracts the slope before the step.
SteadyCheck checkSteady(const Recorder &recorder, TagId pv, TagId co, double now);

/// The output step: the first change of the CO after `since` that is at least `minChange`
/// (absolute, > 0) away from the CO's last value at or before `since`, and stays there for at
/// least 2 samples (or is the newest sample's value when `settledOnly` is false).
struct OutputStep {
    double before = std::numeric_limits<double>::quiet_NaN();
    double after = std::numeric_limits<double>::quiet_NaN();
    double lastBefore = std::numeric_limits<double>::quiet_NaN(); ///< time of the last CO sample before the change
    double time = std::numeric_limits<double>::quiet_NaN();       ///< time of the first changed sample
};
std::optional<OutputStep> findOutputStep(const Recorder &recorder, TagId co, double since,
                                         double minChange, bool settledOnly = true);

/// Where the response is.
enum class StepPhase : quint8 {
    Waiting,       ///< the PV has not left its level yet (dead time)
    NoResponse,    ///< still Waiting after 60 s: the caller tells the student, the watch goes on
    Responding,    ///< moving
    Settled,       ///< self-regulating: the PV has levelled off
    RampLongEnough,///< integrating: the PV has ramped in a straight line long enough to measure
    OutputChanged, ///< the CO moved again after the step by more than 10 % of the step
};

struct StepProgress {
    StepPhase phase = StepPhase::Waiting;
    double elapsed = 0.0;                                             ///< now - step time
    double responseTime = std::numeric_limits<double>::quiet_NaN();   ///< time the PV clearly left its level
    double suggestedC2 = std::numeric_limits<double>::quiet_NaN();    ///< set for Settled / RampLongEnough: `now`, or the
                                                                      ///< last sample before the output changed
};

/// Judges [step.time, now]. The PV's level, slope and noise before the step come from the 30 s
/// before it (less when shorter).
/// Self-regulating: Settled must not be reported
///  - during the dead time, however long;
///  - for a first-order response before it has covered 95 % of its change (checked for time
///    constants from 0.5 s to 600 s, dead times 0 to 2 T, polling 100 ms to 1 s, noise up to 5 % of the change);
///  - at the turning point of an overshoot or an inverse response.
///  It must be reported at the latest 8 T + dead time after the step for noise up to 2 %, when T is
///  at least 10 polls; a faster process needs some 60 polls to tell a flat PV from noise.
///  A quantised PV must have moved by 8 of its steps, or have changed only once and held.
/// Integrating: RampLongEnough when the PV has ramped with a straight line for at least 10 s and at least
///  twice the time it took to respond, relative to the slope before the step.
/// The answer may go back from Settled to Responding when the PV moves again.
StepProgress watchStep(const Recorder &recorder, TagId pv, TagId co, const OutputStep &step,
                       ProcessType type, double now);

} // namespace mb
