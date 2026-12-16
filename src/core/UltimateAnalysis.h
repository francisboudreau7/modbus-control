#pragma once

#include "Recorder.h"
#include "Tag.h"
#include "Tuning.h"

#include <QList>
#include <QString>

#include <limits>
#include <optional>

namespace mb {

/// v1.4.1: the "Ultimate test" area of the Analysis panel: the ultimate gain Ku and period Pu of a
/// loop brought to a steady oscillation, then the closed-loop tuning rules (tuneUltimate()).

enum class UltimateTest : quint8 {
    /// P-only controller whose gain was raised until the PV oscillates steadily: Ku = the gain in
    /// use (typed), Pu from the PV peaks.
    SustainedOscillation,
    /// Relay (on-off) output of amplitude d around a bias: Ku = 4 d / (pi a), with a the PV
    /// amplitude (Astrom-Hagglund describing function), Pu from the PV peaks.
    Relay,
};

/// Settings of the Ultimate test area (saved in the project with AnalysisSettings).
struct UltimateSettings {
    UltimateTest test = UltimateTest::SustainedOscillation;
    /// SustainedOscillation: the controller gain in use, in the ideal form (CO units per PV unit,
    /// like IdealPid::kp). Must be > 0.
    double kuTyped = 1.0;
    /// Relay: the relay amplitude d in CO units. 0 = measure it from the CO tag (half of the CO's
    /// max - min between the cursors).
    double relayAmplitude = 0.0;
    /// Relay: the hysteresis h of the relay switch in PV units (0 = none). When 0 < h < a:
    /// Ku = 4 d / (pi sqrt(a^2 - h^2)); when h >= a, Ku = 4 d / (pi a) and the HysteresisLarge
    /// check is raised.
    double relayHysteresis = 0.0;
    UltimateRule rule = UltimateRule::ZieglerNichols;
    friend bool operator==(const UltimateSettings &, const UltimateSettings &) = default;
};

/// Growth of the oscillation between the cursors.
enum class AmplitudeTrend : quint8 { Sustained, Growing, Decaying };

/// Plain-language checks (wording in the panel), in enum order.
enum class UltimateCheck : quint8 {
    FewCycles,          ///< fewer than 3 full cycles between the cursors: "Pu is uncertain"
    AmplitudeNotConstant, ///< |last / first peak-to-peak - 1| > 0.15 (see AmplitudeTrend)
    OutputSaturated,    ///< the CO touched its range limits (within 0.1 % of the span)
    Asymmetric,         ///< the PV spends < 40 % or > 60 % of the cycle above the mean
    /// Relay with relayAmplitude 0 and no CO tag, or a CO tag that does not move between the
    /// cursors (d = 0): Ku can't be computed
    NoOutput,
    /// Relay with a hysteresis h >= a: the typed h does not match the oscillation, the formula
    /// without h is used (Ku = 4 d / (pi a)) and Ku is underestimated
    HysteresisLarge,
};

struct UltimateResult {
    bool valid = false;
    /// "Place both cursors", "No data between the cursors", "No oscillation found between the
    /// cursors" (fewer than two maxima).
    QString error;
    UltimateTest test = UltimateTest::SustainedOscillation;
    double t1 = std::numeric_limits<double>::quiet_NaN();
    double t2 = std::numeric_limits<double>::quiet_NaN();
    /// Peaks of the raw PV found with a hysteresis h = min(max(5 % of (max - min) of the PV between
    /// the cursors, 3 sigma of the noise), 30 % of (max - min)); the noise sigma is the median
    /// |second difference| of the PV samples / 0.6745 / sqrt(6) (robust, independent of the
    /// swing): a maximum counts once the signal has fallen by h below it; minima likewise. Times
    /// in the recorder's time base, ascending.
    QList<double> maxTimes;
    QList<double> maxValues;
    QList<double> minTimes;
    QList<double> minValues;
    /// Number of full cycles = (number of maxima - 1).
    int cycles = 0;
    /// Pu = mean of the intervals between consecutive maxima and between consecutive minima.
    std::optional<double> pu;
    /// a = half of the mean peak-to-peak amplitude (each maximum with the minimum that follows).
    std::optional<double> amplitude;
    /// Peak-to-peak of the last full swing / of the first; and the trend it gives (Sustained within
    /// +-15 %).
    std::optional<double> amplitudeRatio;
    AmplitudeTrend trend = AmplitudeTrend::Sustained;
    /// Relay amplitude used (typed, or measured from the CO tag); Relay only.
    std::optional<double> relayAmplitude;
    /// Ku: kuTyped (SustainedOscillation) or the relay formula; nullopt when it can't be computed.
    std::optional<double> ku;
    /// Output range between the cursors (when a CO tag is given).
    std::optional<double> outMin;
    std::optional<double> outMax;
    QList<UltimateCheck> checks;
};

/// Analysis of the PV (and optionally the CO, coTag 0 = none) between t1 and t2 (any order); see
/// UltimateResult for the rules. coRangeMin/Max: the CO range for OutputSaturated.
UltimateResult analyzeUltimate(const Recorder &recorder, TagId pvTag, TagId coTag, double t1,
                               double t2, const UltimateSettings &settings, double coRangeMin,
                               double coRangeMax);

} // namespace mb
