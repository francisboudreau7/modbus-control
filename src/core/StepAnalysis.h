#pragma once

#include "ClosedLoopAnalysis.h"
#include "PidForm.h"
#include "Recorder.h"
#include "Tag.h"
#include "Tuning.h"
#include "UltimateAnalysis.h"

#include <QList>
#include <QString>

#include <limits>
#include <optional>

namespace mb {

/// How the 0 % (y0) and 100 % (y100) levels of a step response are taken.
enum class ReferenceMode : quint8 {
    CursorValue, ///< recorded value at the cursor time, interpolated between the neighbouring rows
    WindowMean,  ///< mean of the non-NaN samples with time in [cursor - W, cursor]
};

/// Named two-point methods for the model's L and T. Each is a pair of percentages (a, b) used by
/// the general two-point formula of analyzeStep(); with these pairs it gives the textbook
/// constants (to 3 digits):
/// - ZeroTo632: 0 % / 63.2 %: T = t63.2 - t0, L = t0 (from the step time).
/// - Smith: 28.3 % / 63.2 %: T = 1.5 (t63.2 - t28.3), L = t63.2 - T.
/// - Sundaresan: Sundaresan-Krishnaswamy, 35.3 % / 85.3 %: T = 0.67 (t85.3 - t35.3),
///   L = 1.3 t35.3 - 0.29 t85.3.
/// - Custom: AnalysisSettings::modelPercentA / modelPercentB.
/// - Tangent (v1.4.0): the classic reaction-curve construction (see analyzeStep()). Not a
///   two-point method: methodPercents() gives nullopt and modelPercents() gives (0, 100).
enum class ModelMethod : quint8 { ZeroTo632, Smith, Sundaresan, Custom, Tangent };

/// v1.4.0: the area shown by the Analysis panel. Each keeps its own settings and results.
/// v1.4.1: Ultimate (sustained oscillation or relay test, UltimateAnalysis.h).
enum class AnalysisMode : quint8 { OpenLoop, ClosedLoop, Ultimate };

/// v1.4.1: the kind of process identified in the open-loop area.
/// - SelfRegulating: the PV settles at a new level after a CO step (first order plus dead time).
/// - Integrating: the PV keeps ramping after a CO step (tank level with a pumped outlet); the
///   model is a ramp with a dead time, see analyzeIntegrating().
enum class ProcessType : quint8 { SelfRegulating, Integrating };

/// "0 % / 63.2 % (two points)", "Smith (28.3 % / 63.2 %)", "Sundaresan-Krishnaswamy (35.3 % /
/// 85.3 %)", "Custom".
QString toString(ModelMethod method);
/// (a, b) in percent for a named method; nullopt for Custom.
std::optional<std::pair<double, double>> methodPercents(ModelMethod method);

/// v1.4.1: one open-loop result kept by "Keep this result" (saved in the project), so steps made
/// at several operating points can be compared (non-linear process, valve hysteresis).
struct KeptResult {
    QString label;          ///< user text, default "Step 1", "Step 2", ...; may be renamed
    ProcessType processType = ProcessType::SelfRegulating;
    ModelMethod method = ModelMethod::Smith; ///< SelfRegulating only (ignored for Integrating)
    double c1 = 0.0;        ///< cursor times when kept (s, recorder time base; informative)
    double c2 = 0.0;
    double pvAtStart = 0.0; ///< y0, the operating point (PV units)
    double deltaCo = 0.0;   ///< signed CO step (CO units), nonzero
    double deltaPv = 0.0;   ///< signed PV change (SelfRegulating) or 0 (Integrating)
    /// K (SelfRegulating, PV units per CO unit) or Kv (Integrating, PV units per s per CO unit).
    double gain = 0.0;
    double deadTimeS = 0.0;
    double timeConstantS = 0.0;  ///< SelfRegulating only; 0 for Integrating
    std::optional<double> fitPercent;
    friend bool operator==(const KeptResult &, const KeptResult &) = default;
};
inline constexpr int kMaxKeptResults = 50;

/// v1.4.1: checks over the kept results (wording in the panel), in enum order.
enum class KeptCheck : quint8 {
    /// At least two kept results of the same process type, and max |gain| > 1.2 min |gain|:
    /// "K varies by more than 20 % with the operating point: the process is not linear. Tune at
    /// the operating point with the highest K (the safest)."
    GainVaries,
    /// At least one kept step up (deltaCo > 0) and one down (deltaCo < 0) of the same process type
    /// whose operating points (pvAtStart) differ by at most 10 % of the span of pvAtStart over all
    /// kept results (when that span is 0, all operating points are equal and every up/down pair of
    /// the same type is compared), and whose |gain| differ by more than 20 % of the larger:
    /// "Steps up and down give different gains: valve hysteresis or stiction?"
    UpDownDiffer,
};
QList<KeptCheck> checkKept(const QList<KeptResult> &kept);

/// User settings of the Analysis panel (saved in the project, see ProjectIO.h).
struct AnalysisSettings {
    /// Requested setpoints in percent, each in [0, 100], at most 20 entries. The UI keeps
    /// them sorted ascending without duplicates; the analysis keeps the given order.
    /// v1.3.5 default: 0 % and the two points of the default (Smith) method.
    QList<double> percents{0.0, 28.3, 63.2};
    ReferenceMode reference = ReferenceMode::CursorValue;
    double referenceWindowS = 1.0; ///< W for WindowMean, in (0, 3600]
    /// S: centred moving-average width in [0, 3600]; 0 = off. A centred average starts
    /// rising up to S/2 before the real response, so low percentages (0 %) come out early by
    /// up to S/2 and L is biased low; with smoothing, prefer a model "From %" above 0 (e.g. 10)
    /// or keep S small compared with L.
    double smoothingS = 0.0;
    /// Method for the model's two points; Custom uses modelPercentA/B. v1.3.5: the default is
    /// Smith (was ZeroTo632). A method whose lower point is 0 % takes L at the first movement
    /// of the PV, so small lags (transmitter damping, valve stroke) are counted in T and L comes
    /// out short; rules that divide by L (Ziegler-Nichols, Cohen-Coon) then give a Kp close to
    /// the stability limit. Project files keep their saved method (see ProjectIO.h).
    ModelMethod method = ModelMethod::Smith;
    /// Setpoints a < b used for the model when method == Custom, both in [0, 100).
    double modelPercentA = 0.0;
    double modelPercentB = 63.2;
    /// Process-value tag analysed for the model and tuning. 0 = none chosen.
    TagId pvTagId = 0;
    /// Tags that show setpoint markers, guide lines and setpoint-table rows (the analysis runs for
    /// each). The UI checks the PV when it is chosen. May contain ids that no longer exist.
    QList<TagId> setpointTagIds;
    /// Controller-output tag whose change between the cursors is ΔCO. 0 = use manualDeltaCo.
    /// An id that is not in the project or not recorded is treated like "no ΔCO".
    TagId deltaCoTagId = 0;
    /// ΔCO typed by the user (in the CO's units) when deltaCoTagId == 0. 0 = unknown (no K).
    double manualDeltaCo = 0.0;
    /// Plot labels of the setpoint markers: false = "63.2 %"; true = three lines
    /// "63.2 %", "t = 14.360 s", "y = 22.64 degC" (target value and tag unit).
    bool detailedLabels = false;
    /// Draw the fitted model curve of the PV (see fopdtModelValue) on the plot.
    /// v1.3.3: off by default (it was on).
    bool showModel = false;
    /// v1.3.3: colour of the model curve, "#RRGGBB" (default "#202020", near black).
    QString modelColor = QStringLiteral("#202020");
    /// Dashed guide lines from each found setpoint marker down to the time axis and left to
    /// the Y axis.
    bool guideLines = true;
    /// Optional ranges (spans) to also show gains in %/%: K% = K * coSpan / pvSpan and
    /// Kp% = Kp * pvSpan / coSpan, with span = max - min. The PV range is set only when both
    /// values are; a span of 0 counts as not set.
    std::optional<double> pvRangeMin;
    std::optional<double> pvRangeMax;
    double coRangeMin = 0.0;
    double coRangeMax = 100.0;
    /// Tuning calculator: the rule shown, lambda in seconds (0 = auto = L, see effectiveLambda)
    /// and whether Ti / Td are shown in minutes (else seconds).
    TuningRule tuningRule = TuningRule::ZieglerNichols;
    double lambdaS = 0.0;
    bool timeInMinutes = false;

