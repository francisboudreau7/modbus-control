#pragma once

#include "ProcessModel.h"

#include <cmath>
#include <deque>
#include <random>

namespace mbloop {

/// Fixed constants of flow loop 201 (see docs/LOOP_SIMULATOR.md). The pump/line/valve
/// coefficients are chosen by the implementation to meet the sizing targets below and are
/// documented in the guide.
namespace loop201 {
inline constexpr double kStepS = 0.010;          ///< integration step
inline constexpr double kFtRangeLpm = 200.0;     ///< FT-201 range 0..200 L/min = 0..100 %
inline constexpr double kRangeability = 50.0;    ///< equal-percentage valve R
inline constexpr double kNoisePeriodS = 0.050;   ///< FT-201 noise sample period
inline constexpr double kFluidTauS = 0.3;        ///< fluid inertia (first-order lag toward q*)
} // namespace loop201

/// Valve inherent characteristic f(y), y = stem / 100.
enum class ValveCharacteristic {
    Linear,           ///< f = y
    EqualPercentage   ///< f = R^(y - 1) for y > 0, f(0) = 0 (tight shut-off), R = kRangeability
};

/// Settings of flow loop 201 (scenario "settings" keys in brackets).
struct FlowParams {
    double pumpSpeedPct = 100.0;   ///< P-201 speed, 0..100 % ("pumpSpeedPct", disturbance slot 0)
    double hvOpeningPct = 100.0;   ///< HV-202 downstream hand valve, 0..100 % ("hvOpeningPct", slot 1)
    ValveCharacteristic characteristic = ValveCharacteristic::EqualPercentage; ///< ("valveCharacteristic", choice 0 linear / 1 equal %)
    double stictionPct = 0.0;      ///< FCV-201 dead band b, 0..5 % ("stictionPct")
    double strokeS = 2.0;          ///< FCV-201 full-stroke time, 0..30 s ("strokeS"; 0 = instant)
    double deadTimeS = 0.2;        ///< transport + transmitter delay, 0..5 s ("deadTimeS")
    double ftNoisePct = 1.0;       ///< FT-201 noise amplitude, uniform [-n, +n] %, 0..5 ("ftNoisePct")
    double ftDampingS = 0.5;       ///< FT-201 first-order damping, 0..10 s ("ftDampingS")
    friend bool operator==(const FlowParams &, const FlowParams &) = default;
};

/// Instantaneous values of flow loop 201.
struct FlowState {
    double timeS = 0.0;
    double commandPct = 0.0;      ///< FIC-201 OUT
    double stemPct = 0.0;         ///< FCV-201 position
    double flowLpm = 0.0;         ///< true flow through FE-201
    double steadyFlowLpm = 0.0;   ///< q* for the current stem and settings
    double pumpPressureBar = 0.0; ///< P-201 discharge pressure at the current flow
    double valveDpBar = 0.0;      ///< pressure drop across FCV-201
    double pvPct = 0.0;           ///< FT-201 output, 0..100 % of kFtRangeLpm
};

/// Flow loop 201: tank -> P-201 -> FCV-201 (fail closed) -> FE-201 orifice + FT-201 -> HV-202 ->
/// back to the tank. FT-201 is measurement 0 (0..200 L/min), FCV-201 actuator 0. Fast (a step
/// settles in a few seconds) and noisy.
///
/// Physics (s = pump speed / 100, y = stem / 100, v = HV-202 opening / 100, q in m^3/s):
/// - pump curve dp_pump = s^2 p0 - kp q^2; line + orifice + HV-202 dp_line = kl(v) q^2 (kl grows
///   as v closes; v = 0 means no flow); valve q = Cv f(y) sqrt(dp_valve). Steady flow in closed
///   form: q* = s sqrt(p0 / (kp + kl(v) + 1 / (Cv f(y))^2)) (0 when f or s or v is 0). The pump
///   curve makes the gain fall at high flow; the characteristic sets how the gain changes with
///   the opening.
/// - the flow follows q* through a first-order lag kFluidTauS (exact discretisation).
/// - stem: moves toward the command at most 100 / strokeS % per second. Stiction (b > 0): the
///   stem stays put until |command - stem| > b, then slips (at the stroke rate) to the command
///   minus b / 2 toward the move and sticks there (stick-slip), so a PI loop in Auto shows a limit
///   cycle; a command of 0 or 100 % takes the stem to that end stop.
/// - FT-201 reads the flow delayed by deadTimeS (ring buffer per step), plus noise (new value
///   every kNoisePeriodS), filtered by ftDampingS (noise before the damping, as LT-101), clamped
///   0..100 %.
/// Sizing targets with the default settings: OUT 50 % gives about 100 L/min, OUT 100 % about
/// 170-190 L/min; a step's time constant about 1-2 s (stroke + inertia + damping).
/// resetSpPct = the PV; steadyPvPct = 100 q* / range (with the stem at the command, no stiction).
class FlowProcess : public ProcessModel
{
public:
    explicit FlowProcess(quint32 seed = 1);

    const FlowParams &params() const;
    void setParams(const FlowParams &params); ///< clamped, state untouched
    const FlowState &state() const;
    /// q* in L/min for these settings and stem position (tests, guide numbers).
    static double steadyFlowLpm(const FlowParams &params, double stemPct);

    // ProcessModel
    ProcessKind kind() const override;
    const char *title() const override;
    QString regulatorTag() const override;
    QList<ParamSpec> paramSpecs() const override;
    double param(const QString &key) const override;
    bool setParam(const QString &key, double value) override;
    QList<MeasurementInfo> measurements() const override;
    double measurementPct(int index) const override;
    QList<ActuatorInfo> actuators() const override;
    void setCommand(int index, double pct) override;
    double command(int index) const override;
    double stemPct(int index) const override;
    void setStemPct(int index, double pct) override;
    double stepS() const override;
    void step() override;
    double timeS() const override;
    void reset(double outPct) override;
    double resetSpPct(double outPct) const override;
    double steadyPvPct(double outPct) const override;
    QList<StateValue> stateValues() const override;

private:
    // Implementation-defined; the private section may change freely.
    FlowParams m_params;
    FlowState m_state;
    std::mt19937 m_rng;
    double m_slipTargetPct = std::nan(""); ///< stiction: where the current slip stops (NaN = stuck)
    std::deque<double> m_delay;   ///< flow (L/min) history, one entry per step, length = dead time
    double m_lagPct = 0.0;        ///< FT-201 damping lag (% of range, noise included, not clamped)
    double m_noisePct = 0.0;
    int m_noiseSteps = 0;         ///< steps since the last noise sample

    void resizeDelay(std::size_t n, double padValue);
    void refreshPv();
    void refreshPressures();
};

} // namespace mbloop