    // v1.4.0 (project keys in ProjectIO.h; all optional in files).
    /// Area shown by the panel; switching keeps every setting and result.
    AnalysisMode mode = AnalysisMode::OpenLoop;
    /// Setpoint tag (shared; used by the closed-loop area). 0 = typed setpoint
    /// (ClosedLoopSettings::typedSpBefore / typedSpAfter).
    TagId spTagId = 0;
    ClosedLoopSettings closedLoop;
    /// How PID settings are shown and typed (tuning table, prediction, report).
    ControllerSettings controller;
    /// Extra model methods whose curves and L, T, fit are shown for comparison (open loop); the
    /// selected `method` is always used for the tuning. No duplicates, never Custom; order kept.
    QList<ModelMethod> compareMethods;
    /// Tangent method variant: T from the 63.2 % crossing (T = t63.2 - stepTime - L) instead of
    /// the tangent's crossing of y100.
    bool tangentT632 = false;

    // v1.4.1 (project keys in ProjectIO.h; all optional in files).
    /// Open-loop area: which model is identified. Integrating uses analyzeIntegrating() and the
    /// integrating tuning rules (tuneIntegrating()); the setpoint percents still use analyzeStep().
    ProcessType processType = ProcessType::SelfRegulating;
    /// Settings of the Ultimate test area.
    UltimateSettings ultimate;
    /// Open-loop results the student kept ("Keep this result"), oldest first, at most
    /// kMaxKeptResults.
    QList<KeptResult> keptResults;

    friend bool operator==(const AnalysisSettings &, const AnalysisSettings &) = default;
};

inline constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

/// One requested percentage of one tag.
struct SetpointResult {
    double percent = 0.0;
    double target = kNaN;   ///< y0 + percent/100 * (y100 - y0)
    /// v1.3.3: percent == 0 is always found, at time = t1 (C1) with target = y0, even if the PV
    /// crosses y0 again later (periodic signals, WindowMean reference).
    bool found = false;
    double time = kNaN;     ///< seconds in the Recorder's time base (NaN if !found)
    /// Recorded (unsmoothed) value at `time`, linearly interpolated between the two
    /// neighbouring non-NaN samples (NaN if !found).
    double measured = kNaN;
};

/// Analysis of one process-variable tag between the cursors.
struct StepResult {
    TagId tagId = 0;
    /// True when both references exist and y100 != y0. When false, `error` says why and
    /// the other fields except tagId/t1/t2 are unspecified.
    bool valid = false;
    QString error; ///< e.g. "Place both cursors", "No data at C1", "No change between C1 and C2"
    double t1 = kNaN; ///< min(C1, C2)
    double t2 = kNaN; ///< max(C1, C2)
    double y0 = kNaN;
    double y100 = kNaN;
    /// Time of the input step used for L: the ΔCO tag's 50 % crossing when a ΔCO tag gives
    /// a valid step, otherwise t1.
    double stepTime = kNaN;
    QList<SetpointResult> setpoints; ///< same order as AnalysisSettings::percents
    double deltaPv = kNaN;                   ///< y100 - y0
    std::optional<double> deltaCo;           ///< from the ΔCO tag or manualDeltaCo (nonzero)
    std::optional<double> gain;              ///< K = deltaPv / deltaCo
    std::optional<double> deadTime;          ///< L in seconds (may be negative; not clamped)
    std::optional<double> timeConstant;      ///< T in seconds (> 0 when present)
    /// Root-mean-square of (recorded − fopdtModelValue) over the non-NaN rows with time in
    /// [t1, t2] (raw values, not smoothed). Present when deadTime and timeConstant are.
    std::optional<double> fitRms;
    /// fitRms / |deltaPv| * 100.
    std::optional<double> fitRmsPercent;
    /// v1.4.0, method Tangent only: the tangent at the steepest point of the response (drawn on
    /// the plot): it passes through (time, value) with `slope` in PV units per s.
    struct TangentLine {
        double time = kNaN;
        double value = kNaN;
        double slope = kNaN;
        friend bool operator==(const TangentLine &, const TangentLine &) = default;
    };
    std::optional<TangentLine> tangent;
};

/// Centred moving average: out[i] = mean of the non-NaN values[j] with
/// |times[j] - times[i]| <= widthS / 2; NaN if there is none. widthS <= 0 returns `values`
/// unchanged. `times` is non-decreasing and has the same size as `values`. O(n).
QList<double> smoothValues(const QList<double> &times, const QList<double> &values, double widthS);

/// 0 % / 100 % level of `tag` at time `t` (see ReferenceMode). nullopt when the value is
/// NaN or no sample lies in the window.
std::optional<double> referenceLevel(const Recorder &recorder, TagId tag, double t,
                                     ReferenceMode mode, double windowS);

/// Time at which the series reaches `percent` of the change from y0 to y100 (y100 != y0;
/// a falling step has y100 < y0). NaN samples are skipped. Algorithm:
/// 1. dir = sign(y100 - y0); "at or past" level L means (v - L) * dir >= 0.
/// 2. anchor = first sample at or past the 50 % level; none -> nullopt.
/// 3. percent >= 50: first sample k >= anchor at or past the target; the time is linearly
///    interpolated between the previous non-NaN sample and k (k itself if it is the first
///    sample or exactly on the target). None -> nullopt.
/// 4. percent < 50: last sample k < anchor with (v - target) * dir <= 0 (still before or on
///    the target); the time is interpolated between k and the next non-NaN sample (k itself
///    if exactly on the target). None -> nullopt.
std::optional<double> findCrossingTime(const QList<double> &times, const QList<double> &values,
                                       double y0, double y100, double percent);

/// Step of the controller-output tag between t1 and t2 (any order): delta = y100 - y0 with
/// the settings' reference mode, stepTime = its 50 % crossing (no smoothing).
struct StepInput {
    double delta = 0.0;
    double stepTime = 0.0;
};
/// nullopt when a reference is missing, the change is 0, or no 50 % crossing exists.
std::optional<StepInput> analyzeStepInput(const Recorder &recorder, TagId coTag, double t1,
                                          double t2, const AnalysisSettings &settings);

/// Full analysis of `pvTag` between the cursors t1 and t2 (any order):
/// - y0/y100 from referenceLevel() at t1/t2. The rows of [t1, t2] are smoothed with
///   settings.smoothingS; findCrossingTime() then runs for every percent on the series
///   (t1, y0), the smoothed rows, (t2, y100). So every time found lies in [t1, t2]: 0 % is
///   at or after C1 (C1 itself when the signal never comes back to y0 after C1) and 100 % at
///   or before C2. analyzeStepInput() searches the same way (without smoothing).
///   `measured` interpolates the recorded rows, with the interpolated values at t1 and t2.
/// - ΔCO: analyzeStepInput() when settings.deltaCoTagId != 0 and != pvTag (if that gives
///   nullopt there is no ΔCO; it does not fall back to manualDeltaCo); when deltaCoTagId == 0,
///   manualDeltaCo if nonzero. stepTime as documented in StepResult.
/// - Model (first-order plus dead time) from the crossings ta, tb of the method's percents
///   (methodPercents(settings.method), or modelPercentA/B for Custom; a, b as fractions). The
///   crossings are searched even when those percents are not in settings.percents: T = (tb - ta) / (ln(1 - a) - ln(1 - b)),
///   L = ta - T * (-ln(1 - a)) - stepTime; both nullopt when either crossing is missing,
///   a >= b, or T <= 0. K = deltaPv / deltaCo when deltaCo is present. fitRms and
///   fitRmsPercent as documented in StepResult.
/// - Tangent (v1.4.0): on the smoothed series of [t1, t2] (smoothing S; the slope uses a least-
///   squares line over a centred window of max(S, 5 sample intervals)), the point of steepest
///   slope in the step's direction gives `tangent`. L = the time the tangent reaches y0, minus
///   stepTime; T = (y100 - y0) / slope (the tangent's run from y0 to y100), or with tangentT632
///   T = t63.2 - stepTime - L. Both nullopt when the slope is 0 or has the wrong sign, or T <= 0.
///   The percent crossings for the setpoint list are unchanged.
/// Model response at time t: y0 for t <= stepTime + L, else
/// y0 + deltaPv * (1 - exp(-(t - stepTime - L) / T)). NaN when the result is invalid or has
/// no deadTime/timeConstant. Uses neither K nor ΔCO.
double fopdtModelValue(const StepResult &result, double t);

StepResult analyzeStep(const Recorder &recorder, TagId pvTag, double t1, double t2,
                       const AnalysisSettings &settings);

/// (a, b) the model uses: methodPercents(settings.method), or (modelPercentA, modelPercentB) for
/// Custom.
std::pair<double, double> modelPercents(const AnalysisSettings &settings);

/// Cursor positions around a controller-output step, found by findStep().
struct StepWindow {
    double c1 = kNaN;       ///< just before the step
    double c2 = kNaN;       ///< after the PV has settled (or the end of the range)
    double stepTime = kNaN; ///< time of the CO jump (the later sample of the largest jump)
    bool settled = false;   ///< false when the PV had not settled before the end of the range
};

/// Finds the controller-output step to analyse in [from, to] (from < to; the caller passes the
/// visible time range, or the whole recording). Algorithm (non-NaN samples only):
/// 1. jump = the largest |co[i] - co[i-1]| between consecutive samples with both times in
///    [from, to] (ties: the latest). None, or 0 -> nullopt. stepTime = time of sample i.
/// 2. prev = time of the latest earlier CO change (any nonzero difference between consecutive
///    samples before i) or `from`; c1 = stepTime - min(5 s, (stepTime - prev) / 2), but never
///    after the time of sample i-1 (the last CO sample before the jump), so the CO interpolated
///    at C1 is the pre-step value and delta-CO between the cursors is the full jump.
/// 3. end = time of the first CO change after i (sample time before the change), or `to`.
/// 4. On the PV in [stepTime, end]: y0 = PV at c1 (Recorder value interpolation); final = mean of
///    the PV samples in the last 10 % of [stepTime, end]; settled at the first sample time ts
///    after which every sample until end is within 2 % of |final - y0| of final (when
///    final == y0: never settled). settled -> c2 = min(end, ts + 0.2 (ts - stepTime)); otherwise
///    c2 = end and settled = false.
/// nullopt also when the CO or PV tag has no samples in the range.
std::optional<StepWindow> findStep(const Recorder &recorder, TagId coTag, TagId pvTag, double from,
                                   double to);

/// Plain-language checks of a PV result (see AnalysisPanel for the wording).
enum class StepCheck : quint8 {
    NoDeltaCo,        ///< result valid but no deltaCo: K (and the tuning) can't be computed
    NoModel,          ///< result valid but no deadTime/timeConstant (a crossing was not found)
    NotSettled,       ///< the PV still moves at C2: least-squares slope s of the raw PV samples in
                      ///< [t2 - 0.1 (t2 - t1), t2] (at least 3 samples) with |s| * 0.1 (t2 - t1)
                      ///< > 0.05 |deltaPv|
    SmallStep,        ///< |deltaPv| < 5 * standard deviation of the raw PV samples in
                      ///< [t1 - 0.1 (t2 - t1), t1] (at least 3 samples)
    NegativeDeadTime, ///< deadTime < 0 (C1 after the response started, or wrong step time)
    DeadTimeDominant, ///< deadTime / timeConstant > 1
    /// v1.3.5, only from the checkStep overload that takes the settings: the model's lower point
    /// is 0 % (method ZeroTo632, or Custom with modelPercentA == 0; never Tangent), the tuning rule is
    /// ZieglerNichols or CohenCoon, and the result has a deadTime > 0 and a timeConstant > 0.
    DeadTimeFromFirstMove,
    /// v1.4.0, settings overload only: method Tangent, smoothingS == 0, and the standard deviation
    /// of the raw PV in [t1 - 0.1 (t2 - t1), t1] (at least 3 samples) > 2 % of |deltaPv|.
    TangentNoisy,
    FitPoor,          ///< fitQuality() == Poor
    /// v1.4.1, settings overload only, processType SelfRegulating: NotSettled applies and the PV
    /// is not slowing down: the least-squares slope over the last 10 % of [t1, t2] (as for
    /// NotSettled) is at least half of the steepest slope of the smoothed response (the tangent
    /// slope search of analyzeStep(), whatever the method). "The PV is still ramping at C2: is
    /// this an integrating process? Choose Integrating in Process type."
    LooksIntegrating,
};

/// Good: fitRmsPercent < 3; Acceptable: < 8; Poor: otherwise.
enum class FitQuality : quint8 { Good, Acceptable, Poor };
FitQuality fitQuality(double fitRmsPercent);

/// Checks that apply to `result` (the PV's analyzeStep result), in enum order. An invalid result
/// gives an empty list (its error text is shown instead).
QList<StepCheck> checkStep(const Recorder &recorder, const StepResult &result);
/// v1.3.5: the same list plus DeadTimeFromFirstMove (in enum order) when it applies to
/// `settings` (see StepCheck). The panel uses this overload.
QList<StepCheck> checkStep(const Recorder &recorder, const StepResult &result,
                           const AnalysisSettings &settings);

/// v1.4.1: identification of an integrating process (PV keeps ramping after a CO step) between the
/// cursors t1 and t2 (any order). Model: a ramp with dead time,
///   PV(t) = before line,                                  t <= stepTime + L
///   PV(t) = before line + kvDeltaCo (t - stepTime - L),   t >  stepTime + L
/// where kvDeltaCo = slopeAfter - slopeBefore and Kv = kvDeltaCo / ΔCO.
struct IntegratingResult {
    TagId tagId = 0;
    /// False when a slope or the step time is missing; `error` says why ("Place both cursors",
    /// "No data at C1", "Not enough data after the step to measure the ramp", "The PV does not
    /// ramp after the step"). Other fields except tagId/t1/t2 are then unspecified.
    bool valid = false;
    QString error;
    double t1 = kNaN;
    double t2 = kNaN;
    /// Time of the CO step: the ΔCO tag's step (see below), else t1.
    double stepTime = kNaN;
    /// Pulse (bump) test: the CO tag steps and comes back between the cursors. pulseEnd = time of
    /// the start of the return (see analyzeIntegrating()); NaN for a plain step.
    bool pulse = false;
    double pulseEnd = kNaN;
    /// Least-squares slopes (PV units per s) of the raw PV samples:
    /// slopeBefore over [t1, stepTime] (at least 3 samples, else 0: assumed balanced);
    /// slopeAfter over the last 40 % of [stepTime, end] with end = pulseEnd for a pulse, else t2
    /// (at least 3 samples, else invalid).
    double slopeBefore = 0.0;
    double slopeAfter = kNaN;
    /// The before line passes through (stepTime, levelAtStep) with slope slopeBefore;
    /// levelAtStep = value at stepTime of the least-squares line over [t1, stepTime] (or the PV
    /// interpolated at stepTime when there are fewer than 3 samples).
    double levelAtStep = kNaN;
    /// The after line: least-squares line of the slopeAfter window, through (afterTime,
    /// afterValue) = its centroid.
    double afterTime = kNaN;
    double afterValue = kNaN;
    /// ΔCO: CO at the end of the step edge minus the CO reference at t1 (see analyzeIntegrating()),
    /// or manualDeltaCo; for a pulse, the change of the first edge.
    std::optional<double> deltaCo;
    /// Kv = (slopeAfter - slopeBefore) / deltaCo, PV units per s per CO unit (sign kept).
    std::optional<double> kv;
    /// L = (time where the after line meets the before line) - stepTime. nullopt when the lines
    /// are parallel (|slopeAfter - slopeBefore| < 1e-12). May be negative (check).
    std::optional<double> deadTime;
    /// RMS of (PV - integratingModelValue()) over [t1, end] and as % of |PV(end) - levelAtStep|
    /// (nullopt when that is 0). Present with deadTime.
    std::optional<double> fitRms;
    std::optional<double> fitRmsPercent;
};

/// Model value at time t (see IntegratingResult); for a pulse, after pulseEnd the ramp stops
/// (the model PV keeps the value reached at pulseEnd + L, plus the before slope). NaN when invalid
/// or without deadTime.
double integratingModelValue(const IntegratingResult &result, double t);

/// The CO step: when settings.deltaCoTagId is a recorded tag other than pvTag, take the CO samples
/// in [t1, t2] and their consecutive jumps. The step starts at the first jump of at least half the
/// largest |jump| (stepTime = later sample of that jump, so a pulse whose return edge is larger is
/// still read from its first edge); following jumps of the same sign of at least 0.1 times the
/// largest are merged into the edge (a rate-limited or mid-poll step). The edge must exceed 5 times
/// the CO noise (1.4826 x median |jump|), otherwise there is no step (stepTime = t1, no deltaCo).
/// deltaCo = CO at the end of the edge minus the CO reference at t1. A pulse is recognised when a
/// later run of opposite-sign jumps brings the CO back to within 20 % of |edge| of the CO at t1
/// (pulseEnd = later sample of the first jump of that run). Without a CO tag: stepTime = t1,
/// deltaCo = manualDeltaCo (nonzero) or none, never a pulse.
/// Error "The PV does not ramp after the step" when the after line, the before line (over the
/// longer of the two windows) and the after-line centroid minus levelAtStep all move the PV by no
/// more than 3 times the residual standard deviation of the after line.
IntegratingResult analyzeIntegrating(const Recorder &recorder, TagId pvTag, double t1, double t2,
                                     const AnalysisSettings &settings);

/// v1.4.1: checks of an integrating result (wording in the panel), in enum order. An invalid
/// result gives an empty list.
enum class IntegratingCheck : quint8 {
    NoDeltaCo,         ///< valid but no deltaCo: Kv (and the tuning) can't be computed
    NoModel,           ///< valid but no deadTime (parallel lines)
    NegativeDeadTime,  ///< deadTime < 0
    /// Plain step only (not a pulse): the PV levels off. The least-squares slope of the raw
    /// samples over the last 10 % of [stepTime, t2] (at least 3 samples), minus slopeBefore, is
    /// below 0.3 times the largest such slope over any 10 % window of [stepTime, t2]: "The PV
    /// levels off after the step: is this a self-regulating process? Choose Self-regulating in
    /// Process type."
    LooksSelfRegulating,
    /// |slopeBefore| > 0.1 |slopeAfter|: "The PV was already ramping before the step: the model
    /// takes it into account, but a balanced start gives a better Kv." (information)
    RampBeforeStep,
    FitPoor,           ///< fitQuality(fitRmsPercent) == Poor
};
QList<IntegratingCheck> checkIntegrating(const Recorder &recorder, const IntegratingResult &result);

} // namespace mb
